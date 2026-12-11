#include "crash_test.hpp"

#include <cstdlib>

namespace comm_poc {

[[noreturn]] void crash_for_demo() {
    // A volatile null store is intentional: it must produce SIGSEGV so that a
    // core file and a gdb backtrace can be demonstrated. This function is only
    // reachable through --crash-test.
    volatile int* null_pointer = nullptr;
    *null_pointer = 42;
    std::abort();  // unreachable in practice; keeps the compiler satisfied
}

}  // namespace comm_poc
