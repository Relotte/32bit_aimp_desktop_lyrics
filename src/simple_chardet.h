// simple_chardet.h
//
// A tiny, self-contained charset detector for the encodings that actually
// appear in LRC lyric files: UTF-8, GBK/GB2312 and Shift_JIS, plus pure
// ASCII and BOM-detected UTF-16/UTF-32.
//
// Design (inspired by the byte-level heuristics of Mozilla's Universal
// Charset Detector, the algorithm behind the Python `chardet` module):
//   1. A BOM wins immediately.
//   2. Pure-ASCII input is reported as ASCII.
//   3. Each candidate encoding strictly validates the byte stream:
//      - UTF-8 : full validation (no overlong forms, no surrogates,
//                no code points above U+10FFFF).
//      - GBK   : 0x81..0xFE lead + 0x40..0xFE trail (0x7F excluded).
//      - SJIS  : 0x81..0x9F / 0xE0..0xFC lead + 0x40..0x7E / 0x80..0xFC
//                trail, half-width katakana 0xA1..0xDF as single bytes.
//   4. Valid candidates receive a chardet-style distribution confidence:
//      the fraction of two-byte characters that fall in the language's
//      typical zones (GB2312 hanzi/symbols for GBK; hiragana, katakana,
//      kanji and half-width katakana for SJIS).
//   5. A GBK Chinese text decodes as a long run of SJIS half-width katakana,
//      which real Japanese text is never dominated by, so SJIS confidence is
//      penalized when half-width katakana prevails.
//
// This is an original, intentionally simplified implementation. It covers
// the three LRC encodings only; EUC-JP, Big5, EUC-KR, GB18030 four-byte
// forms and no-BOM UTF-16/32 are out of scope. No decoding tables, no
// language models, no external dependencies. C++17, single header.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace simple_chardet {

enum class Encoding {
    Unknown = 0,
    ASCII,
    UTF8,
    UTF8_BOM,  // UTF-8 with BOM (EF BB BF); strip the BOM before decoding
    GBK,       // GBK, superset of GB2312 (code page 936)
    ShiftJIS,  // Shift_JIS / Windows-31J (code page 932)
    UTF16_LE,  // detected by BOM only
    UTF16_BE,  // detected by BOM only
    UTF32_LE,  // detected by BOM only
    UTF32_BE,  // detected by BOM only
};

struct Result {
    Encoding encoding = Encoding::Unknown;
    float confidence = 0.0f;  // 0..1; Unknown means below the 0.20 threshold

    const char* name() const {
        switch (encoding) {
            case Encoding::ASCII:    return "ASCII";
            case Encoding::UTF8:     return "UTF-8";
            case Encoding::UTF8_BOM: return "UTF-8-BOM";
            case Encoding::GBK:      return "GBK";
            case Encoding::ShiftJIS: return "Shift_JIS";
            case Encoding::UTF16_LE: return "UTF-16LE";
            case Encoding::UTF16_BE: return "UTF-16BE";
            case Encoding::UTF32_LE: return "UTF-32LE";
            case Encoding::UTF32_BE: return "UTF-32BE";
            default:                 return "Unknown";
        }
    }
};

// One-shot detection over raw bytes.
Result Detect(const uint8_t* data, std::size_t size);

inline Result Detect(const std::string& bytes) {
    return Detect(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

// Strict UTF-8 validation (rejects overlong forms, surrogates, > U+10FFFF).
bool IsValidUtf8(const uint8_t* data, std::size_t size);

inline bool IsValidUtf8(const std::string& bytes) {
    return IsValidUtf8(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

// ---------------------------------------------------------------------------
// Implementation
// ---------------------------------------------------------------------------

namespace detail {

inline constexpr double kSureYes = 0.99;
inline constexpr double kSureNo = 0.01;
inline constexpr double kMinimumThreshold = 0.20;
inline constexpr double kTypicalRatio = 0.90;

// chardet's distribution-analysis confidence formula:
//   freq_chars / ((total_chars - freq_chars) * typical_ratio), capped at 0.99.
inline double DistributionConfidence(int total, int freq) {
    if (total <= 0 || freq <= 3)
        return kSureNo;
    if (total != freq) {
        const double r = double(freq) / (double(total - freq) * kTypicalRatio);
        if (r < kSureYes)
            return r;
    }
    return kSureYes;
}

struct Utf8Stats {
    int mb_chars = 0;  // number of multi-byte characters
    bool valid = true;
};

inline Utf8Stats ScanUtf8(const uint8_t* p, std::size_t n) {
    Utf8Stats st;
    std::size_t i = 0;
    while (i < n) {
        const uint8_t c = p[i];
        if (c < 0x80) {
            ++i;
            continue;
        }
        int len = 0;
        uint8_t min_cont = 0x80;
        uint8_t max_cont = 0xBF;
        if (c >= 0xC2 && c <= 0xDF) {
            len = 2;
        } else if (c >= 0xE0 && c <= 0xEF) {
            len = 3;
            if (c == 0xE0) min_cont = 0xA0;        // no overlong forms
            else if (c == 0xED) max_cont = 0x9F;   // no surrogate halves
        } else if (c >= 0xF0 && c <= 0xF4) {
            len = 4;
            if (c == 0xF0) min_cont = 0x90;        // no overlong forms
            else if (c == 0xF4) max_cont = 0x8F;   // <= U+10FFFF
        } else {
            st.valid = false;
            break;
        }
        if (i + len > n || p[i + 1] < min_cont || p[i + 1] > max_cont) {
            st.valid = false;
            break;
        }
        bool ok = true;
        for (int k = 2; k < len; ++k) {
            if (p[i + k] < 0x80 || p[i + k] > 0xBF) {
                ok = false;
                break;
            }
        }
        if (!ok) {
            st.valid = false;
            break;
        }
        ++st.mb_chars;
        i += std::size_t(len);
    }
    return st;
}

struct GbkStats {
    int total = 0;   // two-byte characters
    int freq = 0;    // GB2312 hanzi (B0..F7) and symbol (A1..A9) zone
    int hanzi = 0;   // hanzi zone only (B0..F7 + A1..FE)
    bool valid = true;
};

inline GbkStats ScanGbk(const uint8_t* p, std::size_t n) {
    GbkStats st;
    std::size_t i = 0;
    while (i < n) {
        const uint8_t c = p[i];
        if (c < 0x80) {
            ++i;
            continue;
        }
        if (c < 0x81 || c > 0xFE || i + 1 >= n) {
            st.valid = false;
            break;
        }
        const uint8_t t = p[i + 1];
        if (t < 0x40 || t > 0xFE || t == 0x7F) {
            st.valid = false;
            break;
        }
        ++st.total;
        const bool hanzi_zone = (c >= 0xB0 && c <= 0xF7) && (t >= 0xA1);
        const bool symbol_zone = (c >= 0xA1 && c <= 0xA9) && (t >= 0xA1);
        if (hanzi_zone || symbol_zone)
            ++st.freq;
        if (hanzi_zone)
            ++st.hanzi;
        i += 2;
    }
    return st;
}

struct SjisStats {
    int total = 0;      // two-byte characters + half-width katakana singles
    int freq = 0;       // hiragana + katakana + kanji + half-width katakana
    int kana = 0;       // hiragana + katakana pairs
    int kanji = 0;      // kanji pairs
    int halfwidth = 0;  // 0xA1..0xDF single bytes
    bool valid = true;
};

inline SjisStats ScanSjis(const uint8_t* p, std::size_t n) {
    SjisStats st;
    std::size_t i = 0;
    while (i < n) {
        const uint8_t c = p[i];
        if (c < 0x80) {
            ++i;
            continue;
        }
        // Unused in Shift_JIS: 0x80, 0xA0, 0xFD..0xFF.
        if (c == 0x80 || c == 0xA0 || c >= 0xFD) {
            st.valid = false;
            break;
        }
        // Half-width katakana: single byte 0xA1..0xDF.
        if (c >= 0xA1 && c <= 0xDF) {
            ++st.total;
            ++st.freq;
            ++st.halfwidth;
            ++i;
            continue;
        }
        // Two-byte character: lead 0x81..0x9F or 0xE0..0xFC.
        const bool lead_ok = (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC);
        if (!lead_ok || i + 1 >= n) {
            st.valid = false;
            break;
        }
        const uint8_t t = p[i + 1];
        const bool trail_ok = (t >= 0x40 && t <= 0x7E) || (t >= 0x80 && t <= 0xFC);
        if (!trail_ok) {
            st.valid = false;
            break;
        }
        ++st.total;
        const bool hiragana = (c == 0x82) && (t >= 0x9F) && (t <= 0xF1);
        const bool katakana = (c == 0x83) && (t >= 0x40) && (t <= 0x96);
        const bool kanji = (c >= 0x88 && c <= 0x9F) || (c >= 0xE0 && c <= 0xEA);
        if (hiragana || katakana) {
            ++st.freq;
            ++st.kana;
        } else if (kanji) {
            ++st.freq;
            ++st.kanji;
        }
        i += 2;
    }
    return st;
}

}  // namespace detail

inline bool IsValidUtf8(const uint8_t* data, std::size_t size) {
    return detail::ScanUtf8(data, size).valid;
}

inline Result Detect(const uint8_t* data, std::size_t size) {
    if (data == nullptr || size == 0)
        return {};

    // 1. BOM-based answers are authoritative.
    if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
        return {Encoding::UTF8_BOM, 1.0f};
    if (size >= 4 && data[0] == 0xFF && data[1] == 0xFE &&
        data[2] == 0x00 && data[3] == 0x00)
        return {Encoding::UTF32_LE, 1.0f};
    if (size >= 4 && data[0] == 0x00 && data[1] == 0x00 &&
        data[2] == 0xFE && data[3] == 0xFF)
        return {Encoding::UTF32_BE, 1.0f};
    if (size >= 2 && data[0] == 0xFF && data[1] == 0xFE)
        return {Encoding::UTF16_LE, 1.0f};
    if (size >= 2 && data[0] == 0xFE && data[1] == 0xFF)
        return {Encoding::UTF16_BE, 1.0f};

    // 2. Pure ASCII: every candidate decodes identically.
    bool has_high = false;
    for (std::size_t i = 0; i < size; ++i) {
        if (data[i] >= 0x80) {
            has_high = true;
            break;
        }
    }
    if (!has_high)
        return {Encoding::ASCII, 1.0f};

    // 3. UTF-8: strict validation + chardet-style confidence. A valid stream
    // with few multi-byte characters could still be GBK/SJIS by coincidence,
    // hence the 0.5^N factor.
    double utf8_conf = 0.0;
    {
        const detail::Utf8Stats u = detail::ScanUtf8(data, size);
        if (u.valid) {
            if (u.mb_chars >= 6) {
                utf8_conf = detail::kSureYes;
            } else {
                double unlike = detail::kSureYes;
                for (int i = 0; i < u.mb_chars; ++i)
                    unlike *= 0.5;
                utf8_conf = 1.0 - unlike;
            }
        }
    }

    // 4. GBK: valid byte pairs + GB2312 zone frequency.
    double gbk_conf = 0.0;
    detail::GbkStats gbk;
    {
        gbk = detail::ScanGbk(data, size);
        if (gbk.valid)
            gbk_conf = detail::DistributionConfidence(gbk.total, gbk.freq);
    }

    // 5. Shift_JIS: valid sequences + kana/kanji zone frequency. GBK hanzi
    // reads as a long run of half-width katakana in SJIS; real Japanese text
    // is never dominated by it, so penalize.
    double sjis_conf = 0.0;
    detail::SjisStats sjis;
    {
        sjis = detail::ScanSjis(data, size);
        if (sjis.valid) {
            sjis_conf = detail::DistributionConfidence(sjis.total, sjis.freq);
            if (sjis.total > 0) {
                const double hw = double(sjis.halfwidth) / double(sjis.total);
                if (hw > 0.60)
                    sjis_conf *= 0.45;
                if (hw > 0.80)
                    sjis_conf *= 0.25;
            }
        }
    }

    // 6. Pick the best candidate above the threshold.
    Encoding best = Encoding::Unknown;
    double best_conf = detail::kMinimumThreshold;
    if (utf8_conf > best_conf) { best = Encoding::UTF8;  best_conf = utf8_conf; }
    if (gbk_conf  > best_conf) { best = Encoding::GBK;   best_conf = gbk_conf; }
    if (sjis_conf > best_conf) { best = Encoding::ShiftJIS; best_conf = sjis_conf; }

    // 7. Safety net for close GBK/SJIS ties (both 0.99): use language-
    // specific evidence. Kana favors SJIS, GB2312 hanzi favors GBK.
    if (best == Encoding::GBK || best == Encoding::ShiftJIS) {
        const double diff = gbk_conf > sjis_conf ? gbk_conf - sjis_conf
                                                 : sjis_conf - gbk_conf;
        if (diff < 0.01 && gbk_conf >= 0.9 && sjis_conf >= 0.9) {
            if (sjis.kana > 0 || sjis.kanji > gbk.hanzi)
                best = Encoding::ShiftJIS;
            else
                best = Encoding::GBK;
        }
    }

    if (best != Encoding::Unknown)
        return {best, float(best_conf)};
    return {};
}

}  // namespace simple_chardet
