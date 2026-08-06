// test_simple_chardet.cpp
//
// Standalone test for simple_chardet.h. Reads LRC files in various encodings
// and checks that the detected encoding/confidence matches expectations.
//
// Usage: test_simple_chardet.exe [test-dir]
//        (default test-dir is "<exe-dir>/../test")

#define NOMINMAX
#include <windows.h>

#include "simple_chardet.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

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

static int g_failures = 0;

static void ExpectFile(const std::string& path, simple_chardet::Encoding expected,
                       float min_conf) {
    const std::string bytes = ReadFile(path);
    const simple_chardet::Result r = simple_chardet::Detect(bytes);
    std::printf("%-42s -> %-12s conf=%.3f  (expected %s)\n", path.c_str(),
                r.name(), r.confidence, simple_chardet::Result{expected, 1.0f}.name());
    if (r.encoding != expected || r.confidence < min_conf) {
        std::printf("    FAIL\n");
        ++g_failures;
    }
}

static void ExpectBytes(const std::vector<uint8_t>& bytes,
                        simple_chardet::Encoding expected, float min_conf) {
    const simple_chardet::Result r =
        simple_chardet::Detect(bytes.data(), bytes.size());
    std::printf("detect %-40s -> %-12s conf=%.3f\n",
                bytes.empty() ? "(empty)" : "(bytes)", r.name(), r.confidence);
    if (r.encoding != expected || r.confidence < min_conf) {
        std::printf("    FAIL\n");
        ++g_failures;
    }
}

int main(int argc, char** argv) {
    const std::string test_dir =
        argc > 1 ? argv[1] : (ExeDir() + "\\..\\test");

    std::printf("== simple_chardet tests (dir: %s) ==\n", test_dir.c_str());

    ExpectFile(test_dir + "\\lrc_ascii.lrc", simple_chardet::Encoding::ASCII, 0.99f);
    ExpectFile(test_dir + "\\lrc_zh_utf8.lrc", simple_chardet::Encoding::UTF8, 0.90f);
    ExpectFile(test_dir + "\\lrc_zh_utf8_bom.lrc", simple_chardet::Encoding::UTF8_BOM, 0.99f);
    ExpectFile(test_dir + "\\lrc_zh_gbk.lrc", simple_chardet::Encoding::GBK, 0.90f);
    ExpectFile(test_dir + "\\lrc_ja_utf8.lrc", simple_chardet::Encoding::UTF8, 0.90f);
    ExpectFile(test_dir + "\\lrc_ja_sjis.lrc", simple_chardet::Encoding::ShiftJIS, 0.90f);

    // Existing plugin test data (UTF-8).
    ExpectFile(test_dir + "\\demo1.lrc", simple_chardet::Encoding::UTF8, 0.90f);
    ExpectFile(test_dir + "\\bilingual.lrc", simple_chardet::Encoding::UTF8, 0.90f);
    ExpectFile(test_dir + "\\dummy.lrc", simple_chardet::Encoding::UTF8, 0.90f);

    // Negative / edge cases.
    ExpectBytes({}, simple_chardet::Encoding::Unknown, 0.0f);
    ExpectBytes({0x80, 0x80, 0x80, 0x80}, simple_chardet::Encoding::Unknown, 0.0f);
    ExpectBytes({0x81, 0x7F, 0x82, 0x00}, simple_chardet::Encoding::Unknown, 0.0f);
    ExpectBytes({0xFF, 0xFE}, simple_chardet::Encoding::UTF16_LE, 0.99f);
    ExpectBytes({0xFE, 0xFF}, simple_chardet::Encoding::UTF16_BE, 0.99f);

    std::printf("\n%s (%d failure%s)\n",
                g_failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED",
                g_failures, g_failures == 1 ? "" : "s");
    return g_failures == 0 ? 0 : 1;
}
