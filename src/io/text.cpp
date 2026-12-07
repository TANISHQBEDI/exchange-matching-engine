#include "matching_engine/io/text.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace matching_engine::io {

namespace {

// Each table is indexed by the enum's numeric value, so the order of the
// names must match the order of the enumerators in types.hpp / events.hpp.
// The static_asserts below keep the sizes in step.

constexpr std::array<std::string_view, 2> kSideNames{"BUY", "SELL"};
constexpr std::array<std::string_view, 4> kOrderTypeNames{"LIMIT", "MARKET", "CANCEL", "MODIFY"};
constexpr std::array<std::string_view, 3> kTimeInForceNames{"GTC", "IOC", "FOK"};
constexpr std::array<std::string_view, 6> kExecStatusNames{
    "ACCEPTED", "REJECTED", "PARTIALLY_FILLED", "FILLED", "CANCELLED", "MODIFIED",
};
constexpr std::array<std::string_view, 2> kMarketDataEventNames{"BBO", "TRADE"};
constexpr std::array<std::string_view, 17> kReasonNames{
    "",
    "MALFORMED",
    "UNKNOWN_SYMBOL",
    "DUPLICATE_ORDER_ID",
    "UNKNOWN_ORDER",
    "NOT_OWNER",
    "INVALID_QUANTITY",
    "QTY_NOT_ON_LOT",
    "INVALID_PRICE",
    "PRICE_NOT_ON_TICK",
    "PRICE_OUT_OF_BAND",
    "INVALID_TIF",
    "TIMESTAMP_REGRESSION",
    "CLIENT_REQUEST",
    "IOC_REMAINDER",
    "FOK_UNFILLABLE",
    "NO_LIQUIDITY",
};

static_assert(static_cast<std::size_t>(Side::Sell) + 1 == kSideNames.size());
static_assert(static_cast<std::size_t>(OrderType::Modify) + 1 == kOrderTypeNames.size());
static_assert(static_cast<std::size_t>(TimeInForce::Fok) + 1 == kTimeInForceNames.size());
static_assert(static_cast<std::size_t>(ExecStatus::Modified) + 1 == kExecStatusNames.size());
static_assert(static_cast<std::size_t>(MarketDataEvent::Trade) + 1 == kMarketDataEventNames.size());
static_assert(static_cast<std::size_t>(Reason::NoLiquidity) + 1 == kReasonNames.size());

/// Looks up the name of @p value; "?" for a value that matches no enumerator.
template <typename Enum, std::size_t N>
[[nodiscard]] constexpr std::string_view name_of(Enum value,
                                                 const std::array<std::string_view, N>& names) {
    const auto index = static_cast<std::size_t>(value);
    return index < names.size() ? names.at(index) : std::string_view{"?"};
}

/// Finds @p text in @p names and returns the enumerator with that index.
template <typename Enum, std::size_t N>
[[nodiscard]] constexpr std::optional<Enum>
parse_name(std::string_view text, const std::array<std::string_view, N>& names) {
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (names.at(index) == text) {
            return static_cast<Enum>(index);
        }
    }
    return std::nullopt;
}

} // namespace

std::string_view to_string(Side side) {
    return name_of(side, kSideNames);
}

std::string_view to_string(OrderType type) {
    return name_of(type, kOrderTypeNames);
}

std::string_view to_string(TimeInForce tif) {
    return name_of(tif, kTimeInForceNames);
}

std::string_view to_string(ExecStatus status) {
    return name_of(status, kExecStatusNames);
}

std::string_view to_string(MarketDataEvent event) {
    return name_of(event, kMarketDataEventNames);
}

std::string_view to_string(Reason reason) {
    return name_of(reason, kReasonNames);
}

std::optional<Side> parse_side(std::string_view text) {
    return parse_name<Side>(text, kSideNames);
}

std::optional<OrderType> parse_order_type(std::string_view text) {
    return parse_name<OrderType>(text, kOrderTypeNames);
}

std::optional<TimeInForce> parse_time_in_force(std::string_view text) {
    return parse_name<TimeInForce>(text, kTimeInForceNames);
}

} // namespace matching_engine::io
