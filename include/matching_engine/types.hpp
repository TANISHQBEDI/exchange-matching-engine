/// @file
/// @brief Core value types and enumerations shared by every part of the engine.
///
/// All quantities that cross an API boundary use the strong types defined here
/// instead of raw integers, so mixing them up (for example passing a ClientId
/// where an OrderId is expected) is a compile-time error (Core Guidelines I.4).
/// See SPEC §6.1 for the numeric representation and ADR-0001 for the rationale
/// behind fixed-point prices.

#ifndef MATCHING_ENGINE_TYPES_HPP
#define MATCHING_ENGINE_TYPES_HPP

#include <compare>
#include <cstdint>

namespace matching_engine {

/// Number of price units per whole currency unit: prices carry 4 implied decimals,
/// so `100.25` is stored as `1'002'500` (SPEC §6.1, ADR-0001).
inline constexpr std::int64_t kPriceScale = 10'000;

// ---------------------------------------------------------------------------
// Strong types
// ---------------------------------------------------------------------------

/// @brief A distinct, zero-overhead wrapper around a single integer.
///
/// Each instantiation with a different @p Tag is a separate type, even when the
/// underlying @p Rep is the same. `OrderId` and `ClientId` both wrap
/// `std::uint64_t`, yet cannot be compared, converted or assigned to each other.
///
/// Supports construction, read access and the six comparison operators only.
/// Arithmetic is intentionally absent: adding two prices or two IDs has no
/// meaning in this domain.
///
/// @tparam Tag An empty, otherwise unused type that makes the instantiation unique.
/// @tparam Rep The underlying integer type.
template <typename Tag, typename Rep>
class StrongValue {
public:
    /// Constructs a zero value.
    constexpr StrongValue() noexcept = default;

    /// Constructs from a raw integer. `explicit` so that `Price p = 5;` does not
    /// compile; the conversion must be written out as `Price p{5};` (C.46).
    constexpr explicit StrongValue(Rep value) noexcept
        : value_{value} {}

    /// @return The underlying integer.
    [[nodiscard]] constexpr Rep value() const noexcept { return value_; }

    /// Generates `==`, `!=`, `<`, `<=`, `>` and `>=` by comparing the underlying value.
    constexpr auto operator<=>(const StrongValue&) const noexcept = default;

private:
    Rep value_{};
};

/// Limit price in fixed-point units of 1/kPriceScale. Signed so that invalid
/// negative input can be represented and then rejected by validation (SPEC §5.3).
using Price = StrongValue<struct PriceTag, std::int64_t>;

/// Client-assigned order identifier, unique across all instruments (SPEC §5.1, FR-10).
using OrderId = StrongValue<struct OrderIdTag, std::uint64_t>;

/// Identifier of the client (trader or bot) that owns an order.
using ClientId = StrongValue<struct ClientIdTag, std::uint64_t>;

/// Event time in nanoseconds, copied from the input. The engine never reads a
/// clock itself, which keeps replays deterministic (SPEC §8.1).
using Timestamp = StrongValue<struct TimestampTag, std::uint64_t>;

/// Index of an instrument in the instrument config (SPEC §6.2). Input adapters
/// resolve symbols to IDs once, so the engine never compares strings.
using InstrumentId = StrongValue<struct InstrumentIdTag, std::uint16_t>;

/// Global output counter, starting at 1 and shared by all event streams, so the
/// streams can be merged back into the exact order they were produced (SPEC §7, §8.2).
using SequenceNumber = StrongValue<struct SequenceNumberTag, std::uint64_t>;

/// Engine-assigned trade identifier: a global counter starting at 1 (SPEC §7.2).
using TradeId = StrongValue<struct TradeIdTag, std::uint64_t>;

/// @brief A number of shares (or contracts), in whole units.
///
/// Unlike the other strong types, quantities support addition and subtraction:
/// fills reduce an order's remaining quantity and price levels sum the
/// quantities of their orders. Signed so that invalid negative input can be
/// represented and rejected (SPEC §5.3).
class Quantity {
public:
    /// Constructs a zero quantity.
    constexpr Quantity() noexcept = default;

    /// Constructs from a raw integer. `explicit` for the same reason as StrongValue.
    constexpr explicit Quantity(std::int64_t value) noexcept
        : value_{value} {}

    /// @return The underlying integer.
    [[nodiscard]] constexpr std::int64_t value() const noexcept { return value_; }

    /// @return The sum of both quantities. Neither operand is modified.
    constexpr Quantity operator+(const Quantity& other) const noexcept {
        return Quantity(value() + other.value());
    }

    /// Adds @p other to this quantity in place.
    /// @return `*this`, so that assignments can be chained like built-in types.
    constexpr Quantity& operator+=(const Quantity& other) noexcept {
        value_ += other.value();
        return *this;
    }

    /// @return The difference of both quantities. Neither operand is modified.
    constexpr Quantity operator-(const Quantity& other) const noexcept {
        return Quantity(value() - other.value());
    }

    /// Subtracts @p other from this quantity in place.
    /// @return `*this`, so that assignments can be chained like built-in types.
    constexpr Quantity& operator-=(const Quantity& other) noexcept {
        value_ -= other.value();
        return *this;
    }

    /// Generates `==`, `!=`, `<`, `<=`, `>` and `>=` by comparing the underlying value.
    constexpr auto operator<=>(const Quantity&) const noexcept = default;

private:
    std::int64_t value_{};
};

// ---------------------------------------------------------------------------
// Enumerations
//
// Enumerators with explicit values are part of the binary input format
// (SPEC §6.4). They must never be renumbered, or existing files would be
// decoded incorrectly. Each is stored in one byte.
// ---------------------------------------------------------------------------

/// Which side of the book an order is on.
enum class Side : std::uint8_t { Buy = 0, Sell = 1 };

/// @return The side an order on @p side trades against: buys match sells and vice versa.
[[nodiscard]] constexpr Side opposite(Side side) noexcept {
    return side == Side::Buy ? Side::Sell : Side::Buy;
}

/// The action an input message requests (SPEC §2.1, §6.3).
enum class OrderType : std::uint8_t {
    Limit = 0,  ///< Trade at the given price or better; may rest on the book.
    Market = 1, ///< Trade immediately at any available price; never rests.
    Cancel = 2, ///< Remove a resting order.
    Modify = 3, ///< Change the price and/or quantity of a resting order (SPEC §5.2).
};

/// How long an order stays active (SPEC §2.1).
enum class TimeInForce : std::uint8_t {
    Gtc = 0, ///< Good Till Cancelled: the unfilled remainder rests on the book.
    Ioc = 1, ///< Immediate Or Cancel: fill what is possible now, cancel the rest.
    Fok = 2, ///< Fill Or Kill: fill the entire quantity now, or nothing at all.
};

/// Outcome reported in an execution report (SPEC §7.1).
enum class ExecStatus : std::uint8_t {
    Accepted,        ///< Passed validation and entered the engine.
    Rejected,        ///< Failed validation; had no effect (see Reason).
    PartiallyFilled, ///< Traded part of its quantity; the rest is still open.
    Filled,          ///< Traded its entire quantity. Terminal.
    Cancelled,       ///< Removed before fully filling (see Reason). Terminal.
    Modified,        ///< A modify request was applied.
};

/// Why an order was rejected or cancelled. Rejection reasons are listed in the
/// order validation checks them (SPEC §5.3); the first failing check wins.
enum class Reason : std::uint8_t {
    None, ///< The event carries no reason.

    // Rejections (SPEC §5.3)
    Malformed,           ///< The message could not be parsed.
    UnknownSymbol,       ///< The symbol is not in the instrument config.
    DuplicateOrderId,    ///< A new order reused an order ID seen earlier in the session.
    UnknownOrder,        ///< Cancel/modify targets an ID that is not live.
    NotOwner,            ///< Cancel/modify sent by a different client than the owner.
    InvalidQuantity,     ///< Quantity is zero or negative.
    QtyNotOnLot,         ///< Quantity is not a multiple of the lot size.
    InvalidPrice,        ///< Non-positive limit price, or a price on a market order.
    PriceNotOnTick,      ///< Price is not a multiple of the tick size.
    PriceOutOfBand,      ///< Price is outside the instrument's allowed band.
    InvalidTif,          ///< Time in force not allowed for this order type (market + GTC).
    TimestampRegression, ///< Timestamp is earlier than the previous message's.

    // Cancellations (SPEC §7.1)
    ClientRequest, ///< The client sent a cancel.
    IocRemainder,  ///< Unfilled remainder of an IOC order.
    FokUnfillable, ///< A FOK order could not be filled completely.
    NoLiquidity,   ///< A market order found nothing left to trade against.
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_TYPES_HPP
