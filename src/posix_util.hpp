// Error helpers shared by the POSIX platform files.
#pragma once

#include <cerrno>
#include <filesystem>
#include <string>
#include <system_error>

#include "common.hpp"

namespace fsb::plat {

namespace fs = std::filesystem;

[[noreturn]] inline void throw_errno(int err, const std::string& what, const fs::path& p) {
    throw std::system_error(err, std::generic_category(), what + " '" + path_str(p) + "'");
}

[[noreturn]] inline void throw_errno(const std::string& what, const fs::path& p) { throw_errno(errno, what, p); }

inline std::error_code errno_ec(int err = errno) { return {err, std::generic_category()}; }

}  // namespace fsb::plat
