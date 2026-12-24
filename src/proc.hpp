// Running an application and accounting for everything its process tree does, plus the
// system-wide counters (disk, memory, pressure) needed to see its effect on the machine.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fsb::plat {

namespace fs = std::filesystem;

// Cumulative resource use of a process tree (rss and processes are current values).
struct ProcUsage {
    double user_s = 0, sys_s = 0;
    uint64_t rss = 0;                  // sum of resident sets; pages shared between processes count twice
    uint64_t largest_rss = 0;          // peak of the largest single process, 0 if unknown
    unsigned processes = 0;

    bool io_valid = false;             // bytes and calls through read/write-style system calls
    uint64_t read_bytes = 0, write_bytes = 0, read_calls = 0, write_calls = 0;
    bool storage_valid = false;        // bytes that reached the storage layer on behalf of the tree (Linux, macOS)
    bool storage_complete = true;      // false: some process ended before its bytes could be read (macOS)
    uint64_t storage_read = 0, storage_write = 0;
    uint64_t storage_cancelled = 0;    // part of storage_write dropped before it was written, e.g. deleted files
    uint64_t storage_written() const { return storage_write - std::min(storage_write, storage_cancelled); }

    bool faults_split = false;         // major/minor known separately (Linux, macOS)
    uint64_t major_faults = 0, minor_faults = 0;  // minor = all faults when not split
    bool ctx_valid = false;
    uint64_t voluntary_ctx = 0, involuntary_ctx = 0;
};

fs::path own_executable();

struct LaunchSpec {
    std::vector<std::string> argv;     // program and arguments, passed on verbatim
    std::string shell;                 // if set: command line for /bin/sh -c or cmd.exe /c instead of argv
    std::optional<fs::path> cwd;
    bool show_output = false;          // otherwise stdout and stderr are discarded; stdin is always empty
    std::string display() const;       // for messages and reports
};

class AppProcess {
public:
    virtual ~AppProcess() = default;

    // Starts a program whose whole process tree is tracked and, when this object goes away, ended.
    // Throws std::system_error if it cannot be started.
    static std::unique_ptr<AppProcess> launch(const LaunchSpec& spec);
    // Observes a running process and its descendants. Never stops them.
    static std::unique_ptr<AppProcess> attach(uint64_t pid);

    // Waits up to `seconds` for the main process to end; true once it has.
    virtual bool wait(double seconds) = 0;
    // Processes of the tree still running (the main process included).
    virtual unsigned alive() = 0;
    // Asks the tree to end, forces it after `grace_s`, and waits until it is gone.
    // Returns false if something survived. Does nothing for attached processes.
    virtual bool stop(double grace_s) = 0;
    // Totals since launch / attach. Complete once the tree is gone.
    virtual ProcUsage usage() = 0;
    // Exit code of the main process (128 + signal number if a signal ended it on Linux and macOS).
    virtual int exit_code() const = 0;
};

// Runs a shell command and waits for it; returns its exit code.
int run_shell(const std::string& line, const std::optional<fs::path>& cwd, bool show_output);

// Cumulative counters of the block device below a path. They cover every process on the machine.
struct DiskCounters {
    bool valid = false;
    uint64_t reads = 0, writes = 0;    // completed requests
    uint64_t read_bytes = 0, write_bytes = 0;
    double read_s = 0, write_s = 0;    // summed request times
    double busy_s = 0;                 // time with at least one request in flight
    bool busy_valid = true;
};

class DiskMonitor {
public:
    explicit DiskMonitor(const fs::path& p);
    DiskCounters read() const;
    const std::string& device() const { return device_; }  // empty if there is no block device to watch

private:
    std::string device_;
    std::string source_;  // Linux: stat file in /sys; Windows: volume path; macOS: registry id of the driver
};

struct SystemCounters {
    uint64_t mem_available = 0;
    bool pressure_valid = false;       // Linux pressure stall information
    double cpu_stall_s = 0, io_stall_s = 0, mem_stall_s = 0;  // time some task was stalled on the resource
};
SystemCounters system_counters();

// Empties the page cache system-wide. Needs root on Linux and macOS; not available on Windows.
bool drop_all_caches();

// Ctrl-C handling: after install, interrupted() turns true instead of the process dying,
// so the caller can stop the application and still report what it measured.
void install_interrupt_handler();
bool interrupted();

}  // namespace fsb::plat
