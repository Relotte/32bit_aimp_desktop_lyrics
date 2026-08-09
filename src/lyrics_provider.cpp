#include "lyrics_provider.h"
#include "simple_chardet.h"

#include <algorithm>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <windows.h>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static bool all_digits(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s)
        if (c < L'0' || c > L'9') return false;
    return true;
}

static int parse_timestamp(const std::wstring& s) {
    // "[mm:ss.xx]" or "[mm:ss.xxx]"
    if (s.size() < 4 || s[0] != L'[')
        return -1;
    auto close = s.find(L']', 1);
    if (close == std::wstring::npos)
        return -1;
    auto inner = s.substr(1, close - 1);
    auto dot = inner.find(L'.');
    if (dot == std::wstring::npos) {
        // "[mm:ss]"
        auto colon = inner.find(L':');
        if (colon == std::wstring::npos) return -1;
        if (!all_digits(inner.substr(0, colon)) ||
            !all_digits(inner.substr(colon + 1))) return -1;
        int min = std::wcstol(inner.substr(0, colon).c_str(), nullptr, 10);
        int sec = std::wcstol(inner.substr(colon + 1).c_str(), nullptr, 10);
        return (min * 60 + sec) * 1000;
    }
    auto colon = inner.find(L':');
    if (colon == std::wstring::npos) return -1;
    if (!all_digits(inner.substr(0, colon)) ||
        !all_digits(inner.substr(colon + 1, dot - colon - 1)) ||
        !all_digits(inner.substr(dot + 1))) return -1;
    int min  = std::wcstol(inner.substr(0, colon).c_str(), nullptr, 10);
    int sec  = std::wcstol(inner.substr(colon + 1, dot - colon - 1).c_str(), nullptr, 10);
    int frac = std::wcstol(inner.substr(dot + 1).c_str(), nullptr, 10);
    // Normalise to milliseconds (2-digit or 3-digit fraction)
    if (inner.size() - dot - 1 == 2) frac *= 10;
    return (min * 60 + sec) * 1000 + frac;
}

static std::wstring trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == L' ' || s[b] == L'\t' || s[b] == L'\r')) ++b;
    while (e > b && (s[e-1] == L' ' || s[e-1] == L'\t' || s[e-1] == L'\r')) --e;
    return s.substr(b, e - b);
}

// Enhanced LRC word timestamps look like <mm:ss[.fff]> (fraction precision
// varies: <03:46.300>, <03:46.3>, <03:46>). Strip them from the displayed
// text; word-level highlighting is not implemented yet. A colon is required
// so ordinary text like "<3" or "<1.2>" is never mistaken for a tag.
static std::wstring strip_word_tags(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == L'<') {
            auto close = s.find(L'>', i + 1);
            if (close != std::wstring::npos) {
                std::wstring inner = s.substr(i + 1, close - i - 1);
                auto colon = inner.find(L':');
                if (colon != std::wstring::npos) {
                    std::wstring sec = inner.substr(colon + 1);
                    auto dot = sec.find(L'.');
                    bool ok = all_digits(inner.substr(0, colon));
                    if (ok && dot == std::wstring::npos) {
                        ok = all_digits(sec);
                    } else if (ok) {
                        ok = all_digits(sec.substr(0, dot)) &&
                             all_digits(sec.substr(dot + 1)) &&
                             sec.find(L'.', dot + 1) == std::wstring::npos;
                    }
                    if (ok) {
                        i = close + 1;   // skip the whole <...> tag
                        continue;
                    }
                }
            }
        }
        out += s[i++];
    }
    return out;
}

static bool parse_meta(const std::wstring& line, LyricData& out) {
    if (line.size() < 4 || line[0] != L'[') return false;
    auto close = line.find(L']', 1);
    if (close == std::wstring::npos) return false;
    auto inner = line.substr(1, close - 1);
    auto colon = inner.find(L':');
    if (colon == std::wstring::npos) return false;
    auto key   = inner.substr(0, colon + 1);
    auto value = trim(inner.substr(colon + 1));

    if (key == L"ti:") {
        out.title = value;
        return true;
    }
    if (key == L"ar:") {
        out.artist = value;
        return true;
    }
    if (key == L"offset:") {
        out.offset_ms = std::wcstol(value.c_str(), nullptr, 10);
        return true;
    }
    // Unknown [key:value] tags (e.g. [al:...], [by:...]) are metadata too -
    // consume them so they never render as lyric lines.
    return true;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

bool ParseLRC(const std::wstring& content, LyricData& out) {
    out = LyricData{};
    std::wistringstream iss(content);
    std::wstring line;
    std::vector<LyricLine> raw;
    std::vector<bool> raw_timed;   // parallel: entry came from a timestamp tag

    while (std::getline(iss, line)) {
        line = trim(line);
        if (line.empty()) continue;

        // Collect all timestamps on this line
        std::vector<int> stamps;
        size_t pos = 0;
        while (pos < line.size() && line[pos] == L'[') {
            auto close = line.find(L']', pos);
            if (close == std::wstring::npos) break;
            auto tag = line.substr(pos, close - pos + 1);
            auto t = parse_timestamp(tag);
            if (t >= 0) {
                stamps.push_back(t);
                pos = close + 1;
            } else {
                break; // not a timestamp
            }
        }

        if (!stamps.empty()) {
            auto text = trim(line.substr(pos));
            text = strip_word_tags(text);
            // Ignore empty lyric lines (e.g. "[00:05.00]") - they carry no
            // text and would otherwise blank the display.
            if (!text.empty()) {
                for (int t : stamps) {
                    raw.push_back({t, text});
                    raw_timed.push_back(true);
                    ++out.timed_lines;
                }
            }
        } else {
            // Not a timed line - maybe meta
            if (!parse_meta(line, out)) {
                // Fallback: treat as untimed lyric
                raw.push_back({0, strip_word_tags(line)});
                raw_timed.push_back(false);
            }
        }
    }

    std::sort(raw.begin(), raw.end(),
              [](const LyricLine& a, const LyricLine& b) { return a.time_ms < b.time_ms; });

    // Bilingual LRCs repeat the same timestamp twice: first the original,
    // then the translation. Merge such pairs into one entry. Lines without a
    // translation keep an empty translation (pairs are not required). Only
    // entries that came from real timestamp tags are paired - untimed
    // plain-text fallback lines (time 0) must stay separate.
    std::vector<LyricLine> merged;
    merged.reserve(raw.size());
    bool prev_timed = false;
    for (size_t i = 0; i < raw.size(); ++i) {
        const auto& ln = raw[i];
        if (!merged.empty() && prev_timed && raw_timed[i] &&
            merged.back().time_ms == ln.time_ms) {
            if (merged.back().translation.empty() && merged.back().text != ln.text)
                merged.back().translation = ln.text;
            // duplicate timestamp with identical text (or an extra 3rd line):
            // keep the first entry and ignore the rest
        } else {
            merged.push_back(ln);
        }
        prev_timed = raw_timed[i];
    }

    out.lines = std::move(merged);
    return !out.lines.empty();
}

// ---------------------------------------------------------------------------
// Encoding detection / decoding (simple_chardet)
// ---------------------------------------------------------------------------

static std::wstring mb_to_wide(UINT cp, const char* p, int n) {
    if (n <= 0) return {};
    int wlen = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, p, n, nullptr, 0);
    if (wlen <= 0)
        wlen = MultiByteToWideChar(cp, 0, p, n, nullptr, 0);  // lenient fallback
    if (wlen <= 0) return {};
    std::wstring out(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(cp, 0, p, n, &out[0], wlen);
    return out;
}

static std::wstring decode_utf16(const char* p, size_t n, bool big_endian) {
    const auto* b = reinterpret_cast<const unsigned char*>(p);
    size_t off = 0;
    // The detector only reports UTF-16 when a BOM is present.
    if (n >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) ||
                   (b[0] == 0xFE && b[1] == 0xFF)))
        off = 2;
    std::wstring out;
    out.reserve((n - off) / 2);
    for (size_t i = off; i + 1 < n; i += 2) {
        wchar_t c = big_endian
            ? static_cast<wchar_t>((b[i] << 8) | b[i + 1])
            : static_cast<wchar_t>(b[i] | (b[i + 1] << 8));
        out.push_back(c);
    }
    return out;
}

// Converts raw LRC file bytes to wide text, detecting the encoding with
// simple_chardet (UTF-8 / GBK / Shift_JIS, plus ASCII and BOM'd UTF-16).
static std::wstring decode_lyrics_bytes(const std::string& raw) {
    using simple_chardet::Encoding;
    const simple_chardet::Result r = simple_chardet::Detect(raw);
    const char* p = raw.data();
    const size_t n = raw.size();

    switch (r.encoding) {
        case Encoding::UTF8_BOM:
            if (n >= 3 && static_cast<unsigned char>(p[0]) == 0xEF &&
                static_cast<unsigned char>(p[1]) == 0xBB &&
                static_cast<unsigned char>(p[2]) == 0xBF)
                return mb_to_wide(CP_UTF8, p + 3, static_cast<int>(n - 3));
            return mb_to_wide(CP_UTF8, p, static_cast<int>(n));
        case Encoding::UTF8:
        case Encoding::ASCII:
            return mb_to_wide(CP_UTF8, p, static_cast<int>(n));
        case Encoding::GBK:
            return mb_to_wide(936, p, static_cast<int>(n));
        case Encoding::ShiftJIS:
            return mb_to_wide(932, p, static_cast<int>(n));
        case Encoding::UTF16_LE:
            return decode_utf16(p, n, false);
        case Encoding::UTF16_BE:
            return decode_utf16(p, n, true);
        default:
            // Unknown: lenient UTF-8 fallback. Same intent as the old
            // codecvt path, except invalid input no longer throws.
            return mb_to_wide(CP_UTF8, p, static_cast<int>(n));
    }
}

bool ParseLRC(const std::string& content, LyricData& out) {
    return ParseLRC(decode_lyrics_bytes(content), out);
}

int FindLineIndex(const LyricData& data, int current_ms) {
    if (data.lines.empty()) return -1;
    // Binary search for the last line with time_ms <= current_ms
    auto it = std::upper_bound(data.lines.begin(), data.lines.end(), current_ms,
        [](int val, const LyricLine& ln) { return val < ln.time_ms; });
    if (it == data.lines.begin()) return -1;
    return static_cast<int>(it - data.lines.begin()) - 1;
}
