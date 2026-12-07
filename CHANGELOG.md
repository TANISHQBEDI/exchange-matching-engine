# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Changed

- `ExecutionReport::side` is now `std::optional<Side>`: it is empty on the `REJECTED` report of a cancel, a modify or a malformed line, which have no side.

### Added

- Core strong value types (`Price`, `Quantity`, `OrderId`, `ClientId`, `Timestamp`) and enums, with compile-time and unit tests.
- Fixed-point price parser `parse_price` (exact decimal text to `Price`, no floating point), with parameterized tests.
- `matching_engine_io` library: instrument config loader and `SymbolTable` (SPEC §6.2), streaming order-file reader with per-line `MALFORMED` handling (§6.3), and `CsvEventWriter`, which writes the three byte-exact output files (§7). Adds `format_price` and `Engine::reject_malformed`.
- `Engine::process(const Message&)`, the inbound port: validates, emits `REJECTED` reports, routes to one `OrderBook` per instrument and numbers all output globally.
- `Validator` with all SPEC §5.3 reason codes in the fixed check order, producing validated `LimitOrder`/`MarketOrder`/`CancelRequest`/`ModifyRequest` values.
- Order types: IOC and FOK limit orders, market orders, and modify with SPEC §5.2 priority rules (FR-5 – FR-9).
- `OrderBook` with GTC limit orders, cancels and price-time matching across levels, emitting events in SPEC §8.2 order and checking the §9 invariants.
- `EventSink` port with `InMemoryEventSink` and `SequencingEventSink` (stamps the global `seq` and `trade_id`).
- libFuzzer target for `parse_price` (`fuzz` preset), run for 60 s in CI.
- Input `Message` and output event types (`ExecutionReport`, `Trade`, `MarketDataUpdate`), plus `InstrumentId`, `SequenceNumber` and `TradeId` strong types.
- Project specification, coding standards and architecture decision records.
- CMake build with presets (debug, release, profile, asan, tsan) and vcpkg dependency management.
- CI: formatting, clang-tidy, build matrix (Linux GCC/Clang, macOS, Windows) and sanitizers.
- CodeQL, OpenSSF Scorecard and PR-title workflows; SHA-pinned actions kept current by Dependabot.
- GitHub guidelines, security policy, code of conduct, CODEOWNERS and issue forms.
