// Console output and machine-readable reports (JSON, CSV, Markdown, HTML).
#pragma once

#include <fstream>
#include <mutex>
#include <string>

#include "framework.hpp"

namespace fsb {

class Console {
public:
    Console(bool color, bool verbose) : color_(color), verbose_(verbose) {}

    void section(const std::string& title);
    void line(const std::string& s);
    void info(const std::string& s);
    void warn(const std::string& s);
    void test_result(const TestResult& r);
    void bench_result(const BenchResult& r, const std::string& tag = "");  // tag: round label
    void progress(const std::string& s);  // transient status line (cleared by next output)

    std::string green(const std::string& s) const { return paint("32", s); }
    std::string red(const std::string& s) const { return paint("31", s); }
    std::string yellow(const std::string& s) const { return paint("33", s); }
    std::string cyan(const std::string& s) const { return paint("36", s); }
    std::string dim(const std::string& s) const { return paint("2", s); }
    std::string bold(const std::string& s) const { return paint("1", s); }
    bool verbose() const { return verbose_; }

private:
    std::string paint(const char* code, const std::string& s) const;
    void clear_progress_locked();
    bool color_, verbose_;
    bool progress_shown_ = false;
    std::mutex mu_;
};

// Appends every benchmark run as one JSON line as soon as it completes, so an interrupted
// run still leaves its data behind. `fsbench report` reads these logs back.
class RunLog {
public:
    explicit RunLog(const fs::path& p);
    void write(const BenchResult& r);

private:
    std::ofstream out_;
};

void print_system(Console& con, const plat::SystemInfo& sys);
void print_target(Console& con, const TargetInfo& t);
void print_summary(Console& con, const RunSummary& sum);  // needs analyze(sum)

void write_json(const fs::path& out, const RunSummary& sum);
void write_csv(const fs::path& out, const RunSummary& sum);  // + FILE_runs.csv and FILE_tests.csv
void write_markdown(const fs::path& out, const RunSummary& sum);
void write_html(const fs::path& out, const RunSummary& sum);

// Reads a JSON report or a JSON-lines run log written by fsbench and appends its contents to `sum`.
// A non-empty `label` replaces the names of the file's targets, so runs of different machines
// (or of the same path at different times) stay apart.
struct LoadInfo {
    size_t duplicates = 0;  // runs skipped because an earlier file had them (report + its run log)
    std::string mismatch;   // settings that differ from the first report loaded, if any
};
LoadInfo load_results(const fs::path& in, const std::string& label, RunSummary& sum);
// Drops loaded runs and tests that --filter / --exclude deselect.
void filter_results(const Config& cfg, RunSummary& sum);

std::string bench_value_str(const BenchResult& r);  // headline metric
std::string json_document(const RunSummary& sum);   // the JSON report as a string

}  // namespace fsb
