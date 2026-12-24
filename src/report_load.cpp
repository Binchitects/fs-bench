// Loading saved results (JSON reports and JSON-lines run logs) for `fsbench report`.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#include "json.hpp"
#include "report.hpp"

namespace fsb {

namespace {

LatencySummary read_latency(const json::Value& v) {
    LatencySummary l;
    l.count = v["count"].u64();
    l.min_ns = v["min"].number();
    l.mean_ns = v["mean"].number();
    l.stddev_ns = v["stddev"].number();
    l.p50_ns = v["p50"].number();
    l.p90_ns = v["p90"].number();
    l.p99_ns = v["p99"].number();
    l.p999_ns = v["p999"].number();
    l.p9999_ns = v["p9999"].number();
    l.max_ns = v["max"].number();
    const auto& h = v["hist"];
    for (size_t i = 0; i < h.size(); ++i) l.hist.add(h[i][0].u64(), h[i][1].u64());
    return l;
}

BenchResult read_run(const json::Value& v) {
    BenchResult r;
    r.target = v["target"].string();
    r.category = v["category"].string();
    r.name = v["name"].string();
    r.params = v["params"].string();
    r.round = static_cast<unsigned>(v["round"].u64(1));
    r.failed = v["failed"].boolean();
    r.seconds = v["seconds"].number();
    r.bytes = v["bytes"].u64();
    r.ops = v["ops"].u64();
    if (v["metric"].boolean()) {  // absent before format 2.1, when every value followed from bytes, ops and seconds
        r.metric = true;
        r.metric_unit = unit_from_name(v["unit"].string());
        r.metric_value = v["value"].number();
    }
    if (!v["latency_ns"].is_null()) {
        r.has_latency = true;
        r.lat = read_latency(v["latency_ns"]);
    }
    const auto& tl = v["timeline"];
    r.timeline_interval_s = tl["interval_s"].number();
    r.timeline_unit = tl["unit"].string();
    for (size_t i = 0; i < tl["values"].size(); ++i) r.timeline.push_back(tl["values"][i].number());
    r.note = v["note"].string();
    return r;
}

template <typename T>
std::vector<T> read_list(const json::Value& v) {
    std::vector<T> out;
    for (size_t i = 0; i < v.size(); ++i) out.push_back(static_cast<T>(v[i].number()));
    return out;
}

}  // namespace

// Identity of a run independent of its round number, to spot the same run loaded twice
// (e.g. from a report and from the run log written alongside it).
static std::string fingerprint(const BenchResult& r) {
    char secs[64];
    std::snprintf(secs, sizeof(secs), "%.17g|%.17g", r.seconds, r.metric_value);
    return cat(r.target, "|", r.key(), "|", r.round, "|", secs, "|", r.bytes, "|", r.ops, "|", r.lat.count, "|", r.failed);
}

LoadInfo load_results(const fs::path& in, const std::string& label, RunSummary& sum) {
    LoadInfo info;
    std::ifstream f(in, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + path_str(in));
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();

    // A full report is one JSON object; a run log is one run object per line.
    json::Value doc;
    std::vector<json::Value> log_runs;
    bool is_report = false;
    try {
        doc = json::parse(text);
        is_report = doc["tool"].string() == "fsbench" && !doc["version"].is_null();
        if (!is_report) log_runs.push_back(std::move(doc));
    } catch (const std::runtime_error&) {
        std::istringstream lines(text);
        size_t n = 0;
        for (std::string line; std::getline(lines, line);) {
            ++n;
            if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
            try {
                log_runs.push_back(json::parse(line));
            } catch (const std::runtime_error& e) {
                throw std::runtime_error(cat(path_str(in), ":", n, ": ", e.what()));
            }
        }
    }
    if (is_report && doc["version"].string().rfind("1.", 0) == 0)
        throw std::runtime_error(path_str(in) + " is a version 1 report without raw runs; re-run with this fsbench");
    static const json::Value kNone;
    const json::Value& runs = is_report ? doc["runs"] : kNone;

    // Target renaming: one target -> LABEL, several -> LABEL:path.
    std::vector<std::string> names;
    auto note_target = [&](const std::string& t) {
        if (std::find(names.begin(), names.end(), t) == names.end()) names.push_back(t);
    };
    if (is_report)
        for (size_t i = 0; i < doc["targets"].size(); ++i) note_target(doc["targets"][i]["path"].string());
    for (size_t i = 0; i < runs.size(); ++i) note_target(runs[i]["target"].string());
    for (auto& r : log_runs) note_target(r["target"].string());
    auto rename = [&](const std::string& t) { return label.empty() ? t : names.size() > 1 ? label + ":" + t : label; };

    if (is_report) {
        if (sum.started_at.empty()) {
            if (!doc["mode"].string().empty()) sum.mode = doc["mode"].string();
            sum.started_at = doc["started_at"].string();
            const auto& s = doc["system"];
            sum.sys.os = s["os"].string();
            sum.sys.kernel = s["kernel"].string();
            sum.sys.cpu = s["cpu"].string();
            sum.sys.cpu_count = static_cast<unsigned>(s["cpu_count"].u64());
            sum.sys.ram_bytes = s["ram_bytes"].u64();
            sum.sys.hostname = s["hostname"].string();
            sum.sys.privileged = s["privileged"].boolean();
            const auto& c = doc["config"];
            sum.cfg.profile = c["profile"].string();
            sum.cfg.warmup = static_cast<unsigned>(c["warmup"].u64());
            sum.cfg.cooldown_s = c["cooldown_s"].number();
            sum.cfg.file_size = c["file_size"].u64();
            sum.cfg.duration_s = c["duration_s"].number();
            sum.cfg.block_sizes = read_list<size_t>(c["block_sizes"]);
            sum.cfg.rand_block_sizes = read_list<size_t>(c["rand_block_sizes"]);
            sum.cfg.threads = read_list<unsigned>(c["threads"]);
            sum.cfg.read_pcts = read_list<int>(c["read_pcts"]);
            sum.cfg.meta_files = c["meta_files"].u64();
            sum.cfg.tree_files = c["tree_files"].u64();
            sum.cfg.seed = c["seed"].u64();
        } else {
            // Runs are pooled by benchmark parameters; data size and run time are not part of them.
            const auto& c = doc["config"];
            if (c["file_size"].u64() != sum.cfg.file_size)
                info.mismatch += cat(" data size ", fmt_bytes(static_cast<double>(c["file_size"].u64())), " vs ", fmt_bytes(static_cast<double>(sum.cfg.file_size)), ";");
            if (std::abs(c["duration_s"].number() - sum.cfg.duration_s) > 1e-9)
                info.mismatch += cat(" run time ", fmt_fixed(c["duration_s"].number(), 1), " s vs ", fmt_fixed(sum.cfg.duration_s, 1), " s;");
            if (c["meta_files"].u64() != sum.cfg.meta_files)
                info.mismatch += cat(" files ", c["meta_files"].u64(), " vs ", sum.cfg.meta_files, ";");
        }
        sum.total_seconds += doc["total_seconds"].number();
        for (size_t i = 0; i < doc["targets"].size(); ++i) {
            const auto& t = doc["targets"][i];
            std::string name = rename(t["path"].string());
            if (std::any_of(sum.targets.begin(), sum.targets.end(), [&](auto& x) { return path_str(x.path) == name; }))
                continue;
            TargetInfo ti;
            ti.path = u8p(name);
            ti.name = label.empty() ? t["name"].string() : name;
            ti.command = t["command"].string();
            ti.fs.type = t["fs_type"].string();
            ti.fs.device = t["device"].string();
            ti.fs.mount_point = t["mount_point"].string();
            ti.fs.mount_options = t["mount_options"].string();
            ti.fs.volume_label = t["label"].string();
            ti.fs.block_size = t["block_size"].u64();
            ti.fs.total_bytes = t["total_bytes"].u64();
            ti.fs.avail_bytes = t["avail_bytes"].u64();
            ti.fs.max_name_len = t["max_name_len"].u64();
            for (size_t k = 0; k < t["features"].size(); ++k) ti.fs.features.push_back(t["features"][k].string());
            sum.targets.push_back(std::move(ti));
        }
        for (size_t i = 0; i < doc["tests"].size(); ++i) {
            const auto& t = doc["tests"][i];
            TestResult r;
            r.target = rename(t["target"].string());
            r.category = t["category"].string();
            r.name = t["name"].string();
            r.description = t["description"].string();
            const std::string st = t["status"].string();
            r.status = st == "FAIL" ? Status::Fail : st == "N/A" ? Status::Unsupported : st == "SKIP" ? Status::Skip : Status::Pass;
            r.message = t["message"].string();
            r.seconds = t["seconds"].number();
            for (size_t k = 0; k < t["notes"].size(); ++k) r.notes.push_back(t["notes"][k].string());
            sum.tests.push_back(std::move(r));
        }
        for (size_t i = 0; i < doc["rounds"].size(); ++i) {
            const auto& x = doc["rounds"][i];
            sum.rounds.push_back({rename(x["target"].string()), static_cast<unsigned>(x["round"].u64()),
                                  x["seconds"].number(), x["background_cpu"].number(-1)});
        }
        for (size_t i = 0; i < doc["features"].size(); ++i) {
            const auto& x = doc["features"][i];
            sum.features.push_back({rename(x["target"].string()), x["name"].string(), x["value"].string()});
        }
    }
    for (auto& n : names) {  // targets known only from runs (run logs)
        std::string name = rename(n);
        if (std::none_of(sum.targets.begin(), sum.targets.end(), [&](auto& x) { return path_str(x.path) == name; })) {
            TargetInfo ti;
            ti.path = u8p(name);
            ti.name = label.empty() ? "" : name;
            sum.targets.push_back(std::move(ti));
        }
    }

    // Rounds continue after the ones already loaded for the same target; exact duplicates are skipped.
    std::map<std::string, unsigned> offset;
    // Fingerprints use the round number as stored in the file, so only runs from earlier files can match.
    std::set<std::string> seen;
    for (auto& b : sum.benches) offset[b.target] = std::max(offset[b.target], b.round);
    for (size_t i = 0; i < sum.benches.size(); ++i) {
        BenchResult b = sum.benches[i];
        b.round = sum.loaded_rounds.size() > i ? sum.loaded_rounds[i] : b.round;
        seen.insert(fingerprint(b));
    }
    auto add = [&](const json::Value& v) {
        BenchResult r = read_run(v);
        r.target = rename(r.target);
        if (seen.count(fingerprint(r))) {
            ++info.duplicates;
            return;
        }
        sum.loaded_rounds.resize(sum.benches.size(), 0);
        sum.loaded_rounds.push_back(r.round);
        r.round += offset.count(r.target) ? offset[r.target] : 0;
        sum.benches.push_back(std::move(r));
    };
    for (size_t i = 0; i < runs.size(); ++i) add(runs[i]);
    for (auto& v : log_runs) add(v);
    for (auto& b : sum.benches) sum.cfg.repeat = std::max(sum.cfg.repeat, b.round);
    return info;
}

void filter_results(const Config& cfg, RunSummary& sum) {
    auto drop = [&](const std::string& id) { return !selected(cfg, id); };
    std::erase_if(sum.benches, [&](const BenchResult& b) { return drop(b.id()); });
    std::erase_if(sum.tests, [&](const TestResult& t) { return drop(t.id()); });
}

}  // namespace fsb
