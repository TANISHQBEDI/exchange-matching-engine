// Tests for the instrument config reader (SPEC §6.2) and SymbolTable.

#include "matching_engine/io/instruments.hpp"
#include "matching_engine/validator.hpp"

#include <gtest/gtest.h>

#include <sstream>
#include <string>
#include <vector>

#include "printers.hpp"

namespace mx = matching_engine;
namespace io = matching_engine::io;

namespace {

constexpr const char* kHeader = "symbol,tick_size,lot_size,min_price,max_price\n";

std::vector<io::Instrument> read(const std::string& text) {
    std::istringstream in{text};
    return io::read_instruments(in);
}

/// The text of the InputError that reading @p text throws, or "" if none.
std::string error_of(const std::string& text) {
    try {
        static_cast<void>(read(text));
    } catch (const io::InputError& error) {
        return error.what();
    }
    return "";
}

} // namespace

// ---------------------------------------------------------------------------
// read_instruments: valid files
// ---------------------------------------------------------------------------

TEST(ReadInstruments, ReadsTheSpecExample) {
    const auto instruments = read(std::string{kHeader} + "ACME,0.01,1,0.01,10000.00\n"
                                                         "GLOBX,0.05,100,0.05,5000.00\n");

    ASSERT_EQ(instruments.size(), 2U);
    EXPECT_EQ(instruments.at(0).symbol, "ACME");
    EXPECT_EQ(instruments.at(0).spec, (mx::InstrumentSpec{
                                          .tick_size = mx::Price{100},
                                          .lot_size = mx::Quantity{1},
                                          .min_price = mx::Price{100},
                                          .max_price = mx::Price{100'000'000},
                                      }));
    EXPECT_EQ(instruments.at(1).symbol, "GLOBX");
    EXPECT_EQ(instruments.at(1).spec.lot_size, mx::Quantity{100});
}

TEST(ReadInstruments, AcceptsWindowsLineEndingsAndBlankLines) {
    const auto instruments = read("symbol,tick_size,lot_size,min_price,max_price\r\n"
                                  "\r\n"
                                  "ACME,0.01,1,0.01,10000.00\r\n"
                                  "\n");
    ASSERT_EQ(instruments.size(), 1U);
    EXPECT_EQ(instruments.at(0).symbol, "ACME");
}

TEST(ReadInstruments, AcceptsAOnePointBand) {
    EXPECT_EQ(read(std::string{kHeader} + "ACME,0.01,1,5.00,5.00\n").size(), 1U);
}

TEST(ReadInstruments, SpecsOfKeepsTheOrder) {
    const auto instruments = read(std::string{kHeader} + "ACME,0.01,1,0.01,10000.00\n"
                                                         "GLOBX,0.05,100,0.05,5000.00\n");
    const auto specs = io::specs_of(instruments);
    ASSERT_EQ(specs.size(), 2U);
    EXPECT_EQ(specs.at(0), instruments.at(0).spec);
    EXPECT_EQ(specs.at(1), instruments.at(1).spec);
}

// ---------------------------------------------------------------------------
// read_instruments: every invalid config is a fatal error naming the line
// ---------------------------------------------------------------------------

namespace {

struct BadConfig {
    const char* name;
    std::string text;
    const char* expected_in_message;
};

class ReadInstrumentsRejects : public ::testing::TestWithParam<BadConfig> {};

} // namespace

TEST_P(ReadInstrumentsRejects, WithAMessageThatNamesTheProblem) {
    const std::string message = error_of(GetParam().text);
    ASSERT_FALSE(message.empty()) << "no InputError was thrown";
    EXPECT_NE(message.find(GetParam().expected_in_message), std::string::npos) << message;
}

INSTANTIATE_TEST_SUITE_P(
    InvalidConfigs, ReadInstrumentsRejects,
    ::testing::Values(
        BadConfig{"EmptyFile", "", "line 1: expected the header"},
        BadConfig{"WrongHeader", "symbol,tick,lot,min,max\nACME,0.01,1,0.01,1.00\n",
                  "line 1: expected the header"},
        BadConfig{"NoInstruments", kHeader, "no instruments"},
        BadConfig{"TooFewFields", std::string{kHeader} + "ACME,0.01,1,0.01\n",
                  "line 2: expected 5 fields, found 4"},
        BadConfig{"TooManyFields", std::string{kHeader} + "ACME,0.01,1,0.01,1.00,x\n",
                  "line 2: expected 5 fields, found 6"},
        BadConfig{"EmptySymbol", std::string{kHeader} + ",0.01,1,0.01,1.00\n", "line 2: symbol"},
        BadConfig{"SymbolTooLong", std::string{kHeader} + "ABCDEFGHI,0.01,1,0.01,1.00\n",
                  "line 2: symbol"},
        BadConfig{"SymbolWithSpace", std::string{kHeader} + "AC ME,0.01,1,0.01,1.00\n",
                  "line 2: symbol"},
        BadConfig{"DuplicateSymbol",
                  std::string{kHeader} + "ACME,0.01,1,0.01,1.00\nACME,0.01,1,0.01,1.00\n",
                  "line 3: duplicate symbol 'ACME'"},
        BadConfig{"ZeroTick", std::string{kHeader} + "ACME,0,1,0.01,1.00\n", "line 2: tick_size"},
        BadConfig{"BadTick", std::string{kHeader} + "ACME,abc,1,0.01,1.00\n", "line 2: tick_size"},
        BadConfig{"ZeroLot", std::string{kHeader} + "ACME,0.01,0,0.01,1.00\n", "line 2: lot_size"},
        BadConfig{"NegativeLot", std::string{kHeader} + "ACME,0.01,-5,0.01,1.00\n",
                  "line 2: lot_size"},
        BadConfig{"FractionalLot", std::string{kHeader} + "ACME,0.01,1.5,0.01,1.00\n",
                  "line 2: lot_size"},
        BadConfig{"ZeroMinPrice", std::string{kHeader} + "ACME,0.01,1,0,1.00\n",
                  "line 2: min_price"},
        BadConfig{"BadMaxPrice", std::string{kHeader} + "ACME,0.01,1,0.01,\n", "line 2: max_price"},
        BadConfig{"InvertedBand", std::string{kHeader} + "ACME,0.01,1,2.00,1.00\n",
                  "line 2: min_price must not be greater than max_price"}),
    [](const ::testing::TestParamInfo<BadConfig>& param_info) {
        return std::string{param_info.param.name}; // "info" would shadow the macro's own parameter
    });

// ---------------------------------------------------------------------------
// SymbolTable
// ---------------------------------------------------------------------------

namespace {

class SymbolTableTest : public ::testing::Test {
public:
    io::SymbolTable symbols{read(std::string{kHeader} + "ACME,0.01,1,0.01,10000.00\n"
                                                        "GLOBX,0.05,100,0.05,5000.00\n")};
};

} // namespace

TEST_F(SymbolTableTest, ConfiguredSymbolsGetIdsInConfigOrder) {
    EXPECT_EQ(symbols.configured_count(), 2U);
    EXPECT_EQ(symbols.intern("ACME"), mx::InstrumentId{0});
    EXPECT_EQ(symbols.intern("GLOBX"), mx::InstrumentId{1});
    EXPECT_EQ(symbols.name(mx::InstrumentId{0}), "ACME");
    EXPECT_EQ(symbols.name(mx::InstrumentId{1}), "GLOBX");
}

TEST_F(SymbolTableTest, AnUnknownSymbolGetsAnIdOutsideTheConfiguredRange) {
    const mx::InstrumentId zzz = symbols.intern("ZZZ");

    EXPECT_GE(zzz.value(), symbols.configured_count()); // so the validator rejects it
    EXPECT_EQ(symbols.name(zzz), "ZZZ");                // and the output still names it
    EXPECT_EQ(symbols.intern("ZZZ"), zzz);              // stable on repeat
    EXPECT_EQ(symbols.configured_count(), 2U);          // not added to the config
}

TEST_F(SymbolTableTest, NameOfAnUnassignedIdIsEmpty) {
    EXPECT_EQ(symbols.name(mx::InstrumentId{99}), "");
    EXPECT_EQ(symbols.name(mx::kUnknownInstrument), "");
}
