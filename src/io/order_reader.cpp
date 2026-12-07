#include "matching_engine/io/order_reader.hpp"

#include "matching_engine/io/text.hpp"
#include "matching_engine/price.hpp"

#include <cstddef>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "csv_fields.hpp"

namespace matching_engine::io {

namespace {

constexpr std::string_view kHeader =
    "timestamp,type,order_id,symbol,side,price,quantity,time_in_force,client_id";

constexpr std::size_t kFieldCount = 9;

/// The nine columns of SPEC §6.3, by name rather than by position.
struct Fields {
    std::string_view timestamp{};
    std::string_view type{};
    std::string_view order_id{};
    std::string_view symbol{};
    std::string_view side{};
    std::string_view price{};
    std::string_view quantity{};
    std::string_view time_in_force{};
    std::string_view client_id{};
};

[[nodiscard]] std::optional<Fields> to_fields(std::string_view row) {
    const std::vector<std::string_view> f = detail::split_fields(row);
    if (f.size() != kFieldCount) {
        return std::nullopt;
    }
    return Fields{
        .timestamp = f.at(0),
        .type = f.at(1),
        .order_id = f.at(2),
        .symbol = f.at(3),
        .side = f.at(4),
        .price = f.at(5),
        .quantity = f.at(6),
        .time_in_force = f.at(7),
        .client_id = f.at(8),
    };
}

/// Parses @p text into the strong type of @p out (Timestamp, OrderId, ...).
/// The integer type comes from the strong type itself, so a Quantity is read
/// as int64_t (negative quantities parse, and the validator rejects them) and
/// an OrderId as uint64_t ("-1" fails here).
template <typename Strong>
[[nodiscard]] bool read_integer(std::string_view text, Strong& out) {
    using Rep = decltype(out.value());
    const std::optional<Rep> value = detail::parse_integer<Rep>(text);
    if (value) {
        out = Strong{*value};
    }
    return value.has_value();
}

/// Reads the fields every message has. They are read even if the line turns
/// out to be malformed, so the REJECTED report can identify the order.
[[nodiscard]] bool read_identity(const Fields& fields, Message& message, SymbolTable& symbols) {
    bool ok = read_integer(fields.timestamp, message.timestamp);
    ok = read_integer(fields.order_id, message.order_id) && ok;
    ok = read_integer(fields.client_id, message.client_id) && ok;
    if (fields.symbol.empty()) {
        ok = false;
    } else {
        message.instrument = symbols.intern(fields.symbol);
    }
    return ok;
}

/// side and time_in_force: required for a new order, empty otherwise.
[[nodiscard]] bool read_side_and_tif(const Fields& fields, Message& message) {
    const bool new_order = message.type == OrderType::Limit || message.type == OrderType::Market;
    if (!new_order) {
        return fields.side.empty() && fields.time_in_force.empty();
    }
    const std::optional<Side> side = parse_side(fields.side);
    const std::optional<TimeInForce> tif = parse_time_in_force(fields.time_in_force);
    if (!side || !tif) {
        return false;
    }
    message.side = *side;
    message.time_in_force = *tif;
    return true;
}

/// price: required for LIMIT and MODIFY, empty for CANCEL. A MARKET order's
/// price is decoded if present, and the validator rejects it as INVALID_PRICE.
[[nodiscard]] bool read_price(const Fields& fields, Message& message) {
    if (fields.price.empty()) {
        return message.type == OrderType::Market || message.type == OrderType::Cancel;
    }
    if (message.type == OrderType::Cancel) {
        return false;
    }
    message.price = parse_price(fields.price);
    return message.price.has_value();
}

/// quantity: empty for CANCEL, required otherwise.
[[nodiscard]] bool read_quantity(const Fields& fields, Message& message) {
    if (message.type == OrderType::Cancel) {
        return fields.quantity.empty();
    }
    return read_integer(fields.quantity, message.quantity);
}

[[nodiscard]] OrderLine decode(std::string_view row, std::size_t line_number,
                               SymbolTable& symbols) {
    OrderLine result{.line_number = line_number};
    Message& message = result.message;
    // Until a symbol is read, the report must not name a real instrument.
    message.instrument = kUnknownInstrument;

    const std::optional<Fields> fields = to_fields(row);
    if (!fields) {
        result.malformed = true; // columns are unknown, so nothing can be trusted
        return result;
    }

    const bool identity_ok = read_identity(*fields, message, symbols);
    const std::optional<OrderType> type = parse_order_type(fields->type);
    if (!identity_ok || !type) {
        result.malformed = true;
        return result;
    }
    message.type = *type;

    const bool ok = read_side_and_tif(*fields, message) && read_price(*fields, message) &&
                    read_quantity(*fields, message);
    if (!ok) {
        // Keep only the identity in the report; drop what was half decoded.
        result.message = Message{
            .timestamp = message.timestamp,
            .type = message.type,
            .order_id = message.order_id,
            .instrument = message.instrument,
            .client_id = message.client_id,
        };
        result.malformed = true;
    }
    return result;
}

} // namespace

OrderReader::OrderReader(std::istream& in, SymbolTable& symbols)
    : in_{&in}
    , symbols_{&symbols} {
    if (!std::getline(*in_, line_) || detail::strip_carriage_return(line_) != kHeader) {
        throw InputError{"order file, line 1: expected the header '" + std::string{kHeader} + "'"};
    }
}

std::optional<OrderLine> OrderReader::next() {
    while (std::getline(*in_, line_)) {
        ++line_number_;
        const std::string_view row = detail::strip_carriage_return(line_);
        if (!row.empty()) {
            return decode(row, line_number_, *symbols_);
        }
    }
    return std::nullopt;
}

} // namespace matching_engine::io
