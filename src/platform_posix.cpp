// The parts of the platform layer that Linux and macOS share.
#ifndef _WIN32

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "platform.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>

#include "posix_util.hpp"

// Open-file-description locks: known to every macOS kernel fsbench supports, but not to every SDK.
#if defined(__APPLE__) && !defined(F_OFD_SETLK)
#define F_OFD_SETLK 90
#endif

namespace fsb::plat {

// ---------------------------------------------------------------- MappedRegion

MappedRegion::~MappedRegion() { unmap(); }

MappedRegion::MappedRegion(MappedRegion&& o) noexcept
    : addr_(std::exchange(o.addr_, nullptr)), len_(std::exchange(o.len_, 0)) {}

MappedRegion& MappedRegion::operator=(MappedRegion&& o) noexcept {
    if (this != &o) {
        unmap();
        addr_ = std::exchange(o.addr_, nullptr);
        len_ = std::exchange(o.len_, 0);
    }
    return *this;
}

void MappedRegion::flush() {
    if (addr_ && ::msync(addr_, len_, MS_SYNC) != 0)
        throw std::system_error(errno, std::generic_category(), "msync");
}

void MappedRegion::unmap() {
    if (addr_) ::munmap(addr_, len_);
    addr_ = nullptr;
    len_ = 0;
}

// ---------------------------------------------------------------- File

File::~File() { close(); }

File::File(File&& o) noexcept : h_(std::exchange(o.h_, -1)), path_(std::move(o.path_)), flags_(o.flags_) {}

File& File::operator=(File&& o) noexcept {
    if (this != &o) {
        close();
        h_ = std::exchange(o.h_, -1);
        path_ = std::move(o.path_);
        flags_ = o.flags_;
    }
    return *this;
}

bool File::valid() const { return h_ >= 0; }

void File::close() {
    if (h_ >= 0) ::close(h_);
    h_ = -1;
}

File File::open(const fs::path& p, unsigned flags) {
    std::error_code ec;
    File f = open(p, flags, ec);
    if (ec) throw std::system_error(ec, "open '" + path_str(p) + "'");
    return f;
}

File File::open_dir(const fs::path& p, std::error_code& ec) {
    File f;
    int fd = ::open(p.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        ec = errno_ec();
        return f;
    }
    f.h_ = fd;
    f.path_ = p;
    ec.clear();
    return f;
}

size_t File::pread(void* buf, size_t len, uint64_t off) {
    auto* p = static_cast<char*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t r = ::pread(h_, p + done, len - done, static_cast<off_t>(off + done));
        if (r < 0) {
            if (errno == EINTR) continue;
            throw_errno("pread", path_);
        }
        if (r == 0) break;
        done += static_cast<size_t>(r);
    }
    return done;
}

size_t File::pwrite(const void* buf, size_t len, uint64_t off) {
    const auto* p = static_cast<const char*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t r = ::pwrite(h_, p + done, len - done, static_cast<off_t>(off + done));
        if (r < 0) {
            if (errno == EINTR) continue;
            throw_errno("pwrite", path_);
        }
        done += static_cast<size_t>(r);
    }
    return done;
}

size_t File::read(void* buf, size_t len) {
    auto* p = static_cast<char*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t r = ::read(h_, p + done, len - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            throw_errno("read", path_);
        }
        if (r == 0) break;
        done += static_cast<size_t>(r);
    }
    return done;
}

size_t File::write(const void* buf, size_t len) {
    const auto* p = static_cast<const char*>(buf);
    size_t done = 0;
    while (done < len) {
        ssize_t r = ::write(h_, p + done, len - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            throw_errno("write", path_);
        }
        done += static_cast<size_t>(r);
    }
    return done;
}

uint64_t File::seek(int64_t off, int whence) {
    int w = whence == 0 ? SEEK_SET : whence == 1 ? SEEK_CUR : SEEK_END;
    off_t r = ::lseek(h_, off, w);
    if (r < 0) throw_errno("lseek", path_);
    return static_cast<uint64_t>(r);
}

uint64_t File::size() {
    struct stat st;
    if (::fstat(h_, &st) != 0) throw_errno("fstat", path_);
    return static_cast<uint64_t>(st.st_size);
}

void File::truncate(uint64_t n) {
    if (::ftruncate(h_, static_cast<off_t>(n)) != 0) throw_errno("ftruncate", path_);
}

void File::set_sparse(std::error_code& ec) { ec.clear(); }

std::vector<Extent> File::data_ranges(std::error_code& ec) {
    std::vector<Extent> out;
    ec.clear();
    uint64_t end = size();
    off_t pos = 0;
    while (static_cast<uint64_t>(pos) < end) {
        off_t data = ::lseek(h_, pos, SEEK_DATA);
        if (data < 0) {
            if (errno == ENXIO) break;  // no more data
            ec = errno_ec();
            return {};
        }
        off_t hole = ::lseek(h_, data, SEEK_HOLE);
        if (hole < 0) {
            ec = errno_ec();
            return {};
        }
        out.push_back({static_cast<uint64_t>(data), static_cast<uint64_t>(hole - data)});
        pos = hole;
    }
    return out;
}

bool File::try_lock(uint64_t off, uint64_t len, bool exclusive) {
    struct flock fl{};
    fl.l_type = exclusive ? F_WRLCK : F_RDLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = static_cast<off_t>(off);
    fl.l_len = static_cast<off_t>(len);
    if (::fcntl(h_, F_OFD_SETLK, &fl) == 0) return true;
    if (errno == EAGAIN || errno == EACCES) return false;
    throw_errno("fcntl(F_OFD_SETLK)", path_);
}

void File::unlock(uint64_t off, uint64_t len) {
    struct flock fl{};
    fl.l_type = F_UNLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = static_cast<off_t>(off);
    fl.l_len = static_cast<off_t>(len);
    if (::fcntl(h_, F_OFD_SETLK, &fl) != 0) throw_errno("fcntl(F_UNLCK)", path_);
}

MappedRegion File::map(uint64_t off, size_t len, bool writable) {
    int prot = PROT_READ | (writable ? PROT_WRITE : 0);
    void* a = ::mmap(nullptr, len, prot, MAP_SHARED, h_, static_cast<off_t>(off));
    if (a == MAP_FAILED) throw_errno("mmap", path_);
    MappedRegion r;
    r.addr_ = a;
    r.len_ = len;
    return r;
}

void set_file_times(const fs::path& p, int64_t atime_ns, int64_t mtime_ns) {
    auto to_ts = [](int64_t ns) {
        struct timespec ts;
        ts.tv_sec = static_cast<time_t>(ns / 1000000000LL);
        ts.tv_nsec = static_cast<long>(ns % 1000000000LL);
        if (ts.tv_nsec < 0) {
            ts.tv_nsec += 1000000000L;
            ts.tv_sec -= 1;
        }
        return ts;
    };
    struct timespec ts[2] = {to_ts(atime_ns), to_ts(mtime_ns)};
    if (::utimensat(AT_FDCWD, p.c_str(), ts, 0) != 0) throw_errno("utimensat", p);
}

void rename_replace(const fs::path& from, const fs::path& to) {
    if (::rename(from.c_str(), to.c_str()) != 0) throw_errno("rename", from);
}

bool is_privileged() { return ::geteuid() == 0; }

size_t page_size() { return static_cast<size_t>(::sysconf(_SC_PAGESIZE)); }

bool long_paths_enabled() { return true; }

ErrKind classify(const std::error_code& ec) {
    if (!ec) return ErrKind::None;
    return classify_errno(ec.value());
}

void platform_init() {}

fs::path verbatim_path(const fs::path& p) { return p; }

}  // namespace fsb::plat

#endif  // !_WIN32
