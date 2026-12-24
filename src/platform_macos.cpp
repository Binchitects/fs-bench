// macOS implementation of the platform layer (what platform_posix.cpp does not cover).
#ifdef __APPLE__

#include "platform.hpp"

#include <copyfile.h>
#include <dirent.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <sys/attr.h>
#include <sys/clonefile.h>
#include <sys/event.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <set>

#include "common.hpp"
#include "posix_util.hpp"

namespace fsb::plat {

namespace {

int64_t ts_ns(const struct timespec& t) { return static_cast<int64_t>(t.tv_sec) * 1000000000LL + t.tv_nsec; }

FileStat from_stat(const struct stat& s) {
    FileStat st;
    st.size = static_cast<uint64_t>(s.st_size);
    st.allocated = static_cast<uint64_t>(s.st_blocks) * 512ull;
    st.nlink = s.st_nlink;
    st.device = static_cast<uint64_t>(s.st_dev);
    st.inode = s.st_ino;
    st.atime_ns = ts_ns(s.st_atimespec);
    st.mtime_ns = ts_ns(s.st_mtimespec);
    st.ctime_ns = ts_ns(s.st_ctimespec);
    if (s.st_birthtimespec.tv_sec > 0) st.btime_ns = ts_ns(s.st_birthtimespec);  // 0 or -1: not recorded
    st.is_dir = S_ISDIR(s.st_mode);
    st.is_regular = S_ISREG(s.st_mode);
    st.is_symlink = S_ISLNK(s.st_mode);
    st.mode = s.st_mode & 07777;
    return st;
}

// fsync() on macOS leaves the data in the drive's volatile cache. F_FULLFSYNC flushes that too,
// which is what fsync() does on Linux. Network and some foreign filesystems only offer fsync().
int full_sync(int fd) {
    if (::fcntl(fd, F_FULLFSYNC) == 0) return 0;
    return ::fsync(fd);
}

// There is no posix_fadvise(). Invalidating a mapping drops its clean pages from the cache;
// mincore() then tells whether that worked.
bool evict(int fd) {
    ::fsync(fd);
    struct stat st;
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (st.st_size == 0) return true;
    const size_t page = page_size();
    const uint64_t size = static_cast<uint64_t>(st.st_size), window = 1ull << 30;
    uint64_t resident = 0;
    for (uint64_t off = 0; off < size; off += window) {
        const size_t len = static_cast<size_t>(std::min(window, size - off));
        void* m = ::mmap(nullptr, len, PROT_READ, MAP_SHARED, fd, static_cast<off_t>(off));
        if (m == MAP_FAILED) return false;
        bool ok = ::msync(m, len, MS_INVALIDATE) == 0;
        std::vector<char> in_core((len + page - 1) / page);
        ok = ok && ::mincore(m, len, in_core.data()) == 0;
        ::munmap(m, len);
        if (!ok) return false;
        resident += static_cast<uint64_t>(std::count_if(in_core.begin(), in_core.end(), [](char c) { return c & MINCORE_INCORE; }));
    }
    return resident * page <= size / 50;
}

std::string sysctl_string(const char* name) {
    size_t len = 0;
    if (::sysctlbyname(name, nullptr, &len, nullptr, 0) != 0 || len == 0) return {};
    std::string s(len, '\0');
    if (::sysctlbyname(name, s.data(), &len, nullptr, 0) != 0) return {};
    return s.c_str();
}

}  // namespace

// ---------------------------------------------------------------- File

File File::open(const fs::path& p, unsigned flags, std::error_code& ec) {
    namespace of = open_flags;
    int oflags = O_CLOEXEC;
    if ((flags & of::read) && (flags & (of::write | of::append))) oflags |= O_RDWR;
    else if (flags & (of::write | of::append)) oflags |= O_WRONLY;
    else oflags |= O_RDONLY;
    if (flags & of::create) oflags |= O_CREAT;
    if (flags & of::exclusive) oflags |= O_EXCL;
    if (flags & of::truncate) oflags |= O_TRUNC;
    if (flags & of::append) oflags |= O_APPEND;
    if (flags & of::sync) oflags |= O_SYNC;
    if (flags & of::dsync) oflags |= O_DSYNC;

    File f;
    int fd;
    do {
        fd = ::open(p.c_str(), oflags, 0644);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) {
        ec = errno_ec();
        return f;
    }
    f.h_ = fd;
    f.path_ = p;
    f.flags_ = flags;
    // The nearest thing to O_DIRECT: transfers bypass the cache, unless the data is already in it.
    if ((flags & of::direct) && ::fcntl(fd, F_NOCACHE, 1) != 0) {
        ec = errno_ec();
        f.close();
        return f;
    }
    if (flags & of::random) ::fcntl(fd, F_RDAHEAD, 0);
    ec.clear();
    return f;
}

File File::open_temp_anonymous(const fs::path&, std::error_code& ec) {
    ec = errno_ec(ENOTSUP);  // no O_TMPFILE
    return {};
}

void File::link_to(const fs::path&, std::error_code& ec) { ec = errno_ec(ENOTSUP); }

void File::sync() {
    if (full_sync(h_) != 0) throw_errno("fsync", path_);
}

void File::datasync() { sync(); }  // no fdatasync()

FileStat File::stat() {
    struct stat s;
    if (::fstat(h_, &s) != 0) throw_errno("fstat", path_);
    return from_stat(s);
}

void File::preallocate(uint64_t off, uint64_t len, std::error_code& ec) {
    // Reserves space after what is allocated already.
    const uint64_t have = stat().allocated, want = off + len;
    ec.clear();
    if (have >= want) return;
    fstore_t st{};
    st.fst_flags = F_ALLOCATEALL;
    st.fst_posmode = F_PEOFPOSMODE;
    st.fst_length = static_cast<off_t>(want - have);
    if (::fcntl(h_, F_PREALLOCATE, &st) != 0) ec = errno_ec();
}

void File::punch_hole(uint64_t off, uint64_t len, std::error_code& ec) {
    fpunchhole_t h{};
    h.fp_offset = static_cast<off_t>(off);
    h.fp_length = static_cast<off_t>(len);
    if (::fcntl(h_, F_PUNCHHOLE, &h) != 0) ec = errno_ec();
    else ec.clear();
}

bool File::drop_cache() { return evict(h_); }

// ---------------------------------------------------------------- path operations

FileStat stat_path(const fs::path& p, bool follow) {
    struct stat s;
    if ((follow ? ::stat(p.c_str(), &s) : ::lstat(p.c_str(), &s)) != 0) throw_errno("stat", p);
    return from_stat(s);
}

void rename_noreplace(const fs::path& from, const fs::path& to, std::error_code& ec) {
    if (::renamex_np(from.c_str(), to.c_str(), RENAME_EXCL) != 0) ec = errno_ec();
    else ec.clear();
}

void rename_exchange(const fs::path& a, const fs::path& b, std::error_code& ec) {
    if (::renamex_np(a.c_str(), b.c_str(), RENAME_SWAP) != 0) ec = errno_ec();
    else ec.clear();
}

// macOS has no in-kernel copy between files other than cloning; copyfile() is the system's copy
// routine, with buffer sizes chosen for the volume.
void copy_kernel(const fs::path& src, const fs::path& dst) {
    if (::copyfile(src.c_str(), dst.c_str(), nullptr, COPYFILE_DATA) != 0) throw_errno("copyfile", src);
}

void copy_reflink(const fs::path& src, const fs::path& dst, std::error_code& ec) {
    if (::unlink(dst.c_str()) != 0 && errno != ENOENT) {  // clonefile() never overwrites
        ec = errno_ec();
        return;
    }
    if (::clonefile(src.c_str(), dst.c_str(), 0) != 0) ec = errno_ec();
    else ec.clear();
}

// ---------------------------------------------------------------- xattrs

void xattr_set(const fs::path& p, const std::string& name, const std::string& value, std::error_code& ec) {
    if (::setxattr(p.c_str(), name.c_str(), value.data(), value.size(), 0, 0) != 0) ec = errno_ec();
    else ec.clear();
}

std::string xattr_get(const fs::path& p, const std::string& name, std::error_code& ec) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        ssize_t n = ::getxattr(p.c_str(), name.c_str(), nullptr, 0, 0, 0);
        if (n < 0) {
            ec = errno_ec();
            return {};
        }
        std::string v(static_cast<size_t>(n), '\0');
        ssize_t m = ::getxattr(p.c_str(), name.c_str(), v.data(), v.size(), 0, 0);
        if (m >= 0) {
            v.resize(static_cast<size_t>(m));
            ec.clear();
            return v;
        }
        if (errno != ERANGE) {
            ec = errno_ec();
            return {};
        }
    }
    ec = errno_ec(ERANGE);
    return {};
}

std::vector<std::string> xattr_list(const fs::path& p, std::error_code& ec) {
    ssize_t n = ::listxattr(p.c_str(), nullptr, 0, 0);
    if (n < 0) {
        ec = errno_ec();
        return {};
    }
    std::string buf(static_cast<size_t>(n) + 1, '\0');
    n = ::listxattr(p.c_str(), buf.data(), buf.size(), 0);
    if (n < 0) {
        ec = errno_ec();
        return {};
    }
    std::vector<std::string> out;
    for (size_t i = 0; i < static_cast<size_t>(n);) {
        out.emplace_back(buf.c_str() + i);
        i += out.back().size() + 1;
    }
    ec.clear();
    return out;
}

void xattr_remove(const fs::path& p, const std::string& name, std::error_code& ec) {
    if (::removexattr(p.c_str(), name.c_str(), 0) != 0) ec = errno_ec();
    else ec.clear();
}

std::string xattr_backend() { return "extended attributes"; }

bool drop_file_cache(const fs::path& p) {
    int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    bool ok = evict(fd);
    ::close(fd);
    return ok;
}

bool sync_filesystem(const fs::path& p) {
    return ::sync_volume_np(p.c_str(), SYNC_VOLUME_FULLSYNC | SYNC_VOLUME_WAIT) == 0;
}

// ---------------------------------------------------------------- DirWatcher

// kqueue reports that a directory changed but not how, so the listings are compared.
struct DirWatcher::Impl {
    int kq = -1, dir = -1;
    fs::path path;
    std::set<std::string> names;

    std::set<std::string> list() const {
        std::set<std::string> out;
        std::error_code ec;
        for (auto it = fs::directory_iterator(path, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
            out.insert(path_str(it->path().filename()));
        return out;
    }
};

DirWatcher::DirWatcher() : impl_(std::make_unique<Impl>()) {}

DirWatcher::~DirWatcher() {
    if (impl_->kq >= 0) ::close(impl_->kq);
    if (impl_->dir >= 0) ::close(impl_->dir);
}

void DirWatcher::start(const fs::path& dir, std::error_code& ec) {
    impl_->path = dir;
    impl_->dir = ::open(dir.c_str(), O_EVTONLY | O_CLOEXEC);
    impl_->kq = ::kqueue();
    struct kevent e;
    EV_SET(&e, impl_->dir, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_EXTEND | NOTE_LINK | NOTE_RENAME | NOTE_DELETE, 0, nullptr);
    if (impl_->dir < 0 || impl_->kq < 0 || ::kevent(impl_->kq, &e, 1, nullptr, 0, nullptr) != 0) {
        ec = errno_ec();
        return;
    }
    impl_->names = impl_->list();
    ec.clear();
}

std::vector<std::string> DirWatcher::wait(int timeout_ms) {
    std::vector<std::string> changed;
    struct timespec ts{timeout_ms / 1000, (timeout_ms % 1000) * 1000000L};
    struct kevent e;
    if (impl_->kq < 0 || ::kevent(impl_->kq, nullptr, 0, &e, 1, &ts) <= 0) return changed;
    auto now = impl_->list();
    std::set_symmetric_difference(now.begin(), now.end(), impl_->names.begin(), impl_->names.end(), std::back_inserter(changed));
    impl_->names = std::move(now);
    return changed;
}

// ---------------------------------------------------------------- introspection

FsInfo fs_info(const fs::path& p) {
    FsInfo info;
    struct statfs s;
    if (::statfs(p.c_str(), &s) != 0) return info;
    info.type = s.f_fstypename;
    info.device = s.f_mntfromname;
    info.mount_point = s.f_mntonname;
    info.block_size = s.f_bsize;
    info.total_bytes = s.f_blocks * s.f_bsize;
    info.free_bytes = s.f_bfree * s.f_bsize;
    info.avail_bytes = s.f_bavail * s.f_bsize;
    info.total_inodes = s.f_files;
    info.free_inodes = s.f_ffree;
    if (long n = ::pathconf(p.c_str(), _PC_NAME_MAX); n > 0) info.max_name_len = static_cast<uint64_t>(n);
    info.features.push_back(s.f_flags & MNT_RDONLY ? "ro" : "rw");
    for (auto [flag, name] : {std::pair<uint32_t, const char*>{MNT_LOCAL, "local"},
                              {MNT_JOURNALED, "journaled"},
                              {MNT_ROOTFS, "root"},
                              {MNT_SYNCHRONOUS, "sync"},
                              {MNT_ASYNC, "async"},
                              {MNT_NOATIME, "noatime"},
                              {MNT_NOSUID, "nosuid"},
                              {MNT_NOEXEC, "noexec"},
                              {MNT_NODEV, "nodev"},
                              {MNT_CPROTECT, "protected"},
                              {MNT_QUARANTINE, "quarantine"},
                              {MNT_DONTBROWSE, "nobrowse"}})
        if (s.f_flags & flag) info.features.push_back(name);
    // What the volume can do, as far as it says so itself.
    struct {
        uint32_t length;
        vol_capabilities_attr_t caps;
    } __attribute__((aligned(4), packed)) buf{};
    struct attrlist al{};
    al.bitmapcount = ATTR_BIT_MAP_COUNT;
    al.volattr = ATTR_VOL_INFO | ATTR_VOL_CAPABILITIES;
    if (::getattrlist(s.f_mntonname, &al, &buf, sizeof(buf), 0) == 0) {
        const uint32_t format = buf.caps.capabilities[VOL_CAPABILITIES_FORMAT] & buf.caps.valid[VOL_CAPABILITIES_FORMAT];
        const uint32_t iface = buf.caps.capabilities[VOL_CAPABILITIES_INTERFACES] & buf.caps.valid[VOL_CAPABILITIES_INTERFACES];
        if (format & VOL_CAP_FMT_CASE_SENSITIVE) info.features.push_back("case_sensitive");
        if (format & VOL_CAP_FMT_CASE_PRESERVING) info.features.push_back("case_preserving");
        if (format & VOL_CAP_FMT_SPARSE_FILES) info.features.push_back("sparse_files");
        if (iface & VOL_CAP_INT_CLONE) info.features.push_back("clones");
        if (iface & VOL_CAP_INT_SNAPSHOT) info.features.push_back("snapshots");
    }
    for (auto& f : info.features) info.mount_options += (info.mount_options.empty() ? "" : ",") + f;
    return info;
}

SystemInfo system_info() {
    SystemInfo si;
    struct utsname u{};
    if (::uname(&u) == 0) {
        si.kernel = std::string(u.sysname) + " " + u.release + " " + u.machine;
        si.hostname = u.nodename;
    }
    const std::string version = sysctl_string("kern.osproductversion"), build = sysctl_string("kern.osversion");
    si.os = "macOS" + (version.empty() ? "" : " " + version) + (build.empty() ? "" : " (" + build + ")");
    si.cpu = sysctl_string("machdep.cpu.brand_string");
    if (si.cpu.empty()) si.cpu = "unknown";
    si.cpu_count = static_cast<unsigned>(::sysconf(_SC_NPROCESSORS_ONLN));
    uint64_t mem = 0;
    size_t len = sizeof(mem);
    if (::sysctlbyname("hw.memsize", &mem, &len, nullptr, 0) == 0) si.ram_bytes = mem;
    si.privileged = is_privileged();
    return si;
}

CpuTimes cpu_times() {
    CpuTimes c;
    host_cpu_load_info_data_t load{};
    mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
    static const host_t host = ::mach_host_self();
    if (::host_statistics(host, HOST_CPU_LOAD_INFO, reinterpret_cast<host_info_t>(&load), &count) != KERN_SUCCESS) return c;
    const double tick = static_cast<double>(::sysconf(_SC_CLK_TCK));
    for (int i = 0; i < CPU_STATE_MAX; ++i) {
        c.total_s += load.cpu_ticks[i] / tick;
        if (i != CPU_STATE_IDLE) c.busy_s += load.cpu_ticks[i] / tick;
    }
    struct rusage ru{};
    ::getrusage(RUSAGE_SELF, &ru);
    c.self_s = static_cast<double>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) +
               static_cast<double>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
    c.valid = true;
    return c;
}

size_t direct_io_alignment(const fs::path&) { return 4096; }

const char* platform_name() { return "macos"; }

}  // namespace fsb::plat

#endif  // __APPLE__
