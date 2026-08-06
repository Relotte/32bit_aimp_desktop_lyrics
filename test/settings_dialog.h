#pragma once

#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <string>

class LyricsWindow;

// Minimal Win32 settings dialog - built programmatically without .rc file
class SettingsDialog {
public:
    SettingsDialog() = default;

    // Returns true if user clicked OK
    bool Show(HWND parent, LyricsWindow* lyrics);

private:
    static INT_PTR CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static void ApplyToLyrics(HWND hwnd, LyricsWindow* lyrics);
    static void PickColor(HWND hwnd, LyricsWindow* lyrics, int id, bool current, bool outline);
    static void ChooseFontForLyrics(HWND hwnd, LyricsWindow* lyrics);
};
