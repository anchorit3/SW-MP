#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace swmp {

enum class LogLevel : int32_t {
    Error = 0,
    Info  = 1,
    Debug = 2
};

class Logger {
public:
    static void Init(void* hModule, LogLevel maxLevel = LogLevel::Info);
    static void Shutdown();
    static void Log(LogLevel level, const char* fmt, ...);
    static std::vector<std::string> GetRecentLines(uint64_t* outTotalCount = nullptr);
};

#define MP_LOG_ERROR(fmt, ...) ::swmp::Logger::Log(::swmp::LogLevel::Error, fmt, ##__VA_ARGS__)
#define MP_LOG_INFO(fmt, ...)  ::swmp::Logger::Log(::swmp::LogLevel::Info,  fmt, ##__VA_ARGS__)
#define MP_LOG_DEBUG(fmt, ...) ::swmp::Logger::Log(::swmp::LogLevel::Debug, fmt, ##__VA_ARGS__)

} // namespace swmp
