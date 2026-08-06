#include "settings_dialog.h"
#include "lyrics_window.h"

#include <commctrl.h>
#pragma comment(lib, "comctl32.lib")

// Control IDs
#define IDC_FONT_SZ      101
#define IDC_FONT_INFO    102
#define IDC_LINES        103
#define IDC_OPACITY      104
#define IDC_OPACITY_NEXT 110
#define IDC_COLOR_CUR    105
#define IDC_COLOR_NEXT   106
#define IDC_COLOR_OUTLINE 107
#define IDC_PN           108   // "pin" - can't use IDC_PIN (conflicts with winuser.h)
#define IDC_LOCK         109
#define IDC_SHOW_TRANS   111
#define IDC_GRADIENT     112
#define IDC_COLOR_CUR_END    113
#define IDC_COLOR_NEXT_END   114
#define IDC_COLOR_NEXT_OUT   115
#define IDC_FONT_BTN     120
#define IDAPPLY          201

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static HFONT g_font = nullptr;
static bool  g_modal_running = false;  // set to false to exit Show() loop

// Pending values picked via modal dialogs - applied only on Apply/OK.
static bool          g_pick_cur = false, g_pick_next = false, g_pick_out = false, g_pick_font = false;
static bool          g_pick_cur_end = false, g_pick_next_end = false;
static bool          g_pick_next_out = false;
static D2D1_COLOR_F  g_col_cur  = {0, 1, 1, 1};               // 00FFFF
static D2D1_COLOR_F  g_col_next = {0.5019608f, 1, 1, 1};      // 80FFFF
static D2D1_COLOR_F  g_col_cur_end  = {1, 0.5019608f, 0.7529412f, 1}; // FF80C0
static D2D1_COLOR_F  g_col_next_end = {1, 0.6588235f, 0.8274510f, 1}; // FFA8D3
static D2D1_COLOR_F  g_col_out  = {0, 0, 0, 0.75f};
static D2D1_COLOR_F  g_col_next_out = {0, 0, 0, 0.75f};
static std::wstring  g_font_name = L"\u5FAE\u8F6F\u96C5\u9ED1"; // Microsoft YaHei
static DWRITE_FONT_WEIGHT g_font_weight = DWRITE_FONT_WEIGHT_REGULAR;
static float g_font_sz_norm = 32.0f;   // prefill size for the font dialog

static HWND ctl(HWND parent, const wchar_t* cls, const wchar_t* title,
                DWORD style, int x, int y, int w, int h, int id = -1) {
    HWND c = CreateWindowExW(0, cls, title, WS_CHILD | WS_VISIBLE | style,
                             x, y, w, h, parent, (HMENU)(INT_PTR)id,
                             GetModuleHandle(nullptr), nullptr);
    if (g_font) SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
    return c;
}

static void set_chk(HWND dlg, int id, bool checked) {
    SendDlgItemMessageW(dlg, id, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
}
static bool is_chk(HWND dlg, int id) {
    return SendDlgItemMessageW(dlg, id, BM_GETCHECK, 0, 0) == BST_CHECKED;
}
static int get_int(HWND dlg, int id) {
    wchar_t buf[32];
    GetDlgItemTextW(dlg, id, buf, 32);
    return _wtoi(buf);
}
static void set_int(HWND dlg, int id, int val) {
    wchar_t buf[32];
    swprintf(buf, 32, L"%d", val);
    SetDlgItemTextW(dlg, id, buf);
}

// Shows "FontName, Size, Style" (e.g. "Microsoft YaHei, 32, Regular").
static void UpdateFontInfo(HWND dlg) {
    int size = get_int(dlg, IDC_FONT_SZ);
    const wchar_t* style = g_font_weight >= DWRITE_FONT_WEIGHT_BOLD ? L"Bold" : L"Regular";
    wchar_t buf[160];
    swprintf(buf, 160, L"%s, %d, %s", g_font_name.c_str(), size, style);
    SetDlgItemTextW(dlg, IDC_FONT_INFO, buf);
}

// ---------------------------------------------------------------------------
// Apply to lyrics window (live)
// ---------------------------------------------------------------------------

static LyricsWindow* s_lyrics = nullptr;

static void Apply(HWND dlg) {
    if (!s_lyrics) return;
    LyricTheme t = s_lyrics->GetTheme();

    int sz = get_int(dlg, IDC_FONT_SZ);
    if (sz >= 8 && sz <= 72) {
        t.font_size_current = (float)sz * 1.2f;
        t.font_size_normal  = (float)sz;
    }
    int sel = (int)SendDlgItemMessageW(dlg, IDC_LINES, CB_GETCURSEL, 0, 0);
    t.visible_lines = sel + 1;

    if (g_pick_cur)  t.text_current = g_col_cur;
    if (g_pick_next) t.text_next    = g_col_next;
    if (g_pick_cur_end)  t.text_current_end = g_col_cur_end;
    if (g_pick_next_end) t.text_next_end    = g_col_next_end;
    if (g_pick_out)  t.outline      = g_col_out;
    if (g_pick_next_out) t.outline_next = g_col_next_out;
    t.gradient_enabled = is_chk(dlg, IDC_GRADIENT);
    if (g_pick_font) {
        t.font_name   = g_font_name;
        t.font_weight = g_font_weight;
    }
    // Opacity is applied last so a picked color never freezes the alpha.
    int opacity = (int)SendDlgItemMessageW(dlg, IDC_OPACITY, TBM_GETPOS, 0, 0);
    float a = opacity / 100.0f;
    t.text_current.a = a;
    t.text_current_end.a = a;
    t.outline.a      = a * 0.75f;
    int opacity_next = (int)SendDlgItemMessageW(dlg, IDC_OPACITY_NEXT, TBM_GETPOS, 0, 0);
    t.text_next.a    = opacity_next / 100.0f;
    t.text_next_end.a = t.text_next.a;
    t.outline_next.a = t.text_next.a * 0.75f;

    s_lyrics->SetPinned(is_chk(dlg, IDC_PN));
    s_lyrics->SetLocked(is_chk(dlg, IDC_LOCK));
    s_lyrics->SetShowTranslation(is_chk(dlg, IDC_SHOW_TRANS), true);
    s_lyrics->SetTheme(t);
}

// ---------------------------------------------------------------------------
// Dialogs
// ---------------------------------------------------------------------------

static void PickColor(HWND dlg, int id, int which) {
    D2D1_COLOR_F c = which == 2 ? g_col_out
                   : which == 1 ? g_col_next
                   : which == 3 ? g_col_cur_end
                   : which == 4 ? g_col_next_end
                   : which == 5 ? g_col_next_out
                   : g_col_cur;

    CHOOSECOLORW cc = {};
    static COLORREF cust[16];
    cc.lStructSize  = sizeof(cc);
    cc.hwndOwner    = dlg;
    cc.rgbResult    = RGB((int)(c.r*255), (int)(c.g*255), (int)(c.b*255));
    cc.lpCustColors = cust;
    cc.Flags        = CC_RGBINIT | CC_FULLOPEN;

    if (ChooseColorW(&cc)) {
        c.r = GetRValue(cc.rgbResult) / 255.0f;
        c.g = GetGValue(cc.rgbResult) / 255.0f;
        c.b = GetBValue(cc.rgbResult) / 255.0f;
        switch (which) {
            case 0: g_col_cur = c; g_pick_cur = true; break;
            case 1: g_col_next = c; g_pick_next = true; break;
            case 2: g_col_out = c; g_pick_out = true; break;
            case 3: g_col_cur_end = c; g_pick_cur_end = true; break;
            case 4: g_col_next_end = c; g_pick_next_end = true; break;
            case 5: g_col_next_out = c; g_pick_next_out = true; break;
        }
        wchar_t buf[32];
        swprintf(buf, 32, L"%02X%02X%02X", (int)(c.r*255), (int)(c.g*255), (int)(c.b*255));
        SetWindowTextW(GetDlgItem(dlg, id), buf);
    }
}

static void ChooseFontDialog(HWND dlg) {
    LOGFONTW lf = {};
    wcscpy_s(lf.lfFaceName, g_font_name.c_str());
    lf.lfWeight = g_font_weight;
    HDC screen = GetDC(nullptr);
    int dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    // Theme sizes are logical DIPs rendered at size*dpi/96; prefill with the
    // NORMAL size so the dialog matches the size field on any DPI.
    g_font_sz_norm = (float)get_int(dlg, IDC_FONT_SZ);
    lf.lfHeight = -MulDiv((int)(g_font_sz_norm + 0.5f), dpi, 96);

    CHOOSEFONTW cf = {};
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner   = dlg;
    cf.lpLogFont   = &lf;
    cf.Flags       = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;

    if (ChooseFontW(&cf)) {
        g_font_name   = lf.lfFaceName;
        g_font_weight = (DWRITE_FONT_WEIGHT)lf.lfWeight;
        float px = (float)std::abs(lf.lfHeight);
        g_font_sz_norm = px * 96.0f / dpi;
        g_pick_font = true;
        set_int(dlg, IDC_FONT_SZ, (int)(g_font_sz_norm + 0.5f));
        UpdateFontInfo(dlg);
    }
}

// ---------------------------------------------------------------------------
// Window procedure
// ---------------------------------------------------------------------------

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        int y = 16, dy = 30;   // row spacing

        // === Font section ===
        ctl(hwnd, L"STATIC", L"Font", -1, SS_LEFT | SS_CENTERIMAGE, 16, y, 280, 22);
        y += 24;
        // Read-only summary: "FontName, Size, Style"
        ctl(hwnd, L"EDIT", L"", WS_BORDER | ES_READONLY, 16, y, 190, 22, IDC_FONT_INFO);
        ctl(hwnd, L"BUTTON", L"Font...", BS_PUSHBUTTON, 215, y, 60, 22, IDC_FONT_BTN);
        y += 30;
        ctl(hwnd, L"STATIC", L"Size", -1, SS_CENTERIMAGE, 16, y, 30, 22);
        ctl(hwnd, L"EDIT", L"", WS_BORDER | ES_NUMBER, 50, y, 45, 22, IDC_FONT_SZ);
        y += dy;

        // === Display section ===
        ctl(hwnd, L"STATIC", L"Display", -1, SS_LEFT | SS_CENTERIMAGE, 16, y, 280, 22);
        y += 24;
        ctl(hwnd, L"STATIC", L"Lines", -1, SS_CENTERIMAGE, 16, y, 30, 22);
        HWND cb = ctl(hwnd, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                       50, y, 70, 20, IDC_LINES);
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"1 Line");
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"2 Lines");

        ctl(hwnd, L"STATIC", L"Opacity", -1, SS_CENTERIMAGE, 140, y, 45, 22);
        ctl(hwnd, L"msctls_trackbar32", L"", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            190, y, 100, 22, IDC_OPACITY);
        y += dy;
        ctl(hwnd, L"STATIC", L"Second Line Opacity", -1, SS_CENTERIMAGE, 16, y, 135, 22);
        ctl(hwnd, L"msctls_trackbar32", L"", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            190, y, 100, 22, IDC_OPACITY_NEXT);
        y += dy;
        ctl(hwnd, L"BUTTON", L"Show Translation", BS_AUTOCHECKBOX, 16, y, 150, 20, IDC_SHOW_TRANS);
        y += dy;
        ctl(hwnd, L"BUTTON", L"Gradient", BS_AUTOCHECKBOX, 16, y, 150, 20, IDC_GRADIENT);
        y += dy;

        // === Colors section (row 1: current line, row 2: next line) ===
        ctl(hwnd, L"STATIC", L"Colors", -1, SS_LEFT | SS_CENTERIMAGE, 16, y, 280, 22);
        y += 24;
        ctl(hwnd, L"BUTTON", L"Current",  BS_PUSHBUTTON, 16, y, 85, 24, IDC_COLOR_CUR);
        ctl(hwnd, L"BUTTON", L"Current End", BS_PUSHBUTTON, 108, y, 85, 24, IDC_COLOR_CUR_END);
        ctl(hwnd, L"BUTTON", L"Outline",  BS_PUSHBUTTON, 200, y, 85, 24, IDC_COLOR_OUTLINE);
        y += dy + 8;
        ctl(hwnd, L"BUTTON", L"Next",     BS_PUSHBUTTON, 16, y, 85, 24, IDC_COLOR_NEXT);
        ctl(hwnd, L"BUTTON", L"Next End", BS_PUSHBUTTON, 108, y, 85, 24, IDC_COLOR_NEXT_END);
        ctl(hwnd, L"BUTTON", L"Next Outline", BS_PUSHBUTTON, 200, y, 85, 24, IDC_COLOR_NEXT_OUT);
        y += dy + 8;

        // === Window section ===
        ctl(hwnd, L"STATIC", L"Window", -1, SS_LEFT | SS_CENTERIMAGE, 16, y, 280, 22);
        y += 24;
        ctl(hwnd, L"BUTTON", L"Always on Top", BS_AUTOCHECKBOX, 16, y, 130, 20, IDC_PN);
        y += 22;
        ctl(hwnd, L"BUTTON", L"Lock Position", BS_AUTOCHECKBOX, 16, y, 130, 20, IDC_LOCK);
        y += dy + 8;

        // === Bottom buttons ===
        int bw = 70, bh = 26, bx = 290 - bw;    // right-aligned
        ctl(hwnd, L"BUTTON", L"OK",     BS_DEFPUSHBUTTON, bx - bw*2 - 20, y, bw, bh, IDOK);
        ctl(hwnd, L"BUTTON", L"Cancel", BS_PUSHBUTTON,     bx - bw,     y, bw, bh, IDCANCEL);
        ctl(hwnd, L"BUTTON", L"Apply",  BS_PUSHBUTTON,     bx,          y, bw, bh, IDAPPLY);

        // Init controls from current theme
        const auto& t = s_lyrics->GetTheme();
        set_int(hwnd, IDC_FONT_SZ, (int)t.font_size_normal);
        SendMessageW(cb, CB_SETCURSEL, t.visible_lines - 1, 0);
        SendDlgItemMessageW(hwnd, IDC_OPACITY, TBM_SETRANGE, TRUE, MAKELONG(10, 100));
        SendDlgItemMessageW(hwnd, IDC_OPACITY, TBM_SETPOS, TRUE, (LPARAM)(int)(t.text_current.a * 100));
        SendDlgItemMessageW(hwnd, IDC_OPACITY_NEXT, TBM_SETRANGE, TRUE, MAKELONG(10, 100));
        SendDlgItemMessageW(hwnd, IDC_OPACITY_NEXT, TBM_SETPOS, TRUE, (LPARAM)(int)(t.text_next.a * 100));
        set_chk(hwnd, IDC_PN, s_lyrics->IsPinned());
        set_chk(hwnd, IDC_LOCK, s_lyrics->IsLocked());
        set_chk(hwnd, IDC_SHOW_TRANS, s_lyrics->IsShowTranslation());
        set_chk(hwnd, IDC_GRADIENT, t.gradient_enabled);

        // Reset pending picks for a fresh dialog session
        g_pick_cur = g_pick_next = g_pick_cur_end = g_pick_next_end =
            g_pick_out = g_pick_next_out = g_pick_font = false;
        g_col_cur  = t.text_current;
        g_col_next = t.text_next;
        g_col_cur_end  = t.text_current_end;
        g_col_next_end = t.text_next_end;
        g_col_out  = t.outline;
        g_col_next_out = t.outline_next;
        g_font_name  = t.font_name;
        g_font_weight = t.font_weight;
        g_font_sz_norm = t.font_size_normal;
        UpdateFontInfo(hwnd);

        wchar_t buf[32];
        swprintf(buf, 32, L"Current %02X%02X%02X",  (int)(t.text_current.r*255), (int)(t.text_current.g*255), (int)(t.text_current.b*255));
        SetWindowTextW(GetDlgItem(hwnd, IDC_COLOR_CUR), buf);
        swprintf(buf, 32, L"CurEnd %02X%02X%02X",   (int)(t.text_current_end.r*255), (int)(t.text_current_end.g*255), (int)(t.text_current_end.b*255));
        SetWindowTextW(GetDlgItem(hwnd, IDC_COLOR_CUR_END), buf);
        swprintf(buf, 32, L"Outline %02X%02X%02X",  (int)(t.outline.r*255), (int)(t.outline.g*255), (int)(t.outline.b*255));
        SetWindowTextW(GetDlgItem(hwnd, IDC_COLOR_OUTLINE), buf);
        swprintf(buf, 32, L"Next %02X%02X%02X",     (int)(t.text_next.r*255), (int)(t.text_next.g*255), (int)(t.text_next.b*255));
        SetWindowTextW(GetDlgItem(hwnd, IDC_COLOR_NEXT), buf);
        swprintf(buf, 32, L"NextEnd %02X%02X%02X",  (int)(t.text_next_end.r*255), (int)(t.text_next_end.g*255), (int)(t.text_next_end.b*255));
        SetWindowTextW(GetDlgItem(hwnd, IDC_COLOR_NEXT_END), buf);
        swprintf(buf, 32, L"NextOut %02X%02X%02X",  (int)(t.outline_next.r*255), (int)(t.outline_next.g*255), (int)(t.outline_next.b*255));
        SetWindowTextW(GetDlgItem(hwnd, IDC_COLOR_NEXT_OUT), buf);

        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        // Changes are NOT applied live - they take effect on Apply/OK.
        case IDC_COLOR_CUR:     PickColor(hwnd, IDC_COLOR_CUR, 0); break;
        case IDC_COLOR_NEXT:    PickColor(hwnd, IDC_COLOR_NEXT, 1); break;
        case IDC_COLOR_OUTLINE: PickColor(hwnd, IDC_COLOR_OUTLINE, 2); break;
        case IDC_COLOR_CUR_END: PickColor(hwnd, IDC_COLOR_CUR_END, 3); break;
        case IDC_COLOR_NEXT_END:PickColor(hwnd, IDC_COLOR_NEXT_END, 4); break;
        case IDC_COLOR_NEXT_OUT: PickColor(hwnd, IDC_COLOR_NEXT_OUT, 5); break;
        case IDC_FONT_BTN:     ChooseFontDialog(hwnd); break;
        case IDC_FONT_SZ:   if (HIWORD(wp) == EN_CHANGE) UpdateFontInfo(hwnd); break;
        case IDC_LINES:
        case IDC_PN:
        case IDC_LOCK:
        case IDC_SHOW_TRANS:
            break;   // applied on Apply/OK
        case IDAPPLY:
            Apply(hwnd);
            if (s_lyrics->OnSettingsChanged) s_lyrics->OnSettingsChanged();
            break;
        case IDOK:
            Apply(hwnd);
            if (s_lyrics->OnSettingsChanged) s_lyrics->OnSettingsChanged();
            g_modal_running = false;
            DestroyWindow(hwnd);
            return 0;
        case IDCANCEL:
            g_modal_running = false;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        g_modal_running = false;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// Show
// ---------------------------------------------------------------------------

bool SettingsDialog::Show(HWND parent, LyricsWindow* lyrics) {
    InitCommonControls();
    s_lyrics = lyrics;
    g_modal_running = true;

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = GetModuleHandle(nullptr);
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"AimpLyricSettingsDlg";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, wc.lpszClassName,
                                 L"AIMP Desktop Lyric - Settings",
                                 WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                                 CW_USEDEFAULT, CW_USEDEFAULT,
                                 360, 490, parent, nullptr,
                                 GetModuleHandle(nullptr), nullptr);

    // Center on parent
    if (parent && IsWindow(parent)) {
        RECT pr, wr;
        GetWindowRect(parent, &pr);
        GetWindowRect(hwnd, &wr);
        int pw = pr.right - pr.left, ph = pr.bottom - pr.top;
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        SetWindowPos(hwnd, nullptr, pr.left + (pw - ww)/2, pr.top + (ph - wh)/2,
                     0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }

    // Modal message loop - won't propagate WM_QUIT to parent app
    MSG msg;
    while (g_modal_running && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsWindow(hwnd)) break;
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    s_lyrics = nullptr;
    return true;
}
