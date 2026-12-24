// Resource accounting of launched programs, checked against children with exactly known use.
#include <cmath>

#include "proc.hpp"
#include "stats.hpp"
#include "test_util.hpp"

namespace fsb {
using namespace tu;

namespace {

std::unique_ptr<plat::AppProcess> helper(std::vector<std::string> args) {
    plat::LaunchSpec s;
    s.argv = {path_str(plat::own_executable()), "selftest-helper"};
    s.argv.insert(s.argv.end(), args.begin(), args.end());
    return plat::AppProcess::launch(s);
}

void finish(plat::AppProcess& p, bool descendants_too = false) {
    Timer t;
    while (!p.wait(0.05)) CHECK_MSG(t.elapsed_s() < 60, "helper did not finish");
    while (descendants_too && p.alive()) {
        CHECK_MSG(t.elapsed_s() < 60, "background helper did not finish");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

// All of `mib` MiB must be counted, and little else (loading a program reads, but hardly writes).
void check_written(TestContext& ctx, const plat::ProcUsage& u, uint64_t mib) {
    if (u.io_valid) {
        CHECK_MSG(u.write_bytes >= mib << 20, "counted ", u.write_bytes, " bytes");
        CHECK_MSG(u.write_bytes < (mib << 20) + (64 << 10), "counted ", u.write_bytes, " bytes");
        CHECK_MSG(u.write_calls >= mib && u.write_calls < mib + 50, "counted ", u.write_calls, " calls");
        return;
    }
    // macOS: no counters of system calls, but of the file data each process changed.
    CHECK(u.storage_valid);
    ctx.note(cat("counted ", u.storage_write, " bytes", u.storage_complete ? "" : ", reported as incomplete"));
    CHECK_MSG(u.storage_write < (mib << 20) + (1 << 20), "counted ", u.storage_write, " bytes");
    // Missing something is allowed there, claiming completeness then is not.
    if (u.storage_complete) CHECK_MSG(u.storage_write >= mib << 20, "counted ", u.storage_write, " bytes");
}

}  // namespace

FSB_TEST(apps, counts_writes, "bytes and calls written by a program are counted exactly") {
    auto p = helper({"write", path_str(ctx.path("f")), "8"});
    finish(*p);
    CHECK_EQ(p->exit_code(), 0);
    CHECK_EQ(fs::file_size(ctx.path("f")), 8u << 20);
    const auto u = p->usage();
    CHECK_MSG(u.storage_complete, "a single process was not fully accounted for");
    check_written(ctx, u, 8);
}

FSB_TEST(apps, counts_grandchildren, "I/O of a grandchild that already ended is included") {
    auto p = helper({"nested", path_str(ctx.path("f")), "8"});
    finish(*p);
    CHECK_EQ(p->exit_code(), 0);
    CHECK_EQ(fs::file_size(ctx.path("f")), 8u << 20);
    check_written(ctx, p->usage(), 8);
}

FSB_TEST(apps, counts_background, "I/O of a process that outlives the program is included") {
    auto p = helper({"background", path_str(ctx.path("f")), "8"});
    finish(*p, true);
    CHECK_EQ(p->exit_code(), 0);
    CHECK_EQ(fs::file_size(ctx.path("f")), 8u << 20);
    check_written(ctx, p->usage(), 8);
}

FSB_TEST(apps, counts_cpu, "CPU time matches a busy loop of known length") {
    Timer t;  // before the start, so that it covers the whole loop
    auto p = helper({"spin", "0.3"});
    finish(*p);
    const double wall = t.elapsed_s();
    const auto u = p->usage();
    const double cpu = u.user_s + u.sys_s;
    // On a busy machine the loop gets less than its wall time, never more.
    CHECK_MSG(cpu > 0.1 && cpu < wall + 0.1, "CPU ", cpu, " s in ", wall, " s");
    CHECK(wall >= 0.3);
}

FSB_TEST(apps, exit_code_and_stop, "exit codes are passed on and running programs can be stopped") {
    auto p = helper({"exit", "7"});
    finish(*p);
    CHECK_EQ(p->exit_code(), 7);
    auto s = helper({"sleep", "120"});
    CHECK(!s->wait(0.05));
    CHECK_EQ(s->alive(), 1u);
    Timer t;
    CHECK(s->stop(1));
    CHECK(t.elapsed_s() < 20);
    CHECK_EQ(s->alive(), 0u);
}

FSB_TEST(apps, missing_program, "starting a program that does not exist is an error") {
    plat::LaunchSpec s;
    s.argv = {path_str(ctx.path("no-such-program"))};
    CHECK_THROWS(plat::AppProcess::launch(s));
}

FSB_TEST(apps, ratio_test, "comparison of latencies as ratios") {
    using V = stats::Comparison::Verdict;
    // Reference computed independently: t = 6.4951905 with 4 degrees of freedom, p = 0.0028980.
    const double r2 = std::sqrt(2.0);
    std::vector<double> a = {1 / r2, 1, r2}, b;
    for (double x : a) b.push_back(x * std::pow(2.0, 2.651650429449553));
    auto c = stats::welch_ratio(a, b, false);
    CHECK(c.verdict == V::Worse);
    CHECK_MSG(std::fabs(c.t - 6.4951905) < 1e-4 && std::fabs(c.df - 4) < 1e-6, "t=", c.t, " df=", c.df);
    CHECK_MSG(std::fabs(c.p - 0.00289796) < 1e-7, "p=", c.p);
    CHECK(std::fabs(c.diff_pct - 100 * (std::pow(2.0, 2.651650429449553) - 1)) < 1e-6);
    CHECK(c.diff_lo_pct > 0 && c.diff_lo_pct < c.diff_pct && c.diff_hi_pct > c.diff_pct);
    auto shown = [](const std::vector<double>& v) {
        auto s = stats::describe(v);
        stats::use_geometric_mean(s, v);
        return s;
    };
    CHECK(std::fabs(shown(a).mean - 1) < 1e-9);  // the reports show means that match the difference
    CHECK(std::fabs(100 * (shown(b).mean / shown(a).mean - 1) - c.diff_pct) < 1e-6);
    CHECK(stats::welch_ratio(a, a, false).verdict == V::Same);
    CHECK(stats::welch_ratio({0, 0, 0}, {1, 1, 1}, false).verdict == V::Worse);
}

}  // namespace fsb
