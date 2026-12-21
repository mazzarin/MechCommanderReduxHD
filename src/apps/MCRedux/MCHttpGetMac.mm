// Built without the precompiled header: Objective-C++, and Foundation and MCCore's Win32 stand-ins can't meet.
#include "MCHttpGet.h"

#import <Foundation/Foundation.h>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <format>
#include <mutex>
#include <optional>
#include <string>

namespace
{
    /// <summary>Our own user agent, as the reports': the system's names the macOS version, which isn't the host's.</summary>
    NSString* const UserAgent = @"MechCommander Redux";
    NSString* const ContentRangeHeader = @"Content-Range";
    NSString* const PostMethod = @"POST";
    NSString* const JsonType = @"application/json";
    /// <summary>
    /// The bytes arrived and not yet taken past which the transfer is paused (the session reads no more from the
    /// connection), and the bytes it's taken down to before it goes on.
    /// </summary>
    constexpr size_t QueuedMost = size_t{16} << 20;
    constexpr size_t QueuedResume = QueuedMost / 2;
    constexpr std::string_view StoppedError = "stopped";

    /// <summary>
    /// NSURLSession's errors (NSURLErrorDomain) for a host out of reach: timed out, its name not found, a connection
    /// refused, a connection lost, no name lookup, no connection to the internet, roaming off, a call on, no data
    /// allowed, an answer that isn't HTTP (as Windows' 12152); and the secure connection refused, as when something between scans https with its own certificate (an
    /// antivirus) or blocks it: no secure connection, a certificate not trusted or of an unknown root. A certificate out
    /// of date or not yet valid is left out: a computer's clock wrong is likelier than a firewall.
    /// </summary>
    constexpr std::array<NSInteger, 13> UnreachableErrors = {NSURLErrorTimedOut,
                                                             NSURLErrorCannotFindHost,
                                                             NSURLErrorCannotConnectToHost,
                                                             NSURLErrorNetworkConnectionLost,
                                                             NSURLErrorDNSLookupFailed,
                                                             NSURLErrorNotConnectedToInternet,
                                                             NSURLErrorInternationalRoamingOff,
                                                             NSURLErrorCallIsActive,
                                                             NSURLErrorDataNotAllowed,
                                                             NSURLErrorCannotParseResponse,
                                                             NSURLErrorSecureConnectionFailed,
                                                             NSURLErrorServerCertificateUntrusted,
                                                             NSURLErrorServerCertificateHasUnknownRoot};

    /// <summary>NSURLSession's errors for this Mac not on the internet: no connection, roaming off, a call on, no data allowed, the name not found.</summary>
    constexpr std::array<NSInteger, 6> OfflineErrors = {NSURLErrorNotConnectedToInternet, NSURLErrorInternationalRoamingOff,
                                                        NSURLErrorCallIsActive,           NSURLErrorDataNotAllowed,
                                                        NSURLErrorCannotFindHost,         NSURLErrorDNSLookupFailed};

    /// <summary>Whether <paramref name="error"/> says the host couldn't be reached.</summary>
    bool IsUnreachable(NSError* error)
    {
        return [error.domain isEqualToString:NSURLErrorDomain] && std::ranges::contains(UnreachableErrors, error.code);
    }

    /// <summary>
    /// Why <paramref name="error"/> (one <see cref="IsUnreachable"/>) left the host out of reach: offline, a connection
    /// refused (MCTimedFailure tells one refused at once), or no answer.
    /// </summary>
    MCHttpSource::MCUnreached UnreachedBy(NSError* error)
    {
        using enum MCHttpSource::MCUnreached;

        if (std::ranges::contains(OfflineErrors, error.code))
        {
            return Offline;
        }

        return error.code == NSURLErrorCannotConnectToHost ? Refused : Network;
    }

    /// <summary>A transfer's failure that isn't the host out of reach.</summary>
    MCHttpSource::MCGetError Failed(std::string reason)
    {
        return {.Unreachable = false, .Reason = std::move(reason)};
    }

    /// <summary>What the session's delegate passes to the thread that asked, in order.</summary>
    struct MCEvent
    {
        enum class MCKind : uint8_t
        {
            Status,
            Body,
            Done,
        };

        MCKind Kind = MCKind::Done;
        int Status = 0;
        std::string ContentRange;
        NSData* Bytes = nil;
        /// <summary>For Done: what failed (empty: the answer ended), and whether the host was out of reach, and why.</summary>
        std::string Error;
        bool Unreachable = false;
        MCHttpSource::MCUnreached Why = MCHttpSource::MCUnreached::Network;
    };

    /// <summary>
    /// One transfer's events: the delegate adds them, the thread that asked takes them. Its task is paused while more
    /// than <see cref="QueuedMost"/> bytes wait, and a cancel ends the wait at once.
    /// </summary>
    struct MCTransfer
    {
        NSURLSessionDataTask* Task = nil;
        NSUInteger TaskId = 0;
        std::mutex Lock;
        std::condition_variable Arrived;
        std::deque<MCEvent> Events;
        size_t Queued = 0;
        bool Paused = false;
        bool Cancelled = false;

        void Add(MCEvent event)
        {
            const std::scoped_lock lock(Lock);

            if (event.Kind == MCEvent::MCKind::Body)
            {
                Queued += event.Bytes.length;

                if (Queued > QueuedMost && !Paused && !Cancelled)
                {
                    Paused = true;
                    [Task suspend];
                }
            }

            Events.push_back(std::move(event));
            Arrived.notify_one();
        }

        /// <summary>The next event, or none once cancelled.</summary>
        std::optional<MCEvent> Take()
        {
            std::unique_lock lock(Lock);
            Arrived.wait(lock, [&] { return Cancelled || !Events.empty(); });

            if (Cancelled)
            {
                return std::nullopt;
            }

            MCEvent event = std::move(Events.front());
            Events.pop_front();

            if (event.Kind == MCEvent::MCKind::Body)
            {
                Queued -= event.Bytes.length;

                if (Paused && Queued <= QueuedResume)
                {
                    Paused = false;
                    [Task resume];
                }
            }

            return event;
        }

        /// <summary>From any thread: the task ends, and the thread waiting for its events wakes.</summary>
        void Cancel()
        {
            const std::scoped_lock lock(Lock);
            Cancelled = true;
            [Task cancel];
            Arrived.notify_all();
        }
    };
}

/// <summary>The session's delegate: passes the followed task's answer to its transfer; a stopped task's is dropped.</summary>
@interface MCHttpDelegate : NSObject <NSURLSessionDataDelegate>
- (void)follow:(std::shared_ptr<MCTransfer>)transfer;
@end

@implementation MCHttpDelegate
{
    std::mutex _Lock;
    std::shared_ptr<MCTransfer> _Transfer;
}

- (void)follow:(std::shared_ptr<MCTransfer>)transfer
{
    const std::scoped_lock lock(_Lock);
    _Transfer = std::move(transfer);
}

- (std::shared_ptr<MCTransfer>)transferFor:(NSURLSessionTask*)task
{
    const std::scoped_lock lock(_Lock);
    return _Transfer != nullptr && _Transfer->TaskId == task.taskIdentifier ? _Transfer : nullptr;
}

- (void)URLSession:(NSURLSession*)session
              dataTask:(NSURLSessionDataTask*)dataTask
    didReceiveResponse:(NSURLResponse*)response
     completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler
{
    if (const std::shared_ptr<MCTransfer> transfer = [self transferFor:dataTask])
    {
        MCEvent event{.Kind = MCEvent::MCKind::Status};

        if ([response isKindOfClass:NSHTTPURLResponse.class])
        {
            auto* http = static_cast<NSHTTPURLResponse*>(response);
            event.Status = static_cast<int>(http.statusCode);
            NSString* range = [http valueForHTTPHeaderField:ContentRangeHeader];
            event.ContentRange = range != nil ? std::string(range.UTF8String) : std::string();
        }

        transfer->Add(std::move(event));
    }

    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession*)session
                          task:(NSURLSessionTask*)task
    willPerformHTTPRedirection:(NSHTTPURLResponse*)response
                    newRequest:(NSURLRequest*)request
             completionHandler:(void (^)(NSURLRequest*))completionHandler
{
    // A POST's redirect is its answer: what it posts goes only to the address asked (MCGet::Post).
    completionHandler([task.originalRequest.HTTPMethod isEqualToString:PostMethod] ? nil : request);
}

- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)dataTask didReceiveData:(NSData*)data
{
    if (const std::shared_ptr<MCTransfer> transfer = [self transferFor:dataTask])
    {
        transfer->Add({.Kind = MCEvent::MCKind::Body, .Bytes = data});
    }
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error
{
    if (const std::shared_ptr<MCTransfer> transfer = [self transferFor:task])
    {
        transfer->Add(
            {.Kind = MCEvent::MCKind::Done,
             .Error = error != nil ? std::format("{} ({} {})", error.localizedDescription.UTF8String,
                                                 error.domain.UTF8String, static_cast<long>(error.code))
                                   : std::string(),
             .Unreachable = error != nil && IsUnreachable(error),
             .Why = error != nil && IsUnreachable(error) ? UnreachedBy(error) : MCHttpSource::MCUnreached::Network});
    }
}
@end

namespace
{
    class MCMacGet final : public MCHttpSource::MCGet
    {
    public:
        explicit MCMacGet(std::chrono::milliseconds step)
        {
            // Nothing kept between runs: no cookies, no cache (release.json must be the host's latest).
            NSURLSessionConfiguration* configuration = NSURLSessionConfiguration.ephemeralSessionConfiguration;
            configuration.HTTPShouldSetCookies = NO;
            configuration.URLCache = nil;
            configuration.requestCachePolicy = NSURLRequestReloadIgnoringLocalCacheData;
            // Each step's wait (the connection made, the host's next bytes); the whole download's isn't limited.
            configuration.timeoutIntervalForRequest = std::chrono::duration<double>(step).count();
            // The bytes as stored: a compressed answer's ranges would count the compressed bytes.
            configuration.HTTPAdditionalHeaders = @{@"User-Agent" : UserAgent, @"Accept-Encoding" : @"identity"};
            NSOperationQueue* queue = [NSOperationQueue new];
            queue.maxConcurrentOperationCount = 1;
            _Delegate = [MCHttpDelegate new];
            _Session = [NSURLSession sessionWithConfiguration:configuration delegate:_Delegate delegateQueue:queue];
        }

        ~MCMacGet() override { [_Session invalidateAndCancel]; }

        MCMacGet(const MCMacGet&) = delete;
        MCMacGet& operator=(const MCMacGet&) = delete;

        std::expected<void, MCHttpSource::MCGetError> Get(const std::string& url, uint64_t from,
                                                          MCHttpSource::MCReply& reply) override
        {
            NSMutableURLRequest* request = Request(url);

            if (request == nil)
            {
                return std::unexpected(NotAnAddress(url));
            }

            if (from != 0)
            {
                [request setValue:@(std::format("bytes={}-", from).c_str()) forHTTPHeaderField:@"Range"];
            }

            return Send(request, reply);
        }

        std::expected<void, MCHttpSource::MCGetError> Post(const std::string& url, const MCHttpSource::MCPost& post,
                                                           MCHttpSource::MCReply& reply) override
        {
            NSMutableURLRequest* request = Request(url);

            if (request == nil)
            {
                return std::unexpected(NotAnAddress(url));
            }

            request.HTTPMethod = PostMethod;
            request.HTTPBody = [NSData dataWithBytes:post.Body.data() length:post.Body.size()];
            [request setValue:@(post.ContentType.c_str()) forHTTPHeaderField:@"Content-Type"];
            [request setValue:JsonType forHTTPHeaderField:@"Accept"];

            // A request's own header takes the place of the session's.
            if (!post.UserAgent.empty())
            {
                [request setValue:@(post.UserAgent.c_str()) forHTTPHeaderField:@"User-Agent"];
            }

            return Send(request, reply);
        }

        void Cancel() override
        {
            const std::scoped_lock lock(_Lock);
            _Cancelled = true;

            if (_Current != nullptr)
            {
                _Current->Cancel();
            }
        }

    private:
        /// <summary>A request for <paramref name="url"/>, or nil when it isn't an address.</summary>
        static NSMutableURLRequest* Request(const std::string& url)
        {
            NSURL* address = [NSURL URLWithString:@(url.c_str())];
            return address != nil ? [NSMutableURLRequest requestWithURL:address] : nil;
        }

        static MCHttpSource::MCGetError NotAnAddress(const std::string& url)
        {
            return Failed(std::format("\"{}\" isn't an address", url));
        }

        /// <summary>Sends <paramref name="request"/> and passes its answer to <paramref name="reply"/>.</summary>
        std::expected<void, MCHttpSource::MCGetError> Send(NSURLRequest* request, MCHttpSource::MCReply& reply)
        {
            const auto transfer = std::make_shared<MCTransfer>();
            transfer->Task = [_Session dataTaskWithRequest:request];
            transfer->TaskId = transfer->Task.taskIdentifier;

            {
                const std::scoped_lock lock(_Lock);

                if (_Cancelled)
                {
                    return std::unexpected(Failed(std::string(StoppedError)));
                }

                _Current = transfer;
            }

            [_Delegate follow:transfer];
            const auto started = std::chrono::steady_clock::now();
            [transfer->Task resume];
            auto done = Follow(*transfer, reply);

            if (!done)
            {
                done = std::unexpected(MCTimedFailure(done.error(), std::chrono::steady_clock::now() - started));
            }

            [_Delegate follow:nullptr];
            [transfer->Task cancel];
            const std::scoped_lock lock(_Lock);
            _Current.reset();

            if (_Cancelled)
            {
                return std::unexpected(Failed(std::string(StoppedError)));
            }

            return done;
        }

        /// <summary>Passes the transfer's events to the reply until the answer ends, the reply stops it or it's cancelled.</summary>
        std::expected<void, MCHttpSource::MCGetError> Follow(MCTransfer& transfer, MCHttpSource::MCReply& reply)
        {
            for (;;)
            {
                std::optional<MCEvent> event = transfer.Take();

                if (!event)
                {
                    return std::unexpected(Failed(std::string(StoppedError)));
                }

                __block bool goOn = true;

                switch (event->Kind)
                {
                    case MCEvent::MCKind::Status:
                        goOn = reply.Status(event->Status, event->ContentRange);
                        break;
                    case MCEvent::MCKind::Body:
                        [event->Bytes enumerateByteRangesUsingBlock:^(const void* bytes, NSRange range, BOOL* stop) {
                          if (!reply.Body({static_cast<const char*>(bytes), range.length}))
                          {
                              goOn = false;
                              *stop = YES;
                          }
                        }];
                        break;
                    case MCEvent::MCKind::Done:
                        if (event->Error.empty())
                        {
                            return {};
                        }

                        return std::unexpected(MCHttpSource::MCGetError{
                            .Unreachable = event->Unreachable, .Reason = event->Error, .Why = event->Why});
                }

                if (!goOn)
                {
                    return {};
                }
            }
        }

        MCHttpDelegate* _Delegate;
        NSURLSession* _Session;
        std::mutex _Lock;
        bool _Cancelled = false;
        std::shared_ptr<MCTransfer> _Current;
    };
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGet()
{
    return MCMakeHttpGetWaiting(HttpStepTime);
}

std::unique_ptr<MCHttpSource::MCGet> MCMakeHttpGetWaiting(std::chrono::milliseconds step)
{
    return std::make_unique<MCMacGet>(step);
}
