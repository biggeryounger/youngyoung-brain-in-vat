#pragma once

#include <cstddef>
#include <string>

namespace vat::desktop {

struct DiagnosticsRecord {
    std::string when;       // wall-clock timestamp
    std::string heard;      // recognized player text
    std::string imagery;    // association hint for this turn
    std::string outcome;    // model answer or the fallback reason
    std::string elapsedMs;  // model round trip in milliseconds
    std::string prompt;
    std::string thinking;
    std::string output;
};

// "YYYY-MM-DD HH:MM:SS" in local time.
std::string diagnosticsTimestamp();

// Human-readable block shown in the panel and appended to the log file.
std::string formatDiagnostics(const DiagnosticsRecord& record);

// Appends a block to the log file. Rotates to "<path>.1" once the file grows
// beyond maxBytes. Diagnostics never touch the nurture snapshot.
bool appendDiagnostics(const std::string& path, const std::string& block,
                       std::size_t maxBytes = 1024 * 1024);

} // namespace vat::desktop
