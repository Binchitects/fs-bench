// fsbench - filesystem functional test suite and benchmark.
#include <algorithm>
#include <cmath>
#include <chrono>
#include <thread>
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

#include "app.hpp"
#include "framework.hpp"
#include "report.hpp"
#include "version.hpp"

using namespace fsb;

static const char* kUsage = R"(fsbench - filesystem tests and benchmarks, and the impact of programs on a system

Usage: fsbench [command] [options]
       fsbench app [options] -- PROGRAM [ARGS...]
       fsbench impact [options] -- PROGRAM [ARGS...]
       fsbench report FILE[=LABEL] [FILE[=LABEL] ...] [report options]

Commands:
  all        run functional tests, then benchmarks (default)
  test       run functional tests only
  bench      run benchmarks only
  list       list all tests and benchmarks
  info       show system and filesystem information for the targets
  app        run a program several times and measure what it costs: time, CPU, memory,
             bytes read and written, disk traffic, space used. Give several programs
             to compare them
  impact     measure how much a program slows down everything else: disk, file, CPU,
             memory and scheduling latency with and without it running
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

Programs (app, impact):
  -c, --cmd NAME=COMMAND   a shell command to measure under this name; repeat to compare,
                           app compares with the first one, impact with the idle state.
                           For a single program without a shell, put it last after "--"
      --pid PID            app: observe a running process (needs --duration)
      --duration TIME      app: stop the program after this time (default: let it finish)
                           impact: length of each measurement (default 5s)
      --prepare COMMAND    shell command to run before every run, not measured
      --cleanup COMMAND    shell command to run after every run, not measured
  -C, --cwd DIR            directory to run the programs in
      --tree DIR           app: count files and bytes the program adds below DIR
      --cold               app: empty the page cache before every run (Linux and macOS, root)
      --interval TIME      app: sampling interval of the timelines (default 100ms)
      --name NAME          impact: name of the state without the program (default: idle);
                           without a program only this state is measured
      --ignore-exit-code   a non-zero exit code is not a failure
      --show-output        show the program's output (default: discarded)
  -t DIR selects the disk to watch (default: current directory). -r defaults to 5 (app)
  and 6 (impact).

Repetition and statistics:
  -r, --repeat N           measured rounds of every benchmark (profile default 3-5);
                           rounds run round-robin over all cases, then statistics
                           (mean, 95% CI, CV, outliers, drift) are computed across them
      --warmup N           unrecorded warm-up rounds before the measured ones
      --cooldown TIME      pause before each benchmark case          (e.g. 2s)
      --no-sync            don't flush the filesystem before each benchmark case
      --fail-if-worse PCT  exit with code 3 if anything is significantly worse than the
                           first target or program by more than PCT percent (app:
                           only time, cpu, memory and io, not whole-machine figures)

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
      --version            show the version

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
  fsbench app -t /data -- ./import --file big.csv
  fsbench app -c "old=./v1 run" -c "new=./v2 run" -r 10 -o results/
  fsbench impact -t /data -- ./backup.sh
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

// Exit code for --fail-if-worse.
//
// Programs are judged by what they did themselves. The app/disk, app/files and app/system figures
// include everyone else's activity, which would make the gate fail at random.
static int regression_gate(Console& con, const Config& cfg, const RunSummary& sum) {
    auto counts = [](const std::string& key) {
        for (const char* shared : {"app/disk|", "app/files|", "app/system|"})
            if (key.rfind(shared, 0) == 0) return false;
        return true;
    };
    if (cfg.fail_if_worse_pct < 0) return 0;
    if (sum.comparisons.empty()) con.warn("--fail-if-worse: nothing to compare (needs two or more targets or programs)");
    int bad = 0;
    for (auto& c : sum.comparisons)
        if (counts(c.key) && c.cmp.verdict == stats::Comparison::Verdict::Worse && std::abs(c.cmp.diff_pct) > cfg.fail_if_worse_pct) {
            std::string key = c.key;
            std::replace(key.begin(), key.end(), '|', ' ');
            con.line(con.red("  regression: ") + key + " [" + c.target + "]");
            ++bad;
        }
    if (bad) con.line(con.red(cat("  ", bad, " result(s) worse than ", "the baseline", " by more than ", cfg.fail_if_worse_pct, "%")));
    return bad ? 3 : 0;
}

// Child processes with exactly known resource use, for the functional tests of program tracking:
//   write FILE MIB | nested FILE MIB | background FILE MIB | spin SECONDS | sleep SECONDS | exit CODE
static int selftest_helper(const std::vector<std::string>& a) {
    if (a.size() < 2) return 99;
    const std::string self = path_str(plat::own_executable());
    if (a[0] == "write" && a.size() == 3) {
        AlignedBuffer b(1 << 20);
        namespace of = plat::open_flags;
        auto f = plat::File::open(u8p(a[1]), of::write | of::create | of::truncate);
        for (uint64_t i = 0, n = std::stoull(a[2]); i < n; ++i) f.pwrite(b.data(), b.size(), i << 20);
        return 0;
    }
    if (a[0] == "nested" && a.size() == 3) {
#ifndef _WIN32
        // An ordinary child of an ordinary program: same process group, reaped at once.
        const std::string cmd = "\"" + self + "\" selftest-helper write \"" + a[1] + "\" " + a[2] + "; exit $?";
        return std::system(cmd.c_str()) == 0 ? 0 : 1;
#else
        plat::LaunchSpec s;
        s.argv = {self, "selftest-helper", "write", a[1], a[2]};
        auto p = plat::AppProcess::launch(s);
        while (!p->wait(1)) {
        }
        return p->exit_code();
#endif
    }
    if (a[0] == "background" && a.size() == 3) {  // returns at once; the writer outlives it
        const std::string cmd = "\"" + self + "\" selftest-helper write \"" + a[1] + "\" " + a[2];
#ifdef _WIN32
        return plat::run_shell("start \"\" /b " + cmd, {}, false);
#else
        return std::system((cmd + " &").c_str()) == 0 ? 0 : 1;
#endif
    }
    if (a[0] == "spin") {
        for (Timer t; t.elapsed_s() < std::stod(a[1]);) {
        }
        return 0;
    }
    if (a[0] == "sleep") {
        std::this_thread::sleep_for(std::chrono::duration<double>(std::stod(a[1])));
        return 0;
    }
    return a[0] == "exit" ? std::stoi(a[1]) : 99;
}

// "tool" from "/usr/bin/tool --flag"
static std::string program_name(const std::string& program) {
    std::string n = path_str(u8p(program).stem());
    return n.empty() ? "program" : n;
}

// The app and impact commands.
static int run_program_command(const std::string& command, Config& cfg, AppOptions& opt, Console& con) {
    RunSummary sum;
    sum.mode = command;
    sum.started_at = now_iso();
    int rc = 0;
    fs::path work;
    try {
        const fs::path dir = fs::absolute(cfg.targets.empty() ? fs::current_path() : cfg.targets.front());
        if (!fs::is_directory(dir)) throw std::runtime_error("not a directory: " + path_str(dir));
        if (cfg.targets.size() > 1) throw std::runtime_error(command + " watches one directory; give a single --target");
        std::unique_ptr<RunLog> log;
        if (!cfg.log_out.empty()) log = std::make_unique<RunLog>(u8p(cfg.log_out));
        sum.cfg = cfg;
        sum.sys = plat::system_info();
        Timer total;
        print_system(con, sum.sys);
        con.section("Watched filesystem");
        TargetInfo ti;
        ti.path = dir;
        ti.fs = plat::fs_info(dir);
        print_target(con, ti);
        plat::install_interrupt_handler();
        if (command == "app") {
            run_apps(cfg, opt, dir, sum, con, log.get());
        } else {
            work = dir / cat("fsbench-", fsb_getpid(), "-", std::time(nullptr));
            fs::create_directories(work);
            run_impact(cfg, opt, work, sum, con, log.get());
        }
        sum.total_seconds = total.elapsed_s();
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        rc = 2;
    }
    if (!work.empty() && !cfg.keep) {
        try {
            force_remove_all(work);
        } catch (const std::exception& e) {
            con.warn(std::string("could not remove work dir: ") + e.what());
        }
    }
    if (sum.benches.empty()) return rc ? rc : plat::interrupted() ? 130 : 1;
    analyze(sum);
    print_summary(con, sum);
    write_outputs(con, cfg, sum);
    if (rc) return rc;
    if (plat::interrupted()) return 130;
    if (std::any_of(sum.benches.begin(), sum.benches.end(), [](auto& b) { return b.failed; })) return 1;
    return regression_gate(con, cfg, sum);
}

int main(int argc, char** argv) {
    plat::platform_init();
    Config cfg;
    AppOptions opt;
    bool show_output = false;
    std::string command = "all", out_dir;
    std::vector<std::string> inputs;  // report command
    std::vector<std::string> args(argv + 1, argv + argc);

    if (!args.empty() && args[0] == "selftest-helper") return selftest_helper({args.begin() + 1, args.end()});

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
        if (command == "--version" || command == "version" || (!args.empty() && args[0] == "--version")) {
            std::cout << "fsbench " << FSBENCH_VERSION << " (" << plat::platform_name() << ")\n";
            return 0;
        }
        const bool program_command = command == "app" || command == "impact";
        if (program_command) {
            cfg.profile = command;
            cfg.repeat = command == "app" ? 5 : 6;
            cfg.warmup = 0;
            cfg.duration_s = command == "app" ? 0 : 5;
        }

        // Pass 2: everything else.
        for (size_t i = 0; i < args.size(); ++i) {
            const std::string& a = args[i];
            auto next = [&]() -> std::string {
                if (i + 1 >= args.size()) throw std::invalid_argument("missing value for " + a);
                return args[++i];
            };
            if (program_command && a == "--") {
                std::vector<std::string> rest(args.begin() + static_cast<std::ptrdiff_t>(i) + 1, args.end());
                if (rest.empty()) throw std::invalid_argument("no program after --");
                AppSpec s;
                s.name = program_name(rest[0]);
                s.launch.argv = std::move(rest);
                opt.apps.push_back(std::move(s));
                break;
            }
            if (program_command && (a == "-c" || a == "--cmd")) {
                std::string v = next();
                auto eq = v.find('=');
                if (eq == std::string::npos || eq == 0 || v.find_first_of(" \t") < eq || eq + 1 == v.size())
                    throw std::invalid_argument("--cmd needs NAME=COMMAND, e.g. --cmd \"new=./app --fast\"");
                AppSpec s;
                s.name = v.substr(0, eq);
                s.launch.shell = v.substr(eq + 1);
                opt.apps.push_back(std::move(s));
            } else if (command == "app" && a == "--pid") {
                AppSpec s;
                s.pid = std::stoull(next());
                s.name = cat("pid-", *s.pid);
                opt.apps.push_back(std::move(s));
            } else if (program_command && a == "--prepare") opt.prepare = next();
            else if (program_command && a == "--cleanup") opt.cleanup = next();
            else if (program_command && (a == "-C" || a == "--cwd")) opt.cwd = u8p(next());
            else if (command == "app" && a == "--tree") opt.tree = u8p(next());
            else if (command == "app" && a == "--cold") opt.cold = true;
            else if (command == "app" && a == "--interval") opt.interval_s = std::max(0.005, parse_duration_s(next()));
            else if (command == "impact" && a == "--name") opt.state_name = next();
            else if (program_command && a == "--ignore-exit-code") opt.ignore_exit = true;
            else if (program_command && a == "--show-output") show_output = true;
            else if (a == "--fail-if-worse") cfg.fail_if_worse_pct = std::stod(next());
            else if (a == "-h" || a == "--help") {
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
            command != "report" && !program_command)
            throw std::invalid_argument("unknown command: " + command);
        if (program_command) {
            if (command == "app" && opt.apps.empty())
                throw std::invalid_argument("app needs a program: fsbench app [options] -- PROGRAM [ARGS...]");
            if (command == "impact" && cfg.duration_s < 0.5) throw std::invalid_argument("impact needs a --duration of at least 0.5s");
            std::vector<std::string> names;
            if (command == "impact") names.push_back(opt.state_name);
            for (auto& s : opt.apps) {
                if (s.pid && cfg.duration_s <= 0) throw std::invalid_argument("--pid needs --duration (how long to observe)");
                if (std::find(names.begin(), names.end(), s.name) != names.end())
                    throw std::invalid_argument("name used twice: " + s.name + " (name programs with --cmd NAME=COMMAND)");
                names.push_back(s.name);
                s.launch.cwd = opt.cwd;
                s.launch.show_output = show_output;
            }
            if (command == "app") opt.time_limit_s = cfg.duration_s;
        }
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
        return regression_gate(con, cfg, sum);
    }

    if (command == "app" || command == "impact") return run_program_command(command, cfg, opt, con);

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
    return failed ? 1 : regression_gate(con, cfg, sum);
}
