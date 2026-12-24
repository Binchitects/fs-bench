// Process-tree tracking and system counters on macOS.
//
// macOS has no child subreaper: a process whose parent ends goes to launchd. The tree is therefore
// followed through parent links and the process group that every launched program starts in.
//
// The kernel adds a child's CPU time, page faults and peak memory to the parent that reaps it, so
// wait4() gives exact totals for those. It does not add disk I/O. That has to be read from each
// process, at the latest between its end and its reaping. A thread waits for the kernel's fork and
// exit events to do so, but often the parent is faster, and launchd always is. So it also reads
// running children every few milliseconds, which limits what can be missed to the last of those
// intervals. Nothing is missed unnoticed: the kernel adds up the lifetimes of reaped children, and
// storage_complete tells whether there is a final reading for all of them.
#ifdef __APPLE__

#include "proc.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <signal.h>
#include <sys/event.h>
#include <sys/mount.h>
#include <sys/proc.h>
#include <sys/proc_info.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <map>
#include <mutex>
#include <thread>

#include "common.hpp"
#include "platform.hpp"
#include "proc_posix.hpp"

namespace fsb::plat {

namespace {

double mach_s(uint64_t t) {
    static const mach_timebase_info_data_t tb = [] {
        mach_timebase_info_data_t x;
        ::mach_timebase_info(&x);
        return x;
    }();
    return static_cast<double>(t) * tb.numer / tb.denom / 1e9;
}

struct ProcState {
    pid_t ppid = 0;
    pid_t pgid = 0;
    bool zombie = false;
};

bool read_state(pid_t pid, ProcState& out) {
    proc_bsdshortinfo b{};
    if (::proc_pidinfo(pid, PROC_PIDT_SHORTBSDINFO, 0, &b, PROC_PIDT_SHORTBSDINFO_SIZE) != PROC_PIDT_SHORTBSDINFO_SIZE) return false;
    out.ppid = static_cast<pid_t>(b.pbsi_ppid);
    out.pgid = static_cast<pid_t>(b.pbsi_pgid);
    out.zombie = b.pbsi_status == SZOMB;
    return true;
}

bool read_rusage(pid_t pid, rusage_info_v4& r) {
    return ::proc_pid_rusage(pid, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&r)) == 0;
}

std::vector<pid_t> list_pids(uint32_t type, pid_t id) {
    std::vector<pid_t> v(64);
    for (;;) {
        const int bytes = ::proc_listpids(type, static_cast<uint32_t>(id), v.data(), static_cast<int>(v.size() * sizeof(pid_t)));
        if (bytes <= 0) return {};
        const size_t n = static_cast<size_t>(bytes) / sizeof(pid_t);
        if (n < v.size()) {
            v.resize(n);
            v.erase(std::remove(v.begin(), v.end(), 0), v.end());
            return v;
        }
        v.resize(v.size() * 4);
    }
}

// Follows a process and its descendants and keeps the last reading of each.
class TreeTracker {
public:
    explicit TreeTracker(bool own_group) : own_group_(own_group), kq_(::kqueue()) {
        struct kevent e;
        EV_SET(&e, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, nullptr);
        ::kevent(kq_, &e, 1, nullptr, 0, nullptr);
    }
    ~TreeTracker() {
        if (thread_.joinable()) {
            struct kevent e;
            EV_SET(&e, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, nullptr);
            ::kevent(kq_, &e, 1, nullptr, 0, nullptr);
            thread_.join();
        }
        ::close(kq_);
    }

    void start(pid_t root) {
        root_ = root;
        scan();
        thread_ = std::thread([this] { loop(); });
    }

    // Looks for new members and reads the counters of all that still run.
    void scan() {
        std::lock_guard lock(mutex_);
        if (own_group_)
            for (pid_t p : list_pids(PROC_PGRP_ONLY, root_)) add(p);
        add(root_);
        for (size_t i = 0; i < members_.size(); ++i)  // grows while it runs
            if (!members_[i].ended) refresh(members_[i]);
    }

    struct Member {
        pid_t pid = 0;
        rusage_info_v4 r{};       // last reading
        uint64_t faults = 0, pageins = 0;
        bool orphan = false;      // its parent ended first, so nobody in the tree inherits its counters
        bool ended = false;       // gone or a zombie
        bool final_reading = false;  // r was taken after the process ended: complete
    };
    template <typename F>
    void each(F&& f) {
        std::lock_guard lock(mutex_);
        for (auto& m : members_) f(m);
    }
    // Final reading of the root, which only its parent (fsbench) may take before reaping it.
    void finish_root() {
        std::lock_guard lock(mutex_);
        for (auto& m : members_)
            if (m.pid == root_) read_last(m, 0);
    }

private:
    Member* find(pid_t pid) {
        for (auto& m : members_)
            if (m.pid == pid && !m.ended) return &m;
        return nullptr;
    }

    void add(pid_t pid) {
        if (find(pid)) return;
        Member m;
        m.pid = pid;
        if (!read_rusage(pid, m.r)) return;
        for (auto& k : members_)  // ended, but not reaped yet
            if (k.pid == pid && k.r.ri_proc_start_abstime == m.r.ri_proc_start_abstime) return;
        struct kevent e;
        EV_SET(&e, pid, EVFILT_PROC, EV_ADD | EV_CLEAR, NOTE_FORK | NOTE_EXIT, 0, nullptr);
        ::kevent(kq_, &e, 1, nullptr, 0, nullptr);
        members_.push_back(m);
        if (m.r.ri_proc_exit_abstime) {
            members_.back().ended = members_.back().final_reading = true;
            return;
        }
        refresh(members_.back());
    }

    void refresh(Member& m) {
        rusage_info_v4 r{};
        const pid_t pid = m.pid;  // add() below may move the members
        if (!read_rusage(pid, r) || r.ri_proc_start_abstime != m.r.ri_proc_start_abstime) {
            m.ended = true;  // the pid is free or belongs to someone else now
            return;
        }
        m.r = r;
        if (r.ri_proc_exit_abstime) {
            m.ended = m.final_reading = true;
            return;
        }
        proc_taskinfo t{};
        if (::proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &t, PROC_PIDTASKINFO_SIZE) == PROC_PIDTASKINFO_SIZE) {
            m.faults = static_cast<uint64_t>(std::max(0, t.pti_faults));
            m.pageins = static_cast<uint64_t>(std::max(0, t.pti_pageins));
        }
        ProcState s;
        if (pid != root_ && read_state(pid, s) && s.ppid <= 1) m.orphan = true;
        for (pid_t c : list_pids(PROC_PPID_ONLY, pid)) add(c);
    }

    // The process is ending: its counters become final once it is a zombie.
    void read_last(Member& m, uint64_t patience_ns) {
        const uint64_t deadline = now_ns() + patience_ns;
        do {
            rusage_info_v4 r{};
            if (read_rusage(m.pid, r) && r.ri_proc_start_abstime == m.r.ri_proc_start_abstime) {
                m.r = r;
                if (r.ri_proc_exit_abstime) {
                    m.final_reading = true;
                    break;
                }
            }
        } while (now_ns() < deadline);
        m.ended = true;
        m.r.ri_resident_size = 0;
    }

    void loop() {
        for (;;) {
            bool children = false;
            each([&](Member& m) { children |= !m.ended && m.pid != root_; });
            struct kevent ev;
            struct timespec poll{0, 5000000};
            const int n = ::kevent(kq_, nullptr, 0, &ev, 1, children ? &poll : nullptr);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 || (n > 0 && ev.filter == EVFILT_USER)) return;
            std::lock_guard lock(mutex_);
            if (n == 0) {
                for (Member& m : members_) {
                    rusage_info_v4 r{};
                    if (!m.ended && m.pid != root_ && read_rusage(m.pid, r) && r.ri_proc_start_abstime == m.r.ri_proc_start_abstime) m.r = r;
                }
                continue;
            }
            const pid_t pid = static_cast<pid_t>(ev.ident);
            if (ev.fflags & NOTE_FORK)
                for (pid_t c : list_pids(PROC_PPID_ONLY, pid)) add(c);
            if (ev.fflags & NOTE_EXIT)
                if (Member* m = find(pid)) read_last(*m, 1000000);
        }
    }

    const bool own_group_;
    const int kq_;
    pid_t root_ = 0;
    std::mutex mutex_;
    std::vector<Member> members_;
    std::thread thread_;
};

// A member's own counters; CPU time and faults with those of its reaped children if `with_children`.
ProcUsage member_usage(const TreeTracker::Member& m, bool with_children) {
    ProcUsage u;
    u.user_s = mach_s(m.r.ri_user_time + (with_children ? m.r.ri_child_user_time : 0));
    u.sys_s = mach_s(m.r.ri_system_time + (with_children ? m.r.ri_child_system_time : 0));
    u.major_faults = m.pageins;
    u.minor_faults = m.faults - std::min(m.faults, m.pageins);
    u.faults_split = true;
    if (!m.ended) {
        u.rss = m.r.ri_resident_size;
        u.processes = 1;
    }
    return u;
}

void add_storage(ProcUsage& u, const TreeTracker::Member& m) {
    u.storage_valid = true;
    u.storage_read += m.r.ri_diskio_bytesread;
    u.storage_write += m.r.ri_logical_writes;
}

class LaunchedProcess : public AppProcess {
public:
    explicit LaunchedProcess(const LaunchSpec& spec) : tree_(true) {
        main_ = spawn(spec);
        kq_ = ::kqueue();
        struct kevent e;
        EV_SET(&e, main_, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
        ::kevent(kq_, &e, 1, nullptr, 0, nullptr);
        tree_.start(main_);
    }
    ~LaunchedProcess() override {
        LaunchedProcess::stop(0);
        ::close(kq_);
    }

    bool wait(double seconds) override {
        const uint64_t deadline = now_ns() + static_cast<uint64_t>(std::max(0.0, seconds) * 1e9);
        for (;;) {
            if (reap()) return true;
            const uint64_t now = now_ns();
            if (now >= deadline || interrupted()) return false;
            const uint64_t left = std::min<uint64_t>(deadline - now, 100000000);
            struct timespec ts{0, static_cast<long>(std::min<uint64_t>(left, 999999999))};
            struct kevent ev;
            // Wakes the moment the main process ends; it can be reaped very shortly after.
            if (::kevent(kq_, nullptr, 0, &ev, 1, &ts) > 0)
                for (Timer t; !reap() && t.elapsed_s() < 0.05;) ::usleep(50);
        }
    }

    unsigned alive() override {
        reap();
        tree_.scan();
        unsigned n = 0;
        tree_.each([&](auto& m) { n += !m.ended; });
        return n;
    }

    bool stop(double grace_s) override {
        Timer t;
        bool termed = false;
        while (alive() > 0 || !done_) {
            const double e = t.elapsed_s();
            if (e > grace_s + 10) return false;  // e.g. a setuid program we may not signal
            const bool force = e >= grace_s;
            if (force || !termed) tree_.each([&](auto& m) {
                    if (!m.ended) ::kill(m.pid, force ? SIGKILL : SIGTERM);
                });
            termed = true;
            ::usleep(2000);
        }
        return true;
    }

    ProcUsage usage() override {
        reap();
        tree_.scan();
        ProcUsage u = main_usage_;  // once it is reaped: exact, with every child that was waited for
        double reaped_life = main_child_life_, seen_life = 0;
        tree_.each([&](auto& m) {
            add_storage(u, m);
            const bool is_main = m.pid == main_;
            if (m.orphan) {
                add_usage(u, member_usage(m, true));
                reaped_life += mach_s(m.r.ri_child_elapsed_abstime);
            } else if (!m.ended && !(is_main && done_)) {
                add_usage(u, member_usage(m, true));
            }
            if (!is_main && !m.orphan && m.final_reading) seen_life += mach_s(m.r.ri_proc_exit_abstime - m.r.ri_proc_start_abstime);
            // An orphan's last reading is final only if it was caught before launchd reaped it.
            if (m.orphan && m.ended && !m.final_reading) u.storage_complete = false;
        });
        if (done_ && seen_life < reaped_life * 0.999 - 1e-5) u.storage_complete = false;
        keep_monotone(u, last_);
        last_ = u;
        return u;
    }

    int exit_code() const override { return exit_code_; }

private:
    // Takes the final readings of the main process and reaps it; true once that has happened.
    bool reap() {
        if (done_) return true;
        siginfo_t si{};
        if (::waitid(P_PID, static_cast<id_t>(main_), &si, WEXITED | WNOWAIT | WNOHANG) != 0 || si.si_pid != main_) return false;
        tree_.scan();
        tree_.finish_root();
        tree_.each([&](auto& m) {
            if (m.pid == main_) main_child_life_ = mach_s(m.r.ri_child_elapsed_abstime);
        });
        int status = 0;
        struct rusage ru{};
        if (::wait4(main_, &status, 0, &ru) != main_) return false;
        auto sec = [](const timeval& tv) { return static_cast<double>(tv.tv_sec) + static_cast<double>(tv.tv_usec) / 1e6; };
        ProcUsage& u = main_usage_;
        u.user_s = sec(ru.ru_utime);
        u.sys_s = sec(ru.ru_stime);
        u.major_faults = static_cast<uint64_t>(ru.ru_majflt);
        u.minor_faults = static_cast<uint64_t>(ru.ru_minflt);
        u.voluntary_ctx = static_cast<uint64_t>(ru.ru_nvcsw);
        u.involuntary_ctx = static_cast<uint64_t>(ru.ru_nivcsw);
        u.ctx_valid = u.faults_split = true;
        u.largest_rss = static_cast<uint64_t>(ru.ru_maxrss);  // bytes, unlike on Linux
        exit_code_ = decode_status(status);
        done_ = true;
        return true;
    }

    TreeTracker tree_;
    pid_t main_ = -1;
    int kq_ = -1;
    bool done_ = false;
    int exit_code_ = -1;
    double main_child_life_ = 0;
    ProcUsage main_usage_, last_;
};

class AttachedProcess : public AppProcess {
public:
    explicit AttachedProcess(uint64_t pid) : root_(static_cast<pid_t>(pid)), tree_(false) {
        ProcState s;
        rusage_info_v4 r{};
        if (pid > INT_MAX || !read_state(root_, s)) throw std::runtime_error(cat("no process with pid ", pid));
        if (!read_rusage(root_, r))
            throw std::runtime_error(cat("no permission to read the counters of pid ", pid, "; run fsbench as the same user or as root"));
        tree_.start(root_);
        base_ = total();
    }
    bool wait(double seconds) override {
        const uint64_t deadline = now_ns() + static_cast<uint64_t>(std::max(0.0, seconds) * 1e9);
        while (!interrupted()) {
            if (alive() == 0) return true;
            const uint64_t now = now_ns();
            if (now >= deadline) return false;
            ::usleep(static_cast<useconds_t>(std::min<uint64_t>((deadline - now) / 1000 + 1, 20000)));
        }
        return false;
    }
    unsigned alive() override {
        tree_.scan();
        unsigned n = 0;
        bool root = false;
        tree_.each([&](auto& m) {
            n += !m.ended;
            root |= m.pid == root_ && !m.ended;
        });
        return root ? n : 0;
    }
    bool stop(double) override { return true; }
    ProcUsage usage() override {
        tree_.scan();
        ProcUsage u = total();
        sub_base(u, base_);
        keep_monotone(u, last_);
        last_ = u;
        return u;
    }
    int exit_code() const override { return 0; }

private:
    // Sums what each process did itself, so that nothing depends on who reaps whom.
    ProcUsage total() {
        ProcUsage u;
        tree_.each([&](auto& m) {
            add_usage(u, member_usage(m, false));
            add_storage(u, m);
            if (m.ended && !m.final_reading) u.storage_complete = false;
        });
        return u;
    }

    pid_t root_;
    TreeTracker tree_;
    ProcUsage base_, last_;
};

long cf_number(CFDictionaryRef d, CFStringRef key) {
    int64_t v = 0;
    auto n = static_cast<CFNumberRef>(CFDictionaryGetValue(d, key));
    if (n) CFNumberGetValue(n, kCFNumberSInt64Type, &v);
    return static_cast<long>(v);
}

}  // namespace

std::unique_ptr<AppProcess> AppProcess::launch(const LaunchSpec& spec) { return std::make_unique<LaunchedProcess>(spec); }
std::unique_ptr<AppProcess> AppProcess::attach(uint64_t pid) { return std::make_unique<AttachedProcess>(pid); }

fs::path own_executable() {
    uint32_t size = 0;
    ::_NSGetExecutablePath(nullptr, &size);
    std::string s(size, '\0');
    ::_NSGetExecutablePath(s.data(), &size);
    return fs::canonical(s.c_str());
}

// ---------------------------------------------------------------- disk and system counters

// Walks from the volume (e.g. disk3s5) up to the driver of the physical disk that holds it.
DiskMonitor::DiskMonitor(const fs::path& p) {
    struct statfs s;
    if (::statfs(p.c_str(), &s) != 0) return;
    const std::string dev = s.f_mntfromname;
    if (dev.rfind("/dev/", 0) != 0) return;
    io_registry_entry_t e = ::IOServiceGetMatchingService(MACH_PORT_NULL, ::IOBSDNameMatching(MACH_PORT_NULL, 0, dev.c_str() + 5));
    while (e) {
        if (::IOObjectConformsTo(e, "IOBlockStorageDriver")) {
            uint64_t id = 0;
            if (::IORegistryEntryGetRegistryEntryID(e, &id) == KERN_SUCCESS) source_ = std::to_string(id);
            ::IOObjectRelease(e);
            break;
        }
        if (CFTypeRef name = ::IORegistryEntryCreateCFProperty(e, CFSTR(kIOBSDNameKey), kCFAllocatorDefault, 0)) {
            char buf[64];
            if (CFGetTypeID(name) == CFStringGetTypeID() &&
                CFStringGetCString(static_cast<CFStringRef>(name), buf, sizeof(buf), kCFStringEncodingUTF8))
                device_ = buf;  // the last one below the driver is the whole disk
            CFRelease(name);
        }
        io_registry_entry_t parent = 0;
        const kern_return_t rc = ::IORegistryEntryGetParentEntry(e, kIOServicePlane, &parent);
        ::IOObjectRelease(e);
        e = rc == KERN_SUCCESS ? parent : 0;
    }
    if (source_.empty() || !read().valid) {
        source_.clear();
        device_.clear();
    }
}

DiskCounters DiskMonitor::read() const {
    DiskCounters c;
    if (source_.empty()) return c;
    // Looking the driver up by its id takes a while; it stays the same during a run.
    thread_local std::string cached_id;
    thread_local io_registry_entry_t driver = 0;
    if (cached_id != source_) {
        if (driver) ::IOObjectRelease(driver);
        driver = ::IOServiceGetMatchingService(MACH_PORT_NULL, ::IORegistryEntryIDMatching(std::stoull(source_)));
        cached_id = source_;
    }
    if (!driver) return c;
    CFTypeRef stats = ::IORegistryEntryCreateCFProperty(driver, CFSTR("Statistics"), kCFAllocatorDefault, 0);
    if (!stats) return c;
    if (CFGetTypeID(stats) == CFDictionaryGetTypeID()) {
        auto d = static_cast<CFDictionaryRef>(stats);
        c.reads = static_cast<uint64_t>(cf_number(d, CFSTR("Operations (Read)")));
        c.writes = static_cast<uint64_t>(cf_number(d, CFSTR("Operations (Write)")));
        c.read_bytes = static_cast<uint64_t>(cf_number(d, CFSTR("Bytes (Read)")));
        c.write_bytes = static_cast<uint64_t>(cf_number(d, CFSTR("Bytes (Write)")));
        c.read_s = static_cast<double>(cf_number(d, CFSTR("Total Time (Read)"))) / 1e9;
        c.write_s = static_cast<double>(cf_number(d, CFSTR("Total Time (Write)"))) / 1e9;
        c.busy_valid = false;  // only the sum over overlapping requests is known
        c.valid = true;
    }
    CFRelease(stats);
    return c;
}

SystemCounters system_counters() {
    SystemCounters c;
    static const host_t host = ::mach_host_self();
    vm_statistics64_data_t vm{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    uint64_t total = 0;
    size_t len = sizeof(total);
    if (::sysctlbyname("hw.memsize", &total, &len, nullptr, 0) != 0 ||
        ::host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm), &count) != KERN_SUCCESS)
        return c;
    // As Activity Monitor counts: used = programs' own memory + wired + compressed; caches can be reclaimed.
    const uint64_t internal = vm.internal_page_count - std::min(vm.internal_page_count, vm.purgeable_count);
    const uint64_t used = (internal + vm.wire_count + vm.compressor_page_count) * page_size();
    c.mem_available = total - std::min(total, used);
    return c;
}

bool drop_all_caches() {
    if (!is_privileged()) return false;
    return run_shell("/usr/sbin/purge", {}, false) == 0;
}

}  // namespace fsb::plat

#endif  // __APPLE__
