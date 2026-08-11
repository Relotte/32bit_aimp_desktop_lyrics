#include "lyrics_window.h"

#include <algorithm>
#include <cmath>
#include <d2d1effects.h>
#include <dxgi.h>
#include <winternl.h>
#include <vector>
#include <windowsx.h>

#pragma comment(lib, "msimg32.lib")   // AlphaBlend
#pragma comment(lib, "d3d11.lib")

namespace {

bool IsWindows7Runtime() {
    using RtlGetVersionProc = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto rtl_get_version = ntdll ? reinterpret_cast<RtlGetVersionProc>(
        GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
    RTL_OSVERSIONINFOW version = {};
    version.dwOSVersionInfoSize = sizeof(version);
    if (rtl_get_version && rtl_get_version(&version) == 0)
        return version.dwMajorVersion == 6 && version.dwMinorVersion == 1;

    // RtlGetVersion is present on every supported system.  Keep a conservative
    // fallback for unusual compatibility environments.
    OSVERSIONINFOW legacy = {};
    legacy.dwOSVersionInfoSize = sizeof(legacy);
#pragma warning(push)
#pragma warning(disable: 4996)
    if (GetVersionExW(&legacy))
        return legacy.dwMajorVersion == 6 && legacy.dwMinorVersion == 1;
#pragma warning(pop)
    return false;
}

// DirectWrite owns text shaping and fallback selection.  This renderer turns
// every shaped glyph run into a true vector path, then strokes the path once
// and fills it once.  Unlike the old eight shifted DrawText passes, outline
// opacity is therefore applied exactly once and remains synchronized with the
// gradient foreground during a line crossfade.
class GlyphGeometryRenderer final : public IDWriteTextRenderer {
public:
    GlyphGeometryRenderer(ID2D1Factory* factory, ID2D1RenderTarget* target,
                          ID2D1Brush* outline, ID2D1Brush* fill,
                          float stroke_width)
        : m_factory(factory), m_target(target), m_outline(outline),
          m_fill(fill), m_stroke_width(stroke_width) {}

    HRESULT WINAPI QueryInterface(REFIID riid, void** object) override {
        if (!object) return E_POINTER;
        if (riid == IID_IUnknown || riid == __uuidof(IDWritePixelSnapping) ||
            riid == __uuidof(IDWriteTextRenderer)) {
            *object = static_cast<IDWriteTextRenderer*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override { return 1; }
    ULONG WINAPI Release() override { return 1; }

    HRESULT WINAPI IsPixelSnappingDisabled(void*, BOOL* disabled) override {
        if (!disabled) return E_POINTER;
        *disabled = FALSE;
        return S_OK;
    }
    HRESULT WINAPI GetCurrentTransform(void*, DWRITE_MATRIX* transform) override {
        if (!transform || !m_target) return E_POINTER;
        D2D1_MATRIX_3X2_F matrix = {};
        m_target->GetTransform(&matrix);
        transform->m11 = matrix._11;
        transform->m12 = matrix._12;
        transform->m21 = matrix._21;
        transform->m22 = matrix._22;
        transform->dx = matrix._31;
        transform->dy = matrix._32;
        return S_OK;
    }
    HRESULT WINAPI GetPixelsPerDip(void*, FLOAT* pixels_per_dip) override {
        if (!pixels_per_dip || !m_target) return E_POINTER;
        FLOAT dpi_x = 96.0f, dpi_y = 96.0f;
        m_target->GetDpi(&dpi_x, &dpi_y);
        *pixels_per_dip = dpi_x / 96.0f;
        return S_OK;
    }

    HRESULT WINAPI DrawGlyphRun(void*, FLOAT baseline_x, FLOAT baseline_y,
                                DWRITE_MEASURING_MODE,
                                const DWRITE_GLYPH_RUN* run,
                                const DWRITE_GLYPH_RUN_DESCRIPTION*,
                                IUnknown*) override {
        if (!m_factory || !m_target || !run || !run->fontFace)
            return E_INVALIDARG;

        ID2D1PathGeometry* path = nullptr;
        HRESULT hr = m_factory->CreatePathGeometry(&path);
        if (FAILED(hr)) return hr;

        ID2D1GeometrySink* sink = nullptr;
        hr = path->Open(&sink);
        if (SUCCEEDED(hr)) {
            hr = run->fontFace->GetGlyphRunOutline(
                run->fontEmSize, run->glyphIndices, run->glyphAdvances,
                run->glyphOffsets, run->glyphCount, run->isSideways,
                (run->bidiLevel & 1) != 0, sink);
            const HRESULT close_hr = sink->Close();
            if (SUCCEEDED(hr)) hr = close_hr;
            sink->Release();
        }

        ID2D1TransformedGeometry* translated = nullptr;
        if (SUCCEEDED(hr)) {
            const D2D1_MATRIX_3X2_F translation =
                D2D1::Matrix3x2F::Translation(baseline_x, baseline_y);
            hr = m_factory->CreateTransformedGeometry(path, translation,
                                                       &translated);
        }
        if (SUCCEEDED(hr)) {
            if (m_outline && m_stroke_width > 0.0f)
                m_target->DrawGeometry(translated, m_outline, m_stroke_width);
            if (m_fill)
                m_target->FillGeometry(translated, m_fill);
        }
        if (translated) translated->Release();
        path->Release();
        return hr;
    }

    HRESULT WINAPI DrawUnderline(void*, FLOAT, FLOAT,
                                 const DWRITE_UNDERLINE*, IUnknown*) override {
        return S_OK;
    }
    HRESULT WINAPI DrawStrikethrough(
        void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) override {
        return S_OK;
    }
    HRESULT WINAPI DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*,
                                    BOOL, BOOL, IUnknown*) override {
        return S_OK;
    }

private:
    ID2D1Factory* m_factory;
    ID2D1RenderTarget* m_target;
    ID2D1Brush* m_outline;
    ID2D1Brush* m_fill;
    float m_stroke_width;
};

HRESULT DrawTextAsGeometry(IDWriteFactory* dwrite, ID2D1Factory* d2d,
                           ID2D1RenderTarget* target,
                           const std::wstring& text, IDWriteTextFormat* format,
                           const D2D1_RECT_F& rect, ID2D1Brush* outline,
                           ID2D1Brush* fill, float stroke_width) {
    if (!dwrite || !d2d || !target || !format || text.empty()) return S_OK;
    const FLOAT width = (std::max)(0.0f, rect.right - rect.left);
    const FLOAT height = (std::max)(0.0f, rect.bottom - rect.top);
    IDWriteTextLayout* layout = nullptr;
    HRESULT hr = dwrite->CreateTextLayout(text.c_str(),
                                          static_cast<UINT32>(text.size()),
                                          format, width, height, &layout);
    if (SUCCEEDED(hr)) {
        GlyphGeometryRenderer renderer(d2d, target, outline, fill,
                                       stroke_width);
        hr = layout->Draw(nullptr, &renderer, rect.left, rect.top);
        layout->Release();
    }
    return hr;
}

} // namespace

// ---------------------------------------------------------------------------
// Unlock button (separate topmost window)
// ---------------------------------------------------------------------------

static const wchar_t* kUnlockClassName = L"AimpLyricUnlockButton";
extern "C" IMAGE_DOS_HEADER __ImageBase;

static UINT GetWindowDpiCompat(HWND hwnd) {
    using GetDpiForWindowProc = UINT(WINAPI*)(HWND);
    static const auto get_dpi_for_window =
        reinterpret_cast<GetDpiForWindowProc>(GetProcAddress(
            GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    if (get_dpi_for_window && hwnd) {
        const UINT dpi = get_dpi_for_window(hwnd);
        if (dpi) return dpi;
    }

    HDC dc = GetDC(hwnd);
    const UINT dpi = dc ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
    if (dc) ReleaseDC(hwnd, dc);
    return dpi ? dpi : 96;
}

static HICON LoadUnlockIcon(int icon_size) {
    wchar_t module_path[MAX_PATH] = {};
    if (!GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase),
                            module_path, MAX_PATH))
        return nullptr;

    std::wstring dir(module_path);
    const auto slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return nullptr;
    dir.resize(slash + 1);

    // Packaged DLL: x64/../assets. Standalone development build:
    // build/Release/../../assets. Also accept an asset beside the module.
    const std::wstring candidates[] = {
        dir + L"..\\assets\\unlock.ico",
        dir + L"..\\..\\assets\\unlock.ico",
        dir + L"assets\\unlock.ico",
    };
    for (const auto& path : candidates) {
        HICON icon = static_cast<HICON>(LoadImageW(
            nullptr, path.c_str(), IMAGE_ICON, icon_size, icon_size,
            LR_LOADFROMFILE));
        if (icon) return icon;
    }
    return nullptr;
}

LRESULT CALLBACK LyricsWindow::UnlockBtnProc(HWND hwnd, UINT msg, WPARAM wp,
                                             LPARAM lp) {
    LyricsWindow* self = (LyricsWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        self = (LyricsWindow*)cs->lpCreateParams;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    auto refresh_visual = [self, hwnd]() {
        const BYTE alpha = self->m_unlock_btn_pressed ? 238 :
                           self->m_unlock_btn_hovered ? 245 : 220;
        SetLayeredWindowAttributes(hwnd, 0, alpha, LWA_ALPHA);
        InvalidateRect(hwnd, nullptr, FALSE);
    };

    switch (msg) {
    case WM_NCHITTEST:
        return HTCLIENT;   // button is always clickable
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_DPICHANGED:
        self->RefreshUnlockButtonMetrics(HIWORD(wp));
        self->UpdateUnlockButton();
        return 0;
    case WM_ERASEBKGND:
        return 1;   // WM_PAINT covers the complete rounded button
    case WM_MOUSEMOVE: {
        if (!self->m_unlock_btn_hovered) {
            self->m_unlock_btn_hovered = true;
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);
            refresh_visual();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        self->m_unlock_btn_hovered = false;
        refresh_visual();
        return 0;
    case WM_LBUTTONDOWN: {
        self->m_unlock_btn_pressed = true;
        SetCapture(hwnd);
        refresh_visual();
        return 0;
    }
    case WM_LBUTTONUP: {
        const bool was_pressed = self->m_unlock_btn_pressed;
        self->m_unlock_btn_pressed = false;
        if (GetCapture() == hwnd) ReleaseCapture();

        RECT rc = {};
        GetClientRect(hwnd, &rc);
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (was_pressed && PtInRect(&rc, pt)) {
            self->HideUnlockButton();
            self->SetLocked(false);
            self->NotifySettingsChanged();
        } else {
            refresh_visual();
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (self->m_unlock_btn_pressed) {
            self->m_unlock_btn_pressed = false;
            refresh_visual();
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc = {};
        GetClientRect(hwnd, &rc);
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            const COLORREF bg_color = self->m_unlock_btn_pressed ?
                RGB(20, 21, 24) : self->m_unlock_btn_hovered ?
                RGB(43, 45, 52) : RGB(29, 30, 35);

            HBRUSH bg = CreateSolidBrush(bg_color);
            // The window region already supplies the rounded silhouette, so
            // a full fill is clipped to it without adding a visible outline.
            FillRect(dc, &rc, bg);
            DeleteObject(bg);

            const int icon_size = (std::max)(1, MulDiv(24, h, 44));
            const int pressed_shift = self->m_unlock_btn_pressed ?
                                      (std::max)(1, h / 44) : 0;
            if (self->m_unlock_icon) {
                DrawIconEx(dc, (w - icon_size) / 2 + pressed_shift,
                           (h - icon_size) / 2 + pressed_shift,
                           self->m_unlock_icon, icon_size, icon_size,
                           0, nullptr, DI_NORMAL);
            } else {
                // Vector fallback for development builds where the packaged
                // icon is not present yet.
                HPEN glyph = CreatePen(PS_SOLID, (std::max)(2, h / 16),
                                       RGB(245, 247, 250));
                HGDIOBJ old_glyph = SelectObject(dc, glyph);
                HGDIOBJ old_fill = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
                const int ox = pressed_shift;
                RoundRect(dc, w * 27 / 100 + ox, h * 45 / 100 + ox,
                          w * 73 / 100 + ox, h * 77 / 100 + ox,
                          w / 8, h / 8);
                MoveToEx(dc, w * 38 / 100 + ox, h * 46 / 100 + ox, nullptr);
                POINT curve[] = {
                    {w * 38 / 100 + ox, h * 21 / 100 + ox},
                    {w * 68 / 100 + ox, h * 18 / 100 + ox},
                    {w * 70 / 100 + ox, h * 38 / 100 + ox},
                };
                PolyBezierTo(dc, curve, 3);
                SelectObject(dc, old_fill);
                SelectObject(dc, old_glyph);
                DeleteObject(glyph);
            }
        }

        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

LyricsWindow::LyricsWindow() {
    InitializeCriticalSection(&m_render_cs);
}

LyricsWindow::~LyricsWindow() {
    Close();
    DeleteCriticalSection(&m_render_cs);
}

// RAII guard: serializes rendering/state access between AIMP's callback
// thread and the window's animation-timer thread.
class RenderLock {
    CRITICAL_SECTION& cs;
public:
    explicit RenderLock(CRITICAL_SECTION& c) : cs(c) { EnterCriticalSection(&cs); }
    ~RenderLock() { LeaveCriticalSection(&cs); }
};

static const wchar_t* kClassName = L"AimpLyricOverlayWindow";

bool LyricsWindow::Create(int width, int height) {
    if (m_hwnd) return true;
    m_width  = width;
    m_height = height;

    HDC screen = GetDC(nullptr);
    m_dpi_scale = (float)GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, screen);

    HINSTANCE inst = GetModuleHandle(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kClassName, L"AIMP Desktop Lyric",
        WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height,
        nullptr, nullptr, inst, this);

    if (!m_hwnd) return false;
    ::SetWindowTextW(m_hwnd, L"AIMP Desktop Lyric");

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    ::SetWindowPos(m_hwnd, nullptr,
                   (sw - width) / 2, sh - height - 80,
                   0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RefreshUnlockButtonMetrics(GetWindowDpiCompat(m_hwnd));

    if (!InitD2D()) return false;

    // Unlock button: a separate topmost popup so it can receive clicks while
    // the locked overlay is mouse-transparent.
    WNDCLASSEXW uc = {};
    uc.cbSize        = sizeof(uc);
    uc.style         = CS_HREDRAW | CS_VREDRAW;
    uc.lpfnWndProc   = UnlockBtnProc;
    uc.hInstance     = inst;
    uc.hCursor       = LoadCursor(nullptr, IDC_HAND);
    uc.hbrBackground = nullptr;
    uc.lpszClassName = kUnlockClassName;
    RegisterClassExW(&uc);

    m_unlock_btn = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        kUnlockClassName, L"",
        WS_POPUP,
        0, 0, m_unlock_btn_size, m_unlock_btn_size,
        m_hwnd, nullptr, inst, this);
    if (!m_unlock_btn) return false;

    // Rounded corners: clip the window region so the four corners are truly
    // transparent (no black backdrop behind the rounded rect).
    const int corner = MulDiv(11, static_cast<int>(m_unlock_btn_dpi), 96);
    HRGN rgn = CreateRoundRectRgn(0, 0, m_unlock_btn_size + 1,
                                  m_unlock_btn_size + 1,
                                  corner * 2, corner * 2);
    if (!SetWindowRgn(m_unlock_btn, rgn, TRUE)) DeleteObject(rgn);
    SetLayeredWindowAttributes(m_unlock_btn, 0, 220, LWA_ALPHA);

    ShowWindow(m_unlock_btn, SW_HIDE);
    return true;
}

void LyricsWindow::Show() {
    if (!m_hwnd) return;
    m_visible = true;
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    if (m_playing && m_line_fade_active) {
        m_line_fade_tick = GetTickCount64();
        StartAnimTimer();
    }
    Render();
    if (OnVisibilityChanged) OnVisibilityChanged();
}

void LyricsWindow::Hide() {
    if (!m_hwnd) return;
    m_visible = false;
    HideUnlockButton();
    ShowWindow(m_hwnd, SW_HIDE);
    StopAnimTimer();
    if (OnVisibilityChanged) OnVisibilityChanged();
}

void LyricsWindow::Close() {
    if (m_hwnd) {
        StopAnimTimer();   // timer dies with the window anyway; keep state clean
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_unlock_btn) {
        DestroyWindow(m_unlock_btn);
        m_unlock_btn = nullptr;
    }
    if (m_unlock_icon) {
        DestroyIcon(m_unlock_icon);
        m_unlock_icon = nullptr;
    }
    DiscardD2D();
}

// ---------------------------------------------------------------------------
// Data
// ---------------------------------------------------------------------------

void LyricsWindow::SetLyrics(const LyricData& data) {
    RenderLock lock(m_render_cs);
    m_lyrics       = data;
    m_current_line = -1;
    m_pan_w_cur = m_pan_w_norm = 0.0f;
    m_pan_active = false;
    m_anim_base_ms = -1;
    FinishLineFade();
    StopAnimTimer();
    // Auto-enable bilingual display when the lyrics carry translations,
    // unless the user explicitly chose a setting this session.
    if (!m_show_translation_manual && !m_show_translation) {
        for (const auto& l : m_lyrics.lines) {
            if (!l.translation.empty()) {
                m_show_translation = true;
                break;
            }
        }
    }
    if (m_visible) Render();
}

void LyricsWindow::SetPosition(int current_ms, bool force_resync) {
    RenderLock lock(m_render_cs);
    int effective = current_ms + m_lyrics.offset_ms;
    int line = FindLineIndex(m_lyrics, effective);

    ULONGLONG now = GetTickCount64();
    // AIMP keeps broadcasting the same frozen position while paused. Treat a
    // position identical to the previous report as a pause symptom and stop
    // the animation (double insurance for a stale PLAYER_STATE).
    const bool frozen = !force_resync && m_anim_base_ms >= 0 &&
                        (current_ms == m_current_ms);
    // A position far from the wall-clock prediction means a seek (or a missed
    // line boundary): re-anchor. Normal playback stays within jitter.
    const bool jumped = m_anim_base_ms >= 0 &&
        std::abs(current_ms - (m_anim_base_ms + (int)(now - m_anim_base_tick))) >
            kResyncThresholdMs;
    // A >500 ms clock deviation is also used as a panning-clock sanity
    // re-anchor.  It is not, by itself, reliable proof of an explicit seek:
    // delayed AIMP reports (especially after a heavier render) can cross that
    // threshold at an otherwise natural adjacent line boundary.  Suppressing
    // the fade in that case caused intermittent hard line switches.  Only an
    // explicit seek event, a backwards line move, or a multi-line skip bypasses
    // the transition; a normal next-line change is still allowed to fade.
    const bool discontinuous_line_jump =
        line != m_current_line &&
        (line < m_current_line || line > m_current_line + 1);
    const bool bypass_fade = force_resync ||
                             (jumped && discontinuous_line_jump);
    if (bypass_fade) FinishLineFade();

    // Anchor the per-line clock only on real boundaries (verse change, seek,
    // explicit resync). Between anchors the progress runs on the local clock.
    if (!frozen && (force_resync || m_resync_on_next_advance ||
                    line != m_current_line || jumped)) {
        m_anim_base_ms   = current_ms;
        m_anim_base_tick = now;
        m_anim_ms        = current_ms;
        m_resync_on_next_advance = false;
    } else if (frozen && m_playing && m_anim_timer && m_anim_base_ms >= 0) {
        // Freeze the interpolated time that is already on screen. Snapping to
        // current_ms here would move backwards by up to one HR update interval
        // because the 60 fps clock is normally ahead of the last ~10 fps
        // player report.
        m_anim_ms = m_anim_base_ms + (int)(now - m_anim_base_tick);
        m_anim_base_ms   = m_anim_ms;
        m_anim_base_tick = now;
        m_resync_on_next_advance = true;
    }

    const bool fade_was_active = m_line_fade_active;
    if (frozen && m_playing && m_anim_timer && m_line_fade_active)
        AdvanceLineFade(now);

    const bool line_changed = line != m_current_line;
    if (line_changed) {
        const int old_line = m_current_line;
        m_current_line = line;
        UpdatePanState();
        if (!bypass_fade && m_playing && m_visible &&
            m_theme.line_fade_enabled)
            StartLineFade(old_line, now);
        else
            FinishLineFade();
    }
    m_current_ms = current_ms;
    // A duplicated position report may freeze/re-anchor horizontal panning,
    // but the crossfade owns a separate wall clock and must keep its timer.
    // The authoritative PLAYER_STATE event still freezes both on real pause.
    if (m_playing && (m_line_fade_active || (!frozen && m_pan_active)))
        StartAnimTimer();
    else
        StopAnimTimer();
    if (m_visible && (line_changed || m_pan_active || m_line_fade_active ||
                      fade_was_active || bypass_fade || jumped))
        Render();
}

void LyricsWindow::SetPlaying(bool playing) {
    RenderLock lock(m_render_cs);
    if (playing == m_playing) return;
    if (!playing) {
        // Freeze at the currently displayed interpolated time. m_current_ms
        // is only refreshed by AIMP at ~10 fps and can be about 100 ms behind,
        // which made a panning line visibly spring backwards on pause.
        const ULONGLONG now = GetTickCount64();
        const bool fade_was_active = m_line_fade_active;
        if (m_anim_timer) AdvanceLineFade(now);
        if (m_anim_timer && m_anim_base_ms >= 0) {
            m_anim_ms = m_anim_base_ms + (int)(now - m_anim_base_tick);
            m_anim_base_ms   = m_anim_ms;
            m_anim_base_tick = now;
        }
        m_playing = false;
        StopAnimTimer();
        if ((m_pan_active || m_line_fade_active || fade_was_active) && m_visible)
            Render();
        return;
    }

    m_playing = true;
    // Wait for a position that has actually advanced before restarting. AIMP
    // may emit one or more copies of the paused position immediately after
    // the state change.
    m_resync_on_next_advance = true;
    if (m_line_fade_active) {
        m_line_fade_tick = GetTickCount64();
        if (m_visible) StartAnimTimer();
    }
}

// ---- Pan animation clock ---------------------------------------------------

void LyricsWindow::StartAnimTimer() {
    if (!m_hwnd || m_anim_timer) return;
    m_anim_timer = SetTimer(m_hwnd, kAnimTimerId, 16, nullptr);
}

void LyricsWindow::StopAnimTimer() {
    if (m_anim_timer) {
        KillTimer(m_hwnd, m_anim_timer);
        m_anim_timer = 0;
    }
}

void LyricsWindow::StartLineFade(int from_line, ULONGLONG now) {
    if (from_line == m_current_line || from_line == kNoFadeLine) {
        FinishLineFade();
        return;
    }
    m_line_fade_active = true;
    m_line_fade_from = from_line;
    m_line_fade_elapsed_ms = 0;
    m_line_fade_tick = now;
}

void LyricsWindow::FinishLineFade() {
    m_line_fade_active = false;
    m_line_fade_from = kNoFadeLine;
    m_line_fade_elapsed_ms = kLineFadeDurationMs;
    m_line_fade_tick = 0;
}

void LyricsWindow::AdvanceLineFade(ULONGLONG now) {
    if (!m_line_fade_active || !m_playing) return;
    if (!m_line_fade_tick) {
        m_line_fade_tick = now;
        return;
    }
    const ULONGLONG delta = now - m_line_fade_tick;
    m_line_fade_tick = now;
    const int remaining = kLineFadeDurationMs - m_line_fade_elapsed_ms;
    // A delayed window-timer/render callback must not jump directly from the
    // first frame to the completed frame.  Keep at least a few observable
    // blend steps; normal 16 ms ticks are unaffected.
    const ULONGLONG step = (std::min)(
        delta, (ULONGLONG)(std::min)(remaining, kMaxLineFadeFrameStepMs));
    m_line_fade_elapsed_ms += (int)step;
    if (m_line_fade_elapsed_ms >= kLineFadeDurationMs)
        FinishLineFade();
}

// Advances the pan clock at wall-clock rate from the last anchor, giving
// ~60 fps scrolling. The anchor is refreshed on verse changes and seeks;
// pause/stop freeze the clock via SetPlaying and the frozen-position guard.
void LyricsWindow::OnAnimTick() {
    RenderLock lock(m_render_cs);
    if (!m_hwnd || !m_visible || !m_playing ||
        (!m_pan_active && !m_line_fade_active)) {
        StopAnimTimer();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (m_pan_active && m_anim_base_ms >= 0)
        m_anim_ms = m_anim_base_ms + (int)(now - m_anim_base_tick);
    AdvanceLineFade(now);
    Render();
    if (!m_pan_active && !m_line_fade_active)
        StopAnimTimer();
}

static float MeasureTextWidth(IDWriteFactory* dw, IDWriteTextFormat* fmt,
                              const std::wstring& text) {
    if (!dw || !fmt || text.empty()) return 0.0f;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dw->CreateTextLayout(text.c_str(), (UINT32)text.size(), fmt,
                                    10000.0f, 100.0f, &layout)))
        return 0.0f;
    DWRITE_TEXT_METRICS tm = {};
    layout->GetMetrics(&tm);
    layout->Release();
    return tm.widthIncludingTrailingWhitespace;
}

// Measures the current line's rows and the pan duration (time until the next
// line). Called whenever the current line changes.
void LyricsWindow::UpdatePanState() {
    m_pan_w_cur = 0.0f;
    m_pan_w_norm = 0.0f;
    m_pan_duration = 4000.0f;
    m_pan_active = false;
    if (m_current_line < 0 || (size_t)m_current_line >= m_lyrics.lines.size())
        return;
    const auto& l = m_lyrics.lines[m_current_line];
    m_pan_w_cur = MeasureTextWidth(m_dw_factory, m_fmt_current, l.text);
    if (!l.translation.empty())
        m_pan_w_norm = MeasureTextWidth(m_dw_factory, m_fmt_normal, l.translation);
    const int total = (int)m_lyrics.lines.size();
    const int next_t = m_current_line + 1 < total
        ? m_lyrics.lines[m_current_line + 1].time_ms : 0;
    const float dur = (float)(next_t > l.time_ms ? next_t - l.time_ms : 4000);
    m_pan_duration = (std::max)(800.0f, dur);
}

void LyricsWindow::SetTheme(const LyricTheme& theme) {
    RenderLock lock(m_render_cs);
    bool need_fonts = (theme.font_name  != m_theme.font_name ||
                       theme.font_weight != m_theme.font_weight ||
                       theme.font_size_current != m_theme.font_size_current ||
                       theme.font_size_normal  != m_theme.font_size_normal);
    m_theme = theme;
    if (!m_theme.line_fade_enabled && m_line_fade_active)
        FinishLineFade();
    if (!m_pan_active && !m_line_fade_active)
        StopAnimTimer();
    if (need_fonts && m_dw_factory) CreateFonts();
    RebuildGradientBrushes();
    if (m_visible) Render();
}

// ---------------------------------------------------------------------------
// Position
// ---------------------------------------------------------------------------

void LyricsWindow::MoveTo(int x, int y) {
    if (m_hwnd) {
        ::SetWindowPos(m_hwnd, nullptr, x, y, 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        UpdateUnlockButton();
    }
}

void LyricsWindow::GetPos(int& x, int& y) const {
    RECT r; GetWindowRect(m_hwnd, &r);
    x = r.left; y = r.top;
}

void LyricsWindow::GetSize(int& w, int& h) const {
    w = m_width; h = m_height;
}

// ---------------------------------------------------------------------------
// Window state
// ---------------------------------------------------------------------------

int LyricsWindow::Scaled(int v) const { return (int)(v * m_dpi_scale + 0.5f); }

void LyricsWindow::TogglePin() {
    SetPinned(!m_pinned);
    NotifySettingsChanged();
}

void LyricsWindow::SetPinned(bool pinned) {
    m_pinned = pinned;
    LONG_PTR ex = GetWindowLongPtr(m_hwnd, GWL_EXSTYLE);
    if (m_pinned)
        ex |= WS_EX_TOPMOST;
    else
        ex &= ~WS_EX_TOPMOST;
    SetWindowLongPtr(m_hwnd, GWL_EXSTYLE, ex);
    ::SetWindowPos(m_hwnd, m_pinned ? HWND_TOPMOST : HWND_NOTOPMOST,
                   0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Render();
}

void LyricsWindow::SetLocked(bool locked) {
    if (m_locked == locked) return;
    m_locked = locked;
    // Locked = mouse-transparent: WS_EX_TRANSPARENT makes the window's
    // hit-testing skip the overlay entirely (clicks reach whatever is
    // underneath), and WM_NCHITTEST returns HTTRANSPARENT as a second line
    // of defense for layered windows.
    LONG_PTR ex = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
    if (m_locked)
        ex |= WS_EX_TRANSPARENT;
    else
        ex &= ~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, ex);
    if (m_locked) {
        m_hover_active = false;
        m_hover_start  = GetTickCount64();
        m_hover_leave  = 0;
        m_btn_visible  = false;
        if (!m_hover_timer && m_hwnd)
            m_hover_timer = SetTimer(m_hwnd, kHoverTimerId, 200, nullptr);
    } else {
        HideUnlockButton();
        m_btn_visible = false;
        if (m_hover_timer && m_hwnd) {
            KillTimer(m_hwnd, kHoverTimerId);
            m_hover_timer = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// Hover-to-unlock
// ---------------------------------------------------------------------------

void LyricsWindow::RefreshUnlockButtonMetrics(UINT dpi) {
    if (!dpi) dpi = GetWindowDpiCompat(m_hwnd);
    if (!dpi) dpi = 96;

    const int button_size = (std::max)(1, MulDiv(44, dpi, 96));
    const int icon_size = (std::max)(1, MulDiv(24, dpi, 96));
    if (dpi == m_unlock_btn_dpi && button_size == m_unlock_btn_size &&
        m_unlock_icon)
        return;

    HICON icon = LoadUnlockIcon(icon_size);
    if (icon) {
        if (m_unlock_icon) DestroyIcon(m_unlock_icon);
        m_unlock_icon = icon;
    }
    m_unlock_btn_dpi = dpi;
    m_unlock_btn_size = button_size;

    if (m_unlock_btn) {
        const int corner = MulDiv(11, static_cast<int>(dpi), 96);
        HRGN rgn = CreateRoundRectRgn(0, 0, button_size + 1,
                                      button_size + 1,
                                      corner * 2, corner * 2);
        if (!SetWindowRgn(m_unlock_btn, rgn, TRUE)) DeleteObject(rgn);
    }
}

void LyricsWindow::UpdateUnlockButton() {
    if (!m_unlock_btn || !m_hwnd) return;
    RefreshUnlockButtonMetrics();
    RECT r = {};
    GetWindowRect(m_hwnd, &r);

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    HMONITOR monitor = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(monitor, &mi))
        mi.rcWork = {0, 0, GetSystemMetrics(SM_CXSCREEN),
                    GetSystemMetrics(SM_CYSCREEN)};

    // Center above the overlay, clamped to the current monitor's work area.
    // At the top edge, place it just inside the overlay so it never disappears
    // off-screen.
    int gap = MulDiv(4, static_cast<int>(m_unlock_btn_dpi), 96);
    int x = r.left + (r.right - r.left - m_unlock_btn_size) / 2;
    int y = r.top - m_unlock_btn_size - gap;
    const int work_left   = static_cast<int>(mi.rcWork.left);
    const int work_top    = static_cast<int>(mi.rcWork.top);
    const int work_right  = static_cast<int>(mi.rcWork.right);
    const int work_bottom = static_cast<int>(mi.rcWork.bottom);
    x = (std::max)(work_left,
                   (std::min)(x, work_right - m_unlock_btn_size));
    if (y < work_top) y = r.top + gap;
    y = (std::max)(work_top,
                   (std::min)(y, work_bottom - m_unlock_btn_size));
    ::SetWindowPos(m_unlock_btn, HWND_TOPMOST, x, y,
                   m_unlock_btn_size, m_unlock_btn_size,
                   SWP_NOACTIVATE);
}

void LyricsWindow::ShowUnlockButton() {
    if (!m_unlock_btn || !m_locked || !m_visible) return;
    m_unlock_btn_hovered = false;
    m_unlock_btn_pressed = false;
    SetLayeredWindowAttributes(m_unlock_btn, 0, 220, LWA_ALPHA);
    UpdateUnlockButton();
    ShowWindow(m_unlock_btn, SW_SHOWNOACTIVATE);
    m_btn_visible = true;
    InvalidateRect(m_unlock_btn, nullptr, FALSE);
}

void LyricsWindow::HideUnlockButton() {
    if (m_unlock_btn && IsWindowVisible(m_unlock_btn))
        ShowWindow(m_unlock_btn, SW_HIDE);
    m_btn_visible = false;
    m_unlock_btn_hovered = false;
    m_unlock_btn_pressed = false;
}

void LyricsWindow::SetShowTranslation(bool show, bool manual) {
    if (manual) m_show_translation_manual = true;
    if (m_show_translation == show) return;
    m_show_translation = show;
    if (m_visible) Render();
}

// ---------------------------------------------------------------------------
// D2D initialisation
// ---------------------------------------------------------------------------

static IDWriteTextFormat* create_fmt(IDWriteFactory* dw, const wchar_t* name,
                                    DWRITE_FONT_WEIGHT weight,
                                    float size) {
    IDWriteTextFormat* fmt = nullptr;
    dw->CreateTextFormat(name, nullptr, weight,
                         DWRITE_FONT_STYLE_NORMAL,
                         DWRITE_FONT_STRETCH_NORMAL,
                         size, L"", &fmt);
    if (fmt) {
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    }
    return fmt;
}

void LyricsWindow::CreateFonts() {
    if (m_fmt_current) { m_fmt_current->Release(); m_fmt_current = nullptr; }
    if (m_fmt_normal)  { m_fmt_normal->Release();  m_fmt_normal  = nullptr; }
    if (m_fmt_btn)     { m_fmt_btn->Release();     m_fmt_btn     = nullptr; }

    float sc = m_dpi_scale;
    m_fmt_current = create_fmt(m_dw_factory, m_theme.font_name.c_str(),
                               m_theme.font_weight,
                               m_theme.font_size_current * sc);
    m_fmt_normal  = create_fmt(m_dw_factory, m_theme.font_name.c_str(),
                               m_theme.font_weight,
                               m_theme.font_size_normal * sc);
    m_fmt_btn     = create_fmt(m_dw_factory, L"Segoe UI",
                               DWRITE_FONT_WEIGHT_NORMAL,
                               13.0f * sc);
}

void LyricsWindow::RebuildGradientBrushes() {
    ID2D1RenderTarget* target = RenderTarget();
    if (!target) return;
    auto make = [&](ID2D1LinearGradientBrush** out, D2D1_COLOR_F top,
                    D2D1_COLOR_F bottom) {
        if (*out) { (*out)->Release(); *out = nullptr; }
        ID2D1GradientStopCollection* stops = nullptr;
        D2D1_GRADIENT_STOP ss[2] = {
            {0.0f, top},
            {1.0f, bottom},
        };
        if (FAILED(target->CreateGradientStopCollection(ss, 2, &stops)))
            return;
        target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(
                D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(0.0f, 1.0f)),
            stops, out);
        stops->Release();
    };
    make(&m_grad_cur,  m_theme.text_current, m_theme.text_current_end);
    make(&m_grad_next, m_theme.text_next,    m_theme.text_next_end);
}

ID2D1RenderTarget* LyricsWindow::RenderTarget() const {
    if (m_device_context)
        return static_cast<ID2D1RenderTarget*>(m_device_context);
    return m_dc_target;
}

void LyricsWindow::DiscardTargetResources() {
    if (m_brush)       { m_brush->Release();       m_brush       = nullptr; }
    if (m_fill_brush)  { m_fill_brush->Release();  m_fill_brush  = nullptr; }
    if (m_grad_cur)    { m_grad_cur->Release();    m_grad_cur    = nullptr; }
    if (m_grad_next)   { m_grad_next->Release();   m_grad_next   = nullptr; }
}

void LyricsWindow::DiscardDeviceContextBackend() {
    if (m_device_context) m_device_context->SetTarget(nullptr);
    if (m_target_bitmap) { m_target_bitmap->Release(); m_target_bitmap = nullptr; }
    if (m_gdi_interop) { m_gdi_interop->Release(); m_gdi_interop = nullptr; }
    if (m_device_context) {
        m_device_context->Release();
        m_device_context = nullptr;
    }
    if (m_d2d_device) { m_d2d_device->Release(); m_d2d_device = nullptr; }
    if (m_d3d_device) { m_d3d_device->Release(); m_d3d_device = nullptr; }
}

bool LyricsWindow::InitDeviceContextBackend(ID2D1Factory1* factory) {
    if (!factory) return false;

    static const D3D_FEATURE_LEVEL feature_levels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
        D3D_FEATURE_LEVEL_9_3,
    };
    D3D_FEATURE_LEVEL selected_level = D3D_FEATURE_LEVEL_9_3;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, feature_levels,
        ARRAYSIZE(feature_levels), D3D11_SDK_VERSION, &m_d3d_device,
        &selected_level, nullptr);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, feature_levels,
            ARRAYSIZE(feature_levels), D3D11_SDK_VERSION, &m_d3d_device,
            &selected_level, nullptr);
    }
    if (FAILED(hr)) {
        DiscardDeviceContextBackend();
        return false;
    }

    IDXGIDevice* dxgi_device = nullptr;
    hr = m_d3d_device->QueryInterface(__uuidof(IDXGIDevice),
                                      reinterpret_cast<void**>(&dxgi_device));
    if (SUCCEEDED(hr))
        hr = factory->CreateDevice(dxgi_device, &m_d2d_device);
    if (dxgi_device) dxgi_device->Release();
    if (SUCCEEDED(hr))
        hr = m_d2d_device->CreateDeviceContext(
            D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_device_context);
    if (SUCCEEDED(hr))
        hr = m_device_context->QueryInterface(
            __uuidof(ID2D1GdiInteropRenderTarget),
            reinterpret_cast<void**>(&m_gdi_interop));
    if (FAILED(hr)) {
        DiscardDeviceContextBackend();
        return false;
    }

    // Querying the newer interface does not introduce a static d2d1_3.dll
    // dependency.  It merely records the highest interface exposed by the
    // already-created runtime object.
    ID2D1DeviceContext2* context2 = nullptr;
    if (SUCCEEDED(m_device_context->QueryInterface(
            __uuidof(ID2D1DeviceContext2),
            reinterpret_cast<void**>(&context2)))) {
        m_render_backend = LyricRenderBackend::Direct2D13;
        context2->Release();
    } else {
        m_render_backend = LyricRenderBackend::Direct2D11;
    }

    // Treat effects as a runtime capability rather than assuming that every
    // successful 1.1 device exposes the two effects used by future style
    // settings.  This flag drives UI visibility and the soft/hard fallback.
    ID2D1Effect* blur = nullptr;
    ID2D1Effect* shadow = nullptr;
    const bool has_blur = SUCCEEDED(m_device_context->CreateEffect(
        CLSID_D2D1GaussianBlur, &blur));
    const bool has_shadow = SUCCEEDED(m_device_context->CreateEffect(
        CLSID_D2D1Shadow, &shadow));
    if (blur) blur->Release();
    if (shadow) shadow->Release();
    m_effects_available = has_blur && has_shadow;
    return true;
}

bool LyricsWindow::InitD2D() {
    m_is_windows7 = IsWindows7Runtime();
    // Multi-threaded factory: rendering is serialized by m_render_cs but can
    // be entered from AIMP's callback thread and the animation timer thread.
    ID2D1Factory1* factory1 = nullptr;
    HRESULT hr = D2D1CreateFactory(
        D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), nullptr,
        reinterpret_cast<void**>(&factory1));
    if (SUCCEEDED(hr) && factory1) {
        m_has_d2d11_runtime = true;
        // Keep the reference through the base interface.  Factory1 inherits
        // ID2D1Factory, so geometry creation and the 1.0 fallback share it.
        m_d2d_factory = static_cast<ID2D1Factory*>(factory1);
        InitDeviceContextBackend(factory1);
    } else {
        m_has_d2d11_runtime = false;
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED,
                               &m_d2d_factory);
        if (FAILED(hr)) return false;
    }

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                              __uuidof(IDWriteFactory),
                              reinterpret_cast<IUnknown**>(&m_dw_factory));
    if (FAILED(hr)) return false;

    CreateFonts();
    if (!m_fmt_current || !m_fmt_normal || !m_fmt_btn) return false;

    return ResizeBuffer(m_width, m_height);
}

bool LyricsWindow::FallBackToD2D10() {
    DiscardTargetResources();
    DiscardDeviceContextBackend();
    m_render_backend = LyricRenderBackend::Direct2D10;
    m_effects_available = false;
    return ResizeBuffer(m_width, m_height);
}

void LyricsWindow::DiscardD2D() {
    RenderLock lock(m_render_cs);
    DiscardTargetResources();
    if (m_fmt_btn)     { m_fmt_btn->Release();     m_fmt_btn     = nullptr; }
    if (m_fmt_current) { m_fmt_current->Release(); m_fmt_current = nullptr; }
    if (m_fmt_normal)  { m_fmt_normal->Release();  m_fmt_normal  = nullptr; }
    if (m_dc_target)   { m_dc_target->Release();   m_dc_target   = nullptr; }
    DiscardDeviceContextBackend();
    if (m_dw_factory)  { m_dw_factory->Release();  m_dw_factory  = nullptr; }
    if (m_d2d_factory) { m_d2d_factory->Release(); m_d2d_factory = nullptr; }

    if (m_old_bmp && m_buffer_dc) {
        SelectObject(m_buffer_dc, m_old_bmp);
        m_old_bmp = nullptr;
    }
    if (m_buffer_bmp) { DeleteObject(m_buffer_bmp); m_buffer_bmp = nullptr; }
    if (m_buffer_dc)  { DeleteDC(m_buffer_dc);       m_buffer_dc  = nullptr; }
}

bool LyricsWindow::ResizeBuffer(int w, int h) {
    m_width = w;
    m_height = h;
    DiscardTargetResources();

    if (m_device_context) {
        m_device_context->SetTarget(nullptr);
        if (m_target_bitmap) {
            m_target_bitmap->Release();
            m_target_bitmap = nullptr;
        }

        const D2D1_BITMAP_PROPERTIES1 bitmap_props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_GDI_COMPATIBLE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                              D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        HRESULT hr = m_device_context->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(w), static_cast<UINT32>(h)),
            nullptr, 0, bitmap_props, &m_target_bitmap);
        if (FAILED(hr)) return FallBackToD2D10();
        m_device_context->SetTarget(m_target_bitmap);
        m_buffer_size = {w, h};

        hr = m_device_context->CreateSolidColorBrush(
            D2D1::ColorF(1, 1, 1, 1), &m_brush);
        if (SUCCEEDED(hr))
            hr = m_device_context->CreateSolidColorBrush(
                D2D1::ColorF(1, 1, 1, 1), &m_fill_brush);
        if (FAILED(hr)) return FallBackToD2D10();
        RebuildGradientBrushes();
        return true;
    }

    if (m_dc_target) { m_dc_target->Release(); m_dc_target = nullptr; }
    if (m_old_bmp && m_buffer_dc) {
        SelectObject(m_buffer_dc, m_old_bmp);
        m_old_bmp = nullptr;
    }
    if (m_buffer_bmp) { DeleteObject(m_buffer_bmp); m_buffer_bmp = nullptr; }

    if (!m_buffer_dc) {
        HDC screen = GetDC(nullptr);
        m_buffer_dc = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
    }

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize        = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth       = w;
    bi.bmiHeader.biHeight      = -h;
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    m_buffer_bmp = CreateDIBSection(m_buffer_dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!m_buffer_bmp) return false;

    m_old_bmp = (HBITMAP)SelectObject(m_buffer_dc, m_buffer_bmp);
    m_buffer_size = {w, h};

    D2D1_RENDER_TARGET_PROPERTIES props =
        D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));

    HRESULT hr = m_d2d_factory->CreateDCRenderTarget(&props, &m_dc_target);
    if (FAILED(hr)) return false;

    RECT rc = {0, 0, w, h};
    hr = m_dc_target->BindDC(m_buffer_dc, &rc);
    if (FAILED(hr)) return false;

    hr = m_dc_target->CreateSolidColorBrush(D2D1::ColorF(1,1,1,1), &m_brush);
    if (FAILED(hr)) return false;
    hr = m_dc_target->CreateSolidColorBrush(D2D1::ColorF(1,1,1,1), &m_fill_brush);
    if (FAILED(hr)) return false;

    RebuildGradientBrushes();
    return true;
}

// ---------------------------------------------------------------------------
// Render - karaoke style: 1 or 2 lines, no scrolling
// ---------------------------------------------------------------------------

void LyricsWindow::Render() {
    RenderLock lock(m_render_cs);
    ID2D1RenderTarget* target = RenderTarget();
    if (!target || !m_hwnd) return;

    RECT cr, wr;
    GetClientRect(m_hwnd, &cr);
    GetWindowRect(m_hwnd, &wr);
    int w = cr.right - cr.left;
    int h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) return;
    if (w != m_buffer_size.cx || h != m_buffer_size.cy) {
        if (!ResizeBuffer(w, h)) return;
        target = RenderTarget();
        if (!target) return;
    }
    m_pan_active = (m_pan_w_cur > (float)w) || (m_pan_w_norm > (float)w);

    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0, 0, 0));

    // Near-invisible fill so layered window catches mouse across entire area
    m_brush->SetOpacity(1.0f);
    m_brush->SetColor(D2D1::ColorF(0, 0, 0, 0.005f));
    target->FillRectangle(D2D1::RectF(0, 0, (float)w, (float)h), m_brush);

    // Optional user-configured background. It deliberately does not change
    // while dragging, so the idle and move previews match exactly.
    if (m_theme.background_enabled) {
        m_brush->SetColor(m_theme.background);
        target->FillRectangle(D2D1::RectF(0, 0, (float)w, (float)h), m_brush);
    }

    // ---- Lyrics ----
    // Outline + fill pass shared by the placeholder and lyric lines.
    // The fill brush is either the solid color brush or a per-line gradient.
    auto draw_outlined = [&](const std::wstring& text, IDWriteTextFormat* fmt,
                             const D2D1_RECT_F& rc, ID2D1Brush* fill,
                             bool current, float opacity) {
        m_brush->SetColor(current ? m_theme.outline : m_theme.outline_next);
        m_brush->SetOpacity(opacity);
        fill->SetOpacity(opacity);
        // DrawGeometry strokes equally inside and outside the glyph path.  A
        // 2px stroke therefore preserves the old visible 1px outer outline.
        DrawTextAsGeometry(m_dw_factory, m_d2d_factory, target, text, fmt, rc,
                           m_brush, fill, 2.0f * (float)Scaled(1));
    };

    // Pick the fill brush for a line; the gradient spans the line rect from
    // top to bottom. When gradients are off, fall back to the top color.
    auto fill_brush = [&](bool current, const D2D1_RECT_F& rc) -> ID2D1Brush* {
        if (m_theme.gradient_enabled) {
            ID2D1LinearGradientBrush* g = current ? m_grad_cur : m_grad_next;
            if (g) {
                g->SetStartPoint(D2D1::Point2F(rc.left, rc.top));
                g->SetEndPoint(D2D1::Point2F(rc.left, rc.bottom));
                return g;
            }
        }
        m_fill_brush->SetColor(current ? m_theme.text_current : m_theme.text_next);
        return m_fill_brush;
    };

    // Render a complete lyric block for one line index. The line-change
    // transition invokes this twice: the outgoing block fades out while the
    // incoming block fades in, without changing either block's selection.
    auto draw_lyric_block = [&](int active_line, float opacity) {
    // Before the first lyric line (long intro) show the same placeholder as
    // when there are no lyrics (artist - title / "No lyrics").
    if (m_lyrics.lines.empty() || active_line < 0) {
        // Show "Artist - Title" if known, otherwise placeholder
        std::wstring info;
        if (!m_lyrics.artist.empty() || !m_lyrics.title.empty()) {
            info = m_lyrics.artist;
            if (!m_lyrics.artist.empty() && !m_lyrics.title.empty())
                info += L" - ";
            info += m_lyrics.title;
        } else {
            info = OnLocalize ? OnLocalize(L"NoLyrics", L"No lyrics")
                              : std::wstring(L"No lyrics");
        }
        // Same style and centering as the current line in single-line mode.
        float size = m_theme.font_size_current * m_dpi_scale;
        float line_h = size * m_theme.line_spacing;
        float start_y = ((float)h - line_h) * 0.5f;
        D2D1_RECT_F rc = {0.0f, start_y, (float)w, start_y + line_h};
        draw_outlined(info, m_fmt_current, rc, fill_brush(true, rc), true,
                      opacity);
    } else {
        int total = (int)m_lyrics.lines.size();
        int cur   = (std::max)(0, (std::min)(total - 1, active_line));
        const bool is_live_block = cur == m_current_line;
        const auto& active = m_lyrics.lines[cur];
        const float pan_w_cur = is_live_block
            ? m_pan_w_cur
            : MeasureTextWidth(m_dw_factory, m_fmt_current, active.text);
        const float pan_w_norm = is_live_block
            ? m_pan_w_norm
            : MeasureTextWidth(m_dw_factory, m_fmt_normal, active.translation);
        const int next_t = cur + 1 < total ? m_lyrics.lines[cur + 1].time_ms : 0;
        const float raw_duration = (float)(next_t > active.time_ms
            ? next_t - active.time_ms : 4000);
        const float pan_duration = is_live_block
            ? m_pan_duration : (std::max)(800.0f, raw_duration);

        // Horizontal pan for lines wider than the window: the text moves from
        // left-aligned to right-aligned across the line's display duration.
        auto pan_offset = [&](float text_w) -> float {
            const float d = text_w - (float)w;
            if (d <= 0.0f) return 0.0f;
            // Lines whose display gap exceeds 3 s hold still for 0.5 s at
            // both ends, then scroll across the remaining time.
            float dur  = pan_duration;
            float hold = dur > 3000.0f ? 500.0f : 0.0f;
            float t    = (float)(m_anim_ms - m_lyrics.lines[cur].time_ms);
            float progress;
            if (t <= hold)
                progress = 0.0f;
            else if (t >= dur - hold)
                progress = 1.0f;
            else if (dur > 2.0f * hold)
                progress = (t - hold) / (dur - 2.0f * hold);
            else
                progress = 0.0f;
            progress = (std::max)(0.0f, (std::min)(1.0f, progress));
            return d * 0.5f - progress * d;
        };

        if (m_show_translation) {
            // Bilingual mode: always render the current unit as "original +
            // translation" (one row each) and ignore the single/double-line
            // option. Lines without a translation render as a single row.
            const auto& line = m_lyrics.lines[cur];
            float size_cur  = m_theme.font_size_current * m_dpi_scale;
            float size_norm = m_theme.font_size_normal * m_dpi_scale;
            float lh_cur  = size_cur * m_theme.line_spacing;
            float lh_norm = size_norm * m_theme.line_spacing;
            float block_h = lh_cur + (line.translation.empty() ? 0.0f : lh_norm);
            float y = ((float)h - block_h) * 0.5f;

            D2D1_RECT_F rc = { 0.0f, y, (float)w, y + lh_cur };
            const float ox_cur = pan_offset(pan_w_cur);
            rc.left += ox_cur;
            rc.right += ox_cur;
            draw_outlined(line.text, m_fmt_current, rc, fill_brush(true, rc),
                          true, opacity);
            y += lh_cur;

            if (!line.translation.empty()) {
                D2D1_RECT_F trc = { 0.0f, y, (float)w, y + lh_norm };
                const float ox_norm = pan_offset(pan_w_norm);
                trc.left += ox_norm;
                trc.right += ox_norm;
                draw_outlined(line.translation, m_fmt_normal, trc,
                              fill_brush(false, trc), false, opacity);
            }
        } else {
            // Original mode: show 1-2 lyric units without translations.
            int show = (std::max)(1, (std::min)(2, m_theme.visible_lines));

            // Total height of the lines that will actually be drawn, so the
            // block stays centered even when only one line remains visible
            // (e.g. last line of the song, or a single-line lyric set).
            float block_h = 0.0f;
            for (int i = 0; i < show && cur + i < total; ++i) {
                float size = (i == 0 ? m_theme.font_size_current : m_theme.font_size_normal) * m_dpi_scale;
                block_h += size * m_theme.line_spacing;
            }
            float y = ((float)h - block_h) * 0.5f;

            for (int i = 0; i < show; ++i) {
                int idx = cur + i;
                if (idx >= total) break;

                bool is_current = (i == 0);
                IDWriteTextFormat* fmt = is_current ? m_fmt_current : m_fmt_normal;
                float size = (is_current ? m_theme.font_size_current : m_theme.font_size_normal) * m_dpi_scale;

                float line_h = size * m_theme.line_spacing;
                D2D1_RECT_F rc = { 0.0f, y, (float)w, y + line_h };
                if (is_current) {
                    const float ox = pan_offset(pan_w_cur);
                    rc.left += ox;
                    rc.right += ox;
                }
                draw_outlined(m_lyrics.lines[idx].text, fmt, rc,
                              fill_brush(is_current, rc), is_current, opacity);
                y += line_h;
            }
        }
    }
    };

    if (m_line_fade_active && m_line_fade_from != kNoFadeLine) {
        float progress = (float)m_line_fade_elapsed_ms /
                         (float)kLineFadeDurationMs;
        progress = (std::max)(0.0f, (std::min)(1.0f, progress));
        // Smoothstep avoids a harsh velocity change at either end.
        progress = progress * progress * (3.0f - 2.0f * progress);
        draw_lyric_block(m_line_fade_from, 1.0f - progress);
        draw_lyric_block(m_current_line, progress);
    } else {
        draw_lyric_block(m_current_line, 1.0f);
    }

    // Do not leak transition opacity into the next frame's background fills.
    m_brush->SetOpacity(1.0f);
    m_fill_brush->SetOpacity(1.0f);
    if (m_grad_cur) m_grad_cur->SetOpacity(1.0f);
    if (m_grad_next) m_grad_next->SetOpacity(1.0f);

    // Present.  The 1.1/1.3 path exposes its GDI-compatible target bitmap
    // through GetDC; the 1.0 fallback keeps using the DIB section.
    BLENDFUNCTION blend = {};
    blend.BlendOp             = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat         = AC_SRC_ALPHA;

    HDC screen_dc = GetDC(nullptr);
    POINT pt_src  = {0, 0};
    POINT pt_dst  = {wr.left, wr.top};
    SIZE  sz      = {w, h};

    if (m_device_context && m_gdi_interop) {
        HDC target_dc = nullptr;
        const HRESULT dc_hr = m_gdi_interop->GetDC(
            D2D1_DC_INITIALIZE_MODE_COPY, &target_dc);
        if (SUCCEEDED(dc_hr) && target_dc) {
            UpdateLayeredWindow(m_hwnd, screen_dc, &pt_dst, &sz,
                                target_dc, &pt_src, 0, &blend, ULW_ALPHA);
            m_gdi_interop->ReleaseDC(nullptr);
        }
        const HRESULT end_hr = target->EndDraw();
        ReleaseDC(nullptr, screen_dc);
        if (FAILED(dc_hr) || FAILED(end_hr)) {
            // Device/interop loss is a session-local failure: keep the lyrics
            // usable immediately through the Direct2D 1.0 DCRenderTarget.
            if (FallBackToD2D10()) Render();
        }
        return;
    }

    const HRESULT end_hr = target->EndDraw();
    if (SUCCEEDED(end_hr)) {
        UpdateLayeredWindow(m_hwnd, screen_dc, &pt_dst, &sz,
                            m_buffer_dc, &pt_src, 0, &blend, ULW_ALPHA);
    } else if (end_hr == D2DERR_RECREATE_TARGET && ResizeBuffer(w, h)) {
        ReleaseDC(nullptr, screen_dc);
        Render();
        return;
    }
    ReleaseDC(nullptr, screen_dc);
}

void LyricsWindow::ShowContextMenu(int x, int y) {
    auto L = [&](const wchar_t* key, const wchar_t* fb) -> std::wstring {
        return OnLocalize ? OnLocalize(key, fb) : std::wstring(fb);
    };
    HMENU menu = CreatePopupMenu();
    // Settings
    AppendMenuW(menu, MF_STRING, 1, L(L"Settings", L"Settings...").c_str());
    // Lock / Unlock lyrics (when locked, the window cannot be dragged)
    AppendMenuW(menu, MF_STRING, 2,
        (m_locked ? L(L"UnlockLyrics", L"Unlock Lyrics")
                  : L(L"LockLyrics", L"Lock Lyrics")).c_str());
    // Close
    AppendMenuW(menu, MF_STRING, 3, L(L"Close", L"Close").c_str());
    // Always on top (Pinned)
    AppendMenuW(menu, MF_STRING | (m_pinned ? MF_CHECKED : 0), 4,
                L(L"AlwaysOnTop", L"Always on Top").c_str());
    // Show translation (bilingual) - same state as the options page.
    AppendMenuW(menu, MF_STRING | (m_show_translation ? MF_CHECKED : 0), 5,
                L(L"ShowTranslation", L"Show Translation").c_str());
    // Playback control
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 6, L(L"PlayPause", L"Play/Pause").c_str());
    AppendMenuW(menu, MF_STRING, 7, L(L"StopTrack", L"Stop").c_str());
    AppendMenuW(menu, MF_STRING, 8, L(L"PrevTrack", L"Previous").c_str());
    AppendMenuW(menu, MF_STRING, 9, L(L"NextTrack", L"Next").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 10, L(L"OpenMainWindow", L"Open Main Window").c_str());

    POINT pt = {x, y};
    ClientToScreen(m_hwnd, &pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
                             pt.x, pt.y, 0, m_hwnd, nullptr);
    DestroyMenu(menu);

    switch (cmd) {
    case 1:  // Settings...
        if (OnSettingsRequested) OnSettingsRequested();
        break;
    case 2:  // Lock / Unlock
        SetLocked(!m_locked);
        NotifySettingsChanged();
        break;
    case 3: Hide();        break;
    case 4: TogglePin();   break;
    case 5:  // Show Translation
        SetShowTranslation(!m_show_translation, true);
        NotifySettingsChanged();
        break;
    case 6:  // Play / Pause
        if (OnPlayerCommand) OnPlayerCommand(PlayerCommand::PlayPause);
        break;
    case 7:  // Stop
        if (OnPlayerCommand) OnPlayerCommand(PlayerCommand::Stop);
        break;
    case 8:  // Previous
        if (OnPlayerCommand) OnPlayerCommand(PlayerCommand::Prev);
        break;
    case 9:  // Next
        if (OnPlayerCommand) OnPlayerCommand(PlayerCommand::Next);
        break;
    case 10: // Open main window
        if (OnPlayerCommand) OnPlayerCommand(PlayerCommand::ShowMainWindow);
        break;
    }
}

void LyricsWindow::NotifySettingsChanged() {
    if (OnSettingsChanged) OnSettingsChanged();
}

// ---------------------------------------------------------------------------
// Persistence (simple INI format, standalone test app)
// ---------------------------------------------------------------------------

static std::wstring to_wstr(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

static std::string to_utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

static std::string read_str(const std::string& line, const std::string& key) {
    auto p = line.find(key);
    if (p == std::string::npos) return "";
    p += key.size();
    while (p < line.size() && line[p] == ' ') ++p;
    auto end = line.find('\n', p);
    if (end == std::string::npos) end = line.size();
    return line.substr(p, end - p);
}

static int read_int(const std::string& line, const std::string& key, int def) {
    auto s = read_str(line, key);
    return s.empty() ? def : std::atoi(s.c_str());
}

static void wline(std::string& out, const std::string& key, const std::string& val) {
    out += key + " " + val + "\n";
}

bool LyricsWindow::SaveSettings(const std::wstring& path) const {
    std::string out;
    wline(out, "font_name",         to_utf8(m_theme.font_name));
    wline(out, "font_weight",       std::to_string((int)m_theme.font_weight));
    wline(out, "font_size_current", std::to_string((int)(m_theme.font_size_current * 10)));
    wline(out, "font_size_normal",  std::to_string((int)(m_theme.font_size_normal * 10)));
    wline(out, "visible_lines",     std::to_string(m_theme.visible_lines));
    auto c2h = [](D2D1_COLOR_F c) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%02X%02X%02X",
                 (int)(c.r*255), (int)(c.g*255), (int)(c.b*255));
        return std::string(buf);
    };
    wline(out, "color_current", c2h(m_theme.text_current));
    wline(out, "color_next",    c2h(m_theme.text_next));
    wline(out, "color_outline", c2h(m_theme.outline));
    wline(out, "color_outline_next", c2h(m_theme.outline_next));
    wline(out, "color_current_end", c2h(m_theme.text_current_end));
    wline(out, "color_next_end",    c2h(m_theme.text_next_end));
    wline(out, "gradient_enabled",  std::to_string(m_theme.gradient_enabled ? 1 : 0));
    wline(out, "background_enabled", std::to_string(m_theme.background_enabled ? 1 : 0));
    wline(out, "background_color",   c2h(m_theme.background));
    wline(out, "background_opacity", std::to_string((int)(m_theme.background.a * 100)));
    wline(out, "line_fade_enabled", std::to_string(m_theme.line_fade_enabled ? 1 : 0));
    wline(out, "opacity",       std::to_string((int)(m_theme.text_current.a * 100)));
    wline(out, "opacity_next",  std::to_string((int)(m_theme.text_next.a * 100)));
    wline(out, "pinned",        std::to_string(m_pinned ? 1 : 0));
    wline(out, "locked",        std::to_string(m_locked ? 1 : 0));
    wline(out, "show_translation", std::to_string(m_show_translation ? 1 : 0));

    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    WriteFile(h, out.c_str(), (DWORD)out.size(), &written, nullptr);
    CloseHandle(h);
    return true;
}

bool LyricsWindow::LoadSettings(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                            nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, nullptr);
    if (size == 0 || size > 4096) { CloseHandle(h); return false; }
    std::string raw(size, '\0');
    DWORD read = 0;
    ReadFile(h, &raw[0], size, &read, nullptr);
    CloseHandle(h);

    auto h2c = [](const std::string& hex) -> D2D1_COLOR_F {
        if (hex.size() < 6) return {1,1,1,1};
        auto b = [&](int i) { return (float)std::strtol(hex.substr(i,2).c_str(), nullptr, 16) / 255.0f; };
        return {b(0), b(2), b(4), 1.0f};
    };

    m_theme.font_name         = to_wstr(read_str(raw, "font_name"));
    m_theme.font_weight       = (DWRITE_FONT_WEIGHT)read_int(raw, "font_weight", (int)DWRITE_FONT_WEIGHT_REGULAR);
    m_theme.font_size_current = read_int(raw, "font_size_current", 384) / 10.0f;
    m_theme.font_size_normal  = read_int(raw, "font_size_normal", 320) / 10.0f;
    m_theme.visible_lines     = read_int(raw, "visible_lines", 2);
    m_theme.text_current      = h2c(read_str(raw, "color_current"));
    m_theme.text_next         = h2c(read_str(raw, "color_next"));
    m_theme.outline           = h2c(read_str(raw, "color_outline"));
    m_theme.outline_next      = h2c(read_str(raw, "color_outline_next"));
    m_theme.text_current_end  = h2c(read_str(raw, "color_current_end"));
    m_theme.text_next_end     = h2c(read_str(raw, "color_next_end"));
    m_theme.gradient_enabled  = read_int(raw, "gradient_enabled", 1) != 0;
    m_theme.background_enabled = read_int(raw, "background_enabled", 0) != 0;
    const std::string background_hex = read_str(raw, "background_color");
    m_theme.background         = background_hex.empty()
        ? D2D1_COLOR_F{0, 0, 0, 1} : h2c(background_hex);
    float background_opacity  = read_int(raw, "background_opacity", 45) / 100.0f;
    if (background_opacity < 0.0f) background_opacity = 0.0f;
    if (background_opacity > 1.0f) background_opacity = 1.0f;
    m_theme.background.a      = background_opacity;
    m_theme.line_fade_enabled = read_int(raw, "line_fade_enabled", 1) != 0;
    float opacity             = read_int(raw, "opacity", 100) / 100.0f;
    if (opacity < 0.1f) opacity = 0.1f;
    if (opacity > 1.0f) opacity = 1.0f;
    m_theme.text_current.a    = opacity;
    m_theme.outline.a         = opacity * 0.75f;
    float opacity_next        = read_int(raw, "opacity_next", 100) / 100.0f;
    if (opacity_next < 0.1f) opacity_next = 0.1f;
    if (opacity_next > 1.0f) opacity_next = 1.0f;
    m_theme.text_next.a       = opacity_next;
    m_theme.outline_next.a    = opacity_next * 0.75f;
    m_theme.text_current_end.a = m_theme.text_current.a;
    m_theme.text_next_end.a    = m_theme.text_next.a;
    m_pinned                  = read_int(raw, "pinned", 1) != 0;
    const bool locked         = read_int(raw, "locked", 0) != 0;
    m_show_translation        = read_int(raw, "show_translation", 0) != 0;

    if (m_theme.font_name.empty()) m_theme.font_name = L"\u5FAE\u8F6F\u96C5\u9ED1";
    if (m_dw_factory) CreateFonts();
    RebuildGradientBrushes();
    // Apply pinned state
    LONG_PTR ex = GetWindowLongPtr(m_hwnd, GWL_EXSTYLE);
    if (m_pinned) ex |= WS_EX_TOPMOST; else ex &= ~WS_EX_TOPMOST;
    SetWindowLongPtr(m_hwnd, GWL_EXSTYLE, ex);
    ::SetWindowPos(m_hwnd, m_pinned ? HWND_TOPMOST : HWND_NOTOPMOST,
                   0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    // Route through SetLocked() so the mouse-transparent style and the
    // hover timer are applied consistently with runtime lock/unlock.
    if (locked != m_locked)
        SetLocked(locked);
    return true;
}

// ---------------------------------------------------------------------------
// Message handling
// ---------------------------------------------------------------------------

LRESULT CALLBACK LyricsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    LyricsWindow* self;
    if (msg == WM_CREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCT*>(lp);
        self = static_cast<LyricsWindow*>(cs->lpCreateParams);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<LyricsWindow*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    }
    if (self)
        return self->HandleMessage(msg, wp, lp);
    return DefWindowProc(hwnd, msg, wp, lp);
}

LRESULT LyricsWindow::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    int x, y;
    switch (msg) {
    case WM_CREATE:
        return 0;

    case WM_NCHITTEST:
        // When locked, mouse clicks pass through the window (HTTRANSPARENT)
        // so they reach whatever is underneath; when unlocked the whole
        // window is a client area so dragging and the context menu work.
        return m_locked ? HTTRANSPARENT : HTCLIENT;

    case WM_DESTROY:
        m_hwnd = nullptr;
        PostQuitMessage(0);
        return 0;

    case WM_LBUTTONDOWN:
        x = GET_X_LPARAM(lp);
        y = GET_Y_LPARAM(lp);
        if (m_locked) return 0;   // position locked (clicks pass through)
        {
            POINT pt;
            GetCursorPos(&pt);
            RECT r;
            GetWindowRect(m_hwnd, &r);
            // Remember where inside the window the grab happened so dragging
            // doesn't jump the window's center onto the cursor.
            m_drag_offset.x = pt.x - r.left;
            m_drag_offset.y = pt.y - r.top;
        }
        m_dragging = true;
        SetCapture(m_hwnd);
        Render();   // redraw with the captured drag state
        return 0;

    case WM_LBUTTONUP:
        m_dragging = false;
        ReleaseCapture();
        Render();   // redraw after releasing capture
        return 0;

    case WM_SETCURSOR:
        SetCursor(LoadCursor(nullptr, m_locked ? IDC_ARROW : IDC_SIZEALL));
        return TRUE;

    case WM_MOUSEMOVE:
        if (m_dragging) {
            POINT pt;
            GetCursorPos(&pt);
            ::SetWindowPos(m_hwnd, nullptr,
                           pt.x - m_drag_offset.x, pt.y - m_drag_offset.y,
                           0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;

    case WM_RBUTTONUP:
        ShowContextMenu(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;

    case WM_TIMER:
        if (wp == kAnimTimerId) {
            OnAnimTick();
            return 0;
        }
        if (wp == kHoverTimerId && m_locked) {
            POINT pt;
            GetCursorPos(&pt);
            RECT wr;
            GetWindowRect(m_hwnd, &wr);
            bool inside = PtInRect(&wr, pt);
            if (m_unlock_btn && IsWindowVisible(m_unlock_btn)) {
                RECT br;
                GetWindowRect(m_unlock_btn, &br);
                inside = inside || PtInRect(&br, pt);
            }
            ULONGLONG now = GetTickCount64();
            if (inside) {
                m_hover_leave = 0;
                if (!m_hover_active) {
                    m_hover_start = now;
                    m_hover_active = true;
                } else if (!m_btn_visible &&
                           now - m_hover_start >= (ULONGLONG)kHoverShowMs) {
                    ShowUnlockButton();
                }
            } else {
                // Mouse left: hide the button only after the same 1 s grace
                // period, so brief trips off the overlay don't
                // dismiss it.
                if (m_hover_leave == 0) {
                    m_hover_leave = now;
                    m_hover_active = false;
                } else if (now - m_hover_leave >= (ULONGLONG)kHoverShowMs) {
                    HideUnlockButton();
                    m_hover_leave = 0;
                }
            }
            return 0;
        }
        return DefWindowProc(m_hwnd, msg, wp, lp);

    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) Hide();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    default:
        return DefWindowProc(m_hwnd, msg, wp, lp);
    }
}
