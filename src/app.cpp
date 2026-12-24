#include "app.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>

#include "report.hpp"

namespace fsb {

namespace {

void sleep_s(double s) {
    // Short naps so that Ctrl-C is noticed quickly.
    Timer t;
    while (!plat::interrupted()) {
        double left = s - t.elapsed_s();
        if (left <= 0) return;
        std::this_thread::sleep_for(std::chrono::duration<double>(std::min(left, 0.05)));
    }
}

struct TreeSize {
    uint64_t files = 0, bytes = 0, allocated = 0;
};

TreeSize measure_tree(const fs::path& root) {
    TreeSize t;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) {
        try {
            auto st = plat::stat_path(it->path(), false);
            if (st.is_regular) {
                ++t.files;
                t.bytes += st.size;
                t.allocated += st.allocated;
            }
        } catch (const std::system_error&) {
            // vanished meanwhile
        }
        it.increment(ec);
    }
    return t;
}

double diff(uint64_t after, uint64_t before) { return static_cast<double>(after) - static_cast<double>(before); }

void run_hook(const std::string& what, const std::string& cmd, const AppOptions& opt, bool show) {
    if (cmd.empty()) return;
    int rc = plat::run_shell(cmd, opt.cwd, show);
    if (rc != 0 && !plat::interrupted()) throw std::runtime_error(cat(what, " command failed with exit code ", rc, ": ", cmd));
}

void add_targets(const AppOptions& opt, const fs::path& dir, RunSummary& sum, bool with_state) {
    auto fsinfo = plat::fs_info(dir);
    auto add = [&](const std::string& name, const std::string& command) {
        TargetInfo t;
        t.path = u8p(name);
        t.name = name;
        t.fs = fsinfo;
        t.command = command;
        sum.targets.push_back(std::move(t));
    };
    if (with_state) add(opt.state_name, "");
    for (auto& a : opt.apps) add(a.name, a.display());
}

// ---------------------------------------------------------------- fsbench app

struct Tick {
    double t = 0;
    plat::ProcUsage u;
    plat::DiskCounters disk;
};

// Resamples irregular ticks into equal bins: rates for cumulative counters, averages for gauges.
struct Timelines {
    double interval = 0;
    std::vector<Tick> ticks;

    std::vector<double> build(const std::function<double(const Tick&)>& get, bool rate) const {
        std::vector<double> out;
        if (ticks.size() < 3 || interval <= 0) return out;
        const double end = ticks.back().t;
        const size_t bins = static_cast<size_t>(end / interval);
        auto at = [&](double t) {
            auto it = std::lower_bound(ticks.begin(), ticks.end(), t, [](const Tick& a, double x) { return a.t < x; });
            if (it == ticks.begin()) return get(*it);
            if (it == ticks.end()) return get(ticks.back());
            const Tick &b = *it, &a = *(it - 1);
            double w = b.t > a.t ? (t - a.t) / (b.t - a.t) : 1;
            return get(a) + (get(b) - get(a)) * w;
        };
        for (size_t i = 0; i < bins; ++i) {
            double t0 = static_cast<double>(i) * interval, t1 = t0 + interval;
            out.push_back(rate ? std::max(0.0, (at(t1) - at(t0)) / interval) : (at(t0) + at(t1)) / 2);
        }
        return out;
    }
};

class AppRunner {
public:
    AppRunner(const Config& cfg, const AppOptions& opt, const fs::path& dir, Console& con)
        : cfg_(cfg), opt_(opt), dir_(dir), con_(con), disk_(dir) {}

    const plat::DiskMonitor& disk() const { return disk_; }

    // One measured run; `emit` receives every metric. Returns false if it was interrupted.
    bool run(const AppSpec& app, unsigned round, const std::function<void(BenchResult)>& emit, RoundInfo& ri, std::string& line) {
        run_hook("--prepare", opt_.prepare, opt_, cfg_.verbose);
        if (cfg_.sync_between) plat::sync_filesystem(dir_);
        if (opt_.cold && !plat::drop_all_caches() && !cold_warned_) {
            con_.warn("cannot empty the page cache (needs root; not available on Windows); runs may start warm");
            cold_warned_ = true;
        }
        if (cfg_.cooldown_s > 0) sleep_s(cfg_.cooldown_s);
        TreeSize tree0;
        if (opt_.tree) tree0 = measure_tree(*opt_.tree);
        const auto fs0 = plat::fs_info(dir_);
        const auto sys0 = plat::system_counters();
        const auto cpu0 = plat::cpu_times();
        const auto disk0 = disk_.read();

        Timelines tl;
        uint64_t peak_rss = 0, min_avail = sys0.mem_available;
        Timer clock;
        auto proc = app.pid ? plat::AppProcess::attach(*app.pid) : plat::AppProcess::launch(app.launch);
        auto sample = [&] {
            Tick k;
            k.u = proc->usage();
            k.disk = disk_.read();
            k.t = clock.elapsed_s();
            peak_rss = std::max(peak_rss, k.u.rss);
            tl.ticks.push_back(k);
        };
        {
            Tick zero;  // counters start at zero with the program
            zero.disk = disk0;
            tl.ticks.push_back(zero);
        }
        // Dense samples at first, so that short programs are seen at all; then one per interval.
        double step = std::min(0.002, opt_.interval_s);
        bool ended = false, limit_hit = false;
        double wall = 0;
        uint64_t last_mem = now_ns();
        for (;;) {
            double until = step;
            if (opt_.time_limit_s > 0) until = std::min(until, opt_.time_limit_s - clock.elapsed_s());
            bool done = !ended && proc->wait(std::max(0.0, until));
            if (done) {
                wall = clock.elapsed_s();
                ended = true;
            } else if (ended) {
                sleep_s(std::max(0.0, until));
            }
            if (plat::interrupted()) {
                proc->stop(5);
                return false;
            }
            if (opt_.time_limit_s > 0 && clock.elapsed_s() >= opt_.time_limit_s) limit_hit = true;
            // Without a time limit the run ends with the main process. With one, a launcher that
            // returns at once does not end the measurement of what it started.
            if (limit_hit || (ended && (opt_.time_limit_s <= 0 || proc->alive() == 0))) break;
            sample();
            if (now_ns() - last_mem > 100000000ull) {
                min_avail = std::min(min_avail, plat::system_counters().mem_available);
                last_mem = now_ns();
            }
            step = std::min(step * 1.5, opt_.interval_s);
        }
        std::string note;
        unsigned leftovers = 0;
        if (!app.pid) {
            if (!limit_hit) {
                Timer grace;  // the tail of a pipeline may need a moment more
                while ((leftovers = proc->alive()) > 0 && grace.elapsed_s() < 0.2) std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            if (!proc->stop(limit_hit ? 5 : 2)) con_.warn("some processes of " + app.name + " could not be stopped");
            if (leftovers) note = cat(leftovers, " background process(es) left behind by the program were stopped");
        }
        sample();
        const double span = clock.elapsed_s();
        const auto u = tl.ticks.back().u;
        const auto cpu1 = plat::cpu_times();
        const auto sys1 = plat::system_counters();

        const int rc = proc->exit_code();
        auto base = [&](const char* name, const std::string& params) {
            BenchResult r;
            r.target = app.name;
            r.category = "app";
            r.name = name;
            r.params = params;
            r.round = round;
            r.seconds = span;
            r.metric = true;
            return r;
        };
        const bool failed = !app.pid && ended && rc != 0 && !opt_.ignore_exit;
        if (failed) {
            auto r = base("time", "wall clock");
            r.metric_unit = Unit::Seconds;
            r.failed = true;
            r.note = cat("exit code ", rc, " after ", fmt_duration_ns(wall * 1e9),
                         "; run with --show-output to see why, or --ignore-exit-code if that is expected");
            emit(r);
            finish_round(ri, app, round, span, cpu0, cpu1, u);
            line = con_.red(cat("exit code ", rc));
            run_hook("--cleanup", opt_.cleanup, opt_, cfg_.verbose);
            return true;
        }

        // Data the program left in the page cache still has to be written: flush it and count it.
        Timer flush;
        const bool flushed = cfg_.sync_between && plat::sync_filesystem(dir_);
        const double flush_s = flush.elapsed_s();
        const auto disk1 = disk_.read();
        const auto fs1 = plat::fs_info(dir_);

        tl.interval = std::max(opt_.interval_s, tl.ticks.back().t / 300);
        auto metric = [&](const char* name, const std::string& params, Unit unit, double value, std::vector<double> timeline = {},
                          const char* timeline_unit = "", const std::string& n = {}) {
            auto r = base(name, params);
            r.metric_unit = unit;
            r.metric_value = value;
            if (timeline.size() >= 2) {
                r.timeline = std::move(timeline);
                r.timeline_interval_s = tl.interval;
                r.timeline_unit = timeline_unit;
            }
            r.note = n;
            emit(r);
        };
        auto num = [](uint64_t v) { return static_cast<double>(v); };

        if (ended) metric("time", "wall clock", Unit::Seconds, wall, {}, "", note);
        metric("time", "CPU time in the program", Unit::Seconds, u.user_s);
        metric("time", "CPU time in the kernel", Unit::Seconds, u.sys_s);
        if (flushed) metric("time", "flush to disk afterwards", Unit::Seconds, flush_s);

        metric("cpu", "average use (100% = one core)", Unit::Percent, span > 0 ? 100 * (u.user_s + u.sys_s) / (ended ? std::max(wall, 1e-9) : span) : 0,
               tl.build([](const Tick& k) { return 100 * (k.u.user_s + k.u.sys_s); }, true), "%");
        if (u.ctx_valid) {
            metric("cpu", "voluntary context switches", Unit::Count, num(u.voluntary_ctx));
            metric("cpu", "involuntary context switches", Unit::Count, num(u.involuntary_ctx));
        }
        // Unknown (not zero) for a program that ended before the first sample and stayed smaller than fsbench.
        const uint64_t peak = std::max(peak_rss, u.largest_rss);
        if (peak) metric("memory", "peak resident memory", Unit::Bytes, num(peak),
               tl.build([](const Tick& k) { return static_cast<double>(k.u.rss); }, false), "B");
        metric("memory", u.faults_split ? "page faults without disk access" : "page faults", Unit::Count, num(u.minor_faults));
        if (u.faults_split) metric("memory", "page faults that read the disk", Unit::Count, num(u.major_faults));

        if (u.io_valid) {
            metric("io", "read by the program", Unit::Bytes, num(u.read_bytes),
                   tl.build([](const Tick& k) { return static_cast<double>(k.u.read_bytes); }, true), "B/s");
            metric("io", "written by the program", Unit::Bytes, num(u.write_bytes),
                   tl.build([](const Tick& k) { return static_cast<double>(k.u.write_bytes); }, true), "B/s");
            metric("io", "read calls", Unit::Count, num(u.read_calls));
            metric("io", "write calls", Unit::Count, num(u.write_calls));
        }
        if (u.storage_valid) {
            const std::string missed = u.storage_complete ? "" : "at least this much: some short-lived child process ended before its disk use could be read";
            metric("io", "fetched from storage", Unit::Bytes, num(u.storage_read),
                   tl.build([](const Tick& k) { return static_cast<double>(k.u.storage_read); }, true), "B/s", missed);
            metric("io", "sent to storage", Unit::Bytes, num(u.storage_written()),
                   tl.build([](const Tick& k) { return static_cast<double>(k.u.storage_write); }, true), "B/s", missed);
        }
        if (disk0.valid && disk1.valid) {
            const double reads = diff(disk1.reads, disk0.reads), writes = diff(disk1.writes, disk0.writes);
            metric("disk", "read", Unit::Bytes, diff(disk1.read_bytes, disk0.read_bytes),
                   tl.build([](const Tick& k) { return static_cast<double>(k.disk.read_bytes); }, true), "B/s");
            metric("disk", "written", Unit::Bytes, diff(disk1.write_bytes, disk0.write_bytes),
                   tl.build([](const Tick& k) { return static_cast<double>(k.disk.write_bytes); }, true), "B/s");
            metric("disk", "read requests", Unit::Count, reads);
            metric("disk", "write requests", Unit::Count, writes);
            if (disk1.busy_valid) metric("disk", "busy time", Unit::Seconds, std::max(0.0, disk1.busy_s - disk0.busy_s),
                   tl.build([](const Tick& k) { return 100 * k.disk.busy_s; }, true), "%");
        }

        metric("files", "disk space used", Unit::Bytes, diff(fs0.free_bytes, fs1.free_bytes));
        if (fs0.total_inodes) metric("files", "inodes used", Unit::Count, diff(fs1.total_inodes - fs1.free_inodes, fs0.total_inodes - fs0.free_inodes));
        if (opt_.tree) {
            auto tree1 = measure_tree(*opt_.tree);
            metric("files", "files added to the tree", Unit::Count, diff(tree1.files, tree0.files));
            metric("files", "size added to the tree", Unit::Bytes, diff(tree1.bytes, tree0.bytes));
            metric("files", "space allocated in the tree", Unit::Bytes, diff(tree1.allocated, tree0.allocated));
        }

        finish_round(ri, app, round, span, cpu0, cpu1, u);
        if (ri.background_cpu >= 0) metric("system", "CPU used by other processes", Unit::Percent, 100 * ri.background_cpu);
        if (sys0.mem_available) metric("system", "drop in available memory", Unit::Bytes, diff(sys0.mem_available, min_avail));
        if (sys0.pressure_valid && sys1.pressure_valid) {
            metric("system", "time tasks waited for CPU", Unit::Seconds, sys1.cpu_stall_s - sys0.cpu_stall_s);
            metric("system", "time tasks waited for I/O", Unit::Seconds, sys1.io_stall_s - sys0.io_stall_s);
            metric("system", "time tasks waited for memory", Unit::Seconds, sys1.mem_stall_s - sys0.mem_stall_s);
        }

        line = con_.bold(ended ? fmt_duration_ns(wall * 1e9) : fmt_duration_ns(span * 1e9) + " (time limit)");
        line += cat("  CPU ", fmt_duration_ns((u.user_s + u.sys_s) * 1e9), "  memory ", peak ? fmt_bytes(num(peak)) : std::string("n/a"));
        if (u.io_valid) line += cat("  read ", fmt_bytes(num(u.read_bytes)), "  wrote ", fmt_bytes(num(u.write_bytes)));
        if (disk0.valid && disk1.valid)
            line += con_.dim(cat("  disk: ", fmt_bytes(diff(disk1.read_bytes, disk0.read_bytes)), " in, ",
                                 fmt_bytes(diff(disk1.write_bytes, disk0.write_bytes)), " out"));
        if (!note.empty()) line += con_.yellow("  [" + note + "]");
        run_hook("--cleanup", opt_.cleanup, opt_, cfg_.verbose);
        return true;
    }

private:
    static void finish_round(RoundInfo& ri, const AppSpec& app, unsigned round, double span, const plat::CpuTimes& a,
                             plat::CpuTimes b, const plat::ProcUsage& u) {
        ri.target = app.name;
        ri.round = round;
        ri.seconds = span;
        b.self_s += u.user_s + u.sys_s;  // the program is not "other processes"
        ri.background_cpu = plat::background_cpu(a, b);
    }

    const Config& cfg_;
    const AppOptions& opt_;
    fs::path dir_;
    Console& con_;
    plat::DiskMonitor disk_;
    bool cold_warned_ = false;
};

// Order of the subjects in a round: forwards, then backwards, so that slow drift of the machine
// does not favour whichever comes first.
template <typename T>
std::vector<T> round_order(std::vector<T> v, unsigned round) {
    if (round % 2 == 0) std::reverse(v.begin(), v.end());
    return v;
}

size_t longest_name(const AppOptions& opt, size_t least) {
    for (auto& a : opt.apps) least = std::max(least, a.name.size());
    return least;
}

std::string padded(std::string s, size_t w) {
    if (s.size() < w) s.resize(w, ' ');
    return s;
}

}  // namespace

void run_apps(const Config& cfg, const AppOptions& opt, const fs::path& dir, RunSummary& sum, Console& con, RunLog* log) {
    add_targets(opt, dir, sum, false);
    AppRunner runner(cfg, opt, dir, con);
    con.section("Application runs");
    for (auto& a : opt.apps) con.line("  " + con.bold(a.name) + ": " + a.display());
    if (runner.disk().device().empty()) {
        con.info("no block device behind this directory (" + sum.targets.front().fs.type + "): device statistics are not available");
    } else {
        // Device counters include everyone else's I/O; show how much there is without the program.
        auto d0 = runner.disk().read();
        Timer t;
        sleep_s(1);
        auto d1 = runner.disk().read();
        double other = (diff(d1.read_bytes, d0.read_bytes) + diff(d1.write_bytes, d0.write_bytes)) / t.elapsed_s();
        con.info(cat("device ", runner.disk().device(), " is shared with the whole system; before the runs it moved ", fmt_rate(other)));
        if (other > 4 << 20) con.warn("other programs are using this disk; the app/disk figures include their I/O");
    }
    const size_t width = longest_name(opt, 0);
    const unsigned rounds = cfg.warmup + cfg.repeat;
    std::vector<const AppSpec*> all;
    for (auto& a : opt.apps) all.push_back(&a);
    for (unsigned r = 1; r <= rounds; ++r) {
        const bool warm = r <= cfg.warmup;
        const unsigned measured = warm ? 0 : r - cfg.warmup;
        for (const AppSpec* a : round_order(all, r)) {
            RoundInfo ri;
            std::string line;
            std::vector<BenchResult> results;
            bool ok;
            try {
                ok = runner.run(*a, measured, [&](BenchResult x) { results.push_back(std::move(x)); }, ri, line);
            } catch (const std::system_error&) {
                throw;  // cannot be started at all: no point in repeating
            }
            if (!ok) {
                con.warn("interrupted; reporting the runs completed so far");
                return;
            }
            con.line("  " + con.dim(padded(warm ? "warm" : cat("r", measured), 5)) + " " + padded(a->name, width) + "  " + line);
            if (warm) continue;
            sum.rounds.push_back(ri);
            for (auto& x : results) {
                if (log) log->write(x);
                sum.benches.push_back(std::move(x));
            }
        }
    }
}

// ---------------------------------------------------------------- fsbench impact

namespace {

struct ProbeResult {
    LatencyRecorder rec;
    std::vector<double> sum, n;  // per timeline bin
};

struct Probe {
    std::string name;
    double period_s;
    std::function<void()> op;  // null: measure how late a sleeping thread wakes up
};

constexpr double kBin = 0.1;

// Small, steady operations typical of an interactive system. Each runs at a fixed pace in its own
// thread, far below what the machine can do, so the probes measure contention without causing it.
class ProbeSet {
public:
    ProbeSet(const fs::path& work, uint64_t seed) : rng_{Rng(seed), Rng(seed + 1), Rng(seed + 2)} {
        namespace of = plat::open_flags;
        const uint64_t avail = plat::fs_info(work).avail_bytes;
        if (avail < (768ull << 20)) throw std::runtime_error("impact needs at least 768 MiB of free space in the target directory");
        AlignedBuffer chunk(1 << 20);
        auto make = [&](const char* name, uint64_t size) {
            fs::path p = work / name;
            auto f = plat::File::open(p, of::write | of::create | of::truncate);
            Rng r(seed ^ size);
            for (uint64_t off = 0; off < size; off += chunk.size()) {
                r.fill(chunk.data(), chunk.size());
                f.pwrite(chunk.data(), chunk.size(), off);
            }
            f.sync();
            return p;
        };
        const fs::path cold = make("cold.bin", kColdSize), log = make("log.bin", kLogSize), hot = make("hot.bin", kHotSize);
        std::error_code ec;
        cold_ = plat::File::open(cold, of::read | of::random | of::direct, ec);
        if (!ec) {
            ec = capture_error([&] { cold_.pread(chunk.data(), 4096, 0); });
        }
        direct_ = !ec;
        if (!direct_) cold_ = plat::File::open(cold, of::read | of::random);
        log_ = plat::File::open(log, of::read | of::write);
        hot_ = plat::File::open(hot, of::read);
        for (auto& b : bufs_) {
            b = AlignedBuffer(4096);
            rng_[0].fill(b.data(), b.size());
        }
        mem_a_ = AlignedBuffer(kCopySize);
        mem_b_ = AlignedBuffer(kCopySize);
        rng_[0].fill(mem_a_.data(), mem_a_.size());
        const fs::path small = work / "small.tmp";
        probes_ = {
            {"disk_read", 0.005, [this] { cold_.pread(bufs_[0].data(), 4096, rng_[0].below(kColdSize / 4096) * 4096); }},
            {"disk_commit", 0.025, [this] {
                 log_.pwrite(bufs_[1].data(), 4096, log_pos_);
                 log_.datasync();
                 log_pos_ = (log_pos_ + 4096) % kLogSize;
             }},
            {"file_create", 0.010, [this, small] {
                 {
                     auto f = plat::File::open(small, of::write | of::create | of::truncate);
                     f.pwrite(bufs_[2].data(), 4096, 0);
                 }
                 fs::remove(small);
             }},
            {"cached_read", 0.005, [this] { hot_.pread(bufs_[3].data(), 4096, rng_[1].below(kHotSize / 4096) * 4096); }},
            {"compute", 0.010, [this] {
                 uint64_t x = 88172645463325252ull + sink_;
                 for (int i = 0; i < 400000; ++i) x ^= x << 13, x ^= x >> 7, x ^= x << 17;
                 sink_ = x;
             }},
            {"memory_copy", 0.050, [this] { std::memcpy(mem_b_.data(), mem_a_.data(), kCopySize); }},
            {"wakeup", 0.002, nullptr},
        };
    }

    const std::vector<Probe>& probes() const { return probes_; }
    bool direct() const { return direct_; }

    // Brings the file of the cached_read probe back into the page cache.
    void warm() {
        AlignedBuffer b(1 << 20);
        for (uint64_t off = 0; off < kHotSize; off += b.size()) hot_.pread(b.data(), b.size(), off);
    }

    std::vector<ProbeResult> measure(double seconds) {
        std::vector<ProbeResult> out(probes_.size());
        std::vector<std::exception_ptr> errors(probes_.size());
        std::vector<std::thread> threads;
        const auto start = std::chrono::steady_clock::now();
        const auto end = start + std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::duration<double>(seconds));
        for (size_t i = 0; i < probes_.size(); ++i)
            threads.emplace_back([&, i] {
                try {
                    const Probe& p = probes_[i];
                    ProbeResult& r = out[i];
                    r.sum.resize(static_cast<size_t>(seconds / kBin) + 1);
                    r.n.resize(r.sum.size());
                    const auto period = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::duration<double>(p.period_s));
                    // Spread the first ticks so the probes don't all fire together.
                    auto next = start + period * static_cast<int>(i + 1) / static_cast<int>(probes_.size() + 1);
                    while (next < end && !plat::interrupted()) {
                        std::this_thread::sleep_until(next);
                        auto t0 = std::chrono::steady_clock::now();
                        if (p.op) p.op();
                        else t0 = next;
                        const auto t1 = std::chrono::steady_clock::now();
                        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
                        r.rec.add(static_cast<uint64_t>(std::max<int64_t>(ns, 0)));
                        size_t bin = static_cast<size_t>(std::chrono::duration<double>(next - start).count() / kBin);
                        bin = std::min(bin, r.sum.size() - 1);
                        r.sum[bin] += static_cast<double>(ns) / 1e9;
                        r.n[bin] += 1;
                        next = std::max(next + period, t1);
                    }
                } catch (...) {
                    errors[i] = std::current_exception();
                }
            });
        for (auto& t : threads) t.join();
        for (auto& e : errors)
            if (e) std::rethrow_exception(e);
        return out;
    }

private:
    static constexpr uint64_t kColdSize = 256ull << 20, kLogSize = 16ull << 20, kHotSize = 64ull << 20;
    static constexpr size_t kCopySize = 8 << 20;
    Rng rng_[3];
    plat::File cold_, log_, hot_;
    AlignedBuffer bufs_[4], mem_a_, mem_b_;
    uint64_t log_pos_ = 0;
    std::atomic<uint64_t> sink_{0};
    bool direct_ = false;
    std::vector<Probe> probes_;
};

// Keeps a program running, starting it again whenever it finishes.
class LoadGenerator {
public:
    LoadGenerator(const AppSpec& app, bool ignore_exit) : app_(app), ignore_exit_(ignore_exit) {
        thread_ = std::thread([this] { loop(); });
    }
    ~LoadGenerator() { finish(); }
    void finish() {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
    }
    // After finish():
    unsigned completed() const { return completed_; }
    const std::string& error() const { return error_; }
    std::exception_ptr start_error() const { return start_error_; }

private:
    void loop() {
        try {
            while (!stop_ && !plat::interrupted()) {
                Timer ran;
                auto p = plat::AppProcess::launch(app_.launch);
                bool ended = false;
                while (!stop_ && !plat::interrupted() && !(ended = p->wait(0.02))) {
                }
                // A launcher may return at once while the real program keeps running.
                while (ended && !stop_ && !plat::interrupted() && p->alive()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
                if (ended) {
                    // A program that ends at once must not turn into a stream of process starts.
                    if (const double left = 0.05 - ran.elapsed_s(); left > 0)
                        std::this_thread::sleep_for(std::chrono::duration<double>(left));
                    ++completed_;
                    if (p->exit_code() != 0 && !ignore_exit_) {
                        error_ = cat("exit code ", p->exit_code(), "; use --show-output to see why, or --ignore-exit-code if that is expected");
                        return;
                    }
                }
                p->stop(5);
            }
        } catch (...) {
            start_error_ = std::current_exception();
        }
    }
    const AppSpec& app_;
    bool ignore_exit_;
    std::atomic<bool> stop_{false};
    unsigned completed_ = 0;
    std::string error_;
    std::exception_ptr start_error_;
    std::thread thread_;
};

}  // namespace

void run_impact(const Config& cfg, const AppOptions& opt, const fs::path& dir, RunSummary& sum, Console& con, RunLog* log) {
    add_targets(opt, dir, sum, true);
    con.section("Impact on the rest of the system");
    for (auto& a : opt.apps) con.line("  " + con.bold(a.name) + ": " + a.display());
    if (opt.apps.empty())
        con.info("no command given: measuring the system as it is now (\"" + opt.state_name + "\"); merge such runs with 'fsbench report'");
    con.info("preparing probe files");
    ProbeSet probes(dir, cfg.seed);
    if (!probes.direct()) con.warn("direct I/O is not available here; the disk_read probe may be served from memory");

    std::vector<const AppSpec*> states = {nullptr};  // nullptr: without any program
    for (auto& a : opt.apps) states.push_back(&a);
    const size_t width = longest_name(opt, opt.state_name.size());
    const unsigned rounds = cfg.warmup + cfg.repeat;
    const double pause = std::max(cfg.cooldown_s, 0.5);
    con.info(cat(rounds, " rounds of ", states.size(), " state(s), ", fmt_fixed(cfg.duration_s, 1), " s each: at least ",
                 fmt_fixed(rounds * static_cast<double>(states.size()) * (cfg.duration_s + opt.settle_s + pause) / 60, 1), " min"));

    for (unsigned r = 1; r <= rounds; ++r) {
        const bool warm = r <= cfg.warmup;
        const unsigned measured = warm ? 0 : r - cfg.warmup;
        for (const AppSpec* a : round_order(states, r)) {
            const std::string name = a ? a->name : opt.state_name;
            if (a) run_hook("--prepare", opt.prepare, opt, cfg.verbose);
            if (cfg.sync_between) plat::sync_filesystem(dir);
            sleep_s(pause);  // let write-back, garbage collection and CPU clocks calm down
            probes.warm();
            std::unique_ptr<LoadGenerator> load;
            if (a) load = std::make_unique<LoadGenerator>(*a, opt.ignore_exit);
            sleep_s(opt.settle_s);
            const auto cpu0 = plat::cpu_times();
            Timer t;
            auto results = probes.measure(cfg.duration_s);
            const auto cpu1 = plat::cpu_times();
            std::string error, note;
            if (load) {
                load->finish();
                if (load->start_error()) std::rethrow_exception(load->start_error());
                error = load->error();
                if (load->completed()) note = cat("the program finished and was restarted ", load->completed(), " time(s)");
            }
            if (plat::interrupted()) {
                con.warn("interrupted; reporting the rounds completed so far");
                return;
            }
            if (a) run_hook("--cleanup", opt.cleanup, opt, cfg.verbose);

            std::string line;
            std::vector<BenchResult> out;
            for (size_t i = 0; i < results.size(); ++i) {
                BenchResult res;
                res.target = name;
                res.category = "impact";
                res.name = probes.probes()[i].name;
                res.params = "average";
                res.round = measured;
                res.seconds = t.elapsed_s();
                res.metric = true;
                res.metric_unit = Unit::Seconds;
                res.note = error.empty() ? note : error;
                res.failed = !error.empty();
                if (!res.failed) {
                    auto& pr = results[i];
                    res.ops = pr.rec.size();
                    res.lat = pr.rec.summarize();
                    res.has_latency = true;
                    res.metric_value = res.lat.mean_ns / 1e9;
                    for (size_t b = 0; b + 1 < pr.sum.size(); ++b)
                        res.timeline.push_back(pr.n[b] > 0 ? pr.sum[b] / pr.n[b] : res.timeline.empty() ? 0 : res.timeline.back());
                    res.timeline_interval_s = kBin;
                    res.timeline_unit = "s";
                }
                out.push_back(res);
                if (!res.failed) {
                    BenchResult p99 = res;
                    p99.params = "slowest 1%";
                    p99.metric_value = res.lat.p99_ns / 1e9;
                    p99.has_latency = false;
                    p99.lat = {};
                    p99.timeline.clear();
                    p99.timeline_interval_s = 0;
                    p99.timeline_unit.clear();
                    out.push_back(p99);
                    line += cat("  ", res.name, " ", fmt_duration_ns(res.lat.mean_ns));
                }
            }
            if (!error.empty()) line = "  " + con.red(error);
            con.line("  " + con.dim(padded(warm ? "warm" : cat("r", measured), 5)) + " " + padded(name, width) + con.dim(line));
            if (warm) continue;
            RoundInfo ri;
            ri.target = name;
            ri.round = measured;
            ri.seconds = t.elapsed_s();
            if (!a) ri.background_cpu = plat::background_cpu(cpu0, cpu1);  // with a program running this would include it
            sum.rounds.push_back(ri);
            for (auto& x : out) {
                if (log) log->write(x);
                sum.benches.push_back(std::move(x));
            }
        }
    }
}

const std::map<std::string, std::string>& app_descriptions() {
    static const std::map<std::string, std::string> d = {
        {"app/time", "how long the program ran, the CPU time it burned, and the time to write back what it left in memory"},
        {"app/cpu", "processor use of all its processes"},
        {"app/memory", "resident memory of all its processes together (shared pages count once per process)"},
#ifdef _WIN32
        {"app/io", "read and write calls of all its processes: files, pipes and devices"},
#elif defined(__APPLE__)
        {"app/io", "bytes its processes read from the disk and wrote to files; macOS does not count read and write calls"},
#else
        {"app/io", "read and write calls of all its processes, and how much of that the storage layer had to handle"},
#endif
        {"app/disk", "traffic of the whole device while the program ran, everyone else's included, plus the final flush"},
        {"app/files", "what the program left behind on the filesystem"},
        {"app/system", "the machine as a whole while the program ran"},
        {"impact/disk_read", "4 KiB random read from the disk, 200 per second"},
        {"impact/disk_commit", "4 KiB write that must reach the disk (like a database commit), 40 per second"},
        {"impact/file_create", "create, write and delete a small file, 100 per second"},
        {"impact/cached_read", "4 KiB read of a file that was in memory; slow if the program pushed it out"},
        {"impact/compute", "a fixed calculation on one core (a loaded CPU may clock higher than an idle one)"},
        {"impact/memory_copy", "copy of 8 MiB in memory"},
        {"impact/wakeup", "how late a sleeping thread wakes up: scheduling delay, felt as sluggishness"},
    };
    return d;
}

}  // namespace fsb
