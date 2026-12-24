#include "report.hpp"

#include "version.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace fsb {

// ---------------------------------------------------------------- helpers

static size_t display_width(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++n;
    return n;
}

static std::string pad(const std::string& s, size_t w) {
    size_t d = display_width(s);
    return d >= w ? s : s + std::string(w - d, ' ');
}

static std::string lpad(const std::string& s, size_t w) {
    size_t d = display_width(s);
    return d >= w ? s : std::string(w - d, ' ') + s;
}

using Row = std::vector<std::string>;

static void print_table(Console& con, const Row& header, const std::vector<Row>& rows, size_t right_from = 1) {
    std::vector<size_t> w(header.size(), 0);
    for (size_t i = 0; i < header.size(); ++i) w[i] = display_width(header[i]);
    for (auto& r : rows)
        for (size_t i = 0; i < r.size() && i < w.size(); ++i) w[i] = std::max(w[i], display_width(r[i]));
    auto fmt_row = [&](const Row& r) {
        std::string line = "  ";
        for (size_t i = 0; i < w.size(); ++i) {
            std::string cell = i < r.size() ? r[i] : "";
            line += (i >= right_from ? lpad(cell, w[i]) : pad(cell, w[i]));
            if (i + 1 < w.size()) line += "  ";
        }
        return line;
    };
    con.line(con.bold(fmt_row(header)));
    size_t total = 0;
    for (auto x : w) total += x + 2;
    con.line("  " + std::string(total > 2 ? total - 2 : 0, '-'));
    for (auto& r : rows) con.line(fmt_row(r));
}

std::string bench_value_str(const BenchResult& r) {
    if (r.failed) return "ERROR";
    if (r.bytes > 0) return fmt_rate(r.bytes_per_sec());
    if (r.ops == 1) return fmt_duration_ns(r.seconds * 1e9);  // single operation: report its duration
    return fmt_count(r.ops_per_sec()) + " ops/s";
}

// ---------------------------------------------------------------- Console

std::string Console::paint(const char* code, const std::string& s) const {
    if (!color_) return s;
    return std::string("\x1b[") + code + "m" + s + "\x1b[0m";
}

void Console::clear_progress_locked() {
    if (progress_shown_) {
        std::cout << "\r\x1b[K";
        progress_shown_ = false;
    }
}

void Console::progress(const std::string& s) {
    if (!color_) return;  // only on interactive terminals
    std::lock_guard<std::mutex> lk(mu_);
    clear_progress_locked();
    std::cout << dim("  " + s) << std::flush;
    progress_shown_ = true;
}

void Console::section(const std::string& title) {
    std::lock_guard<std::mutex> lk(mu_);
    clear_progress_locked();
    std::cout << "\n" << bold(cyan("== " + title + " ==")) << "\n";
}

void Console::line(const std::string& s) {
    std::lock_guard<std::mutex> lk(mu_);
    clear_progress_locked();
    std::cout << s << "\n";
}

void Console::info(const std::string& s) { line("  " + dim(s)); }

void Console::warn(const std::string& s) { line("  " + yellow("warning: ") + s); }

void Console::test_result(const TestResult& r) {
    std::string tag;
    switch (r.status) {
        case Status::Pass: tag = green("[PASS]"); break;
        case Status::Fail: tag = red("[FAIL]"); break;
        case Status::Unsupported: tag = yellow("[N/A] "); break;
        case Status::Skip: tag = dim("[SKIP]"); break;
    }
    std::string out = "  " + tag + " " + pad(r.id(), 44) + " " + dim(lpad(fmt_duration_ns(r.seconds * 1e9), 9));
    if (!r.message.empty()) {
        std::string msg = r.status == Status::Fail ? red(r.message) : dim(r.message);
        out += "\n         " + msg;
    }
    for (auto& n : r.notes) out += "\n         " + dim("- " + n);
    line(out);
}

void Console::bench_result(const BenchResult& r, const std::string& tag) {
    const std::string pre = "  " + (tag.empty() ? std::string() : dim(pad(tag, 5)) + " ");
    if (r.failed) {
        line(pre + red("[ERR] ") + pad(r.id(), 26) + " " + red(r.note));
        return;
    }
    std::string out = pre + pad(r.id(), 26) + " " + pad(r.params, 34) + " " + bold(lpad(bench_value_str(r), 14));
    if (r.bytes > 0 && r.ops > 1) out += "  " + lpad(fmt_count(r.ops_per_sec()) + " ops/s", 14);
    else if (r.bytes > 0) out += "  " + lpad("in " + fmt_duration_ns(r.seconds * 1e9), 14);
    if (r.has_latency)
        out += dim(cat("  lat avg ", fmt_duration_ns(r.lat.mean_ns), " p50 ", fmt_duration_ns(r.lat.p50_ns), " p99 ",
                       fmt_duration_ns(r.lat.p99_ns), " p99.9 ", fmt_duration_ns(r.lat.p999_ns)));
    if (!r.note.empty()) out += dim("  [" + r.note + "]");
    line(out);
}

// ---------------------------------------------------------------- summaries

void print_system(Console& con, const plat::SystemInfo& sys) {
    con.section("System");
    con.line("  OS       : " + sys.os);
    con.line("  Kernel   : " + sys.kernel);
    con.line("  CPU      : " + sys.cpu + cat(" (", sys.cpu_count, " logical)"));
    con.line("  RAM      : " + fmt_bytes(static_cast<double>(sys.ram_bytes)));
    con.line(std::string("  Privilege: ") + (sys.privileged ? "root/administrator" : "regular user"));
}

void print_target(Console& con, const TargetInfo& t) {
    const auto& f = t.fs;
    con.line("  Path       : " + path_str(t.path));
    con.line("  Filesystem : " + con.bold(f.type) + (f.volume_label.empty() ? "" : "  label=" + f.volume_label));
    con.line("  Device     : " + f.device + "  (mounted at " + f.mount_point + ")");
    con.line(cat("  Capacity   : ", fmt_bytes(static_cast<double>(f.total_bytes)), " total, ",
                 fmt_bytes(static_cast<double>(f.avail_bytes)), " available, block size ", f.block_size));
    if (f.total_inodes) con.line(cat("  Inodes     : ", f.total_inodes, " total, ", f.free_inodes, " free"));
    con.line(cat("  Max name   : ", f.max_name_len));
    if (!f.mount_options.empty()) con.line("  Options    : " + f.mount_options);
    if (!f.features.empty()) {
        std::string s;
        for (auto& x : f.features) s += (s.empty() ? "" : " ") + x;
        if (s != f.mount_options) con.line("  Features   : " + s);
    }
}

// ---------------------------------------------------------------- statistics helpers

// Column label of a target: its filesystem type, or its path when two targets share a type.
static std::string target_label(const RunSummary& sum, const std::string& target);

// "r1 +3% (fastest in 97, slowest in 20); r2 ... of 139 cases" for one target, empty if there is nothing to show.
static std::string round_effect_line(const RunSummary& sum, const std::string& target, bool* flagged) {
    std::vector<const RoundEffect*> es;
    for (auto& e : sum.round_effects)
        if (e.target == target) es.push_back(&e);
    if (es.size() < 2) return {};
    std::string s;
    *flagged = false;
    for (auto* e : es) {
        double d = 100 * (e->rel - 1);
        s += cat(s.empty() ? "" : "; ", "r", e->round, " ", d >= 0 ? "+" : "", fmt_fixed(d, 0), "% (fastest in ", e->best,
                 ", slowest in ", e->worst, ")");
        if (e->flagged()) *flagged = true;
    }
    return cat(s, " of ", es.front()->cases, " cases");
}
static const char* kRoundEffectHint =
    "performance changed between rounds: an SSD write cache filling up, garbage collection, thermal throttling "
    "or other I/O. Precondition with --warmup, add rounds, or space cases with --cooldown";

static std::string target_label(const RunSummary& sum, const std::string& target) {
    std::string type;
    int same = 0;
    for (auto& t : sum.targets) {
        if (path_str(t.path) != target) continue;
        if (!t.name.empty()) return t.name;
        type = t.fs.type;
    }
    if (type.empty()) return target;
    for (auto& t : sum.targets) same += t.fs.type == type;
    return same > 1 ? target : type;
}

static std::string pct_str(double v, int prec = 1) { return fmt_fixed(v * 100, prec) + "%"; }

static std::string signed_pct(double v) {
    if (std::isinf(v)) return v > 0 ? "up from 0" : "down from 0";
    if (v >= 900) return fmt_fixed(1 + v / 100, 1) + "x";
    return (v >= 0 ? "+" : "") + fmt_fixed(v, 1) + "%";
}

static std::string p_str(double p) {
    if (p < 0.001) return "p<.001";
    std::string s = fmt_fixed(p, 3);
    return "p=" + (s.rfind("0.", 0) == 0 ? s.substr(1) : s);
}

static std::string ci_str(const BenchAggregate& a) {
    return a.stats.has_spread() && a.stats.mean != 0 ? "±" + fmt_fixed(a.stats.ci_half_pct(), 1) + "%" : "n/a";
}

static std::string delta_str(const stats::Comparison& c) {
    std::string d = signed_pct(c.diff_pct);
    switch (c.verdict) {
        case stats::Comparison::Verdict::Better: return d + " better " + p_str(c.p);
        case stats::Comparison::Verdict::Worse: return d + " worse " + p_str(c.p);
        case stats::Comparison::Verdict::Same: return d + " n.s. " + p_str(c.p);
        case stats::Comparison::Verdict::Insufficient: return d + " (n<3)";
    }
    return d;
}

static bool drifting(const stats::Sample& s) { return s.n >= 5 && std::abs(s.trend) >= 0.9; }

static void print_bench_stats(Console& con, const RunSummary& sum, const std::vector<std::string>& targets) {
    const bool multi = targets.size() > 1;
    const std::string what = sum.mode == "app" ? "Program" : sum.mode == "impact" ? "Impact" : "Benchmark";
    con.section(multi ? what + " comparison (" + (sum.mode == "impact" ? "geometric " : "") + "mean of runs, 95% CI)" : what + " statistics (across runs)");
    std::map<std::pair<std::string, std::string>, const BenchAggregate*> by;  // (key, target)
    std::vector<std::string> keys;
    for (auto& a : sum.aggregates) {
        if (!by.count({a.key(), a.target}) && std::none_of(keys.begin(), keys.end(), [&](auto& k) { return k == a.key(); }))
            keys.push_back(a.key());
        by[{a.key(), a.target}] = &a;
    }
    std::map<std::pair<std::string, std::string>, const stats::Comparison*> cmp;
    for (auto& c : sum.comparisons) cmp[{c.key, c.target}] = &c.cmp;

    Row header = {sum.mode == "bench" ? "benchmark" : "metric", sum.mode == "bench" ? "params" : ""};
    if (multi) {
        for (auto& t : targets) header.push_back(target_label(sum, t));
        for (size_t i = 1; i < targets.size(); ++i) header.push_back("vs " + target_label(sum, targets[0]) + ": " + target_label(sum, targets[i]));
    } else {
        for (const char* h : {"n", "mean", "95% CI", "CV", "min", "max", "p99 lat", "stability"}) header.push_back(h);
    }
    std::vector<Row> rows;
    for (auto& k : keys) {
        const BenchAggregate* first = nullptr;
        for (auto& t : targets)
            if (auto it = by.find({k, t}); it != by.end() && !first) first = it->second;
        Row r = {first->id(), first->params};
        if (multi) {
            for (auto& t : targets) {
                auto it = by.find({k, t});
                if (it == by.end()) r.push_back("-");
                else if (it->second->values.empty()) r.push_back("ERROR");
                else r.push_back(fmt_value(it->second->stats.mean, it->second->unit) + " " + ci_str(*it->second));
            }
            for (size_t i = 1; i < targets.size(); ++i) {
                auto it = cmp.find({k, targets[i]});
                r.push_back(it == cmp.end() ? "-" : delta_str(*it->second));
            }
        } else {
            const auto& a = *first;
            if (a.values.empty()) {
                r.push_back(cat(a.failed_runs, " failed"));
            } else {
                const auto& st = a.stats;
                r.push_back(std::to_string(st.n) + (a.failed_runs ? cat("+", a.failed_runs, "F") : std::string()));
                r.push_back(fmt_value(st.mean, a.unit));
                r.push_back(ci_str(a));
                r.push_back(st.has_spread() ? pct_str(st.cv) : "n/a");
                r.push_back(fmt_value(st.min, a.unit));
                r.push_back(fmt_value(st.max, a.unit));
                r.push_back(a.has_latency ? fmt_duration_ns(a.lat.p99_ns) : "");
                r.push_back(std::string(stats::stability(st)) + (drifting(st) ? ", drift" : ""));
            }
        }
        rows.push_back(r);
    }
    print_table(con, header, rows, 2);
    for (auto& a : sum.aggregates)
        if (a.values.empty() && !a.error.empty())
            con.line(con.red("  failed: ") + a.id() + (multi ? " [" + target_label(sum, a.target) + "]" : "") + ": " + a.error);

    // Run-to-run quality overview.
    std::map<std::string, int> stab;
    std::vector<const BenchAggregate*> noisy, drift;
    for (auto& a : sum.aggregates) {
        if (a.values.empty()) continue;
        std::string label = stats::stability(a.stats);
        stab[label]++;
        if (label == "noisy" || label == "unstable") noisy.push_back(&a);
        if (drifting(a.stats)) drift.push_back(&a);
    }
    std::string line;
    for (const char* l : {"stable", "ok", "noisy", "unstable", "single run"})
        if (stab[l]) line += cat(line.empty() ? "" : ", ", stab[l], " ", l);
    con.line("\n  Run-to-run variation (CV): " + line + con.dim("   [stable <=2%, ok <=5%, noisy <=10%]"));
    double bg_sum = 0, bg_max = 0;
    int bg_n = 0;
    for (auto& r : sum.rounds)
        if (r.background_cpu >= 0) bg_sum += r.background_cpu, bg_max = std::max(bg_max, r.background_cpu), ++bg_n;
    if (bg_n) {
        std::string msg = cat("  Other processes used ", fmt_fixed(100 * bg_sum / bg_n, 0), "% of the CPU on average (max ",
                              fmt_fixed(100 * bg_max, 0), "%) while benchmarks ran");
        con.line(bg_max >= 0.10 ? con.yellow(msg + "; quiet the system for more stable numbers") : msg);
    }
    for (auto& t : sum.targets) {
        bool flagged = false;
        std::string effects = round_effect_line(sum, path_str(t.path), &flagged);
        if (effects.empty()) continue;
        std::string head = "  Typical speed per round vs. each case's median" +
                           (multi ? " [" + target_label(sum, path_str(t.path)) + "]" : std::string()) + ": ";
        con.line(flagged ? con.yellow(head + effects) + "\n" + con.yellow(std::string("    ") + kRoundEffectHint) : head + effects);
    }
    std::sort(noisy.begin(), noisy.end(), [](auto* a, auto* b) { return a->stats.cv > b->stats.cv; });
    for (size_t i = 0; i < noisy.size() && i < 8; ++i)
        con.line(con.yellow(cat("    CV ", pct_str(noisy[i]->stats.cv), "  ")) + noisy[i]->id() + " " + noisy[i]->params +
                 (multi ? " [" + target_label(sum, noisy[i]->target) + "]" : ""));
    if (noisy.size() > 8) con.line(con.dim(cat("    ... and ", noisy.size() - 8, " more")));
    for (auto* a : drift)
        con.line(con.yellow("  drift: ") + a->id() + " " + a->params +
                 cat(" changes steadily across rounds (Spearman ", fmt_fixed(a->stats.trend, 2),
                     "): thermal throttling, a filling SLC cache or background work?"));
    if (multi && !sum.comparisons.empty()) {
        int better = 0, worse = 0, same = 0, insufficient = 0;
        for (auto& c : sum.comparisons) {
            switch (c.cmp.verdict) {
                case stats::Comparison::Verdict::Better: ++better; break;
                case stats::Comparison::Verdict::Worse: ++worse; break;
                case stats::Comparison::Verdict::Same: ++same; break;
                case stats::Comparison::Verdict::Insufficient: ++insufficient; break;
            }
        }
        con.line(cat("  Welch t-test vs ", target_label(sum, targets[0]), ": ", better, " better, ", worse, " worse, ", same,
                     " not significant", insufficient ? cat(", ", insufficient, " with fewer than 3 runs") : std::string(),
                     " (alpha = 0.05)"));
        con.line(con.dim(cat("  With ", sum.comparisons.size(),
                             " comparisons, about 1 in 20 'significant' results is expected by chance alone.")));
        if (sum.mode != "bench") con.line(con.dim("  All of these are costs: 'worse' means more time, bytes or delay than the baseline."));
    }
}

void print_summary(Console& con, const RunSummary& sum) {
    std::vector<std::string> targets;
    for (auto& t : sum.targets) targets.push_back(path_str(t.path));

    if (!sum.tests.empty()) {
        con.section("Test summary");
        std::vector<Row> rows;
        for (auto& t : targets) {
            std::map<Status, int> c;
            for (auto& r : sum.tests)
                if (r.target == t) c[r.status]++;
            rows.push_back({t, std::to_string(c[Status::Pass]), std::to_string(c[Status::Fail]),
                            std::to_string(c[Status::Unsupported]), std::to_string(c[Status::Skip])});
        }
        print_table(con, {"target", "pass", "fail", "n/a", "skip"}, rows);
        bool any_fail = false;
        for (auto& r : sum.tests) {
            if (r.status != Status::Fail) continue;
            if (!any_fail) con.line("\n  " + con.red("Failures:"));
            any_fail = true;
            con.line("  - " + (targets.size() > 1 ? "[" + r.target + "] " : "") + r.id() + ": " + r.message);
        }
    }

    if (!sum.features.empty()) {
        con.section("Filesystem feature matrix");
        std::vector<std::string> names;
        std::map<std::pair<std::string, std::string>, std::string> val;
        for (auto& f : sum.features) {
            if (std::find(names.begin(), names.end(), f.name) == names.end()) names.push_back(f.name);
            val[{f.name, f.target}] = f.value;
        }
        Row header = {"feature"};
        for (auto& t : sum.targets) header.push_back(t.fs.type.empty() ? path_str(t.path) : t.fs.type);
        std::vector<Row> rows;
        for (auto& n : names) {
            Row r = {n};
            for (auto& t : targets) {
                auto it = val.find({n, t});
                r.push_back(it == val.end() ? "-" : it->second);
            }
            rows.push_back(r);
        }
        print_table(con, header, rows, 99);
    }

    if (!sum.aggregates.empty()) print_bench_stats(con, sum, targets);
    con.line(cat("\n  Total time: ", fmt_fixed(sum.total_seconds, 1), " s"));
}

// ---------------------------------------------------------------- JSON

namespace {

std::string jstr(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            case '<': o += "\\u003c"; break;  // keeps "</script>" out of the HTML report
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    o += buf;
                } else {
                    o += static_cast<char>(c);
                }
        }
    }
    return o + "\"";
}

std::string jnum(double v) {
    if (!(v == v) || v > 1e300 || v < -1e300) return "null";
    std::ostringstream os;
    os.precision(10);
    os << v;
    return os.str();
}

std::string jbool(bool b) { return b ? "true" : "false"; }

template <typename T, typename F>
std::string jarr(const std::vector<T>& v, F f) {
    std::string o = "[";
    for (size_t i = 0; i < v.size(); ++i) o += (i ? "," : "") + f(v[i]);
    return o + "]";
}

std::string jstrs(const std::vector<std::string>& v) { return jarr(v, jstr); }

template <typename T>
std::string jnums(const std::vector<T>& v) {
    return jarr(v, [](T x) { return jnum(static_cast<double>(x)); });
}

std::string jlatency(const LatencySummary& l) {
    std::string hist = "[";
    const auto& c = l.hist.counts();
    bool first = true;
    for (size_t i = 0; i < c.size(); ++i) {
        if (!c[i]) continue;
        hist += cat(first ? "" : ",", "[", LatencyHistogram::bucket_lower(i), ",", c[i], "]");
        first = false;
    }
    hist += "]";
    return cat("{\"count\": ", l.count, ", \"min\": ", jnum(l.min_ns), ", \"mean\": ", jnum(l.mean_ns),
               ", \"stddev\": ", jnum(l.stddev_ns), ", \"p50\": ", jnum(l.p50_ns), ", \"p90\": ", jnum(l.p90_ns),
               ", \"p99\": ", jnum(l.p99_ns), ", \"p999\": ", jnum(l.p999_ns), ", \"p9999\": ", jnum(l.p9999_ns),
               ", \"max\": ", jnum(l.max_ns), ", \"hist\": ", hist, "}");
}

std::string jsample(const stats::Sample& s) {
    return cat("{\"n\": ", s.n, ", \"mean\": ", jnum(s.mean), ", \"median\": ", jnum(s.median), ", \"stddev\": ",
               jnum(s.stddev), ", \"cv\": ", jnum(s.cv), ", \"min\": ", jnum(s.min), ", \"max\": ", jnum(s.max),
               ", \"q1\": ", jnum(s.q1), ", \"q3\": ", jnum(s.q3), ", \"mad\": ", jnum(s.mad), ", \"ci95_lo\": ",
               jnum(s.ci_lo), ", \"ci95_hi\": ", jnum(s.ci_hi), ", \"outliers\": ", s.outliers, ", \"trend\": ",
               jnum(s.trend), ", \"stability\": ", jstr(stats::stability(s)), "}");
}

std::string jtimeline(const std::vector<double>& v, double interval, const std::string& unit) {
    return cat("{\"interval_s\": ", jnum(interval), unit.empty() ? std::string() : ", \"unit\": " + jstr(unit), ", \"values\": ", jnums(v), "}");
}

std::string jrun(const BenchResult& b) {
    std::string o = cat("{\"target\": ", jstr(b.target), ", \"id\": ", jstr(b.id()), ", \"category\": ", jstr(b.category),
                        ", \"name\": ", jstr(b.name), ", \"params\": ", jstr(b.params), ", \"round\": ", b.round,
                        ", \"failed\": ", jbool(b.failed), ", \"seconds\": ", jnum(b.seconds), ", \"bytes\": ", b.bytes,
                        ", \"ops\": ", b.ops, ", \"unit\": ", jstr(unit_name(b.unit())), ", \"value\": ", jnum(b.value()),
                        ", \"bytes_per_sec\": ", jnum(b.bytes_per_sec()), ", \"ops_per_sec\": ", jnum(b.ops_per_sec()));
    if (b.metric) o += ", \"metric\": true";
    if (b.has_latency) o += ", \"latency_ns\": " + jlatency(b.lat);
    if (!b.timeline.empty()) o += ", \"timeline\": " + jtimeline(b.timeline, b.timeline_interval_s, b.timeline_unit);
    return o + ", \"note\": " + jstr(b.note) + "}";
}

}  // namespace

std::string json_document(const RunSummary& sum) {
    std::ostringstream o;
    const auto& c = sum.cfg;
    o << "{\n  \"tool\": \"fsbench\",\n  \"version\": \"2.1\",\n";
    o << "  \"tool_version\": " << jstr(FSBENCH_VERSION) << ",\n  \"mode\": " << jstr(sum.mode) << ",\n";
    o << "  \"platform\": " << jstr(plat::platform_name()) << ",\n";
    o << "  \"started_at\": " << jstr(sum.started_at) << ",\n";
    o << "  \"total_seconds\": " << jnum(sum.total_seconds) << ",\n";
    o << "  \"config\": {\"profile\": " << jstr(c.profile) << ", \"repeat\": " << c.repeat << ", \"warmup\": " << c.warmup
      << ", \"cooldown_s\": " << jnum(c.cooldown_s) << ", \"file_size\": " << c.file_size
      << ", \"duration_s\": " << jnum(c.duration_s) << ", \"block_sizes\": " << jnums(c.block_sizes)
      << ", \"rand_block_sizes\": " << jnums(c.rand_block_sizes) << ", \"threads\": " << jnums(c.threads)
      << ", \"io_modes\": " << jstrs(c.io_modes) << ", \"read_pcts\": " << jnums(c.read_pcts)
      << ", \"meta_files\": " << c.meta_files << ", \"tree_files\": " << c.tree_files << ", \"seed\": " << c.seed
      << ", \"filters\": " << jstrs(c.filters) << ", \"excludes\": " << jstrs(c.excludes) << "},\n";
    const auto& s = sum.sys;
    o << "  \"system\": {\"os\": " << jstr(s.os) << ", \"kernel\": " << jstr(s.kernel) << ", \"cpu\": " << jstr(s.cpu)
      << ", \"cpu_count\": " << s.cpu_count << ", \"ram_bytes\": " << s.ram_bytes
      << ", \"hostname\": " << jstr(s.hostname) << ", \"privileged\": " << jbool(s.privileged) << "},\n";

    o << "  \"targets\": [";
    for (size_t i = 0; i < sum.targets.size(); ++i) {
        const auto& t = sum.targets[i];
        const auto& f = t.fs;
        o << (i ? "," : "") << "\n    {\"path\": " << jstr(path_str(t.path)) << ", \"fs_type\": " << jstr(f.type)
          << ", \"device\": " << jstr(f.device) << ", \"mount_point\": " << jstr(f.mount_point)
          << ", \"mount_options\": " << jstr(f.mount_options) << ", \"label\": " << jstr(f.volume_label)
          << ", \"block_size\": " << f.block_size << ", \"total_bytes\": " << f.total_bytes
          << ", \"avail_bytes\": " << f.avail_bytes << ", \"max_name_len\": " << f.max_name_len
          << ", \"features\": " << jstrs(f.features) << ", \"name\": " << jstr(t.name)
          << ", \"command\": " << jstr(t.command) << "}";
    }
    o << "\n  ],\n";

    o << "  \"tests\": [";
    for (size_t i = 0; i < sum.tests.size(); ++i) {
        const auto& r = sum.tests[i];
        o << (i ? "," : "") << "\n    {\"target\": " << jstr(r.target) << ", \"id\": " << jstr(r.id())
          << ", \"category\": " << jstr(r.category) << ", \"name\": " << jstr(r.name)
          << ", \"description\": " << jstr(r.description) << ", \"status\": " << jstr(status_name(r.status))
          << ", \"message\": " << jstr(r.message) << ", \"seconds\": " << jnum(r.seconds)
          << ", \"notes\": " << jstrs(r.notes) << "}";
    }
    o << "\n  ],\n";

    o << "  \"features\": [";
    for (size_t i = 0; i < sum.features.size(); ++i) {
        const auto& f = sum.features[i];
        o << (i ? "," : "") << "\n    {\"target\": " << jstr(f.target) << ", \"name\": " << jstr(f.name)
          << ", \"value\": " << jstr(f.value) << "}";
    }
    o << "\n  ],\n";

    o << "  \"runs\": [";
    for (size_t i = 0; i < sum.benches.size(); ++i) o << (i ? "," : "") << "\n    " << jrun(sum.benches[i]);
    o << "\n  ],\n";

    o << "  \"aggregates\": [";
    for (size_t i = 0; i < sum.aggregates.size(); ++i) {
        const auto& a = sum.aggregates[i];
        o << (i ? "," : "") << "\n    {\"target\": " << jstr(a.target) << ", \"id\": " << jstr(a.id())
          << ", \"category\": " << jstr(a.category) << ", \"name\": " << jstr(a.name) << ", \"params\": " << jstr(a.params)
          << ", \"unit\": " << jstr(unit_name(a.unit)) << ", \"higher_is_better\": " << jbool(higher_is_better(a.unit))
          << ", \"values\": " << jnums(a.values) << ", \"rounds\": " << jnums(a.rounds)
          << ", \"failed_runs\": " << a.failed_runs << ", \"error\": " << jstr(a.error)
          << ", \"stats\": " << jsample(a.stats);
        if (a.has_latency) o << ", \"p99_runs\": " << jsample(a.p99_runs) << ", \"latency_ns\": " << jlatency(a.lat);
        if (!a.timeline.empty()) o << ", \"timeline\": " << jtimeline(a.timeline, a.timeline_interval_s, a.timeline_unit);
        o << ", \"note\": " << jstr(a.note) << "}";
    }
    o << "\n  ],\n";

    o << "  \"rounds\": [";
    for (size_t i = 0; i < sum.rounds.size(); ++i) {
        const auto& r = sum.rounds[i];
        o << (i ? "," : "") << "\n    {\"target\": " << jstr(r.target) << ", \"round\": " << r.round
          << ", \"seconds\": " << jnum(r.seconds) << ", \"background_cpu\": " << jnum(r.background_cpu) << "}";
    }
    o << "\n  ],\n";

    o << "  \"round_effects\": [";
    for (size_t i = 0; i < sum.round_effects.size(); ++i) {
        const auto& e = sum.round_effects[i];
        o << (i ? "," : "") << "\n    {\"target\": " << jstr(e.target) << ", \"round\": " << e.round
          << ", \"rel\": " << jnum(e.rel) << ", \"rel_q1\": " << jnum(e.rel_q1) << ", \"rel_q3\": " << jnum(e.rel_q3)
          << ", \"cases\": " << e.cases << ", \"best\": " << e.best << ", \"worst\": " << e.worst
          << ", \"flagged\": " << (e.flagged() ? "true" : "false") << "}";
    }
    o << "\n  ],\n";

    o << "  \"comparisons\": [";
    for (size_t i = 0; i < sum.comparisons.size(); ++i) {
        const auto& c2 = sum.comparisons[i];
        const auto& m = c2.cmp;
        o << (i ? "," : "") << "\n    {\"key\": " << jstr(c2.key) << ", \"target\": " << jstr(c2.target)
          << ", \"baseline\": " << jstr(c2.baseline) << ", \"diff_pct\": " << jnum(m.diff_pct)
          << ", \"diff_ci95_lo_pct\": " << jnum(m.diff_lo_pct) << ", \"diff_ci95_hi_pct\": " << jnum(m.diff_hi_pct)
          << ", \"t\": " << jnum(m.t) << ", \"df\": " << jnum(m.df) << ", \"p\": " << jnum(m.p)
          << ", \"verdict\": " << jstr(stats::verdict_name(m.verdict)) << "}";
    }
    o << "\n  ]\n}\n";
    return o.str();
}

void write_json(const fs::path& out, const RunSummary& sum) {
    std::ofstream o(out, std::ios::binary);
    if (!o) throw std::runtime_error("cannot write " + path_str(out));
    o << json_document(sum);
}

RunLog::RunLog(const fs::path& p) : out_(p, std::ios::binary | std::ios::app) {
    if (!out_) throw std::runtime_error("cannot write " + path_str(p));
}

void RunLog::write(const BenchResult& r) {
    out_ << jrun(r) << "\n";
    out_.flush();
}

// ---------------------------------------------------------------- CSV

static std::string csv(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) o += c == '"' ? std::string("\"\"") : std::string(1, c);
    return o + "\"";
}

static fs::path sibling(const fs::path& out, const std::string& suffix) {
    fs::path p = out;
    p.replace_filename(out.stem().string() + suffix + out.extension().string());
    return p;
}

void write_csv(const fs::path& out, const RunSummary& sum) {
    {
        std::ofstream o(out, std::ios::binary);
        if (!o) throw std::runtime_error("cannot write " + path_str(out));
        o << "target,category,name,params,unit,n,failed_runs,mean,median,stddev,cv_pct,ci95_lo,ci95_hi,min,max,q1,q3,"
             "outliers,trend,stability,lat_mean_us,lat_p50_us,lat_p99_us,lat_p999_us,lat_p9999_us,lat_max_us,"
             "p99_run_cv_pct,note\n";
        for (auto& a : sum.aggregates) {
            const auto& s = a.stats;
            o << csv(a.target) << "," << a.category << "," << a.name << "," << csv(a.params) << "," << unit_name(a.unit)
              << "," << s.n << "," << a.failed_runs << "," << jnum(s.mean) << "," << jnum(s.median) << ","
              << jnum(s.stddev) << "," << jnum(s.cv * 100) << "," << jnum(s.ci_lo) << "," << jnum(s.ci_hi) << ","
              << jnum(s.min) << "," << jnum(s.max) << "," << jnum(s.q1) << "," << jnum(s.q3) << "," << s.outliers
              << "," << jnum(s.trend) << "," << stats::stability(s) << ",";
            if (a.has_latency) {
                const auto& l = a.lat;
                o << jnum(l.mean_ns / 1e3) << "," << jnum(l.p50_ns / 1e3) << "," << jnum(l.p99_ns / 1e3) << ","
                  << jnum(l.p999_ns / 1e3) << "," << jnum(l.p9999_ns / 1e3) << "," << jnum(l.max_ns / 1e3) << ","
                  << jnum(a.p99_runs.cv * 100);
            } else {
                o << ",,,,,,";
            }
            o << "," << csv(a.values.empty() ? a.error : a.note) << "\n";
        }
    }
    {
        std::ofstream o(sibling(out, "_runs"), std::ios::binary);
        o << "target,category,name,params,round,seconds,bytes,ops,unit,value,mib_per_sec,ops_per_sec,"
             "lat_mean_us,lat_p50_us,lat_p90_us,lat_p99_us,lat_p999_us,lat_max_us,failed,note\n";
        for (auto& b : sum.benches) {
            o << csv(b.target) << "," << b.category << "," << b.name << "," << csv(b.params) << "," << b.round << ","
              << jnum(b.seconds) << "," << b.bytes << "," << b.ops << "," << unit_name(b.unit()) << ","
              << jnum(b.value()) << "," << jnum(b.bytes_per_sec() / 1048576.0) << "," << jnum(b.ops_per_sec()) << ",";
            if (b.has_latency) {
                const auto& l = b.lat;
                o << jnum(l.mean_ns / 1e3) << "," << jnum(l.p50_ns / 1e3) << "," << jnum(l.p90_ns / 1e3) << ","
                  << jnum(l.p99_ns / 1e3) << "," << jnum(l.p999_ns / 1e3) << "," << jnum(l.max_ns / 1e3);
            } else {
                o << ",,,,,";
            }
            o << "," << (b.failed ? 1 : 0) << "," << csv(b.note) << "\n";
        }
    }
    if (!sum.comparisons.empty()) {
        std::ofstream o(sibling(out, "_compare"), std::ios::binary);
        o << "benchmark,params,target,baseline,diff_pct,diff_ci95_lo_pct,diff_ci95_hi_pct,t,df,p,verdict\n";
        for (auto& c : sum.comparisons) {
            auto bar = c.key.find('|');
            o << csv(c.key.substr(0, bar)) << "," << csv(c.key.substr(bar + 1)) << "," << csv(c.target) << ","
              << csv(c.baseline) << "," << jnum(c.cmp.diff_pct) << "," << jnum(c.cmp.diff_lo_pct) << ","
              << jnum(c.cmp.diff_hi_pct) << "," << jnum(c.cmp.t) << "," << jnum(c.cmp.df) << "," << jnum(c.cmp.p)
              << "," << stats::verdict_name(c.cmp.verdict) << "\n";
        }
    }
    std::ofstream o(sibling(out, "_tests"), std::ios::binary);
    o << "target,category,name,status,seconds,message,notes\n";
    for (auto& r : sum.tests) {
        std::string notes;
        for (auto& n : r.notes) notes += (notes.empty() ? "" : "; ") + n;
        o << csv(r.target) << "," << r.category << "," << r.name << "," << status_name(r.status) << ","
          << jnum(r.seconds) << "," << csv(r.message) << "," << csv(notes) << "\n";
    }
}

// ---------------------------------------------------------------- Markdown

static std::string md(const std::string& s) {
    std::string o;
    for (char c : s) o += c == '|' ? std::string("\\|") : std::string(1, c);
    return o;
}

void write_markdown(const fs::path& out, const RunSummary& sum) {
    std::ofstream o(out, std::ios::binary);
    if (!o) throw std::runtime_error("cannot write " + path_str(out));
    const auto& s = sum.sys;
    const auto& c = sum.cfg;
    o << (sum.mode == "app" ? "# Program cost report\n\n" : sum.mode == "impact" ? "# Program impact report\n\n" : "# Filesystem test & benchmark report\n\n");
    o << "- **Started:** " << sum.started_at << "  \n- **OS:** " << md(s.os) << " (" << md(s.kernel) << ")  \n"
      << "- **CPU:** " << md(s.cpu) << " (" << s.cpu_count << " logical)  \n- **RAM:** "
      << fmt_bytes(static_cast<double>(s.ram_bytes)) << "  \n"
      << "- **Profile:** " << c.profile << ", " << c.repeat << " measured round(s)"
      << (c.warmup ? cat(" after ", c.warmup, " warm-up round(s)") : std::string())
      << (sum.mode == "bench" ? ", data size " + fmt_bytes(static_cast<double>(c.file_size)) : std::string())
      << (c.duration_s > 0 ? ", " + fmt_fixed(c.duration_s, 1) + " s per timed run  \n" : std::string("  \n"))
      << "- **Total time:** " << fmt_fixed(sum.total_seconds / 60, 1) << " min\n";
    {
        double bg_sum = 0, bg_max = 0;
        int bg_n = 0;
        for (auto& r : sum.rounds)
            if (r.background_cpu >= 0) bg_sum += r.background_cpu, bg_max = std::max(bg_max, r.background_cpu), ++bg_n;
        if (bg_n)
            o << "- **Background CPU load:** other processes used " << fmt_fixed(100 * bg_sum / bg_n, 0)
              << "% of the CPU on average (max " << fmt_fixed(100 * bg_max, 0) << "%) during the benchmark rounds\n";
        for (auto& t : sum.targets) {
            bool flagged = false;
            std::string line = round_effect_line(sum, path_str(t.path), &flagged);
            if (line.empty()) continue;
            o << "- **Typical speed per round" << (sum.targets.size() > 1 ? " (" + md(target_label(sum, path_str(t.path))) + ")" : "")
              << ":** " << line << " vs. each case's median" << (flagged ? cat(" -- **", kRoundEffectHint, "**") : "") << "\n";
        }
    }
    o << "\n";

    if (sum.mode != "bench") {
        o << "## Programs\n\n| Name | Command |\n|---|---|\n";
        for (auto& t : sum.targets) o << "| " << md(target_label(sum, path_str(t.path))) << " | " << (t.command.empty() ? "(none)" : "`" + md(t.command) + "`") << " |\n";
        o << "\n";
    }
    o << "## Targets\n\n| Path | Filesystem | Device | Block | Capacity | Options |\n|---|---|---|---|---|---|\n";
    for (auto& t : sum.targets)
        o << "| " << md(path_str(t.path)) << " | " << md(t.fs.type) << " | " << md(t.fs.device) << " | "
          << t.fs.block_size << " | " << fmt_bytes(static_cast<double>(t.fs.total_bytes)) << " | "
          << md(t.fs.mount_options) << " |\n";

    if (!sum.tests.empty()) {
        o << "\n## Functional tests\n\n| Target | Test | Status | Details |\n|---|---|---|---|\n";
        for (auto& r : sum.tests) {
            std::string details = r.message;
            for (auto& n : r.notes) details += (details.empty() ? "" : "<br>") + n;
            o << "| " << md(r.target) << " | `" << r.id() << "` | " << status_name(r.status) << " | " << md(details)
              << " |\n";
        }
    }

    if (!sum.features.empty()) {
        o << "\n## Feature matrix\n\n| Feature |";
        for (auto& t : sum.targets) o << " " << md(target_label(sum, path_str(t.path))) << " |";
        o << "\n|---|";
        for (size_t i = 0; i < sum.targets.size(); ++i) o << "---|";
        o << "\n";
        std::vector<std::string> names;
        std::map<std::pair<std::string, std::string>, std::string> val;
        for (auto& f : sum.features) {
            if (std::find(names.begin(), names.end(), f.name) == names.end()) names.push_back(f.name);
            val[{f.name, f.target}] = f.value;
        }
        for (auto& n : names) {
            o << "| " << md(n) << " |";
            for (auto& t : sum.targets) {
                auto it = val.find({n, path_str(t.path)});
                o << " " << (it == val.end() ? "-" : md(it->second)) << " |";
            }
            o << "\n";
        }
    }

    if (!sum.aggregates.empty()) {
        o << "\n## Benchmark statistics\n\n"
             "Each value is the " << (sum.mode == "impact" ? "geometric " : "") << "mean over the measured rounds. **95% CI** is the Student-t confidence interval of "
             "the mean, **CV** the run-to-run coefficient of variation, **trend** the Spearman correlation of the "
             "value with the round number (close to +-1 = steady drift). Latency percentiles are pooled over every "
             "operation of every round.\n";
        std::string cat_name;
        for (auto& a : sum.aggregates) {
            if (a.category != cat_name) {
                cat_name = a.category;
                o << "\n### " << cat_name << "\n\n| Target | Benchmark | Params | n | Mean | 95% CI | CV | Min | Max | "
                     "Trend | Stability | p50 | p99 | p99.9 |\n|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n";
            }
            const auto& st = a.stats;
            o << "| " << md(target_label(sum, a.target)) << " | `" << a.id() << "` | " << md(a.params) << " | ";
            if (a.values.empty()) {
                o << "0 | ERROR: " << md(a.error) << " | | | | | | | | | |\n";
                continue;
            }
            o << st.n << (a.failed_runs ? cat(" (+", a.failed_runs, " failed)") : std::string()) << " | "
              << fmt_value(st.mean, a.unit) << " | "
              << (st.has_spread() ? fmt_value(st.ci_lo, a.unit) + " – " + fmt_value(st.ci_hi, a.unit) : "n/a") << " | "
              << (st.has_spread() ? pct_str(st.cv) : "n/a") << " | " << fmt_value(st.min, a.unit) << " | "
              << fmt_value(st.max, a.unit) << " | " << (st.n >= 4 ? fmt_fixed(st.trend, 2) : "") << " | "
              << stats::stability(st) << " | ";
            if (a.has_latency)
                o << fmt_duration_ns(a.lat.p50_ns) << " | " << fmt_duration_ns(a.lat.p99_ns) << " | "
                  << fmt_duration_ns(a.lat.p999_ns) << " |\n";
            else
                o << " | | |\n";
        }
    }

    if (!sum.comparisons.empty()) {
        o << "\n## Target comparison (Welch's t-test vs. " << md(target_label(sum, sum.comparisons[0].baseline))
          << ")\n\n| Benchmark | Params | Target | Difference | 95% CI of difference | p | Verdict |\n"
             "|---|---|---|---|---|---|---|\n";
        for (auto& c2 : sum.comparisons) {
            auto bar = c2.key.find('|');
            const auto& m = c2.cmp;
            o << "| `" << c2.key.substr(0, bar) << "` | " << md(c2.key.substr(bar + 1)) << " | "
              << md(target_label(sum, c2.target)) << " | " << signed_pct(m.diff_pct) << " | "
              << (m.verdict == stats::Comparison::Verdict::Insufficient && m.df == 0
                      ? std::string("n/a")
                      : signed_pct(m.diff_lo_pct) + " … " + signed_pct(m.diff_hi_pct))
              << " | " << jnum(m.p) << " | " << stats::verdict_name(m.verdict) << " |\n";
        }
        o << "\nWith " << sum.comparisons.size()
          << " comparisons at alpha = 0.05, about one in twenty significant results is expected by chance.\n";
    }
}

}  // namespace fsb
