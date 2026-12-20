#pragma once

// On Windows, makes a crash print a backtrace, followed by the stacks of the other threads: to
// the file named by the ZC_CRASH_BACKTRACE_FILE environment variable, or to stderr. Covers
// unhandled exceptions (access violations etc.), abort(), and C runtime functions given an
// invalid argument. A stack buffer overrun caught by /GS can't be covered: it ends the process
// without running any handler. Does nothing on other platforms, where scripts/run_target.py
// re-runs a crashed program under lldb or gdb instead.
//
// Symbols come from the .pdb files next to the executables, so a package needs them (see
// ZC_KEEP_SYMBOLS in packaging/CMakeLists.txt) to show function names and lines.
void install_crash_backtrace_handler();
