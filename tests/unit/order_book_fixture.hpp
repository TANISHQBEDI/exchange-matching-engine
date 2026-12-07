// Shared helpers and the base fixture for the OrderBook tests (test-only).
//
// Every OrderBook test starts with an empty ACME book and a sink that records
// events. The helpers keep the tests short ("buy(1, "100.50", 200)") and check
// the SPEC §9 invariants after every operation, so a test can never leave the
// book in a broken state without failing.

#ifndef MATCHING_ENGINE_TESTS_ORDER_BOOK_FIXTURE_HPP
#define MATCHING_ENGINE_TESTS_ORDER_BOOK_FIXTURE_HPP

#include "matching_engine/event_sink.hpp"
#include "matching_engine/events.hpp"
#include "matching_engine/order_book.hpp"
#include "matching_engine/price.hpp"
#include "matching_engine/types.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string_view>
#include <variant>
#include <vector>

#include "printers.hpp"

// Inside the project namespace, so the engine's types need no prefix here.
// (An anonymous namespace would give every test file its own copy, but
// unnamed namespaces in headers are discouraged: CERT DCL59-CPP.)
namespace matching_engine::test_support {

inline constexpr InstrumentId kAcme{0};
inline constexpr Timestamp kTime{1'000};

/// "100.50" -> Price{1'005'000}. Reads far better in tests than raw integers.
inline Price px(std::string_view text) {
    const auto parsed = parse_price(text);
    if (!parsed) {
        ADD_FAILURE() << "bad price literal in test: " << text;
        return Price{};
    }
    return *parsed;
}

inline Quantity qty(std::int64_t value) {
    return Quantity{value};
}

inline PriceQuantity level(std::string_view price, std::int64_t quantity) {
    return PriceQuantity{.price = px(price), .quantity = qty(quantity)};
}

/// The events of one kind, in order. Lets a test look at just the trades.
template <typename T>
std::vector<T> only(const std::vector<Event>& events) {
    std::vector<T> result;
    for (const Event& event : events) {
        if (const T* item = std::get_if<T>(&event)) {
            result.push_back(*item);
        }
    }
    return result;
}

/// Base fixture: an empty ACME book, a recording sink and short helpers.
class OrderBookFixture : public ::testing::Test {
public:
    OrderBook book{kAcme};
    InMemoryEventSink sink;

    void add(std::uint64_t id, Side side, std::string_view price, std::int64_t quantity,
             TimeInForce tif = TimeInForce::Gtc, std::uint64_t client = 1) {
        book.add_limit(
            LimitOrder{
                .timestamp = kTime,
                .order_id = OrderId{id},
                .client_id = ClientId{client},
                .side = side,
                .price = px(price),
                .quantity = qty(quantity),
                .time_in_force = tif,
            },
            sink);
        EXPECT_TRUE(book.invariants_hold()) << "after adding order " << id;
    }

    void buy(std::uint64_t id, std::string_view price, std::int64_t quantity,
             TimeInForce tif = TimeInForce::Gtc) {
        add(id, Side::Buy, price, quantity, tif);
    }

    void sell(std::uint64_t id, std::string_view price, std::int64_t quantity,
              TimeInForce tif = TimeInForce::Gtc) {
        add(id, Side::Sell, price, quantity, tif);
    }

    void market(std::uint64_t id, Side side, std::int64_t quantity,
                TimeInForce tif = TimeInForce::Ioc) {
        book.add_market(
            MarketOrder{
                .timestamp = kTime,
                .order_id = OrderId{id},
                .client_id = ClientId{1},
                .side = side,
                .quantity = qty(quantity),
                .time_in_force = tif,
            },
            sink);
        EXPECT_TRUE(book.invariants_hold()) << "after market order " << id;
    }

    void cancel(std::uint64_t id) {
        book.cancel(CancelRequest{.timestamp = kTime, .order_id = OrderId{id}}, sink);
        EXPECT_TRUE(book.invariants_hold()) << "after cancelling order " << id;
    }

    void modify(std::uint64_t id, std::string_view price, std::int64_t quantity) {
        book.modify(
            ModifyRequest{
                .timestamp = kTime,
                .order_id = OrderId{id},
                .price = px(price),
                .quantity = qty(quantity),
            },
            sink);
        EXPECT_TRUE(book.invariants_hold()) << "after modifying order " << id;
    }

    [[nodiscard]] std::vector<Trade> trades() const { return only<Trade>(sink.events()); }

    [[nodiscard]] std::vector<ExecutionReport> reports() const {
        return only<ExecutionReport>(sink.events());
    }
};

} // namespace matching_engine::test_support

#endif // MATCHING_ENGINE_TESTS_ORDER_BOOK_FIXTURE_HPP
