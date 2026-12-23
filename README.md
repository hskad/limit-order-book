# Limit order book and matching engine

A single-instrument limit order book in C++20. It supports limit orders, market orders and cancels,
and matches by price-time priority.

- **Speed:** about 13 million operations per second on a laptop, with a median latency near 100 ns.
  Profiling led to two optimisations that raised throughput by 45%
  ([details](#optimisation)).
- **Testing:** unit tests, plus a randomised test that compares the engine with a brute-force book
  after each of 160,000 operations. Everything passes under AddressSanitizer and UBSan.
- **Scope:** single-threaded and in memory. There is no networking or persistence.

## Build and run

You need CMake 3.21+ and GCC or Clang with C++20 support. The first configure downloads GoogleTest.

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release

./build/release/orderbook_cli < examples/demo.txt
./build/release/orderbook_bench
```

Use the `sanitize` preset instead of `release` to build and test with AddressSanitizer and UBSan.

The command-line program reads one command per line. Prices are whole numbers of ticks.

```
LIMIT  <id> <BUY|SELL> <price> <quantity>
MARKET <id> <BUY|SELL> <quantity>
CANCEL <id>
PRINT
```

For example, a buy order that sweeps two price levels:

```
LIMIT 1 SELL 101 50        order 1 accepted, filled 0, resting 50
LIMIT 2 SELL 101 30        order 2 accepted, filled 0, resting 30
LIMIT 3 SELL 102 40        order 3 accepted, filled 0, resting 40
LIMIT 5 BUY 102 100        order 5 accepted, filled 100, resting 0
                             trade 50 @ 101 against order 1
                             trade 30 @ 101 against order 2
                             trade 20 @ 102 against order 3
```

## Behaviour

| Situation | What happens |
|---|---|
| Priority | Best price first, then the earliest order at that price |
| Trade price | The resting order's price |
| Partly filled resting order | Keeps its place in the queue |
| Unfilled part of a limit order | Rests at its limit price |
| Unfilled part of a market order | Cancelled, and reported in the result |
| Zero quantity | Rejected |
| Order ID that is already resting | Rejected |
| Cancel of an unknown, filled or cancelled order | Rejected |

An ID can be used again once its order has finished. Rejecting every ID ever seen would need memory
that grows forever.

Prices are 64-bit signed integers, because floating point cannot represent most decimal prices
exactly and real prices can be negative. Order quantities are 32-bit, and level totals are 64-bit so
that they do not overflow.

## Design

```
bids_: std::map, highest price first        asks_: std::map, lowest price first

  price 100 ──► PriceLevel { total, front, back }
                               │      │
                    ┌──────────┘      └──────────┐
                    ▼                            ▼
                 Order 7  ◄────►  Order 9  ◄──►  Order 12
                 (oldest)                        (newest)

orders_: std::unordered_map, order ID ──► Order (owns the orders drawn above)
```

- **Price levels** are in one `std::map` per side, sorted so that `begin()` is the best price. Empty
  levels are removed straight away.
- **Orders at one price** form a doubly linked list, oldest first. An order can be removed from any
  position in constant time.
- **The hash map** finds an order by ID. It owns the orders, and each order holds its own list links
  and a pointer to its price level. This is safe because `std::map` and `std::unordered_map` never
  move an element after inserting it.

### Time complexity

*L* is the number of price levels on one side and *F* is the number of resting orders traded against.
Hash map operations are O(1) on average, and O(number of orders) in the worst case.

| Operation | Average cost | Why |
|---|---|---|
| Add without trading | O(log L) | Finds or creates the level in the map |
| Match | O(F) | The best level and its oldest order are both found in O(1) |
| Limit order that trades, then rests | O(F + log L) | Both of the above |
| Cancel | O(1) | O(log L) if it empties the level, which must then leave the map |
| Best bid or ask | O(1) | First element of the map |

### Layout

| Path | Contents |
|---|---|
| `include/orderbook/`, `src/` | The engine, with no input or output code |
| `app/` | Command parser and command-line program |
| `tests/` | Unit tests, brute-force book and randomised test |
| `bench/` | Workload generator and benchmark |
| `scripts/compare.sh` | Benchmarks git revisions against each other |

## Testing

- **Unit tests** cover resting, matching, market orders, cancels, invalid input, numeric limits and
  the parser.
- **The randomised test** sends the same operations to the engine and to a book that keeps every order
  in one vector and scans all of it each time. It compares results, trades and full depth after every
  operation, and includes invalid operations. Eight scenarios vary the price range, order sizes and
  cancel rate.
- **Fault injection:** to check the tests themselves, I introduced 12 bugs one at a time, such as
  last-in-first-out matching and a missing list link. The unit tests and the randomised test each
  caught all 12.
- **CI** runs everything on GCC and Clang, in Release and with sanitizers, with warnings as errors.

## Benchmark

| | |
|---|---|
| CPU | Intel Core i5-1340P (laptop), Ubuntu 24.04 on WSL2 |
| Compiler | GCC 13.3.0, `-O3 -DNDEBUG` |
| Operations | 2,000,000 per trial: 53% limit, 5% market, 42% cancel |
| Book size | 50,000 resting orders at the start, 49,754 at the end on 967 price levels |
| Random seed | 42 |

The workload is generated before timing starts. Throughput and latency are measured in separate
trials, because reading the clock around every operation slows the program down.

Latency in nanoseconds, over 10 trials, including about 16 ns of clock overhead:

| Operation | p50 | p99 | p99.9 |
|---|---:|---:|---:|
| All | 102 | 324 | 603 |
| Limit | 103 | 295 | 541 |
| Market | 98 | 407 | 711 |
| Cancel | 102 | 349 | 645 |

### Optimisation

The first version used `std::map`, a `std::list` of orders per level, and a `std::unordered_map` from
ID to list position. Each step below is a git tag.

| Version | Throughput (M ops/s) | p50 | p99 | Cancel p50 | Cancel p99 |
|---|---:|---:|---:|---:|---:|
| `v1-baseline` | 9.23 | 137 | 429 | 174 | 497 |
| `v2-level-pointer` | 11.23 | 114 | 391 | 120 | 435 |
| `v3-order-in-node` | 13.38 | 105 | 360 | 105 | 391 |

1. **Level pointer.** `perf` showed about 40% of engine time in `std::map` lookups. Every cancel did
   one, to find its price level. Storing a pointer to the level removes that lookup unless the cancel
   empties the level.
2. **Order in the hash map node.** Each resting order needed two allocations, one for the list and one
   for the hash map, and a cancel had to visit both. Storing the order in the hash map node, with its
   own list links, leaves one allocation and one place to visit.

I also tried three changes and did not keep them:

- A **flat hash table** with open addressing made cancels faster but adds slower, and overall
  throughput was lower than with the level pointer alone. One likely reason is that it scrambles order
  IDs, while GCC's `std::hash` keeps consecutive IDs close together in memory.
- **Sorted vectors** instead of `std::map` gained about 8% on top of the level pointer, but adding a
  new level becomes O(L) in the worst case.
- A **`std::pmr` pool allocator** roughly halved throughput.

To reproduce the table:

```sh
scripts/compare.sh v1-baseline v2-level-pointer v3-order-in-node
```

The script alternates between builds and reports medians, because the clock speed of a laptop drifts.
Absolute numbers still vary: the final version's median was between 13.4 and 15.0 M ops/s across
runs. The order of the three versions was the same each time.

### Limits of these numbers

- WSL2 is a virtual machine on a CPU with fast and slow cores, so the tail latencies include noise from
  the system. It also has no hardware performance counters, so I could not measure cache misses.
- The workload is synthetic. For example, cancels pick a random resting order, while in real markets
  most cancels hit recent orders.
- Latency covers the call into the engine only, with no parsing or networking.

## Possible next steps

- Replace `std::map` with an array indexed by tick, for instruments with a bounded price range. Map
  lookups are still about 30% of engine time.
- Replay real order book data instead of a synthetic workload.
- Add order types such as immediate-or-cancel, fill-or-kill and post-only.
