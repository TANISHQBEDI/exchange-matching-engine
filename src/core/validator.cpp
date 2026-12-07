#include "matching_engine/validator.hpp"

#include <cstdint>
#include <optional>
#include <utility>

namespace matching_engine {

namespace {

// Binary input (SPEC §6.4) can carry any byte in an enum field. Casting it to
// the enum type is legal, but the value may match no enumerator. These checks
// catch that, so an unknown value becomes MALFORMED instead of being misread.

[[nodiscard]] constexpr bool is_known(OrderType type) noexcept {
    return static_cast<std::uint8_t>(type) <= static_cast<std::uint8_t>(OrderType::Modify);
}

[[nodiscard]] constexpr bool is_known(Side side) noexcept {
    return static_cast<std::uint8_t>(side) <= static_cast<std::uint8_t>(Side::Sell);
}

[[nodiscard]] constexpr bool is_known(TimeInForce tif) noexcept {
    return static_cast<std::uint8_t>(tif) <= static_cast<std::uint8_t>(TimeInForce::Fok);
}

[[nodiscard]] constexpr bool is_new_order(OrderType type) noexcept {
    return type == OrderType::Limit || type == OrderType::Market;
}

/// Types whose message carries a limit price: the order's, or the new one.
[[nodiscard]] constexpr bool needs_price(OrderType type) noexcept {
    return type == OrderType::Limit || type == OrderType::Modify;
}

// Fields a message type does not use are not checked (SPEC §6.3): a cancel's
// quantity, for example, is ignored.

/// MALFORMED: an unknown enum value, or a required field that is missing.
[[nodiscard]] std::optional<Reason> check_format(const Message& message) {
    if (!is_known(message.type)) {
        return Reason::Malformed;
    }
    if (is_new_order(message.type) &&
        (!is_known(message.side) || !is_known(message.time_in_force))) {
        return Reason::Malformed;
    }
    if (needs_price(message.type) && !message.price) {
        return Reason::Malformed;
    }
    return std::nullopt;
}

/// INVALID_QUANTITY, QTY_NOT_ON_LOT. A cancel carries no quantity.
[[nodiscard]] std::optional<Reason> check_quantity(const Message& message,
                                                   const InstrumentSpec& spec) {
    if (message.type == OrderType::Cancel) {
        return std::nullopt;
    }
    if (message.quantity <= Quantity{0}) {
        return Reason::InvalidQuantity;
    }
    if (message.quantity.value() % spec.lot_size.value() != 0) {
        return Reason::QtyNotOnLot;
    }
    return std::nullopt;
}

/// INVALID_PRICE, PRICE_NOT_ON_TICK, PRICE_OUT_OF_BAND.
[[nodiscard]] std::optional<Reason> check_price(const Message& message,
                                                const InstrumentSpec& spec) {
    if (message.type == OrderType::Market && message.price) {
        return Reason::InvalidPrice; // a market order must not carry a price
    }
    if (!needs_price(message.type)) {
        return std::nullopt;
    }
    // Present (check_format made sure); value_or keeps the access safe.
    const Price price = message.price.value_or(Price{});
    if (price <= Price{0}) {
        return Reason::InvalidPrice;
    }
    // Integer prices make the tick check exact (ADR-0001).
    if (price.value() % spec.tick_size.value() != 0) {
        return Reason::PriceNotOnTick;
    }
    if (price < spec.min_price || price > spec.max_price) {
        return Reason::PriceOutOfBand;
    }
    return std::nullopt;
}

} // namespace

Validator::Validator(std::vector<InstrumentSpec> instruments)
    : instruments_{std::move(instruments)} {}

ValidationResult Validator::validate(const Message& message, const OrderDirectory& live_orders) {
    if (const std::optional<Reason> reason = check(message, live_orders)) {
        return Rejection{.reason = *reason};
    }

    // Accepted: from here on the message counts (see the class comment).
    last_timestamp_ = message.timestamp;

    switch (message.type) {
    case OrderType::Limit:
        used_order_ids_.insert(message.order_id);
        return LimitOrder{
            .timestamp = message.timestamp,
            .order_id = message.order_id,
            .client_id = message.client_id,
            .side = message.side,
            .price = message.price.value_or(Price{}), // present: check() made sure
            .quantity = message.quantity,
            .time_in_force = message.time_in_force,
        };
    case OrderType::Market:
        used_order_ids_.insert(message.order_id);
        return MarketOrder{
            .timestamp = message.timestamp,
            .order_id = message.order_id,
            .client_id = message.client_id,
            .side = message.side,
            .quantity = message.quantity,
            .time_in_force = message.time_in_force,
        };
    case OrderType::Cancel:
        return CancelRequest{.timestamp = message.timestamp, .order_id = message.order_id};
    case OrderType::Modify:
        return ModifyRequest{
            .timestamp = message.timestamp,
            .order_id = message.order_id,
            .price = message.price.value_or(Price{}), // present: check() made sure
            .quantity = message.quantity,
        };
    }
    return Rejection{.reason = Reason::Malformed}; // unreachable: check() rejects unknown types
}

std::optional<Reason> Validator::check(const Message& message,
                                       const OrderDirectory& live_orders) const {
    // The checks run in the order of the SPEC §5.3 table, and the first failure
    // wins. Each helper covers a group of consecutive rows of that table.
    if (const auto reason = check_format(message)) {
        return reason;
    }
    if (message.instrument.value() >= instruments_.size()) {
        return Reason::UnknownSymbol;
    }
    const InstrumentSpec& spec = instruments_.at(message.instrument.value());

    if (const auto reason = check_order_identity(message, live_orders)) {
        return reason;
    }
    if (const auto reason = check_quantity(message, spec)) {
        return reason;
    }
    if (const auto reason = check_price(message, spec)) {
        return reason;
    }
    // INVALID_TIF: a market order cannot rest, so it cannot be GTC (FR-7).
    if (message.type == OrderType::Market && message.time_in_force == TimeInForce::Gtc) {
        return Reason::InvalidTif;
    }
    // TIMESTAMP_REGRESSION: equal timestamps are fine; going back is not.
    if (last_timestamp_ && message.timestamp < *last_timestamp_) {
        return Reason::TimestampRegression;
    }
    return std::nullopt;
}

std::optional<Reason> Validator::check_order_identity(const Message& message,
                                                      const OrderDirectory& live_orders) const {
    // DUPLICATE_ORDER_ID: only new orders claim an ID.
    if (is_new_order(message.type)) {
        if (used_order_ids_.contains(message.order_id)) {
            return Reason::DuplicateOrderId;
        }
        return std::nullopt;
    }
    // UNKNOWN_ORDER, NOT_OWNER: cancels and modifies target a live order.
    const std::optional<ClientId> owner =
        live_orders.owner_of(message.instrument, message.order_id);
    if (!owner) {
        return Reason::UnknownOrder;
    }
    if (*owner != message.client_id) {
        return Reason::NotOwner;
    }
    return std::nullopt;
}

} // namespace matching_engine
