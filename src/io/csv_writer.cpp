#include "matching_engine/io/csv_writer.hpp"

#include "matching_engine/io/text.hpp"
#include "matching_engine/price.hpp"

#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace matching_engine::io {

namespace {

/// Appends fields to a row, putting a comma between them.
class RowBuilder {
public:
    explicit RowBuilder(std::string& row)
        : row_{&row} {
        row_->clear();
    }

    RowBuilder& text(std::string_view value) {
        separate();
        row_->append(value);
        return *this;
    }

    /// Any strong integer type (SequenceNumber, OrderId, Quantity, ...).
    template <typename Strong>
    RowBuilder& number(Strong value) {
        return text(std::to_string(value.value()));
    }

    RowBuilder& price(Price value) { return text(format_price(value)); }

    RowBuilder& price(const std::optional<Price>& value) {
        return value ? price(*value) : text("");
    }

    /// Two fields: the price and the quantity, or two empty fields.
    RowBuilder& level(const std::optional<PriceQuantity>& value) {
        if (!value) {
            return text("").text("");
        }
        return price(value->price).number(value->quantity);
    }

    /// Ends the row and writes it.
    void write_to(std::ostream& out) {
        row_->push_back('\n');
        out << *row_;
    }

private:
    void separate() {
        if (!first_) {
            row_->push_back(',');
        }
        first_ = false;
    }

    std::string* row_;
    bool first_{true};
};

} // namespace

CsvEventWriter::CsvEventWriter(OutputStreams streams, const SymbolTable& symbols)
    : streams_{streams}
    , symbols_{&symbols} {
    if (streams_.executions == nullptr || streams_.trades == nullptr ||
        streams_.market_data == nullptr) {
        throw std::invalid_argument{"CsvEventWriter: all three output streams are required"};
    }
    *streams_.executions << "seq,timestamp,symbol,order_id,client_id,side,status,filled_qty,"
                            "fill_price,remaining_qty,reason\n";
    *streams_.trades << "seq,timestamp,symbol,trade_id,buy_order_id,sell_order_id,price,"
                        "quantity,aggressor_side\n";
    *streams_.market_data << "seq,timestamp,symbol,event,bid_price,bid_qty,ask_price,ask_qty,"
                             "last_price,last_qty\n";
}

void CsvEventWriter::on_execution_report(const ExecutionReport& report) {
    RowBuilder{row_}
        .number(report.seq)
        .number(report.timestamp)
        .text(symbols_->name(report.instrument))
        .number(report.order_id)
        .number(report.client_id)
        .text(report.side ? to_string(*report.side) : "")
        .text(to_string(report.status))
        .number(report.filled_qty)
        .price(report.fill_price)
        .number(report.remaining_qty)
        .text(to_string(report.reason))
        .write_to(*streams_.executions);
}

void CsvEventWriter::on_trade(const Trade& trade) {
    RowBuilder{row_}
        .number(trade.seq)
        .number(trade.timestamp)
        .text(symbols_->name(trade.instrument))
        .number(trade.trade_id)
        .number(trade.buy_order_id)
        .number(trade.sell_order_id)
        .price(trade.price)
        .number(trade.quantity)
        .text(to_string(trade.aggressor_side))
        .write_to(*streams_.trades);
}

void CsvEventWriter::on_market_data(const MarketDataUpdate& update) {
    RowBuilder{row_}
        .number(update.seq)
        .number(update.timestamp)
        .text(symbols_->name(update.instrument))
        .text(to_string(update.event))
        .level(update.bid)
        .level(update.ask)
        .level(update.last)
        .write_to(*streams_.market_data);
}

} // namespace matching_engine::io
