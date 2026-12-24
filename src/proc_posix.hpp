// Internals shared by the Linux and macOS process tracking.
#pragma once

#include <sys/types.h>

#include "proc.hpp"

namespace fsb::plat {

void add_usage(ProcUsage& a, const ProcUsage& b);
void sub_base(ProcUsage& a, const ProcUsage& b);
void keep_monotone(ProcUsage& now, const ProcUsage& before);

// Starts a program in a process group of its own and returns once it runs; throws if it cannot be started.
pid_t spawn(const LaunchSpec& spec);
// Exit code from a wait() status: 128 + signal number if a signal ended the process.
int decode_status(int status);

}  // namespace fsb::plat
