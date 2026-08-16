#pragma once

#include <string>
#include <string_view>
#include <sstream>
#include <mutex>
#include <iostream>
#include <chrono>

namespace kraken {

enum class LogLevel : uint8_t {
    Trace = 0,
    Debug,
    Info,
    Warn,
    Error,
    Fatal
};

namespace detail {
    inline void FormatHelper(std::ostringstream& oss, std::string_view fmt) {
        oss << fmt;
    }

    template <typename T, typename... Args>
    void FormatHelper(std::ostringstream& oss, std::string_view fmt, const T& value, const Args&... args) {
        size_t pos = fmt.find("{}");
        if (pos != std::string_view::npos) {
            oss << fmt.substr(0, pos) << value;
            FormatHelper(oss, fmt.substr(pos + 2), args...);
        } else {
            // Check for positional / float specifier e.g. {:.2f}% or {:08X}
            size_t open_brace = fmt.find('{');
            size_t close_brace = fmt.find('}', open_brace);
            if (open_brace != std::string_view::npos && close_brace != std::string_view::npos) {
                oss << fmt.substr(0, open_brace) << value;
                FormatHelper(oss, fmt.substr(close_brace + 1), args...);
            } else {
                oss << fmt << " " << value;
                FormatHelper(oss, "", args...);
            }
        }
    }
}

class Logger {
public:
    static Logger& Instance() {
        static Logger instance;
        return instance;
    }

    void SetLevel(LogLevel level) {
        level_ = level;
    }

    [[nodiscard]] LogLevel GetLevel() const noexcept {
        return level_;
    }

    void Log(LogLevel level, std::string_view component, std::string_view message);

    template <typename... Args>
    void LogFormat(LogLevel level, std::string_view component, std::string_view fmt, const Args&... args) {
        if (level < level_) return;
        std::ostringstream oss;
        detail::FormatHelper(oss, fmt, args...);
        Log(level, component, oss.str());
    }

private:
    Logger() = default;
    LogLevel level_{LogLevel::Info};
    std::mutex log_mutex_;
};

#define KRAKEN_LOG_DEBUG(comp, ...) ::kraken::Logger::Instance().LogFormat(::kraken::LogLevel::Debug, comp, __VA_ARGS__)
#define KRAKEN_LOG_INFO(comp, ...)  ::kraken::Logger::Instance().LogFormat(::kraken::LogLevel::Info, comp, __VA_ARGS__)
#define KRAKEN_LOG_WARN(comp, ...)  ::kraken::Logger::Instance().LogFormat(::kraken::LogLevel::Warn, comp, __VA_ARGS__)
#define KRAKEN_LOG_ERROR(comp, ...) ::kraken::Logger::Instance().LogFormat(::kraken::LogLevel::Error, comp, __VA_ARGS__)

} // namespace kraken
