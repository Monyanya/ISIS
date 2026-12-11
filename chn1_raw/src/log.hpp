#pragma once

#include <string>

namespace comm_poc {

enum class LogLevel { Info, Warn, Error };

void set_log_quiet(bool quiet);
void log_message(LogLevel level, const std::string& text);

inline void log_info(const std::string& text) { log_message(LogLevel::Info, text); }
inline void log_warn(const std::string& text) { log_message(LogLevel::Warn, text); }
inline void log_error(const std::string& text) { log_message(LogLevel::Error, text); }

}  // namespace comm_poc
