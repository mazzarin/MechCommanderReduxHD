#pragma once

#include <SDL3/SDL_log.h>

namespace MCTest
{
    /// <summary>The lines SDL_Log writes while one lives, passed on to the log it had.</summary>
    class LogLines
    {
    public:
        LogLines()
        {
            SDL_GetLogOutputFunction(&_Before, &_BeforeData);
            SDL_SetLogOutputFunction(&LogLines::Write, this);
        }

        ~LogLines() { SDL_SetLogOutputFunction(_Before, _BeforeData); }

        LogLines(const LogLines&) = delete;
        LogLines& operator=(const LogLines&) = delete;

        /// <summary>The lines written that hold <paramref name="text"/>.</summary>
        std::vector<std::string> Holding(std::string_view text) const
        {
            const std::scoped_lock lock(_Mutex);
            std::vector<std::string> found;
            std::ranges::copy_if(_Lines, std::back_inserter(found),
                                 [text](const std::string& line) { return line.contains(text); });
            return found;
        }

    private:
        // SDL's log calls back with its own pointer (a C API's).
        static void SDLCALL Write(void* self, int category, SDL_LogPriority priority, const char* message)
        {
            LogLines& log = *static_cast<LogLines*>(self);
            {
                const std::scoped_lock lock(log._Mutex);
                log._Lines.emplace_back(message);
            }

            if (log._Before != nullptr)
            {
                log._Before(log._BeforeData, category, priority, message);
            }
        }

        SDL_LogOutputFunction _Before = nullptr;
        void* _BeforeData = nullptr;
        mutable std::mutex _Mutex;
        std::vector<std::string> _Lines;
    };
}
