# Filesystem test & benchmark report

- **Started:** 2026-12-19T19:27:03  
- **OS:** Ubuntu 26.04.1 LTS (Linux 7.0.0-48-generic x86_64)  
- **CPU:** 13th Gen Intel(R) Core(TM) i7-13700K (24 logical)  
- **RAM:** 61.49 GiB  
- **Profile:** quick, 3 measured round(s), data size 256.00 MiB, 2.0 s per timed run  
- **Total time:** 7.5 min
- **Background CPU load:** other processes used 30% of the CPU on average (max 36%) during the benchmark rounds
- **Typical speed per round:** r1 +3% (fastest in 97, slowest in 6); r2 +0% (fastest in 32, slowest in 31); r3 -17% (fastest in 10, slowest in 102) of 139 cases vs. each case's median -- **performance changed between rounds: an SSD write cache filling up, garbage collection, thermal throttling or other I/O. Precondition with --warmup, add rounds, or space cases with --cooldown**

## Targets

| Path | Filesystem | Device | Block | Capacity | Options |
|---|---|---|---|---|---|
| /home/ghadyani/disk-test/.scratch | ext4 | /dev/nvme1n1p2 | 4096 | 1.79 TiB | rw,relatime,rw |

## Functional tests

| Target | Test | Status | Details |
|---|---|---|---|
| /home/ghadyani/disk-test/.scratch | `io/create_empty` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/write_read_roundtrip` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/positional_io` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/sequential_cursor` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/append_mode` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/exclusive_create` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/open_missing` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/truncate_shrink_grow` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/truncate_on_open` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/write_past_eof` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/read_past_eof` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/multi_handle_coherence` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/fsync_durability_api` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/sync_write_flags` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/large_file_4g` | PASS | allocated after 4 KiB write at 5 GiB: 4.00 KiB |
| /home/ghadyani/disk-test/.scratch | `io/integrity_stress` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/mmap_coherence` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `io/direct_io` | PASS | unaligned direct write: rejected (Invalid argument) |
| /home/ghadyani/disk-test/.scratch | `io/anonymous_tmpfile` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/stat_basics` | PASS | 12345-byte file allocates 16384 bytes |
| /home/ghadyani/disk-test/.scratch | `metadata/mtime_on_write` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/dir_mtime_on_change` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/timestamp_resolution` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/atime_policy` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/birth_time` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/ctime_on_change` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/readonly_enforced` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/posix_mode_bits` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/file_identity` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `metadata/space_accounting` | PASS | free space dropped by 70.88 MiB after writing 64 MiB (other activity on the volume affects this) |
| /home/ghadyani/disk-test/.scratch | `dirs/mkdir_rmdir` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/rmdir_nonempty` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/nested_create` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/enumerate_many` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/entry_types` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/delete_while_iterating` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/dir_link_count` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `dirs/long_paths` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/unicode` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/special_chars` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/reserved_chars` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/reserved_device_names` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/max_name_length` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/case_sensitivity` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `names/case_only_rename` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_file` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_overwrite` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_atomic_replace` | PASS | 396 reads, 0 missing, 0 torn, 0 open/read errors, 0 failed renames |
| /home/ghadyani/disk-test/.scratch | `ops/rename_noreplace` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_exchange` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_directory` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_dir_edge_cases` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_open_file` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/rename_same_path` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/move_tree_same_fs` | PASS | moved 300 files in 16.8 us |
| /home/ghadyani/disk-test/.scratch | `ops/move_cross_device` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/copy_methods` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/copy_reflink` | N/A | reflink not supported: Operation not supported |
| /home/ghadyani/disk-test/.scratch | `ops/copy_overwrite_options` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/copy_onto_self` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/copy_metadata` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/copy_tree` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/copy_large_integrity` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/delete_file` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/delete_open_file` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/delete_readonly` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/delete_mapped_file` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `ops/delete_tree` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/hardlink_basic` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/hardlink_many` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/hardlink_restrictions` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/symlink_file` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/symlink_dir` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/symlink_dangling` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/symlink_loop` | PASS | loop error: symlink-loop (Too many levels of symbolic links) |
| /home/ghadyani/disk-test/.scratch | `links/symlink_relative_move` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `links/symlink_long_target` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `features/sparse_files` | PASS | 1 GiB logical, 128.00 KiB allocated<br>2 data ranges reported |
| /home/ghadyani/disk-test/.scratch | `features/punch_hole` | PASS | allocated 16.00 MiB -> 8.00 MiB |
| /home/ghadyani/disk-test/.scratch | `features/preallocate` | PASS | allocated after reserving 64 MiB: 64.00 MiB |
| /home/ghadyani/disk-test/.scratch | `features/xattrs` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `features/byte_range_locks` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `features/change_notification` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `features/volume_info` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/parallel_files` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/disjoint_pwrite` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/atomic_append` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/exclusive_create_race` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/mkdir_race` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/rename_race` | PASS |  |
| /home/ghadyani/disk-test/.scratch | `concurrency/readers_during_writes` | PASS | 4356462 reads, 352 torn |

## Feature matrix

| Feature | ext4 |
|---|---|
| Directory fsync | yes |
| Files > 4 GiB | yes |
| mmap shared coherence | yes |
| Direct I/O | yes (align 4096) |
| Anonymous temp files | O_TMPFILE + linkat |
| mtime resolution | 1 ns |
| Timestamps before 1970 | yes |
| Timestamps after 2038 | yes |
| atime updates | strictatime |
| Birth time | yes |
| ctime updated on rename | yes |
| Read-only enforcement | yes |
| POSIX mode bits | yes |
| Block size | 4096 |
| Directory nlink | 2 + subdirs |
| Longest path created | 3925 chars |
| Unicode normalization | none (byte-exact) |
| Special-character names | 23/23 accepted |
| Windows-reserved chars allowed | backslash asterisk question dquote lt gt pipe ctrl-01 colon |
| DOS device names usable | CON nul.txt AUX COM1 LPT1.log |
| Max name: ASCII chars | 255 |
| Max name: 'é' chars | 127 |
| Max name: emoji chars | 63 |
| Case sensitive | yes |
| Case preserving | yes |
| Atomic rename-replace | yes |
| Rename no-replace | yes |
| Rename exchange | yes |
| Rename dir over empty dir | replaces |
| Reflink / block clone | no |
| Copy (std::filesystem) keeps | mode |
| Copy (kernel) keeps | content only |
| Copy (readwrite) keeps | content only |
| Delete open file | POSIX (name freed immediately) |
| Delete read-only file | allowed |
| Delete mapped file | allowed |
| Hard links | yes |
| Hard links per file (tested) | >= 1000 |
| rename(link, same-inode link) | no-op (POSIX) |
| Symbolic links | yes |
| Create through dangling symlink | creates target |
| Sparse files | yes |
| Hole/data query (SEEK_HOLE) | yes |
| Hole punching | yes (deallocates) |
| Preallocation | yes |
| Extended attributes | extended attributes (user.* namespace) |
| Largest xattr value (tested) | 1.00 KiB |
| xattrs per file (tested) | 95 |
| Byte-range locks | yes |
| Change notification | yes (18.2 us) |
| Filesystem type | ext4 |
| Max name length (reported) | 255 |
| Atomic concurrent append | yes |
| Torn 4K reads under concurrent writes | 352 observed |

## Benchmark statistics

Each value is the mean over the measured rounds. **95% CI** is the Student-t confidence interval of the mean, **CV** the run-to-run coefficient of variation, **trend** the Spearman correlation of the value with the round number (close to +-1 = steady drift). Latency percentiles are pooled over every operation of every round.

### io

| Target | Benchmark | Params | n | Mean | 95% CI | CV | Min | Max | Trend | Stability | p50 | p99 | p99.9 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ext4 | `io/seq_write` | bs=1M buffered T=1 | 3 | 890.93 MiB/s | 0 B/s – 3.45 GiB/s | 119.4% | 260.19 MiB/s | 2.07 GiB/s |  | unstable | 132.1 us | 244.5 us | 294.9 us |
| ext4 | `io/seq_write` | bs=1M direct T=1 | 3 | 1.08 GiB/s | 0 B/s – 4.49 GiB/s | 127.2% | 258.99 MiB/s | 2.66 GiB/s |  | unstable | 748.2 us | 35.49 ms | 39.85 ms |
| ext4 | `io/seq_overwrite` | bs=1M buffered T=1 | 3 | 1.49 GiB/s | 0 B/s – 4.28 GiB/s | 75.0% | 290.79 MiB/s | 2.49 GiB/s |  | unstable | 232.2 us | 475.1 us | 720.9 us |
| ext4 | `io/seq_overwrite` | bs=1M direct T=1 | 3 | 1.49 GiB/s | 0 B/s – 4.54 GiB/s | 82.5% | 225.55 MiB/s | 2.67 GiB/s |  | unstable | 420.7 us | 39.15 ms | 41.94 ms |
| ext4 | `io/seq_read` | bs=1M buffered T=1 | 3 | 1.87 GiB/s | 0 B/s – 3.75 GiB/s | 40.4% | 1.32 GiB/s | 2.73 GiB/s |  | unstable | 371.0 us | 3.01 ms | 6.55 ms |
| ext4 | `io/seq_read` | bs=1M direct T=1 | 3 | 2.47 GiB/s | 1.46 GiB/s – 3.48 GiB/s | 16.5% | 2.03 GiB/s | 2.84 GiB/s |  | unstable | 366.1 us | 994.0 us | 1.64 ms |
| ext4 | `io/seq_read_cached` | bs=1M buffered T=1 | 3 | 10.90 GiB/s | 8.05 GiB/s – 13.75 GiB/s | 10.5% | 9.60 GiB/s | 11.74 GiB/s |  | unstable | 85.0 us | 136.2 us | 155.6 us |
| ext4 | `io/seq_write_mt` | bs=1M buffered T=4 | 3 | 1.50 GiB/s | 0 B/s – 4.30 GiB/s | 75.0% | 206.19 MiB/s | 2.17 GiB/s |  | unstable | 236.4 us | 360.4 us | 1.05 ms |
| ext4 | `io/seq_write_mt` | bs=1M direct T=4 | 3 | 1.90 GiB/s | 0 B/s – 5.70 GiB/s | 80.5% | 162.05 MiB/s | 3.03 GiB/s |  | unstable | 1.17 ms | 102.06 ms | 130.02 ms |
| ext4 | `io/seq_read_mt` | bs=1M buffered T=4 | 3 | 2.46 GiB/s | 426.52 MiB/s – 4.50 GiB/s | 33.4% | 1.73 GiB/s | 3.35 GiB/s |  | unstable | 1.16 ms | 7.75 ms | 9.96 ms |
| ext4 | `io/seq_read_mt` | bs=1M direct T=4 | 3 | 2.80 GiB/s | 722.58 MiB/s – 4.90 GiB/s | 30.1% | 1.83 GiB/s | 3.36 GiB/s |  | unstable | 1.15 ms | 7.60 ms | 11.53 ms |
| ext4 | `io/rand_read` | bs=4K buffered T=1 | 3 | 57.95 MiB/s | 0 B/s – 258.14 MiB/s | 139.1% | 9.80 MiB/s | 150.98 MiB/s |  | unstable | 41.6 us | 681.9 us | 1.01 ms |
| ext4 | `io/rand_read` | bs=4K buffered T=4 | 3 | 5.29 GiB/s | 0 B/s – 27.59 GiB/s | 169.7% | 107.60 MiB/s | 15.65 GiB/s |  | unstable | 544 ns | 42.9 us | 660.3 us |
| ext4 | `io/rand_read` | bs=4K direct T=1 | 3 | 58.05 MiB/s | 0 B/s – 131.69 MiB/s | 51.1% | 29.58 MiB/s | 88.74 MiB/s |  | unstable | 44.5 us | 660.3 us | 835.6 us |
| ext4 | `io/rand_read` | bs=4K direct T=4 | 3 | 237.77 MiB/s | 0 B/s – 576.75 MiB/s | 57.4% | 91.62 MiB/s | 361.85 MiB/s |  | unstable | 43.8 us | 660.4 us | 993.7 us |
| ext4 | `io/rand_write` | bs=4K buffered T=1 | 3 | 2.91 GiB/s | 1.94 GiB/s – 3.89 GiB/s | 13.5% | 2.65 GiB/s | 3.36 GiB/s |  | unstable | 900 ns | 2.2 us | 4.9 us |
| ext4 | `io/rand_write` | bs=4K buffered T=4 | 3 | 3.59 GiB/s | 1.35 GiB/s – 5.82 GiB/s | 25.1% | 2.56 GiB/s | 4.24 GiB/s |  | unstable | 3.4 us | 5.3 us | 9.9 us |
| ext4 | `io/rand_write` | bs=4K direct T=1 | 3 | 290.36 MiB/s | 121.76 MiB/s – 458.96 MiB/s | 23.4% | 221.64 MiB/s | 357.34 MiB/s |  | unstable | 10.6 us | 25.7 us | 69.4 us |
| ext4 | `io/rand_write` | bs=4K direct T=4 | 3 | 403.39 MiB/s | 0 B/s – 1.15 GiB/s | 77.6% | 222.53 MiB/s | 764.92 MiB/s |  | unstable | 11.7 us | 28.9 us | 1.92 ms |
| ext4 | `io/rand_mix` | bs=4K buffered T=4 r/w=70/30 | 3 | 3.42 GiB/s | 0 B/s – 10.60 GiB/s | 84.5% | 88.43 MiB/s | 5.18 GiB/s |  | unstable | 743 ns | 65.3 us | 376.4 us |
| ext4 | `io/rand_mix` | bs=4K direct T=4 r/w=70/30 | 3 | 127.79 MiB/s | 0 B/s – 325.46 MiB/s | 62.3% | 36.40 MiB/s | 181.71 MiB/s |  | unstable | 65.8 us | 1.74 ms | 2.92 ms |
| ext4 | `io/rand_read_skew` | bs=4K buffered T=4 zipf 0.99 | 3 | 18.91 GiB/s | 16.26 GiB/s – 21.56 GiB/s | 5.6% | 17.71 GiB/s | 19.76 GiB/s |  | noisy | 366 ns | 1.2 us | 70.6 us |
| ext4 | `io/rand_read_skew` | bs=4K buffered T=4 hotspot 90/10 | 3 | 12.81 GiB/s | 9.91 GiB/s – 15.70 GiB/s | 9.1% | 12.11 GiB/s | 14.15 GiB/s |  | noisy | 450 ns | 4.4 us | 79.4 us |
| ext4 | `io/rand_read_skew` | bs=4K direct T=4 zipf 0.99 | 3 | 336.60 MiB/s | 0 B/s – 865.95 MiB/s | 63.3% | 99.16 MiB/s | 511.21 MiB/s |  | unstable | 38.4 us | 598.6 us | 1.00 ms |
| ext4 | `io/rand_read_skew` | bs=4K direct T=4 hotspot 90/10 | 3 | 209.47 MiB/s | 0 B/s – 620.20 MiB/s | 78.9% | 36.40 MiB/s | 365.80 MiB/s |  | unstable | 44.8 us | 662.8 us | 752.7 us |
| ext4 | `io/read_order` | bs=64K buffered forward | 3 | 1.32 GiB/s | 0 B/s – 3.73 GiB/s | 73.6% | 675.70 MiB/s | 2.43 GiB/s |  | unstable | 7.3 us | 911.6 us | 3.51 ms |
| ext4 | `io/read_order` | bs=64K buffered backward | 3 | 468.68 MiB/s | 297.14 MiB/s – 640.22 MiB/s | 14.7% | 396.50 MiB/s | 534.11 MiB/s |  | unstable | 121.1 us | 198.1 us | 3.06 ms |
| ext4 | `io/read_order` | bs=64K buffered stride-2 | 3 | 498.79 MiB/s | 452.07 MiB/s – 545.52 MiB/s | 3.8% | 480.99 MiB/s | 518.47 MiB/s |  | ok | 123.0 us | 173.1 us | 285.8 us |
| ext4 | `io/write_fsync_every` | 64M bs=64K fsync at end | 3 | 221.82 MiB/s | 174.25 MiB/s – 269.39 MiB/s | 8.6% | 202.69 MiB/s | 240.99 MiB/s |  | noisy | 15.4 us | 24.7 us | 41.0 us |
| ext4 | `io/write_fsync_every` | 64M bs=64K fsync every 16M | 3 | 210.89 MiB/s | 165.84 MiB/s – 255.94 MiB/s | 8.6% | 196.48 MiB/s | 231.25 MiB/s |  | noisy | 12.7 us | 29.0 us | 83.89 ms |
| ext4 | `io/write_fsync_every` | 64M bs=64K fsync every 1M | 3 | 77.97 MiB/s | 58.13 MiB/s – 97.81 MiB/s | 10.2% | 68.78 MiB/s | 83.21 MiB/s |  | unstable | 14.3 us | 15.38 ms | 24.12 ms |
| ext4 | `io/write_fsync_every` | 64M bs=64K fsync every 64K | 3 | 5.93 MiB/s | 962.90 KiB/s – 10.92 MiB/s | 33.9% | 3.62 MiB/s | 7.25 MiB/s |  | unstable | 8.31 ms | 95.42 ms | 452.98 ms |
| ext4 | `io/data_pattern` | bs=1M buffered incompressible | 3 | 465.17 MiB/s | 0 B/s – 1.51 GiB/s | 93.6% | 209.46 MiB/s | 967.93 MiB/s |  | unstable | 201.4 us | 999.4 us | 6.82 ms |
| ext4 | `io/data_pattern` | bs=1M buffered compressible 2:1 | 3 | 494.62 MiB/s | 0 B/s – 1.65 GiB/s | 97.6% | 213.64 MiB/s | 1.03 GiB/s |  | unstable | 168.5 us | 285.1 us | 327.7 us |
| ext4 | `io/data_pattern` | bs=1M buffered zeros | 3 | 495.36 MiB/s | 0 B/s – 1.69 GiB/s | 100.3% | 190.41 MiB/s | 1.04 GiB/s |  | unstable | 159.2 us | 308.6 us | 409.6 us |
| ext4 | `io/fragmented_read` | 64M bs=1M buffered contiguous | 3 | 1.51 GiB/s | 1.42 GiB/s – 1.60 GiB/s | 2.4% | 1.47 GiB/s | 1.53 GiB/s |  | ok | 670.9 us | 1.02 ms | 1.11 ms |
| ext4 | `io/fragmented_read` | 64M bs=1M buffered interleaved x4 | 3 | 1.74 GiB/s | 1.26 GiB/s – 2.22 GiB/s | 11.1% | 1.54 GiB/s | 1.92 GiB/s |  | unstable | 493.2 us | 1.08 ms | 1.11 ms |
| ext4 | `io/fragmented_read` | 64M bs=1M direct contiguous | 3 | 2.35 GiB/s | 2.07 GiB/s – 2.62 GiB/s | 4.7% | 2.22 GiB/s | 2.42 GiB/s |  | ok | 402.7 us | 557.1 us | 589.8 us |
| ext4 | `io/fragmented_read` | 64M bs=1M direct interleaved x4 | 3 | 2.10 GiB/s | 1.58 GiB/s – 2.62 GiB/s | 10.0% | 1.86 GiB/s | 2.26 GiB/s |  | noisy | 407.7 us | 950.3 us | 1.05 ms |
| ext4 | `io/mmap_read` | window=256M | 3 | 1.61 GiB/s | 712.85 MiB/s – 2.52 GiB/s | 22.8% | 1.39 GiB/s | 2.03 GiB/s |  | unstable | 522.2 us | 1.12 ms | 1.25 ms |

### latency

| Target | Benchmark | Params | n | Mean | 95% CI | CV | Min | Max | Trend | Stability | p50 | p99 | p99.9 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ext4 | `latency/sync_write` | 4K append+fsync | 3 | 115.1 ops/s | 105.3 ops/s – 125.0 ops/s | 3.5% | 112.0 ops/s | 119.6 ops/s |  | ok | 8.21 ms | 16.04 ms | 16.78 ms |
| ext4 | `latency/sync_write` | 4K append+fdatasync | 3 | 111.8 ops/s | 99.2 ops/s – 124.5 ops/s | 4.5% | 106.6 ops/s | 116.7 ops/s |  | ok | 8.38 ms | 14.99 ms | 17.83 ms |
| ext4 | `latency/sync_write` | 4K overwrite+fdatasync | 3 | 316.6 ops/s | 284.9 ops/s – 348.3 ops/s | 4.0% | 305.4 ops/s | 330.5 ops/s |  | ok | 3.02 ms | 5.96 ms | 8.91 ms |
| ext4 | `latency/sync_write` | 4K overwrite O_DSYNC | 3 | 307.6 ops/s | 269.1 ops/s – 346.0 ops/s | 5.0% | 292.4 ops/s | 323.4 ops/s |  | noisy | 3.12 ms | 5.19 ms | 9.44 ms |
| ext4 | `latency/sync_write` | 4K overwrite direct+O_DSYNC | 3 | 183.2 ops/s | 182.2 ops/s – 184.3 ops/s | 0.2% | 183.0 ops/s | 183.7 ops/s |  | stable | 5.35 ms | 9.96 ms | 17.83 ms |

### meta

| Target | Benchmark | Params | n | Mean | 95% CI | CV | Min | Max | Trend | Stability | p50 | p99 | p99.9 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ext4 | `meta/create` | N=2000 | 3 | 98.2k ops/s | 9.2k ops/s – 187.2k ops/s | 36.5% | 56.9k ops/s | 119.8k ops/s |  | unstable | 9.0 us | 24.7 us | 54.6 us |
| ext4 | `meta/stat` | N=2000 | 3 | 774.4k ops/s | 0 ops/s – 1.55M ops/s | 40.3% | 414.4k ops/s | 973.8k ops/s |  | unstable | 1.1 us | 2.7 us | 6.3 us |
| ext4 | `meta/open_close` | N=2000 | 3 | 557.7k ops/s | 0 ops/s – 1.20M ops/s | 46.4% | 259.6k ops/s | 725.3k ops/s |  | unstable | 1.4 us | 4.1 us | 7.4 us |
| ext4 | `meta/readdir` | N=2000 | 3 | 2.07M ops/s | 587.8k ops/s – 3.54M ops/s | 28.8% | 1.38M ops/s | 2.42M ops/s |  | unstable |  | | |
| ext4 | `meta/set_times` | N=2000 | 3 | 546.6k ops/s | 0 ops/s – 1.14M ops/s | 43.9% | 269.6k ops/s | 691.3k ops/s |  | unstable | 1.5 us | 4.2 us | 7.2 us |
| ext4 | `meta/rename` | N=2000 | 3 | 90.7k ops/s | 20.7k ops/s – 160.6k ops/s | 31.1% | 58.1k ops/s | 107.9k ops/s |  | unstable | 10.1 us | 21.3 us | 36.9 us |
| ext4 | `meta/rename_cross_dir` | N=2000 | 3 | 75.9k ops/s | 43.5k ops/s – 108.4k ops/s | 17.2% | 60.9k ops/s | 84.2k ops/s |  | unstable | 12.5 us | 26.0 us | 60.4 us |
| ext4 | `meta/delete` | N=2000 | 3 | 288.0k ops/s | 243.5k ops/s – 332.6k ops/s | 6.2% | 267.5k ops/s | 300.5k ops/s |  | noisy | 3.3 us | 5.3 us | 25.6 us |
| ext4 | `meta/create_write_4k` | N=2000 | 3 | 348.62 MiB/s | 168.36 MiB/s – 528.88 MiB/s | 20.8% | 264.83 MiB/s | 391.29 MiB/s |  | unstable | 10.3 us | 23.2 us | 53.2 us |
| ext4 | `meta/read_4k` | N=2000 warm | 3 | 1.44 GiB/s | 678.66 MiB/s – 2.21 GiB/s | 21.7% | 1.08 GiB/s | 1.64 GiB/s |  | unstable | 2.4 us | 4.5 us | 8.2 us |
| ext4 | `meta/create_write_4k_fsync` | N=2000 | 3 | 409.28 KiB/s | 375.10 KiB/s – 443.45 KiB/s | 3.4% | 393.82 KiB/s | 420.20 KiB/s |  | ok | 8.97 ms | 17.68 ms | 117.44 ms |
| ext4 | `meta/delete_4k` | N=2000 | 3 | 146.7k ops/s | 0 ops/s – 342.4k ops/s | 53.7% | 92.2k ops/s | 237.0k ops/s |  | unstable | 9.3 us | 14.1 us | 24.6 us |
| ext4 | `meta/mkdir` | N=2000 | 3 | 46.5k ops/s | 0 ops/s – 96.3k ops/s | 43.0% | 26.4k ops/s | 66.4k ops/s |  | unstable | 21.3 us | 38.8 us | 1.11 ms |
| ext4 | `meta/rmdir` | N=2000 | 3 | 134.1k ops/s | 0 ops/s – 273.5k ops/s | 41.9% | 69.4k ops/s | 169.3k ops/s |  | unstable | 6.2 us | 18.5 us | 23.6 us |
| ext4 | `meta/hardlink` | N=2000 | 3 | 91.9k ops/s | 18.0k ops/s – 165.7k ops/s | 32.4% | 57.6k ops/s | 109.3k ops/s |  | unstable | 10.0 us | 23.1 us | 84.7 us |
| ext4 | `meta/symlink` | N=2000 | 3 | 82.6k ops/s | 15.6k ops/s – 149.6k ops/s | 32.6% | 51.5k ops/s | 99.3k ops/s |  | unstable | 10.9 us | 25.9 us | 73.7 us |
| ext4 | `meta/parallel_create` | N=2000 T=4 same-dir | 3 | 68.3k ops/s | 52.1k ops/s – 84.4k ops/s | 9.5% | 62.1k ops/s | 75.0k ops/s |  | noisy | 53.4 us | 113.5 us | 3.15 ms |
| ext4 | `meta/parallel_create` | N=2000 T=4 dir-per-thread | 3 | 206.9k ops/s | 169.4k ops/s – 244.5k ops/s | 7.3% | 190.1k ops/s | 219.3k ops/s |  | noisy | 14.6 us | 30.7 us | 77.8 us |
| ext4 | `meta/tree_mkdirs` | dirs=1000 | 3 | 94.4k ops/s | 6.3k ops/s – 182.5k ops/s | 37.6% | 53.5k ops/s | 115.8k ops/s |  | unstable | 8.2 us | 32.8 us | 49.2 us |
| ext4 | `meta/tree_walk_stat` | entries=3110 | 3 | 356.4k ops/s | 0 ops/s – 718.9k ops/s | 40.9% | 188.0k ops/s | 444.1k ops/s |  | unstable |  | | |
| ext4 | `meta/file_size_sweep` | create+write 1K N=2000 | 3 | 80.15 MiB/s | 11.75 MiB/s – 148.56 MiB/s | 34.4% | 48.41 MiB/s | 97.66 MiB/s |  | unstable | 10.6 us | 29.7 us | 73.7 us |
| ext4 | `meta/file_size_sweep` | read 1K N=2000 | 3 | 357.24 MiB/s | 51.63 MiB/s – 662.84 MiB/s | 34.4% | 215.18 MiB/s | 428.70 MiB/s |  | unstable | 2.3 us | 5.2 us | 10.9 us |
| ext4 | `meta/file_size_sweep` | delete 1K N=2000 | 3 | 197.0k ops/s | 15.0k ops/s – 379.1k ops/s | 37.2% | 112.5k ops/s | 241.9k ops/s |  | unstable | 4.3 us | 11.3 us | 17.4 us |
| ext4 | `meta/file_size_sweep` | create+write 4K N=2000 | 3 | 309.00 MiB/s | 40.77 MiB/s – 577.24 MiB/s | 34.9% | 184.35 MiB/s | 373.64 MiB/s |  | unstable | 10.9 us | 29.8 us | 122.9 us |
| ext4 | `meta/file_size_sweep` | read 4K N=2000 | 3 | 1.33 GiB/s | 209.10 MiB/s – 2.45 GiB/s | 34.1% | 824.30 MiB/s | 1.61 GiB/s |  | unstable | 2.5 us | 5.5 us | 11.6 us |
| ext4 | `meta/file_size_sweep` | delete 4K N=2000 | 3 | 197.3k ops/s | 22.3k ops/s – 372.3k ops/s | 35.7% | 116.4k ops/s | 245.2k ops/s |  | unstable | 4.4 us | 10.8 us | 17.1 us |
| ext4 | `meta/file_size_sweep` | create+write 16K N=2000 | 3 | 1.04 GiB/s | 153.92 MiB/s – 1.92 GiB/s | 34.4% | 638.86 MiB/s | 1.24 GiB/s |  | unstable | 12.7 us | 33.0 us | 147.5 us |
| ext4 | `meta/file_size_sweep` | read 16K N=2000 | 3 | 3.86 GiB/s | 787.75 MiB/s – 6.95 GiB/s | 32.2% | 2.42 GiB/s | 4.64 GiB/s |  | unstable | 3.4 us | 7.1 us | 14.3 us |
| ext4 | `meta/file_size_sweep` | delete 16K N=2000 | 3 | 166.0k ops/s | 337.0 ops/s – 331.6k ops/s | 40.2% | 89.0k ops/s | 205.6k ops/s |  | unstable | 5.0 us | 13.3 us | 233.5 us |
| ext4 | `meta/file_size_sweep` | create+write 64K N=2000 | 3 | 2.65 GiB/s | 77.58 MiB/s – 5.22 GiB/s | 39.1% | 1.45 GiB/s | 3.27 GiB/s |  | unstable | 19.2 us | 46.5 us | 344.1 us |
| ext4 | `meta/file_size_sweep` | read 64K N=2000 | 3 | 8.46 GiB/s | 2.54 GiB/s – 14.37 GiB/s | 28.2% | 5.71 GiB/s | 9.99 GiB/s |  | unstable | 6.3 us | 12.7 us | 19.5 us |
| ext4 | `meta/file_size_sweep` | delete 64K N=2000 | 3 | 143.2k ops/s | 19.2k ops/s – 267.3k ops/s | 34.9% | 85.7k ops/s | 175.0k ops/s |  | unstable | 5.9 us | 14.8 us | 32.8 us |
| ext4 | `meta/file_size_sweep` | create+write 256K N=1024 | 3 | 4.91 GiB/s | 1.42 GiB/s – 8.41 GiB/s | 28.6% | 3.29 GiB/s | 5.73 GiB/s |  | unstable | 43.0 us | 85.5 us | 294.9 us |
| ext4 | `meta/file_size_sweep` | read 256K N=1024 | 3 | 12.28 GiB/s | 4.24 GiB/s – 20.33 GiB/s | 26.4% | 8.54 GiB/s | 14.15 GiB/s |  | unstable | 17.6 us | 32.4 us | 45.1 us |
| ext4 | `meta/file_size_sweep` | delete 256K N=1024 | 3 | 90.3k ops/s | 12.8k ops/s – 167.7k ops/s | 34.5% | 54.3k ops/s | 109.8k ops/s |  | unstable | 9.5 us | 24.4 us | 41.0 us |
| ext4 | `meta/dir_scaling` | create entries=100 | 3 | 72.9k ops/s | 0 ops/s – 162.3k ops/s | 49.4% | 46.1k ops/s | 113.8k ops/s |  | unstable | 15.9 us | 27.3 us | 73.7 us |
| ext4 | `meta/dir_scaling` | stat entries=100 | 3 | 765.8k ops/s | 0 ops/s – 1.74M ops/s | 51.0% | 536.8k ops/s | 1.22M ops/s |  | unstable | 1.7 us | 2.3 us | 6.7 us |
| ext4 | `meta/dir_scaling` | delete entries=100 | 3 | 192.6k ops/s | 0 ops/s – 413.0k ops/s | 46.1% | 105.2k ops/s | 282.6k ops/s |  | unstable | 4.6 us | 9.7 us | 43.0 us |
| ext4 | `meta/dir_scaling` | create entries=1000 | 3 | 80.2k ops/s | 0 ops/s – 169.6k ops/s | 44.9% | 38.6k ops/s | 101.2k ops/s |  | unstable | 10.4 us | 33.1 us | 102.4 us |
| ext4 | `meta/dir_scaling` | stat entries=1000 | 3 | 662.7k ops/s | 0 ops/s – 1.39M ops/s | 44.5% | 486.4k ops/s | 1.00M ops/s |  | unstable | 1.8 us | 2.5 us | 10.0 us |
| ext4 | `meta/dir_scaling` | delete entries=1000 | 3 | 198.6k ops/s | 23.1k ops/s – 374.1k ops/s | 35.6% | 117.0k ops/s | 241.4k ops/s |  | unstable | 4.3 us | 10.1 us | 19.5 us |
| ext4 | `meta/dir_scaling` | create entries=10000 | 3 | 91.6k ops/s | 30.1k ops/s – 153.1k ops/s | 27.0% | 63.8k ops/s | 111.4k ops/s |  | unstable | 10.0 us | 23.4 us | 38.9 us |
| ext4 | `meta/dir_scaling` | stat entries=10000 | 3 | 766.5k ops/s | 289.0k ops/s – 1.24M ops/s | 25.1% | 547.5k ops/s | 907.2k ops/s |  | unstable | 1.2 us | 2.5 us | 5.6 us |
| ext4 | `meta/dir_scaling` | delete entries=10000 | 3 | 151.6k ops/s | 64.6k ops/s – 238.7k ops/s | 23.1% | 111.8k ops/s | 177.4k ops/s |  | unstable | 6.1 us | 16.6 us | 26.6 us |
| ext4 | `meta/lookup` | stat existing N=2000 | 3 | 1.05M ops/s | 49.3k ops/s – 2.06M ops/s | 38.4% | 591.3k ops/s | 1.34M ops/s |  | unstable | 794 ns | 2.1 us | 2.9 us |
| ext4 | `meta/lookup` | stat missing N=2000 | 3 | 345.7k ops/s | 10.4k ops/s – 681.1k ops/s | 39.0% | 190.7k ops/s | 437.2k ops/s |  | unstable | 2.4 us | 6.5 us | 11.0 us |
| ext4 | `meta/lookup` | open missing N=2000 | 3 | 979.4k ops/s | 9.8k ops/s – 1.95M ops/s | 39.9% | 530.2k ops/s | 1.24M ops/s |  | unstable | 830 ns | 2.3 us | 4.5 us |
| ext4 | `meta/lookup` | stat depth 16 N=2000 | 3 | 620.3k ops/s | 0 ops/s – 1.37M ops/s | 48.5% | 273.8k ops/s | 812.4k ops/s |  | unstable | 1.3 us | 3.2 us | 5.9 us |
| ext4 | `meta/xattr_ops` | set 64B N=2000 | 3 | 501.9k ops/s | 80.0k ops/s – 923.8k ops/s | 33.8% | 306.0k ops/s | 606.9k ops/s |  | unstable | 1.7 us | 3.9 us | 7.2 us |
| ext4 | `meta/xattr_ops` | get 64B N=2000 | 3 | 527.2k ops/s | 47.8k ops/s – 1.01M ops/s | 36.6% | 304.7k ops/s | 649.1k ops/s |  | unstable | 1.6 us | 4.0 us | 6.5 us |
| ext4 | `meta/xattr_ops` | list 64B N=2000 | 3 | 600.9k ops/s | 25.9k ops/s – 1.18M ops/s | 38.5% | 335.7k ops/s | 762.5k ops/s |  | unstable | 1.4 us | 3.7 us | 6.1 us |
| ext4 | `meta/xattr_ops` | remove 64B N=2000 | 3 | 577.5k ops/s | 62.7k ops/s – 1.09M ops/s | 35.9% | 339.7k ops/s | 719.7k ops/s |  | unstable | 1.5 us | 3.6 us | 6.4 us |
| ext4 | `meta/locks` | 1 thread N=20000 | 3 | 2.01M ops/s | 0 ops/s – 4.06M ops/s | 41.3% | 1.05M ops/s | 2.55M ops/s |  | unstable | 398 ns | 957 ns | 1.1 us |
| ext4 | `meta/locks` | 4 threads disjoint N=20000 | 3 | 1.99M ops/s | 309.4k ops/s – 3.68M ops/s | 34.0% | 1.22M ops/s | 2.49M ops/s |  | unstable | 1.5 us | 2.3 us | 4.5 us |

### ops

| Target | Benchmark | Params | n | Mean | 95% CI | CV | Min | Max | Trend | Stability | p50 | p99 | p99.9 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ext4 | `ops/copy_file` | 256M read/write 1M | 3 | 213.92 MiB/s | 48.62 MiB/s – 379.22 MiB/s | 31.1% | 167.92 MiB/s | 290.22 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_file` | 256M read/write 64K | 3 | 211.48 MiB/s | 0 B/s – 512.23 MiB/s | 57.2% | 91.81 MiB/s | 333.90 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_file` | 256M kernel copy | 3 | 197.37 MiB/s | 0 B/s – 506.49 MiB/s | 63.0% | 85.21 MiB/s | 331.23 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_file` | 256M std::fs::copy_file | 3 | 223.04 MiB/s | 36.62 MiB/s – 409.47 MiB/s | 33.6% | 168.72 MiB/s | 308.67 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_file` | 256M mmap | 3 | 211.33 MiB/s | 0 B/s – 441.39 MiB/s | 43.8% | 136.55 MiB/s | 314.92 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_file` | 256M read/write 4M direct | 3 | 224.09 MiB/s | 5.41 MiB/s – 442.78 MiB/s | 39.3% | 150.37 MiB/s | 321.56 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_tree` | files=1000 37M std::fs::copy | 3 | 270.00 MiB/s | 0 B/s – 609.40 MiB/s | 50.6% | 188.93 MiB/s | 427.74 MiB/s |  | unstable |  | | |
| ext4 | `ops/copy_tree` | files=1000 37M kernel copy T=4 | 3 | 363.35 MiB/s | 0 B/s – 1020.23 MiB/s | 72.8% | 198.30 MiB/s | 668.34 MiB/s |  | unstable |  | | |
| ext4 | `ops/delete_tree` | files=1000 | 3 | 110.9k ops/s | 39.2k ops/s – 182.5k ops/s | 26.0% | 92.1k ops/s | 144.1k ops/s |  | unstable |  | | |
| ext4 | `ops/delete_large` | 256M unlink | 3 | 6.11 ms | 3.54 ms – 8.68 ms | 16.9% | 5.07 ms | 7.14 ms |  | unstable |  | | |
| ext4 | `ops/delete_large` | 256M truncate | 3 | 23.05 ms | 0 ns – 49.67 ms | 46.5% | 15.12 ms | 35.24 ms |  | unstable |  | | |
| ext4 | `ops/atomic_save` | 16K N=200 | 3 | 51.6 ops/s | 36.1 ops/s – 67.1 ops/s | 12.1% | 44.6 ops/s | 56.5 ops/s |  | unstable | 17.79 ms | 48.23 ms | 54.53 ms |
| ext4 | `ops/cross_device` | copy 256M -> tmpfs | 3 | 1009.01 MiB/s | 187.07 MiB/s – 1.79 GiB/s | 32.8% | 784.62 MiB/s | 1.36 GiB/s |  | unstable |  | | |
| ext4 | `ops/cross_device` | move 256M -> tmpfs | 3 | 874.33 MiB/s | 510.47 MiB/s – 1.21 GiB/s | 16.8% | 755.80 MiB/s | 1.01 GiB/s |  | unstable |  | | |
| ext4 | `ops/cross_device` | move tree files=1000 -> tmpfs | 3 | 1.55 GiB/s | 1.29 GiB/s – 1.81 GiB/s | 6.7% | 1.43 GiB/s | 1.62 GiB/s |  | noisy |  | | |
| ext4 | `ops/copy_sizes` | 4K N=2000 | 3 | 55.32 MiB/s | 50.39 MiB/s – 60.26 MiB/s | 3.6% | 53.31 MiB/s | 57.28 MiB/s |  | ok | 31.5 us | 217.1 us | 363.2 us |
| ext4 | `ops/copy_sizes` | 64K N=2000 | 3 | 242.32 MiB/s | 31.59 MiB/s – 453.05 MiB/s | 35.0% | 149.12 MiB/s | 315.04 MiB/s |  | unstable | 139.5 us | 398.9 us | 440.0 us |
| ext4 | `ops/copy_sizes` | 1M N=256 | 3 | 487.33 MiB/s | 0 B/s – 1.23 GiB/s | 63.5% | 130.76 MiB/s | 685.30 MiB/s |  | unstable | 723.1 us | 6.82 ms | 11.01 ms |
| ext4 | `ops/copy_sizes` | 16M N=16 | 3 | 552.68 MiB/s | 0 B/s – 1.43 GiB/s | 66.4% | 130.23 MiB/s | 790.74 MiB/s |  | unstable | 10.55 ms | 13.11 ms | 13.11 ms |
| ext4 | `ops/delete_sizes` | 4K N=2000 | 3 | 73.0k ops/s | 3.8k ops/s – 142.1k ops/s | 38.2% | 45.7k ops/s | 101.4k ops/s |  | unstable | 5.3 us | 7.9 us | 11.8 us |
| ext4 | `ops/delete_sizes` | 1M N=256 | 3 | 14.2k ops/s | 2.3k ops/s – 26.1k ops/s | 33.8% | 8.7k ops/s | 17.5k ops/s |  | unstable | 24.1 us | 40.4 us | 94.2 us |
| ext4 | `ops/delete_sizes` | 64M N=4 | 3 | 260.7 ops/s | 51.6 ops/s – 469.8 ops/s | 32.3% | 208.9 ops/s | 357.8 ops/s |  | unstable | 1.79 ms | 3.15 ms | 3.15 ms |

### scenario

| Target | Benchmark | Params | n | Mean | 95% CI | CV | Min | Max | Trend | Stability | p50 | p99 | p99.9 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| ext4 | `scenario/fileserver` | files=2000 T=4 op=create+write | 3 | 56.9k ops/s | 52.1k ops/s – 61.8k ops/s | 3.4% | 55.5k ops/s | 59.2k ops/s |  | ok | 23.1 us | 110.2 us | 173.3 us |
| ext4 | `scenario/fileserver` | files=2000 T=4 op=append 16K | 3 | 56.9k ops/s | 52.1k ops/s – 61.8k ops/s | 3.4% | 55.5k ops/s | 59.2k ops/s |  | ok | 7.2 us | 15.0 us | 52.3 us |
| ext4 | `scenario/fileserver` | files=2000 T=4 op=read whole | 3 | 56.9k ops/s | 52.1k ops/s – 61.8k ops/s | 3.4% | 55.5k ops/s | 59.2k ops/s |  | ok | 11.9 us | 58.2 us | 103.1 us |
| ext4 | `scenario/fileserver` | files=2000 T=4 op=delete | 3 | 56.9k ops/s | 52.1k ops/s – 61.8k ops/s | 3.4% | 55.5k ops/s | 59.2k ops/s |  | ok | 15.1 us | 42.0 us | 97.4 us |
| ext4 | `scenario/fileserver` | files=2000 T=4 op=stat | 3 | 56.9k ops/s | 52.1k ops/s – 61.8k ops/s | 3.4% | 55.5k ops/s | 59.2k ops/s |  | ok | 1.1 us | 2.2 us | 4.3 us |
| ext4 | `scenario/fileserver` | files=2000 T=4 all ops | 3 | 284.6k ops/s | 260.3k ops/s – 309.0k ops/s | 3.4% | 277.4k ops/s | 295.8k ops/s |  | ok | 9.7 us | 74.2 us | 131.9 us |
| ext4 | `scenario/webserver` | files=2000 T=4 op=read whole | 3 | 1.03M ops/s | 880.5k ops/s – 1.17M ops/s | 5.7% | 980.2k ops/s | 1.09M ops/s |  | noisy | 3.1 us | 7.5 us | 10.9 us |
| ext4 | `scenario/webserver` | files=2000 T=4 op=log append 16K | 3 | 102.6k ops/s | 88.1k ops/s – 117.1k ops/s | 5.7% | 98.0k ops/s | 109.2k ops/s |  | noisy | 3.3 us | 9.5 us | 80.5 us |
| ext4 | `scenario/webserver` | files=2000 T=4 all ops | 3 | 1.13M ops/s | 968.6k ops/s – 1.29M ops/s | 5.7% | 1.08M ops/s | 1.20M ops/s |  | noisy | 3.1 us | 7.8 us | 11.6 us |
| ext4 | `scenario/varmail` | files=2000 T=4 op=delete | 3 | 110.6 ops/s | 108.8 ops/s – 112.4 ops/s | 0.7% | 109.7 ops/s | 111.1 ops/s |  | stable | 41.5 us | 147.5 us | 3.28 ms |
| ext4 | `scenario/varmail` | files=2000 T=4 op=create+append+fsync | 3 | 110.6 ops/s | 108.8 ops/s – 112.4 ops/s | 0.7% | 109.7 ops/s | 111.1 ops/s |  | stable | 17.15 ms | 28.31 ms | 37.75 ms |
| ext4 | `scenario/varmail` | files=2000 T=4 op=append+fsync | 3 | 110.6 ops/s | 108.8 ops/s – 112.4 ops/s | 0.7% | 109.7 ops/s | 111.1 ops/s |  | stable | 17.20 ms | 27.12 ms | 28.31 ms |
| ext4 | `scenario/varmail` | files=2000 T=4 op=read whole | 3 | 110.6 ops/s | 108.8 ops/s – 112.4 ops/s | 0.7% | 109.7 ops/s | 111.1 ops/s |  | stable | 19.3 us | 42.3 us | 94.2 us |
| ext4 | `scenario/varmail` | files=2000 T=4 all ops | 3 | 442.3 ops/s | 435.0 ops/s – 449.6 ops/s | 0.7% | 438.9 ops/s | 444.2 ops/s |  | stable | 3.28 ms | 26.64 ms | 29.36 ms |
| ext4 | `scenario/oltp` | pages=256M T=3+1 direct op=page read 8K | 3 | 9.5k ops/s | 7.9k ops/s – 11.0k ops/s | 6.6% | 8.8k ops/s | 10.0k ops/s |  | noisy | 82.7 us | 3.32 ms | 8.28 ms |
| ext4 | `scenario/oltp` | pages=256M T=3+1 direct op=page write 8K | 3 | 4.0k ops/s | 3.5k ops/s – 4.6k ops/s | 5.8% | 3.8k ops/s | 4.3k ops/s |  | noisy | 14.8 us | 3.17 ms | 7.34 ms |
| ext4 | `scenario/oltp` | pages=256M T=3+1 direct op=wal commit 4K | 3 | 95.5 ops/s | 86.2 ops/s – 104.8 ops/s | 3.9% | 92.9 ops/s | 99.8 ops/s |  | ok | 8.84 ms | 19.92 ms | 27.26 ms |
| ext4 | `scenario/oltp` | pages=256M T=3+1 direct all ops | 3 | 13.6k ops/s | 11.5k ops/s – 15.7k ops/s | 6.3% | 12.7k ops/s | 14.4k ops/s |  | noisy | 75.9 us | 6.53 ms | 14.09 ms |
