#include "stats.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace fsb::stats {

double quantile(const std::vector<double>& sorted, double q) {
    if (sorted.empty()) return 0;
    if (sorted.size() == 1) return sorted[0];
    double h = (static_cast<double>(sorted.size()) - 1) * std::clamp(q, 0.0, 1.0);
    size_t lo = static_cast<size_t>(std::floor(h));
    size_t hi = std::min(lo + 1, sorted.size() - 1);
    return sorted[lo] + (h - static_cast<double>(lo)) * (sorted[hi] - sorted[lo]);
}

static std::vector<double> ranks(const std::vector<double>& v) {
    std::vector<size_t> idx(v.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return v[a] < v[b]; });
    std::vector<double> r(v.size());
    for (size_t i = 0; i < idx.size();) {
        size_t j = i;
        while (j + 1 < idx.size() && v[idx[j + 1]] == v[idx[i]]) ++j;
        double avg = (static_cast<double>(i) + static_cast<double>(j)) / 2 + 1;  // ties share the average rank
        for (size_t k = i; k <= j; ++k) r[idx[k]] = avg;
        i = j + 1;
    }
    return r;
}

double spearman(const std::vector<double>& x, const std::vector<double>& y) {
    const size_t n = std::min(x.size(), y.size());
    if (n < 2) return 0;
    auto rx = ranks(x), ry = ranks(y);
    double mx = 0, my = 0;
    for (size_t i = 0; i < n; ++i) mx += rx[i], my += ry[i];
    mx /= static_cast<double>(n);
    my /= static_cast<double>(n);
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < n; ++i) {
        sxy += (rx[i] - mx) * (ry[i] - my);
        sxx += (rx[i] - mx) * (rx[i] - mx);
        syy += (ry[i] - my) * (ry[i] - my);
    }
    return sxx > 0 && syy > 0 ? sxy / std::sqrt(sxx * syy) : 0;
}

// ---------------------------------------------------------------- Student t

// Continued fraction for the regularized incomplete beta function (Numerical Recipes, betacf).
static double beta_cf(double a, double b, double x) {
    const double tiny = 1e-300, eps = 1e-15;
    double qab = a + b, qap = a + 1, qam = a - 1;
    double c = 1, d = 1 - qab * x / qap;
    if (std::fabs(d) < tiny) d = tiny;
    d = 1 / d;
    double h = d;
    for (int m = 1; m <= 300; ++m) {
        double m2 = 2.0 * m;
        double aa = m * (b - m) * x / ((qam + m2) * (a + m2));
        d = 1 + aa * d;
        if (std::fabs(d) < tiny) d = tiny;
        c = 1 + aa / c;
        if (std::fabs(c) < tiny) c = tiny;
        d = 1 / d;
        h *= d * c;
        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2));
        d = 1 + aa * d;
        if (std::fabs(d) < tiny) d = tiny;
        c = 1 + aa / c;
        if (std::fabs(c) < tiny) c = tiny;
        d = 1 / d;
        double del = d * c;
        h *= del;
        if (std::fabs(del - 1) < eps) break;
    }
    return h;
}

static double beta_inc(double a, double b, double x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    double ln_front = std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) + a * std::log(x) + b * std::log1p(-x);
    double front = std::exp(ln_front);
    if (x < (a + 1) / (a + b + 2)) return front * beta_cf(a, b, x) / a;
    return 1 - front * beta_cf(b, a, 1 - x) / b;
}

double t_cdf(double t, double df) {
    if (!(df > 0)) return 0.5;
    if (std::isinf(t)) return t > 0 ? 1 : 0;
    double tail = 0.5 * beta_inc(df / 2, 0.5, df / (df + t * t));  // P(T > |t|)
    return t > 0 ? 1 - tail : tail;
}

double t_quantile(double p, double df) {
    if (p <= 0) return -INFINITY;
    if (p >= 1) return INFINITY;
    double lo = -1, hi = 1;
    while (t_cdf(lo, df) > p) lo *= 2;
    while (t_cdf(hi, df) < p) hi *= 2;
    for (int i = 0; i < 200 && hi - lo > 1e-12 * std::max(1.0, std::fabs(hi)); ++i) {
        double mid = (lo + hi) / 2;
        (t_cdf(mid, df) < p ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

// ---------------------------------------------------------------- descriptive

Sample describe(const std::vector<double>& values) {
    Sample s;
    s.n = values.size();
    if (values.empty()) return s;
    std::vector<double> v = values;
    std::sort(v.begin(), v.end());
    const double n = static_cast<double>(s.n);
    long double sum = 0;
    for (double x : v) sum += x;
    s.mean = static_cast<double>(sum / n);
    s.min = v.front();
    s.max = v.back();
    s.median = quantile(v, 0.5);
    s.q1 = quantile(v, 0.25);
    s.q3 = quantile(v, 0.75);
    std::vector<double> dev;
    for (double x : v) dev.push_back(std::fabs(x - s.median));
    std::sort(dev.begin(), dev.end());
    s.mad = quantile(dev, 0.5);
    s.ci_lo = s.ci_hi = s.mean;
    if (s.n >= 2) {
        long double ss = 0;
        for (double x : v) ss += (x - s.mean) * (x - s.mean);
        s.stddev = std::sqrt(static_cast<double>(ss / (n - 1)));
        s.cv = s.mean != 0 ? s.stddev / std::fabs(s.mean) : 0;
        double half = t_quantile(0.975, n - 1) * s.stddev / std::sqrt(n);
        s.ci_lo = s.mean - half;
        s.ci_hi = s.mean + half;
        if (s.min >= 0) s.ci_lo = std::max(s.ci_lo, 0.0);  // a non-negative quantity has a non-negative mean
        double iqr = s.q3 - s.q1;
        for (double x : v)
            if (x < s.q1 - 1.5 * iqr || x > s.q3 + 1.5 * iqr) ++s.outliers;
    }
    if (s.n >= 4) {
        std::vector<double> order(s.n);
        std::iota(order.begin(), order.end(), 0.0);
        s.trend = spearman(order, values);
    }
    return s;
}

const char* stability(const Sample& s) {
    if (s.n < 2) return "single run";
    if (s.cv <= 0.02) return "stable";
    if (s.cv <= 0.05) return "ok";
    if (s.cv <= 0.10) return "noisy";
    return "unstable";
}

// ---------------------------------------------------------------- comparison

Comparison welch(const Sample& a, const Sample& b, bool higher_is_better, double alpha) {
    Comparison c;
    if (a.n == 0 || b.n == 0) return c;
    // Relative differences from a zero baseline are infinite; the test itself still works.
    auto rel = [&](double d) { return a.mean != 0 ? 100.0 * d / std::fabs(a.mean) : d == 0 ? 0.0 : d > 0 ? INFINITY : -INFINITY; };
    c.diff_pct = rel(b.mean - a.mean);
    c.diff_lo_pct = c.diff_hi_pct = c.diff_pct;
    if (a.n < 2 || b.n < 2) return c;
    const double va = a.stddev * a.stddev / static_cast<double>(a.n);
    const double vb = b.stddev * b.stddev / static_cast<double>(b.n);
    const double se = std::sqrt(va + vb);
    const double diff = b.mean - a.mean;
    if (se == 0) {
        c.p = diff == 0 ? 1 : 0;
        c.t = diff == 0 ? 0 : (diff > 0 ? INFINITY : -INFINITY);
        c.df = static_cast<double>(a.n + b.n - 2);
    } else {
        c.t = diff / se;
        double den = (va > 0 ? va * va / static_cast<double>(a.n - 1) : 0) +
                     (vb > 0 ? vb * vb / static_cast<double>(b.n - 1) : 0);
        c.df = den > 0 ? (va + vb) * (va + vb) / den : static_cast<double>(a.n + b.n - 2);
        c.p = 2 * (1 - t_cdf(std::fabs(c.t), c.df));
        double half = t_quantile(1 - alpha / 2, c.df) * se;
        c.diff_lo_pct = rel(diff - half);
        c.diff_hi_pct = rel(diff + half);
        if (a.min >= 0 && b.min >= 0) c.diff_lo_pct = std::max(c.diff_lo_pct, -100.0);  // B cannot drop below zero
    }
    if (a.n < 3 || b.n < 3) return c;  // too few runs for a verdict
    if (c.p >= alpha) c.verdict = Comparison::Verdict::Same;
    else c.verdict = (diff > 0) == higher_is_better ? Comparison::Verdict::Better : Comparison::Verdict::Worse;
    return c;
}

void use_geometric_mean(Sample& s, const std::vector<double>& values) {
    std::vector<double> logs;
    for (double v : values) {
        if (!(v > 0)) return;
        logs.push_back(std::log(v));
    }
    if (logs.empty()) return;
    const Sample l = describe(logs);
    s.mean = std::exp(l.mean);
    if (l.n > 1) {
        s.ci_lo = std::exp(l.ci_lo);
        s.ci_hi = std::exp(l.ci_hi);
    }
}

Comparison welch_ratio(const std::vector<double>& a, const std::vector<double>& b, bool higher_is_better, double alpha) {
    auto logs = [](std::vector<double> v) {
        for (double& x : v) x = std::log(x);
        return v;
    };
    auto positive = [](const std::vector<double>& v) { return std::all_of(v.begin(), v.end(), [](double x) { return x > 0; }); };
    if (a.empty() || b.empty() || !positive(a) || !positive(b)) return welch(describe(a), describe(b), higher_is_better, alpha);
    const Sample la = describe(logs(a)), lb = describe(logs(b));
    // welch() reports relative to |mean|; undo that to get the difference of the logs.
    Sample ref = la, other = lb;
    ref.mean = 1;  // shift both, which changes neither the difference nor the spread
    other.mean = 1 + (lb.mean - la.mean);
    ref.min = other.min = -1;  // logs may be negative: no clamping at zero
    Comparison c = welch(ref, other, higher_is_better, alpha);
    auto to_pct = [](double pct_of_log) { return 100.0 * std::expm1(pct_of_log / 100.0); };
    c.diff_pct = to_pct(c.diff_pct);
    c.diff_lo_pct = to_pct(c.diff_lo_pct);
    c.diff_hi_pct = to_pct(c.diff_hi_pct);
    return c;
}

const char* verdict_name(Comparison::Verdict v) {
    switch (v) {
        case Comparison::Verdict::Insufficient: return "insufficient runs";
        case Comparison::Verdict::Same: return "no significant difference";
        case Comparison::Verdict::Better: return "better";
        case Comparison::Verdict::Worse: return "worse";
    }
    return "";
}

}  // namespace fsb::stats
