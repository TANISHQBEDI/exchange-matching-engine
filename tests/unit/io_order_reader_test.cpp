// Tests for OrderReader: decoding the order file of SPEC §6.3.

#include "matching_engine/io/instruments.hpp"
#include "matching_engine/io/order_reader.hpp"
#include "matching_engine/message.hpp"
#include "matching_engine/validator.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "printers.hpp"

namespace mx = matching_engine;
namespace io = matching_engine::io;

namespace {

constexpr const char* kHeader =
    "timestamp,type,order_id,symbol,side,price,quantity,time_in_force,client_id\n";

io::SymbolTable acme_and_globx() {
    std::istringstream config{"symbol,tick_size,lot_size,min_price,max_price\n"
                              "ACME,0.01,1,0.01,10000.00\n"
                              "GLOBX,0.05,100,0.05,5000.00\n"};
    return io::SymbolTable{io::read_instruments(config)};
}

class OrderReaderTest : public ::testing::Test {
public:
    io::SymbolTable symbols = acme_and_globx();

    /// Reads every line of @p body (after the header).
    std::vector<io::OrderLine> read_all(const std::string& body) {
        std::istringstream in{std::string{kHeader} + body};
        io::OrderReader reader{in, symbols};
        std::vector<io::OrderLine> lines;
        while (auto line = reader.next()) {
            lines.push_back(*line);
        }
        return lines;
    }

    /// Reads a single line, which must be the only one.
    io::OrderLine read_one(const std::string& row) {
        const auto lines = read_all(row + "\n");
        if (lines.size() != 1) {
            ADD_FAILURE() << "expected one line, got " << lines.size();
            return {};
        }
        return lines.front();
    }

    /// Expects @p row to be malformed.
    void expect_malformed(const std::string& row) { EXPECT_TRUE(read_one(row).malformed) << row; }
};

} // namespace

// ---------------------------------------------------------------------------
// The SPEC §6.3 example, line by line
// ---------------------------------------------------------------------------

TEST_F(OrderReaderTest, DecodesTheSpecExample) {
    const auto lines = read_all("1000,LIMIT,1,ACME,BUY,100.00,500,GTC,11\n"
                                "1005,LIMIT,2,ACME,SELL,100.50,200,GTC,17\n"
                                "1010,MARKET,3,ACME,BUY,,150,IOC,42\n"
                                "1015,MODIFY,2,ACME,,100.40,50,,17\n"
                                "1020,CANCEL,1,ACME,,,,,11\n");

    const std::vector<io::OrderLine> expected{
        {
            .message =
                {
                    .timestamp = mx::Timestamp{1000},
                    .type = mx::OrderType::Limit,
                    .order_id = mx::OrderId{1},
                    .instrument = mx::InstrumentId{0},
                    .side = mx::Side::Buy,
                    .price = mx::Price{1'000'000},
                    .quantity = mx::Quantity{500},
                    .time_in_force = mx::TimeInForce::Gtc,
                    .client_id = mx::ClientId{11},
                },
            .line_number = 2,
        },
        {
            .message =
                {
                    .timestamp = mx::Timestamp{1005},
                    .type = mx::OrderType::Limit,
                    .order_id = mx::OrderId{2},
                    .instrument = mx::InstrumentId{0},
                    .side = mx::Side::Sell,
                    .price = mx::Price{1'005'000},
                    .quantity = mx::Quantity{200},
                    .time_in_force = mx::TimeInForce::Gtc,
                    .client_id = mx::ClientId{17},
                },
            .line_number = 3,
        },
        {
            .message =
                {
                    .timestamp = mx::Timestamp{1010},
                    .type = mx::OrderType::Market,
                    .order_id = mx::OrderId{3},
                    .instrument = mx::InstrumentId{0},
                    .side = mx::Side::Buy,
                    .price = std::nullopt,
                    .quantity = mx::Quantity{150},
                    .time_in_force = mx::TimeInForce::Ioc,
                    .client_id = mx::ClientId{42},
                },
            .line_number = 4,
        },
        {
            .message =
                {
                    .timestamp = mx::Timestamp{1015},
                    .type = mx::OrderType::Modify,
                    .order_id = mx::OrderId{2},
                    .instrument = mx::InstrumentId{0},
                    .price = mx::Price{1'004'000},
                    .quantity = mx::Quantity{50},
                    .client_id = mx::ClientId{17},
                },
            .line_number = 5,
        },
        {
            .message =
                {
                    .timestamp = mx::Timestamp{1020},
                    .type = mx::OrderType::Cancel,
                    .order_id = mx::OrderId{1},
                    .instrument = mx::InstrumentId{0},
                    .client_id = mx::ClientId{11},
                },
            .line_number = 6,
        },
    };
    ASSERT_EQ(lines.size(), expected.size());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        EXPECT_FALSE(lines.at(i).malformed) << "line " << lines.at(i).line_number;
        EXPECT_EQ(lines.at(i).message, expected.at(i).message) << "line " << i + 2;
        EXPECT_EQ(lines.at(i).line_number, expected.at(i).line_number);
    }
}

// ---------------------------------------------------------------------------
// File structure
// ---------------------------------------------------------------------------

TEST_F(OrderReaderTest, AMissingOrWrongHeaderIsFatal) {
    for (const std::string text : {
             "",
             "1000,LIMIT,1,ACME,BUY,100.00,500,GTC,11\n",
             "TIMESTAMP,TYPE,ORDER_ID,SYMBOL,SIDE,PRICE,QUANTITY,"
             "TIME_IN_FORCE,CLIENT_ID\n",
         }) {
        std::istringstream in{text};
        EXPECT_THROW(io::OrderReader(in, symbols), io::InputError) << text;
    }
}

TEST_F(OrderReaderTest, AHeaderOnlyFileHasNoMessages) {
    EXPECT_TRUE(read_all("").empty());
}

TEST_F(OrderReaderTest, SkipsBlankLinesButCountsThem) {
    const auto lines = read_all("\n1000,CANCEL,1,ACME,,,,,11\n\n1001,CANCEL,2,ACME,,,,,11\n");
    ASSERT_EQ(lines.size(), 2U);
    EXPECT_EQ(lines.at(0).line_number, 3U);
    EXPECT_EQ(lines.at(1).line_number, 5U);
}

TEST_F(OrderReaderTest, AcceptsWindowsLineEndings) {
    std::istringstream in{"timestamp,type,order_id,symbol,side,price,quantity,time_in_force,"
                          "client_id\r\n1000,LIMIT,1,ACME,BUY,100.00,500,GTC,11\r\n"};
    io::OrderReader reader{in, symbols};
    // No line at all would give line_number 0, so this also checks one was read.
    const io::OrderLine line = reader.next().value_or(io::OrderLine{});
    EXPECT_EQ(line.line_number, 2U);
    EXPECT_FALSE(line.malformed);
    EXPECT_EQ(line.message.client_id, mx::ClientId{11}); // not "11\r"
}

TEST_F(OrderReaderTest, AMalformedLineDoesNotStopTheFile) {
    const auto lines = read_all("garbage\n1000,CANCEL,1,ACME,,,,,11\n");
    ASSERT_EQ(lines.size(), 2U);
    EXPECT_TRUE(lines.at(0).malformed);
    EXPECT_FALSE(lines.at(1).malformed);
}

// ---------------------------------------------------------------------------
// Symbols
// ---------------------------------------------------------------------------

TEST_F(OrderReaderTest, ResolvesEachSymbolToItsInstrument) {
    EXPECT_EQ(read_one("1000,CANCEL,1,GLOBX,,,,,11").message.instrument, mx::InstrumentId{1});
}

TEST_F(OrderReaderTest, AnUnknownSymbolIsNotMalformed) {
    // The validator rejects it as UNKNOWN_SYMBOL, as for every input format.
    const io::OrderLine line = read_one("1000,LIMIT,1,ZZZ,BUY,100.00,500,GTC,11");
    EXPECT_FALSE(line.malformed);
    EXPECT_GE(line.message.instrument.value(), symbols.configured_count());
    EXPECT_EQ(symbols.name(line.message.instrument), "ZZZ");
}

// ---------------------------------------------------------------------------
// Checks left to the validator (same reason codes for every input format)
// ---------------------------------------------------------------------------

TEST_F(OrderReaderTest, LeavesContentChecksToTheValidator) {
    for (const std::string row : {
             "1000,LIMIT,1,ACME,BUY,100.00,0,GTC,11",  // INVALID_QUANTITY
             "1000,LIMIT,1,ACME,BUY,100.00,-5,GTC,11", // INVALID_QUANTITY
             "1000,LIMIT,1,ACME,BUY,0.00,5,GTC,11",    // INVALID_PRICE
             "1000,LIMIT,1,ACME,BUY,-1.00,5,GTC,11",   // INVALID_PRICE
             "1000,LIMIT,1,ACME,BUY,100.001,5,GTC,11", // PRICE_NOT_ON_TICK
             "1000,MARKET,1,ACME,BUY,100.00,5,IOC,11", // INVALID_PRICE
             "1000,MARKET,1,ACME,BUY,,5,GTC,11",       // INVALID_TIF
         }) {
        EXPECT_FALSE(read_one(row).malformed) << row;
    }
}

TEST_F(OrderReaderTest, AMarketOrderPriceIsDecodedForTheValidator) {
    EXPECT_EQ(read_one("1000,MARKET,1,ACME,BUY,100.00,5,IOC,11").message.price,
              mx::Price{1'000'000});
}

// ---------------------------------------------------------------------------
// MALFORMED: decoding problems
// ---------------------------------------------------------------------------

TEST_F(OrderReaderTest, WrongFieldCountIsMalformed) {
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,500,GTC");          // 8 fields
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,500,GTC,11,extra"); // 10 fields
}

TEST_F(OrderReaderTest, BadIdentityFieldsAreMalformed) {
    expect_malformed(",LIMIT,1,ACME,BUY,100.00,500,GTC,11");      // no timestamp
    expect_malformed("-1,LIMIT,1,ACME,BUY,100.00,500,GTC,11");    // negative timestamp
    expect_malformed("1e3,LIMIT,1,ACME,BUY,100.00,500,GTC,11");   // not an integer
    expect_malformed("1000,LIMIT,,ACME,BUY,100.00,500,GTC,11");   // no order ID
    expect_malformed("1000,LIMIT,x1,ACME,BUY,100.00,500,GTC,11"); // bad order ID
    expect_malformed("1000,LIMIT,1,,BUY,100.00,500,GTC,11");      // no symbol
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,500,GTC,");    // no client ID
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,500,GTC,+11"); // '+' not allowed
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,500,GTC, 11"); // no spaces
    expect_malformed("99999999999999999999,LIMIT,1,ACME,BUY,100.00,500,GTC,11"); // overflow
}

TEST_F(OrderReaderTest, AnUnknownTypeIsMalformed) {
    expect_malformed("1000,STOP,1,ACME,BUY,100.00,500,GTC,11");
    expect_malformed("1000,limit,1,ACME,BUY,100.00,500,GTC,11");
    expect_malformed("1000,,1,ACME,BUY,100.00,500,GTC,11");
}

TEST_F(OrderReaderTest, ANewOrderNeedsSideQuantityAndTif) {
    expect_malformed("1000,LIMIT,1,ACME,,100.00,500,GTC,11");     // no side
    expect_malformed("1000,LIMIT,1,ACME,HOLD,100.00,500,GTC,11"); // bad side
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,,GTC,11");     // no quantity
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,5.5,GTC,11");  // fractional quantity
    expect_malformed("1000,LIMIT,1,ACME,BUY,100.00,500,,11");     // no TIF
    expect_malformed("1000,MARKET,1,ACME,BUY,,500,DAY,11");       // bad TIF
}

TEST_F(OrderReaderTest, ALimitOrderNeedsAReadablePrice) {
    expect_malformed("1000,LIMIT,1,ACME,BUY,,500,GTC,11");        // no price
    expect_malformed("1000,LIMIT,1,ACME,BUY,abc,500,GTC,11");     // not a price
    expect_malformed("1000,LIMIT,1,ACME,BUY,1.00001,500,GTC,11"); // 5 decimals (§6.1)
    expect_malformed("1000,MARKET,1,ACME,BUY,abc,500,IOC,11");    // unreadable, even on market
}

TEST_F(OrderReaderTest, ACancelMustLeaveItsUnusedFieldsEmpty) {
    expect_malformed("1000,CANCEL,1,ACME,BUY,,,,11");    // side
    expect_malformed("1000,CANCEL,1,ACME,,100.00,,,11"); // price
    expect_malformed("1000,CANCEL,1,ACME,,,500,,11");    // quantity
    expect_malformed("1000,CANCEL,1,ACME,,,,GTC,11");    // TIF
}

TEST_F(OrderReaderTest, AModifyNeedsPriceAndQuantityButNoSideOrTif) {
    expect_malformed("1000,MODIFY,1,ACME,,,50,,11");           // no price
    expect_malformed("1000,MODIFY,1,ACME,,100.00,,,11");       // no quantity
    expect_malformed("1000,MODIFY,1,ACME,SELL,100.00,50,,11"); // side
    expect_malformed("1000,MODIFY,1,ACME,,100.00,50,GTC,11");  // TIF
}

// ---------------------------------------------------------------------------
// What a malformed line still reports (for its REJECTED report)
// ---------------------------------------------------------------------------

TEST_F(OrderReaderTest, AMalformedLineKeepsOnlyItsIdentityFields) {
    // Side, price and TIF decode fine; the quantity does not. Only the
    // identity survives, so nothing half-decoded can reach a report.
    const io::OrderLine line = read_one("1000,LIMIT,7,GLOBX,SELL,100.00,5.5,IOC,11");

    ASSERT_TRUE(line.malformed);
    const mx::Message expected{
        .timestamp = mx::Timestamp{1000},
        .type = mx::OrderType::Limit,
        .order_id = mx::OrderId{7},
        .instrument = mx::InstrumentId{1},
        .client_id = mx::ClientId{11},
    };
    EXPECT_EQ(line.message, expected); // price, side, TIF all back to defaults
}

TEST_F(OrderReaderTest, AMalformedLineWithoutASymbolNamesNoInstrument) {
    EXPECT_EQ(read_one("1000,LIMIT,7,,BUY,100.00,500,GTC,11").message.instrument,
              mx::kUnknownInstrument);
    EXPECT_EQ(read_one("not,a,valid,line").message.instrument, mx::kUnknownInstrument);
}
