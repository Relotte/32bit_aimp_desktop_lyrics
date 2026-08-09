// test_parse_lrc.cpp
//
// End-to-end test: ParseLRC(std::string) must auto-detect the encoding of
// raw LRC bytes (UTF-8 / GBK / Shift_JIS, BOM variants) and produce the
// correct wide text.
//
// Usage: test_parse_lrc.exe [test-dir]
//        (default test-dir is "<exe-dir>/../test")

#define NOMINMAX
#include <windows.h>

#include "lyrics_provider.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

static std::string ExeDir() {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf);
    const std::size_t pos = p.find_last_of("\\/");
    return pos == std::string::npos ? "." : p.substr(0, pos);
}

static std::string ReadFile(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

static std::string WToUtf8(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(),
                                      static_cast<int>(w.size()),
                                      nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                        &s[0], n, nullptr, nullptr);
    return s;
}

static int g_failures = 0;

static void CheckTitle(const std::string& path, const std::wstring& expected_title) {
    LyricData data;
    const bool ok = ParseLRC(ReadFile(path), data);
    const bool pass = ok && data.title == expected_title &&
                      data.timed_lines > 0 && !data.lines.empty();
    const std::string title_utf8 = WToUtf8(data.title);
    std::printf("%-40s %s title=%-14s timed=%d\n", path.c_str(),
                pass ? "OK  " : "FAIL", title_utf8.c_str(), data.timed_lines);
    if (!pass) ++g_failures;
}

static void CheckSynced(const std::string& path) {
    LyricData data;
    const bool ok = ParseLRC(ReadFile(path), data);
    const bool pass = ok && data.timed_lines > 0 && !data.lines.empty();
    std::printf("%-40s %s timed=%d lines=%d\n", path.c_str(),
                pass ? "OK  " : "FAIL", data.timed_lines,
                static_cast<int>(data.lines.size()));
    if (!pass) ++g_failures;
}

static void CheckGarbage(const std::string& raw) {
    LyricData data;
    const bool ok = ParseLRC(raw, data);
    // Unknown content falls back to untimed plain text, so it must never be
    // accepted as synced lyrics (timed_lines == 0).
    const bool pass = ok && data.timed_lines == 0;
    std::printf("%-40s %s\n", "(garbage bytes)", pass ? "OK  " : "FAIL");
    if (!pass) ++g_failures;
}

static void CheckEnhancedLrc(const std::wstring& content,
                             const std::wstring& expected_text,
                             int expected_ms) {
    LyricData data;
    const bool ok = ParseLRC(content, data);
    const bool pass = ok && data.timed_lines == 1 && data.lines.size() == 1 &&
                      data.lines[0].text == expected_text &&
                      data.lines[0].time_ms == expected_ms;
    const std::wstring shown =
        (pass || data.lines.empty()) ? expected_text : data.lines[0].text;
    std::printf("%-40s %s text=%s\n", "(enhanced lrc strip)",
                pass ? "OK  " : "FAIL", WToUtf8(shown).c_str());
    if (!pass) ++g_failures;
}

static void CheckEnhancedBilingual(const std::string& path) {
    LyricData data;
    const bool ok = ParseLRC(ReadFile(path), data);
    // 9 original+translation pairs plus one original-only line:
    // 19 timed entries in total, merged into 10 lines. Word tags must be
    // stripped from the originals and the translation pairing preserved.
    const bool pass = ok &&
        data.timed_lines == 19 && data.lines.size() == 10 &&
        data.lines[0].time_ms == 20570 &&
        data.lines[0].text ==
            L"\u521D\u3081\u3066\u306E\u30EB\u30FC\u30D6\u30EB\u306F" &&
        data.lines[0].translation ==
            L"\u7B2C\u4E00\u6B21\u53BB\u5362\u6D6E\u5BAB\u65F6" &&
        data.lines[9].text ==
            L"\uFF08Can you give me one last kiss\uFF1F\uFF09" &&
        data.lines[9].translation.empty();
    std::printf("%-40s %s timed=%d lines=%d\n", path.c_str(),
                pass ? "OK  " : "FAIL", data.timed_lines,
                static_cast<int>(data.lines.size()));
    if (!pass) ++g_failures;
}

int main(int argc, char** argv) {
    const std::string test_dir =
        argc > 1 ? argv[1] : (ExeDir() + "\\..\\test");

    std::printf("== ParseLRC encoding tests (dir: %s) ==\n", test_dir.c_str());

    CheckTitle(test_dir + "\\lrc_zh_utf8.lrc", L"晴天");
    CheckTitle(test_dir + "\\lrc_zh_utf8_bom.lrc", L"晴天");
    CheckTitle(test_dir + "\\lrc_zh_gbk.lrc", L"晴天");
    CheckTitle(test_dir + "\\lrc_ja_utf8.lrc", L"桜");
    CheckTitle(test_dir + "\\lrc_ja_sjis.lrc", L"桜");
    CheckTitle(test_dir + "\\lrc_ascii.lrc", L"Shape of You");

    CheckSynced(test_dir + "\\demo1.lrc");
    CheckSynced(test_dir + "\\bilingual.lrc");
    CheckSynced(test_dir + "\\dummy.lrc");
    CheckEnhancedBilingual(test_dir + "\\enhanced_bilingual.lrc");

    // Enhanced LRC: inline <mm:ss.fff> word timestamps must be stripped from
    // the display text (fraction precision varies).
    CheckEnhancedLrc(
        L"[03:45.910]\u5439<03:46.300>\u3044<03:46.490>\u3066<03:46.580>\u3044"
        L"<03:47.030>\u3063<03:47.150>\u305F<03:48.180>\u98A8<03:48.650>\u306E"
        L"<03:49.020>\u5F8C<03:49.600>\u3092<03:50.150>",
        L"\u5439\u3044\u3066\u3044\u3063\u305F\u98A8\u306E\u5F8C\u3092",
        3 * 60000 + 45 * 1000 + 910);
    // Variable precision plus a non-timestamp "<...>" that must survive.
    CheckEnhancedLrc(
        L"[00:01.00]a<00:02>b<00:03.5>c<00:04.25>d I <3 you",
        L"abcd I <3 you",
        1000);

    CheckGarbage(std::string(64, '\x80'));

    std::printf("\n%s (%d failure%s)\n",
                g_failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
