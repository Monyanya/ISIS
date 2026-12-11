#include "log.hpp"

#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>

namespace comm_poc {
namespace {

std::mutex g_log_mutex;
bool g_quiet = false;

const char* level_name(LogLevel level) {
    switch (level) {
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
    }
    return "?";
}

std::string timestamp() {
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    std::tm tm{};
    localtime_r(&ts.tv_sec, &tm);
    char date[32];
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &tm);
    std::ostringstream out;
    out << date << '.' << std::setfill('0') << std::setw(3) << (ts.tv_nsec / 1000000)
        << std::setw(0);
    char zone[8];
    std::strftime(zone, sizeof(zone), "%z", &tm);
    out << zone;
    return out.str();
}

}  // namespace

void set_log_quiet(bool quiet) { g_quiet = quiet; }

void log_message(LogLevel level, const std::string& text) {
    if (g_quiet && level == LogLevel::Info) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_log_mutex);
    std::cout << timestamp() << " [" << level_name(level) << "] " << text << '\n';
    std::cout.flush();
}

}  // namespace comm_poc
