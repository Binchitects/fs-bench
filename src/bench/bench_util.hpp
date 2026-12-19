// Shared machinery for benchmarks: a multi-threaded I/O engine with latency capture,
// access distributions, data patterns and a throughput timeline sampler.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <latch>
#include <mutex>
#include <thread>
#include <vector>

#include "framework.hpp"

namespace fsb::bu {

using namespace fsb::plat::open_flags;
using plat::File;

enum class Pattern { SeqRead, SeqWrite, RandRead, RandWrite, Mixed, RevRead, StrideRead };
enum class Dist { Uniform, Zipf, Hotspot };   // random offsets: uniform, Zipf(theta), 90% of I/O to 10% of the file
enum class DataKind { Random, Zeros, Compressible };  // write payload: incompressible, all-zero, ~2:1

struct IoSpec {
    Pattern pattern = Pattern::SeqRead;
    std::vector<fs::path> files;  // one shared file, or one file per thread
    uint64_t span = 0;            // bytes per file (seq: total region; rand: offset range)
    size_t bs = 1 << 20;
    bool direct = false;
    unsigned threads = 1;
    double duration_s = 0;        // random patterns: run time; seq: ignored (one pass)
    int read_pct = 70;            // Mixed only
    Dist dist = Dist::Uniform;
    double zipf_theta = 0.99;
    DataKind data = DataKind::Random;
    uint64_t fsync_every = 0;     // seq writes: fsync after this many bytes per handle (0 = only at the end)
    bool end_fsync = true;        // include a final fsync of written files in the timing
    bool drop_cache_first = true; // buffered reads: evict the file from the page cache first
    uint64_t seed = 0;            // varies random offsets between rounds
};

// IoSpec preset with the round-dependent seed set.
inline IoSpec spec(const BenchContext& ctx, Pattern p) {
    IoSpec s;
    s.pattern = p;
    s.seed = ctx.round;
    return s;
}

inline std::string mode_name(bool dio) { return dio ? "direct" : "buffered"; }

inline std::string size_name(uint64_t b) {
    if (b >= (1ull << 30) && b % (1ull << 30) == 0) return cat(b >> 30, "G");
    if (b >= (1ull << 20) && b % (1ull << 20) == 0) return cat(b >> 20, "M");
    if (b >= 1024 && b % 1024 == 0) return cat(b >> 10, "K");
    return std::to_string(b);
}

// Runs fn(t) on n threads that start simultaneously; returns wall time in ns.
template <typename F>
uint64_t run_threads(unsigned n, F fn) {
    std::latch start(static_cast<std::ptrdiff_t>(n) + 1);
    std::vector<std::thread> ts;
    std::vector<std::exception_ptr> errs(n);
    for (unsigned i = 0; i < n; ++i)
        ts.emplace_back([&, i] {
            start.arrive_and_wait();
            try {
                fn(i);
            } catch (...) {
                errs[i] = std::current_exception();
            }
        });
    Timer t;
    start.arrive_and_wait();
    t.reset();
    for (auto& th : ts) th.join();
    uint64_t ns = t.elapsed_ns();
    for (auto& e : errs)
        if (e) std::rethrow_exception(e);
    return ns;
}

// Samples per-thread progress counters on a background thread and turns them into a
// rate timeline (units per second per interval). Each counter has a single writer.
class RateSampler {
public:
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)  // padding is the point: one cache line per counter
#endif
    struct alignas(64) Counter {
        std::atomic<uint64_t> v{0};
        void add(uint64_t n) { v.store(v.load(std::memory_order_relaxed) + n, std::memory_order_relaxed); }
    };
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    explicit RateSampler(unsigned counters, double interval_s = 0.1)
        : counters_(counters), interval_ns_(static_cast<uint64_t>(interval_s * 1e9)) {}
    ~RateSampler() { stop(); }

    Counter& operator[](unsigned i) { return counters_[i]; }
    double interval_s() const { return static_cast<double>(interval_ns_) / 1e9; }

    void start() {
        start_ns_ = now_ns();
        th_ = std::thread([this] {
            uint64_t prev = 0, prev_ns = start_ns_;
            std::unique_lock<std::mutex> lk(mu_);
            for (uint64_t k = 1;; ++k) {
                const uint64_t due = start_ns_ + k * interval_ns_;
                cv_.wait_for(lk, std::chrono::nanoseconds(due > now_ns() ? due - now_ns() : 0), [&] { return stop_; });
                const uint64_t now = now_ns(), cur = total();
                // A final partial interval counts only if it covers at least 20% of an interval.
                if (!stop_ || now - prev_ns >= interval_ns_ / 5)
                    rates_.push_back(static_cast<double>(cur - prev) * 1e9 / static_cast<double>(now - prev_ns));
                prev = cur;
                prev_ns = now;
                if (stop_) return;
            }
        });
    }

    std::vector<double> stop() {
        if (th_.joinable()) {
            {
                std::lock_guard<std::mutex> lk(mu_);
                stop_ = true;
            }
            cv_.notify_all();
            th_.join();
        }
        return rates_;
    }

private:
    uint64_t total() const {
        uint64_t s = 0;
        for (auto& c : counters_) s += c.v.load(std::memory_order_relaxed);
        return s;
    }
    std::vector<Counter> counters_;
    uint64_t interval_ns_, start_ns_ = 0;
    std::vector<double> rates_;
    std::thread th_;
    std::mutex mu_;
    std::condition_variable cv_;
    bool stop_ = false;
};

// Zipf-distributed ranks over [0, n) (Gray et al., as used by YCSB), scattered over the range
// so that hot blocks are not physically adjacent.
class ZipfGen {
public:
    ZipfGen(uint64_t n, double theta) : n_(std::max<uint64_t>(n, 2)), theta_(theta) {
        for (uint64_t i = 1; i <= n_; ++i) zetan_ += 1.0 / std::pow(static_cast<double>(i), theta_);
        const double zeta2 = 1 + std::pow(0.5, theta_);
        alpha_ = 1 / (1 - theta_);
        eta_ = (1 - std::pow(2.0 / static_cast<double>(n_), 1 - theta_)) / (1 - zeta2 / zetan_);
        half_pow_ = std::pow(0.5, theta_);
    }
    uint64_t next(Rng& rng) const {
        const double u = rng.unit(), uz = u * zetan_;
        uint64_t rank = uz < 1 ? 0 : uz < 1 + half_pow_ ? 1
                                    : static_cast<uint64_t>(static_cast<double>(n_) * std::pow(eta_ * u - eta_ + 1, alpha_));
        rank = std::min(rank, n_ - 1);
        return hash64(&rank, sizeof(rank), 0x21FF) % n_;
    }

private:
    uint64_t n_;
    double theta_, zetan_ = 0, alpha_ = 0, eta_ = 0, half_pow_ = 0;
};

inline std::string dist_name(const IoSpec& s) {
    switch (s.dist) {
        case Dist::Uniform: return "uniform";
        case Dist::Zipf: return cat("zipf ", fmt_fixed(s.zipf_theta, 2));
        case Dist::Hotspot: return "hotspot 90/10";
    }
    return "";
}

inline std::string data_name(DataKind d) {
    switch (d) {
        case DataKind::Random: return "incompressible";
        case DataKind::Zeros: return "zeros";
        case DataKind::Compressible: return "compressible 2:1";
    }
    return "";
}

inline void fill_payload(unsigned char* buf, size_t len, DataKind d, Rng& rng) {
    switch (d) {
        case DataKind::Random: rng.fill(buf, len); break;
        case DataKind::Zeros: std::memset(buf, 0, len); break;
        case DataKind::Compressible:  // first half of every 4 KiB random, second half zero
            for (size_t off = 0; off < len; off += 4096) {
                size_t n = std::min<size_t>(4096, len - off);
                rng.fill(buf + off, std::min<size_t>(2048, n));
                if (n > 2048) std::memset(buf + off + 2048, 0, n - 2048);
            }
            break;
    }
}

inline BenchResult run_io(const IoSpec& s) {
    const bool writes = s.pattern == Pattern::SeqWrite || s.pattern == Pattern::RandWrite || s.pattern == Pattern::Mixed;
    const bool seq = s.pattern == Pattern::SeqRead || s.pattern == Pattern::SeqWrite || s.pattern == Pattern::RevRead ||
                     s.pattern == Pattern::StrideRead;
    const bool per_thread_file = s.files.size() > 1;
    if (!writes && !s.direct && s.drop_cache_first)
        for (auto& f : s.files) plat::drop_file_cache(f);

    unsigned flags = read | (writes ? write : 0u) | (s.direct ? direct : 0u) |
                     (s.pattern == Pattern::SeqRead || s.pattern == Pattern::SeqWrite ? sequential : plat::open_flags::random);
    const uint64_t blocks = std::max<uint64_t>(s.span / s.bs, 1);
    std::vector<LatencyRecorder> lat(s.threads);
    std::vector<uint64_t> ops(s.threads, 0), bytes(s.threads, 0);
    std::vector<File> handles(s.threads);
    for (unsigned t = 0; t < s.threads; ++t) handles[t] = File::open(s.files[per_thread_file ? t : 0], flags);
    std::unique_ptr<ZipfGen> zipf;
    if (!seq && s.dist == Dist::Zipf) zipf = std::make_unique<ZipfGen>(blocks, s.zipf_theta);

    RateSampler sampler(s.threads);
    sampler.start();
    uint64_t ns = run_threads(s.threads, [&](unsigned t) {
        File& f = handles[t];
        AlignedBuffer buf(s.bs);
        Rng rng((0xB00Cull * (t + 1)) ^ (s.seed * 0x9E3779B97F4A7C15ull));
        fill_payload(buf.data(), buf.size(), s.data, rng);
        auto& rec = lat[t];
        rec.reserve(seq ? static_cast<size_t>(blocks / (per_thread_file ? 1 : s.threads) + 1) : 1 << 20);
        uint64_t unsynced = 0;
        auto do_op = [&](bool is_read, uint64_t off) {
            uint64_t t0 = now_ns();
            if (is_read) {
                f.pread(buf.data(), s.bs, off);
            } else {
                if (s.data != DataKind::Zeros)
                    std::memcpy(buf.data(), &off, sizeof(off));  // make every block unique (defeats dedup)
                f.pwrite(buf.data(), s.bs, off);
                if (s.fsync_every && (unsynced += s.bs) >= s.fsync_every) {
                    f.sync();
                    unsynced = 0;
                }
            }
            rec.add(now_ns() - t0);
            ops[t]++;
            bytes[t] += s.bs;
            sampler[t].add(s.bs);
        };
        if (seq) {
            uint64_t first = per_thread_file ? 0 : blocks * t / s.threads;
            uint64_t last = per_thread_file ? blocks : blocks * (t + 1) / s.threads;
            const uint64_t n = last - first;
            for (uint64_t i = 0; i < n; ++i) {
                uint64_t b = first + i;
                if (s.pattern == Pattern::RevRead) b = last - 1 - i;
                if (s.pattern == Pattern::StrideRead) b = first + (i < (n + 1) / 2 ? 2 * i : 2 * (i - (n + 1) / 2) + 1);
                do_op(s.pattern != Pattern::SeqWrite, b * s.bs);
            }
        } else {
            const uint64_t deadline = now_ns() + static_cast<uint64_t>(s.duration_s * 1e9);
            const uint64_t hot = std::max<uint64_t>(blocks / 10, 1);
            while (now_ns() < deadline) {
                bool is_read = s.pattern == Pattern::RandRead ||
                               (s.pattern == Pattern::Mixed && static_cast<int>(rng.below(100)) < s.read_pct);
                uint64_t b = s.dist == Dist::Zipf      ? zipf->next(rng)
                             : s.dist == Dist::Hotspot ? (rng.below(10) < 9 ? rng.below(hot) : hot + rng.below(blocks - hot))
                                                       : rng.below(blocks);
                do_op(is_read, b * s.bs);
            }
        }
    });
    uint64_t sync_ns = 0;
    if (writes && s.end_fsync) {
        Timer t;
        if (per_thread_file)
            for (auto& h : handles) h.sync();
        else
            handles[0].sync();
        sync_ns = t.elapsed_ns();
    }
    BenchResult r;
    r.timeline = sampler.stop();
    r.timeline_interval_s = sampler.interval_s();
    r.seconds = static_cast<double>(ns + sync_ns) / 1e9;
    for (unsigned t = 0; t < s.threads; ++t) {
        r.ops += ops[t];
        r.bytes += bytes[t];
        if (t) lat[0].merge(lat[t]);
    }
    r.has_latency = true;
    r.lat = lat[0].summarize();
    if (sync_ns) r.note = cat("incl. final fsync ", fmt_duration_ns(static_cast<double>(sync_ns)));
    return r;
}

// Times n calls of op(i), one latency sample each, with an op-rate timeline.
template <typename F>
BenchResult time_ops(size_t n, F op) {
    LatencyRecorder rec;
    rec.reserve(n);
    RateSampler sampler(1);
    sampler.start();
    Timer t;
    for (size_t i = 0; i < n; ++i) {
        uint64_t t0 = now_ns();
        op(i);
        rec.add(now_ns() - t0);
        sampler[0].add(1);
    }
    BenchResult r;
    r.seconds = t.elapsed_s();
    r.timeline = sampler.stop();
    r.timeline_interval_s = sampler.interval_s();
    r.ops = n;
    r.has_latency = true;
    r.lat = rec.summarize();
    return r;
}

// Fills a file with incompressible data (not timed).
inline void fill_file(const fs::path& p, uint64_t size, uint64_t seed, bool durable = true) {
    File f = File::open(p, write | create | truncate | sequential);
    AlignedBuffer buf(static_cast<size_t>(std::min<uint64_t>(size ? size : 1, 4 << 20)));
    Rng r(seed);
    for (uint64_t off = 0; off < size; off += buf.size()) {
        size_t n = static_cast<size_t>(std::min<uint64_t>(buf.size(), size - off));
        r.fill(buf.data(), n);
        f.pwrite(buf.data(), n, off);
    }
    if (durable) f.sync();
}

inline std::vector<bool> io_modes(BenchContext& ctx) {
    std::vector<bool> out;
    for (auto& m : ctx.cfg.io_modes) {
        if (m == "buffered") out.push_back(false);
        if (m == "direct") {
            if (ctx.direct_io_supported()) out.push_back(true);
            else ctx.feature("Direct I/O (bench)", "unsupported, skipped");
        }
    }
    return out;
}

// Data span for throughput tests, rounded down to a multiple of `bs`.
inline uint64_t span_for(const BenchContext& ctx, size_t bs) { return std::max<uint64_t>(ctx.cfg.file_size / bs, 1) * bs; }

// Largest configured thread count, at most `cap`.
inline unsigned max_threads(const BenchContext& ctx, unsigned cap = 16) {
    unsigned t = 1;
    for (unsigned x : ctx.cfg.threads) t = std::max(t, std::min(x, cap));
    return t;
}

}  // namespace fsb::bu
