// Tests for the fixed-point price parser (SPEC §6.1).
//
// parse_price turns the decimal text of a price ("100.50") into a Price in
// units of 1/kPriceScale (1'005'000). It is used by every text input: the CSV
// reader, the instrument config and the JSON gateway. It never uses floating
// point, because doubles cannot represent most decimal prices exactly.
//
// Accepted grammar (anything else is rejected with std::nullopt):
//
//     price    := [ '-' ] digits [ '.' decimals ]
//     digits   := one or more of 0-9
//     decimals := one to four of 0-9
//
// A rejected price becomes a MALFORMED rejection further up (SPEC §5.3).
// Negative prices ARE accepted here: they are well-formed numbers, and the
// validator rejects them later with the more precise INVALID_PRICE reason.

#include "matching_engine/price.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <ostream>
#include <string_view>
#include <type_traits>

namespace mx = matching_engine;

// ---------------------------------------------------------------------------
// Interface
// ---------------------------------------------------------------------------

// Takes the text by std::string_view: a cheap, non-owning view of characters,
// so callers can pass a std::string, a string literal or a slice of a CSV line
// without copying (Core Guidelines SL.str.2).
static_assert(
    std::is_same_v<decltype(mx::parse_price(std::string_view{})), std::optional<mx::Price>>);

// Parsing must never throw: bad input is reported through the return value.
// The parser sits on the hot path and is fuzzed with arbitrary bytes.
static_assert(noexcept(mx::parse_price(std::string_view{})));

// ---------------------------------------------------------------------------
// Valid prices
//
// These are *parameterized* tests: one test body (TEST_P) runs once for every
// entry in the table passed to INSTANTIATE_TEST_SUITE_P. Each entry shows up in
// the output as its own test, e.g. ValidPrices/ParsePriceValid.Parses/3.
// ---------------------------------------------------------------------------

// Helpers used only in this file go in an anonymous namespace, which gives
// them internal linkage: they cannot clash with a same-named helper in
// another test file (Core Guidelines SF.22).
namespace {

struct ValidCase {
    std::string_view text;
    std::int64_t expected; // raw value, in units of 1/10'000
};

// Lets GoogleTest print a readable name when a case fails, instead of raw bytes.
std::ostream& operator<<(std::ostream& out, const ValidCase& c) {
    return out << '"' << c.text << '"';
}

class ParsePriceValid : public ::testing::TestWithParam<ValidCase> {};
class ParsePriceInvalid : public ::testing::TestWithParam<std::string_view> {};

} // namespace

TEST_P(ParsePriceValid, Parses) {
    const ValidCase& c = GetParam();

    EXPECT_EQ(mx::parse_price(c.text), std::optional{mx::Price{c.expected}});
}

INSTANTIATE_TEST_SUITE_P(
    ValidPrices, ParsePriceValid,
    ::testing::Values(
        // Whole numbers: no decimal point at all
        ValidCase{"100", 1'000'000}, ValidCase{"1", 10'000}, ValidCase{"0", 0},

        // One to four decimals; missing digits count as zeros
        ValidCase{"100.5", 1'005'000}, ValidCase{"100.50", 1'005'000},
        ValidCase{"100.500", 1'005'000}, ValidCase{"100.5000", 1'005'000},
        ValidCase{"100.25", 1'002'500}, ValidCase{"0.0001", 1}, // the smallest representable step
        ValidCase{"0.01", 100}, ValidCase{"99.9999", 999'999},

        // Leading zeros are harmless
        ValidCase{"007.50", 75'000}, ValidCase{"0.5", 5'000},

        // Negative numbers parse; the validator rejects them (INVALID_PRICE)
        ValidCase{"-1.25", -12'500}, ValidCase{"-0.0001", -1},

        // The largest value that fits in int64_t
        ValidCase{"922337203685477.5807", std::numeric_limits<std::int64_t>::max()}));

// ---------------------------------------------------------------------------
// Invalid prices: every one of these must return std::nullopt
// ---------------------------------------------------------------------------

TEST_P(ParsePriceInvalid, IsRejected) {
    EXPECT_EQ(mx::parse_price(GetParam()), std::nullopt) << "input: \"" << GetParam() << '"';
}

INSTANTIATE_TEST_SUITE_P(Empty, ParsePriceInvalid, ::testing::Values(""));

INSTANTIATE_TEST_SUITE_P(MissingDigits, ParsePriceInvalid,
                         ::testing::Values("-",     // sign only
                                           ".",     // point only
                                           "-.",    // sign and point only
                                           ".5",    // no digit before the point
                                           "5.",    // no digit after the point
                                           "-.5")); // no digit before the point, negative

INSTANTIATE_TEST_SUITE_P(TooManyDecimals, ParsePriceInvalid,
                         // SPEC §6.1: more than four decimals is malformed, even
                         // when the extra digits are zeros.
                         ::testing::Values("1.23456", "100.50000", "0.00001"));

INSTANTIATE_TEST_SUITE_P(NotADecimalNumber, ParsePriceInvalid,
                         ::testing::Values("abc", "1a", "a1",
                                           "1.2.3", // two points
                                           "1,000", // thousands separator
                                           "1e5",   // scientific notation
                                           "0x10",  // hexadecimal
                                           "+5",    // explicit plus sign
                                           "--1",   // double minus
                                           "1-",    // sign in the wrong place
                                           "1.5-",  // sign in the wrong place
                                           "5.-1",  // sign in the decimals
                                           "inf",   // not a finite number
                                           "nan")); // not a number

INSTANTIATE_TEST_SUITE_P(Whitespace, ParsePriceInvalid,
                         // Trimming is the CSV reader's job, not the parser's.
                         ::testing::Values(" 5", "5 ", "1 0", "\t5", "5\n"));

INSTANTIATE_TEST_SUITE_P(Overflow, ParsePriceInvalid,
                         // The value must fit in int64_t after scaling by 10'000.
                         // Checking for overflow BEFORE multiplying is required:
                         // signed overflow is undefined behaviour in C++.
                         ::testing::Values("922337203685477.5808",  // max + 1 unit
                                           "922337203685478",       // whole part too big
                                           "99999999999999999999",  // far too big
                                           "-922337203685477.5809", // magnitude above max, negative
                                           "100000000000000000000000000000.0"));

// ---------------------------------------------------------------------------
// Edge cases that are easy to get wrong
// ---------------------------------------------------------------------------

TEST(ParsePrice, StopsAtTheEndOfTheViewNotAtANullCharacter) {
    // A string_view is a pointer plus a length and is NOT null-terminated.
    // The parser must only read text.size() characters. Here the view covers
    // "12" out of "12.5", so the result must be 12, not 12.5.
    constexpr std::string_view full = "12.5";

    EXPECT_EQ(mx::parse_price(full.substr(0, 2)), std::optional{mx::Price{120'000}});
}

TEST(ParsePrice, RejectsAnEmbeddedNullCharacter) {
    // An embedded '\0' is just another invalid character. Code that relies on
    // C-string functions (strlen, atoi, strtol) would stop at it and wrongly
    // accept "1".
    constexpr std::string_view with_null{"1\0"
                                         "5",
                                         3};

    EXPECT_EQ(mx::parse_price(with_null), std::nullopt);
}

TEST(ParsePrice, MinusZeroIsZero) {
    // "-0" is a well-formed number. It equals 0, and the validator rejects a
    // zero limit price later (INVALID_PRICE).
    EXPECT_EQ(mx::parse_price("-0"), std::optional{mx::Price{0}});
    EXPECT_EQ(mx::parse_price("-0.0000"), std::optional{mx::Price{0}});
}
