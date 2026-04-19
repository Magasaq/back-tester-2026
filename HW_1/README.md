# HW1 — Backtester data-ingestion layer

C++20 implementation of the **Standard** and **Hard** tasks for the event-driven
backtester's data ingestion layer. Reads Databento MBO (L3) NDJSON, parses
each message into a `MarketDataEvent`, and feeds a `processMarketDataEvent`
consumer in strict chronological order.

## Layout

```
hw1/
├── CMakeLists.txt
├── README.md
├── scripts/
│   ├── build.sh              # Mac-friendly build (uses sysctl, not nproc)
│   └── gen_test_data.py      # synthetic Databento-like NDJSON for smoke tests
├── include/
│   ├── market_data_event.hpp # POD event struct (ts, oid, price, size, side, action)
│   ├── databento_parser.hpp  # zero-dep specialised parser for one NDJSON line
│   ├── process_event.hpp     # processMarketDataEvent hook + global counters
│   ├── bounded_queue.hpp     # thread-safe bounded queue w/ close() semantics
│   ├── file_producer.hpp     # one-thread-per-file reader + parser
│   ├── flat_merger.hpp       # strategy 1: single-level k-way merge (min-heap)
│   └── hierarchy_merger.hpp  # strategy 2: tree of 2-way merger threads
├── src/
│   ├── main_standard.cpp     # standard-task binary (1 file in → summary)
│   └── main_hard.cpp         # hard-task binary (folder → both strategies + bench)
└── data/                     # drop your NDJSON files here
```

## Build

```bash
cd hw1
bash scripts/build.sh          # produces build/hw1_standard and build/hw1_hard
```

The build script uses `sysctl -n hw.ncpu` on Mac. No `std::filesystem` is used
(AppleClang 17 has had issues with it in past projects) — file discovery uses
POSIX `dirent` + `stat`.

## Standard task

```bash
# One daily NDJSON file in, summary out
./build/hw1_standard data/2024-04-03_synthetic_10000.ndjson
```

Prints total messages, first/last timestamp, and the first and last 10
`MarketDataEvent` objects.

## Hard task

```bash
# Generate 20 synthetic files to smoke-test without real Databento data
python3 scripts/gen_test_data.py --files 20 --msgs 50000 --out data

# Run both strategies and compare
./build/hw1_hard data

# Run only one
./build/hw1_hard data --strategy flat
./build/hw1_hard data --strategy hierarchy

# Verbose (prints every event — kills throughput, debug only)
./build/hw1_hard data --strategy flat --verbose

# Cap the dispatch count (useful for quick tests on huge datasets)
./build/hw1_hard data --limit 1000000
```

Output includes per-strategy wall-clock time and throughput (msg/s), and a
hierarchy/flat ratio when both run.

## Design notes

### `MarketDataEvent`
POD, 40 bytes, trivially copyable so it moves through queues without heap
allocations. Price is `int64_t` in 1e-9 fixed-point (Databento convention).

### JSON parsing
`DatabentoParser::parse_line` is a specialised field-extractor, not a full
JSON parser. It handles both common Databento shapes (nested `hd` object vs.
flat fields) and both raw and string-quoted numbers. Roughly 10x faster than
nlohmann/json DOM parsing on this workload, and zero external dependencies.
For production we'd swap in simdjson.

### `BoundedQueue`
Mutex + condvar + `std::deque`. Chosen over a lock-free SPSC ring buffer for
clarity; with one producer per queue and one consumer, mutex contention is
low. `close()` makes both producer and consumer unwind cleanly.

### Flat merger (strategy 1)
Min-heap of `(timestamp, source-index)` over all N input queues. Every pop
is `O(log N)`, all work on one thread. Simple, cache-friendly, no inter-thread
hand-off. Expected to win for small N.

### Hierarchy merger (strategy 2)
Binary tree of 2-way merger threads, built recursively. Each internal node
owns a `BoundedQueue` and a worker thread that does a cheap 2-way merge on
its two children. The root's queue is consumed by the dispatcher.

- Spreads work across multiple cores.
- Each hop is a plain comparison, no heap.
- Cost: every event crosses `log2(N)` queues (mutex+condvar each), so for
  small N the hand-off overhead usually dominates.

The benchmark tells you which wins on your hardware.

### Producer threads
One per file. Read line, parse, push. Close the queue on EOF so the merger
above knows that source is drained.

## Testing without Databento files

`scripts/gen_test_data.py` emits N files, each internally sorted but with
heavily overlapping timestamp windows so the merger has real work to do.
The schema mirrors Databento's string-number convention for large ints.

```bash
python3 scripts/gen_test_data.py --files 20 --msgs 50000
./build/hw1_hard data
```

## Known limitations / next steps

- Only MBO (L3) messages are handled. MBP summaries would need a second
  parser path.
- The bounded queue is mutex-based. For pushing past ~10M msg/s per queue a
  lock-free SPSC ring buffer is the next easy win.
- `processMarketDataEvent` currently only counts + optionally prints. The
  LOB update will plug in here.
