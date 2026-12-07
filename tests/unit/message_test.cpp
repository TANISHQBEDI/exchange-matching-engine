// Tests for the input message type (SPEC §6.3).
//
// A Message is one row of the order file, already decoded into typed fields.
// It is plain data: no behaviour, no invariants. Deciding which fields matter
// for which message type is the validator's job (SPEC §5.3), not Message's.

#include "matching_engine/message.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <type_traits>

namespace mx = matching_engine;

// ---------------------------------------------------------------------------
// Type properties
// ---------------------------------------------------------------------------

// An aggregate is a struct with public fields and no user-written constructors.
// That lets us build one with designated initializers: Message{.type = ..., ...}.
static_assert(std::is_aggregate_v<mx::Message>);

// Messages are copied into queues and buffers on the hot path. Trivially
// copyable means a copy is a plain memory copy: no allocation, no constructor
// logic. That rules out std::string, std::vector and similar members.
static_assert(std::is_trivially_copyable_v<mx::Message>);

// The price is optional (see the MarketOrderHasNoPrice test below).
static_assert(std::is_same_v<decltype(mx::Message::price), std::optional<mx::Price>>);

// ---------------------------------------------------------------------------
// Construction
//
// Designated initializers (C++20) must list fields in the same order as they
// are declared in the struct. The tests use the column order of the CSV format
// in SPEC §6.3, so declare the fields in that order:
//   timestamp, type, order_id, instrument, side, price, quantity,
//   time_in_force, client_id
// ---------------------------------------------------------------------------

TEST(Message, DefaultConstructedMessageHasNoPriceAndZeroQuantity) {
    // ES.20: every field has a default, so a default-constructed Message never
    // holds garbage.
    const mx::Message msg{};

    EXPECT_EQ(msg.price, std::nullopt);
    EXPECT_EQ(msg.quantity, mx::Quantity{0});
    EXPECT_EQ(msg.order_id, mx::OrderId{0});
}

TEST(Message, LimitOrderCarriesAllFields) {
    // CSV row: 1000,LIMIT,9,ACME,BUY,100.50,250,GTC,42  (ACME is instrument 0)
    const mx::Message msg{
        .timestamp = mx::Timestamp{1'000},
        .type = mx::OrderType::Limit,
        .order_id = mx::OrderId{9},
        .instrument = mx::InstrumentId{0},
        .side = mx::Side::Buy,
        .price = mx::Price{1'005'000},
        .quantity = mx::Quantity{250},
        .time_in_force = mx::TimeInForce::Gtc,
        .client_id = mx::ClientId{42},
    };

    EXPECT_EQ(msg.timestamp, mx::Timestamp{1'000});
    EXPECT_EQ(msg.type, mx::OrderType::Limit);
    EXPECT_EQ(msg.order_id, mx::OrderId{9});
    EXPECT_EQ(msg.instrument, mx::InstrumentId{0});
    EXPECT_EQ(msg.side, mx::Side::Buy);
    EXPECT_EQ(msg.price, std::optional{mx::Price{1'005'000}});
    EXPECT_EQ(msg.quantity, mx::Quantity{250});
    EXPECT_EQ(msg.time_in_force, mx::TimeInForce::Gtc);
    EXPECT_EQ(msg.client_id, mx::ClientId{42});
}

TEST(Message, MarketOrderHasNoPrice) {
    // CSV row: 1010,MARKET,3,ACME,BUY,,150,IOC,42  <- price column is empty.
    // A market order trades at whatever the resting orders ask, so it has no
    // price of its own. "No price" must be distinguishable from "price 0",
    // because a price of 0 on a LIMIT order is invalid (INVALID_PRICE, SPEC §5.3).
    const mx::Message msg{
        .timestamp = mx::Timestamp{1'010},
        .type = mx::OrderType::Market,
        .order_id = mx::OrderId{3},
        .instrument = mx::InstrumentId{0},
        .side = mx::Side::Buy,
        .price = std::nullopt,
        .quantity = mx::Quantity{150},
        .time_in_force = mx::TimeInForce::Ioc,
        .client_id = mx::ClientId{42},
    };

    EXPECT_FALSE(msg.price.has_value());
    EXPECT_NE(msg.price, std::optional{mx::Price{0}});
}

TEST(Message, CancelNeedsOnlyTheTargetOrderAndOwner) {
    // CSV row: 1020,CANCEL,1,ACME,,,,,11
    // Fields left out of a designated initializer take their default values.
    const mx::Message msg{
        .timestamp = mx::Timestamp{1'020},
        .type = mx::OrderType::Cancel,
        .order_id = mx::OrderId{1},
        .instrument = mx::InstrumentId{0},
        .client_id = mx::ClientId{11},
    };

    EXPECT_EQ(msg.type, mx::OrderType::Cancel);
    EXPECT_EQ(msg.order_id, mx::OrderId{1});
    EXPECT_EQ(msg.price, std::nullopt);
    EXPECT_EQ(msg.quantity, mx::Quantity{0});
}

TEST(Message, ModifyCarriesNewPriceAndQuantity) {
    // CSV row: 1015,MODIFY,2,ACME,,100.40,50,,17  (SPEC §5.2)
    const mx::Message msg{
        .timestamp = mx::Timestamp{1'015},
        .type = mx::OrderType::Modify,
        .order_id = mx::OrderId{2},
        .instrument = mx::InstrumentId{0},
        .price = mx::Price{1'004'000},
        .quantity = mx::Quantity{50},
        .client_id = mx::ClientId{17},
    };

    EXPECT_EQ(msg.price, std::optional{mx::Price{1'004'000}});
    EXPECT_EQ(msg.quantity, mx::Quantity{50});
}

TEST(Message, CopiesAreIndependent) {
    // Value semantics: copying a message gives a separate object.
    mx::Message original{.quantity = mx::Quantity{100}};
    const mx::Message copy = original;

    original.quantity = mx::Quantity{1};

    EXPECT_EQ(copy.quantity, mx::Quantity{100});
}
