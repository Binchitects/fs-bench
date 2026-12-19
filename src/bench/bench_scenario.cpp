// Application workload scenarios: mixes of file operations modelled on filebench's
// fileserver / webserver / varmail personalities, and an OLTP database pattern.
#include <cmath>
#include <cstring>

#include "bench_util.hpp"

namespace fsb {
using namespace bu;

namespace {

// Size drawn from an exponential distribution with the given mean, in [512, 8 x mean].
size_t draw_size(Rng& rng, size_t mean) {
    double v = -std::log(1 - rng.unit()) * static_cast<double>(mean);
    return std::clamp<size_t>(static_cast<size_t>(v), 512, mean * 8);
}

// The files one thread works on, and which of them currently exist.
struct FileSet {
    std::vector<fs::path> paths;
    std::vector<char> exists;

    size_t pick(Rng& rng, bool present) const {
        for (int tries = 0; tries < 64; ++tries) {
            size_t i = rng.below(paths.size());
            if (static_cast<bool>(exists[i]) == present) return i;
        }
        for (size_t i = 0; i < paths.size(); ++i)
            if (static_cast<bool>(exists[i]) == present) return i;
        throw std::runtime_error("file set has no file in the requested state");
    }
};

// Runs `iteration(thread, rng, step)` on `threads` threads until the duration ends. `step(i, bytes, fn)`
// times fn as one operation of step i. Emits an overall result plus one result per step.
template <typename Iter>
void run_mix(BenchContext& ctx, const std::string& name, const std::string& params, unsigned threads,
             const std::vector<std::string>& steps, Iter iteration) {
    std::vector<std::vector<LatencyRecorder>> rec(threads, std::vector<LatencyRecorder>(steps.size()));
    std::vector<uint64_t> bytes(threads, 0);
    RateSampler sampler(threads);
    sampler.start();
    const uint64_t deadline = now_ns() + static_cast<uint64_t>(ctx.cfg.duration_s * 1e9);
    uint64_t ns = run_threads(threads, [&](unsigned t) {
        Rng rng((ctx.round * 0x9E3779B97F4A7C15ull) ^ (t + 1));
        auto step = [&](size_t i, uint64_t b, auto&& fn) {
            uint64_t t0 = now_ns();
            fn();
            rec[t][i].add(now_ns() - t0);
            bytes[t] += b;
            sampler[t].add(1);
        };
        while (now_ns() < deadline) iteration(t, rng, step);
    });
    auto timeline = sampler.stop();
    BenchResult all;
    all.seconds = static_cast<double>(ns) / 1e9;
    all.timeline = timeline;
    all.timeline_interval_s = sampler.interval_s();
    LatencyRecorder merged;
    uint64_t total_bytes = 0;
    for (size_t i = 0; i < steps.size(); ++i) {
        BenchResult r;
        r.seconds = all.seconds;
        for (unsigned t = 0; t < threads; ++t) {
            r.ops += rec[t][i].size();
            merged.merge(rec[t][i]);
            if (t) rec[0][i].merge(rec[t][i]);
        }
        r.has_latency = true;
        r.lat = rec[0][i].summarize();
        r.note = "rate of this step; steps that run once per iteration share it, so compare their latency";
        all.ops += r.ops;
        r.category = "scenario";
        r.name = name;
        r.params = params + " op=" + steps[i];
        ctx.report(std::move(r));
    }
    for (auto b : bytes) total_bytes += b;
    all.has_latency = true;
    all.lat = merged.summarize();
    all.note = cat(fmt_rate(static_cast<double>(total_bytes) / all.seconds), " of file data");
    all.category = "scenario";
    all.name = name;
    all.params = params + " all ops";
    ctx.report(std::move(all));
}

// Creates `n` files per thread with sizes drawn around `mean`; a `present` share of them exists.
std::vector<FileSet> populate(BenchContext& ctx, const fs::path& dir, unsigned threads, size_t per_thread, size_t mean,
                              double present) {
    std::vector<FileSet> sets(threads);
    AlignedBuffer buf(mean * 8);
    ctx.rng.fill(buf.data(), buf.size());
    for (unsigned t = 0; t < threads; ++t) {
        fs::path d = dir / cat("t", t);
        fs::create_directories(d);
        for (size_t i = 0; i < per_thread; ++i) {
            sets[t].paths.push_back(d / cat("f", i));
            bool on = ctx.rng.unit() < present;
            sets[t].exists.push_back(on);
            if (on) File::open(sets[t].paths.back(), write | create | truncate).pwrite(buf.data(), draw_size(ctx.rng, mean), 0);
        }
    }
    plat::sync_filesystem(dir);
    return sets;
}

size_t file_count(const BenchContext& ctx, size_t mean) {
    const uint64_t budget = std::min<uint64_t>(ctx.cfg.file_size, 1ull << 30);
    return std::clamp<size_t>(static_cast<size_t>(budget / mean), 64, ctx.cfg.meta_files);
}

}  // namespace

FSB_BENCH(scenario, fileserver, "file server: create+write, append, read whole, delete, stat (mean file 128K)") {
    const unsigned t = max_threads(ctx);
    const size_t mean = 128 << 10, n = file_count(ctx, mean), per = std::max<size_t>(n / t, 8);
    auto sets = populate(ctx, ctx.path("fileserver"), t, per, mean, 0.8);
    std::vector<AlignedBuffer> bufs;
    for (unsigned i = 0; i < t; ++i) {
        bufs.emplace_back(mean * 8);
        ctx.rng.fill(bufs.back().data(), mean * 8);
    }
    run_mix(ctx, "fileserver", cat("files=", per * t, " T=", t), t,
            {"create+write", "append 16K", "read whole", "delete", "stat"}, [&](unsigned th, Rng& rng, auto& step) {
                auto& fsx = sets[th];
                auto* b = bufs[th].data();
                size_t i = fsx.pick(rng, false), sz = draw_size(rng, mean);
                step(0, sz, [&] { File::open(fsx.paths[i], write | create | truncate).pwrite(b, sz, 0); });
                fsx.exists[i] = 1;
                size_t j = fsx.pick(rng, true);
                step(1, 16 << 10, [&] { File::open(fsx.paths[j], write | append).write(b, 16 << 10); });
                size_t k = fsx.pick(rng, true);
                uint64_t got = 0;
                step(2, 0, [&] {
                    File f = File::open(fsx.paths[k], read);
                    for (size_t r; (r = f.read(b, mean * 8)) > 0;) got += r;
                });
                size_t m = fsx.pick(rng, true);
                step(3, 0, [&] { fs::remove(fsx.paths[m]); });
                fsx.exists[m] = 0;
                size_t q = fsx.pick(rng, true);
                step(4, 0, [&] { plat::stat_path(fsx.paths[q]); });
            });
}

FSB_BENCH(scenario, webserver, "web server: 10 whole-file reads of 16K files per shared-log append") {
    const unsigned t = max_threads(ctx);
    const size_t mean = 16 << 10, n = file_count(ctx, mean);
    auto sets = populate(ctx, ctx.path("www"), 1, n, mean, 1.0);
    const auto& files = sets[0].paths;
    fs::path log = ctx.path("access.log");
    std::vector<File> logs;
    std::vector<AlignedBuffer> bufs;
    for (unsigned i = 0; i < t; ++i) {
        logs.push_back(File::open(log, write | create | append));
        bufs.emplace_back(mean * 8);
        ctx.rng.fill(bufs.back().data(), mean * 8);
    }
    run_mix(ctx, "webserver", cat("files=", n, " T=", t), t, {"read whole", "log append 16K"},
            [&](unsigned th, Rng& rng, auto& step) {
                auto* b = bufs[th].data();
                for (int r = 0; r < 10; ++r) {
                    const auto& p = files[rng.below(files.size())];
                    step(0, 0, [&] {
                        File f = File::open(p, read);
                        while (f.read(b, mean * 8) > 0) {
                        }
                    });
                }
                step(1, 16 << 10, [&] { logs[th].write(b, 16 << 10); });
            });
}

FSB_BENCH(scenario, varmail, "mail server: delete, create+append+fsync, append+fsync, read whole (mean file 16K)") {
    const unsigned t = max_threads(ctx);
    const size_t mean = 16 << 10, n = file_count(ctx, mean), per = std::max<size_t>(n / t, 8);
    auto sets = populate(ctx, ctx.path("mail"), t, per, mean, 0.5);
    std::vector<AlignedBuffer> bufs;
    for (unsigned i = 0; i < t; ++i) {
        bufs.emplace_back(mean * 8);
        ctx.rng.fill(bufs.back().data(), mean * 8);
    }
    run_mix(ctx, "varmail", cat("files=", per * t, " T=", t), t,
            {"delete", "create+append+fsync", "append+fsync", "read whole"}, [&](unsigned th, Rng& rng, auto& step) {
                auto& fsx = sets[th];
                auto* b = bufs[th].data();
                size_t m = fsx.pick(rng, true);
                step(0, 0, [&] { fs::remove(fsx.paths[m]); });
                fsx.exists[m] = 0;
                size_t i = fsx.pick(rng, false), sz = draw_size(rng, mean);
                step(1, sz, [&] {
                    File f = File::open(fsx.paths[i], write | create | append);
                    f.write(b, sz);
                    f.sync();
                });
                fsx.exists[i] = 1;
                size_t j = fsx.pick(rng, true), sz2 = draw_size(rng, mean);
                step(2, sz2, [&] {
                    File f = File::open(fsx.paths[j], write | append);
                    f.write(b, sz2);
                    f.sync();
                });
                size_t k = fsx.pick(rng, true);
                step(3, 0, [&] {
                    File f = File::open(fsx.paths[k], read);
                    while (f.read(b, mean * 8) > 0) {
                    }
                });
            });
}

FSB_BENCH(scenario, oltp, "database: random 8K page reads/writes (70/30) plus a WAL writer doing 4K append + fdatasync") {
    fs::path data = ctx.shared_data_file(ctx.cfg.file_size, "rw");
    const unsigned workers = std::max(1u, max_threads(ctx) - 1);
    const bool direct = ctx.direct_io_supported();
    const size_t page = 8192;
    const uint64_t pages = ctx.cfg.file_size / page;
    std::vector<File> dh;
    for (unsigned i = 0; i < workers; ++i) dh.push_back(File::open(data, read | write | (direct ? plat::open_flags::direct : 0u)));
    std::error_code wal_ec;
    fs::remove(ctx.path("wal.log"), wal_ec);  // a fresh log each round, also with --keep
    File wal = File::open(ctx.path("wal.log"), write | create | append);
    std::vector<AlignedBuffer> bufs;
    for (unsigned i = 0; i <= workers; ++i) {
        bufs.emplace_back(page);
        ctx.rng.fill(bufs.back().data(), page);
    }
    run_mix(ctx, "oltp", cat("pages=", size_name(ctx.cfg.file_size), " T=", workers, "+1 ", mode_name(direct)), workers + 1,
            {"page read 8K", "page write 8K", "wal commit 4K"}, [&](unsigned th, Rng& rng, auto& step) {
                auto* b = bufs[th].data();
                if (th == workers) {  // the log writer
                    step(2, 4096, [&] {
                        wal.write(b, 4096);
                        wal.datasync();
                    });
                    return;
                }
                uint64_t off = rng.below(pages) * page;
                if (rng.below(100) < 70) step(0, page, [&] { dh[th].pread(b, page, off); });
                else step(1, page, [&] { dh[th].pwrite(b, page, off); });
            });
}

}  // namespace fsb
