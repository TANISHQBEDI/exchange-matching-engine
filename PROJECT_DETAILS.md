# Low Latency Exchange Matching Engine

- Timeline: 4-6 weeks
- Language: >= C++ 17

## Problem Statement
Every stock exchange and trading firm runs a matching engine. It recieves buy and sell orders, keeps them in an order book sorted by price and time, and matches them into trades.
The purpose of this project is to build one. We start with a single instrument (one stock), then extend to several others.

The engine must meet two bars:
1. Correct to the last share. Every order and every share is accounted for every time
2. Fast and predictable. Millions of orders per second, microsecond responses, and no random slow spikes. Trading firms compete on speed, so a slow or jittery engine is a broken one

## Who will use it?
The below users will be kept in mind while building this project
- Traders or trading bots send orders and expect instant replies: `accepted`, `filled`, `cancelled` and so on
- Market-data consumers(dashboards, other algorithms) want a live feed of the best prices and every trade
- Operators will replay a full day's orders and must get the exact same trades everytime making the system predictable

> The scenario to design for: a market-making bot sends 50,000 limit orders per second, cancels most of them, and expects every fill report within microseconds

## What `done` looks like for the MVP

1. Order handling
[ ] Support four order actions: limit, market, cancel, modify (price or quantity)
[ ] Match by price-time priority: best price wins; at the same price, the earliest order wins
[ ] Support partial fills: one incoming order can match against several resting orders
[ ] Support three time-in-force rules:
- [ ] GTC (Good Till Cancelled): rests on the book untill filled or cancelled
- [ ] IOC (Immediate Or Cancel): fill what you can right now, cancel the rest
- [ ] FOK (Fill Or Kill): fill the whole order right now, or reject all of it

2. Validation
[ ] Reject: unknown order ids, zero or negative quantities, and prices that aren't a multiple of the tick size

3. Outputs
[ ] Every order event (accepted, rejected, filled, cancelled) produces an execution event
[ ] Publish a market-data feed: best bid and best ask, plus each trade

4. Determinism
[ ] Running the same input file produces byte-identical output. No exceptions

## Performance bar
> These are hard requirements and not nice-to-haves.

|Area|Target|
|Throughput|At least 1 million order operations per second on a single core|
|Report|Report p50, p99 and p99.9 per operation; p99 under 10µs|
|Memory|No heap allocation on the hot path once the engine is warmed up|
|Safety|Clean runs under the ThreadSanitizer and AddressSanitizer|

## Inputs and outputs

### What goes in
- Order messages with these fields: `type`, `order_id`, `side`, `price`, `quantity`, `time_in_force`, `client_id`, `timestamp`. They are initally read from a csv or a binary file
- A config file listing instruments, tick size and lot size

### What comes out
- Execution records: `order_id`, `status`, `filled_qty`, `fill_price`, `remaining_qty`, `reason`
- Trade records: `trade_id`, `buy_order_id`, `sell_order_id`, `price`, `quantity`, `timestamp`
- Market-data updates: best bid and ask with their sizes, plus each trade
- A bechmark report: throughput and latency percentiles


