#pragma once

#include <csignal>

namespace comm_poc {

// Set by the SIGINT/SIGTERM handler in main.cpp.
inline volatile std::sig_atomic_t g_stop_requested = 0;

}  // namespace comm_poc
