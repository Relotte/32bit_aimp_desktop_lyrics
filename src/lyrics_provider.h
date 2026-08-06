#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct LyricLine {
    int time_ms = 0;
    std::wstring text;        // original text
    std::wstring translation; // translation of the same line (bilingual LRC,
                              // may be empty when the line has no translation)
};

struct LyricData {
    std::wstring title;
    std::wstring artist;
    int offset_ms = 0;
    // Number of lines created from real timestamp tags ([mm:ss.xx]).
    // Used to distinguish "no usable synced lyrics" from plain-text content.
    int timed_lines = 0;
    std::vector<LyricLine> lines; // sorted by time_ms ascending
};

// Parse LRC-formatted string into structured LyricData.
// Returns true on success. On failure, fills `lines` with raw text (one entry per line, time_ms=0).
bool ParseLRC(const std::wstring& content, LyricData& out);
bool ParseLRC(const std::string& content, LyricData& out);

// Binary search for the line index whose time_ms <= current_ms.
// Returns the index, or -1 if no line has passed yet.
int FindLineIndex(const LyricData& data, int current_ms);
