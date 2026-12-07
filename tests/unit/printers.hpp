// GoogleTest printers for the engine's types (test-only).
//
// When EXPECT_EQ fails, GoogleTest prints both values. For a type it does not
// know, it prints raw bytes. It looks for a function named PrintTo in the
// type's own namespace (argument-dependent lookup) and uses it if found.

#ifndef MATCHING_ENGINE_TESTS_PRINTERS_HPP
#define MATCHING_ENGINE_TESTS_PRINTERS_HPP

#include "matching_engine/events.hpp"
#include "matching_engine/types.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <ostream>

namespace matching_engine {

// GoogleTest finds these by the exact name PrintTo, so the project's
// snake_case rule for functions cannot apply here.
// NOLINTBEGIN(readability-identifier-naming)

template <typename Tag, typename Rep>
void PrintTo(const StrongValue<Tag, Rep>& value, std::ostream* out) {
    *out << value.value();
}

inline void PrintTo(const Quantity& quantity, std::ostream* out) {
    *out << quantity.value();
}

inline void PrintTo(Side side, std::ostream* out) {
    *out << (side == Side::Buy ? "BUY" : "SELL");
}

inline void PrintTo(ExecStatus status, std::ostream* out) {
    *out << "ExecStatus(" << static_cast<int>(status) << ')';
}

inline void PrintTo(Reason reason, std::ostream* out) {
    *out << "Reason(" << static_cast<int>(reason) << ')';
}

inline void PrintTo(MarketDataEvent event, std::ostream* out) {
    *out << (event == MarketDataEvent::Bbo ? "BBO" : "TRADE");
}

inline void PrintTo(const PriceQuantity& level, std::ostream* out) {
    *out << level.quantity.value() << " @ " << level.price.value();
}

inline void PrintTo(const ExecutionReport& r, std::ostream* out) {
    *out << "ExecutionReport{seq=" << r.seq.value() << " order=" << r.order_id.value()
         << " client=" << r.client_id.value() << " side=" << ::testing::PrintToString(r.side)
         << " status=" << ::testing::PrintToString(r.status) << " filled=" << r.filled_qty.value()
         << " price=" << ::testing::PrintToString(r.fill_price)
         << " remaining=" << r.remaining_qty.value()
         << " reason=" << ::testing::PrintToString(r.reason) << '}';
}

inline void PrintTo(const Trade& t, std::ostream* out) {
    *out << "Trade{seq=" << t.seq.value() << " id=" << t.trade_id.value()
         << " buy=" << t.buy_order_id.value() << " sell=" << t.sell_order_id.value()
         << " qty=" << t.quantity.value() << " @ " << t.price.value()
         << " aggressor=" << ::testing::PrintToString(t.aggressor_side) << '}';
}

inline void PrintTo(const MarketDataUpdate& u, std::ostream* out) {
    *out << "MarketData{seq=" << u.seq.value() << ' ' << ::testing::PrintToString(u.event)
         << " bid=" << ::testing::PrintToString(u.bid) << " ask=" << ::testing::PrintToString(u.ask)
         << " last=" << ::testing::PrintToString(u.last) << '}';
}

// NOLINTEND(readability-identifier-naming)

} // namespace matching_engine

#endif // MATCHING_ENGINE_TESTS_PRINTERS_HPP
