# Changelog

All notable changes to fsbench. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and versions follow [Semantic Versioning](https://semver.org/).

## [1.1.0] - Unreleased

### Added

- macOS support (11 and later, Apple silicon and Intel in one file): all functional tests, benchmarks, `fsbench app`
  and `fsbench impact`. The README lists what macOS does not report.

### Changed

- `fsbench app` counts the inodes in use rather than the free ones, which is right for filesystems that create inodes
  on demand (XFS, APFS).

## [1.0.0] - 2026-12-24

First release.

### Programs

- `fsbench app` runs a program several times and measures what it costs: wall-clock and CPU time, memory, page
  faults, bytes and calls read and written, traffic of the disk, space and files used, and pressure on the whole
  system. Every process the program starts is counted, however short-lived. Several programs, or versions of one,
  can be compared with a significance test.
- `fsbench impact` measures how much a running program slows down everything else: small disk, file, CPU, memory
  and scheduling probes run with and without it, in alternating order.
- `--fail-if-worse PCT` turns any comparison into a regression check for CI (exit code 3).

### Filesystems

- 98 functional tests of I/O, metadata, directories, names, copy, move, rename, delete, links, advanced features and
  concurrency, with a matrix of the features the filesystem supports.
- Benchmarks of sequential and random I/O, access skew, fsync cost, sync latency, fragmentation, metadata rates,
  directory scaling, copy, move and delete, and application workloads (file, web, mail and database server).

### Results

- Repeated rounds with means, 95% confidence intervals, variation, outliers, drift and pooled latency percentiles.
- Reports as HTML with charts, JSON, CSV and Markdown, a crash-safe log of every run, and `fsbench report` to merge
  or compare saved results.

### Downloads

- Single-file binaries without dependencies for Linux and Windows on x64 and ARM64, plus `.deb` and `.rpm` packages.
- The files are not code-signed. Compare them with `SHA256SUMS` or run `gh attestation verify`; the README explains the
  warnings that Windows and Fedora show.
