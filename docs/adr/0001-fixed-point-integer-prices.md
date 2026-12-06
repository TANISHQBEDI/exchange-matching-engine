# ADR-0001: Fixed-point integer prices

- **Status:** Accepted
- **Date:** 2026-12-06

## Context

The engine must be "correct to the last share" and produce byte-identical output across runs and platforms (SPEC §8). Prices must be compared for equality (same price level), checked against a tick size, and printed in a stable format.

## Options considered

1. **`double`:** convenient, but binary floating point cannot represent most decimal prices exactly (`0.1 + 0.2 != 0.3`). Equality comparisons and `fmod` tick checks become unreliable, and formatting can differ between standard library implementations.
2. **Decimal library** (for example a `decimal64` type): exact, but adds a dependency and is slower than integer arithmetic.
3. **Fixed-point `int64_t`** with an implied scale of 10⁴: exact, fastest possible comparisons, and trivially deterministic. The range (±9.2 × 10¹⁴ in price units) is far beyond any realistic price.

## Decision

Prices are `int64_t` in units of 1/10,000. Text is parsed directly into integers without ever passing through a floating-point type.

## Consequences

- Tick validation is a single integer modulo: `price % tick == 0`.
- Price levels can be indexed by integer arithmetic (enables the array-based book, SPEC §11.3).
- The parser must reject inputs with more than 4 decimal places.
- Any future instrument needing finer precision requires changing the scale, which is a breaking format change.
