// Process-tree tracking and system counters on Windows.
//
// The application is created suspended, put into a job object and only then resumed, so the job
// accounts for every process it ever starts, however short-lived. Job I/O counters cover all
// ReadFile/WriteFile-style calls (files, pipes, devices); Windows has no per-process count of
// bytes that reached the disk.
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winioctl.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <set>

#include "common.hpp"
#include "platform.hpp"
#include "proc.hpp"

namespace fsb::plat {

namespace {

std::atomic<bool> g_interrupted{false};

BOOL WINAPI on_ctrl(DWORD type) {
    if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT) return FALSE;
    g_interrupted = true;
    return TRUE;
}

[[noreturn]] void throw_last(const std::string& what, DWORD e = GetLastError()) {
    throw std::system_error(static_cast<int>(e), std::system_category(), what);
}

std::wstring to_wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// Quotes one argument so that CommandLineToArgvW and the C runtime split it back unchanged.
std::string quote_arg(const std::string& a) {
    if (!a.empty() && a.find_first_of(" \t\n\v\"") == std::string::npos) return a;
    std::string o = "\"";
    size_t slashes = 0;
    for (char c : a) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        o.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        o += c;
    }
    o.append(slashes * 2, '\\');
    return o + "\"";
}

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    explicit Handle(HANDLE x) : h(x == INVALID_HANDLE_VALUE ? nullptr : x) {}
    Handle(Handle&& o) noexcept : h(o.h) { o.h = nullptr; }
    Handle& operator=(Handle&& o) noexcept {
        std::swap(h, o.h);
        return *this;
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() {
        if (h) CloseHandle(h);
    }
    explicit operator bool() const { return h != nullptr; }
};

double ft_seconds(const FILETIME& f) {
    return static_cast<double>((static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7;
}

uint64_t working_set(HANDLE p, bool peak) {
    PROCESS_MEMORY_COUNTERS m{};
    m.cb = sizeof(m);
    if (!K32GetProcessMemoryInfo(p, &m, sizeof(m))) return 0;
    return peak ? m.PeakWorkingSetSize : m.WorkingSetSize;
}

struct Spawned {
    Handle process, thread;
    DWORD pid = 0;
};

Spawned spawn_suspended(const LaunchSpec& spec) {
    std::string line;
    if (!spec.shell.empty()) {
        line = "cmd.exe /d /s /c \"" + spec.shell + "\"";
    } else {
        if (spec.argv.empty()) throw std::invalid_argument("no command given");
        for (auto& a : spec.argv) line += (line.empty() ? "" : " ") + quote_arg(a);
    }
    std::wstring wline = to_wide(line);
    std::wstring cwd = spec.cwd ? spec.cwd->wstring() : std::wstring();

    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle nul(CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.h;
    si.hStdOutput = spec.show_output ? GetStdHandle(STD_OUTPUT_HANDLE) : nul.h;
    si.hStdError = spec.show_output ? GetStdHandle(STD_ERROR_HANDLE) : nul.h;
    if (spec.show_output) {
        SetHandleInformation(si.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
        SetHandleInformation(si.hStdError, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    }
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, wline.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NEW_PROCESS_GROUP, nullptr,
                        spec.cwd ? cwd.c_str() : nullptr, &si, &pi))
        throw_last("cannot start '" + spec.display() + "'");
    Spawned s;
    s.process = Handle(pi.hProcess);
    s.thread = Handle(pi.hThread);
    s.pid = pi.dwProcessId;
    return s;
}

class LaunchedProcess : public AppProcess {
public:
    explicit LaunchedProcess(const LaunchSpec& spec) : job_(CreateJobObjectW(nullptr, nullptr)) {
        if (!job_) throw_last("CreateJobObject");
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;  // no strays, even if fsbench dies
        SetInformationJobObject(job_.h, JobObjectExtendedLimitInformation, &li, sizeof(li));
        main_ = spawn_suspended(spec);
        if (!AssignProcessToJobObject(job_.h, main_.process.h)) {
            DWORD e = GetLastError();
            TerminateProcess(main_.process.h, 1);
            throw_last("cannot track '" + spec.display() + "'", e);
        }
        ResumeThread(main_.thread.h);
    }
    ~LaunchedProcess() override { TerminateJobObject(job_.h, 1); }

    bool wait(double seconds) override {
        const uint64_t deadline = now_ns() + static_cast<uint64_t>(std::max(0.0, seconds) * 1e9);
        for (;;) {
            uint64_t now = now_ns();
            DWORD ms = now >= deadline ? 0 : static_cast<DWORD>(std::min<uint64_t>((deadline - now + 999999) / 1000000, 100));
            if (WaitForSingleObject(main_.process.h, ms) == WAIT_OBJECT_0) return true;
            if (now_ns() >= deadline || interrupted()) return false;
        }
    }

    unsigned alive() override { return accounting().BasicInfo.ActiveProcesses; }

    bool stop(double grace_s) override {
        if (alive() && grace_s > 0) {
            GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, main_.pid);  // the closest thing to SIGTERM; GUI programs ignore it
            Timer t;
            while (alive() && t.elapsed_s() < grace_s) Sleep(10);
        }
        if (alive()) TerminateJobObject(job_.h, 1);
        Timer t;
        while (alive() && t.elapsed_s() < 10) Sleep(2);
        return alive() == 0;
    }

    ProcUsage usage() override {
        ProcUsage u;
        auto a = accounting();
        u.user_s = static_cast<double>(a.BasicInfo.TotalUserTime.QuadPart) / 1e7;
        u.sys_s = static_cast<double>(a.BasicInfo.TotalKernelTime.QuadPart) / 1e7;
        u.minor_faults = a.BasicInfo.TotalPageFaultCount;
        u.processes = a.BasicInfo.ActiveProcesses;
        u.io_valid = true;
        u.read_bytes = a.IoInfo.ReadTransferCount;
        u.write_bytes = a.IoInfo.WriteTransferCount;
        u.read_calls = a.IoInfo.ReadOperationCount;
        u.write_calls = a.IoInfo.WriteOperationCount;
        std::vector<unsigned char> buf(sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + 1023 * sizeof(ULONG_PTR));
        auto* list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(buf.data());
        if (QueryInformationJobObject(job_.h, JobObjectBasicProcessIdList, list, static_cast<DWORD>(buf.size()), nullptr) ||
            GetLastError() == ERROR_MORE_DATA)
            for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i) {
                Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(list->ProcessIdList[i])));
                if (p) u.rss += working_set(p.h, false);
            }
        u.largest_rss = working_set(main_.process.h, true);  // still available after the process ended
        return u;
    }

    int exit_code() const override {
        DWORD c = 0;
        return GetExitCodeProcess(main_.process.h, &c) ? static_cast<int>(c) : -1;
    }

private:
    JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION accounting() const {
        JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION a{};
        QueryInformationJobObject(job_.h, JobObjectBasicAndIoAccountingInformation, &a, sizeof(a), nullptr);
        return a;
    }
    Handle job_;
    Spawned main_;
};

class AttachedProcess : public AppProcess {
public:
    explicit AttachedProcess(uint64_t pid) : root_(static_cast<DWORD>(pid)) {
        Handle p(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, root_));
        if (!p) throw_last(cat("cannot open process ", pid));
        root_handle_ = std::move(p);
        refresh();
        for (auto& [id, m] : members_) m.base = m.last;
    }
    bool wait(double seconds) override {
        const uint64_t deadline = now_ns() + static_cast<uint64_t>(std::max(0.0, seconds) * 1e9);
        for (;;) {
            uint64_t now = now_ns();
            DWORD ms = now >= deadline ? 0 : static_cast<DWORD>(std::min<uint64_t>((deadline - now + 999999) / 1000000, 100));
            if (WaitForSingleObject(root_handle_.h, ms) == WAIT_OBJECT_0) return true;
            if (now_ns() >= deadline || interrupted()) return false;
        }
    }
    unsigned alive() override { return usage().processes; }
    bool stop(double) override { return true; }
    ProcUsage usage() override {
        refresh();
        ProcUsage u;
        u.io_valid = true;
        for (auto& [id, m] : members_) {
            u.user_s += m.last.user_s - m.base.user_s;
            u.sys_s += m.last.sys_s - m.base.sys_s;
            u.read_bytes += m.last.read_bytes - m.base.read_bytes;
            u.write_bytes += m.last.write_bytes - m.base.write_bytes;
            u.read_calls += m.last.read_calls - m.base.read_calls;
            u.write_calls += m.last.write_calls - m.base.write_calls;
            u.minor_faults += m.last.minor_faults - m.base.minor_faults;
            u.rss += m.last.rss;
            u.processes += m.last.processes;
        }
        return u;
    }
    int exit_code() const override { return 0; }

private:
    struct Member {
        Handle h;  // keeps the final counters readable after the process ends
        ProcUsage base, last;
    };
    void refresh() {
        Handle snap(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
        if (snap) {
            std::multimap<DWORD, DWORD> kids;
            PROCESSENTRY32W e{};
            e.dwSize = sizeof(e);
            for (BOOL ok = Process32FirstW(snap.h, &e); ok; ok = Process32NextW(snap.h, &e))
                kids.emplace(e.th32ParentProcessID, e.th32ProcessID);
            std::vector<DWORD> todo = {root_};
            std::set<DWORD> visited;
            while (!todo.empty()) {
                DWORD id = todo.back();
                todo.pop_back();
                if (!visited.insert(id).second) continue;
                if (!members_.count(id)) {
                    Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, id));
                    if (h) members_[id].h = std::move(h);
                }
                for (auto [it, end] = kids.equal_range(id); it != end; ++it) todo.push_back(it->second);
            }
        }
        for (auto& [id, m] : members_) {
            FILETIME c, x, k, us;
            if (GetProcessTimes(m.h.h, &c, &x, &k, &us)) {
                m.last.sys_s = ft_seconds(k);
                m.last.user_s = ft_seconds(us);
            }
            IO_COUNTERS io{};
            if (GetProcessIoCounters(m.h.h, &io)) {
                m.last.read_bytes = io.ReadTransferCount;
                m.last.write_bytes = io.WriteTransferCount;
                m.last.read_calls = io.ReadOperationCount;
                m.last.write_calls = io.WriteOperationCount;
            }
            PROCESS_MEMORY_COUNTERS pm{};
            pm.cb = sizeof(pm);
            const bool running = WaitForSingleObject(m.h.h, 0) == WAIT_TIMEOUT;
            if (K32GetProcessMemoryInfo(m.h.h, &pm, sizeof(pm))) {
                m.last.minor_faults = pm.PageFaultCount;
                m.last.rss = running ? pm.WorkingSetSize : 0;
            }
            m.last.processes = running ? 1 : 0;
        }
    }
    DWORD root_;
    Handle root_handle_;
    std::map<DWORD, Member> members_;
};

}  // namespace

std::string LaunchSpec::display() const {
    if (!shell.empty()) return shell;
    std::string s;
    for (auto& a : argv) s += (s.empty() ? "" : " ") + quote_arg(a);
    return s;
}

std::unique_ptr<AppProcess> AppProcess::launch(const LaunchSpec& spec) { return std::make_unique<LaunchedProcess>(spec); }
std::unique_ptr<AppProcess> AppProcess::attach(uint64_t pid) { return std::make_unique<AttachedProcess>(pid); }

fs::path own_executable() {
    std::wstring buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    buf.resize(n);
    return fs::path(buf);
}

int run_shell(const std::string& line, const std::optional<fs::path>& cwd, bool show_output) {
    LaunchSpec s;
    s.shell = line;
    s.cwd = cwd;
    s.show_output = show_output;
    Spawned p = spawn_suspended(s);
    ResumeThread(p.thread.h);
    while (WaitForSingleObject(p.process.h, 100) != WAIT_OBJECT_0)
        if (interrupted()) TerminateProcess(p.process.h, 1);
    DWORD c = 0;
    GetExitCodeProcess(p.process.h, &c);
    return static_cast<int>(c);
}

// ---------------------------------------------------------------- disk and system counters

DiskMonitor::DiskMonitor(const fs::path& p) {
    std::string dev = fs_info(p).device;  // \\?\Volume{guid}\ .
    while (!dev.empty() && dev.back() == '\\') dev.pop_back();
    if (dev.empty()) return;
    source_ = dev;
    device_ = dev;
    if (!read().valid) {
        source_.clear();
        device_.clear();
    }
}

DiskCounters DiskMonitor::read() const {
    DiskCounters c;
    if (source_.empty()) return c;
    // No access rights are needed to query performance counters, so this works unprivileged.
    Handle h(CreateFileW(to_wide(source_).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    DISK_PERFORMANCE d{};
    DWORD got = 0;
    if (!h || !DeviceIoControl(h.h, IOCTL_DISK_PERFORMANCE, nullptr, 0, &d, sizeof(d), &got, nullptr)) return c;
    c.reads = d.ReadCount;
    c.writes = d.WriteCount;
    c.read_bytes = static_cast<uint64_t>(d.BytesRead.QuadPart);
    c.write_bytes = static_cast<uint64_t>(d.BytesWritten.QuadPart);
    c.read_s = static_cast<double>(d.ReadTime.QuadPart) / 1e7;
    c.write_s = static_cast<double>(d.WriteTime.QuadPart) / 1e7;
    c.busy_s = static_cast<double>(d.QueryTime.QuadPart - d.IdleTime.QuadPart) / 1e7;
    c.valid = true;
    return c;
}

SystemCounters system_counters() {
    SystemCounters c;
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (GlobalMemoryStatusEx(&m)) c.mem_available = m.ullAvailPhys;
    return c;
}

bool drop_all_caches() { return false; }

void install_interrupt_handler() {
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    timeBeginPeriod(1);  // sampling and probes sleep for a few ms; the default timer ticks every 15.6 ms
}
bool interrupted() { return g_interrupted; }

}  // namespace fsb::plat

#endif  // _WIN32
