// Starting programs, adding up resource use and Ctrl-C handling, as Linux and macOS share them.
#ifndef _WIN32

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "proc_posix.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <stdexcept>
#include <system_error>

namespace fsb::plat {

namespace {
volatile sig_atomic_t g_interrupted = 0;
void on_signal(int) { g_interrupted = 1; }
}  // namespace

void add_usage(ProcUsage& a, const ProcUsage& b) {
    a.user_s += b.user_s;
    a.sys_s += b.sys_s;
    a.rss += b.rss;
    a.largest_rss = std::max(a.largest_rss, b.largest_rss);
    a.processes += b.processes;
    a.io_valid |= b.io_valid;
    a.read_bytes += b.read_bytes;
    a.write_bytes += b.write_bytes;
    a.read_calls += b.read_calls;
    a.write_calls += b.write_calls;
    a.storage_valid |= b.storage_valid;
    a.storage_complete &= b.storage_complete;
    a.storage_read += b.storage_read;
    a.storage_write += b.storage_write;
    a.storage_cancelled += b.storage_cancelled;
    a.faults_split |= b.faults_split;
    a.major_faults += b.major_faults;
    a.minor_faults += b.minor_faults;
    a.ctx_valid |= b.ctx_valid;
    a.voluntary_ctx += b.voluntary_ctx;
    a.involuntary_ctx += b.involuntary_ctx;
}

void sub_base(ProcUsage& a, const ProcUsage& b) {
    auto sub = [](auto& x, auto y) { x = x > y ? x - y : decltype(x + y)(0); };
    sub(a.user_s, b.user_s);
    sub(a.sys_s, b.sys_s);
    sub(a.read_bytes, b.read_bytes);
    sub(a.write_bytes, b.write_bytes);
    sub(a.read_calls, b.read_calls);
    sub(a.write_calls, b.write_calls);
    sub(a.storage_read, b.storage_read);
    sub(a.storage_write, b.storage_write);
    sub(a.storage_cancelled, b.storage_cancelled);
    sub(a.major_faults, b.major_faults);
    sub(a.minor_faults, b.minor_faults);
}

// Between two samples a child's counters can briefly be in neither place while its parent reaps
// it; totals never go backwards.
void keep_monotone(ProcUsage& now, const ProcUsage& before) {
    auto up = [](auto& x, auto y) { x = std::max(x, y); };
    up(now.user_s, before.user_s);
    up(now.sys_s, before.sys_s);
    up(now.read_bytes, before.read_bytes);
    up(now.write_bytes, before.write_bytes);
    up(now.read_calls, before.read_calls);
    up(now.write_calls, before.write_calls);
    up(now.storage_read, before.storage_read);
    up(now.storage_write, before.storage_write);
    up(now.storage_cancelled, before.storage_cancelled);
    up(now.major_faults, before.major_faults);
    up(now.minor_faults, before.minor_faults);
}

[[noreturn]] static void throw_err(int err, const std::string& what) {
    throw std::system_error(err, std::generic_category(), what);
}

// Child side of fork: only async-signal-safe calls. Reports errno through `err_fd` on failure.
[[noreturn]] static void exec_child(char* const* argv, const char* cwd, bool show_output, int err_fd) {
    ::setpgid(0, 0);  // Ctrl-C goes to fsbench, which then stops the application in an orderly way
    ::signal(SIGINT, SIG_DFL);
    ::signal(SIGTERM, SIG_DFL);
    int null_in = ::open("/dev/null", O_RDONLY);
    if (null_in >= 0) ::dup2(null_in, 0);
    if (!show_output) {
        int null_out = ::open("/dev/null", O_WRONLY);
        if (null_out >= 0) {
            ::dup2(null_out, 1);
            ::dup2(null_out, 2);
        }
    }
    if (!cwd || ::chdir(cwd) == 0) ::execvp(argv[0], argv);
    int err = errno;
    [[maybe_unused]] ssize_t n = ::write(err_fd, &err, sizeof(err));
    ::_exit(127);
}

pid_t spawn(const LaunchSpec& spec) {
    std::vector<std::string> args = spec.argv;
    if (!spec.shell.empty()) args = {"/bin/sh", "-c", spec.shell};
    if (args.empty()) throw std::invalid_argument("no command given");
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    std::string cwd = spec.cwd ? spec.cwd->string() : std::string();
    int pipefd[2];
#ifdef __APPLE__
    if (::pipe(pipefd) != 0) throw_err(errno, "pipe");
    for (int fd : pipefd) ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#else
    if (::pipe2(pipefd, O_CLOEXEC) != 0) throw_err(errno, "pipe");
#endif
    std::fflush(nullptr);
    pid_t pid = ::fork();
    if (pid < 0) {
        int err = errno;
        ::close(pipefd[0]);
        ::close(pipefd[1]);
        throw_err(err, "fork");
    }
    if (pid == 0) exec_child(argv.data(), spec.cwd ? cwd.c_str() : nullptr, spec.show_output, pipefd[1]);
    ::close(pipefd[1]);
    int err = 0;
    ssize_t n;
    while ((n = ::read(pipefd[0], &err, sizeof(err))) < 0 && errno == EINTR) {
    }
    ::close(pipefd[0]);
    if (n == static_cast<ssize_t>(sizeof(err))) {
        ::waitpid(pid, nullptr, 0);
        throw_err(err, "cannot start '" + spec.display() + "'");
    }
    return pid;
}

int decode_status(int status) {
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string LaunchSpec::display() const {
    if (!shell.empty()) return shell;
    std::string s;
    for (auto& a : argv) {
        bool plain = !a.empty() && a.find_first_of(" \t\n\"'\\$`*?;&|<>()#~") == std::string::npos;
        if (!s.empty()) s += ' ';
        if (plain) {
            s += a;
        } else {
            s += '\'';
            for (char c : a) s += c == '\'' ? std::string("'\\''") : std::string(1, c);
            s += '\'';
        }
    }
    return s;
}

int run_shell(const std::string& line, const std::optional<fs::path>& cwd, bool show_output) {
    LaunchSpec s;
    s.shell = line;
    s.cwd = cwd;
    s.show_output = show_output;
    pid_t pid = spawn(s);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        if (interrupted()) ::kill(-pid, SIGTERM);
    }
    return decode_status(status);
}

void install_interrupt_handler() {
    struct sigaction sa{};
    sa.sa_handler = on_signal;  // no SA_RESTART: blocking waits return and notice the flag
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGTERM, &sa, nullptr);
}

bool interrupted() { return g_interrupted != 0; }

}  // namespace fsb::plat

#endif  // !_WIN32
