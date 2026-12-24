// Process-tree tracking and system counters on Linux.
//
// fsbench makes itself a "child subreaper", so descendants whose parent exits are re-parented to
// it instead of to init. Every process of the tree therefore ends as a zombie either of its own
// parent or of fsbench, and the kernel adds a reaped child's counters to whoever reaps it. The
// rusage of wait4() and the growth of fsbench's own /proc/self/io while reaping therefore give
// exact totals, however short-lived the processes. (/proc/PID/io of a zombie needs root.)
#ifdef __linux__

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "proc.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

#include "common.hpp"
#include "platform.hpp"

namespace fsb::plat {

namespace {

volatile sig_atomic_t g_interrupted = 0;
void on_signal(int) { g_interrupted = 1; }

std::string slurp(const std::string& path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    std::string s;
    char buf[4096];
    for (ssize_t n; (n = ::read(fd, buf, sizeof(buf))) > 0;) s.append(buf, static_cast<size_t>(n));
    ::close(fd);
    return s;
}

struct IoCounters {
    bool valid = false;
    uint64_t rchar = 0, wchar = 0, syscr = 0, syscw = 0, read_bytes = 0, write_bytes = 0, cancelled = 0;

    void store(ProcUsage& u) const {
        u.io_valid = u.storage_valid = valid;
        u.read_bytes = rchar;
        u.write_bytes = wchar;
        u.read_calls = syscr;
        u.write_calls = syscw;
        u.storage_read = read_bytes;
        u.storage_write = write_bytes;
        u.storage_cancelled = cancelled;
    }
};

IoCounters parse_io(const std::string& text) {
    IoCounters c;
    std::istringstream io(text);
    std::string key;
    for (uint64_t v; io >> key >> v;) {
        c.valid = true;
        if (key == "rchar:") c.rchar = v;
        else if (key == "wchar:") c.wchar = v;
        else if (key == "syscr:") c.syscr = v;
        else if (key == "syscw:") c.syscw = v;
        else if (key == "read_bytes:") c.read_bytes = v;
        else if (key == "write_bytes:") c.write_bytes = v;
        else if (key == "cancelled_write_bytes:") c.cancelled = v;
    }
    return c;
}

// Reads fsbench's own counters with exactly one read call, whose size goes to `len`: that call
// itself appears in the next reading.
IoCounters own_io(size_t& len) {
    len = 0;
    int fd = ::open("/proc/self/io", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return {};
    char buf[1024];
    ssize_t n = ::read(fd, buf, sizeof(buf));
    ::close(fd);
    if (n <= 0) return {};
    len = static_cast<size_t>(n);
    return parse_io(std::string(buf, len));
}

// What was added between two readings of own_io(), the first of which was `len` bytes long.
IoCounters io_growth(const IoCounters& a, const IoCounters& b, size_t len) {
    IoCounters d;
    d.valid = a.valid && b.valid;
    if (!d.valid) return d;
    auto sub = [](uint64_t x, uint64_t y) { return x > y ? x - y : 0; };
    d.rchar = sub(b.rchar, a.rchar + len);
    d.wchar = sub(b.wchar, a.wchar);
    d.syscr = sub(b.syscr, a.syscr + 1);
    d.syscw = sub(b.syscw, a.syscw);
    d.read_bytes = sub(b.read_bytes, a.read_bytes);
    d.write_bytes = sub(b.write_bytes, a.write_bytes);
    d.cancelled = sub(b.cancelled, a.cancelled);
    return d;
}

struct ProcInfo {
    pid_t ppid = 0;
    char state = '?';
    ProcUsage u;
};

// Counters of one process, including those of its already reaped children.
bool read_proc(pid_t pid, ProcInfo& out) {
    const std::string dir = "/proc/" + std::to_string(pid);
    std::string st = slurp(dir + "/stat");
    auto close_paren = st.rfind(')');
    if (close_paren == std::string::npos) return false;
    std::istringstream is(st.substr(close_paren + 1));
    std::vector<std::string> f;  // f[0] is field 3 (state)
    for (std::string tok; is >> tok;) f.push_back(tok);
    if (f.size() < 22) return false;
    auto num = [&](size_t field) { return std::strtoull(f[field - 3].c_str(), nullptr, 10); };
    static const double tick = static_cast<double>(::sysconf(_SC_CLK_TCK));
    static const uint64_t page = static_cast<uint64_t>(::sysconf(_SC_PAGESIZE));
    out.state = f[0][0];
    out.ppid = static_cast<pid_t>(num(4));
    out.u.minor_faults = num(10) + num(11);
    out.u.major_faults = num(12) + num(13);
    out.u.faults_split = true;
    out.u.user_s = static_cast<double>(num(14) + num(16)) / tick;
    out.u.sys_s = static_cast<double>(num(15) + num(17)) / tick;
    out.u.rss = num(24) * page;
    out.u.processes = 1;

    parse_io(slurp(dir + "/io")).store(out.u);
    return true;
}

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

std::vector<pid_t> list_pids(const std::string& dir) {
    std::vector<pid_t> out;
    DIR* d = ::opendir(dir.c_str());
    if (!d) return out;
    while (dirent* e = ::readdir(d))
        if (e->d_name[0] >= '1' && e->d_name[0] <= '9') out.push_back(static_cast<pid_t>(std::atoi(e->d_name)));
    ::closedir(d);
    return out;
}

bool have_children_files() {
    static const bool ok = ::access(cat("/proc/self/task/", ::getpid(), "/children").c_str(), R_OK) == 0;
    return ok;
}

// Appends all descendants of `root`.
void collect_descendants(pid_t root, std::vector<pid_t>& out) {
    if (have_children_files()) {
        for (pid_t tid : list_pids("/proc/" + std::to_string(root) + "/task")) {
            std::istringstream is(slurp(cat("/proc/", root, "/task/", tid, "/children")));
            for (pid_t c; is >> c;) {
                if (std::find(out.begin(), out.end(), c) != out.end()) continue;
                out.push_back(c);
                collect_descendants(c, out);
            }
        }
        return;
    }
    // Kernels without CONFIG_PROC_CHILDREN: scan every process for its parent.
    std::multimap<pid_t, pid_t> kids;
    for (pid_t p : list_pids("/proc")) {
        std::string st = slurp(cat("/proc/", p, "/stat"));
        auto c = st.rfind(')');
        if (c == std::string::npos || c + 4 > st.size()) continue;
        kids.emplace(static_cast<pid_t>(std::atoi(st.c_str() + c + 4)), p);
    }
    std::vector<pid_t> todo = {root};
    while (!todo.empty()) {
        pid_t p = todo.back();
        todo.pop_back();
        for (auto [it, end] = kids.equal_range(p); it != end; ++it) {
            out.push_back(it->second);
            todo.push_back(it->second);
        }
    }
}

[[noreturn]] void throw_err(int err, const std::string& what) {
    throw std::system_error(err, std::generic_category(), what);
}

// Child side of fork: only async-signal-safe calls. Reports errno through `err_fd` on failure.
[[noreturn]] void exec_child(char* const* argv, const char* cwd, bool show_output, int err_fd) {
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
    if (::pipe2(pipefd, O_CLOEXEC) != 0) throw_err(errno, "pipe");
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

class LaunchedProcess : public AppProcess {
public:
    explicit LaunchedProcess(const LaunchSpec& spec) {
        ::prctl(PR_SET_CHILD_SUBREAPER, 1);
        struct rusage ru{};
        ::getrusage(RUSAGE_SELF, &ru);
        own_maxrss_ = ru.ru_maxrss;
        // Children we already have (e.g. a server left running by --prepare) are not part of the application.
        collect_descendants(::getpid(), others_);
        main_ = spawn(spec);
#ifdef SYS_pidfd_open
        pidfd_ = static_cast<int>(::syscall(SYS_pidfd_open, main_, 0));
#endif
    }
    ~LaunchedProcess() override {
        LaunchedProcess::stop(0);
        if (pidfd_ >= 0) ::close(pidfd_);
    }

    bool wait(double seconds) override {
        const uint64_t deadline = now_ns() + static_cast<uint64_t>(std::max(0.0, seconds) * 1e9);
        for (;;) {
            reap();
            if (main_done_) return true;
            uint64_t now = now_ns();
            if (now >= deadline || interrupted()) return false;
            double left_ms = static_cast<double>(deadline - now) / 1e6;
            if (pidfd_ >= 0) {  // wakes the moment the main process ends
                pollfd p{pidfd_, POLLIN, 0};
                timespec ts{0, static_cast<long>(std::min(left_ms, 100.0) * 1e6)};
                ::ppoll(&p, 1, &ts, nullptr);
            } else {
                ::usleep(static_cast<useconds_t>(std::min(left_ms, 1.0) * 1000));
            }
        }
    }

    unsigned alive() override {
        reap();
        unsigned n = 0;
        for (pid_t p : tree()) {
            ProcInfo i;
            if (read_proc(p, i) && i.state != 'Z' && i.state != 'X') ++n;
        }
        return n;
    }

    bool stop(double grace_s) override {
        Timer t;
        bool termed = false;
        while (!reap()) {
            const double e = t.elapsed_s();
            if (e > grace_s + 10) return false;  // e.g. a setuid program we may not signal
            const bool force = e >= grace_s;
            if (force || !termed)
                for (pid_t p : tree()) ::kill(p, force ? SIGKILL : SIGTERM);
            termed = true;
            ::usleep(2000);
        }
        return true;
    }

    ProcUsage usage() override {
        reap();
        ProcUsage u = done_;
        for (pid_t p : tree()) {
            ProcInfo i;
            if (read_proc(p, i)) add_usage(u, i.u);
        }
        keep_monotone(u, last_);
        last_ = u;
        return u;
    }

    int exit_code() const override { return exit_code_; }

private:
    // Accounts for and reaps finished children; true when none are left.
    bool reap() {
        for (;;) {
            siginfo_t si{};
            if (::waitid(P_ALL, 0, &si, WEXITED | WNOWAIT | WNOHANG) != 0) return errno == ECHILD;
            if (si.si_pid == 0) return tree().empty();
            if (std::find(others_.begin(), others_.end(), si.si_pid) != others_.end()) {
                ::waitpid(si.si_pid, nullptr, 0);
                continue;
            }
            ProcInfo i;
            int status = 0;
            struct rusage ru{};
            size_t len = 0, ignored = 0;
            const IoCounters before = own_io(len);
            if (::wait4(si.si_pid, &status, 0, &ru) != si.si_pid) continue;
            io_growth(before, own_io(ignored), len).store(i.u);
            auto sec = [](const timeval& tv) { return static_cast<double>(tv.tv_sec) + static_cast<double>(tv.tv_usec) / 1e6; };
            i.u.user_s = sec(ru.ru_utime);  // includes its reaped descendants, like the I/O counters
            i.u.sys_s = sec(ru.ru_stime);
            i.u.major_faults = static_cast<uint64_t>(ru.ru_majflt);
            i.u.minor_faults = static_cast<uint64_t>(ru.ru_minflt);
            i.u.voluntary_ctx = static_cast<uint64_t>(ru.ru_nvcsw);
            i.u.involuntary_ctx = static_cast<uint64_t>(ru.ru_nivcsw);
            i.u.ctx_valid = i.u.faults_split = true;
            i.u.rss = 0;
            i.u.processes = 0;
            // The high-water mark survives exec, so up to our own peak it may be fsbench's memory.
            if (ru.ru_maxrss > own_maxrss_) i.u.largest_rss = static_cast<uint64_t>(ru.ru_maxrss) * 1024;
            add_usage(done_, i.u);
            if (si.si_pid == main_) {
                main_done_ = true;
                exit_code_ = decode_status(status);
            }
        }
    }

    std::vector<pid_t> tree() const {
        std::vector<pid_t> v = others_;  // already listed, so neither they nor their children are entered
        collect_descendants(::getpid(), v);
        v.erase(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(others_.size()));
        return v;
    }

    pid_t main_ = -1;
    int pidfd_ = -1;
    long own_maxrss_ = 0;
    std::vector<pid_t> others_;
    bool main_done_ = false;
    int exit_code_ = -1;
    ProcUsage done_, last_;
};

class AttachedProcess : public AppProcess {
public:
    explicit AttachedProcess(uint64_t pid) : root_(static_cast<pid_t>(pid)) {
        ProcInfo i;
        if (!read_proc(root_, i)) throw std::runtime_error(cat("no process with pid ", pid));
        if (!i.u.io_valid)
            throw std::runtime_error(cat("no permission to read the I/O counters of pid ", pid, "; run fsbench as the same user or as root"));
        for (pid_t p : tree()) {
            ProcInfo c;
            if (read_proc(p, c)) add_usage(base_, c.u);
        }
        usage();
    }
    bool wait(double seconds) override {
        const uint64_t deadline = now_ns() + static_cast<uint64_t>(std::max(0.0, seconds) * 1e9);
        while (!interrupted()) {
            if (gone()) return true;
            uint64_t now = now_ns();
            if (now >= deadline) return false;
            ::usleep(static_cast<useconds_t>(std::min<uint64_t>((deadline - now) / 1000 + 1, 20000)));
        }
        return false;
    }
    unsigned alive() override { return gone() ? 0 : static_cast<unsigned>(tree().size()); }
    bool stop(double) override { return true; }
    ProcUsage usage() override {
        ProcUsage u = lost_;
        std::map<pid_t, ProcInfo> now;
        for (pid_t p : tree()) {
            ProcInfo i;
            if (read_proc(p, i)) now.emplace(p, i);
        }
        // Counters of a finished process move into its parent when that reaps it; keep them
        // ourselves only if the parent is not part of the tree any more.
        for (auto& [p, i] : seen_)
            if (!now.count(p) && !now.count(i.ppid)) {
                i.u.rss = 0;
                i.u.processes = 0;
                add_usage(lost_, i.u);
                add_usage(u, i.u);
            }
        for (auto& [p, i] : now) add_usage(u, i.u);
        seen_ = std::move(now);
        sub_base(u, base_);
        keep_monotone(u, last_);
        last_ = u;
        return u;
    }
    int exit_code() const override { return 0; }

private:
    bool gone() const {
        ProcInfo i;
        return !read_proc(root_, i) || i.state == 'Z' || i.state == 'X';
    }
    std::vector<pid_t> tree() const {
        std::vector<pid_t> v = {root_};
        collect_descendants(root_, v);
        return v;
    }
    pid_t root_;
    ProcUsage base_, lost_, last_;
    std::map<pid_t, ProcInfo> seen_;
};

}  // namespace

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

std::unique_ptr<AppProcess> AppProcess::launch(const LaunchSpec& spec) { return std::make_unique<LaunchedProcess>(spec); }
std::unique_ptr<AppProcess> AppProcess::attach(uint64_t pid) { return std::make_unique<AttachedProcess>(pid); }

fs::path own_executable() { return fs::read_symlink("/proc/self/exe"); }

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

// ---------------------------------------------------------------- disk and system counters

DiskMonitor::DiskMonitor(const fs::path& p) {
    struct stat st{};
    if (::stat(p.c_str(), &st) != 0) return;
    auto try_dev = [&](dev_t dev) {
        std::string dir = cat("/sys/dev/block/", major(dev), ":", minor(dev));
        if (::access((dir + "/stat").c_str(), R_OK) != 0) return false;
        source_ = dir + "/stat";
        std::error_code ec;
        fs::path real = fs::canonical(dir, ec);
        device_ = ec ? cat(major(dev), ":", minor(dev)) : real.filename().string();
        return true;
    };
    if (try_dev(st.st_dev)) return;
    // btrfs, overlayfs and others report an anonymous device number: use the mounted device.
    std::string dev = fs_info(p).device;
    struct stat ds{};
    if (dev.rfind("/dev/", 0) == 0 && ::stat(dev.c_str(), &ds) == 0 && S_ISBLK(ds.st_mode)) try_dev(ds.st_rdev);
}

DiskCounters DiskMonitor::read() const {
    DiskCounters c;
    if (source_.empty()) return c;
    std::istringstream is(slurp(source_));
    uint64_t v[10] = {};  // reads merged sectors ms | writes merged sectors ms | in-flight busy_ms
    for (auto& x : v)
        if (!(is >> x)) return c;
    c.reads = v[0];
    c.read_bytes = v[2] * 512;
    c.read_s = static_cast<double>(v[3]) / 1e3;
    c.writes = v[4];
    c.write_bytes = v[6] * 512;
    c.write_s = static_cast<double>(v[7]) / 1e3;
    c.busy_s = static_cast<double>(v[9]) / 1e3;
    c.valid = true;
    return c;
}

SystemCounters system_counters() {
    SystemCounters c;
    std::istringstream mem(slurp("/proc/meminfo"));
    for (std::string line; std::getline(mem, line);)
        if (line.rfind("MemAvailable:", 0) == 0) {
            c.mem_available = std::strtoull(line.c_str() + 13, nullptr, 10) * 1024;
            break;
        }
    auto stall = [&](const char* what, double& out) {
        std::string s = slurp(std::string("/proc/pressure/") + what);
        auto pos = s.find("total=");  // first line: "some ... total=<us>"
        if (pos == std::string::npos) return false;
        out = static_cast<double>(std::strtoull(s.c_str() + pos + 6, nullptr, 10)) / 1e6;
        return true;
    };
    c.pressure_valid = stall("cpu", c.cpu_stall_s) && stall("io", c.io_stall_s) && stall("memory", c.mem_stall_s);
    return c;
}

bool drop_all_caches() {
    ::sync();
    int fd = ::open("/proc/sys/vm/drop_caches", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = ::write(fd, "3\n", 2) == 2;
    ::close(fd);
    return ok;
}

void install_interrupt_handler() {
    struct sigaction sa{};
    sa.sa_handler = on_signal;  // no SA_RESTART: blocking waits return and notice the flag
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGTERM, &sa, nullptr);
}

bool interrupted() { return g_interrupted != 0; }

}  // namespace fsb::plat

#endif  // __linux__
