// Descriptive and inferential statistics over repeated benchmark runs.
#pragma once

#include <cstddef>
#include <vector>

namespace fsb::stats {

// Summary of one sample (the headline value of each repeated run).
struct Sample {
    size_t n = 0;
    double mean = 0, median = 0, min = 0, max = 0;
    double stddev = 0;          // sample standard deviation (n - 1); 0 when n < 2
    double cv = 0;              // coefficient of variation, stddev / |mean|
    double q1 = 0, q3 = 0;      // quartiles (linear interpolation)
    double mad = 0;             // median absolute deviation
    double ci_lo = 0, ci_hi = 0;  // 95% confidence interval of the mean (Student t), truncated at 0 for
                                  // non-negative samples; == mean when n < 2
    size_t outliers = 0;        // values outside Tukey's fences (1.5 x IQR)
    double trend = 0;           // Spearman rank correlation of value vs. run order (-1..1); 0 when n < 4

    bool has_spread() const { return n >= 2; }
    // Half-width of the CI relative to the mean (from the upper bound, which is never truncated).
    double ci_half_pct() const { return mean != 0 ? 100.0 * (ci_hi - mean) / (mean < 0 ? -mean : mean) : 0; }
};

// `values` in run order.
Sample describe(const std::vector<double>& values);

// Quantile with linear interpolation (type 7, as in R / NumPy); `sorted` must be ascending.
double quantile(const std::vector<double>& sorted, double q);

// Student t distribution.
double t_cdf(double t, double df);
double t_quantile(double p, double df);  // inverse of t_cdf

// Spearman rank correlation (average ranks for ties).
double spearman(const std::vector<double>& x, const std::vector<double>& y);

// Run-to-run stability label from the coefficient of variation.
const char* stability(const Sample& s);  // "stable" | "ok" | "noisy" | "unstable" | "single run"

// Welch's unequal-variance t-test of B against baseline A.
struct Comparison {
    enum class Verdict { Insufficient, Same, Better, Worse };
    Verdict verdict = Verdict::Insufficient;
    double diff_pct = 0;               // (mean_B - mean_A) / mean_A * 100; +-infinity if mean_A is 0
    double diff_lo_pct = 0, diff_hi_pct = 0;  // 95% CI of the difference, relative to mean_A
    double t = 0, df = 0, p = 1;       // test statistic, Welch-Satterthwaite dof, two-sided p-value
};

// `higher_is_better` decides whether a significant positive difference is Better or Worse.
Comparison welch(const Sample& a, const Sample& b, bool higher_is_better, double alpha = 0.05);
// Replaces mean and confidence interval by the geometric mean and its interval, to go with welch_ratio().
// Unchanged if any value is <= 0.
void use_geometric_mean(Sample& s, const std::vector<double>& values);
// The same test on a logarithmic scale: compares geometric means as a ratio. For skewed values that
// differ by factors rather than by amounts, such as latencies. Falls back to welch() if any value is <= 0.
Comparison welch_ratio(const std::vector<double>& a, const std::vector<double>& b, bool higher_is_better, double alpha = 0.05);
const char* verdict_name(Comparison::Verdict v);

}  // namespace fsb::stats
