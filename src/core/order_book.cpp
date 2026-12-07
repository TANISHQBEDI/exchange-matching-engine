#include "matching_engine/order_book.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>

namespace matching_engine {

namespace {

/// @return Whether an aggressor on @p side may trade against a resting order
///         at @p resting_price. A buyer accepts any ask at or below its limit,
///         a seller any bid at or above it. A market order (no limit) accepts
///         any price.
[[nodiscard]] constexpr bool within_limit(Side side, const std::optional<Price>& limit,
                                          Price resting_price) noexcept {
    if (!limit) {
        return true;
    }
    return side == Side::Buy ? resting_price <= *limit : resting_price >= *limit;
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

    Aggressor aggressor{
        .timestamp = order.timestamp,
        .order_id = order.order_id,
        .client_id = order.client_id,
        .side = order.side,
        .limit = order.price,
        .remaining = order.quantity,
    };
    execute(aggressor, order.time_in_force, sink);

    publish_bbo_if_changed(order.timestamp, sink); // step 5
}

void OrderBook::add_market(const MarketOrder& order, EventSink& sink) {
    sink.on_execution_report(ExecutionReport{
        .timestamp = order.timestamp,
        .instrument = instrument_,
        .order_id = order.order_id,
        .client_id = order.client_id,
        .side = order.side,
        .status = ExecStatus::Accepted,
        .remaining_qty = order.quantity,
    });

    Aggressor aggressor{
        .timestamp = order.timestamp,
        .order_id = order.order_id,
        .client_id = order.client_id,
        .side = order.side,
        .limit = std::nullopt, // a market order takes any price
        .remaining = order.quantity,
    };
    // A market order can never rest, so GTC (which the validator rejects) is
    // treated as IOC rather than leaving an order without a price on the book.
    const TimeInForce tif =
        order.time_in_force == TimeInForce::Gtc ? TimeInForce::Ioc : order.time_in_force;
    execute(aggressor, tif, sink);

    publish_bbo_if_changed(order.timestamp, sink);
}

void OrderBook::cancel(const CancelRequest& request, EventSink& sink) {
    const auto found = orders_.find(request.order_id);
    if (found == orders_.end()) {
        return; // unknown order: the validator reports UNKNOWN_ORDER instead
    }

    // Copy what the report needs before the order is destroyed.
    const Side side = found->second.side;
    const RestingOrder cancelled = *found->second.position;
    erase_order(found);

    sink.on_execution_report(ExecutionReport{
        .timestamp = request.timestamp,
        .instrument = instrument_,
        .order_id = cancelled.order_id,
        .client_id = cancelled.client_id,
        .side = side,
        .status = ExecStatus::Cancelled,
        .remaining_qty = Quantity{0},
        .reason = Reason::ClientRequest,
    });

    publish_bbo_if_changed(request.timestamp, sink);
}

void OrderBook::modify(const ModifyRequest& request, EventSink& sink) {
    const auto found = orders_.find(request.order_id);
    if (found == orders_.end()) {
        return; // unknown order: the validator reports UNKNOWN_ORDER instead
    }
    const OrderLocation location = found->second;
    RestingOrder& resting = *location.position;

    sink.on_execution_report(ExecutionReport{
        .timestamp = request.timestamp,
        .instrument = instrument_,
        .order_id = resting.order_id,
        .client_id = resting.client_id,
        .side = location.side,
        .status = ExecStatus::Modified,
        .remaining_qty = request.quantity,
    });

    if (request.price == location.price && request.quantity <= resting.remaining) {
        // Same price, quantity not increased: update in place and KEEP the
        // place in the queue. Reducing risk is free (SPEC §5.2).
        const Quantity reduction = resting.remaining - request.quantity;
        resting.remaining = request.quantity;
        // A generic lambda: `auto&` accepts both Bids and Asks.
        const auto shrink_level = [&](auto& levels) {
            levels.find(location.price)->second.total -= reduction;
        };
        if (location.side == Side::Buy) {
            shrink_level(bids_);
        } else {
            shrink_level(asks_);
        }
    } else {
        // More quantity or a new price: LOSE priority. Take the order off the
        // book and re-enter it as a GTC aggressor at its new price, exactly as
        // if it had just arrived: it may trade, and any remainder rests at the
        // back of its level.
        Aggressor aggressor{
            .timestamp = request.timestamp,
            .order_id = resting.order_id,
            .client_id = resting.client_id,
            .side = location.side,
            .limit = request.price,
            .remaining = request.quantity,
        };
        erase_order(found); // destroys `resting`; `aggressor` holds what is needed
        execute(aggressor, TimeInForce::Gtc, sink);
    }

    publish_bbo_if_changed(request.timestamp, sink);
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

std::optional<ClientId> OrderBook::owner_of(OrderId order_id) const {
    const auto found = orders_.find(order_id);
    if (found == orders_.end()) {
        return std::nullopt;
    }
    return found->second.position->client_id;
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
// Several are templates because Bids and Asks are different map types (their
// comparators differ). The same code works for both, and the compiler
// generates one copy per side.
// ---------------------------------------------------------------------------

void OrderBook::execute(Aggressor& aggressor, TimeInForce time_in_force, EventSink& sink) {
    const bool buys = aggressor.side == Side::Buy;

    // FOK (FR-6, I-8): decide BEFORE touching the book. Checking afterwards
    // would mean undoing trades that were already reported.
    if (time_in_force == TimeInForce::Fok) {
        const bool fillable =
            buys ? can_fill_completely(aggressor, asks_) : can_fill_completely(aggressor, bids_);
        if (!fillable) {
            report_cancelled(aggressor, Reason::FokUnfillable, sink);
            return;
        }
    }

    if (buys) {
        match(aggressor, asks_, sink);
    } else {
        match(aggressor, bids_, sink);
    }

    if (aggressor.remaining == Quantity{0}) {
        return;
    }

    // SPEC §8.2 step 4: what happens to the remainder.
    if (time_in_force == TimeInForce::Gtc && aggressor.limit) {
        // GTC limit order: rests silently; ACCEPTED (or MODIFIED) covered it.
        if (buys) {
            rest(aggressor, *aggressor.limit, bids_);
        } else {
            rest(aggressor, *aggressor.limit, asks_);
        }
        return;
    }
    // IOC limit order (FR-5) or market order that ran out of liquidity (FR-7).
    report_cancelled(aggressor, aggressor.limit ? Reason::IocRemainder : Reason::NoLiquidity, sink);
}

template <typename Levels>
void OrderBook::match(Aggressor& aggressor, Levels& opposite_levels, EventSink& sink) {
    // Price priority: the outer loop always takes the best remaining level.
    while (aggressor.remaining > Quantity{0} && !opposite_levels.empty()) {
        const auto level_it = opposite_levels.begin();
        const Price price = level_it->first;
        if (!within_limit(aggressor.side, aggressor.limit, price)) {
            break; // the best level is beyond the limit, so every other one is too
        }
        PriceLevel& level = level_it->second;

        // Time priority: within a level, the oldest order (front) fills first.
        while (aggressor.remaining > Quantity{0} && !level.orders.empty()) {
            RestingOrder& resting = level.orders.front();
            const Quantity fill = std::min(aggressor.remaining, resting.remaining);

            resting.remaining -= fill;
            level.total -= fill;
            aggressor.remaining -= fill;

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
                .status = status_after_fill(aggressor.remaining),
                .filled_qty = fill,
                .fill_price = price,
                .remaining_qty = aggressor.remaining,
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
bool OrderBook::can_fill_completely(const Aggressor& aggressor, const Levels& opposite_levels) {
    // Walk the levels the aggressor could reach, best first, adding up what
    // rests there. Stop as soon as there is enough: no need to look further.
    Quantity available{};
    for (const auto& [price, level] : opposite_levels) {
        if (!within_limit(aggressor.side, aggressor.limit, price)) {
            break;
        }
        available += level.total;
        if (available >= aggressor.remaining) {
            return true;
        }
    }
    return false;
}

template <typename Levels>
void OrderBook::rest(const Aggressor& aggressor, Price price, Levels& own_side) {
    // operator[] creates an empty level the first time a price is used.
    PriceLevel& level = own_side[price];
    level.orders.push_back(RestingOrder{
        .order_id = aggressor.order_id,
        .client_id = aggressor.client_id,
        .remaining = aggressor.remaining,
    });
    level.total += aggressor.remaining;

    // Remember where the order is, for an O(1) removal on cancel. std::list
    // iterators stay valid while other orders are added and removed.
    orders_.emplace(aggressor.order_id, OrderLocation{
                                            .side = aggressor.side,
                                            .price = price,
                                            .position = std::prev(level.orders.end()),
                                        });
}

template <typename Levels>
void OrderBook::remove_from_level(const OrderLocation& location, Levels& levels) {
    const auto level_it = levels.find(location.price);
    PriceLevel& level = level_it->second;

    level.total -= location.position->remaining;
    level.orders.erase(location.position);
    if (level.orders.empty()) {
        levels.erase(level_it); // I-5: no empty levels
    }
}

void OrderBook::erase_order(OrderIndex::iterator found) {
    const OrderLocation location = found->second;
    orders_.erase(found);
    if (location.side == Side::Buy) {
        remove_from_level(location, bids_);
    } else {
        remove_from_level(location, asks_);
    }
}

void OrderBook::report_cancelled(const Aggressor& aggressor, Reason reason, EventSink& sink) const {
    sink.on_execution_report(ExecutionReport{
        .timestamp = aggressor.timestamp,
        .instrument = instrument_,
        .order_id = aggressor.order_id,
        .client_id = aggressor.client_id,
        .side = aggressor.side,
        .status = ExecStatus::Cancelled,
        .remaining_qty = Quantity{0},
        .reason = reason,
    });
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
