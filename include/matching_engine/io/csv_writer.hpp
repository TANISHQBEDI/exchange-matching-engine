/// @file
/// @brief Writes the engine's output as the three CSV files of SPEC §7.

#ifndef MATCHING_ENGINE_IO_CSV_WRITER_HPP
#define MATCHING_ENGINE_IO_CSV_WRITER_HPP

#include "matching_engine/event_sink.hpp"
#include "matching_engine/events.hpp"
#include "matching_engine/io/instruments.hpp"

#include <ostream>
#include <string>

namespace matching_engine::io {

/// The three output streams of SPEC §7.1 – §7.3.
struct OutputStreams {
    std::ostream* executions{nullptr};  ///< executions.csv
    std::ostream* trades{nullptr};      ///< trades.csv
    std::ostream* market_data{nullptr}; ///< market_data.csv
};

/// @brief An EventSink that writes each event as one CSV row.
///
/// Plug it in as the Engine's output. The format is byte-exact (SPEC §7):
/// a header row in each file, prices with exactly four decimals, empty fields
/// where nothing applies, `\n` line endings and no trailing whitespace. Two
/// runs on the same input therefore produce identical files, which is what
/// the golden-file tests and the CI determinism check compare.
class CsvEventWriter final : public EventSink {
public:
    /// Writes the three header rows.
    /// @param streams All three must be non-null and outlive the writer.
    /// @param symbols Names the instruments. Must outlive the writer.
    CsvEventWriter(OutputStreams streams, const SymbolTable& symbols);

    void on_execution_report(const ExecutionReport& report) override;
    void on_trade(const Trade& trade) override;
    void on_market_data(const MarketDataUpdate& update) override;

private:
    OutputStreams streams_;
    const SymbolTable* symbols_; // pointer, not reference: see C.12
    std::string row_;            // reused for every row, so writing doesn't allocate per row
};

} // namespace matching_engine::io

#endif // MATCHING_ENGINE_IO_CSV_WRITER_HPP
