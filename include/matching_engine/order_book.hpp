/// @file
/// @brief The limit order book of one instrument, with price-time matching.
///
/// Version 1 is built on standard containers and favours clarity over speed
/// (SPEC §11.2, "correct first, fast second"). The optimized layout of SPEC
/// §11.3 replaces the internals later, behind the same interface and tests.

#ifndef MATCHING_ENGINE_ORDER_BOOK_HPP
#define MATCHING_ENGINE_ORDER_BOOK_HPP

#include "matching_engine/event_sink.hpp"
#include "matching_engine/events.hpp"
#include "matching_engine/types.hpp"

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>

namespace matching_engine {

/// @brief A new limit order that has already passed validation (SPEC §5.3).
///
/// Unlike Message, every field here is required and already checked: the price
/// is present and positive, the quantity is positive, and the order ID is new.
/// Making the validator produce this type means the book never has to handle
/// an invalid order ("make invalid states unrepresentable").
struct LimitOrder {
    Timestamp timestamp{}; ///< Time of the message; copied into every resulting event.
    OrderId order_id{};    ///< New, unique order ID.
    ClientId client_id{};  ///< Owner of the order.
    Side side{};           ///< Buy or sell.
    Price price{};         ///< Limit: the worst price the owner accepts.
    Quantity quantity{};   ///< Quantity to trade; positive.
};

/// @brief The bids and asks of one instrument, matched by price-time priority.
///
/// Each operation emits its events through the EventSink it is given, in the
/// order of SPEC §8.2. `seq` and `trade_id` are left at zero; see
/// SequencingEventSink. The sink is passed per call rather than stored, so the
/// book holds no reference to the outside world.
///
/// Phase 1 scope: GTC limit orders and cancels. Market orders, IOC, FOK and
/// modify follow in Phase 2 (SPEC §14).
class OrderBook {
public:
    /// Creates an empty book for @p instrument.
    explicit OrderBook(InstrumentId instrument) noexcept
        : instrument_{instrument} {}

    /// @brief Adds a GTC limit order: matches it, then rests any remainder (FR-2 – FR-4).
    ///
    /// Emits ACCEPTED, then for each fill a trade, the resting order's report,
    /// the aggressor's report and a TRADE update, and finally a BBO update if
    /// the top of the book changed.
    ///
    /// @pre `order.order_id` is not live in this book (the validator checks it).
    void add_limit(const LimitOrder& order, EventSink& sink);

    /// @brief Cancels a resting order at its owner's request (FR-8).
    ///
    /// Emits CANCELLED with reason CLIENT_REQUEST, then a BBO update if the top
    /// of the book changed.
    ///
    /// @pre @p order_id is live in this book, and the request comes from its
    ///      owner (the validator checks both).
    void cancel(Timestamp timestamp, OrderId order_id, EventSink& sink);

    /// @return The highest bid price and the total quantity resting there, if any.
    [[nodiscard]] std::optional<PriceQuantity> best_bid() const;

    /// @return The lowest ask price and the total quantity resting there, if any.
    [[nodiscard]] std::optional<PriceQuantity> best_ask() const;

    /// @return Whether @p order_id is resting in this book.
    [[nodiscard]] bool contains(OrderId order_id) const;

    /// @return The number of resting orders on both sides.
    [[nodiscard]] std::size_t order_count() const noexcept { return orders_.size(); }

    /// @brief Checks the book's structural invariants (SPEC §9).
    ///
    /// I-3 (best bid < best ask), I-4 (each level's total matches its orders)
    /// and I-5 (no empty levels), plus agreement between the order index and
    /// the levels. Linear time, so meant for tests and debug checks.
    [[nodiscard]] bool invariants_hold() const;

private:
    /// An order waiting on the book.
    struct RestingOrder {
        OrderId order_id;
        ClientId client_id;
        Quantity remaining; ///< Open quantity; always positive while resting.
    };

    /// All orders at one price, oldest first (time priority, FIFO).
    ///
    /// std::list because a cancel must remove an order from the middle of the
    /// queue without invalidating the stored iterators of the other orders.
    struct PriceLevel {
        std::list<RestingOrder> orders;
        Quantity total; ///< Sum of `remaining` over `orders` (I-4).
    };

    // Price levels keyed by price, sorted so that begin() is always the BEST
    // level: highest price first for bids, lowest first for asks. The
    // comparator is part of the map's type, so the two sides are different types.
    using Bids = std::map<Price, PriceLevel, std::greater<>>;
    using Asks = std::map<Price, PriceLevel, std::less<>>;

    /// Where a resting order lives, so a cancel can find it without searching.
    struct OrderLocation {
        Side side;
        Price price;
        std::list<RestingOrder>::iterator position;
    };

    template <typename Levels>
    void match(LimitOrder& aggressor, Levels& opposite_levels, EventSink& sink);

    template <typename Levels>
    void rest(const LimitOrder& order, Levels& own_side);

    template <typename Levels>
    void remove(const OrderLocation& location, Levels& levels);

    void publish_bbo_if_changed(Timestamp timestamp, EventSink& sink);

    template <typename Levels>
    [[nodiscard]] static std::optional<PriceQuantity> top_of(const Levels& levels);

    template <typename Levels>
    [[nodiscard]] bool levels_consistent(const Levels& levels, Side side,
                                         std::size_t& orders_seen) const;

    InstrumentId instrument_;
    Bids bids_;
    Asks asks_;

    // Ordered map rather than unordered_map: iteration order is deterministic
    // (SPEC §8.1), and no hash function is needed for OrderId. O(log n) is fine
    // for version 1.
    std::map<OrderId, OrderLocation> orders_;

    // The top of book as last published, to detect changes (FR-13).
    std::optional<PriceQuantity> published_bid_;
    std::optional<PriceQuantity> published_ask_;
};

} // namespace matching_engine

#endif // MATCHING_ENGINE_ORDER_BOOK_HPP
