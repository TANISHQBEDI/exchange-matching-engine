#include "matching_engine/order_book.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>

namespace matching_engine {

namespace {

/// @return Whether an aggressor on @p side with limit @p limit may trade
///         against a resting order at @p resting_price. A buyer accepts any
///         ask at or below its limit; a seller any bid at or above it.
[[nodiscard]] constexpr bool crosses(Side side, Price limit, Price resting_price) noexcept {
    return side == Side::Buy ? resting_price <= limit : resting_price >= limit;
}

/// @return FILLED if nothing remains open, otherwise PARTIALLY_FILLED.
[[nodiscard]] constexpr ExecStatus status_after_fill(Quantity remaining) noexcept {
    return remaining == Quantity{0} ? ExecStatus::Filled : ExecStatus::PartiallyFilled;
}

} // namespace

// ---------------------------------------------------------------------------
// Operations
// ---------------------------------------------------------------------------

void OrderBook::add_limit(const LimitOrder& order, EventSink& sink) {
    // SPEC §8.2 step 2: acknowledge first. Nothing has traded yet.
    sink.on_execution_report(ExecutionReport{
        .timestamp = order.timestamp,
        .instrument = instrument_,
        .order_id = order.order_id,
        .client_id = order.client_id,
        .side = order.side,
        .status = ExecStatus::Accepted,
        .remaining_qty = order.quantity,
    });

    // A working copy whose `quantity` shrinks as the order fills.
    LimitOrder aggressor = order;

    // Step 3: trade against the opposite side, best price first. Step 4: a GTC
    // remainder rests on the order's own side, silently (ACCEPTED covered it).
    if (order.side == Side::Buy) {
        match(aggressor, asks_, sink);
        if (aggressor.quantity > Quantity{0}) {
            rest(aggressor, bids_);
        }
    } else {
        match(aggressor, bids_, sink);
        if (aggressor.quantity > Quantity{0}) {
            rest(aggressor, asks_);
        }
    }

    // Step 5.
    publish_bbo_if_changed(order.timestamp, sink);
}

void OrderBook::cancel(Timestamp timestamp, OrderId order_id, EventSink& sink) {
    const auto found = orders_.find(order_id);
    if (found == orders_.end()) {
        // Precondition violated: the validator rejects cancels of unknown
        // orders (UNKNOWN_ORDER) before they reach the book. Doing nothing
        // keeps the book consistent even if that ever goes wrong.
        return;
    }

    // Copy what the report needs before the order is destroyed.
    const OrderLocation location = found->second;
    const RestingOrder cancelled = *location.position;

    orders_.erase(found);
    if (location.side == Side::Buy) {
        remove(location, bids_);
    } else {
        remove(location, asks_);
    }

    sink.on_execution_report(ExecutionReport{
        .timestamp = timestamp,
        .instrument = instrument_,
        .order_id = cancelled.order_id,
        .client_id = cancelled.client_id,
        .side = location.side,
        .status = ExecStatus::Cancelled,
        .remaining_qty = Quantity{0},
        .reason = Reason::ClientRequest,
    });

    publish_bbo_if_changed(timestamp, sink);
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

std::optional<PriceQuantity> OrderBook::best_bid() const {
    return top_of(bids_);
}

std::optional<PriceQuantity> OrderBook::best_ask() const {
    return top_of(asks_);
}

bool OrderBook::contains(OrderId order_id) const {
    return orders_.contains(order_id);
}

bool OrderBook::invariants_hold() const {
    // I-3: the book is never crossed. If it were, those orders should have traded.
    const auto bid = best_bid();
    const auto ask = best_ask();
    if (bid && ask && !(bid->price < ask->price)) {
        return false;
    }

    // I-4, I-5 and index agreement, per side. Every order on the levels must be
    // in the index, and the index must hold nothing else.
    std::size_t orders_seen = 0;
    return levels_consistent(bids_, Side::Buy, orders_seen) &&
           levels_consistent(asks_, Side::Sell, orders_seen) && orders_seen == orders_.size();
}

// ---------------------------------------------------------------------------
// Private helpers
//
// These are templates because Bids and Asks are different map types (their
// comparators differ). The same matching code works for both, and the
// compiler generates one copy per side.
// ---------------------------------------------------------------------------

template <typename Levels>
void OrderBook::match(LimitOrder& aggressor, Levels& opposite_levels, EventSink& sink) {
    // Price priority: the outer loop always takes the best remaining level.
    while (aggressor.quantity > Quantity{0} && !opposite_levels.empty()) {
        const auto level_it = opposite_levels.begin();
        const Price price = level_it->first;
        if (!crosses(aggressor.side, aggressor.price, price)) {
            break; // the best level is beyond the limit, so every other one is too
        }
        PriceLevel& level = level_it->second;

        // Time priority: within a level, the oldest order (front) fills first.
        while (aggressor.quantity > Quantity{0} && !level.orders.empty()) {
            RestingOrder& resting = level.orders.front();
            const Quantity fill = std::min(aggressor.quantity, resting.remaining);

            resting.remaining -= fill;
            level.total -= fill;
            aggressor.quantity -= fill;

            const bool aggressor_buys = aggressor.side == Side::Buy;

            // SPEC §8.2 step 3, in this exact order. The trade happens at the
            // RESTING order's price (FR-2, I-7).
            sink.on_trade(Trade{
                .timestamp = aggressor.timestamp,
                .instrument = instrument_,
                .buy_order_id = aggressor_buys ? aggressor.order_id : resting.order_id,
                .sell_order_id = aggressor_buys ? resting.order_id : aggressor.order_id,
                .price = price,
                .quantity = fill,
                .aggressor_side = aggressor.side,
            });
            sink.on_execution_report(ExecutionReport{
                .timestamp = aggressor.timestamp,
                .instrument = instrument_,
                .order_id = resting.order_id,
                .client_id = resting.client_id,
                .side = opposite(aggressor.side),
                .status = status_after_fill(resting.remaining),
                .filled_qty = fill,
                .fill_price = price,
                .remaining_qty = resting.remaining,
            });
            sink.on_execution_report(ExecutionReport{
                .timestamp = aggressor.timestamp,
                .instrument = instrument_,
                .order_id = aggressor.order_id,
                .client_id = aggressor.client_id,
                .side = aggressor.side,
                .status = status_after_fill(aggressor.quantity),
                .filled_qty = fill,
                .fill_price = price,
                .remaining_qty = aggressor.quantity,
            });
            sink.on_market_data(MarketDataUpdate{
                .timestamp = aggressor.timestamp,
                .instrument = instrument_,
                .event = MarketDataEvent::Trade,
                .last = PriceQuantity{.price = price, .quantity = fill},
            });

            if (resting.remaining == Quantity{0}) {
                // Fully filled: leaves the book. Erase from the index first,
                // because pop_front destroys `resting`.
                orders_.erase(resting.order_id);
                level.orders.pop_front();
            }
        }

        if (level.orders.empty()) {
            opposite_levels.erase(level_it); // I-5: no empty levels
        }
    }
}

template <typename Levels>
void OrderBook::rest(const LimitOrder& order, Levels& own_side) {
    // operator[] creates an empty level the first time a price is used.
    PriceLevel& level = own_side[order.price];
    level.orders.push_back(RestingOrder{
        .order_id = order.order_id,
        .client_id = order.client_id,
        .remaining = order.quantity,
    });
    level.total += order.quantity;

    // Remember where the order is, for an O(1) removal on cancel. std::list
    // iterators stay valid while other orders are added and removed.
    orders_.emplace(order.order_id, OrderLocation{
                                        .side = order.side,
                                        .price = order.price,
                                        .position = std::prev(level.orders.end()),
                                    });
}

template <typename Levels>
void OrderBook::remove(const OrderLocation& location, Levels& levels) {
    const auto level_it = levels.find(location.price);
    PriceLevel& level = level_it->second;

    level.total -= location.position->remaining;
    level.orders.erase(location.position);
    if (level.orders.empty()) {
        levels.erase(level_it); // I-5: no empty levels
    }
}

void OrderBook::publish_bbo_if_changed(Timestamp timestamp, EventSink& sink) {
    const auto bid = best_bid();
    const auto ask = best_ask();
    if (bid == published_bid_ && ask == published_ask_) {
        return; // FR-13: publish only when price or size at the top changed
    }
    published_bid_ = bid;
    published_ask_ = ask;

    sink.on_market_data(MarketDataUpdate{
        .timestamp = timestamp,
        .instrument = instrument_,
        .event = MarketDataEvent::Bbo,
        .bid = bid,
        .ask = ask,
    });
}

template <typename Levels>
std::optional<PriceQuantity> OrderBook::top_of(const Levels& levels) {
    if (levels.empty()) {
        return std::nullopt;
    }
    const auto& [price, level] = *levels.begin();
    return PriceQuantity{.price = price, .quantity = level.total};
}

template <typename Levels>
bool OrderBook::levels_consistent(const Levels& levels, Side side, std::size_t& orders_seen) const {
    for (const auto& [price, level] : levels) {
        if (level.orders.empty()) {
            return false; // I-5
        }
        Quantity sum{};
        for (auto it = level.orders.begin(); it != level.orders.end(); ++it) {
            if (it->remaining <= Quantity{0}) {
                return false; // a resting order always has something left
            }
            sum += it->remaining;

            // The index must point back at exactly this order.
            const auto found = orders_.find(it->order_id);
            if (found == orders_.end() || found->second.side != side ||
                found->second.price != price || found->second.position != it) {
                return false;
            }
            ++orders_seen;
        }
        if (sum != level.total) {
            return false; // I-4
        }
    }
    return true;
}

} // namespace matching_engine
