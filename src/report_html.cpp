// Self-contained HTML report: the JSON document embedded in a page whose script draws tables
// and SVG charts. No external resources, so the file works offline and can be mailed around.
#include <fstream>

#include "app.hpp"
#include "report.hpp"

namespace fsb {

namespace {

// Split into pieces below MSVC's 16 KiB string-literal limit.
const char* const kHead = R"FSB(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>fsbench report</title>
<style>
:root {
  --bg: #f7f7f5; --surface: #ffffff; --surface-2: #f0f0ec; --text: #1d1d1b; --muted: #6b6b66; --border: #deded8;
  --accent: #2f6fdb; --accent-soft: rgba(47,111,219,.14); --good: #1f8a4c; --good-soft: rgba(31,138,76,.13);
  --ok: #2b7a9e; --ok-soft: rgba(43,122,158,.13); --warn: #b26b00; --warn-soft: rgba(178,107,0,.14);
  --bad: #c2362f; --bad-soft: rgba(194,54,47,.13); --grid: #e6e6e0;
  --s1: #2f6fdb; --s2: #e07b14; --s3: #2e9a5b; --s4: #c2362f; --s5: #7b52c7; --s6: #13918f;
  --mono: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
}
@media (prefers-color-scheme: dark) {
  :root:not([data-theme="light"]) {
    --bg: #141413; --surface: #1d1d1b; --surface-2: #262624; --text: #ecebe6; --muted: #a09f98; --border: #363633;
    --accent: #79a6ff; --accent-soft: rgba(121,166,255,.18); --good: #5ccf8a; --good-soft: rgba(92,207,138,.15);
    --ok: #6cc3e6; --ok-soft: rgba(108,195,230,.15); --warn: #f0b04a; --warn-soft: rgba(240,176,74,.16);
    --bad: #ff7b72; --bad-soft: rgba(255,123,114,.15); --grid: #2c2c29;
    --s1: #79a6ff; --s2: #ffa24d; --s3: #5ccf8a; --s4: #ff7b72; --s5: #b799ff; --s6: #4fd1c5;
  }
}
:root[data-theme="dark"] {
  --bg: #141413; --surface: #1d1d1b; --surface-2: #262624; --text: #ecebe6; --muted: #a09f98; --border: #363633;
  --accent: #79a6ff; --accent-soft: rgba(121,166,255,.18); --good: #5ccf8a; --good-soft: rgba(92,207,138,.15);
  --ok: #6cc3e6; --ok-soft: rgba(108,195,230,.15); --warn: #f0b04a; --warn-soft: rgba(240,176,74,.16);
  --bad: #ff7b72; --bad-soft: rgba(255,123,114,.15); --grid: #2c2c29;
  --s1: #79a6ff; --s2: #ffa24d; --s3: #5ccf8a; --s4: #ff7b72; --s5: #b799ff; --s6: #4fd1c5;
}
* { box-sizing: border-box; }
html { -webkit-text-size-adjust: 100%; }
body { margin: 0; background: var(--bg); color: var(--text); font: 14px/1.5 system-ui, -apple-system, "Segoe UI", Roboto, sans-serif; }
main { max-width: 1240px; margin: 0 auto; padding: 24px 16px 64px; }
h1 { font-size: 22px; margin: 0 0 4px; letter-spacing: -.01em; }
h2 { font-size: 17px; margin: 36px 0 12px; }
h3 { font-size: 14px; margin: 18px 0 8px; font-family: var(--mono); font-weight: 600; }
.meta { color: var(--muted); font-size: 13px; }
.topbar { display: flex; justify-content: space-between; gap: 12px; align-items: flex-start; flex-wrap: wrap; }
button.theme { background: var(--surface); color: var(--text); border: 1px solid var(--border); border-radius: 8px; padding: 6px 10px; cursor: pointer; font: inherit; font-size: 12px; }
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(190px, 1fr)); gap: 12px; margin-top: 20px; }
.tile { background: var(--surface); border: 1px solid var(--border); border-radius: 12px; padding: 14px 16px; }
.tile .k { color: var(--muted); font-size: 12px; text-transform: uppercase; letter-spacing: .04em; }
.tile .v { font-size: 22px; font-weight: 600; margin-top: 2px; font-variant-numeric: tabular-nums; }
.tile .s { color: var(--muted); font-size: 12px; margin-top: 2px; }
.stackbar { display: flex; height: 8px; border-radius: 4px; overflow: hidden; margin-top: 8px; background: var(--surface-2); }
.stackbar span { display: block; height: 100%; }
.card { background: var(--surface); border: 1px solid var(--border); border-radius: 12px; padding: 4px 0; }
.scroll { overflow-x: auto; }
table { border-collapse: collapse; width: 100%; font-variant-numeric: tabular-nums; }
th, td { padding: 7px 12px; text-align: left; border-bottom: 1px solid var(--border); vertical-align: middle; white-space: nowrap; }
th { font-size: 12px; color: var(--muted); font-weight: 600; background: var(--surface); position: sticky; top: 0; }
td.num, th.num { text-align: right; }
tr:last-child td { border-bottom: 0; }
tr.grp td { background: var(--surface-2); font-family: var(--mono); font-size: 12.5px; font-weight: 600; }
tr.grp td .d { font-family: system-ui, sans-serif; font-weight: 400; color: var(--muted); margin-left: 8px; }
tr.row { cursor: pointer; }
tr.row:hover td { background: var(--accent-soft); }
tr.row td.p { font-family: var(--mono); font-size: 12.5px; }
tr.row td.p::before { content: "▸"; color: var(--muted); display: inline-block; width: 14px; }
tr.row.open td.p::before { content: "▾"; }
tr.detail td { background: var(--surface-2); white-space: normal; padding: 16px; }
.warnline { background: var(--warn-soft); color: var(--text); border-left: 3px solid var(--warn); padding: 8px 12px; border-radius: 6px; }
.badge { display: inline-block; padding: 1px 8px; border-radius: 999px; font-size: 11.5px; font-weight: 600; }
.b-stable { background: var(--good-soft); color: var(--good); }
.b-ok { background: var(--ok-soft); color: var(--ok); }
.b-noisy { background: var(--warn-soft); color: var(--warn); }
.b-unstable, .b-worse, .b-error { background: var(--bad-soft); color: var(--bad); }
.b-better { background: var(--good-soft); color: var(--good); }
.b-same, .b-single, .b-insufficient { background: var(--surface-2); color: var(--muted); border: 1px solid var(--border); }
.muted { color: var(--muted); }
.mono { font-family: var(--mono); }
svg { display: block; overflow: visible; }
svg.mini { width: 132px; height: 24px; }
svg.chart { width: 100%; height: auto; }
svg text { fill: var(--muted); font-size: 10.5px; font-family: system-ui, sans-serif; }
.fit { position: sticky; left: 16px; }
.grid-stats { display: grid; grid-template-columns: repeat(auto-fit, minmax(min(100%, 270px), 1fr)); gap: 16px; }
.grid-charts { display: grid; grid-template-columns: repeat(auto-fit, minmax(min(100%, 470px), 1fr)); gap: 16px; margin-top: 16px; }
.panel { background: var(--surface); border: 1px solid var(--border); border-radius: 10px; padding: 12px 14px; min-width: 0; white-space: normal; overflow-wrap: anywhere; }
.panel h4 { margin: 0 0 8px; font-size: 12.5px; color: var(--muted); font-weight: 600; text-transform: uppercase; letter-spacing: .04em; }
.legend { display: flex; flex-wrap: wrap; gap: 4px 14px; font-size: 12px; margin-top: 6px; }
.legend i { display: inline-block; width: 10px; height: 10px; border-radius: 2px; margin-right: 5px; vertical-align: -1px; }
dl.stats { display: grid; grid-template-columns: auto 1fr; gap: 2px 14px; margin: 0; font-size: 12.5px; font-variant-numeric: tabular-nums; }
dl.stats dt { color: var(--muted); }
dl.stats dd { margin: 0; }
.toolbar { display: flex; gap: 10px; flex-wrap: wrap; align-items: center; margin: 8px 0 12px; }
.toolbar input[type=search] { flex: 1 1 220px; min-width: 0; padding: 7px 10px; border-radius: 8px; border: 1px solid var(--border); background: var(--surface); color: var(--text); font: inherit; }
.toolbar label { font-size: 13px; color: var(--muted); display: flex; gap: 6px; align-items: center; }
nav.cats { display: flex; gap: 6px; flex-wrap: wrap; }
nav.cats a { padding: 4px 10px; border-radius: 999px; border: 1px solid var(--border); color: var(--text); text-decoration: none; font-size: 12.5px; background: var(--surface); }
nav.cats a:hover { border-color: var(--accent); }
.note { font-size: 12.5px; color: var(--muted); margin: 8px 0 0; }
details summary { cursor: pointer; color: var(--accent); margin: 8px 0; }
.fail { color: var(--bad); }
.method p { margin: 6px 0; color: var(--muted); max-width: 80ch; }
@media (max-width: 640px) { main { padding: 16px 16px 48px; } h1 { font-size: 19px; } th, td { padding: 6px 8px; } }
</style>
</head>
<body>
<main id="app"></main>
<script type="application/json" id="fsb-data">)FSB";

const char* const kScript1 = R"FSB(</script>
<script>
"use strict";
const D = JSON.parse(document.getElementById("fsb-data").textContent);
const app = document.getElementById("app");
const PALETTE = ["--s1", "--s2", "--s3", "--s4", "--s5", "--s6"];
const css = v => getComputedStyle(document.documentElement).getPropertyValue(v).trim();
const color = i => `var(${PALETTE[i % PALETTE.length]})`;
const esc = s => String(s ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));

// ---- theme toggle (preference kept per viewer when storage is available)
(function () {
  let saved = null;
  try { saved = localStorage.getItem("fsb-theme"); } catch (e) {}
  if (saved) document.documentElement.dataset.theme = saved;
})();
function toggleTheme() {
  const cur = document.documentElement.dataset.theme ||
    (matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");
  const next = cur === "dark" ? "light" : "dark";
  document.documentElement.dataset.theme = next;
  try { localStorage.setItem("fsb-theme", next); } catch (e) {}
}

// ---- formatting (binary units, like the console)
function fmtBytes(b) {
  const u = ["B", "KiB", "MiB", "GiB", "TiB", "PiB"];
  let i = 0;
  while (Math.abs(b) >= 1024 && i < u.length - 1) { b /= 1024; i++; }
  return (i ? b.toFixed(Math.abs(b) < 10 ? 2 : Math.abs(b) < 100 ? 1 : 0) : b.toFixed(0)) + " " + u[i];
}
function fmtCount(v) {
  const a = Math.abs(v);
  if (a >= 1e9) return (v / 1e9).toFixed(2) + "G";
  if (a >= 1e6) return (v / 1e6).toFixed(2) + "M";
  if (a >= 1e3) return (v / 1e3).toFixed(a >= 1e5 ? 0 : 1) + "k";
  return v.toFixed(a < 10 ? 2 : a < 100 ? 1 : 0);
}
function fmtDur(ns) {
  const a = Math.abs(ns);
  if (a < 1e3) return ns.toFixed(0) + " ns";
  if (a < 1e6) return (ns / 1e3).toFixed(a < 1e4 ? 2 : 1) + " µs";
  if (a < 1e9) return (ns / 1e6).toFixed(a < 1e7 ? 2 : 1) + " ms";
  return (ns / 1e9).toFixed(2) + " s";
}
const fmtUnit = { "B/s": v => fmtBytes(v) + "/s", s: v => v === 0 ? "0 s" : fmtDur(v * 1e9), ns: fmtDur, B: fmtBytes, "%": v => v.toFixed(1) + "%",
  x: v => v.toFixed(2) + "x", count: v => Math.abs(v) < 1e4 && Number.isInteger(v) ? String(v) : fmtCount(v) };
const fmtVal = (v, u) => fmtUnit[u] ? fmtUnit[u](v) : fmtCount(v) + " ops/s";
const fmtAxis = (v, u) => fmtUnit[u] ? fmtUnit[u](v) : fmtCount(v);
const pct = (v, d = 1) => (v * 100).toFixed(d) + "%";
const spct = (v, mean) => v == null ? (mean < 0 ? "down from 0" : "up from 0") : v >= 900 ? (1 + v / 100).toFixed(1) + "×" : (v >= 0 ? "+" : "") + v.toFixed(1) + "%";
const pval = p => p == null ? "" : p < 0.001 ? "p < .001" : "p = " + p.toFixed(3).replace(/^0/, "");

// ---- data model
const targets = D.targets.map(t => t.path);
const labelOf = (() => {
  const types = {};
  D.targets.forEach(t => { types[t.fs_type] = (types[t.fs_type] || 0) + 1; });
  const m = {};
  D.targets.forEach(t => { m[t.path] = t.name || (t.fs_type && types[t.fs_type] === 1 ? t.fs_type : t.path); });
  return p => m[p] || p;
})();
const tIndex = p => Math.max(0, targets.indexOf(p));
const keyOf = a => a.id + "|" + a.params;
const groups = [];  // [{category, id, rows: [{key, params, byTarget}]}]
(function () {
  const byId = new Map(), byKey = new Map();
  for (const a of D.aggregates) {
    const k = keyOf(a);
    if (!byKey.has(k)) {
      let g = byId.get(a.id);
      if (!g) { g = { category: a.category, id: a.id, rows: [] }; byId.set(a.id, g); groups.push(g); }
      const row = { key: k, params: a.params, unit: a.unit, byTarget: {} };
      g.rows.push(row);
      byKey.set(k, row);
    }
    byKey.get(k).byTarget[a.target] = a;
  }
})();
const cmpOf = {};
for (const c of D.comparisons) cmpOf[c.key + "@" + c.target] = c;
const verdictClass = v => v === "better" ? "better" : v === "worse" ? "worse" : v === "no significant difference" ? "same" : "insufficient";
const verdictShort = v => v === "better" ? "better" : v === "worse" ? "worse" : v === "no significant difference" ? "n.s." : "n < 3";
const stabClass = s => s === "single run" ? "single" : s;
const multi = targets.length > 1;
const programs = D.mode === "app" || D.mode === "impact";
const ciPct = s => s.mean ? "± " + ((s.ci95_hi - s.mean) / Math.abs(s.mean) * 100).toFixed(1) + "%" : "±" + (s.ci95_hi ? " –" : " 0");
)FSB";

const char* const kScript2 = R"FSB(
// ---- histogram helpers (mirror LatencyHistogram in common.cpp)
function bucketOf(v) {
  if (v < 16) return Math.floor(v);
  let e = 0, x = v;
  while (x >= 2) { x /= 2; e++; }
  return (e - 3) * 16 + Math.floor(v / 2 ** (e - 4)) - 16;
}
const bucketLower = i => i < 16 ? i : (16 + i % 16) * 2 ** (Math.floor(i / 16) - 1);
function histPercentile(hist, total, q) {
  const rank = Math.max(1, Math.ceil(q * total));
  let cum = 0;
  for (const [lo, n] of hist) {
    if (cum + n >= rank) {
      const i = bucketOf(lo), hi = bucketLower(i + 1);
      return i < 16 ? lo : lo + (hi - lo) * (rank - cum) / n;
    }
    cum += n;
  }
  return hist.length ? hist[hist.length - 1][0] : 0;
}
// Re-bins the log-linear histogram into `perDecade` equal log-width bins (% of operations).
function rebin(hist, total, perDecade = 12) {
  const bins = new Map();
  for (const [lo, n] of hist) {
    const mid = (lo + bucketLower(bucketOf(lo) + 1)) / 2;
    const b = Math.floor(Math.log10(Math.max(mid, 1)) * perDecade);
    bins.set(b, (bins.get(b) || 0) + n);
  }
  const keys = [...bins.keys()].sort((a, b) => a - b);
  if (!keys.length) return [];
  const pts = [];
  for (let b = keys[0] - 1; b <= keys[keys.length - 1] + 1; b++)
    pts.push([10 ** ((b + 0.5) / perDecade), 100 * (bins.get(b) || 0) / total]);
  return pts;
}

// ---- SVG charts
function niceTicks(lo, hi, n = 5, bytes = false) {
  if (bytes) {  // round numbers of KiB, MiB, ...
    const k = 1024 ** Math.max(0, Math.floor(Math.log2(Math.max(1, Math.abs(hi))) / 10));
    return niceTicks(lo / k, hi / k, n).map(v => v * k);
  }
  if (!(hi > lo)) { hi = lo + (lo ? Math.abs(lo) * 0.1 : 1); }
  const span = hi - lo, step0 = span / n, mag = 10 ** Math.floor(Math.log10(step0));
  const step = [1, 2, 2.5, 5, 10].map(m => m * mag).find(s => span / s <= n) || 10 * mag;
  const t = [];
  for (let v = Math.ceil(lo / step) * step; v <= hi + step * 1e-9; v += step) t.push(+v.toPrecision(12));
  return t;
}
// series: [{color, points: [[x, y]], dots, step, dash, width}]
function chart({ series, w = 560, h = 210, logX = false, xFmt = v => v, yFmt = v => v, xLabel = "", yZero = true,
                 bands = [], hlines = [], vlines = [], logTail = false, xInt = false, yBytes = false }) {
  const m = { l: 70, r: 14, t: 10, b: xLabel ? 36 : 24 };
  const pts = series.flatMap(s => s.points);
  if (!pts.length) return `<p class="muted">no data</p>`;
  const tx = logTail ? (x => -Math.log10(1 - x)) : logX ? (x => Math.log10(Math.max(x, 1e-12))) : (x => x);
  let x0 = Math.min(...pts.map(p => tx(p[0]))), x1 = Math.max(...pts.map(p => tx(p[0])));
  if (x1 === x0) { x0 -= 0.5; x1 += 0.5; }
  const ys = pts.map(p => p[1]).concat(bands.flatMap(b => [b.y0, b.y1]), hlines.map(l => l.y));
  let y0 = yZero ? Math.min(0, ...ys) : Math.min(...ys), y1 = Math.max(...ys);
  if (!yZero) { const pad = (y1 - y0) * 0.15 || Math.abs(y1) * 0.05 || 1; y0 -= pad; y1 += pad; }
  else y1 = y1 * 1.08 || 1;
  const X = x => m.l + (tx(x) - x0) / (x1 - x0) * (w - m.l - m.r);
  const Xt = t => m.l + (t - x0) / (x1 - x0) * (w - m.l - m.r);
  const Y = y => h - m.b - (y - y0) / (y1 - y0) * (h - m.t - m.b);
  let s = `<svg class="chart" viewBox="0 0 ${w} ${h}" role="img">`;
  for (const t of niceTicks(y0, y1, 4, yBytes)) {
    if (t < y0 || t > y1) continue;
    s += `<line x1="${m.l}" x2="${w - m.r}" y1="${Y(t)}" y2="${Y(t)}" stroke="var(--grid)"/>`;
    s += `<text x="${m.l - 6}" y="${Y(t) + 3.5}" text-anchor="end">${esc(yFmt(t))}</text>`;
  }
  let xt;
  if (logTail) xt = [0.5, 0.9, 0.99, 0.999, 0.9999, 0.99999].filter(q => tx(q) >= x0 - 1e-9 && tx(q) <= x1 + 1e-9).map(q => [tx(q), q]);
  else if (logX) { xt = []; for (let e = Math.ceil(x0); e <= Math.floor(x1); e++) xt.push([e, 10 ** e]); }
  else xt = niceTicks(x0, x1, 6).filter(t => t >= x0 && t <= x1 && (!xInt || Number.isInteger(t))).map(t => [t, t]);
  for (const [t, v] of xt) {
    s += `<line x1="${Xt(t)}" x2="${Xt(t)}" y1="${m.t}" y2="${h - m.b}" stroke="var(--grid)"/>`;
    s += `<text x="${Xt(t)}" y="${h - m.b + 14}" text-anchor="middle">${esc(xFmt(v))}</text>`;
  }
  if (xLabel) s += `<text x="${(m.l + w - m.r) / 2}" y="${h - 4}" text-anchor="middle">${esc(xLabel)}</text>`;
  for (const b of bands)
    s += `<rect x="${m.l}" width="${w - m.l - m.r}" y="${Y(b.y1)}" height="${Math.max(1, Y(b.y0) - Y(b.y1))}" fill="${b.color}" opacity=".16"/>`;
  for (const l of hlines)
    s += `<line x1="${m.l}" x2="${w - m.r}" y1="${Y(l.y)}" y2="${Y(l.y)}" stroke="${l.color}" stroke-dasharray="4 3"/>`;
  for (const v of vlines) {
    s += `<line x1="${X(v.x)}" x2="${X(v.x)}" y1="${m.t}" y2="${h - m.b}" stroke="${v.color}" stroke-dasharray="3 3"/>`;
    s += `<text x="${X(v.x) + 3}" y="${m.t + 9}" style="fill:${v.color}">${esc(v.label)}</text>`;
  }
  for (const se of series) {
    if (!se.points.length) continue;
    let d = "";
    se.points.forEach(([x, y], i) => {
      if (se.step && i) d += `H${X(x)}`;
      d += `${i ? "L" : "M"}${X(x)},${Y(y)}`;
    });
    s += `<path d="${d}" fill="none" stroke="${se.color}" stroke-width="${se.width || 1.8}" ${se.dash ? `stroke-dasharray="${se.dash}"` : ""} stroke-linejoin="round"/>`;
    if (se.dots) for (const [x, y, hl] of se.points)
      s += `<circle cx="${X(x)}" cy="${Y(y)}" r="3.2" fill="${hl ? "var(--bad)" : se.color}" stroke="var(--surface)" stroke-width="1"/>`;
  }
  return s + `</svg>`;
}
const legend = items => `<div class="legend">${items.map(([c, t]) => `<span><i style="background:${c}"></i>${esc(t)}</span>`).join("")}</div>`;

// Inline run-value strip: dots per run, 95% CI band, mean tick; domain shared across a row.
function strip(a, dom, i) {
  const w = 132, h = 24, X = v => 4 + (v - dom[0]) / (dom[1] - dom[0] || 1) * (w - 8);
  const s = a.stats, f = (s.q3 - s.q1) * 1.5;
  let o = `<svg class="mini" viewBox="0 0 ${w} ${h}">`;
  o += `<line x1="4" x2="${w - 4}" y1="12" y2="12" stroke="var(--grid)"/>`;
  if (s.n > 1) o += `<rect x="${X(s.ci95_lo)}" y="5" width="${Math.max(1, X(s.ci95_hi) - X(s.ci95_lo))}" height="14" rx="2" fill="${color(i)}" opacity=".18"/>`;
  o += `<line x1="${X(s.mean)}" x2="${X(s.mean)}" y1="3" y2="21" stroke="${color(i)}" stroke-width="2"/>`;
  for (const v of a.values) {
    const out = s.n > 1 && (v < s.q1 - f || v > s.q3 + f);
    o += `<circle cx="${X(v)}" cy="12" r="2.6" fill="${out ? "var(--bad)" : color(i)}" fill-opacity=".75"/>`;
  }
  return o + `</svg>`;
}
function spark(a, i) {
  const v = a.timeline ? a.timeline.values : [];
  if (v.length < 2) return `<span class="muted">–</span>`;
  const w = 132, h = 24, mx = Math.max(...v) || 1;
  const P = v.map((y, k) => `${(k / (v.length - 1) * (w - 2) + 1).toFixed(1)},${(h - 2 - y / mx * (h - 4)).toFixed(1)}`);
  return `<svg class="mini" viewBox="0 0 ${w} ${h}"><polyline points="${P.join(" ")} ${w - 1},${h - 1} 1,${h - 1}" fill="${color(i)}" opacity=".15"/><polyline points="${P.join(" ")}" fill="none" stroke="${color(i)}" stroke-width="1.4"/></svg>`;
}
)FSB";

const char* const kScript3 = R"FSB(
// ---- page
function header() {
  const s = D.system, c = D.config;
  const meta = [D.started_at.replace("T", " "), s.hostname, s.os, s.kernel, `${s.cpu} (${s.cpu_count} threads)`,
    fmtBytes(s.ram_bytes) + " RAM"].filter(Boolean).map(esc).join(" · ");
  const conf = `profile <b>${esc(c.profile)}</b> · <b>${c.repeat}</b> measured round${c.repeat === 1 ? "" : "s"}` +
    (c.warmup ? ` after ${c.warmup} warm-up` : "") + (programs ? "" : ` · data ${fmtBytes(c.file_size)}`) + (c.duration_s ? ` · ${c.duration_s} s per timed run` : "") + ` · total ${(D.total_seconds / 60).toFixed(1)} min`;
  const title = { app: "Program cost report", impact: "Program impact report" }[D.mode] || "Filesystem benchmark report";
  document.title = title;
  return `<div class="topbar"><div><h1>${title}</h1><div class="meta">${meta}</div><div class="meta">${conf}</div></div>
    <button class="theme" onclick="toggleTheme()">Light / dark</button></div>`;
}
function tiles() {
  const c0 = D.config;
  const out = [];
  const st = { PASS: 0, FAIL: 0, "N/A": 0, SKIP: 0 };
  D.tests.forEach(t => st[t.status]++);
  if (D.tests.length)
    out.push(`<div class="tile"><div class="k">Functional tests</div><div class="v">${st.PASS} / ${D.tests.length} pass</div>
      <div class="s">${st.FAIL ? `<span class="fail">${st.FAIL} failed</span> · ` : ""}${st["N/A"]} n/a · ${st.SKIP} skipped</div></div>`);
  const ok = D.aggregates.filter(a => a.values.length);
  if (D.aggregates.length) {
    out.push(`<div class="tile"><div class="k">${programs ? "Metrics" : "Benchmark cases"}</div><div class="v">${new Set(D.aggregates.map(keyOf)).size}</div>
      <div class="s">${programs ? `${targets.length} ${D.mode === "app" ? "program" : "state"}${targets.length > 1 ? "s" : ""} · ${c0.repeat} rounds` : `${D.runs.length} runs on ${targets.length} target${targets.length > 1 ? "s" : ""}`}${D.aggregates.some(a => a.failed_runs) ? ` · <span class="fail">${D.aggregates.reduce((n, a) => n + a.failed_runs, 0)} failed runs</span>` : ""}</div></div>`);
    const cls = ["stable", "ok", "noisy", "unstable", "single run"], cnt = {};
    ok.forEach(a => { cnt[a.stats.stability] = (cnt[a.stats.stability] || 0) + 1; });
    const cols = { stable: "var(--good)", ok: "var(--ok)", noisy: "var(--warn)", unstable: "var(--bad)", "single run": "var(--border)" };
    const cvs = ok.filter(a => a.stats.n > 1).map(a => a.stats.cv).sort((x, y) => x - y);
    out.push(`<div class="tile"><div class="k">Run-to-run variation</div><div class="v">${cvs.length ? "median CV " + pct(cvs[Math.floor(cvs.length / 2)]) : "single runs"}</div>
      <div class="stackbar">${cls.filter(c => cnt[c]).map(c => `<span title="${cnt[c]} ${c}" style="width:${100 * cnt[c] / ok.length}%;background:${cols[c]}"></span>`).join("")}</div>
      <div class="s">${cls.filter(c => cnt[c]).map(c => `${cnt[c]} ${c}`).join(" · ")}</div></div>`);
  }
  const bg = (D.rounds || []).map(r => r.background_cpu).filter(v => v != null && v >= 0);
  if (bg.length) {
    const avg = bg.reduce((a, b) => a + b, 0) / bg.length, mx = Math.max(...bg);
    out.push(`<div class="tile"><div class="k">Background CPU load</div><div class="v" style="${mx >= 0.1 ? "color:var(--warn)" : ""}">${pct(avg, 0)} avg</div>
      <div class="s">max ${pct(mx, 0)} of CPU used by other processes during rounds${mx >= 0.1 ? " · expect noisy results" : ""}</div></div>`);
  }
  if (D.comparisons.length) {
    const v = {};
    D.comparisons.forEach(c => { v[verdictShort(c.verdict)] = (v[verdictShort(c.verdict)] || 0) + 1; });
    out.push(`<div class="tile"><div class="k">vs ${esc(labelOf(targets[0]))} (Welch t-test)</div><div class="v">${v.better || 0} better · ${v.worse || 0} worse</div>
      <div class="s">${v["n.s."] || 0} not significant${v["n < 3"] ? ` · ${v["n < 3"]} with too few runs` : ""} · α = 0.05</div></div>`);
  }
  out.push(roundTile());
  return `<div class="tiles">${out.join("")}</div>`;
}
function targetsTable() {
  const dot = i => `<i style="display:inline-block;width:10px;height:10px;border-radius:2px;background:${color(i)}"></i>`;
  if (programs) {
    const f = D.targets[0] || {};
    return `<h2>${D.mode === "app" ? "Programs" : "States compared"}</h2><div class="card scroll"><table><tr><th></th><th>Name</th><th>Command</th></tr>
    ${D.targets.map((t, i) => `<tr><td>${dot(i)}</td><td><b>${esc(labelOf(t.path))}</b></td><td class="mono" style="white-space:normal">${esc(t.command) || '<span class="muted">no program running</span>'}</td></tr>`).join("")}</table></div>
    <p class="note">Watched filesystem: ${esc(f.fs_type)} on ${esc(f.device)}, mounted at ${esc(f.mount_point)}.</p>`;
  }
  return `<h2>Targets</h2><div class="card scroll"><table><tr><th></th><th>Path</th><th>Filesystem</th><th>Device</th><th class="num">Block</th><th class="num">Capacity</th><th>Mount options</th></tr>
  ${D.targets.map((t, i) => `<tr><td><i style="display:inline-block;width:10px;height:10px;border-radius:2px;background:${color(i)}"></i></td><td class="mono">${esc(t.path)}</td><td><b>${esc(t.fs_type)}</b></td><td class="mono">${esc(t.device)}</td><td class="num">${t.block_size || ""}</td><td class="num">${t.total_bytes ? fmtBytes(t.total_bytes) : ""}</td><td class="mono muted" style="white-space:normal">${esc(t.mount_options)}</td></tr>`).join("")}</table></div>`;
}
function benchSection() {
  if (!groups.length) return "";
  const cats = [...new Set(groups.map(g => g.category))];
  let s = `<h2>${programs ? "Results" : "Benchmarks"}</h2><nav class="cats">${cats.map(c => `<a href="#cat-${esc(c)}">${esc(c)}</a>`).join("")}</nav>
    <div class="toolbar"><input type="search" id="q" placeholder="${programs ? "Filter metrics, e.g. disk" : "Filter benchmarks, e.g. rand_read direct"}"><label><input type="checkbox" id="noisy"> only noisy / unstable</label></div>`;
  const head = multi
    ? `<tr><th>${programs ? "Metric" : "Params"}</th>${targets.map((t, i) => `<th class="num"><i style="display:inline-block;width:9px;height:9px;border-radius:2px;background:${color(i)}"></i> ${esc(labelOf(t))}</th><th>${i ? "vs " + esc(labelOf(targets[0])) : "runs"}</th>`).join("")}</tr>`
    : `<tr><th>${programs ? "Metric" : "Params"}</th><th class="num">Mean</th><th class="num">95% CI</th><th class="num">CV</th><th>Runs (dots) · CI · mean</th><th>Over time</th><th class="num">p50</th><th class="num">p99</th><th>Stability</th></tr>`;
  for (const c of cats) {
    s += `<h3 id="cat-${esc(c)}">${esc(c)}</h3><div class="card scroll"><table class="bench">${head}`;
    for (const g of groups.filter(g => g.category === c)) {
      const desc = (D.descriptions || {})[g.id] || "";
      s += `<tr class="grp" data-id="${esc(g.id)}"><td colspan="${multi ? 1 + targets.length * 2 + targets.length - 1 : 9}">${esc(g.id)}<span class="d">${esc(desc)}</span></td></tr>`;
      g.rows.forEach((r, ri) => { s += rowHtml(g, r, ri); });
    }
    s += `</table></div>`;
  }
  return s;
}
function rowHtml(g, r, ri) {
  const as = targets.map(t => r.byTarget[t]).filter(Boolean);
  const vals = as.flatMap(a => a.values.concat(a.stats.n > 1 ? [a.stats.ci95_lo, a.stats.ci95_hi] : []));
  const dom = [Math.min(...vals), Math.max(...vals)];
  const noisy = as.some(a => ["noisy", "unstable"].includes(a.stats.stability));
  const attrs = `class="row" data-g="${esc(g.id)}" data-r="${ri}" data-text="${esc((g.id + " " + r.params).toLowerCase())}" data-noisy="${noisy ? 1 : 0}"`;
  if (!multi) {
    const a = as[0];
    if (!a.values.length) return `<tr ${attrs}><td class="p">${esc(r.params)}</td><td colspan="8"><span class="badge b-error">error</span> <span class="muted">${esc(a.error)}</span></td></tr>`;
    const s = a.stats, ci = s.n > 1 ? ciPct(s) : "n/a";
    return `<tr ${attrs}><td class="p">${esc(r.params)}</td><td class="num"><b>${fmtVal(s.mean, a.unit)}</b></td><td class="num">${ci}</td>
      <td class="num">${s.n > 1 ? pct(s.cv) : "n/a"}</td><td>${strip(a, dom, 0)}</td><td>${spark(a, 0)}</td>
      <td class="num">${a.latency_ns ? fmtDur(a.latency_ns.p50) : ""}</td><td class="num">${a.latency_ns ? fmtDur(a.latency_ns.p99) : ""}</td>
      <td><span class="badge b-${stabClass(s.stability)}">${s.stability}</span>${s.n >= 5 && Math.abs(s.trend) >= 0.9 ? ` <span class="badge b-noisy">drift</span>` : ""}${a.failed_runs ? ` <span class="badge b-error">${a.failed_runs} failed</span>` : ""}</td></tr>`;
  }
  let cells = "";
  targets.forEach((t, i) => {
    const a = r.byTarget[t];
    if (!a) { cells += `<td class="num muted">–</td><td></td>`; return; }
    if (!a.values.length) { cells += `<td class="num"><span class="badge b-error">error</span></td><td></td>`; return; }
    const s = a.stats;
    cells += `<td class="num"><b>${fmtVal(s.mean, a.unit)}</b><br><span class="muted">${s.n > 1 ? ciPct(s) + " · CV " + pct(s.cv) : "1 run"}</span></td>`;
    const c = i && cmpOf[r.key + "@" + t];
    cells += `<td>${strip(a, dom, i)}${c ? `<br><span class="badge b-${verdictClass(c.verdict)}">${spct(c.diff_pct, s.mean)} ${verdictShort(c.verdict)}</span> <span class="muted">${pval(c.verdict === "insufficient runs" ? null : c.p)}</span>` : ""}</td>`;
  });
  return `<tr ${attrs}><td class="p">${esc(r.params)}</td>${cells}</tr>`;
}
)FSB";

const char* const kScript4 = R"FSB(
function statsList(a) {
  const s = a.stats, u = a.unit, f = v => fmtVal(v, u);
  const rows = [["runs", s.n + (a.failed_runs ? ` (+${a.failed_runs} failed)` : "")], ["mean", f(s.mean)], ["median", f(s.median)],
    ["std dev", s.n > 1 ? f(s.stddev).replace(/ ops\/s$/, "") : "n/a"], ["CV", s.n > 1 ? pct(s.cv, 2) : "n/a"],
    ["95% CI", s.n > 1 ? f(s.ci95_lo) + " – " + f(s.ci95_hi) : "n/a"], ["min / max", f(s.min) + " / " + f(s.max)],
    ["IQR", s.n > 1 ? f(s.q1) + " – " + f(s.q3) : "n/a"], ["outliers", s.outliers], ["trend (Spearman)", s.n >= 4 ? s.trend.toFixed(2) : "n/a"]];
  if (a.latency_ns) {
    const l = a.latency_ns;
    rows.push(["ops measured", fmtCount(l.count)], ["latency mean", fmtDur(l.mean)], ["p50 / p90", fmtDur(l.p50) + " / " + fmtDur(l.p90)],
      ["p99 / p99.9", fmtDur(l.p99) + " / " + fmtDur(l.p999)], ["p99.99 / max", fmtDur(l.p9999) + " / " + fmtDur(l.max)]);
    if (a.p99_runs && a.p99_runs.n > 1) rows.push(["p99 run-to-run CV", pct(a.p99_runs.cv)]);
  }
  if (a.note) rows.push(["note", esc(a.note)]);
  return `<dl class="stats">${rows.map(([k, v]) => `<dt>${k}</dt><dd>${v}</dd>`).join("")}</dl>`;
}
function detailHtml(g, r) {
  const as = targets.map((t, i) => [t, i, r.byTarget[t]]).filter(x => x[2] && x[2].values.length);
  if (!as.length) return `<p class="muted">No successful runs.</p>`;
  const u = as[0][2].unit, panels = [];
  // values per round
  const series = as.map(([t, i, a]) => {
    const f = (a.stats.q3 - a.stats.q1) * 1.5;
    return { color: color(i), dots: true, points: a.values.map((v, k) => [a.rounds[k], v, a.stats.n > 1 && (v < a.stats.q1 - f || v > a.stats.q3 + f)]) };
  });
  const bands = as.filter(([, , a]) => a.stats.n > 1).map(([, i, a]) => ({ y0: a.stats.ci95_lo, y1: a.stats.ci95_hi, color: color(i) }));
  const hl = as.map(([, i, a]) => ({ y: a.stats.mean, color: color(i) }));
  panels.push(`<div class="panel"><h4>Value per round · mean (dashed) · 95% CI (band)</h4>${chart({ series, bands, hlines: hl, yZero: false, xInt: true, yBytes: u[0] === "B", xFmt: v => "r" + v, yFmt: v => fmtAxis(v, u), xLabel: "round" })}
    ${multi ? legend(as.map(([t, i]) => [color(i), labelOf(t)])) : ""}<p class="note">Red dots lie outside Tukey's fences (1.5 × IQR). A steady slope across rounds points to drift (thermal throttling, cache filling, background work).</p></div>`);
  // timeline
  const tl = as.filter(([, , a]) => a.timeline && a.timeline.values.length > 1);
  if (tl.length) {
    const own = tl[0][2].timeline.unit, tu = own || (u === "B/s" ? "B/s" : "ops");
    panels.push(`<div class="panel"><h4>${own ? "Over time in" : "Rate during"} the median run (${+(tl[0][2].timeline.interval_s * 1000).toFixed(1)} ms intervals)</h4>${chart({
      series: tl.map(([, i, a]) => ({ color: color(i), points: a.timeline.values.map((v, k) => [(k + 1) * a.timeline.interval_s, v]) })),
      xFmt: v => v.toFixed(v < 10 ? 1 : 0) + " s", yBytes: tu[0] === "B", yFmt: v => own ? fmtAxis(v, own) : tu === "B/s" ? fmtBytes(v) + "/s" : fmtCount(v) + "/s", xLabel: "elapsed" })}
      ${own ? (multi ? legend(tl.map(([t, i]) => [color(i), labelOf(t)])) : "") : `<p class="note">Dips and steps show write-back throttling, SLC-cache exhaustion or garbage collection that an average hides.</p>`}</div>`);
  }
  // latency
  const lt = as.filter(([, , a]) => a.latency_ns && a.latency_ns.hist && a.latency_ns.hist.length);
  if (lt.length) {
    const vl = lt.length === 1 ? [["p50", "var(--good)"], ["p99", "var(--warn)"], ["p999", "var(--bad)"]].map(([k, c]) => ({ x: lt[0][2].latency_ns[k], label: k === "p999" ? "p99.9" : k, color: c })) : [];
    panels.push(`<div class="panel"><h4>Latency distribution (all ops of all rounds)</h4>${chart({
      series: lt.map(([, i, a]) => ({ color: color(i), points: rebin(a.latency_ns.hist, a.latency_ns.count) })), logX: true, vlines: vl,
      xFmt: fmtDur, yFmt: v => v.toFixed(0) + "%", xLabel: "latency per operation (log scale) · share of operations" })}</div>`);
    const qs = [0.5, 0.75, 0.9, 0.95, 0.99, 0.995, 0.999, 0.9995, 0.9999, 0.99999];
    panels.push(`<div class="panel"><h4>Tail latency by percentile</h4>${chart({
      series: lt.map(([, i, a]) => ({ color: color(i), dots: true, points: qs.filter(q => q * a.latency_ns.count >= 1 && (1 - q) * a.latency_ns.count >= 1).map(q => [q, histPercentile(a.latency_ns.hist, a.latency_ns.count, q)]) })),
      logTail: true, xFmt: q => (q * 100).toPrecision(q >= 0.999 ? 5 : 3).replace(/\.?0+$/, "") + "%", yFmt: fmtDur, xLabel: "percentile" })}</div>`);
  }
  // per-target statistics and comparison
  const statPanels = as.map(([t, i, a]) => {
    let cmp = "";
    if (i > 0) {
      const c = cmpOf[r.key + "@" + t];
      if (c) cmp = `<p style="margin:10px 0 0"><span class="badge b-${verdictClass(c.verdict)}">${spct(c.diff_pct, a.stats.mean)} vs ${esc(labelOf(targets[0]))} · ${esc(c.verdict)}</span><br><span class="muted">95% CI of difference ${c.verdict === "insufficient runs" ? "n/a" : spct(c.diff_ci95_lo_pct) + " … " + spct(c.diff_ci95_hi_pct)} · ${pval(c.p)} · Welch t = ${c.t == null ? "∞" : c.t.toFixed(2)}, df = ${c.df.toFixed(1)}</span></p>`;
    }
    return `<div class="panel"><h4><i style="display:inline-block;width:9px;height:9px;border-radius:2px;background:${color(i)}"></i> ${esc(labelOf(t))}</h4>${statsList(a)}${cmp}</div>`;
  });
  return `<div class="grid-stats">${statPanels.join("")}</div><div class="grid-charts">${panels.join("")}</div>`;
}
function testsSection() {
  if (!D.tests.length) return "";
  const bad = D.tests.filter(t => t.status !== "PASS");
  const row = t => `<tr><td class="mono">${esc(t.id)}</td>${multi ? `<td>${esc(labelOf(t.target))}</td>` : ""}<td><span class="badge b-${t.status === "PASS" ? "stable" : t.status === "FAIL" ? "error" : "single"}">${t.status}</span></td><td style="white-space:normal">${esc(t.message)}${t.notes.map(n => `<div class="muted">· ${esc(n)}</div>`).join("")}</td></tr>`;
  const head = `<tr><th>Test</th>${multi ? "<th>Target</th>" : ""}<th>Status</th><th>Details</th></tr>`;
  return `<h2>Functional tests</h2>${bad.length ? `<div class="card scroll"><table>${head}${bad.map(row).join("")}</table></div>` : `<p class="muted">All ${D.tests.length} tests passed.</p>`}
    <details><summary>All ${D.tests.length} tests</summary><div class="card scroll"><table>${head}${D.tests.map(row).join("")}</table></div></details>`;
}
function featuresSection() {
  if (!D.features.length) return "";
  const names = [...new Set(D.features.map(f => f.name))], val = {};
  D.features.forEach(f => { val[f.name + "@" + f.target] = f.value; });
  return `<h2>Filesystem feature matrix</h2><div class="card scroll"><table><tr><th>Feature</th>${targets.map(t => `<th>${esc(labelOf(t))}</th>`).join("")}</tr>
    ${names.map(n => `<tr><td>${esc(n)}</td>${targets.map(t => `<td style="white-space:normal">${esc(val[n + "@" + t] ?? "–")}</td>`).join("")}</tr>`).join("")}</table></div>`;
}
function methodSection() {
  const intro = D.mode === "app" ? `<p><b>What is counted.</b> Every process the program starts is included, however briefly it lives. "Program" figures belong to the program alone. "Disk" and "system" figures cover the whole machine while it ran, so anything else that was active is in them. Data still in memory when the program ends is flushed and counted as disk traffic. Every figure is a cost: less is better.</p>`
    : D.mode === "impact" ? `<p><b>How impact is measured.</b> Small operations run at a fixed, light pace, first without and then with the program running; every other round swaps the order so that slow drift cancels out. A longer time per operation means the program gets in the way of everything else. Differences can also be improvements: a busy CPU often clocks higher than an idle one. Latencies differ by factors, so means and differences here are geometric.</p>` : "";
  return `<h2>How to read this report</h2><div class="method">${intro}
  <p><b>Rounds.</b> Every benchmark case runs once per round, and rounds go round-robin over all cases, so slow drift spreads evenly instead of biasing one case. Warm-up rounds are not recorded. The filesystem is flushed before each case.</p>
  <p><b>Mean and 95% CI.</b> The headline is the mean of the per-round values. The confidence interval uses Student's t with n − 1 degrees of freedom; with few rounds it is wide, so add rounds (<span class="mono">--repeat</span>) to tighten it.</p>
  <p><b>CV</b> (standard deviation ÷ mean) measures run-to-run noise: stable ≤ 2%, ok ≤ 5%, noisy ≤ 10%, unstable above. Noisy results need more rounds or a quieter system before small differences mean anything.</p>
  <p><b>Outliers and drift.</b> Values outside Tukey's fences (1.5 × IQR) are marked but kept. Trend is the Spearman rank correlation between value and round; |trend| ≥ 0.9 over 5+ rounds is flagged as drift. The Rounds table pools all cases to show whether a whole round ran faster or slower than usual, which reveals changing conditions even with only 3 rounds.</p>
  <p><b>Latency.</b> Percentiles are pooled over every operation of every round from mergeable log-linear histograms (bucket width ≤ 6.25%), never by averaging per-round percentiles.</p>
  <p><b>Comparisons.</b> Each target is compared with the first one using Welch's unequal-variance t-test (α = 0.05; at least 3 rounds on both sides). Across many rows about one in twenty "significant" results is expected by chance alone, so look for consistent patterns rather than single rows.</p></div>`;
}
)FSB";

const char* const kScript5 = R"FSB(
// Per-round conditions: duration, background CPU and the typical speed of the round vs. each case's median.
const roundEffects = D.round_effects || [];
const signedPct = v => (v >= 0 ? "+" : "−") + Math.abs(v * 100).toFixed(0) + "%";
function roundTile() {
  if (!roundEffects.some(e => e.round > 1)) return "";
  const worst = roundEffects.reduce((a, e) => Math.abs(e.rel - 1) > Math.abs(a.rel - 1) ? e : a);
  const flagged = roundEffects.some(e => e.flagged);
  const n = worst.rel >= 1 ? `fastest in ${worst.best}` : `slowest in ${worst.worst}`;
  return `<div class="tile"><div class="k">Round effect</div><div class="v" style="${flagged ? "color:var(--warn)" : ""}">r${worst.round} ${signedPct(worst.rel - 1)}${multi ? ` <span class="muted" style="font-size:13px">${esc(labelOf(worst.target))}</span>` : ""}</div>
    <div class="s">typical speed of the round vs. each case's median · ${n} of ${worst.cases} cases${flagged ? " · conditions changed during the run" : ""}</div></div>`;
}
function roundBar(d) {
  const w = 150, c = w / 2, x = c + Math.max(-1, Math.min(1, d / 0.5)) * c;
  const col = Math.abs(d) < 0.1 ? "var(--muted)" : d > 0 ? "var(--good)" : "var(--bad)";
  return `<svg width="${w}" height="12" style="vertical-align:middle"><line x1="${c}" x2="${c}" y1="0" y2="12" stroke="var(--border)"/><rect x="${Math.min(c, x)}" y="2" width="${Math.max(1, Math.abs(x - c))}" height="8" rx="2" fill="${col}"/></svg>`;
}
function roundsSection() {
  if (!(D.rounds || []).length) return "";
  const rows = [];
  targets.forEach(t => {
    (D.rounds || []).filter(r => r.target === t).forEach(r => {
      const e = r.round ? roundEffects.find(x => x.target === t && x.round === r.round) : null;
      rows.push(`<tr>${multi ? `<td>${esc(labelOf(t))}</td>` : ""}<td>${r.round ? "r" + r.round : '<span class="muted">warm-up</span>'}</td>
        <td class="num">${r.seconds.toFixed(1)} s</td><td class="num"${r.background_cpu >= 0.1 ? ' style="color:var(--warn)"' : ""}>${r.background_cpu >= 0 ? pct(r.background_cpu, 0) : "–"}</td>
        <td class="num">${e ? signedPct(e.rel - 1) : ""}</td><td>${e ? roundBar(e.rel - 1) : ""}</td>
        <td class="num muted">${e ? `${signedPct(e.rel_q1 - 1)} … ${signedPct(e.rel_q3 - 1)}` : ""}</td>
        <td class="num">${e ? e.best : ""}</td><td class="num">${e ? e.worst : ""}</td></tr>`);
    });
  });
  const flagged = roundEffects.some(e => e.flagged);
  return `<h2>Rounds</h2>${flagged ? `<p class="warnline">Performance changed between rounds: one round was typically 10% or more faster or slower than the case medians. Likely causes are an SSD write cache (SLC) filling up, garbage collection on a nearly full drive, thermal throttling or other I/O on the device. Precondition with <span class="mono">--warmup</span>, add rounds, or space cases with <span class="mono">--cooldown</span>; compare targets only from runs made under similar conditions.</p>` : ""}
  <div class="card scroll"><table><tr>${multi ? "<th>Target</th>" : ""}<th>Round</th><th class="num">Duration</th><th class="num">Other CPU</th><th class="num" colspan="2">Typical speed vs. case median</th><th class="num">Middle half</th><th class="num">Fastest in</th><th class="num">Slowest in</th></tr>${rows.join("")}</table></div>
  <p class="note">For every case with 3+ rounds, each round's value is divided by the case's median (inverted for durations, so positive always means faster). The column shows the median of these ratios over all cases, the middle half their interquartile range, and the last two columns count the cases in which the round was the fastest or the slowest.</p>`;
}
app.innerHTML = header() + tiles() + targetsTable() + benchSection() + roundsSection() + testsSection() + featuresSection() + methodSection();
// expandable detail rows; as wide as the visible part of a table that scrolls sideways
const fitDetails = () => document.querySelectorAll(".fit").forEach(f => { f.style.width = f.closest(".scroll").clientWidth - 32 + "px"; });
window.addEventListener("resize", fitDetails);
const byGroup = new Map(groups.map(g => [g.id, g]));
app.addEventListener("click", e => {
  const tr = e.target.closest("tr.row");
  if (!tr) return;
  const next = tr.nextElementSibling;
  if (next && next.classList.contains("detail")) { next.remove(); tr.classList.remove("open"); return; }
  const g = byGroup.get(tr.dataset.g), r = g.rows[+tr.dataset.r];
  const d = document.createElement("tr");
  d.className = "detail";
  d.innerHTML = `<td colspan="${tr.closest("table").rows[0].cells.length}"><div class="fit">${detailHtml(g, r)}</div></td>`;
  tr.after(d);
  fitDetails();
  tr.classList.add("open");
});
// filtering
function applyFilter() {
  const q = (document.getElementById("q")?.value || "").toLowerCase().split(/\s+/).filter(Boolean);
  const onlyNoisy = document.getElementById("noisy")?.checked;
  document.querySelectorAll("table.bench").forEach(tbl => {
    let lastGrp = null, visible = 0;
    for (const tr of tbl.rows) {
      if (tr.classList.contains("grp")) { if (lastGrp) lastGrp.style.display = visible ? "" : "none"; lastGrp = tr; visible = 0; continue; }
      if (tr.classList.contains("detail")) { tr.style.display = tr.previousElementSibling.style.display; continue; }
      if (!tr.classList.contains("row")) continue;
      const show = q.every(w => tr.dataset.text.includes(w)) && (!onlyNoisy || tr.dataset.noisy === "1");
      tr.style.display = show ? "" : "none";
      visible += show;
    }
    if (lastGrp) lastGrp.style.display = visible ? "" : "none";
  });
}
document.getElementById("q")?.addEventListener("input", applyFilter);
document.getElementById("noisy")?.addEventListener("change", applyFilter);
</script>
</body>
</html>
)FSB";

}  // namespace

void write_html(const fs::path& out, const RunSummary& sum) {
    std::ofstream o(out, std::ios::binary);
    if (!o) throw std::runtime_error("cannot write " + path_str(out));
    std::string doc = json_document(sum);
    // Benchmark descriptions for the group headers.
    auto js = [](const std::string& v) {
        std::string q = "\"";
        for (char c : v) {
            if (c == '"' || c == '\\') q += '\\', q += c;
            else if (c == '<') q += "\\u003c";
            else if (static_cast<unsigned char>(c) >= 0x20) q += c;
        }
        return q + "\"";
    };
    std::string desc = "{";
    for (auto& d : bench_registry()) desc += (desc.size() > 1 ? "," : "") + js(d.id()) + ":" + js(d.description);
    for (auto& [id, text] : app_descriptions()) desc += "," + js(id) + ":" + js(text);
    desc += "}";
    doc.insert(doc.rfind('}'), ",\n  \"descriptions\": " + desc + "\n");
    o << kHead << doc << kScript1 << kScript2 << kScript3 << kScript4 << kScript5;
}

}  // namespace fsb
