# ADR-0003: Hexagonal architecture, no I/O in the core

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

The same matching logic must be driven by several front ends: CSV replay, binary replay, benchmarks, and an HTTP/WebSocket server (SPEC §4.2). It must be testable without files or sockets and benchmarkable without I/O noise.

## Options considered

1. **Engine reads and writes files directly:** simplest to start, but every new interface means changing the core, and tests need real files.
2. **Ports and adapters (hexagonal):** the core exposes an inbound port (`Engine::process(const Message&)`) and an outbound port (`EventSink`). All I/O lives in adapters outside the core.

## Decision

Option 2. `matching_engine_core` contains only domain logic and has no third-party dependencies and no I/O. Adapters live in separate CMake targets (`matching_engine_io`, `matching_engine_gateway`) that depend on `matching_engine_core`, never the reverse.

## Consequences

- Tests and benchmarks use an in-memory `EventSink`.
- Adding server mode requires no change to matching code.
- The `EventSink` call is on the hot path, so its dispatch mechanism (virtual call vs. template parameter) is a performance decision to revisit in Phase 4, backed by measurements.
