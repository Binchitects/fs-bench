// fsbench - filesystem functional test suite and benchmark.
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <memory>
#include <string>

#ifdef _WIN32
#include <io.h>
#include <process.h>
#define fsb_isatty(f) _isatty(_fileno(f))
#define fsb_getpid() _getpid()
#else
#include <unistd.h>
#define fsb_isatty(f) isatty(fileno(f))
#define fsb_getpid() getpid()
#endif

#include "framework.hpp"
#include "report.hpp"

using namespace fsb;

static const char* kUsage = R"(fsbench - filesystem functional tests and performance benchmarks

Usage: fsbench [command] [options]
       fsbench report FILE[=LABEL] [FILE[=LABEL] ...] [report options]

Commands:
  all        run functional tests, then benchmarks (default)
  test       run functional tests only
  bench      run benchmarks only
  list       list all tests and benchmarks
  info       show system and filesystem information for the targets
  report     merge saved results (--json reports or --log run logs) from one or
             more invocations, recompute the statistics and write new reports.
             FILE=LABEL renames that file's targets (e.g. run-a.json=before)

Options:
  -t, --target DIR         directory on the filesystem under test (repeat to compare
                           several filesystems side by side; default: current dir)
  -a, --alt-target DIR     directory on a *different* filesystem, enables cross-device
                           move/copy tests and benchmarks
  -p, --profile NAME       quick | standard | full            (default: standard)
  -f, --filter LIST        only run cases matching these comma-separated patterns,
                           matched against "category/name"; '*' and '?' wildcards,
                           plain words match as substrings   (e.g. "io/*,copy")
  -x, --exclude LIST       skip cases matching these patterns
      --file-size SIZE     data size for throughput benchmarks  (e.g. 512M, 4G)
      --duration TIME      time per random-I/O / latency run   (e.g. 5s, 500ms)
      --block-sizes LIST   sequential block sizes              (e.g. 4K,64K,1M)
      --rand-block-sizes L random I/O block sizes              (e.g. 4K,16K)
      --threads LIST       thread counts for scaling runs      (e.g. 1,4,16)
      --io-modes LIST      buffered,direct                     (default: both)
      --files N            file count for metadata benchmarks
      --tree-files N       file count for tree copy/move/delete benchmarks
      --rw-mix LIST        read shares (%) for the random read/write mix (e.g. 90,70,50)
      --seed N             RNG seed

Repetition and statistics:
  -r, --repeat N           measured rounds of every benchmark (profile default 3-5);
                           rounds run round-robin over all cases, then statistics
                           (mean, 95% CI, CV, outliers, drift) are computed across them
      --warmup N           unrecorded warm-up rounds before the measured ones
      --cooldown TIME      pause before each benchmark case          (e.g. 2s)
      --no-sync            don't flush the filesystem before each benchmark case

Output:
      --json FILE          full results as JSON: raw runs, statistics, histograms
      --csv FILE           statistics as CSV (+ FILE_runs.csv, FILE_tests.csv,
                           FILE_compare.csv)
      --md FILE            Markdown report
      --html FILE          self-contained HTML report with charts
      --log FILE           append each run as a JSON line the moment it finishes
      -o, --out-dir DIR    write all of the above into DIR with a timestamped name
      --keep               keep scratch files after the run
      --no-color           disable ANSI colors
  -v, --verbose            more output
  -h, --help               show this help

Profiles:
  quick     256M data, 2s runs, 1M blocks, threads 1,4, 2k files, 3 rounds
  standard  1G data, 5s runs, 64K/1M blocks, threads 1,4,16, 10k files, 5 rounds
  full      4G data, 10s runs, 4K..8M blocks, threads 1..32, 50k files,
            1 warm-up + 5 rounds

Examples:
  fsbench test -t /mnt/data
  fsbench bench -t /mnt/ext4 -t /mnt/xfs -t /mnt/btrfs --json cmp.json
  fsbench all -t D:\bench -a E:\bench --profile quick --md report.md
  fsbench bench -t /mnt/nvme -f "io/rand*" --threads 1,8,32 --duration 10s
  fsbench bench -t /mnt/nvme -r 10 --warmup 1 -o results/
  fsbench report monday.json=before friday.json=after --html diff.html
)";

static std::string now_iso() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
    return buf;
}

template <typename T, typename F>
static std::vector<T> parse_list(const std::string& s, F conv) {
    std::vector<T> out;
    for (auto& part : split(s, ',')) out.push_back(static_cast<T>(conv(part)));
    if (out.empty()) throw std::invalid_argument("empty list: " + s);
    return out;
}

static void write_outputs(Console& con, const Config& cfg, const RunSummary& sum) {
    auto attempt = [&](const std::string& out, void (*fn)(const fs::path&, const RunSummary&)) {
        if (out.empty()) return;
        try {
            fn(u8p(out), sum);
            con.info("wrote " + out);
        } catch (const std::exception& e) {
            con.warn(e.what());
        }
    };
    attempt(cfg.json_out, write_json);
    attempt(cfg.csv_out, write_csv);
    attempt(cfg.md_out, write_markdown);
    attempt(cfg.html_out, write_html);
}

int main(int argc, char** argv) {
    plat::platform_init();
    Config cfg;
    std::string command = "all", out_dir;
    std::vector<std::string> inputs;  // report command
    std::vector<std::string> args(argv + 1, argv + argc);

    try {
        // Pass 1: command and profile (so explicit options can override profile defaults).
        std::string profile = "standard";
        if (!args.empty() && args[0].rfind("-", 0) != 0) {
            command = args[0];
            args.erase(args.begin());
        }
        for (size_t i = 0; i + 1 < args.size(); ++i)
            if (args[i] == "-p" || args[i] == "--profile") profile = args[i + 1];
        apply_profile(cfg, profile);
        cfg.color = fsb_isatty(stdout) != 0;

        // Pass 2: everything else.
        for (size_t i = 0; i < args.size(); ++i) {
            const std::string& a = args[i];
            auto next = [&]() -> std::string {
                if (i + 1 >= args.size()) throw std::invalid_argument("missing value for " + a);
                return args[++i];
            };
            if (a == "-h" || a == "--help") {
                std::cout << kUsage;
                return 0;
            } else if (a == "-t" || a == "--target") cfg.targets.push_back(u8p(next()));
            else if (a == "-a" || a == "--alt-target") cfg.alt_target = u8p(next());
            else if (a == "-p" || a == "--profile") next();
            else if (a == "-f" || a == "--filter") {
                auto v = split(next(), ',');
                cfg.filters.insert(cfg.filters.end(), v.begin(), v.end());
            } else if (a == "-x" || a == "--exclude") {
                auto v = split(next(), ',');
                cfg.excludes.insert(cfg.excludes.end(), v.begin(), v.end());
            } else if (a == "--file-size") cfg.file_size = parse_size(next());
            else if (a == "--duration") cfg.duration_s = parse_duration_s(next());
            else if (a == "--block-sizes") cfg.block_sizes = parse_list<size_t>(next(), parse_size);
            else if (a == "--rand-block-sizes") cfg.rand_block_sizes = parse_list<size_t>(next(), parse_size);
            else if (a == "--threads") cfg.threads = parse_list<unsigned>(next(), [](const std::string& s) { return std::stoul(s); });
            else if (a == "--io-modes") {
                cfg.io_modes = split(next(), ',');
                for (auto& m : cfg.io_modes)
                    if (m != "buffered" && m != "direct") throw std::invalid_argument("io mode must be buffered or direct");
            } else if (a == "--files") cfg.meta_files = std::stoul(next());
            else if (a == "--tree-files") cfg.tree_files = std::stoul(next());
            else if (a == "--rw-mix") {
                cfg.read_pcts = parse_list<int>(next(), [](const std::string& s) { return std::stoi(s); });
                for (int p : cfg.read_pcts)
                    if (p < 0 || p > 100) throw std::invalid_argument("--rw-mix values must be 0..100");
            } else if (a == "--seed") cfg.seed = std::stoull(next());
            else if (a == "-r" || a == "--repeat") {
                cfg.repeat = static_cast<unsigned>(std::stoul(next()));
                if (cfg.repeat < 1) throw std::invalid_argument("--repeat must be at least 1");
            } else if (a == "--warmup") cfg.warmup = static_cast<unsigned>(std::stoul(next()));
            else if (a == "--cooldown") cfg.cooldown_s = parse_duration_s(next());
            else if (a == "--no-sync") cfg.sync_between = false;
            else if (a == "--json") cfg.json_out = next();
            else if (a == "--csv") cfg.csv_out = next();
            else if (a == "--md") cfg.md_out = next();
            else if (a == "--html") cfg.html_out = next();
            else if (a == "--log") cfg.log_out = next();
            else if (a == "-o" || a == "--out-dir") out_dir = next();
            else if (command == "report" && a.rfind("-", 0) != 0) inputs.push_back(a);
            else if (a == "--keep") cfg.keep = true;
            else if (a == "--no-color") cfg.color = false;
            else if (a == "-v" || a == "--verbose") cfg.verbose = true;
            else throw std::invalid_argument("unknown option: " + a);
        }
        if (command != "all" && command != "test" && command != "bench" && command != "list" && command != "info" &&
            command != "report")
            throw std::invalid_argument("unknown command: " + command);
        if (command == "report" && inputs.empty()) throw std::invalid_argument("report needs at least one result file");
        if (!out_dir.empty()) {
            // One timestamped base name for every output format.
            fs::create_directories(u8p(out_dir));
            std::string stamp = now_iso();
            std::replace(stamp.begin(), stamp.end(), ':', '-');
            std::string base = path_str(u8p(out_dir) / ("fsbench-" + stamp));
            if (cfg.json_out.empty()) cfg.json_out = base + ".json";
            if (cfg.csv_out.empty()) cfg.csv_out = base + ".csv";
            if (cfg.md_out.empty()) cfg.md_out = base + ".md";
            if (cfg.html_out.empty()) cfg.html_out = base + ".html";
            if (cfg.log_out.empty() && command != "report") cfg.log_out = base + "-runs.jsonl";
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n\nRun 'fsbench --help' for usage.\n";
        return 2;
    }

    Console con(cfg.color, cfg.verbose);

    if (command == "list") {
        std::string last;
        con.section(cat("Functional tests (", test_registry().size(), ")"));
        for (auto& t : test_registry())
            if (selected(cfg, t.id())) con.line("  " + con.bold(t.id()) + std::string(t.id().size() < 36 ? 36 - t.id().size() : 1, ' ') + t.description);
        con.section(cat("Benchmarks (", bench_registry().size(), ")"));
        for (auto& b : bench_registry())
            if (selected(cfg, b.id())) con.line("  " + con.bold(b.id()) + std::string(b.id().size() < 36 ? 36 - b.id().size() : 1, ' ') + b.description);
        return 0;
    }

    if (command == "report") {
        RunSummary sum;
        try {
            for (auto& in : inputs) {
                auto eq = in.find('=');
                std::string file = eq == std::string::npos ? in : in.substr(0, eq);
                std::string label = eq == std::string::npos ? "" : in.substr(eq + 1);
                LoadInfo li = load_results(u8p(file), label, sum);
                con.info("read " + file + (label.empty() ? "" : " as " + label) +
                         (li.duplicates ? cat(" (skipped ", li.duplicates, " runs already loaded from another file)") : std::string()));
                if (!li.mismatch.empty()) {
                    std::string what = li.mismatch.substr(1, li.mismatch.size() - 2);
                    if (label.empty())
                        con.warn(file + " was run with different settings (" + what +
                                 "); its runs are pooled with the same-named cases of earlier files. Give it a =LABEL to compare instead.");
                    else
                        con.warn(file + " was run with different settings (" + what +
                                 "); differences against other files reflect those settings as well as the filesystem.");
                }
            }
        } catch (const std::exception& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 2;
        }
        filter_results(cfg, sum);
        analyze(sum);
        print_summary(con, sum);
        write_outputs(con, cfg, sum);
        return 0;
    }

    if (cfg.targets.empty()) cfg.targets.push_back(fs::current_path());

    std::unique_ptr<RunLog> log;
    if (!cfg.log_out.empty() && command != "info") {
        try {
            log = std::make_unique<RunLog>(u8p(cfg.log_out));
        } catch (const std::exception& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 2;
        }
    }

    RunSummary sum;
    sum.cfg = cfg;
    sum.started_at = now_iso();
    sum.sys = plat::system_info();
    Timer total;
    print_system(con, sum.sys);

    const std::string run_tag = cat("fsbench-", fsb_getpid(), "-", std::time(nullptr));
    std::optional<fs::path> alt_work;
    if (cfg.alt_target && command != "info") {
        try {
            alt_work = fs::absolute(*cfg.alt_target) / run_tag;
            fs::create_directories(*alt_work);
        } catch (const std::exception& e) {
            std::cerr << "error: cannot use alt target: " << e.what() << "\n";
            return 2;
        }
    }

    for (auto& tpath : cfg.targets) {
        TargetInfo ti;
        try {
            ti.path = fs::absolute(tpath);
            if (!fs::is_directory(ti.path)) throw std::runtime_error("not a directory: " + path_str(ti.path));
            ti.fs = plat::fs_info(ti.path);
        } catch (const std::exception& e) {
            std::cerr << "error: " << e.what() << "\n";
            return 2;
        }
        sum.targets.push_back(ti);
    }
    // TargetInfo references must stay stable from here on.
    for (auto& ti : sum.targets) {
        con.section("Target " + path_str(ti.path));
        print_target(con, ti);
        if (cfg.alt_target) {
            auto alt_fs = plat::fs_info(*cfg.alt_target);
            con.line("  Alt target : " + path_str(*cfg.alt_target) + " (" + alt_fs.type + " on " + alt_fs.device + ")");
        }
        if (command == "info") continue;

        fs::path work = ti.path / run_tag;
        try {
            fs::create_directories(work);
        } catch (const std::exception& e) {
            con.warn(std::string("cannot create work directory: ") + e.what());
            continue;
        }

        if (command == "all" || command == "test") {
            con.section("Functional tests on " + ti.fs.type + " (" + path_str(ti.path) + ")");
            run_tests(cfg, sum, ti, work, alt_work, con);
        }
        if (command == "all" || command == "bench") {
            Config bcfg = cfg;
            uint64_t avail = plat::fs_info(work).avail_bytes;
            uint64_t need = bcfg.file_size * 3 + (512ull << 20);
            if (avail && avail < need) {
                uint64_t fit = (avail / 4) / (64ull << 20) * (64ull << 20);
                con.warn(cat("only ", fmt_bytes(static_cast<double>(avail)), " free; reducing --file-size from ",
                             fmt_bytes(static_cast<double>(bcfg.file_size)), " to ", fmt_bytes(static_cast<double>(fit))));
                bcfg.file_size = std::max<uint64_t>(fit, 64ull << 20);
            }
            if (bcfg.file_size < sum.sys.ram_bytes && std::find(bcfg.io_modes.begin(), bcfg.io_modes.end(), "buffered") != bcfg.io_modes.end())
                con.info(cat("note: data size (", fmt_bytes(static_cast<double>(bcfg.file_size)),
                             ") is smaller than RAM; buffered reads may partly hit the page cache "
                             "(the suite drops caches where the OS allows; 'direct' mode bypasses it)"));
            if (bcfg.file_size < sum.cfg.file_size) sum.cfg.file_size = bcfg.file_size;
            con.section("Benchmarks on " + ti.fs.type + " (" + path_str(ti.path) + ")");
            run_benches(bcfg, sum, ti, work, alt_work, con, log.get());
        }
        if (!cfg.keep) {
            try {
                force_remove_all(work);
            } catch (const std::exception& e) {
                con.warn(std::string("could not remove work dir: ") + e.what());
            }
        }
    }
    if (alt_work && !cfg.keep) {
        try {
            force_remove_all(*alt_work);
        } catch (...) {
        }
    }

    sum.total_seconds = total.elapsed_s();
    analyze(sum);
    if (command != "info") print_summary(con, sum);
    write_outputs(con, cfg, sum);
    if (log) con.info("run log: " + cfg.log_out);

    bool failed = std::any_of(sum.tests.begin(), sum.tests.end(), [](auto& r) { return r.status == Status::Fail; }) ||
                  std::any_of(sum.benches.begin(), sum.benches.end(), [](auto& b) { return b.failed; });
    return failed ? 1 : 0;
}
