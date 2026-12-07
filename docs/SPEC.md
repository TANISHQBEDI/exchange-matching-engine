# Exchange Matching Engine: Technical Specification

| | |
|---|---|
| **Status** | Draft v1.0 |
| **Language** | C++20 (C++17 minimum) |
| **Build** | CMake ≥ 3.20 |
| **Timeline** | 8 weeks (6 weeks core engine + 2 weeks server and distribution) |
| **Scope** | In-memory, deterministic limit order book and matching engine, usable as a C++ library, a CLI, or a web service with a browser UI |

---

## Table of Contents

1. [Overview](#1-overview)
2. [Domain Primer](#2-domain-primer)
3. [Goals and Non-Goals](#3-goals-and-non-goals)
4. [Users and Operating Modes](#4-users-and-operating-modes)
5. [Functional Requirements](#5-functional-requirements)
6. [Input Specification](#6-input-specification)
7. [Output Specification](#7-output-specification)
8. [Event Ordering and Determinism](#8-event-ordering-and-determinism)
9. [Correctness Invariants](#9-correctness-invariants)
10. [Performance Requirements](#10-performance-requirements)
11. [Architecture](#11-architecture)
12. [Engineering Standards](#12-engineering-standards)
13. [Testing Strategy](#13-testing-strategy)
14. [Roadmap](#14-roadmap)
15. [Acceptance Criteria](#15-acceptance-criteria)
16. [Future Work](#16-future-work)
17. [Glossary](#17-glossary)

---

## 1. Overview

A **matching engine** is the core of every stock exchange. It takes in buy and sell orders, keeps the ones that cannot trade yet in an **order book** sorted by price and arrival time, and turns compatible buy and sell orders into **trades**.

This project builds a matching engine from scratch in modern C++. It starts with a single instrument and grows to several. The engine has to meet two bars:

1. **Correct to the last share.** Every order and every share is accounted for, every time.
2. **Fast and predictable.** It handles more than a million operations per second on one core, with microsecond latency and no random slow spikes (*jitter*). Trading firms compete on speed, so a slow or jittery engine counts as broken.

> **Design scenario:** a market-making bot sends 50,000 limit orders per second, cancels most of them, and expects every fill report within microseconds.

---

## 2. Domain Primer

This section explains the minimum of market structure you need to read the rest of the spec.

### 2.1 Orders

An **order** is an instruction to buy or sell a quantity of an instrument (for example the stock `ACME`).

| Order type | Meaning |
|---|---|
| **Limit** | "Buy 100 shares at **no more than** $50.00" (or sell at **no less than**). If it can't trade now, it waits on the book. |
| **Market** | "Buy 100 shares **at whatever price is available now**." It never waits on the book. |
| **Cancel** | "Remove my resting order #123." |
| **Modify** | "Change the price and/or quantity of my resting order #123." |

**Time in force (TIF)** controls how long an order stays alive:

| TIF | Meaning |
|---|---|
| **GTC** (Good Till Cancelled) | Whatever can't trade now rests on the book until it is filled or cancelled. |
| **IOC** (Immediate Or Cancel) | Fill as much as possible right now. Cancel the rest. |
| **FOK** (Fill Or Kill) | Fill the *entire* quantity right now, or do nothing at all. |

### 2.2 The order book

The book has two sides:

- **Bids:** resting buy orders, best (highest) price first.
- **Asks** (offers): resting sell orders, best (lowest) price first.

The **best bid** and **best ask** together are the **top of book**, also called the **BBO** (best bid and offer). The gap between them is the **spread**.

```
           ASKS (sellers)
   price    qty   orders (oldest → newest)
  101.00    300   #7(300)
  100.50    300   #3(200)  #5(100)      ← best ask
  ─────────────────────────────────  spread = 0.50
  100.00    500   #2(500)              ← best bid
   99.50    400   #4(400)
           BIDS (buyers)
```

### 2.3 Price-time priority

An incoming order that can trade is the **aggressor** (or *taker*). It matches against resting orders (*makers*) in this order:

1. **Best price first.** A buyer takes the cheapest ask first.
2. **Then earliest arrival.** At the same price, the order that arrived first fills first (FIFO).

**A trade always executes at the resting order's price.** For example, if a buyer is willing to pay 101.00 and the best ask is 100.50, the trade happens at 100.50. The aggressor gets the price improvement.

### 2.4 Worked example

Start from the book in §2.2. A new order arrives: **BUY 250 @ 100.50, GTC, order #9**.

1. Best ask is 100.50, which is ≤ 100.50, so the orders can match.
2. Order #3 arrived first at 100.50. **Trade 200 @ 100.50**. #3 is fully filled and leaves the book. #9 still needs 50.
3. Next in line is #5. **Trade 50 @ 100.50**. #5 has 50 left and keeps its place in the queue. #9 is fully filled.
4. New top of book: best bid 100.00 × 500, best ask 100.50 × 50.

One incoming order produced two trades: a **partial fill** of #5 and a **full fill** of #3. §8.3 shows the exact output records for this example.

---

## 3. Goals and Non-Goals

### Goals

- Correct price-time-priority matching for limit and market orders with GTC, IOC and FOK.
- Cancel and modify operations with well-defined priority rules.
- Strict input validation, where every rejection has a machine-readable reason.
- Deterministic output: the same input produces byte-identical output, every run.
- Execution reports, a trade log and a top-of-book market-data feed.
- At least 1M ops/s on one core, p99 < 10 µs, and no heap allocation on the hot path.
- Clean under AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer.
- **Usable by non-programmers:** someone with no C++ toolchain can run the engine, feed it orders and get results into Excel, Power BI or a browser in minutes (§4.3).
- Built to production engineering standards (§12): layered architecture, automated quality gates, reproducible builds and versioned releases.

### Non-Goals (MVP)

| Out of scope | Why |
|---|---|
| FIX protocol, binary low-latency network protocols | The MVP network interface is HTTP/WebSocket for accessibility. See [Future Work](#16-future-work). |
| Authentication, multi-tenant access control | Server mode is meant for local or trusted-network use. |
| Persistence, crash recovery | Replay from the input file gives the same state anyway. |
| Opening/closing auctions | They need a different matching algorithm (uncrossing). |
| Stop, iceberg and pegged orders | These are extensions that build on the core. |
| Self-trade prevention | Planned extension. In the MVP a client *can* trade with itself. |
| Pre-trade risk checks, clearing, settlement | These happen outside a matching engine. |

---

## 4. Users and Operating Modes

### 4.1 Users

| User | What they need |
|---|---|
| **Traders / trading bots** | A reply for every order (`ACCEPTED`, `FILLED`, `CANCELLED`, and so on) within microseconds. |
| **Market-data consumers** (dashboards, algorithms) | A live feed of the best prices and every trade. |
| **Operators** | The ability to replay a full day's orders and get exactly the same trades every time. |
| **Analysts / non-programmers** (for example a business student building a dashboard) | A way to run it without compiling anything or using a terminal, with results in formats Excel, Power BI and Tableau open directly. |

### 4.2 Operating modes

The project ships as a **C++ library** (`libmatching_engine`) plus programs that use it. The library does no I/O itself: messages go in, events come out. Each mode below is just a different adapter around the same core.

| Mode | Program | Audience |
|---|---|---|
| Replay | `matching_engine_replay` | Operators, CI, power users |
| Benchmark | `matching_engine_bench` | Performance engineering |
| Server | `matching_engine_server` | Anyone: browser UI, dashboards, scripts in any language |
| Library | `#include <matching_engine/engine.hpp>` | C++ developers embedding the engine |

**Replay mode** reads an order file, processes every message in order and writes the outputs:

```bash
./build/release/apps/matching_engine_replay \
    --config  config/instruments.csv \
    --input   data/orders.csv \
    --output  out/
# writes out/executions.csv, out/trades.csv, out/market_data.csv
```

**Benchmark mode** generates or loads a workload and reports throughput and latency percentiles:

```bash
./build/release/apps/matching_engine_bench --config config/instruments.csv \
    --scenario market_maker --messages 10000000 --report bench/report.json
```

**Server mode** starts an HTTP/WebSocket service with a built-in browser UI:

```bash
docker run -p 8080:8080 ghcr.io/<owner>/exchange-matching-engine:latest
# then open http://localhost:8080
```

From the browser a user can:
- upload an orders CSV and download the three result files (or a `.zip`),
- submit orders by hand through a form,
- watch the live top of book and the trade tape update in real time.

Dashboards and scripts in any language (Python, R, JavaScript, Power BI web connectors) use the same API (§7.5).

### 4.3 Distribution: zero-install access

Nobody should need a compiler to use this project. Every tagged release publishes:

| Artifact | For |
|---|---|
| **Docker image** on GitHub Container Registry | The one-command path above. Works the same on Windows, macOS and Linux. |
| **Prebuilt binaries** (Linux x86-64, macOS arm64, Windows x86-64) attached to the GitHub Release | Users without Docker. Unzip and run `matching_engine_server`, then open the browser. |
| **Sample data** (`examples/`) | A ready-made orders file and config, so a first run works with no preparation. |

The README has a **Quick Start for non-developers**: three steps, with screenshots, from download to the first results in a spreadsheet.

### 4.4 Determinism in server mode

The engine still never reads the clock. The **gateway** stamps each incoming request with its arrival time, which turns it into an ordinary input message. Every message the gateway passes to the engine is appended to a **journal file** in the CSV input format. Replaying the journal with `matching_engine_replay` reproduces the session's output byte for byte.

---

## 5. Functional Requirements

Requirement IDs (`FR-x`) are referenced from tests and the acceptance checklist.

### 5.1 Order handling

| ID | Requirement |
|---|---|
| FR-1 | Support message types `LIMIT`, `MARKET`, `CANCEL`, `MODIFY`. |
| FR-2 | Match by price-time priority (§2.3). Trades execute at the resting order's price. |
| FR-3 | One aggressor may match against any number of resting orders and price levels (partial fills). |
| FR-4 | **GTC** limit orders rest any unfilled remainder on the book. |
| FR-5 | **IOC** orders fill what they can. The remainder is cancelled with reason `IOC_REMAINDER`. |
| FR-6 | **FOK** orders check *before matching* whether the full quantity can be filled within the limit price. If yes, they match. If no, they are cancelled with reason `FOK_UNFILLABLE` and **no trades occur and the book is unchanged**. |
| FR-7 | **Market** orders take any available price. TIF must be `IOC` or `FOK`. `GTC` is rejected (`INVALID_TIF`), because a market order cannot rest. An unfilled remainder of an IOC market order is cancelled with reason `NO_LIQUIDITY`. |
| FR-8 | **Cancel** removes a live resting order. The order must exist and belong to the same `client_id`. |
| FR-9 | **Modify** changes a resting order's price and/or open quantity (see §5.2). |
| FR-10 | Support several instruments. Each has an independent book. Order IDs are unique across all instruments. |

### 5.2 Modify semantics

A `MODIFY` carries the **new price** and the **new open (remaining) quantity**. Both fields are required, so the client repeats the current value if it wants to leave one unchanged.

| Change | Effect on priority |
|---|---|
| Same price, quantity **decreased** | Updated in place. **Keeps** its time priority. |
| Same price, same quantity | No-op. Keeps priority. Still produces a `MODIFIED` report. |
| Quantity **increased** | **Loses** priority. Moves to the back of the queue at its price. |
| Price **changed** | **Loses** priority. Removed and re-entered at the new price. If the new price crosses the spread, it matches immediately as an aggressor, and any remainder rests (GTC). |

A modify to quantity 0 is rejected (`INVALID_QUANTITY`). Clients must use `CANCEL` instead.

> **Why decreasing keeps priority:** otherwise a trader could use small quantity tweaks to jump the queue. Industry convention: reducing risk is free, adding risk costs your place in line.

### 5.3 Validation

Every message is validated before it touches the book. A failure produces a single `REJECTED` execution report with a reason and has **no other effect**.

| Reason code | Condition |
|---|---|
| `MALFORMED` | The line or record cannot be parsed (wrong field count, non-numeric value, unknown enum). |
| `UNKNOWN_SYMBOL` | The symbol is not in the config. |
| `DUPLICATE_ORDER_ID` | A `LIMIT`/`MARKET` reuses an `order_id` already seen in this session. |
| `UNKNOWN_ORDER` | A `CANCEL`/`MODIFY` targets an id that is not live (never existed, already filled, or already cancelled). |
| `NOT_OWNER` | A `CANCEL`/`MODIFY` comes from a different `client_id` than the original order. |
| `INVALID_QUANTITY` | The quantity is ≤ 0. |
| `QTY_NOT_ON_LOT` | The quantity is not a multiple of the instrument's lot size. |
| `INVALID_PRICE` | A limit price ≤ 0, or a price given on a `MARKET` order. |
| `PRICE_NOT_ON_TICK` | The price is not a multiple of the tick size. |
| `PRICE_OUT_OF_BAND` | The price is outside the instrument's `[min_price, max_price]`. |
| `INVALID_TIF` | `MARKET` + `GTC`. |
| `TIMESTAMP_REGRESSION` | The timestamp is earlier than the previous **accepted** message's timestamp. Equal timestamps are allowed. |

**Validation order is fixed** and matches the table, top to bottom. The first failing check is the reported reason. Fixing the order keeps output deterministic when several checks fail at once.

Precise rules that follow from the table:

- **A missing required field is `MALFORMED`**, for example a `LIMIT` or `MODIFY` without a price. Fields that a message type does not use (§6.3) are ignored, whatever they contain.
- **A rejection has no other effect.** A rejected `LIMIT`/`MARKET` does not use up its `order_id`, and a rejected message does not move the clock that `TIMESTAMP_REGRESSION` compares against.
- **An `order_id` is used for the whole session** once a new order with that id is accepted, even after the order has filled or been cancelled.
- **A `CANCEL`/`MODIFY` must name the order's own symbol.** An id that is live on a different instrument is `UNKNOWN_ORDER`.

### 5.4 Outputs

| ID | Requirement |
|---|---|
| FR-11 | Every message produces at least one execution report (§7.1). |
| FR-12 | Every trade produces a trade record (§7.2) and a market-data `TRADE` update (§7.3). |
| FR-13 | After each message, a market-data `BBO` update is published for every instrument whose best bid/ask price or size changed. |

---

## 6. Input Specification

### 6.1 Numeric representation

**Prices are fixed-point integers. Floating point is never used for prices.** `0.1 + 0.2 != 0.3` in binary floating point, and an exchange cannot afford that.

- Internal type: `int64_t` in units of **1/10,000** (4 implied decimals). `100.25` is stored as `1002500`.
- Text inputs are parsed as decimal strings **directly into integers** (no `std::stod`). More than 4 decimal places → `MALFORMED`.
- Quantities: `int64_t` whole units (signed, so that negative input can be detected and rejected).
- Timestamps: `uint64_t` nanoseconds. The engine treats them as opaque and only copies them to outputs.

### 6.2 Instrument config: `config/instruments.csv`

```csv
symbol,tick_size,lot_size,min_price,max_price
ACME,0.01,1,0.01,10000.00
GLOBX,0.05,100,0.05,5000.00
```

| Field | Meaning |
|---|---|
| `symbol` | Instrument identifier, at most 8 ASCII characters. |
| `tick_size` | Smallest allowed price increment. |
| `lot_size` | Quantities must be multiples of this. |
| `min_price`, `max_price` | Price band. Orders outside it are rejected. A bounded band also lets the book use fixed-size arrays (see §11.3). |

The config is loaded once at startup. An invalid config is a fatal startup error (non-zero exit code), not a rejection.

### 6.3 Order file: CSV

One message per line, with a header row. Fields that don't apply are left empty.

```csv
timestamp,type,order_id,symbol,side,price,quantity,time_in_force,client_id
1000,LIMIT,1,ACME,BUY,100.00,500,GTC,11
1005,LIMIT,2,ACME,SELL,100.50,200,GTC,17
1010,MARKET,3,ACME,BUY,,150,IOC,42
1015,MODIFY,2,ACME,,100.40,50,,17
1020,CANCEL,1,ACME,,,,,11
```

| Field | `LIMIT` | `MARKET` | `CANCEL` | `MODIFY` |
|---|---|---|---|---|
| `timestamp` | required | required | required | required |
| `order_id` | new id | new id | target id | target id |
| `symbol` | required | required | required | required |
| `side` | `BUY`/`SELL` | `BUY`/`SELL` | empty | empty |
| `price` | required | **must be empty** | empty | new price |
| `quantity` | required | required | empty | new open qty |
| `time_in_force` | `GTC`/`IOC`/`FOK` | `IOC`/`FOK` | empty | empty |
| `client_id` | required | required | must match owner | must match owner |

**Decoding rules.** Each line is decoded on its own. A line is `MALFORMED` if it has a number of fields other than 9; if a required field is missing or does not parse (integers are plain decimal digits, with no sign, spaces or exponent, except that `quantity` may be negative); or if a field the table marks as empty is not. A malformed line is rejected and reading continues with the next line. The file itself is fatal only if its header row is missing or different. Blank lines are skipped, and a `\r\n` line ending reads the same as `\n`.

Content checks stay with the validator, so every input format gets the same reason codes. An unknown symbol is `UNKNOWN_SYMBOL` (the output still shows the symbol as sent). A non-positive quantity is `INVALID_QUANTITY`. A price on a market order is `INVALID_PRICE`. `GTC` on a market order is `INVALID_TIF`.

### 6.4 Order file: binary

CSV parsing is too slow for the throughput target, so benchmarks and large replays use a fixed-size binary record. The format is little-endian and has no header. Each record is **48 bytes**:

| Offset | Size | Type | Field |
|---:|---:|---|---|
| 0 | 8 | `uint64` | `timestamp` (ns) |
| 8 | 8 | `uint64` | `order_id` |
| 16 | 8 | `uint64` | `client_id` |
| 24 | 8 | `int64` | `price` (1/10,000 units; 0 if not applicable) |
| 32 | 8 | `int64` | `quantity` |
| 40 | 2 | `uint16` | `instrument_id` (row index in the config, 0-based) |
| 42 | 1 | `uint8` | `type` (0 `LIMIT`, 1 `MARKET`, 2 `CANCEL`, 3 `MODIFY`) |
| 43 | 1 | `uint8` | `side` (0 `BUY`, 1 `SELL`) |
| 44 | 1 | `uint8` | `time_in_force` (0 `GTC`, 1 `IOC`, 2 `FOK`) |
| 45 | 3 | — | padding (must be zero) |

A converter tool (`matching_engine_convert`) translates CSV to binary. Replaying the binary file must produce output byte-identical to replaying the CSV.

---

## 7. Output Specification

All output files are CSV with a header row and `\n` line endings. Every record in every file carries a `seq`, a **single global sequence number** shared across all three files, starting at 1. The streams can therefore be merged back into the exact order the engine produced them.

**Formatting rules** (needed for byte-identical output):

- Prices are printed with exactly 4 decimals (`100.5000`).
- Fields that don't apply are empty.
- No trailing whitespace. The file ends with a newline.

### 7.1 Execution reports: `executions.csv`

```
seq,timestamp,symbol,order_id,client_id,side,status,filled_qty,fill_price,remaining_qty,reason
```

| Field | Meaning |
|---|---|
| `status` | `ACCEPTED`, `REJECTED`, `PARTIALLY_FILLED`, `FILLED`, `CANCELLED`, `MODIFIED` |
| `filled_qty` | Quantity filled **in this event** (0 if no fill). |
| `fill_price` | Price of this fill. Empty if no fill. |
| `remaining_qty` | Open quantity **after** this event. |
| `reason` | Reason code for `REJECTED` and `CANCELLED`, otherwise empty. |
| `side` | The order's side. Empty on the `REJECTED` report of a message that has no side: a cancel, a modify, or a malformed line. |
| `symbol` | As sent. Empty on the `REJECTED` report of a line whose symbol could not be read. |

Cancellation reasons: `CLIENT_REQUEST`, `IOC_REMAINDER`, `FOK_UNFILLABLE`, `NO_LIQUIDITY`.

### 7.2 Trades: `trades.csv`

```
seq,timestamp,symbol,trade_id,buy_order_id,sell_order_id,price,quantity,aggressor_side
```

`trade_id` is a global counter starting at 1. `timestamp` is the aggressor message's timestamp.

### 7.3 Market data: `market_data.csv`

```
seq,timestamp,symbol,event,bid_price,bid_qty,ask_price,ask_qty,last_price,last_qty
```

- `event = BBO`: the bid/ask fields hold the new top of book. `bid_qty` is the **total** quantity resting at the best bid price. An empty side leaves its fields empty.
- `event = TRADE`: only `last_price` and `last_qty` are set.

### 7.4 Benchmark report

The benchmark is printed to stdout and written as JSON:

```json
{
  "scenario": "market_maker",
  "messages": 10000000,
  "throughput_ops_per_sec": 0,
  "latency_ns": { "p50": 0, "p99": 0, "p99_9": 0, "max": 0 },
  "per_type": { "LIMIT": {}, "MARKET": {}, "CANCEL": {}, "MODIFY": {} },
  "heap_allocations_after_warmup": 0,
  "environment": { "cpu": "", "compiler": "", "flags": "", "commit": "" }
}
```

### 7.5 Server API (`matching_engine_server`)

The API is versioned under `/api/v1`. Request and response bodies are JSON, and field names and enum values match the CSV formats exactly, so one mental model covers both.

| Method | Path | Purpose |
|---|---|---|
| `GET` | `/health` | Liveness check. |
| `GET` | `/api/v1/instruments` | The loaded instrument config. |
| `POST` | `/api/v1/orders` | Submit one message (`LIMIT`/`MARKET`/`CANCEL`/`MODIFY`). Responds with the execution reports and trades it caused. |
| `GET` | `/api/v1/book/{symbol}` | Current top of book (and, later, depth). |
| `GET` | `/api/v1/trades/{symbol}?limit=N` | Most recent trades. |
| `POST` | `/api/v1/replay` | Upload an orders CSV. Runs it in a **fresh, isolated engine** (it doesn't touch the live book). Returns a `.zip` with the three output files. |
| `WS` | `/api/v1/stream` | WebSocket push of market-data events (`BBO`, `TRADE`) as JSON, one per message. |
| `GET` | `/` | The browser UI (static files bundled with the server). |

Example:

```http
POST /api/v1/orders
{ "type": "LIMIT", "order_id": 9, "symbol": "ACME", "side": "BUY",
  "price": "100.50", "quantity": 250, "time_in_force": "GTC", "client_id": 42 }
```

Prices travel as **strings** in JSON (`"100.50"`) for the same reason we avoid floating point internally: JSON numbers are parsed as doubles by most clients.

Errors use HTTP status codes for *transport* problems (malformed JSON → `400`, unknown route → `404`). A well-formed order that the engine rejects is a **successful** HTTP call (`200`) whose body contains a `REJECTED` execution report. The engine's answer is data, not an HTTP error.

> The latency targets in §10 apply to the engine core only. HTTP and JSON add tens to hundreds of microseconds, which is fine for this interface's audience. Low-latency network access is [future work](#16-future-work).

---

## 8. Event Ordering and Determinism

Byte-identical output requires the order of events to be fully specified.

### 8.1 Rules

1. **The engine never reads the wall clock** for anything it outputs. All timestamps come from the input.
2. **No iteration over unordered containers** affects output (`std::unordered_map` iteration order is unspecified).
3. **No dependence on pointer values, thread scheduling or uninitialized memory.**
4. Messages are processed strictly in input order, one at a time.

### 8.2 Event sequence per message

For each input message, events are emitted in this order:

1. **Validation failed:** `REJECTED`, then stop.
2. **Acknowledge:** `ACCEPTED` (LIMIT/MARKET), `CANCELLED` + `CLIENT_REQUEST` (CANCEL), or `MODIFIED` (MODIFY).
3. **For each fill, in priority order:**
   1. trade record
   2. execution report for the **resting** order
   3. execution report for the **aggressor**
   4. market-data `TRADE`
4. **Remainder:** `CANCELLED` for an IOC/FOK/market remainder. A GTC remainder rests silently, because `ACCEPTED` already covered it.
5. **Top of book:** one `BBO` update per instrument whose top of book changed compared with the last published BBO.

### 8.3 Worked example output

Using the example in §2.4 (resting #3 and #5 belong to client 17, #9 belongs to client 42):

```
# executions.csv
1,1000,ACME,9,42,BUY,ACCEPTED,0,,250,
3,1000,ACME,3,17,SELL,FILLED,200,100.5000,0,
4,1000,ACME,9,42,BUY,PARTIALLY_FILLED,200,100.5000,50,
7,1000,ACME,5,17,SELL,PARTIALLY_FILLED,50,100.5000,50,
8,1000,ACME,9,42,BUY,FILLED,50,100.5000,0,

# trades.csv
2,1000,ACME,1,9,3,100.5000,200,BUY
6,1000,ACME,2,9,5,100.5000,50,BUY

# market_data.csv
5,1000,ACME,TRADE,,,,,100.5000,200
9,1000,ACME,TRADE,,,,,100.5000,50
10,1000,ACME,BBO,100.0000,500,100.5000,50,,
```

### 8.4 Verification

```bash
./matching_engine_replay --input day.csv --output run1/ && ./matching_engine_replay --input day.csv --output run2/
diff -r run1/ run2/        # must print nothing
```

This check runs in CI.

---

## 9. Correctness Invariants

"Correct to the last share" means the following properties hold **after every message**. Debug builds check them with assertions, and an offline audit tool checks them against output files.

| # | Invariant |
|---|---|
| I-1 | **Share conservation per order:** original qty = Σ fills + cancelled qty + resting qty. |
| I-2 | **Trade balance:** each trade fills the same quantity on exactly one buy and one sell order. |
| I-3 | **Uncrossed book:** best bid < best ask whenever both sides exist. |
| I-4 | **Level consistency:** each price level's total quantity equals the sum of its orders' open quantities. Level order count equals the actual list length. |
| I-5 | **No empty levels:** a price level with zero orders does not exist on the book. |
| I-6 | **Terminal states are final:** a `FILLED`, `CANCELLED` or `REJECTED` order never appears in a later event. |
| I-7 | **Price discipline:** every trade price equals the resting order's price and lies within the aggressor's limit. |
| I-8 | **FOK atomicity:** a FOK either fills its full quantity or produces zero trades. |

---

## 10. Performance Requirements

These are hard requirements.

| Area | Target |
|---|---|
| Throughput | ≥ **1,000,000** order operations/second on a single core (engine only, binary input). |
| Latency | p50, p99 and p99.9 are reported per operation type. **p99 < 10 µs.** |
| Memory | **Zero heap allocations** on the hot path after warm-up. |
| Safety | Clean runs under ASan, UBSan and TSan. |

### 10.1 Measurement methodology

- **What is timed:** from the moment a decoded message enters `Engine::process()` until the last resulting event has been appended to a pre-allocated output buffer. Parsing and file I/O are excluded from latency but included in a separate end-to-end throughput figure.
- **Clock:** `std::chrono::steady_clock` (or `rdtsc` calibrated against it). The measurement overhead itself is measured and reported.
- **Samples:** stored in a pre-allocated array. Percentiles are computed after the run, so they don't disturb it.
- **Warm-up:** the first 100k messages are processed and discarded from statistics.
- **Build:** Release (`-O3 -DNDEBUG`), with no sanitizers and no assertions.
- **Allocation check:** a test build replaces global `operator new` with a counting version. The benchmark asserts the count does not change after warm-up.

### 10.2 Workloads

| Scenario | Description |
|---|---|
| `market_maker` | The design scenario: dense limit orders around the mid price, about 90% cancelled shortly after, some modifies, occasional aggressive orders. |
| `aggressive` | Many orders crossing the spread, deep sweeps through multiple levels. |
| `deep_book` | 1M+ resting orders, testing performance with a large book. |
| `multi_symbol` | The `market_maker` workload spread across 10 instruments. |

Workloads are generated by a seeded generator, so they are reproducible.

---

## 11. Architecture

### 11.1 Architectural style: ports and adapters

The system follows a **hexagonal (ports-and-adapters) architecture**. The matching core is pure domain logic. It knows nothing about files, sockets, JSON or clocks. It talks to the outside world only through two narrow interfaces (*ports*):

- **Inbound port:** `Engine::process(const Message&)`
- **Outbound port:** `EventSink`, an interface the core emits events into

Everything else is an **adapter** that plugs into a port: the CSV reader, the binary reader, the HTTP gateway, the CSV writers and the WebSocket publisher. Adding a new way to use the engine never requires changing the core. Dependencies point **inward only**: adapters depend on the core, never the reverse. The CMake target graph enforces this, because the core library does not link against any adapter or third-party I/O library.

```mermaid
flowchart LR
    subgraph In [Inbound adapters]
        A1[CSV reader]
        A2[Binary reader]
        A3[HTTP / WebSocket gateway]
    end
    subgraph Core [matching_engine_core: single-threaded, no I/O, no third-party deps]
        E[Engine] --> V[Validator]
        V --> R[Instrument Router]
        R --> OB1[OrderBook ACME]
        R --> OB2[OrderBook GLOBX]
    end
    subgraph Out [Outbound adapters]
        W1[CSV writers]
        W2[WebSocket publisher]
        W3[In-memory buffer<br/>tests and benchmarks]
        J[Journal writer]
    end
    C[Config loader] --> E
    A1 & A2 & A3 -->|Message| E
    OB1 & OB2 -->|Events via EventSink| W1 & W2 & W3
    A3 -->|every accepted message| J
```

| Component | Responsibility |
|---|---|
| **Reader & Decoder** | Turns CSV/binary records into a typed `Message` struct. Never touches the book. |
| **Validator** | Runs the checks in §5.3. Needs read access to the order index (for unknown, duplicate and owner checks). |
| **Engine / Router** | Owns all books and the global order-id index. Dispatches messages to the right book. Assigns `seq` and `trade_id`. |
| **OrderBook** | Price levels, FIFO queues, matching logic for one instrument. |
| **Event Sink** | The outbound port: an interface the engine emits events into. Implementations include CSV writers, an in-memory buffer (tests and benchmarks) and the WebSocket publisher. |
| **Gateway** (`matching_engine_server`) | Inbound and outbound adapter for HTTP/WebSocket. Translates JSON ↔ `Message`/events, stamps arrival time, writes the journal, serves the browser UI. Runs on its own threads and talks to the engine thread through the queues in §11.4. |

### 11.2 Key design decisions

| Decision | Rationale |
|---|---|
| **Single-threaded matching core** | Determinism comes for free and no locks are needed. Real exchanges do the same (one thread per book). |
| **Core does no I/O** | The core is testable in isolation, can be benchmarked without disk noise, and is reused unchanged by the CLI, the benchmark and the server. |
| **Integer fixed-point prices** | Exact arithmetic, and a cheap tick check (`price % tick == 0`). |
| **Correct first, fast second** | v1 of the book uses standard containers. Optimization (§11.3) starts only once golden tests lock the behaviour in place. |

### 11.3 Performance design (Phase 4)

The book needs three operations to be fast: *add at the back of a price level*, *remove from anywhere* (cancel), and *find the best price*. Points to investigate:

- **Pre-allocated order pool:** a fixed array of order slots plus a free list, with no `new` per order.
- **Intrusive doubly-linked lists:** each order stores its own prev/next links, so a cancel is O(1) unlinking.
- **Order-id → order lookup:** a pre-sized hash map, or a flat array if ids are dense.
- **Price-level storage:** `std::map` (simple, O(log n)) vs. a flat array indexed by `(price − min_price) / tick` (O(1), made possible by the price band).
- **Cache-friendly layouts:** keep hot fields together, avoid pointer chasing, use `alignas(64)` where it helps.

Each optimization must be justified with before/after benchmark numbers recorded in `docs/PERFORMANCE.md`.

### 11.4 Threading model (Phase 5)

```
 [Reader thread] ──SPSC queue──▶ [Engine thread] ──SPSC queue──▶ [Writer thread]
```

Parsing and disk writes move off the engine thread and connect to it through lock-free **single-producer/single-consumer** ring buffers. The engine thread itself stays single-threaded, so determinism is unaffected. ThreadSanitizer validates the queues.

In server mode the same pattern applies: `[gateway I/O threads] ──queue──▶ [engine thread] ──queue──▶ [publisher]`. Several gateway threads may receive requests, so the inbound queue is either multi-producer, or the gateway funnels into one producer thread. The choice is recorded as an ADR (§12.5).

---

## 12. Engineering Standards

The project follows the practices of a production C++ codebase. Each standard below is **enforced by tooling in CI** wherever possible, not left to good intentions.

### 12.1 Toolchain

| Tool | Purpose |
|---|---|
| **C++20**, GCC ≥ 12 / Clang ≥ 15 / MSVC 19.3x | Language standard and compilers. All three are built in CI. |
| **CMake ≥ 3.25** + `CMakePresets.json` | Build system. Presets: `debug`, `release`, `profile`, `asan`, `tsan` (plus `coverage` from Phase 3). |
| **vcpkg** (manifest mode, `vcpkg.json` with a pinned baseline) | Third-party dependencies, reproducible on every machine. |
| **Ninja** | Build generator. |
| **GoogleTest** | Unit and scenario tests. |
| **Google Benchmark** | Microbenchmarks of individual data structures. |
| **libFuzzer** | Fuzzing of parsers (CSV, binary, JSON). |
| **clang-format** (LLVM 23, pinned) | Formatting. CI fails on any diff. |
| **clang-tidy** (LLVM 23, pinned) | Static analysis: `bugprone-*`, `cert-*`, `cppcoreguidelines-*`, `modernize-*`, `performance-*`, `readability-*` (with a documented exclusion list). |
| **llvm-cov / gcovr** | Code coverage reports. |
| **Doxygen** | API reference generated from header comments. |
| **pre-commit** | Runs format and lint locally before every commit. |
| **Docker** | Release image and a reproducible dev container. |

**Build flags:** `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` (or `/W4 /WX` on MSVC). Warnings are errors in CI.

### 12.2 C++ coding standards

The normative standard is the **[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)** (Stroustrup & Sutter, Standard C++ Foundation), C++'s closest equivalent to Python's PEP 8. The full rule set, deliberate deviations, formatting and naming conventions are in **[CODING_STANDARDS.md](CODING_STANDARDS.md)**. Summary:

| Area | Rule |
|---|---|
| **Ownership** | RAII everywhere. No raw `new`/`delete` outside the order pool's allocator. Ownership is expressed in types (`std::unique_ptr`, values); raw pointers and references are non-owning. |
| **Strong types** | IDs and quantities are distinct types (`OrderId`, `ClientId`, `Price`, `Quantity`), not bare integers, so passing a `ClientId` where an `OrderId` is expected doesn't compile. |
| **Enums** | `enum class` only. `switch` statements over enums have no `default`, so the compiler warns when a case is missing. |
| **Error handling** | Expected failures (validation, parsing) are returned as values: a reason code or a `Result<T, Error>` type (`std::expected` once the project moves to C++23). Exceptions are allowed only at startup (config loading, argument parsing) and never cross the hot path. Hot-path functions are `noexcept`. |
| **API hygiene** | `[[nodiscard]]` on functions whose result must be checked. `const` by default. `explicit` single-argument constructors. `constexpr` where possible. |
| **Headers** | Public headers in `include/matching_engine/`, private ones next to their `.cpp`. Each header compiles on its own (include-what-you-use). No `using namespace` in headers. |
| **Naming** | `PascalCase` types, `snake_case` functions and variables, `member_` suffix for private data, `kConstant` for constants. Enforced by clang-tidy `readability-identifier-naming`. |
| **Undefined behaviour** | None tolerated. No signed overflow, no uninitialized reads, no type punning through `reinterpret_cast` (binary decoding uses `std::memcpy` or `std::bit_cast`). UBSan runs in CI. |

### 12.3 Modular build structure

Each layer is its own CMake target, and the dependency graph mirrors the architecture (§11.1):

```
matching_engine_core        ← domain: types, order book, engine, validator   (no third-party deps)
matching_engine_io          ← CSV/binary readers and writers, config loader  (→ matching_engine_core)
matching_engine_gateway     ← HTTP/WebSocket adapter, JSON mapping           (→ matching_engine_core, HTTP library)
apps/*         ← matching_engine_replay, matching_engine_bench, matching_engine_convert, matching_engine_server     (→ the above)
```

- **Modern target-based CMake:** `target_link_libraries`, `target_include_directories` with `PUBLIC`/`PRIVATE` used correctly, no global `include_directories` or `add_definitions`.
- `matching_engine_core` is **installable and consumable** by other CMake projects (`install(EXPORT …)`, `find_package(matching_engine)`).
- **Version** comes from a single source (the `project(… VERSION x.y.z)` call) and is embedded in the binaries (`--version`).

### 12.4 Repository layout

```
exchange-matching-engine/
├── CMakeLists.txt
├── CMakePresets.json
├── vcpkg.json
├── Dockerfile
├── .clang-format  .clang-tidy  .pre-commit-config.yaml  .editorconfig
├── README.md  CHANGELOG.md  CONTRIBUTING.md  LICENSE
├── config/                 # instruments.csv
├── examples/               # sample orders + config for a first run
├── include/matching_engine/             # public headers of matching_engine_core
├── src/
│   ├── core/               # matching_engine_core
│   ├── io/                 # matching_engine_io
│   └── gateway/            # matching_engine_gateway
├── apps/                   # matching_engine_replay, matching_engine_bench, matching_engine_convert, matching_engine_server
├── web/                    # static browser UI served by matching_engine_server
├── tests/
│   ├── unit/
│   ├── scenarios/          # golden tests: input.csv + expected/*.csv
│   └── fuzz/               # libFuzzer targets
├── bench/                  # workload generator, benchmark harness
├── tools/                  # audit tool (invariant checker on output files)
├── docs/
│   ├── SPEC.md  DESIGN.md  PERFORMANCE.md
│   └── adr/                # Architecture Decision Records
└── .github/
    ├── workflows/          # ci.yml, release.yml
    ├── pull_request_template.md
    └── ISSUE_TEMPLATE/
```

### 12.5 Architecture Decision Records

Every significant design decision is written up as a short ADR in `docs/adr/NNNN-title.md`: context, options considered, decision, consequences. ADRs are never edited after acceptance. A later ADR supersedes an earlier one. The first ADRs to write:

1. Fixed-point integer prices
2. Single-threaded matching core
3. Hexagonal architecture / no I/O in the core
4. Price-level data structure (with benchmark evidence)
5. HTTP/WebSocket library choice for the gateway

### 12.6 Workflow and version control

- **Trunk-based development:** short-lived feature branches merged to `main` through pull requests. `main` is protected: CI must pass before merging.
- **Conventional Commits** (`feat:`, `fix:`, `test:`, `perf:`, `refactor:`, `docs:`, `build:`, `ci:`, `chore:`).
- **Semantic Versioning.** Releases are git tags `vX.Y.Z`. `CHANGELOG.md` follows [Keep a Changelog](https://keepachangelog.com/).
- Each PR uses the template: what changed, why, how it was tested, and benchmark impact for `perf:` changes.

### 12.7 CI/CD pipeline

**On every pull request** (`ci.yml`):

| Job | Checks |
|---|---|
| Format and lint | clang-format diff, clang-tidy |
| Build matrix | Linux GCC, Linux Clang, macOS Clang, Windows MSVC (Debug + Release) |
| Tests | Unit, scenario, determinism, differential (reference model) |
| Sanitizers | ASan+UBSan and TSan test runs |
| Coverage | Report uploaded. **Fails below 90% line coverage of `matching_engine_core`.** |
| Fuzz | Short libFuzzer run on each parser (for example 60 s) |
| Benchmark smoke | Short benchmark. Fails on a large regression against `main`. |

**On a version tag** (`release.yml`): build release binaries for all three platforms, build and push the Docker image, generate Doxygen docs, and create the GitHub Release with the binaries, sample data and changelog notes.

### 12.8 Observability

- **Logging** uses a structured, asynchronous logger (for example spdlog in async mode), **off the hot path only**. The engine thread never formats strings or writes to disk.
- `matching_engine_server` exposes counters (messages processed, rejects by reason, queue depth, engine latency percentiles) at `GET /api/v1/stats`.

---

## 13. Testing Strategy

| Layer | What | How |
|---|---|---|
| **Unit** | Price parsing, validation, single book operations | GoogleTest, one behaviour per test. |
| **Scenario (golden)** | End-to-end behaviour for each rule (FOK kill, modify priority loss, multi-level sweep…) | `tests/scenarios/<name>/input.csv` + `expected/`. The test replays and diffs. |
| **Reference model** | Matching logic at scale | A deliberately simple, obviously-correct engine (`std::map` + `std::list`, no optimizations). Randomized inputs are fed to both engines and the outputs must match exactly. This catches bugs that optimizations introduce. |
| **Invariant audit** | §9 invariants on any output | The `tools/` audit program runs on every scenario and benchmark output. |
| **Determinism** | §8 | CI replays twice and compares hashes. Also compares CSV vs. binary input. |
| **Sanitizers** | Memory and thread safety | The full test suite runs under the `asan` and `tsan` presets in CI. |
| **Allocation** | Zero hot-path allocations | Counting `operator new` test (§10.1). |
| **Fuzzing** | Parsers never crash or hit UB on arbitrary input | libFuzzer targets for the CSV, binary and JSON decoders, run under ASan. |
| **API / integration** | `matching_engine_server` endpoints and WebSocket stream | Start the server in CI, run scripted requests, compare responses against golden JSON. Replay the journal and diff against the live session's output. |
| **Coverage** | Untested code paths | ≥ 90% line coverage of `matching_engine_core`, enforced in CI. |

Each requirement ID (`FR-x`, `I-x`) maps to at least one named test.

---

## 14. Roadmap

### Phase 0: Project setup (Week 1) ✅
- [x] CMake project with `matching_engine_core` target and presets (debug, release, profile, asan, tsan)
- [x] vcpkg manifest, GoogleTest wired in, one passing test
- [x] `.clang-format`, `.clang-tidy`, `.editorconfig`, pre-commit hooks, coding standards document
- [x] CI: format, lint, build matrix, tests, sanitizers
- [x] `LICENSE`, `CONTRIBUTING.md`, `CHANGELOG.md`, PR/issue templates; ADR-0001 to ADR-0003
- [x] Push to GitHub, first green CI run
- [x] Protect `main` with a repository ruleset (GITHUB_GUIDELINES §6)

### Phase 1: Core book, single instrument (Weeks 1–2) ✅
- [x] Strong value types (`Price`, `Quantity`, `OrderId`, `ClientId`, `Timestamp`) and enums (`Side`, `OrderType`, `TimeInForce`, `ExecStatus`, `Reason`)
- [x] `Message` and event types (`ExecutionReport`, `Trade`, `MarketDataUpdate`)
- [x] Fixed-point price parser (with tests and a fuzz target)
- [x] `OrderBook` with GTC limit orders, cancel, price-time matching, partial fills (standard containers)
- [x] `EventSink` port and in-memory sink; unit tests for FR-2, FR-3, FR-4, FR-8

### Phase 2: Full semantics and I/O (Weeks 2–3)
- [x] Market orders, IOC, FOK, modify (FR-5 – FR-9)
- [x] Validator with all reason codes (§5.3)
- [x] CSV reader and writers (`matching_engine_io`)
- [ ] `matching_engine_replay` CLI
- [ ] Golden scenario tests and determinism check in CI

### Phase 3: Multi-instrument and verification (Week 3)
- [x] `Engine`: validation, instrument router (FR-10) and global `seq`/`trade_id`
- [x] Config loader (`io::read_instruments`)
- [ ] Reference engine and randomized differential tests
- [ ] Invariant audit tool; coverage gate enabled

### Phase 4: Performance (Weeks 4–5)
- [ ] Workload generator, binary format, `matching_engine_convert`
- [ ] Benchmark harness with percentiles and JSON report
- [ ] Baseline numbers recorded, then iterative optimization (§11.3), each step backed by an ADR or `PERFORMANCE.md` entry
- [ ] Zero-allocation test passing
- [ ] Throughput ≥ 1M ops/s, p99 < 10 µs

### Phase 5: Concurrency (Week 6)
- [ ] SPSC ring buffer, reader/engine/writer threads, TSan clean
- [ ] Tag `v1.0.0`: the engine is complete

### Phase 6: Server mode and distribution (Weeks 7–8)
- [ ] ADR-0005: HTTP/WebSocket library choice
- [ ] `matching_engine_gateway` + `matching_engine_server`: REST endpoints, WebSocket stream, journal (§7.5, §4.4)
- [ ] Browser UI: CSV upload and download, order form, live top of book and trade tape
- [ ] Dockerfile and release pipeline: Docker image + prebuilt binaries for 3 platforms
- [ ] README with a Quick Start for non-developers (with screenshots), `DESIGN.md`, `PERFORMANCE.md`
- [ ] Tag `v1.1.0`

---

## 15. Acceptance Criteria

The MVP is **done** when all of the following are true:

**Order handling**
- [ ] `LIMIT`, `MARKET`, `CANCEL`, `MODIFY` supported
- [ ] Price-time priority matching, trades at the resting price
- [ ] Partial fills across multiple orders and levels
- [ ] GTC, IOC and FOK behave per FR-4 – FR-7

**Validation**
- [ ] Every reason code in §5.3 has a passing test

**Outputs**
- [ ] Every message produces an execution report
- [ ] Trade log and BBO/trade market-data feed produced per §7

**Determinism**
- [ ] Repeated replays and CSV-vs-binary replays are byte-identical (in CI)

**Performance and safety**
- [ ] ≥ 1M ops/s, p99 < 10 µs, p50/p99/p99.9 reported
- [ ] Zero heap allocations after warm-up
- [ ] ASan, UBSan and TSan clean

**Accessibility (v1.1)**
- [ ] A person with no compiler can go from the README to results in a spreadsheet using only Docker *or* a downloaded binary
- [ ] Browser UI supports CSV upload and download and a live market view
- [ ] A server session's journal replays byte-identically with `matching_engine_replay`

**Engineering quality**
- [ ] CI green on Linux (GCC, Clang), macOS and Windows, with warnings as errors
- [ ] clang-format and clang-tidy clean; ≥ 90% coverage of `matching_engine_core`
- [ ] Fuzz targets for every parser
- [ ] ADRs for all major decisions; public API documented with Doxygen

---

## 16. Future Work

- **Low-latency network access:** binary TCP order entry and UDP multicast market data.
- **Python bindings** (pybind11 / nanobind), so the engine can be used as `pip install` from notebooks.
- **FIX protocol** support for order entry.
- **Self-trade prevention** (cancel-newest / cancel-oldest policies).
- **Level 2 market data:** full depth, not just the top of book.
- **Advanced order types:** stop, stop-limit, iceberg, post-only.
- **Snapshots:** periodic book snapshots for fast restart.

---

## 17. Glossary

| Term | Definition |
|---|---|
| **Aggressor / taker** | The incoming order that triggers a trade. |
| **Ask / offer** | A resting sell order, or the price of one. |
| **BBO** | Best bid and offer: the highest bid and lowest ask. |
| **Bid** | A resting buy order, or the price of one. |
| **Fill** | A (partial) execution of an order. |
| **Hot path** | The code that runs for every message. Performance-critical. |
| **Instrument / symbol** | A tradable product, such as one company's stock. |
| **Jitter** | Variation in latency. Visible as the gap between p50 and p99.9. |
| **Lot size** | The smallest tradable quantity unit. |
| **Market maker** | A participant who continuously quotes both bids and asks, earning the spread. They cancel and replace orders constantly. |
| **Order book** | The collection of all resting orders for one instrument. |
| **p99 latency** | 99% of operations completed at least this fast. |
| **Price level** | All resting orders on one side at one price. |
| **Resting / maker order** | An order sitting on the book waiting to be matched. |
| **Spread** | Best ask − best bid. |
| **Tick size** | The smallest allowed price increment. |
