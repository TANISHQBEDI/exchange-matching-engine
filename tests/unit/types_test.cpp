// Tests for the core value types and enums (SPEC §5, §6.1, §6.4, §7.1).
//
// Two kinds of checks live in this file:
//
//  1. static_assert(...) — checked by the COMPILER. If one fails, the build fails.
//     Used for properties of the *types themselves*: size, conversions, which
//     operators exist. These are design guarantees, so we want them enforced
//     before the program can even run.
//
//  2. TEST(...) with EXPECT_* — checked when the test binary RUNS. Used for
//     behaviour: what a value holds, what an operator returns.

#include "matching_engine/types.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <type_traits>

namespace mx = matching_engine;

// ---------------------------------------------------------------------------
// Helper "concepts" (C++20) that ask the compiler: does this expression compile?
// We need them to test that some operations are deliberately NOT available,
// e.g. adding two OrderIds. A failed requirement inside a concept just yields
// `false` instead of a compile error, which is exactly what we want to test.
// ---------------------------------------------------------------------------
namespace {

template <typename T>
concept Addable = requires(T a, T b) { a + b; };

template <typename T>
concept Subtractable = requires(T a, T b) { a - b; };

template <typename T, typename U>
concept AddableWith = requires(T a, U b) { a + b; };

template <typename T, typename U>
concept ComparableWith = requires(T a, U b) { a == b; };

} // namespace

// ===========================================================================
// Price — fixed-point integer, 1/10,000 units (SPEC §6.1, ADR-0001)
// ===========================================================================

// The scale is part of the public contract: "100.25" is stored as 1'002'500.
static_assert(mx::kPriceScale == 10'000);

// Zero-cost abstraction: the wrapper must be exactly as big and as cheap to copy
// as the raw integer inside it. If this fails, the strong type has overhead.
static_assert(sizeof(mx::Price) == sizeof(std::int64_t));
static_assert(std::is_trivially_copyable_v<mx::Price>);

// Strong typing (Core Guidelines I.4, C.46):
// `Price p = 5;` must NOT compile — the constructor has to be `explicit`...
static_assert(!std::is_convertible_v<std::int64_t, mx::Price>);
// ...but writing it out explicitly is fine: `Price p{5};`
static_assert(std::is_constructible_v<mx::Price, std::int64_t>);
// ...and a Price must not silently turn back into a number either.
static_assert(!std::is_convertible_v<mx::Price, std::int64_t>);

// Adding two prices has no meaning in matching, so it should not compile.
static_assert(!Addable<mx::Price>);

// Everything should be usable at compile time (constexpr).
static_assert(mx::Price{42}.value() == 42);

TEST(Price, DefaultConstructsToZero) {
    // ES.20: always initialize. A default-constructed Price must not hold garbage.
    constexpr mx::Price price{};
    EXPECT_EQ(price.value(), 0);
}

TEST(Price, StoresFixedPointValue) {
    // 100.25 at a scale of 10,000.
    constexpr mx::Price price{1'002'500};
    EXPECT_EQ(price.value(), 1'002'500);
}

TEST(Price, SupportsNegativeValuesSoValidationCanRejectThem) {
    // Prices are signed on purpose (SPEC §6.1): a negative input must be
    // representable so the validator can reject it with INVALID_PRICE.
    constexpr mx::Price price{-100};
    EXPECT_EQ(price.value(), -100);
}

TEST(Price, ComparesByValue) {
    // The order book sorts by price, so all six comparisons must work.
    constexpr mx::Price low{1'000'000};
    constexpr mx::Price high{1'005'000};

    EXPECT_LT(low, high);
    EXPECT_LE(low, high);
    EXPECT_GT(high, low);
    EXPECT_GE(high, low);
    EXPECT_NE(low, high);
    EXPECT_EQ(low, mx::Price{1'000'000});
}

// ===========================================================================
// Quantity — signed whole units (SPEC §6.1)
// ===========================================================================

static_assert(sizeof(mx::Quantity) == sizeof(std::int64_t));
static_assert(std::is_trivially_copyable_v<mx::Quantity>);
static_assert(!std::is_convertible_v<std::int64_t, mx::Quantity>);
static_assert(std::is_constructible_v<mx::Quantity, std::int64_t>);
static_assert(!std::is_convertible_v<mx::Quantity, std::int64_t>);

// Unlike prices, quantities DO need arithmetic: fills reduce remaining quantity,
// and price levels add up the quantity of their orders.
static_assert(Addable<mx::Quantity>);
static_assert(Subtractable<mx::Quantity>);

TEST(Quantity, DefaultConstructsToZero) {
    constexpr mx::Quantity qty{};
    EXPECT_EQ(qty.value(), 0);
}

TEST(Quantity, SupportsNegativeValuesSoValidationCanRejectThem) {
    // SPEC §5.3: "zero or negative quantities" must be rejected, so a negative
    // quantity has to be representable in the first place.
    constexpr mx::Quantity qty{-5};
    EXPECT_EQ(qty.value(), -5);
}

TEST(Quantity, AddsAndSubtracts) {
    constexpr mx::Quantity a{300};
    constexpr mx::Quantity b{200};

    EXPECT_EQ(a + b, mx::Quantity{500});
    EXPECT_EQ(a - b, mx::Quantity{100});
}

TEST(Quantity, CompoundAssignmentModifiesInPlace) {
    // Typical use during matching: resting.remaining -= fill_qty;
    mx::Quantity remaining{250};

    remaining -= mx::Quantity{200};
    EXPECT_EQ(remaining, mx::Quantity{50});

    remaining += mx::Quantity{25};
    EXPECT_EQ(remaining, mx::Quantity{75});
}

TEST(Quantity, ComparesByValue) {
    EXPECT_LT(mx::Quantity{1}, mx::Quantity{2});
    EXPECT_GT(mx::Quantity{2}, mx::Quantity{1});
    EXPECT_EQ(mx::Quantity{7}, mx::Quantity{7});
}

// ===========================================================================
// Identifiers — OrderId, ClientId (SPEC §6.3, §6.4)
// ===========================================================================

static_assert(sizeof(mx::OrderId) == sizeof(std::uint64_t));
static_assert(sizeof(mx::ClientId) == sizeof(std::uint64_t));
static_assert(std::is_trivially_copyable_v<mx::OrderId>);
static_assert(std::is_trivially_copyable_v<mx::ClientId>);
static_assert(!std::is_convertible_v<std::uint64_t, mx::OrderId>);
static_assert(!std::is_convertible_v<std::uint64_t, mx::ClientId>);

// IDs are labels, not numbers: arithmetic on them is meaningless.
static_assert(!Addable<mx::OrderId>);
static_assert(!Addable<mx::ClientId>);

// THE reason strong types exist: mixing up two IDs must be a compile error.
// With plain uint64_t, `cancel(client_id, order_id)` (swapped) would compile
// and silently cancel the wrong order.
static_assert(!std::is_convertible_v<mx::OrderId, mx::ClientId>);
static_assert(!std::is_convertible_v<mx::ClientId, mx::OrderId>);
static_assert(!ComparableWith<mx::OrderId, mx::ClientId>);

TEST(OrderId, StoresValueAndComparesForEquality) {
    constexpr mx::OrderId id{9};
    EXPECT_EQ(id.value(), 9U);
    EXPECT_EQ(id, mx::OrderId{9});
    EXPECT_NE(id, mx::OrderId{10});
}

TEST(OrderId, IsOrderedSoItCanBeUsedAsASortedKey) {
    // Lets OrderId be a key in std::map / std::set.
    EXPECT_LT(mx::OrderId{1}, mx::OrderId{2});
}

TEST(ClientId, StoresValueAndComparesForEquality) {
    constexpr mx::ClientId id{42};
    EXPECT_EQ(id.value(), 42U);
    EXPECT_EQ(id, mx::ClientId{42});
    EXPECT_NE(id, mx::ClientId{17});
}

// ===========================================================================
// Timestamp — nanoseconds, copied from input, never read from a clock (SPEC §8.1)
// ===========================================================================

static_assert(sizeof(mx::Timestamp) == sizeof(std::uint64_t));
static_assert(!std::is_convertible_v<std::uint64_t, mx::Timestamp>);
static_assert(!Addable<mx::Timestamp>);

TEST(Timestamp, StoresNanosecondsAndIsOrdered) {
    // Ordering is needed for the TIMESTAMP_REGRESSION check (SPEC §5.3).
    constexpr mx::Timestamp earlier{1'000};
    constexpr mx::Timestamp later{1'005};

    EXPECT_EQ(earlier.value(), 1'000U);
    EXPECT_LT(earlier, later);
}

TEST(Timestamp, SupportsAllComparisons) {
    // Every strong type must support the full set of comparisons consistently.
    constexpr mx::Timestamp earlier{1'000};
    constexpr mx::Timestamp later{1'005};

    EXPECT_EQ(earlier, mx::Timestamp{1'000});
    EXPECT_NE(earlier, later);
    EXPECT_LE(earlier, later);
    EXPECT_LE(earlier, mx::Timestamp{1'000});
    EXPECT_GT(later, earlier);
    EXPECT_GE(later, earlier);
}

// ===========================================================================
// InstrumentId — index of an instrument in the config (SPEC §6.2, §6.4)
// ===========================================================================

// The binary record stores the instrument as a 2-byte index (SPEC §6.4).
// Text symbols like "ACME" are translated to this ID at the I/O edge, so the
// matching core never compares strings.
static_assert(sizeof(mx::InstrumentId) == sizeof(std::uint16_t));
static_assert(std::is_trivially_copyable_v<mx::InstrumentId>);
static_assert(!std::is_convertible_v<std::uint16_t, mx::InstrumentId>);
static_assert(!Addable<mx::InstrumentId>);

TEST(InstrumentId, StoresIndexAndComparesForEquality) {
    constexpr mx::InstrumentId acme{0};
    constexpr mx::InstrumentId globx{1};

    EXPECT_EQ(acme.value(), 0U);
    EXPECT_EQ(acme, mx::InstrumentId{0});
    EXPECT_NE(acme, globx);
}

// ===========================================================================
// SequenceNumber and TradeId — assigned by the engine (SPEC §7, §11.1)
// ===========================================================================

// `seq` orders every output record across all files; `trade_id` numbers trades.
// Both are counters the engine hands out, so they are distinct from each other
// and from the client-supplied IDs.
static_assert(sizeof(mx::SequenceNumber) == sizeof(std::uint64_t));
static_assert(sizeof(mx::TradeId) == sizeof(std::uint64_t));
static_assert(!std::is_convertible_v<std::uint64_t, mx::SequenceNumber>);
static_assert(!std::is_convertible_v<std::uint64_t, mx::TradeId>);
static_assert(!ComparableWith<mx::SequenceNumber, mx::TradeId>);
static_assert(!ComparableWith<mx::TradeId, mx::OrderId>);

TEST(SequenceNumber, IsOrdered) {
    EXPECT_LT(mx::SequenceNumber{1}, mx::SequenceNumber{2});
    EXPECT_EQ(mx::SequenceNumber{7}.value(), 7U);
}

TEST(TradeId, StoresValueAndComparesForEquality) {
    EXPECT_EQ(mx::TradeId{1}, mx::TradeId{1});
    EXPECT_NE(mx::TradeId{1}, mx::TradeId{2});
}

// ===========================================================================
// Types must not mix with each other
// ===========================================================================

static_assert(!std::is_convertible_v<mx::Price, mx::Quantity>);
static_assert(!std::is_convertible_v<mx::Quantity, mx::Price>);
static_assert(!AddableWith<mx::Price, mx::Quantity>);

// ===========================================================================
// Enums — scoped, one byte, values fixed by the binary format (SPEC §6.4)
// ===========================================================================

// Enum.3: `enum class`, so enumerators don't leak into the surrounding scope and
// don't implicitly convert to int.
static_assert(!std::is_convertible_v<mx::Side, int>);
static_assert(!std::is_convertible_v<mx::OrderType, int>);
static_assert(!std::is_convertible_v<mx::TimeInForce, int>);

// The binary record stores each of these in a single byte (SPEC §6.4).
static_assert(std::is_same_v<std::underlying_type_t<mx::Side>, std::uint8_t>);
static_assert(std::is_same_v<std::underlying_type_t<mx::OrderType>, std::uint8_t>);
static_assert(std::is_same_v<std::underlying_type_t<mx::TimeInForce>, std::uint8_t>);

// The numeric values are part of the binary file format and must never change,
// or old files would be decoded wrongly.
static_assert(static_cast<std::uint8_t>(mx::OrderType::Limit) == 0);
static_assert(static_cast<std::uint8_t>(mx::OrderType::Market) == 1);
static_assert(static_cast<std::uint8_t>(mx::OrderType::Cancel) == 2);
static_assert(static_cast<std::uint8_t>(mx::OrderType::Modify) == 3);

static_assert(static_cast<std::uint8_t>(mx::Side::Buy) == 0);
static_assert(static_cast<std::uint8_t>(mx::Side::Sell) == 1);

static_assert(static_cast<std::uint8_t>(mx::TimeInForce::Gtc) == 0);
static_assert(static_cast<std::uint8_t>(mx::TimeInForce::Ioc) == 1);
static_assert(static_cast<std::uint8_t>(mx::TimeInForce::Fok) == 2);

TEST(Side, OppositeSideIsTheOneAnOrderMatchesAgainst) {
    // A buy order matches against the sell side of the book, and vice versa.
    EXPECT_EQ(mx::opposite(mx::Side::Buy), mx::Side::Sell);
    EXPECT_EQ(mx::opposite(mx::Side::Sell), mx::Side::Buy);
}

static_assert(mx::opposite(mx::Side::Buy) == mx::Side::Sell); // constexpr too

// Execution statuses (SPEC §7.1). Not in the binary format, so only existence
// and distinctness are tested — this fails to compile if one is missing.
TEST(ExecStatus, HasAllStatusesFromTheSpec) {
    constexpr std::array all{
        mx::ExecStatus::Accepted, mx::ExecStatus::Rejected,  mx::ExecStatus::PartiallyFilled,
        mx::ExecStatus::Filled,   mx::ExecStatus::Cancelled, mx::ExecStatus::Modified,
    };
    EXPECT_EQ(all.size(), 6U);
}

// Reject and cancel reasons (SPEC §5.3, §7.1) share one enum, because both go
// in the same `reason` column. `None` is used for events without a reason.
TEST(Reason, HasAllReasonCodesFromTheSpec) {
    constexpr std::array all{
        mx::Reason::None,
        // Rejections (SPEC §5.3), in validation order
        mx::Reason::Malformed,
        mx::Reason::UnknownSymbol,
        mx::Reason::DuplicateOrderId,
        mx::Reason::UnknownOrder,
        mx::Reason::NotOwner,
        mx::Reason::InvalidQuantity,
        mx::Reason::QtyNotOnLot,
        mx::Reason::InvalidPrice,
        mx::Reason::PriceNotOnTick,
        mx::Reason::PriceOutOfBand,
        mx::Reason::InvalidTif,
        mx::Reason::TimestampRegression,
        // Cancellations (SPEC §7.1)
        mx::Reason::ClientRequest,
        mx::Reason::IocRemainder,
        mx::Reason::FokUnfillable,
        mx::Reason::NoLiquidity,
    };
    EXPECT_EQ(all.size(), 17U);
}
