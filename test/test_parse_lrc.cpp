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

    CheckGarbage(std::string(64, '\x80'));

    std::printf("\n%s (%d failure%s)\n",
                g_failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
