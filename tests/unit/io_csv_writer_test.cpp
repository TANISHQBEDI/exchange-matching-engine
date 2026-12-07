// Tests for CsvEventWriter: the byte-exact output files of SPEC §7.

#include "matching_engine/engine.hpp"
#include "matching_engine/events.hpp"
#include "matching_engine/io/csv_writer.hpp"
#include "matching_engine/io/instruments.hpp"
#include "matching_engine/io/order_reader.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>

#include "printers.hpp"

namespace mx = matching_engine;
namespace io = matching_engine::io;

namespace {

constexpr const char* kExecutionsHeader =
    "seq,timestamp,symbol,order_id,client_id,side,status,filled_qty,fill_price,remaining_qty,"
    "reason\n";
constexpr const char* kTradesHeader =
    "seq,timestamp,symbol,trade_id,buy_order_id,sell_order_id,price,quantity,aggressor_side\n";
constexpr const char* kMarketDataHeader =
    "seq,timestamp,symbol,event,bid_price,bid_qty,ask_price,ask_qty,last_price,last_qty\n";

std::vector<io::Instrument> spec_instruments() {
    std::istringstream config{"symbol,tick_size,lot_size,min_price,max_price\n"
                              "ACME,0.01,1,0.01,10000.00\n"
                              "GLOBX,0.05,100,0.05,5000.00\n"};
    return io::read_instruments(config);
}

class CsvWriterTest : public ::testing::Test {
public:
    std::vector<io::Instrument> instruments = spec_instruments();
    io::SymbolTable symbols{instruments};
    std::ostringstream executions;
    std::ostringstream trades;
    std::ostringstream market_data;
    io::CsvEventWriter writer{
        {.executions = &executions, .trades = &trades, .market_data = &market_data}, symbols};

    /// The rows written after the header.
    static std::string body(const std::ostringstream& out, const char* header) {
        const std::string text = out.str();
        EXPECT_EQ(text.rfind(header, 0), 0U) << "missing header";
        return text.substr(std::string{header}.size());
    }
};

} // namespace

TEST_F(CsvWriterTest, WritesTheHeadersImmediately) {
    EXPECT_EQ(executions.str(), kExecutionsHeader);
    EXPECT_EQ(trades.str(), kTradesHeader);
    EXPECT_EQ(market_data.str(), kMarketDataHeader);
}

TEST_F(CsvWriterTest, RequiresAllThreeStreams) {
    std::ostringstream out;
    EXPECT_THROW(
        io::CsvEventWriter({.executions = &out, .trades = &out, .market_data = nullptr}, symbols),
        std::invalid_argument);
}

// ---------------------------------------------------------------------------
// executions.csv (§7.1)
// ---------------------------------------------------------------------------

TEST_F(CsvWriterTest, WritesAFillWithItsPrice) {
    writer.on_execution_report(mx::ExecutionReport{
        .seq = mx::SequenceNumber{5},
        .timestamp = mx::Timestamp{1010},
        .instrument = mx::InstrumentId{0},
        .order_id = mx::OrderId{3},
        .client_id = mx::ClientId{42},
        .side = mx::Side::Buy,
        .status = mx::ExecStatus::PartiallyFilled,
        .filled_qty = mx::Quantity{100},
        .fill_price = mx::Price{1'005'000},
        .remaining_qty = mx::Quantity{50},
    });
    EXPECT_EQ(body(executions, kExecutionsHeader),
              "5,1010,ACME,3,42,BUY,PARTIALLY_FILLED,100,100.5000,50,\n");
}

TEST_F(CsvWriterTest, LeavesFillPriceEmptyAndWritesTheReason) {
    writer.on_execution_report(mx::ExecutionReport{
        .seq = mx::SequenceNumber{9},
        .timestamp = mx::Timestamp{1020},
        .instrument = mx::InstrumentId{1},
        .order_id = mx::OrderId{1},
        .client_id = mx::ClientId{11},
        .side = mx::Side::Sell,
        .status = mx::ExecStatus::Cancelled,
        .remaining_qty = mx::Quantity{0},
        .reason = mx::Reason::ClientRequest,
    });
    EXPECT_EQ(body(executions, kExecutionsHeader),
              "9,1020,GLOBX,1,11,SELL,CANCELLED,0,,0,CLIENT_REQUEST\n");
}

TEST_F(CsvWriterTest, LeavesSideEmptyWhenTheReportHasNone) {
    writer.on_execution_report(mx::ExecutionReport{
        .seq = mx::SequenceNumber{1},
        .timestamp = mx::Timestamp{1000},
        .instrument = mx::InstrumentId{0},
        .order_id = mx::OrderId{8},
        .client_id = mx::ClientId{11},
        .side = std::nullopt,
        .status = mx::ExecStatus::Rejected,
        .reason = mx::Reason::UnknownOrder,
    });
    EXPECT_EQ(body(executions, kExecutionsHeader),
              "1,1000,ACME,8,11,,REJECTED,0,,0,UNKNOWN_ORDER\n");
}

TEST_F(CsvWriterTest, NamesUnknownSymbolsAsSentAndUnreadableOnesAsEmpty) {
    const mx::InstrumentId zzz = symbols.intern("ZZZ");
    writer.on_execution_report(mx::ExecutionReport{
        .seq = mx::SequenceNumber{1},
        .instrument = zzz,
        .status = mx::ExecStatus::Rejected,
        .reason = mx::Reason::UnknownSymbol,
    });
    writer.on_execution_report(mx::ExecutionReport{
        .seq = mx::SequenceNumber{2},
        .instrument = mx::kUnknownInstrument,
        .status = mx::ExecStatus::Rejected,
        .reason = mx::Reason::Malformed,
    });
    EXPECT_EQ(body(executions, kExecutionsHeader), "1,0,ZZZ,0,0,,REJECTED,0,,0,UNKNOWN_SYMBOL\n"
                                                   "2,0,,0,0,,REJECTED,0,,0,MALFORMED\n");
}

// ---------------------------------------------------------------------------
// trades.csv (§7.2)
// ---------------------------------------------------------------------------

TEST_F(CsvWriterTest, WritesATrade) {
    writer.on_trade(mx::Trade{
        .seq = mx::SequenceNumber{4},
        .timestamp = mx::Timestamp{1010},
        .instrument = mx::InstrumentId{0},
        .trade_id = mx::TradeId{1},
        .buy_order_id = mx::OrderId{3},
        .sell_order_id = mx::OrderId{2},
        .price = mx::Price{1'005'000},
        .quantity = mx::Quantity{150},
        .aggressor_side = mx::Side::Buy,
    });
    EXPECT_EQ(body(trades, kTradesHeader), "4,1010,ACME,1,3,2,100.5000,150,BUY\n");
}

// ---------------------------------------------------------------------------
// market_data.csv (§7.3)
// ---------------------------------------------------------------------------

TEST_F(CsvWriterTest, WritesABboWithBothSides) {
    writer.on_market_data(mx::MarketDataUpdate{
        .seq = mx::SequenceNumber{3},
        .timestamp = mx::Timestamp{1005},
        .instrument = mx::InstrumentId{0},
        .event = mx::MarketDataEvent::Bbo,
        .bid = mx::PriceQuantity{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}},
        .ask = mx::PriceQuantity{.price = mx::Price{1'005'000}, .quantity = mx::Quantity{200}},
    });
    EXPECT_EQ(body(market_data, kMarketDataHeader),
              "3,1005,ACME,BBO,100.0000,500,100.5000,200,,\n");
}

TEST_F(CsvWriterTest, LeavesAnEmptySideOfTheBboEmpty) {
    writer.on_market_data(mx::MarketDataUpdate{
        .seq = mx::SequenceNumber{2},
        .timestamp = mx::Timestamp{1000},
        .instrument = mx::InstrumentId{0},
        .event = mx::MarketDataEvent::Bbo,
        .bid = mx::PriceQuantity{.price = mx::Price{1'000'000}, .quantity = mx::Quantity{500}},
    });
    EXPECT_EQ(body(market_data, kMarketDataHeader), "2,1000,ACME,BBO,100.0000,500,,,,\n");
}

TEST_F(CsvWriterTest, WritesATradeUpdateWithOnlyTheLastFields) {
    writer.on_market_data(mx::MarketDataUpdate{
        .seq = mx::SequenceNumber{7},
        .timestamp = mx::Timestamp{1010},
        .instrument = mx::InstrumentId{0},
        .event = mx::MarketDataEvent::Trade,
        .last = mx::PriceQuantity{.price = mx::Price{1'005'000}, .quantity = mx::Quantity{150}},
    });
    EXPECT_EQ(body(market_data, kMarketDataHeader), "7,1010,ACME,TRADE,,,,,100.5000,150\n");
}

// ---------------------------------------------------------------------------
// End to end: order CSV in, three CSVs out
// ---------------------------------------------------------------------------

TEST_F(CsvWriterTest, ReplaysTheSpecWorkedExampleIntoTheSpecOutput) {
    // SPEC §8.3: resting sell 100 @ 100.00, then a buy of 150 @ 100.00 that
    // fills 100 and rests 50. Run through the real reader, engine and writer.
    std::istringstream orders{
        "timestamp,type,order_id,symbol,side,price,quantity,time_in_force,client_id\n"
        "1000,LIMIT,1,ACME,SELL,100.00,100,GTC,17\n"
        "1005,LIMIT,2,ACME,BUY,100.00,150,GTC,11\n"
        "1010,CANCEL,2,ACME,,,,,99\n"
        "1015,LIMIT,3,ACME,BUY,abc,10,GTC,11\n"};
    mx::Engine engine{io::specs_of(instruments), writer};
    io::OrderReader reader{orders, symbols};
    while (const auto line = reader.next()) {
        if (line->malformed) {
            engine.reject_malformed(line->message);
        } else {
            engine.process(line->message);
        }
    }

    EXPECT_EQ(body(executions, kExecutionsHeader),
              "1,1000,ACME,1,17,SELL,ACCEPTED,0,,100,\n"
              "3,1005,ACME,2,11,BUY,ACCEPTED,0,,150,\n"
              "5,1005,ACME,1,17,SELL,FILLED,100,100.0000,0,\n"
              "6,1005,ACME,2,11,BUY,PARTIALLY_FILLED,100,100.0000,50,\n"
              "9,1010,ACME,2,99,,REJECTED,0,,0,NOT_OWNER\n"
              "10,1015,ACME,3,11,,REJECTED,0,,0,MALFORMED\n");
    EXPECT_EQ(body(trades, kTradesHeader), "4,1005,ACME,1,2,1,100.0000,100,BUY\n");
    EXPECT_EQ(body(market_data, kMarketDataHeader), "2,1000,ACME,BBO,,,100.0000,100,,\n"
                                                    "7,1005,ACME,TRADE,,,,,100.0000,100\n"
                                                    "8,1005,ACME,BBO,100.0000,50,,,,\n");
}
