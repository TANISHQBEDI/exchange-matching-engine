/// @file
/// @brief Conversion of decimal price text into fixed-point Price values.
///
/// Used by every text input (CSV reader, instrument config, JSON gateway), so
/// all of them accept exactly the same price syntax (SPEC §6.1, ADR-0001).

#ifndef MATCHING_ENGINE_PRICE_HPP
#define MATCHING_ENGINE_PRICE_HPP

#include "matching_engine/types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace matching_engine {

/// @brief Parses a decimal price such as `"100.50"` into a Price (`1'005'000`).
///
/// Accepted syntax: an optional `-`, one or more digits, then optionally a `.`
/// followed by one to four digits. Nothing else is allowed: no `+`, no
/// whitespace, no exponent, no thousands separator. Floating point is never
/// used, so the result is exact.
///
/// Negative values are accepted because they are well-formed numbers. The
/// validator rejects them later with the more specific reason INVALID_PRICE.
///
/// @param text The characters to parse. Need not be null-terminated.
/// @return The price in units of 1/kPriceScale, or `std::nullopt` if @p text
///         is not a valid price or does not fit in `std::int64_t`. Callers
///         report `std::nullopt` as MALFORMED (SPEC §5.3).
[[nodiscard]] std::optional<Price> parse_price(std::string_view text) noexcept;

/// @brief Formats a Price with exactly four decimals, e.g. `1'005'000` -> `"100.5000"`.
///
/// The output format of every CSV file (SPEC §7). Exact, like parse_price: no
/// floating point. `parse_price(format_price(p)) == p` for every price p except
/// the most negative int64_t, which is outside parse_price's symmetric range.
[[nodiscard]] std::string format_price(Price price);

} // namespace matching_engine

#endif // MATCHING_ENGINE_PRICE_HPP
