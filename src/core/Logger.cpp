#include "Logger.h"

#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <mutex>

namespace swmp {

namespace {

std::mutex g_logMutex;
FILE* g_logFile = nullptr;
LogLevel g_maxLevel = LogLevel::Info;
std::deque<std::string> g_ring;
uint64_t g_totalLines = 0;
constexpr size_t kMaxRingLines = 256;

const char* LevelTag(LogLevel lvl) {
    switch (lvl) {
    case LogLevel::Error: return "ERR";
    case LogLevel::Info:  return "INF";
    case LogLevel::Debug: return "DBG";
    }
    return "LOG";
}

std::string BuildLogPath(void* hModule) {
    char modPath[MAX_PATH] = {};
    if (hModule && GetModuleFileNameA(static_cast<HMODULE>(hModule), modPath, MAX_PATH) > 0) {
        std::string full(modPath);
        const size_t slash = full.find_last_of("\\/");
        if (slash != std::string::npos) {
            full = full.substr(0, slash + 1);
            char buf[MAX_PATH] = {};
            std::snprintf(buf, sizeof(buf), "%ssw_mp_%lu.log", full.c_str(), GetCurrentProcessId());
            return buf;
        }
    }
    char fallback[64] = {};
    std::snprintf(fallback, sizeof(fallback), "sw_mp_%lu.log", GetCurrentProcessId());
    return fallback;
}

} // namespace

void Logger::Init(void* hModule, LogLevel maxLevel) {
    const std::string path = BuildLogPath(hModule);
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_maxLevel = maxLevel;
    if (g_logFile) {
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
    g_logFile = std::fopen(path.c_str(), "w");
    g_ring.clear();
    g_totalLines = 0;
}

void Logger::Shutdown() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile) {
        std::fflush(g_logFile);
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
}

void Logger::Log(LogLevel level, const char* fmt, ...) {
    if (static_cast<int32_t>(level) > static_cast<int32_t>(g_maxLevel)) {
        return;
    }

    char msg[1536] = {};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);
    msg[sizeof(msg) - 1] = '\0';

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char line[1792] = {};
    std::snprintf(line, sizeof(line), "[%02u:%02u:%02u.%03u][%s] %s",
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                  LevelTag(level), msg);

    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile) {
        std::fprintf(g_logFile, "%s\n", line);
        std::fflush(g_logFile);
    }
    OutputDebugStringA(line);
    OutputDebugStringA("\n");

    g_ring.emplace_back(line);
    ++g_totalLines;
    while (g_ring.size() > kMaxRingLines) {
        g_ring.pop_front();
    }
}

std::vector<std::string> Logger::GetRecentLines(uint64_t* outTotalCount) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (outTotalCount) {
        *outTotalCount = g_totalLines;
    }
    return std::vector<std::string>(g_ring.begin(), g_ring.end());
}

} // namespace swmp
