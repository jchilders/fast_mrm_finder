# mrm — find the most-recently-modified file in a directory tree

Several implementations of the same one-shot query, from a one-liner to
batched-stat native walkers, plus the benchmark data that says which one to
actually use. "Most recently modified" = by **mtime**; assumes time
collisions are unlikely (true for a normal source tree).

## TL;DR — what to use

| situation | use |
|---|---|
| macOS, any cache state | `mrm-bulk` (getattrlistbulk) |
| Linux, interactive, warm cache | `mrm.sh` or the serial `mrm` binary |
| Linux, cold cache / huge tree / network or FUSE storage | `mrm-uring` |
| You want `.gitignore` honored automatically | `mrm.sh` with `fd` installed |

The single biggest win is **not traversing junk** (`.git`, `node_modules`,
build dirs). Everything else is a constant factor on top of that.

## Files

- `mrm.sh`      — shell function, portable across GNU and BSD/macOS
                  userlands. Uses `fd` (parallel, `.gitignore`-aware) if
                  present, else `find -prune`; detects GNU vs BSD `stat`.
- `mrm.c`       — serial C: prune-walk, `d_type` to skip stat-ing dirs,
                  `lstat` only regular files, raw-integer mtime max,
                  one process, no text marshalling. Builds on Linux + macOS.
- `mrm_bulk.c`  — macOS only. Enumeration and mtime retrieval in the same
                  syscall via `getattrlistbulk(2)`: each call returns
                  (name, type, mtime) for a whole batch of entries, so there
                  is no per-file stat at all — syscalls drop from O(files)
                  to O(dirs).
- `mrm_uring.c` — Linux only. Same walk as `mrm.c`, but per-file stats go
                  through io_uring (`IORING_OP_STATX`, mask = MTIME) at queue
                  depth 256 so their latency overlaps. Needs `liburing-dev`.
- `Makefile`    — `make` (serial; + bulk on macOS), `make uring` (Linux),
                  `make install`.
- `bench/`      — fixture generators used for the numbers below.

## Build

```sh
make            # ./mrm everywhere; also ./mrm-bulk on macOS (no deps)
make uring      # ./mrm-uring (Linux, needs liburing-dev)
make install    # -> $PREFIX/bin (default ~/.local/bin)
```

## Usage

```sh
./mrm [DIR]            # default DIR = .
./mrm-bulk [DIR]       # macOS
./mrm-uring [DIR]      # Linux

# shell function:
source mrm.sh
mrm ~/code/myproject
```

## Benchmark results

### macOS (APFS, Apple silicon, macOS 26.5; 27k files, warm cache)

Fixture: `bench/gen_tree_scattered.sh` — 8k real source files scattered
among 14k `node_modules`/`.git` junk files.

| approach | time (min of 15) | note |
|---|---:|---|
| `mrm.sh`, fd branch | 102 ms | fork + fd + xargs + stat + awk |
| `mrm.sh`, find fallback | 59 ms | BSD find -prune, batch BSD stat |
| serial C (`mrm`) | 20 ms | one lstat per file |
| **`mrm-bulk`** | **8 ms** | no per-file syscall at all |

Unlike io_uring on Linux (below), `getattrlistbulk` wins **even warm**,
because it doesn't merely overlap the stat latency — it removes the
syscalls. Cold-cache prep on macOS: `sudo purge`.

### Linux (ext4 / NVMe, kernel 6.18, hyperfine)

Traversal & marshalling, 19.8k files, 801 real source, warm:

| approach | time | note |
|---|---:|---:|
| zsh `**/*(.om[1])`, no prune | 70 ms | walks + sorts all 20k |
| `find` no prune `\| sort \| head` | 75 ms | walks all 20k |
| `find -prune \| sort \| head` | 7.2 ms | skip junk |
| `find -prune \| awk` (single-pass) | 6.8 ms | + no full sort |
| **serial C** (prune, raw mtime, 1 proc) | **2.5 ms** | + no fork/pipe/text |

Pruning alone is ~12×. The native binary adds ~3× over `find|awk` by dropping
the fork + the text round-trip (find formats every mtime to decimal, awk
re-parses it; C keeps it as two ints). `strace` of the C run: ~92% of time is
in `statx`/`getdents`/`openat` — the kernel — so userspace language choice
(C vs asm) is irrelevant; the syscalls are the floor.

io_uring crossover, 8001 scattered source files:

| regime | serial C | io_uring statx (QD=256) | winner |
|---|---:|---:|---|
| warm cache | **16 ms** | 25 ms | serial, 1.56× |
| cold cache | 65 ms | **41 ms** | io_uring, 1.58× |

io_uring **loses warm** (ring overhead with no latency to hide) and **wins
cold** (up to 256 inode reads in flight, hiding disk wait). The tell: cold,
io_uring burns *more* system time yet less wall-clock — overlapped I/O.
On local NVMe the cold win is ~1.5×; on genuinely high-latency storage
(network/FUSE), where each stat is a round-trip, the same code scales much
further. Note io_uring has no `getdents` op, so directory *enumeration* stays
serial — only the stats overlap.

## Notes / limits

- mtime lives in the inode, not the directory entry, so on Linux finding the
  newest file requires one `stat` per relevant file — irreducible for a
  one-shot. (macOS sidesteps this with `getattrlistbulk`.) For repeated
  queries, maintain an index instead (`fsevents` / `inotify` / `watchman`).
- The prune list in the C sources is a `static const char *` array near the
  top — edit to taste. `mrm.sh` with `fd` instead inherits your `.gitignore`.
- Reproduce the numbers: `bench/gen_tree_scattered.sh /tmp/proj` then time
  `./mrm`, `./mrm-bulk` / `./mrm-uring` against it (cold cache: macOS
  `sudo purge`, Linux `sync; echo 3 | sudo tee /proc/sys/vm/drop_caches`).
