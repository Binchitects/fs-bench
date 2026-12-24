#include "framework.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "report.hpp"

namespace fsb {

// ---------------------------------------------------------------- profiles

void apply_profile(Config& cfg, const std::string& profile) {
    unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    auto cap = [&](std::vector<unsigned> v) {
        std::vector<unsigned> out;
        for (auto t : v)
            if (t <= std::max(hw * 2, 4u)) out.push_back(t);
        return out;
    };
    cfg.profile = profile;
    if (profile == "quick") {
        cfg.file_size = 256ull << 20;
        cfg.duration_s = 2;
        cfg.block_sizes = {1 << 20};
        cfg.rand_block_sizes = {4096};
        cfg.threads = cap({1, 4});
        cfg.meta_files = 2000;
        cfg.tree_files = 1000;
        cfg.read_pcts = {70};
        cfg.repeat = 3;
        cfg.warmup = 0;
    } else if (profile == "full") {
        cfg.file_size = 4ull << 30;
        cfg.duration_s = 10;
        cfg.block_sizes = {4096, 64 << 10, 1 << 20, 8 << 20};
        cfg.rand_block_sizes = {4096, 64 << 10};
        cfg.threads = cap({1, 2, 4, 8, 16, 32});
        cfg.meta_files = 50000;
        cfg.tree_files = 20000;
        cfg.read_pcts = {90, 70, 50, 30, 10};
        cfg.repeat = 5;
        cfg.warmup = 1;
    } else if (profile == "standard") {
        cfg.file_size = 1ull << 30;
        cfg.duration_s = 5;
        cfg.block_sizes = {64 << 10, 1 << 20};
        cfg.rand_block_sizes = {4096};
        cfg.threads = cap({1, 4, 16});
        cfg.meta_files = 10000;
        cfg.tree_files = 5000;
        cfg.read_pcts = {90, 70, 50};
        cfg.repeat = 5;
        cfg.warmup = 0;
    } else {
        throw std::invalid_argument("unknown profile '" + profile + "' (quick|standard|full)");
    }
    cfg.io_modes = {"buffered", "direct"};
}

// ---------------------------------------------------------------- results

const char* status_name(Status s) {
    switch (s) {
        case Status::Pass: return "PASS";
        case Status::Fail: return "FAIL";
        case Status::Unsupported: return "N/A";
        case Status::Skip: return "SKIP";
    }
    return "?";
}

const char* unit_name(Unit u) {
    switch (u) {
        case Unit::BytesPerSec: return "B/s";
        case Unit::OpsPerSec: return "ops/s";
        case Unit::Seconds: return "s";
        case Unit::Bytes: return "B";
        case Unit::Count: return "count";
        case Unit::Percent: return "%";
        case Unit::Ratio: return "x";
    }
    return "";
}

Unit unit_from_name(const std::string& name) {
    for (Unit u : {Unit::BytesPerSec, Unit::OpsPerSec, Unit::Seconds, Unit::Bytes, Unit::Count, Unit::Percent, Unit::Ratio})
        if (name == unit_name(u)) return u;
    throw std::runtime_error("unknown unit '" + name + "'");
}

std::string fmt_value(double v, Unit u) {
    switch (u) {
        case Unit::BytesPerSec: return fmt_rate(v);
        case Unit::OpsPerSec: return fmt_count(v) + " ops/s";
        case Unit::Seconds: return v == 0 ? "0 s" : v < 0 ? "-" + fmt_duration_ns(-v * 1e9) : fmt_duration_ns(v * 1e9);
        case Unit::Bytes: return v < 0 ? "-" + fmt_bytes(-v) : fmt_bytes(v);
        case Unit::Count: return std::abs(v) < 10000 && v == std::floor(v) ? fmt_fixed(v, 0) : fmt_count(v);
        case Unit::Percent: return fmt_fixed(v, 1) + "%";
        case Unit::Ratio: return fmt_fixed(v, 2) + "x";
    }
    return "";
}

double BenchResult::value() const {
    if (metric) return metric_value;
    switch (unit()) {
        case Unit::BytesPerSec: return bytes_per_sec();
        case Unit::OpsPerSec: return ops_per_sec();
        case Unit::Seconds: return seconds;
        default: return 0;
    }
}

void analyze(RunSummary& sum) {
    sum.aggregates.clear();
    sum.comparisons.clear();
    std::map<std::pair<std::string, std::string>, size_t> index;  // (target, key) -> aggregate
    std::vector<std::vector<const BenchResult*>> runs;
    for (const auto& r : sum.benches) {
        auto k = std::make_pair(r.target, r.key());
        auto [it, fresh] = index.emplace(k, sum.aggregates.size());
        if (fresh) {
            BenchAggregate a;
            a.target = r.target;
            a.category = r.category;
            a.name = r.name;
            a.params = r.params;
            a.unit = r.unit();
            a.metric = r.metric;
            sum.aggregates.push_back(std::move(a));
            runs.emplace_back();
        }
        runs[it->second].push_back(&r);
    }
    for (size_t i = 0; i < sum.aggregates.size(); ++i) {
        auto& a = sum.aggregates[i];
        std::vector<const BenchResult*> ok;
        for (const auto* r : runs[i]) {
            if (r->failed) {
                a.failed_runs++;
                a.error = r->note;
            } else {
                ok.push_back(r);
            }
        }
        if (ok.empty()) continue;
        a.unit = ok.front()->unit();
        a.metric = ok.front()->metric;
        std::vector<double> p99;
        std::vector<const LatencySummary*> lats;
        for (const auto* r : ok) {
            a.values.push_back(r->value());
            a.rounds.push_back(r->round);
            if (r->has_latency) {
                lats.push_back(&r->lat);
                p99.push_back(r->lat.p99_ns);
            }
        }
        a.stats = stats::describe(a.values);
        if (a.category == "impact") stats::use_geometric_mean(a.stats, a.values);
        if (!lats.empty()) {
            a.has_latency = true;
            a.lat = pool_latency(lats);
            a.p99_runs = stats::describe(p99);
        }
        // The run closest to the median represents the case (timeline, note).
        const BenchResult* rep = ok.front();
        for (const auto* r : ok)
            if (std::abs(r->value() - a.stats.median) < std::abs(rep->value() - a.stats.median)) rep = r;
        a.timeline = rep->timeline;
        a.timeline_interval_s = rep->timeline_interval_s;
        a.timeline_unit = rep->timeline_unit;
        a.note = rep->note;
    }

    // Round effects: each run relative to its case's median, oriented so > 1 is faster.
    sum.round_effects.clear();
    std::map<std::pair<std::string, unsigned>, std::vector<double>> rel;
    std::map<std::pair<std::string, unsigned>, std::pair<unsigned, unsigned>> extremes;  // best, worst
    for (const auto& a : sum.aggregates) {
        // "Speed of a round" is only meaningful for benchmarks, not for application costs.
        if (a.metric || a.values.size() < 3 || !(a.stats.median > 0)) continue;
        bool hib = higher_is_better(a.unit);
        size_t best = 0, worst = 0;
        std::vector<double> r(a.values.size());
        for (size_t i = 0; i < r.size(); ++i) {
            double v = a.values[i];
            r[i] = hib ? v / a.stats.median : (v > 0 ? a.stats.median / v : 0);
            rel[{a.target, a.rounds[i]}].push_back(r[i]);
            if (r[i] > r[best]) best = i;
            if (r[i] < r[worst]) worst = i;
        }
        if (r[best] > r[worst]) {
            extremes[{a.target, a.rounds[best]}].first++;
            extremes[{a.target, a.rounds[worst]}].second++;
        }
    }
    for (auto& [k, v] : rel) {
        RoundEffect e;
        e.target = k.first;
        e.round = k.second;
        auto d = stats::describe(v);
        e.rel = d.median;
        e.rel_q1 = d.q1;
        e.rel_q3 = d.q3;
        e.cases = static_cast<unsigned>(v.size());
        e.best = extremes[k].first;
        e.worst = extremes[k].second;
        sum.round_effects.push_back(e);
    }

    if (sum.targets.size() < 2) return;
    const std::string base = path_str(sum.targets.front().path);
    for (const auto& a : sum.aggregates) {
        if (a.target == base || a.values.empty()) continue;
        auto it = index.find({base, a.key()});
        if (it == index.end()) continue;
        const auto& b = sum.aggregates[it->second];
        if (b.values.empty()) continue;
        sum.comparisons.push_back({a.key(), a.target, base, a.category == "impact" ? stats::welch_ratio(b.values, a.values, higher_is_better(a.unit))
                                                                      : stats::welch(b.stats, a.stats, higher_is_better(a.unit))});
    }
}

void fail_check(const char* file, int line, const char* expr, const std::string& detail) {
    std::string f = file;
    if (auto pos = f.find_last_of("/\\"); pos != std::string::npos) f = f.substr(pos + 1);
    std::string msg = cat(f, ":", line, ": expected ", expr);
    if (!detail.empty()) msg += " -- " + detail;
    throw CheckFailure(msg);
}

// ---------------------------------------------------------------- contexts

Context::Context(const Config& c, const plat::SystemInfo& s, const TargetInfo& t, fs::path r,
                 std::optional<fs::path> alt, uint64_t seed)
    : cfg(c), sys(s), target(t), root(std::move(r)), alt_root(std::move(alt)), rng(seed) {}

BenchContext::BenchContext(const Config& c, const plat::SystemInfo& s, const TargetInfo& t, fs::path r,
                           std::optional<fs::path> alt, uint64_t seed, fs::path shared,
                           std::function<void(const BenchResult&)> sink)
    : Context(c, s, t, std::move(r), std::move(alt), seed), shared_dir(std::move(shared)), sink_(std::move(sink)) {}

void BenchContext::report(BenchResult r) {
    if (r.target.empty()) r.target = path_str(target.path);
    sink_(r);
}

fs::path BenchContext::shared_data_file(uint64_t size, const std::string& tag) {
    fs::path p = shared_dir / cat(tag, "_", size, ".bin");
    std::error_code ec;
    if (fs::exists(p, ec) && fs::file_size(p, ec) == size) return p;
    using namespace plat::open_flags;
    plat::File f = plat::File::open(p, write | create | truncate | sequential);
    const size_t chunk = 4 << 20;
    AlignedBuffer buf(chunk);
    Rng r(cfg.seed ^ size);
    for (uint64_t off = 0; off < size; off += chunk) {
        size_t n = static_cast<size_t>(std::min<uint64_t>(chunk, size - off));
        r.fill(buf.data(), n);
        f.pwrite(buf.data(), n, off);
    }
    f.sync();
    return p;
}

bool BenchContext::direct_io_supported() {
    static std::mutex mu;
    static std::map<std::string, bool> cache;
    std::lock_guard<std::mutex> lk(mu);
    auto key = path_str(shared_dir);
    if (auto it = cache.find(key); it != cache.end()) return it->second;
    bool ok = false;
    fs::path p = shared_dir / "direct_probe.bin";
    std::error_code ec;
    {
        using namespace plat::open_flags;
        plat::File f = plat::File::open(p, read | write | create | truncate | direct, ec);
        if (!ec) {
            AlignedBuffer buf(64 << 10);
            ok = capture_error([&] {
                     f.pwrite(buf.data(), buf.size(), 0);
                     f.pread(buf.data(), buf.size(), 0);
                 }) == std::error_code{};
        }
    }
    fs::remove(p, ec);
    cache[key] = ok;
    return ok;
}

// ---------------------------------------------------------------- registry

std::vector<TestDef>& test_registry() {
    static std::vector<TestDef> r;
    return r;
}

std::vector<BenchDef>& bench_registry() {
    static std::vector<BenchDef> r;
    return r;
}

TestRegistrar::TestRegistrar(const char* c, const char* n, const char* d, TestFn fn) {
    test_registry().push_back({c, n, d, fn});
}

BenchRegistrar::BenchRegistrar(const char* c, const char* n, const char* d, BenchFn fn) {
    bench_registry().push_back({c, n, d, fn});
}

bool selected(const Config& cfg, const std::string& id) {
    auto matches = [&](const std::string& pat) {
        // A bare word matches as a substring; patterns with wildcards must match fully.
        if (pat.find_first_of("*?") == std::string::npos) return id.find(pat) != std::string::npos;
        return glob_match(pat, id);
    };
    if (!cfg.filters.empty() && std::none_of(cfg.filters.begin(), cfg.filters.end(), matches)) return false;
    return std::none_of(cfg.excludes.begin(), cfg.excludes.end(), matches);
}

template <typename Def>
static std::vector<const Def*> ordered(const std::vector<Def>& defs, const std::vector<std::string>& order) {
    std::vector<const Def*> out;
    for (auto& d : defs) out.push_back(&d);
    auto rank = [&](const std::string& c) {
        auto it = std::find(order.begin(), order.end(), c);
        return static_cast<size_t>(it - order.begin());
    };
    std::stable_sort(out.begin(), out.end(), [&](const Def* a, const Def* b) { return rank(a->category) < rank(b->category); });
    return out;
}

// ---------------------------------------------------------------- runner

void force_remove_all(const fs::path& path) {
    const fs::path p = plat::verbatim_path(path);
    std::error_code ec;
    fs::remove_all(p, ec);
    if (!ec) return;
    // Make everything writable (read-only files/dirs block deletion on Windows,
    // read-only dirs block it on POSIX) and retry.
    fs::permissions(p, fs::perms::owner_all, fs::perm_options::add | fs::perm_options::nofollow, ec);
    for (auto it = fs::recursive_directory_iterator(p, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code e2;
        if (!it->is_symlink(e2))
            fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, e2);
    }
    fs::remove_all(p, ec);
    if (ec) throw fs::filesystem_error("remove_all", p, ec);
}

static std::optional<fs::path> make_alt(const std::optional<fs::path>& alt_work, const std::string& leaf) {
    if (!alt_work) return std::nullopt;
    fs::path p = *alt_work / leaf;
    fs::create_directories(p);
    return p;
}

static const std::vector<std::string> kTestOrder = {"apps", "io", "metadata", "dirs", "names", "ops",
                                                    "links", "features", "concurrency"};
static const std::vector<std::string> kBenchOrder = {"io", "latency", "meta", "ops", "scenario"};

void run_tests(const Config& cfg, RunSummary& sum, const TargetInfo& target, const fs::path& work,
               const std::optional<fs::path>& alt_work, Console& con) {
    const std::string tname = path_str(target.path);
    for (const TestDef* def : ordered(test_registry(), kTestOrder)) {
        if (!selected(cfg, def->id())) continue;
        std::string leaf = def->category + "_" + def->name;
        fs::path root = work / "tests" / leaf;
        TestResult r;
        r.target = tname;
        r.category = def->category;
        r.name = def->name;
        r.description = def->description;
        con.progress("running " + def->id() + " ...");
        Timer t;
        std::vector<std::pair<std::string, std::string>> feats;
        try {
            fs::create_directories(root);
            TestContext ctx(cfg, sum.sys, target, root, make_alt(alt_work, leaf), cfg.seed ^ hash64(leaf.data(), leaf.size()));
            try {
                def->fn(ctx);
                r.status = Status::Pass;
            } catch (const SkipSignal& s) {
                r.status = s.unsupported ? Status::Unsupported : Status::Skip;
                r.message = s.reason;
            } catch (const CheckFailure& e) {
                r.status = Status::Fail;
                r.message = e.what();
            } catch (const std::exception& e) {
                r.status = Status::Fail;
                r.message = std::string("unexpected error: ") + e.what();
            }
            r.notes = ctx.notes;
            feats = ctx.features;
        } catch (const std::exception& e) {
            r.status = Status::Fail;
            r.message = std::string("setup error: ") + e.what();
        }
        r.seconds = t.elapsed_s();
        for (auto& [k, v] : feats) sum.features.push_back({tname, k, v});
        con.test_result(r);
        sum.tests.push_back(std::move(r));
        if (!cfg.keep) {
            try {
                force_remove_all(root);
                if (alt_work) force_remove_all(*alt_work / leaf);
            } catch (const std::exception& e) {
                con.warn("cleanup failed for " + def->id() + ": " + e.what());
            }
        }
    }
}

void run_benches(const Config& cfg, RunSummary& sum, const TargetInfo& target, const fs::path& work,
                 const std::optional<fs::path>& alt_work, Console& con, RunLog* log) {
    const std::string tname = path_str(target.path);
    fs::path shared = work / "shared";
    fs::create_directories(shared);
    std::vector<const BenchDef*> defs;
    for (const BenchDef* def : ordered(bench_registry(), kBenchOrder))
        if (selected(cfg, def->id())) defs.push_back(def);

    const unsigned rounds = cfg.warmup + std::max(cfg.repeat, 1u);
    unsigned measured = 0;  // 0 during warm-up
    std::mutex mu;
    auto sink = [&](const BenchResult& res) {
        BenchResult r = res;
        r.round = measured;
        std::lock_guard<std::mutex> lk(mu);
        con.bench_result(r, rounds > 1 ? (measured ? cat("r", measured) : std::string("warm")) : std::string());
        if (!measured) return;
        if (log) log->write(r);
        sum.benches.push_back(std::move(r));
    };
    std::set<std::string> skipped;  // cases that skipped once are not retried
    Timer total;
    for (unsigned round = 1; round <= rounds; ++round) {
        measured = round > cfg.warmup ? round - cfg.warmup : 0;
        Timer round_time;
        const auto cpu0 = plat::cpu_times();
        if (rounds > 1)
            con.line(con.bold(measured ? cat("  -- round ", measured, " of ", cfg.repeat)
                                       : cat("  -- warm-up round ", round, " of ", cfg.warmup, " (not recorded)")));
        for (const BenchDef* def : defs) {
            if (skipped.count(def->id())) continue;
            if (cfg.sync_between) plat::sync_filesystem(work);  // previous case's dirty data must not leak in
            if (cfg.cooldown_s > 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(static_cast<int64_t>(cfg.cooldown_s * 1000)));
            std::string leaf = def->category + "_" + def->name;
            fs::path root = work / "bench" / leaf;
            con.progress("running " + def->id() + " ...");
            try {
                fs::create_directories(root);
                BenchContext ctx(cfg, sum.sys, target, root, make_alt(alt_work, leaf),
                                 cfg.seed ^ hash64(leaf.data(), leaf.size()), shared, sink);
                ctx.round = round;
                try {
                    def->fn(ctx);
                } catch (const SkipSignal& s) {
                    skipped.insert(def->id());
                    con.info(cat(def->id(), ": ", s.unsupported ? "not supported" : "skipped", " (", s.reason, ")"));
                }
                if (round == rounds)
                    for (auto& [k, v] : ctx.features) sum.features.push_back({tname, k, v});
            } catch (const std::exception& e) {
                BenchResult r;
                r.target = tname;
                r.category = def->category;
                r.name = def->name;
                r.params = "-";
                r.failed = true;
                r.note = e.what();
                sink(r);
            }
            if (!cfg.keep) {
                try {
                    force_remove_all(root);
                    if (alt_work) force_remove_all(*alt_work / leaf);
                } catch (const std::exception& e) {
                    con.warn("cleanup failed for " + def->id() + ": " + e.what());
                }
            }
        }
        RoundInfo ri{tname, measured, round_time.elapsed_s(), plat::background_cpu(cpu0, plat::cpu_times())};
        sum.rounds.push_back(ri);
        std::string busy = ri.background_cpu < 0 ? std::string()
                                                 : cat("; other processes used ", fmt_fixed(ri.background_cpu * 100, 0), "% of the CPU");
        if (ri.background_cpu >= 0.10) con.warn(cat("round took ", fmt_fixed(ri.seconds, 1), " s", busy, " -- expect noisy results"));
        else if (rounds > 1) con.info(cat("round took ", fmt_fixed(ri.seconds, 1), " s", busy));
        if (round == 1 && rounds > 1)
            con.info(cat("about ", fmt_fixed(total.elapsed_s() * (rounds - 1) / 60, 1), " min left for this target"));
    }
    if (!cfg.keep) {
        try {
            force_remove_all(shared);
        } catch (const std::exception& e) {
            con.warn(std::string("cleanup failed for shared data: ") + e.what());
        }
    }
}

}  // namespace fsb
