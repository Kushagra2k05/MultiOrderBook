# MultiOrderBook

A C++20 limit order book and matching engine for a single instrument, with price-time priority.

## Build and run

Needs CMake 3.20+ and a C++20 compiler. GoogleTest is downloaded on first configure.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/orderbook_demo
```

## Web demo

`docs/index.html` is a UI for the engine, compiled to WebAssembly. Open the file in a browser, or serve it with GitHub Pages (Settings, Pages, deploy from branch `main`, folder `/docs`).

After changing the C++ code, rebuild it with `./web/build.sh` (needs Emscripten).

The demo is single-threaded, so it has no Good-For-Day expiry.

## Order types

| Type | Behaviour |
|---|---|
| Good-Till-Cancel | Rests until filled or cancelled |
| Good-For-Day | Rests until filled, cancelled, or 16:00 local time |
| Fill-And-Kill | Fills what it can immediately; the rest is discarded |
| Fill-Or-Kill | Fills completely and immediately, or not at all |
| Market | Takes available liquidity at any price; the rest is discarded |

## Matching rules

- Best price first, then first-in first-out within a price.
- Trades execute at the resting order's price.
- Modifying an order loses its time priority.
- Orders with non-positive price or quantity, or a duplicate open ID, are ignored.

## Design

| Structure | Purpose |
|---|---|
| `std::map<Price, std::list<OrderPointer>>` per side | Sorted price levels, FIFO within each |
| `std::unordered_map<OrderId, OrderEntry>` | Finds an order and its position in the list |

Finding a price level is O(log L) for L levels. Cancelling is average O(1) to locate and unlink the order, plus O(log L) to find its level.

One mutex guards the book. A background thread expires Good-For-Day orders.

## Known limits

- Single instrument, no persistence, no network interface.
- One lock for the whole book, so operations do not run in parallel.
- Depth queries walk every resting order.
- No benchmarks yet.
- Rejected orders return an empty trade list, with no reason given.
