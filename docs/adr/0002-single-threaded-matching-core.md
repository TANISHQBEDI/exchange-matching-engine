# ADR-0002: Single-threaded matching core

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

The engine must be deterministic (SPEC §8) and have low, predictable latency: p99 < 10 µs (SPEC §10). It must also run clean under ThreadSanitizer.

## Options considered

1. **Multi-threaded book with locks:** lets several threads match concurrently, but lock contention causes latency spikes, and the order of operations depends on thread scheduling, which breaks determinism.
2. **One thread per instrument:** parallel across symbols, but cross-instrument ordering of output (global `seq`) then depends on scheduling.
3. **One engine thread owns all books.** Other threads (parsing, I/O, networking) communicate with it only through queues.

## Decision

All matching runs on a single engine thread that exclusively owns all order books. Parsing, output and networking happen on other threads, connected through single-producer/single-consumer queues (SPEC §11.4).

## Consequences

- No locks on the hot path. Determinism follows naturally from processing messages in order.
- Throughput is bounded by one core. That is sufficient for the 1M ops/s target, and real exchanges partition the same way.
- If scaling beyond one core becomes necessary, instruments can be sharded across engine instances, at the cost of per-shard (not global) sequence numbers. That would need a new ADR.
