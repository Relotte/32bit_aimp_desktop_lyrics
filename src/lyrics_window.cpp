#include "lyrics_window.h"

#include <algorithm>
#include <cmath>
#include <windowsx.h>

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

    return InitD2D();
}

void LyricsWindow::Show() {
    if (!m_hwnd) return;
    m_visible = true;
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    Render();
    if (OnVisibilityChanged) OnVisibilityChanged();
}

void LyricsWindow::Hide() {
    if (!m_hwnd) return;
    m_visible = false;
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
    DiscardD2D();
}

// ---------------------------------------------------------------------------
// Data
// ---------------------------------------------------------------------------

void LyricsWindow::SetLyrics(const LyricData& data) {
    RenderLock lock(m_render_cs);
    m_lyrics       = data;
    m_current_line = -1;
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

void LyricsWindow::SetPosition(int current_ms) {
    RenderLock lock(m_render_cs);
    int effective = current_ms + m_lyrics.offset_ms;
    int line = FindLineIndex(m_lyrics, effective);

    // Resync the pan clock on every AIMP position update (this also covers
    // pause/resume and seeks) and remember the wall time for pause detection.
    ULONGLONG now = GetTickCount64();
    m_anim_base_ms   = current_ms;
    m_anim_base_tick = now;
    m_last_pos_tick  = now;
    m_anim_ms        = current_ms;

    if (line != m_current_line) {
        m_current_line = line;
        UpdatePanState();
        if (m_visible) Render();
    }
    m_current_ms = current_ms;
    // Lines wider than the window pan with the timeline: run the local 60 fps
    // timer while a pan is active (restarted on resume), and keep re-rendering
    // on the ~10 fps position updates so the clock resyncs to AIMP.
    if (m_pan_active) StartAnimTimer(); else StopAnimTimer();
    if (m_pan_active && m_visible) Render();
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

// Advances the pan clock at wall-clock rate between AIMP's ~10 fps position
// updates, giving ~60 fps scrolling. If no fresh position arrives for a
// while, playback is paused/stopped, so the animation freezes instead of
// running off on its own clock.
void LyricsWindow::OnAnimTick() {
    RenderLock lock(m_render_cs);
    if (!m_hwnd || !m_visible || !m_pan_active) {
        StopAnimTimer();
        return;
    }
    if (GetTickCount64() - m_last_pos_tick > 250) {
        StopAnimTimer();
        return;
    }
    m_anim_ms = m_anim_base_ms + (int)(GetTickCount64() - m_anim_base_tick);
    Render();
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
    if (need_fonts && m_dw_factory) CreateFonts();
    RebuildGradientBrushes();
    if (m_visible) Render();
}

// ---------------------------------------------------------------------------
// Position
// ---------------------------------------------------------------------------

void LyricsWindow::MoveTo(int x, int y) {
    if (m_hwnd)
        ::SetWindowPos(m_hwnd, nullptr, x, y, 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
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
    if (!m_dc_target) return;
    auto make = [&](ID2D1LinearGradientBrush** out, D2D1_COLOR_F top,
                    D2D1_COLOR_F bottom) {
        if (*out) { (*out)->Release(); *out = nullptr; }
        ID2D1GradientStopCollection* stops = nullptr;
        D2D1_GRADIENT_STOP ss[2] = {
            {0.0f, top},
            {1.0f, bottom},
        };
        if (FAILED(m_dc_target->CreateGradientStopCollection(ss, 2, &stops)))
            return;
        m_dc_target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(
                D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(0.0f, 1.0f)),
            stops, out);
        stops->Release();
    };
    make(&m_grad_cur,  m_theme.text_current, m_theme.text_current_end);
    make(&m_grad_next, m_theme.text_next,    m_theme.text_next_end);
}

bool LyricsWindow::InitD2D() {
    // Multi-threaded factory: rendering is serialized by m_render_cs but can
    // be entered from AIMP's callback thread and the animation timer thread.
    HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &m_d2d_factory);
    if (FAILED(hr)) return false;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                              __uuidof(IDWriteFactory),
                              reinterpret_cast<IUnknown**>(&m_dw_factory));
    if (FAILED(hr)) return false;

    CreateFonts();
    if (!m_fmt_current || !m_fmt_normal || !m_fmt_btn) return false;

    return ResizeBuffer(m_width, m_height);
}

void LyricsWindow::DiscardD2D() {
    RenderLock lock(m_render_cs);
    if (m_brush)       { m_brush->Release();       m_brush       = nullptr; }
    if (m_fill_brush)  { m_fill_brush->Release();  m_fill_brush  = nullptr; }
    if (m_grad_cur)    { m_grad_cur->Release();    m_grad_cur    = nullptr; }
    if (m_grad_next)   { m_grad_next->Release();   m_grad_next   = nullptr; }
    if (m_fmt_btn)     { m_fmt_btn->Release();     m_fmt_btn     = nullptr; }
    if (m_fmt_current) { m_fmt_current->Release(); m_fmt_current = nullptr; }
    if (m_fmt_normal)  { m_fmt_normal->Release();  m_fmt_normal  = nullptr; }
    if (m_dc_target)   { m_dc_target->Release();   m_dc_target   = nullptr; }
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

    if (!m_brush) {
        hr = m_dc_target->CreateSolidColorBrush(D2D1::ColorF(1,1,1,1), &m_brush);
        if (FAILED(hr)) return false;
    }
    if (!m_fill_brush) {
        hr = m_dc_target->CreateSolidColorBrush(D2D1::ColorF(1,1,1,1), &m_fill_brush);
        if (FAILED(hr)) return false;
    }

    RebuildGradientBrushes();
    return true;
}

// ---------------------------------------------------------------------------
// Render - karaoke style: 1 or 2 lines, no scrolling
// ---------------------------------------------------------------------------

void LyricsWindow::Render() {
    RenderLock lock(m_render_cs);
    if (!m_dc_target || !m_hwnd) return;

    RECT cr, wr;
    GetClientRect(m_hwnd, &cr);
    GetWindowRect(m_hwnd, &wr);
    int w = cr.right - cr.left;
    int h = cr.bottom - cr.top;
    if (w <= 0 || h <= 0) return;
    if (w != m_buffer_size.cx || h != m_buffer_size.cy)
        ResizeBuffer(w, h);
    m_pan_active = (m_pan_w_cur > (float)w) || (m_pan_w_norm > (float)w);

    m_dc_target->BeginDraw();
    m_dc_target->Clear(D2D1::ColorF(0, 0, 0, 0));

    // Near-invisible fill so layered window catches mouse across entire area
    m_brush->SetColor(D2D1::ColorF(0, 0, 0, 0.005f));
    m_dc_target->FillRectangle(D2D1::RectF(0, 0, (float)w, (float)h), m_brush);

    // Semi-transparent black background while dragging
    if (m_dragging) {
        m_brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f));
        m_dc_target->FillRectangle(D2D1::RectF(0, 0, (float)w, (float)h), m_brush);
    }

    // ---- Lyrics ----
    // Outline + fill pass shared by the placeholder and lyric lines.
    // The fill brush is either the solid color brush or a per-line gradient.
    auto draw_outlined = [&](const std::wstring& text, IDWriteTextFormat* fmt,
                             const D2D1_RECT_F& rc, ID2D1Brush* fill,
                             bool current) {
        float ox = Scaled(1);
        m_brush->SetColor(current ? m_theme.outline : m_theme.outline_next);
        for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy) {
                if (dx == 0 && dy == 0) continue;
                D2D1_RECT_F rc2 = {rc.left + dx * ox, rc.top + dy * ox,
                                   rc.right + dx * ox, rc.bottom + dy * ox};
                m_dc_target->DrawText(text.c_str(), (UINT32)text.size(), fmt, rc2, m_brush);
            }
        m_dc_target->DrawText(text.c_str(), (UINT32)text.size(), fmt, rc, fill);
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

    // Before the first lyric line (long intro) show the same placeholder as
    // when there are no lyrics (artist - title / "No lyrics").
    if (m_lyrics.lines.empty() || m_current_line < 0) {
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
        draw_outlined(info, m_fmt_current, rc, fill_brush(true, rc), true);
    } else {
        int total = (int)m_lyrics.lines.size();
        int cur   = (std::max)(0, (std::min)(total - 1, m_current_line));

        // Horizontal pan for lines wider than the window: the text moves from
        // left-aligned to right-aligned across the line's display duration.
        auto pan_offset = [&](float text_w) -> float {
            const float d = text_w - (float)w;
            if (d <= 0.0f) return 0.0f;
            // Lines whose display gap exceeds 3 s hold still for 0.5 s at
            // both ends, then scroll across the remaining time.
            float dur  = m_pan_duration;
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
            const float ox_cur = pan_offset(m_pan_w_cur);
            rc.left += ox_cur;
            rc.right += ox_cur;
            draw_outlined(line.text, m_fmt_current, rc, fill_brush(true, rc), true);
            y += lh_cur;

            if (!line.translation.empty()) {
                D2D1_RECT_F trc = { 0.0f, y, (float)w, y + lh_norm };
                const float ox_norm = pan_offset(m_pan_w_norm);
                trc.left += ox_norm;
                trc.right += ox_norm;
                draw_outlined(line.translation, m_fmt_normal, trc, fill_brush(false, trc), false);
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
                    const float ox = pan_offset(m_pan_w_cur);
                    rc.left += ox;
                    rc.right += ox;
                }
                draw_outlined(m_lyrics.lines[idx].text, fmt, rc, fill_brush(is_current, rc), is_current);
                y += line_h;
            }
        }
    }

    m_dc_target->EndDraw();

    // Present
    BLENDFUNCTION blend = {};
    blend.BlendOp             = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat         = AC_SRC_ALPHA;

    HDC screen_dc = GetDC(nullptr);
    POINT pt_src  = {0, 0};
    POINT pt_dst  = {wr.left, wr.top};
    SIZE  sz      = {w, h};

    UpdateLayeredWindow(m_hwnd, screen_dc, &pt_dst, &sz,
                        m_buffer_dc, &pt_src, 0, &blend, ULW_ALPHA);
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
    m_locked                  = read_int(raw, "locked", 0) != 0;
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

    case WM_DESTROY:
        m_hwnd = nullptr;
        PostQuitMessage(0);
        return 0;

    case WM_LBUTTONDOWN:
        x = GET_X_LPARAM(lp);
        y = GET_Y_LPARAM(lp);
        if (m_locked) return 0;   // position locked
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
        Render();   // show drag background
        return 0;

    case WM_LBUTTONUP:
        m_dragging = false;
        ReleaseCapture();
        Render();   // hide drag background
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
