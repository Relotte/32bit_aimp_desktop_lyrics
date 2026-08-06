// Standalone test: renders a lyrics window from a local LRC file.
// Usage: test_lyrics_window.exe [path/to/dummy.lrc]
// Saves window position to lyrics_pos.ini alongside the exe.

#include "../src/lyrics_provider.h"
#include "../src/lyrics_window.h"
#include "settings_dialog.h"

#include <windows.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

static std::string ReadFile(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return {};
    std::stringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

static std::wstring ExeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring path(buf);
    auto pos = path.rfind(L'\\');
    return pos != std::wstring::npos ? path.substr(0, pos) : path;
}

static void LoadPos(LyricsWindow& win) {
    auto raw = ReadFile(ExeDir() + L"/lyrics_pos.ini");
    if (raw.empty()) return;
    std::istringstream ss(raw);
    int x, y;
    ss >> x >> y;
    if (!ss.fail()) win.MoveTo(x, y);
}

static void SavePos(const LyricsWindow& win) {
    int x, y;
    win.GetPos(x, y);
    std::ofstream ofs(ExeDir() + L"/lyrics_pos.ini", std::ios::trunc);
    ofs << x << " " << y;
}

int main() {
    SetProcessDPIAware();

    int argc;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring lrc_path = ExeDir() + L"/../test/dummy.lrc";
    if (argc > 1)
        lrc_path = argv[1];
    LocalFree(argv);

    std::string raw = ReadFile(lrc_path);
    if (raw.empty()) {
        std::string msg = "LRC not found at:\n";
        msg += std::string(lrc_path.begin(), lrc_path.end());
        msg += "\n\nUsage: test_lyrics_window.exe [path/to/file.lrc]";
        MessageBoxA(nullptr, msg.c_str(), "AIMP Desktop Lyric - Test", MB_ICONERROR);
        return 1;
    }

    LyricData lyrics;
    if (!ParseLRC(raw, lyrics)) {
        MessageBoxA(nullptr, "Failed to parse LRC file.",
                    "AIMP Desktop Lyric - Test", MB_ICONERROR);
        return 1;
    }

    HDC screen = GetDC(nullptr);
    float scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, screen);

    LyricsWindow win;
    if (!win.Create((int)(1125 * scale), (int)(120 * scale))) {
        MessageBoxA(nullptr, "Failed to create lyrics window.",
                    "AIMP Desktop Lyric - Test", MB_ICONERROR);
        return 1;
    }

    LoadPos(win);
    win.LoadSettings(ExeDir() + L"/lyrics_config.ini");
    win.OnSettingsRequested = [&]() {
        SettingsDialog dlg;
        dlg.Show(win.Hwnd(), &win);
        win.SaveSettings(ExeDir() + L"/lyrics_config.ini");
    };
    win.SetLyrics(lyrics);
    win.Show();

    UINT_PTR timer_id = 1;
    int elapsed_ms = 0;
    int total_ms = lyrics.lines.empty() ? 3000 : lyrics.lines.back().time_ms + 3000;

    SetTimer(win.Hwnd(), timer_id, 33, nullptr);

    MSG msg = {};
    while (GetMessage(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_TIMER && msg.wParam == timer_id) {
            elapsed_ms += 33;
            if (elapsed_ms > total_ms) elapsed_ms = 0;
            win.SetPosition(elapsed_ms);
        }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    SavePos(win);
    win.SaveSettings(ExeDir() + L"/lyrics_config.ini");
    return 0;
}
