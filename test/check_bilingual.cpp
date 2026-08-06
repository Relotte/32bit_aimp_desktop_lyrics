#define NOMINMAX
#include <windows.h>

#include "lyrics_provider.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

static std::string ReadFile(const std::string& path) {
    std::ifstream ifs(path, std::ios::binary);
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

int main(int argc, char** argv) {
    if (argc < 2) return 1;
    LyricData data;
    const bool ok = ParseLRC(ReadFile(argv[1]), data);
    std::printf("ok=%d timed=%d total=%d with_translation=%d\n", ok ? 1 : 0,
                data.timed_lines, (int)data.lines.size(),
                (int)std::count_if(data.lines.begin(), data.lines.end(),
                    [](const LyricLine& l) { return !l.translation.empty(); }));
    for (size_t i = 0; i < data.lines.size() && i < 8; ++i) {
        const auto& l = data.lines[i];
        std::wstring t = l.translation.empty() ? L"(none)" : l.translation;
        int tn = WideCharToMultiByte(CP_UTF8, 0, t.c_str(), (int)t.size(),
                                     nullptr, 0, nullptr, nullptr);
        std::string ts(tn, '\0');
        WideCharToMultiByte(CP_UTF8, 0, t.c_str(), (int)t.size(), &ts[0], tn,
                            nullptr, nullptr);
        int xn = WideCharToMultiByte(CP_UTF8, 0, l.text.c_str(), (int)l.text.size(),
                                     nullptr, 0, nullptr, nullptr);
        std::string xs(xn, '\0');
        WideCharToMultiByte(CP_UTF8, 0, l.text.c_str(), (int)l.text.size(), &xs[0],
                            xn, nullptr, nullptr);
        std::printf("[%d] %dms text=%s | trans=%s\n", (int)i, l.time_ms,
                    xs.c_str(), ts.c_str());
    }
    return 0;
}
