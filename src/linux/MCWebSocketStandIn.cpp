// A stand-in, for the programs to link until the internet games' WebSocket over curl is in: MCWebSocketCurl.cpp
// (src/apps/MCRedux), whose MCOpenWebSocket replaces this one. Take this file away with it.
#include "MCWebSocketOpen.h"

namespace
{
    /// <summary>A socket closed from the start.</summary>
    class MCNoWebSocket final : public MCWebSocket
    {
    public:
        void SendText(std::string_view) override {}
        void SendBinary(std::span<const uint8_t>) override {}
        std::vector<Message> Take() override { return {}; }
        State GetState() const override { return State::Closed; }
        std::string WhyClosed() const override { return "this build has no internet games yet"; }
        size_t Unsent() const override { return 0; }
        void Close() override {}
        void CloseAway() override {}
    };
}

std::unique_ptr<MCWebSocket> MCOpenWebSocket(const std::string&)
{
    return std::make_unique<MCNoWebSocket>();
}
