// Tests for Validator (SPEC §5.3): every reason code, the fixed check order,
// and the rule that a rejected message has no other effect.

#include "matching_engine/message.hpp"
#include "matching_engine/order_book.hpp"
#include "matching_engine/price.hpp"
#include "matching_engine/validator.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>

#include "printers.hpp"

namespace mx = matching_engine;

namespace {

constexpr mx::InstrumentId kAcme{0};
constexpr mx::InstrumentId kGlobx{1};

mx::Price px(std::string_view text) {
    const auto parsed = mx::parse_price(text);
    if (!parsed) {
        ADD_FAILURE() << "bad price literal in test: " << text;
        return mx::Price{};
    }
    return *parsed;
}

/// Test config. ACME: tick 0.01, lot 1, band 1.00 – 10000.00.
///              GLOBX: tick 0.05, lot 100, band 0.05 – 5000.00.
std::vector<mx::InstrumentSpec> test_instruments() {
    return {
        mx::InstrumentSpec{
            .tick_size = px("0.01"),
            .lot_size = mx::Quantity{1},
            .min_price = px("1.00"),
            .max_price = px("10000.00"),
        },
        mx::InstrumentSpec{
            .tick_size = px("0.05"),
            .lot_size = mx::Quantity{100},
            .min_price = px("0.05"),
            .max_price = px("5000.00"),
        },
    };
}

/// An enum holding a value that matches none of its enumerators, as a corrupt
/// binary record would produce. Legal C++ (the value fits the underlying type),
/// and exactly what the MALFORMED tests need.
template <typename Enum>
Enum out_of_range(std::uint8_t raw) {
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): deliberate
    return static_cast<Enum>(raw);
}

/// A fake OrderDirectory: the test decides which orders are live.
class FakeDirectory final : public mx::OrderDirectory {
public:
    void add(mx::InstrumentId instrument, std::uint64_t order_id, std::uint64_t owner) {
        live_[{instrument, mx::OrderId{order_id}}] = mx::ClientId{owner};
    }

    [[nodiscard]] std::optional<mx::ClientId> owner_of(mx::InstrumentId instrument,
                                                       mx::OrderId order_id) const override {
        const auto found = live_.find({instrument, order_id});
        if (found == live_.end()) {
            return std::nullopt;
        }
        return found->second;
    }

private:
    std::map<std::pair<mx::InstrumentId, mx::OrderId>, mx::ClientId> live_;
};

// Valid messages of each type. Tests copy one and break a single field, so
// each test shows exactly which field causes the rejection.

mx::Message valid_limit(std::uint64_t id = 1) {
    return mx::Message{
        .timestamp = mx::Timestamp{1'000},
        .type = mx::OrderType::Limit,
        .order_id = mx::OrderId{id},
        .instrument = kAcme,
        .side = mx::Side::Buy,
        .price = px("100.50"),
        .quantity = mx::Quantity{250},
        .time_in_force = mx::TimeInForce::Gtc,
        .client_id = mx::ClientId{42},
    };
}

mx::Message valid_market(std::uint64_t id = 2) {
    return mx::Message{
        .timestamp = mx::Timestamp{1'000},
        .type = mx::OrderType::Market,
        .order_id = mx::OrderId{id},
        .instrument = kAcme,
        .side = mx::Side::Sell,
        .price = std::nullopt,
        .quantity = mx::Quantity{150},
        .time_in_force = mx::TimeInForce::Ioc,
        .client_id = mx::ClientId{42},
    };
}

/// Targets live order 7 of client 17 (see the fixture).
mx::Message valid_cancel() {
    return mx::Message{
        .timestamp = mx::Timestamp{1'000},
        .type = mx::OrderType::Cancel,
        .order_id = mx::OrderId{7},
        .instrument = kAcme,
        .client_id = mx::ClientId{17},
    };
}

/// Targets live order 7 of client 17 (see the fixture).
mx::Message valid_modify() {
    return mx::Message{
        .timestamp = mx::Timestamp{1'000},
        .type = mx::OrderType::Modify,
        .order_id = mx::OrderId{7},
        .instrument = kAcme,
        .price = px("100.40"),
        .quantity = mx::Quantity{50},
        .client_id = mx::ClientId{17},
    };
}

class ValidatorTest : public ::testing::Test {
public:
    ValidatorTest() { live.add(kAcme, 7, 17); }

    mx::Validator validator{test_instruments()};
    FakeDirectory live;

    /// Validates @p message and returns the rejection reason, or nullopt if accepted.
    std::optional<mx::Reason> reason_for(const mx::Message& message) {
        const mx::ValidationResult result = validator.validate(message, live);
        if (const auto* rejection = std::get_if<mx::Rejection>(&result)) {
            return rejection->reason;
        }
        return std::nullopt;
    }
};

} // namespace

// ---------------------------------------------------------------------------
// Accepted messages become the matching validated request
// ---------------------------------------------------------------------------

TEST_F(ValidatorTest, AcceptsAValidLimitOrderAndCopiesEveryField) {
    const mx::ValidationResult expected = mx::LimitOrder{
        .timestamp = mx::Timestamp{1'000},
        .order_id = mx::OrderId{1},
        .client_id = mx::ClientId{42},
        .side = mx::Side::Buy,
        .price = px("100.50"),
        .quantity = mx::Quantity{250},
        .time_in_force = mx::TimeInForce::Gtc,
    };

    EXPECT_EQ(validator.validate(valid_limit(), live), expected);
}

TEST_F(ValidatorTest, AcceptsAValidMarketOrder) {
    const mx::ValidationResult expected = mx::MarketOrder{
        .timestamp = mx::Timestamp{1'000},
        .order_id = mx::OrderId{2},
        .client_id = mx::ClientId{42},
        .side = mx::Side::Sell,
        .quantity = mx::Quantity{150},
        .time_in_force = mx::TimeInForce::Ioc,
    };

    EXPECT_EQ(validator.validate(valid_market(), live), expected);
}

TEST_F(ValidatorTest, AcceptsACancelOfTheSendersOwnLiveOrder) {
    const mx::ValidationResult expected = mx::CancelRequest{
        .timestamp = mx::Timestamp{1'000},
        .order_id = mx::OrderId{7},
    };

    EXPECT_EQ(validator.validate(valid_cancel(), live), expected);
}

TEST_F(ValidatorTest, AcceptsAModifyWithTheNewPriceAndQuantity) {
    const mx::ValidationResult expected = mx::ModifyRequest{
        .timestamp = mx::Timestamp{1'000},
        .order_id = mx::OrderId{7},
        .price = px("100.40"),
        .quantity = mx::Quantity{50},
    };

    EXPECT_EQ(validator.validate(valid_modify(), live), expected);
}

TEST_F(ValidatorTest, IgnoresFieldsACancelDoesNotUse) {
    // SPEC §6.3: a cancel's side, price, quantity and TIF are not used, so
    // garbage there must not cause a rejection.
    mx::Message cancel = valid_cancel();
    cancel.quantity = mx::Quantity{-5};
    cancel.price = px("0.0001");
    cancel.time_in_force = out_of_range<mx::TimeInForce>(9);

    EXPECT_EQ(reason_for(cancel), std::nullopt);
}

// ---------------------------------------------------------------------------
// One test per reason code, in the order of the SPEC §5.3 table
// ---------------------------------------------------------------------------

TEST_F(ValidatorTest, MalformedForAnUnknownMessageType) {
    mx::Message message = valid_limit();
    message.type = out_of_range<mx::OrderType>(9); // e.g. a corrupt binary record

    EXPECT_EQ(reason_for(message), mx::Reason::Malformed);
}

TEST_F(ValidatorTest, MalformedForAnUnknownSideOrTimeInForceOnANewOrder) {
    mx::Message bad_side = valid_limit();
    bad_side.side = out_of_range<mx::Side>(2);
    mx::Message bad_tif = valid_market();
    bad_tif.time_in_force = out_of_range<mx::TimeInForce>(3);

    EXPECT_EQ(reason_for(bad_side), mx::Reason::Malformed);
    EXPECT_EQ(reason_for(bad_tif), mx::Reason::Malformed);
}

TEST_F(ValidatorTest, MalformedWhenARequiredPriceIsMissing) {
    mx::Message limit = valid_limit();
    limit.price = std::nullopt;
    mx::Message modify = valid_modify();
    modify.price = std::nullopt;

    EXPECT_EQ(reason_for(limit), mx::Reason::Malformed);
    EXPECT_EQ(reason_for(modify), mx::Reason::Malformed);
}

TEST_F(ValidatorTest, UnknownSymbol) {
    mx::Message message = valid_limit();
    message.instrument = mx::kUnknownInstrument;

    EXPECT_EQ(reason_for(message), mx::Reason::UnknownSymbol);
}

TEST_F(ValidatorTest, DuplicateOrderIdForANewOrderReusingAnId) {
    ASSERT_EQ(reason_for(valid_limit(1)), std::nullopt);

    EXPECT_EQ(reason_for(valid_limit(1)), mx::Reason::DuplicateOrderId);
    EXPECT_EQ(reason_for(valid_market(1)), mx::Reason::DuplicateOrderId);
}

TEST_F(ValidatorTest, AnIdStaysUsedEvenAfterItsOrderIsGone) {
    // Order 1 may have filled or been cancelled since; the directory does not
    // know it. Its ID is still used for the whole session.
    ASSERT_EQ(reason_for(valid_limit(1)), std::nullopt);
    ASSERT_EQ(live.owner_of(kAcme, mx::OrderId{1}), std::nullopt);

    EXPECT_EQ(reason_for(valid_limit(1)), mx::Reason::DuplicateOrderId);
}

TEST_F(ValidatorTest, UnknownOrderForACancelOrModifyOfAnOrderThatIsNotLive) {
    mx::Message cancel = valid_cancel();
    cancel.order_id = mx::OrderId{99};
    mx::Message modify = valid_modify();
    modify.order_id = mx::OrderId{99};

    EXPECT_EQ(reason_for(cancel), mx::Reason::UnknownOrder);
    EXPECT_EQ(reason_for(modify), mx::Reason::UnknownOrder);
}

TEST_F(ValidatorTest, UnknownOrderWhenTheOrderLivesOnAnotherInstrument) {
    mx::Message cancel = valid_cancel();
    cancel.instrument = kGlobx; // order 7 rests on ACME

    EXPECT_EQ(reason_for(cancel), mx::Reason::UnknownOrder);
}

TEST_F(ValidatorTest, NotOwnerForACancelOrModifyFromAnotherClient) {
    mx::Message cancel = valid_cancel();
    cancel.client_id = mx::ClientId{99};
    mx::Message modify = valid_modify();
    modify.client_id = mx::ClientId{99};

    EXPECT_EQ(reason_for(cancel), mx::Reason::NotOwner);
    EXPECT_EQ(reason_for(modify), mx::Reason::NotOwner);
}

TEST_F(ValidatorTest, InvalidQuantityForZeroOrNegative) {
    mx::Message zero = valid_limit(1);
    zero.quantity = mx::Quantity{0};
    mx::Message negative = valid_market(2);
    negative.quantity = mx::Quantity{-10};
    mx::Message modify_to_zero = valid_modify(); // must use CANCEL instead (SPEC §5.2)
    modify_to_zero.quantity = mx::Quantity{0};

    EXPECT_EQ(reason_for(zero), mx::Reason::InvalidQuantity);
    EXPECT_EQ(reason_for(negative), mx::Reason::InvalidQuantity);
    EXPECT_EQ(reason_for(modify_to_zero), mx::Reason::InvalidQuantity);
}

TEST_F(ValidatorTest, QtyNotOnLot) {
    mx::Message message = valid_limit();
    message.instrument = kGlobx; // lot size 100
    message.price = px("100.50");
    message.quantity = mx::Quantity{150};

    EXPECT_EQ(reason_for(message), mx::Reason::QtyNotOnLot);
}

TEST_F(ValidatorTest, InvalidPriceForANonPositiveLimitPrice) {
    mx::Message zero = valid_limit(1);
    zero.price = mx::Price{0};
    mx::Message negative = valid_limit(2);
    negative.price = px("-1.00");

    EXPECT_EQ(reason_for(zero), mx::Reason::InvalidPrice);
    EXPECT_EQ(reason_for(negative), mx::Reason::InvalidPrice);
}

TEST_F(ValidatorTest, InvalidPriceForAMarketOrderThatCarriesAPrice) {
    mx::Message message = valid_market();
    message.price = px("100.50");

    EXPECT_EQ(reason_for(message), mx::Reason::InvalidPrice);
}

TEST_F(ValidatorTest, PriceNotOnTick) {
    mx::Message acme = valid_limit(1);
    acme.price = px("100.005"); // ACME tick is 0.01
    mx::Message globx = valid_limit(2);
    globx.instrument = kGlobx;
    globx.quantity = mx::Quantity{100};
    globx.price = px("100.02"); // GLOBX tick is 0.05

    EXPECT_EQ(reason_for(acme), mx::Reason::PriceNotOnTick);
    EXPECT_EQ(reason_for(globx), mx::Reason::PriceNotOnTick);
}

TEST_F(ValidatorTest, PriceOutOfBandBelowAndAbove) {
    mx::Message below = valid_limit(1);
    below.price = px("0.99"); // ACME band starts at 1.00
    mx::Message above = valid_limit(2);
    above.price = px("10000.01");

    EXPECT_EQ(reason_for(below), mx::Reason::PriceOutOfBand);
    EXPECT_EQ(reason_for(above), mx::Reason::PriceOutOfBand);
}

TEST_F(ValidatorTest, TheBandIsInclusive) {
    mx::Message at_min = valid_limit(1);
    at_min.price = px("1.00");
    mx::Message at_max = valid_limit(2);
    at_max.price = px("10000.00");

    EXPECT_EQ(reason_for(at_min), std::nullopt);
    EXPECT_EQ(reason_for(at_max), std::nullopt);
}

TEST_F(ValidatorTest, ModifyPricesAreCheckedLikeLimitPrices) {
    mx::Message message = valid_modify();
    message.price = px("100.005");

    EXPECT_EQ(reason_for(message), mx::Reason::PriceNotOnTick);
}

TEST_F(ValidatorTest, InvalidTifForAGtcMarketOrder) {
    mx::Message message = valid_market();
    message.time_in_force = mx::TimeInForce::Gtc;

    EXPECT_EQ(reason_for(message), mx::Reason::InvalidTif);
}

TEST_F(ValidatorTest, TimestampRegression) {
    mx::Message first = valid_limit(1);
    first.timestamp = mx::Timestamp{2'000};
    mx::Message same_time = valid_limit(2);
    same_time.timestamp = mx::Timestamp{2'000};
    mx::Message earlier = valid_limit(3);
    earlier.timestamp = mx::Timestamp{1'999};

    ASSERT_EQ(reason_for(first), std::nullopt);
    EXPECT_EQ(reason_for(same_time), std::nullopt); // equal is allowed
    EXPECT_EQ(reason_for(earlier), mx::Reason::TimestampRegression);
}

// ---------------------------------------------------------------------------
// The fixed order: with several problems, the first in the table wins
// ---------------------------------------------------------------------------

TEST_F(ValidatorTest, CheckOrderFollowsTheSpecTable) {
    // Each message has two problems; the expected reason is the one listed
    // higher in the SPEC §5.3 table.
    mx::Message unknown_symbol_and_bad_quantity = valid_limit(10);
    unknown_symbol_and_bad_quantity.instrument = mx::kUnknownInstrument;
    unknown_symbol_and_bad_quantity.quantity = mx::Quantity{0};

    mx::Message bad_quantity_and_bad_tick = valid_limit(11);
    bad_quantity_and_bad_tick.quantity = mx::Quantity{-1};
    bad_quantity_and_bad_tick.price = px("100.005");

    mx::Message not_owner_and_bad_quantity = valid_cancel();
    not_owner_and_bad_quantity.type = mx::OrderType::Modify;
    not_owner_and_bad_quantity.price = px("100.00");
    not_owner_and_bad_quantity.client_id = mx::ClientId{99};
    not_owner_and_bad_quantity.quantity = mx::Quantity{0};

    mx::Message band_and_tif = valid_market(12);
    band_and_tif.time_in_force = mx::TimeInForce::Gtc;
    band_and_tif.price = px("100.00");

    EXPECT_EQ(reason_for(unknown_symbol_and_bad_quantity), mx::Reason::UnknownSymbol);
    EXPECT_EQ(reason_for(bad_quantity_and_bad_tick), mx::Reason::InvalidQuantity);
    EXPECT_EQ(reason_for(not_owner_and_bad_quantity), mx::Reason::NotOwner);
    EXPECT_EQ(reason_for(band_and_tif), mx::Reason::InvalidPrice);
}

TEST_F(ValidatorTest, DuplicateIsReportedBeforeTimestampRegression) {
    mx::Message first = valid_limit(1);
    first.timestamp = mx::Timestamp{2'000};
    ASSERT_EQ(reason_for(first), std::nullopt);

    mx::Message duplicate_and_earlier = valid_limit(1);
    duplicate_and_earlier.timestamp = mx::Timestamp{1'000};

    EXPECT_EQ(reason_for(duplicate_and_earlier), mx::Reason::DuplicateOrderId);
}

// ---------------------------------------------------------------------------
// "A failure ... has no other effect" (SPEC §5.3)
// ---------------------------------------------------------------------------

TEST_F(ValidatorTest, ARejectedOrderDoesNotUseUpItsId) {
    mx::Message rejected = valid_limit(5);
    rejected.quantity = mx::Quantity{0};
    ASSERT_EQ(reason_for(rejected), mx::Reason::InvalidQuantity);

    EXPECT_EQ(reason_for(valid_limit(5)), std::nullopt); // ID 5 is still free
}

TEST_F(ValidatorTest, ARejectedMessageDoesNotMoveTheClockForward) {
    mx::Message rejected = valid_limit(1);
    rejected.timestamp = mx::Timestamp{9'000};
    rejected.quantity = mx::Quantity{0};
    ASSERT_EQ(reason_for(rejected), mx::Reason::InvalidQuantity);

    mx::Message later_but_before_rejected = valid_limit(2);
    later_but_before_rejected.timestamp = mx::Timestamp{5'000};

    EXPECT_EQ(reason_for(later_but_before_rejected), std::nullopt);
}

TEST_F(ValidatorTest, CancelsAndModifiesDoNotUseUpOrderIds) {
    ASSERT_EQ(reason_for(valid_cancel()), std::nullopt); // targets order 7

    const mx::Message new_order_with_that_id = valid_limit(7);

    // 7 was never accepted as a NEW order in this session, so it is free.
    EXPECT_EQ(reason_for(new_order_with_that_id), std::nullopt);
}
