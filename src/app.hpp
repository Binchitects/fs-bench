// Measuring applications: what a program costs (`fsbench app`) and how much it slows down
// everything else on the machine while it runs (`fsbench impact`).
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "framework.hpp"
#include "proc.hpp"

namespace fsb {

struct AppSpec {
    std::string name;
    plat::LaunchSpec launch;
    std::optional<uint64_t> pid;  // observe this running process instead of launching something
    std::string display() const { return pid ? cat("pid ", *pid) : launch.display(); }
};

struct AppOptions {
    std::vector<AppSpec> apps;             // the first one is the baseline of comparisons
    std::optional<fs::path> tree;          // directory whose growth is measured
    std::string prepare, cleanup;          // untimed shell commands around every run
    std::optional<fs::path> cwd;           // for prepare and cleanup
    double time_limit_s = 0;               // app: stop the program after this long (0 = let it finish)
    double interval_s = 0.1;               // app: sampling interval
    double settle_s = 0.5;                 // impact: time between starting the program and measuring
    std::string state_name = "idle";       // impact: name of the state without the program
    bool cold = false;                     // empty the page cache before every run
    bool ignore_exit = false;              // a non-zero exit code is not a failure
};

// Both append their runs to sum.benches and their subjects to sum.targets. They stop early on Ctrl-C.
void run_apps(const Config& cfg, const AppOptions& opt, const fs::path& dir, RunSummary& sum, Console& con, RunLog* log);
void run_impact(const Config& cfg, const AppOptions& opt, const fs::path& dir, RunSummary& sum, Console& con, RunLog* log);

// "category/name" -> what it measures, for reports.
const std::map<std::string, std::string>& app_descriptions();

}  // namespace fsb
