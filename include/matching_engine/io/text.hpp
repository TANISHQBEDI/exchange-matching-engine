/// @file
/// @brief Text names of the engine's enums, as they appear in the CSV files (SPEC §6.3, §7).
///
/// The names are exact and upper-case ("BUY", not "Buy" or "buy"). Parsing is
/// strict for the same reason as parse_price: every adapter must accept
/// exactly the same input.

#ifndef MATCHING_ENGINE_IO_TEXT_HPP
#define MATCHING_ENGINE_IO_TEXT_HPP

#include "matching_engine/events.hpp"
#include "matching_engine/types.hpp"

#include <optional>
#include <string_view>

namespace matching_engine::io {

[[nodiscard]] std::string_view to_string(Side side);
[[nodiscard]] std::string_view to_string(OrderType type);
[[nodiscard]] std::string_view to_string(TimeInForce tif);
[[nodiscard]] std::string_view to_string(ExecStatus status);
[[nodiscard]] std::string_view to_string(MarketDataEvent event);

/// @return The reason code, e.g. "PRICE_NOT_ON_TICK", or "" for Reason::None
///         (the CSV `reason` column is empty when there is no reason).
[[nodiscard]] std::string_view to_string(Reason reason);

[[nodiscard]] std::optional<Side> parse_side(std::string_view text);
[[nodiscard]] std::optional<OrderType> parse_order_type(std::string_view text);
[[nodiscard]] std::optional<TimeInForce> parse_time_in_force(std::string_view text);

} // namespace matching_engine::io

#endif // MATCHING_ENGINE_IO_TEXT_HPP
