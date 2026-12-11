#pragma once

namespace comm_poc {

// Deliberate crash for the lab's gdb/core exercise. Only called when the
// explicit --crash-test flag is present; never on a normal path.
[[noreturn]] void crash_for_demo();

}  // namespace comm_poc
