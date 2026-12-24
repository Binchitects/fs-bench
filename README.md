# fsbench — filesystem tests, benchmarks and program impact

**[Download](https://github.com/Binchitects/fs-bench/releases/latest)** · [Changelog](CHANGELOG.md)

A single native C++20 binary for **Linux, Windows and macOS** (x64 and ARM64) that

- **tests and benchmarks filesystems** (`fsbench test`, `fsbench bench`),
- **measures what a program costs**: time, CPU, memory, bytes read and written, disk traffic, space used ([`fsbench app`](#what-does-a-program-cost-fsbench-app)),
- **measures how much a program slows down everything else** while it runs ([`fsbench impact`](#what-does-it-do-to-everything-else-fsbench-impact)).

In detail, it

1. **verifies filesystem behaviour**: 98 functional tests covering I/O semantics, metadata, directories, names, copy / move / rename / delete, links, advanced features and concurrency;
2. **builds a feature matrix** showing what the filesystem supports (sparse files, reflinks, xattrs/ADS, case sensitivity, timestamp resolution, …);
3. **benchmarks performance**: sequential and random I/O, access skew, read/write mixes, fsync cost, compressible data, fragmentation, sync latency, metadata rates, directory scaling, file-size sweeps, copy/move/delete, and application workloads (file server, web server, mail server, OLTP database);
4. **repeats every benchmark** in round-robin rounds and reports **statistics across runs**: mean, 95% confidence interval, CV, outliers, drift, pooled latency percentiles;
5. **compares filesystems side by side** with a significance test (Welch's t-test) for every case;
6. **tracks whole process trees**, so short-lived helpers of a program are counted too, and compares programs or versions of one with the same statistics;
7. writes **HTML (with charts), JSON, CSV and Markdown** reports, plus a crash-safe run log, and can **merge results from several runs** later.

## Download

Every [release](https://github.com/Binchitects/fs-bench/releases/latest) has ready-made files. They need nothing installed.

| System | File |
|---|---|
| Linux, any distribution | `fsbench-linux-x64`, `fsbench-linux-arm64`: the program itself |
| Debian, Ubuntu | `fsbench-<version>-linux-<arch>.deb` |
| Fedora, RHEL, openSUSE | `fsbench-<version>-linux-<arch>.rpm` |
| Windows 10 and later | `fsbench-windows-x64.exe`, `fsbench-windows-arm64.exe`: the program itself |
| macOS 11 and later | `fsbench-macos-universal`: the program itself, for Apple silicon and Intel |
| with documentation | `fsbench-<version>-<system>-<arch>.tar.gz` or `.zip` |

```bash
curl -fLo fsbench https://github.com/Binchitects/fs-bench/releases/latest/download/fsbench-linux-x64
chmod +x fsbench
./fsbench --version
```

The `.rpm` packages are not signed, and recent Fedora versions refuse unsigned packages. Check the download as described below, then install it with `sudo rpm -i --nosignature fsbench-*.rpm`, or use the plain program instead.

The Windows programs are not code-signed, so SmartScreen may warn about a downloaded copy (*More info → Run anyway*).

The macOS program is not notarized by Apple. macOS blocks such a program if a browser downloaded it, but not if `curl` did. After checking the download, you can allow it with `xattr -d com.apple.quarantine fsbench-macos-universal`.

To check a download, compare it with `SHA256SUMS`, or ask GitHub to confirm that this repository's workflow built it:

```bash
gh attestation verify fsbench --repo Binchitects/fs-bench
```

## Build

Requires a C++20 compiler (GCC ≥ 11, Clang ≥ 14, or MSVC 2019 16.10+ / 2022). CMake is optional.

**Linux and macOS** (on a Mac with the Xcode command line tools: `xcode-select --install`)
```bash
./build.sh            # CMake if installed, otherwise g++ directly → build/fsbench
```

**Windows** (from a *Developer Command Prompt for VS*)
```bat
build.bat             :: CMake if installed, otherwise cl.exe → build\fsbench.exe
```

**Any platform with CMake**
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
```

**Cross-compile a Windows .exe from Linux** (with [Zig](https://ziglang.org) as the C++ toolchain)
```bash
zig c++ -target x86_64-windows-gnu -std=c++20 -O2 -Isrc src/*.cpp src/tests/*.cpp src/bench/*.cpp -ladvapi32 -lwinmm -o build-win/fsbench.exe
```

The GitHub Actions workflow in `.github/workflows/ci.yml` builds and runs the suite on Ubuntu, Windows (MSVC, NTFS) and macOS (APFS).

## Usage

```
fsbench [all|test|bench|list|info] [options]
fsbench app [options] -- PROGRAM [ARGS...]
fsbench impact [options] -- PROGRAM [ARGS...]
fsbench report FILE[=LABEL]... [options]
```

| Command | What it does |
|---|---|
| `all` (default) | functional tests, then benchmarks |
| `test` | functional tests only |
| `bench` | benchmarks only |
| `list` | list every test and benchmark with a description |
| `info` | system and filesystem information for the targets |
| `app` | what a program costs, see [below](#what-does-a-program-cost-fsbench-app) |
| `impact` | how much a program slows down the rest of the system, see [below](#what-does-it-do-to-everything-else-fsbench-impact) |
| `report` | merge or compare saved results, see [Reports and logs](#reports-and-logs) |

Key options (`fsbench --help` lists all of them):

| Option | Meaning |
|---|---|
| `-t, --target DIR` | directory on the filesystem under test; repeat to compare filesystems |
| `-a, --alt-target DIR` | directory on a **different** filesystem; enables the cross-device move/copy tests and benchmarks |
| `-p, --profile` | `quick` (≈8 min for `all` on an NVMe SSD) · `standard` (default, 5 rounds: can take an hour or more; lower with `-r`) · `full` |
| `-f, --filter` / `-x, --exclude` | comma-separated patterns on `category/name`, e.g. `io/*,copy` |
| `--file-size`, `--duration`, `--block-sizes`, `--rand-block-sizes`, `--threads`, `--io-modes`, `--rw-mix`, `--files`, `--tree-files` | override the profile |
| `-r, --repeat N` | measured rounds of every benchmark (statistics are computed across them) |
| `--warmup N` | unrecorded warm-up rounds first |
| `--cooldown TIME` | pause before each benchmark case (lets SSD caches and write-back settle) |
| `--no-sync` | don't flush the filesystem before each benchmark case |
| `--html FILE` | self-contained HTML report with charts (works offline) |
| `--json FILE`, `--csv FILE`, `--md FILE` | reports; `--csv` also writes `FILE_runs.csv`, `FILE_tests.csv` and, with several targets, `FILE_compare.csv` |
| `--log FILE` | append every run as one JSON line the moment it finishes |
| `-o, --out-dir DIR` | write all of the above into `DIR` with a timestamped name |
| `--fail-if-worse PCT` | exit with code 3 if anything is significantly worse than the baseline by more than PCT percent. For `app`, only the time, cpu, memory and io groups count, because the others include the activity of the whole machine |
| `--keep` | keep the scratch files |

Examples:
```bash
# Full functional check of a disk
fsbench test -t /mnt/data

# Compare three filesystems
fsbench bench -t /mnt/ext4 -t /mnt/xfs -t /mnt/btrfs --json compare.json --md compare.md

# Windows: NTFS vs ReFS/Dev Drive, with cross-volume moves to E:
fsbench all -t C:\fsb -t D:\fsb -a E:\fsb --profile quick --md report.md

# Only random I/O, deeper queue via threads, 10 s per point
fsbench bench -t /mnt/nvme -f "io/rand*" --threads 1,8,32 --duration 10s

# 10 measured rounds after a warm-up, everything written to results/
fsbench bench -t /mnt/nvme -r 10 --warmup 1 --cooldown 2s -o results/

# Merge runs captured at different times (or on different machines) into one statistical report
fsbench report results/monday.json=before results/friday.json=after --html before-after.html
```

All work happens in a fresh `fsbench-<pid>-<time>` directory under each target, which is removed at the end unless you pass `--keep`. The exit code is `0` when everything passes, `1` if any test fails or any benchmark errors, `2` for usage errors, `3` for a regression found by `--fail-if-worse`, and `130` when interrupted.

### Profiles

| | data size | run time | seq block sizes | rand block sizes | threads | read shares | metadata files | tree files | rounds |
|---|---|---|---|---|---|---|---|---|---|
| quick | 256 MiB | 2 s | 1M | 4K | 1, 4 | 70% | 2 000 | 1 000 | 3 |
| standard | 1 GiB | 5 s | 64K, 1M | 4K | 1, 4, 16 | 90/70/50% | 10 000 | 5 000 | 5 |
| full | 4 GiB | 10 s | 4K, 64K, 1M, 8M | 4K, 64K | 1 … 32 | 90 … 10% | 50 000 | 20 000 | 1 warm-up + 5 |

The data size shrinks automatically if the target lacks free space (about 3× the data size is needed).

## What does a program cost? `fsbench app`

```bash
# Run an importer 5 times and watch the filesystem it writes to
fsbench app -t /data --tree /data -- ./import --file big.csv

# Compare two versions, 10 rounds, all reports in results/
fsbench app -t /data -c "old=./import-1.4 big.csv" -c "new=./import-1.5 big.csv" --cleanup "rm -f /data/import.db" -r 10 -o results/

# Watch a service that is already running for a minute, three times
fsbench app --pid 4321 --duration 60s -r 3

# In CI: fail if the new version is significantly worse by more than 10%
fsbench app -c "old=./old" -c "new=./new" -r 10 --fail-if-worse 10
```

| Group | What is measured |
|---|---|
| `app/time` | wall clock, CPU time in the program and in the kernel, time to flush what it left in memory |
| `app/cpu` | average cores used, context switches (Linux, macOS) |
| `app/memory` | peak memory of all its processes together, page faults |
| `app/io` | bytes and calls it read and wrote; on Linux also how much of that reached the storage layer. On macOS only bytes read from the disk and file data written |
| `app/disk` | traffic, requests and busy time of the whole disk, including the final flush |
| `app/files` | space and inodes used, and with `--tree DIR` the files and bytes added there |
| `app/system` | CPU used by others, drop in available memory, and on Linux the time tasks spent waiting for CPU, I/O and memory |

- **Every process counts**: children, grandchildren and processes that outlive their parent. The numbers come from the kernel's own accounting when a process ends (a job object on Windows), not from sampling, so nothing is too short-lived. Two exceptions are sampled: memory over time, and everything about programs observed with `--pid`.
- **Everything is a cost**, so *better* means less. A faster program that uses more CPU is better in one row and worse in another. Decide which rows matter to you.
- `app/disk`, `app/files` and `app/system` see the **whole machine**. fsbench reports how busy the disk is before it starts; on a busy system trust `app/io` first.
- Services started through a daemon that was already running (Docker, systemd, a database server) do their work outside the program's process tree. Use `--pid` for the daemon, or `fsbench impact`.
- **macOS has no complete accounting of a process tree.** CPU time, page faults and peak memory are exact for every process that its parent waits for. Disk reads and writes have to be read from each process before it is gone. fsbench follows the kernel's fork and exit events to do that, and reads running children every 5 ms, but it can miss the last few milliseconds of a child. When that is possible the result says so (*at least this much*). Data that is deleted before it reaches the disk still counts as sent to storage. A process that detaches itself into another process group within a few milliseconds can be missed without a note. macOS also reports no read and write calls, no busy time of the disk and no pressure figures, so those rows are absent.
- On Linux, data moved with `splice`, `mmap` or `io_uring` does not pass through read and write calls. It is missing from *read/written by the program* but included in *fetched from/sent to storage*.
- Windows counts CPU time in steps of about 15.6 ms, so the CPU figures of very short programs are coarse there.
- On Windows, *read/written by the program* covers files, pipes and devices alike.
- Programs run in the background with no input. Their output is discarded unless you pass `--show-output`. `--cold` empties the page cache before every run (Linux and macOS, root).

## What does it do to everything else? `fsbench impact`

```bash
# How much does a backup disturb the machine?
fsbench impact -t /data -- ./backup.sh

# Compare two candidates with an idle system
fsbench impact -t /data -c "rsync=rsync -a /src /data/copy" -c "restic=restic backup /src" --html impact.html
```

Small operations run at a fixed, light pace, first on the idle system and then while the program runs. The program is started again if it finishes early, at most 20 times a second. The order alternates every round, so that slow drift of the machine cancels out.

| Probe | What it feels like when it gets slower |
|---|---|
| `disk_read` (4 KiB random read) | programs start and open files slowly |
| `disk_commit` (4 KiB write that must reach the disk) | databases and editors hang on save |
| `file_create` (create, write, delete a small file) | builds, installs and unpacking crawl |
| `cached_read` (file that was in memory) | the program pushed your files out of memory |
| `compute` (fixed calculation) | everything takes longer; can also get *faster*, because a busy CPU may clock higher than an idle one |
| `memory_copy` (8 MiB) | memory bandwidth is used up |
| `wakeup` (how late a sleeping thread wakes) | input, audio and video stutter |

Each probe reports the average and the slowest 1%. Latencies differ by factors rather than amounts, so means are geometric and differences are ratios of them. The probes wait for one operation to finish before starting the next, so very long stalls are counted once and somewhat understated.

**Something that is always on**, such as an antivirus, sync client or service, cannot be started and stopped by fsbench. Measure both states by hand and merge them:

```bash
fsbench impact -t /data --name off --json off.json     # with the service stopped
fsbench impact -t /data --name on --json on.json       # with the service running
fsbench report off.json=off on.json=on --html service.html
```

**Checking the method on your machine:** compare idle with a program that does nothing. Nearly every row should be *not significant* (about 1 in 20 is expected by chance).

```bash
fsbench impact -t /data -- sleep 1000
```

## Functional tests

Each test reports **PASS**, **FAIL**, **N/A** (the filesystem or OS doesn't offer the feature) or **SKIP** (a precondition is missing, e.g. no `--alt-target`, or running as root).

| Category | Tests |
|---|---|
| `io` | create, round-trip at many sizes, random pwrite/pread against an in-memory model, cursor I/O, append mode, exclusive create, missing files, truncate shrink/grow, write past EOF (zero-filled gap), read past EOF, multi-handle coherence, fsync/fdatasync/directory fsync, O_SYNC/O_DSYNC, files > 4 GiB, 64 MiB integrity stress, mmap coherence, direct I/O, anonymous temp files (O_TMPFILE / delete-on-close) |
| `metadata` | stat consistency, mtime on write/truncate, directory mtime, timestamp resolution and range (pre-1970, post-2038), atime policy (strict/relatime/noatime), birth time, ctime, read-only enforcement, POSIX mode bits, inode stability, space accounting |
| `dirs` | mkdir/rmdir, non-empty rmdir, 64-level nesting, 5 000-entry enumeration, entry types, delete-while-iterating, directory link counts, long paths (260 / 1100 / 3900 chars) |
| `names` | Unicode in 10 scripts incl. emoji and NFC/NFD, special characters, Windows-reserved characters, DOS device names, max name length (ASCII / 2-byte / 4-byte chars), case sensitivity and preservation, case-only rename |
| `ops` | **rename**: same/cross dir, overwrite, *atomic replace under a concurrent reader*, no-replace, exchange, directories, invalid directory renames, open files, self-rename. **move**: same filesystem, cross-device (copy+delete fallback). **copy**: every method (read/write, direct, kernel `copy_file_range`/`CopyFileEx`, mmap, `std::filesystem`), reflink/block clone, overwrite options, copy onto itself, metadata preservation, recursive tree copy, 256 MiB integrity. **delete**: files, open files (POSIX vs delete-pending), read-only files, mapped files, trees |
| `links` | hard links (basic, 1 000 per file, restrictions, same-inode rename), symlinks to files/directories, dangling, loops, relative links moved with their targets, long targets |
| `features` | sparse files + SEEK_HOLE/allocated ranges, hole punching, preallocation, xattrs (Linux, macOS) / alternate data streams (Windows) incl. size/count limits, byte-range locks, change notification (inotify / kqueue / ReadDirectoryChangesW), volume info |
| `apps` | accounting of launched programs against children with exactly known I/O and CPU use: direct, grandchild, background; exit codes; stopping |
| `concurrency` | parallel writers, interleaved stripes of one file, O_APPEND atomicity, exclusive-create race, mkdir race, rename race, torn-read detection |

## Benchmarks

| Category | Benchmark | Measures |
|---|---|---|
| `io` | `seq_write`, `seq_overwrite`, `seq_read`, `seq_read_cached` | single-stream throughput per block size and I/O mode; writes include the final fsync |
| | `seq_write_mt`, `seq_read_mt` | aggregate throughput with N parallel streams |
| | `rand_read`, `rand_write` | IOPS and latency percentiles per block size × threads × mode |
| | `rand_mix` | random read/write mix, sweeping the read share (`--rw-mix`, e.g. 90/10, 70/30, 50/50) |
| | `rand_read_skew` | skewed access: Zipf (θ = 0.99) and hotspot (90% of I/O on 10% of the file) |
| | `read_order` | cold reads forward, backward and stride-2 (read-ahead effectiveness) |
| | `write_fsync_every` | sequential writes with an fsync every 64K / 1M / 16M / only at the end |
| | `data_pattern` | writes of zeros, 2:1 compressible and incompressible data (compression, zero detection) and the space they allocate |
| | `fragmented_read` | cold read of a contiguously written file vs. one grown by interleaved appends |
| | `mmap_read` | page-fault-driven read throughput |
| `latency` | `sync_write` | durable 4 KiB writes: append+fsync, append+fdatasync, overwrite+fdatasync, O_DSYNC, direct+O_DSYNC (the database WAL pattern) |
| `meta` | `file_ops` | create, stat, open/close, readdir, set_times, rename, cross-dir rename and delete rates for N files |
| | `small_files` | 4 KiB create+write, read, create+write+fsync, delete |
| | `file_size_sweep` | create+write, read and delete of many files at 1K, 4K, 16K, 64K and 256K |
| | `dir_scaling` | create / stat / delete in directories already holding 100 … N entries |
| | `lookup` | stat of existing and missing names, open of missing names, stat 16 levels deep |
| | `xattr_ops` | xattr (Linux, macOS) / alternate data stream (Windows) set, get, list, remove |
| | `locks` | byte-range lock + unlock, uncontended and 4 threads on disjoint ranges |
| | `mkdir_rmdir`, `links`, `parallel_create`, `tree_walk` | directory ops, hard/symlink creation, shared-dir vs per-thread-dir contention, deep tree traversal |
| `ops` | `copy_file` | one large file copied with every method incl. reflink (cold source, destination fsync included) |
| | `copy_tree` | mixed-size tree via `std::filesystem::copy` vs N-thread kernel copy |
| | `copy_sizes` | kernel copy of many files at 4K, 64K, 1M and 16M (files/s and MB/s) |
| | `delete_tree`, `delete_large`, `delete_sizes` | `remove_all` rate; unlink/truncate time of a large file; delete rate by file size |
| | `atomic_save` | write-temp + fsync + rename + directory fsync (crash-safe save) |
| | `cross_device` | copy/move of a large file and a tree to `--alt-target` |
| `scenario` | `fileserver` | create+write, append, whole-file read, delete and stat over files averaging 128K (after filebench's *fileserver*) |
| | `webserver` | ten whole-file reads of 16K files per append to a shared log (*webserver*) |
| | `varmail` | delete, create+append+fsync, append+fsync, read (*varmail*, a mail server) |
| | `oltp` | random 8K page reads/writes (70/30) plus a WAL writer doing 4K append + fdatasync |

Every throughput and IOPS result also records latency (avg, p50, p90, p99, p99.9, p99.99, max) per operation and a rate timeline (100 ms intervals). Write data is incompressible and each block is unique unless a benchmark varies the data on purpose, so compression and dedup don't inflate the numbers. Scenarios report one row per operation type plus an "all ops" row.

## Repetition and statistics

A single benchmark run can be thrown off by write-back, SSD caches, CPU frequency changes or other processes. fsbench therefore runs every benchmark several times (`--repeat`, default 3–5 depending on profile) and reports the spread:

- **Round-robin rounds.** Round 1 runs every selected case, then round 2 runs them all again, and so on. Slow drift then spreads across all cases instead of biasing whichever ran last. Optional warm-up rounds (`--warmup`) are run and shown but not recorded. The filesystem is flushed (syncfs) before each case, and `--cooldown` adds a pause.
- **Per case:** n, mean, median, standard deviation, **CV** (run-to-run noise), min/max, quartiles, MAD, a **95% confidence interval** of the mean (Student's t), outliers (Tukey's 1.5 × IQR fences, flagged but never dropped) and **trend**, the Spearman correlation of the value with the round number. A |trend| of 0.9 or more over 5+ rounds is reported as drift (throttling, a filling SLC cache, background work).
- **Stability label:** stable (CV ≤ 2%), ok (≤ 5%), noisy (≤ 10%), unstable.
- **Latency:** every run keeps a mergeable log-linear histogram (≤ 6.25% bucket width), so percentiles are pooled over all operations of all rounds rather than averaged. The run-to-run CV of the p99 is reported too.
- **Comparison:** with several targets, each case is compared with the first target using Welch's t-test. The report gives the difference, its 95% CI, the p-value and a verdict (better / worse / not significant / fewer than 3 runs), and points out that about one in twenty "significant" results is expected by chance when there are many rows.
- **Background load:** CPU used by other processes is measured in every round and reported, so a noisy result can be traced to a busy machine.
- **Round effect:** every run is divided by its case's median and the ratios are pooled per round. A round that is typically 10% or more faster or slower than usual is flagged. This catches changing conditions (an SSD's write cache filling up, garbage collection on a nearly full drive, thermal throttling) even with only 3 rounds, when no single case can show a trend. Example: in one 3-round quick run on a busy machine, round 3 was the slowest in 102 of 139 cases and typically 17% slower; the same write cases run alone were steady across rounds.

### Reports and logs

| Output | Contents |
|---|---|
| console | each run as it finishes (tagged with its round), then a statistics or comparison table and a stability overview |
| `--html` | single self-contained page: summary tiles, per-case rows with run dots, CI band and sparkline; click a row for value-per-round, rate-over-time, latency-histogram and tail-percentile charts plus all statistics |
| `--json` | everything: config, system, targets, tests, features, **every raw run** (with histogram and timeline), aggregates, comparisons, round info |
| `--csv` | one row per case with all statistics; `_runs.csv` one row per run; `_compare.csv`; `_tests.csv` |
| `--md` | statistics tables per category, comparison table, methodology notes |
| `--log` | JSON lines, appended and flushed per run, so an interrupted run still leaves its data |

`fsbench report FILE...` reads JSON reports and run logs from any number of invocations, merges their runs (rounds are renumbered), recomputes the statistics and writes any of the reports above. Use it to collect more samples over time (run once a day, after a reboot, at different fill levels), to recover a crashed run from its `--log`, or to compare machines and configurations: `FILE=LABEL` renames that file's targets, e.g. `fsbench report a.json=noatime b.json=relatime --html cmp.html`. Without labels, runs of the same target and case are pooled; a run that appears in two files (a report and its own run log) is counted once, and a warning is printed when files were made with a different data size, run time or file count. `--filter` / `--exclude` work here too.

### Reading the numbers

- **Buffered vs direct**: `--io-modes buffered,direct` (the default) runs both. *Direct* (`O_DIRECT` / `FILE_FLAG_NO_BUFFERING`) bypasses the page cache and shows what the filesystem and device actually deliver. *Buffered* is what normal applications see.
- **Cache**: before cold buffered reads, the suite evicts the file from the page cache (`posix_fadvise(DONTNEED)` on Linux; `msync(MS_INVALIDATE)` on macOS; on Windows it opens a non-cached handle, which purges cached data for most files). Random buffered reads warm the cache as they run, and the result is labelled accordingly. Use a data size larger than RAM, or direct mode, for device-bound numbers.
- **Durability**: writes include a final fsync in their timing, so buffered results aren't just memory copies.
- Run benchmarks on an otherwise idle system. The report shows how much CPU other processes used; above about 10% expect noisy numbers.
- A wide confidence interval or a high CV means the difference between two numbers may not be real. Add rounds (`-r 10`) or quiet the system before drawing conclusions, and rely on the comparison verdict rather than eyeballing means.

## Platform notes

| Topic | Linux | Windows | macOS |
|---|---|---|---|
| Direct I/O | `O_DIRECT` (4 KiB alignment, or `STATX_DIOALIGN`) | `FILE_FLAG_NO_BUFFERING` | `F_NOCACHE`, after evicting the file from the cache |
| Kernel copy | `copy_file_range` → `sendfile` fallback | `CopyFileExW` | `copyfile()`, the system's copy routine (there is no in-kernel copy) |
| Reflink | `FICLONE` (btrfs, XFS, bcachefs, …) | `FSCTL_DUPLICATE_EXTENTS_TO_FILE` (ReFS / Dev Drive) | `clonefile()` (APFS) |
| Extended attributes | `user.*` xattrs | NTFS alternate data streams | xattrs |
| Locks | OFD byte-range locks (per handle) | `LockFileEx` | OFD byte-range locks (per handle) |
| Rename-replace | `rename(2)` / `renameat2` | `FileRenameInfoEx` with POSIX semantics, falling back to `MoveFileExW` | `rename(2)` / `renamex_np` |
| Long paths | up to `PATH_MAX` (4096) | `\\?\` paths internally; `std::filesystem` needs `LongPathsEnabled` | up to `PATH_MAX` (1024) |
| Symlinks | always | need Developer Mode or an elevated prompt (otherwise SKIP) | always |
| Program accounting | child subreaper, `wait4`, `/proc/PID/io`, `/proc/pressure` | job objects, performance counters | `wait4`, `proc_pid_rusage`, fork and exit events (kqueue) |
| Durable sync | `fsync`, `fdatasync` | `FlushFileBuffers` | `F_FULLFSYNC`, because `fsync` leaves data in the drive's cache |

- On macOS, `O_SYNC` and `O_DSYNC` writes do not flush the drive's cache, so the `latency/sync_write` cases with these flags are faster but less durable than the ones that call fsync.
- On Linux and macOS, `metadata/readonly_enforced` is skipped when running as root, because root bypasses permission checks.
- `sync_filesystem` (used by tree benchmarks) is `syncfs` on Linux and `sync_volume_np` on macOS. On Windows it needs administrator rights to flush the volume; without them the result is marked "no fs-wide sync available".

## Project layout

```
src/
  common.*            timing, RNG, hashing, latency statistics, formatting
  platform.hpp        OS abstraction (File, stat, xattr, copy, rename, fs info …)
  platform_posix.cpp  what Linux and macOS share
  platform_linux.cpp  Linux implementation
  platform_macos.cpp  macOS implementation
  platform_windows.cpp Windows implementation
  platform_common.cpp portable helpers + error classification
  app.*               the app and impact commands: runs, sampling, probes
  proc.hpp            starting and tracking process trees, disk and system counters
  proc_posix.cpp, proc_linux.cpp, proc_macos.cpp, proc_windows.cpp  implementations
  version.hpp         the version number
  framework.*         registry, round-robin runner, contexts, CHECK macros, run aggregation
  stats.*             descriptive statistics, Student t, Welch test, Spearman trend
  report.*            console output, JSON / CSV / Markdown writers, run log
  report_html.cpp     self-contained HTML report (embedded JSON + SVG charts)
  report_load.cpp     reading saved reports / logs for `fsbench report`
  json.*              minimal JSON reader
  main.cpp            CLI
  tests/*.cpp         functional tests (FSB_TEST)
  bench/*.cpp         benchmarks (FSB_BENCH)
```

### Adding a test or benchmark

```cpp
FSB_TEST(io, my_case, "one-line description") {
    auto p = ctx.path("file.bin");          // inside a fresh, per-test directory
    tu::write_file(p, "data");
    CHECK(tu::read_file(p) == "data");
    CHECK_ERR(plat::File::open(ctx.path("missing"), plat::open_flags::read), NotFound);
    ctx.feature("My feature", "yes");       // shows up in the feature matrix
}

FSB_BENCH(io, my_bench, "description") {
    BenchResult r = bu::time_ops(1000, [&](size_t i) { /* one operation */ });  // or bu::run_io(spec)
    r.category = "io"; r.name = "my_bench"; r.params = "bs=4K";  // params must not change between rounds
    ctx.report(r);
}
```

The runner calls a benchmark once per round. Results are grouped across rounds by category, name and params, so keep `params` free of values that change from run to run.

Drop the file in `src/tests/` or `src/bench/`. Both build scripts pick it up automatically.

### Making a release

Set the version in `src/version.hpp`, add a section for it to `CHANGELOG.md`, merge, and push a tag `v<version>`. The workflow in `.github/workflows/release.yml` builds and tests the packages for every platform and publishes them as a GitHub release with that changelog section as its text.

## License

AGPL-3.0, see [LICENSE](LICENSE).

