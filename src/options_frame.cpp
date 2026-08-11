#include "options_frame.h"
#include "plugin.h"
#include <algorithm>
#include <commdlg.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

// Preset color schemes, sourced from the Corel TecColors .fill presets.
// Per fill, the stop with the higher HSV value (brightness) is color1; the
// Mango Yellow pair is intentionally kept in its original gradient order.
const LyricColorPreset kLyricColorPresets[] = {
    { L"Ringo Red",       {1.0f, 0.5882f, 0.5647f, 1.0f}, {0.9059f, 0.2275f, 0.2314f, 1.0f} },
    { L"Meow-dad Orange", {1.0f, 0.7882f, 0.5098f, 1.0f}, {0.9216f, 0.5137f, 0.1569f, 1.0f} },
    { L"Mango Yellow",    {0.9804f, 0.9412f, 0.8431f, 1.0f}, {1.0f, 0.8000f, 0.0000f, 1.0f} },
    { L"Vanilla Green",   {0.8902f, 1.0000f, 0.5451f, 1.0f}, {0.2157f, 0.7686f, 0.0314f, 1.0f} },
    { L"DeepSeek Blue",   {0.4196f, 0.6314f, 0.7843f, 1.0f}, {0.3059f, 0.3922f, 0.6667f, 1.0f} },
    { L"ZTMY Purple",     {0.8588f, 0.5451f, 0.8784f, 1.0f}, {0.3569f, 0.2745f, 0.6549f, 1.0f} },
};
const int kLyricPresetCount = 6;

// ---- IUnknown --------------------------------------------------------------

OptionsFrame::OptionsFrame(IAIMPCore* core, AimpLyricPlugin* plugin, LyricsWindow* lyrics)
    : m_core(core), m_plugin(plugin), m_lyrics(lyrics) {
    m_core->AddRef();
    // Query MUI here so GetName()/Tr() work even before CreateFrame.
    m_core->QueryInterface(IID_IAIMPServiceMUI, (void**)&m_mui);
}

OptionsFrame::~OptionsFrame() {
    auto rel = [](IUnknown** p) { if (*p) { (*p)->Release(); *p = nullptr; } };
    rel((IUnknown**)&m_font_sz); rel((IUnknown**)&m_lines);
    rel((IUnknown**)&m_opacity); rel((IUnknown**)&m_pin); rel((IUnknown**)&m_lock);
    rel((IUnknown**)&m_show_trans); rel((IUnknown**)&m_line_fade);
    rel((IUnknown**)&m_grad);
    rel((IUnknown**)&m_show_background); rel((IUnknown**)&m_btn_background);
    rel((IUnknown**)&m_background_opacity);
    rel((IUnknown**)&m_btn_cur); rel((IUnknown**)&m_btn_next); rel((IUnknown**)&m_btn_out);
    rel((IUnknown**)&m_btn_cur_end); rel((IUnknown**)&m_btn_next_end);
    rel((IUnknown**)&m_btn_next_out);
    rel((IUnknown**)&m_btn_font);
    rel((IUnknown**)&m_lbl_size); rel((IUnknown**)&m_row_size);
    rel((IUnknown**)&m_lbl_lines); rel((IUnknown**)&m_row_lines);
    rel((IUnknown**)&m_lbl_opacity); rel((IUnknown**)&m_lbl_opacity_val); rel((IUnknown**)&m_row_opacity);
    rel((IUnknown**)&m_opacity_next);
    rel((IUnknown**)&m_lbl_opacity_next); rel((IUnknown**)&m_lbl_opacity_next_val); rel((IUnknown**)&m_row_opacity_next);
    rel((IUnknown**)&m_row_colors); rel((IUnknown**)&m_row_colors_end);
    rel((IUnknown**)&m_row_grad);
    rel((IUnknown**)&m_row_checks);
    rel((IUnknown**)&m_row_window_checks);
    rel((IUnknown**)&m_row_background); rel((IUnknown**)&m_row_background_opacity);
    rel((IUnknown**)&m_lbl_background_opacity);
    rel((IUnknown**)&m_lbl_background_opacity_val);
    rel((IUnknown**)&m_row_scheme); rel((IUnknown**)&m_combo_scheme);
    rel((IUnknown**)&m_sw_cur); rel((IUnknown**)&m_sw_next); rel((IUnknown**)&m_sw_out);
    rel((IUnknown**)&m_sw_cur_end); rel((IUnknown**)&m_sw_next_end);
    rel((IUnknown**)&m_sw_next_out);
    rel((IUnknown**)&m_sw_background);
    rel((IUnknown**)&m_gb_font); rel((IUnknown**)&m_gb_disp);
    rel((IUnknown**)&m_gb_color);
    rel((IUnknown**)&m_gb_window);
    rel((IUnknown**)&m_gb_window_behavior);
    rel((IUnknown**)&m_gb_about);
    rel((IUnknown**)&m_lbl_about);
    rel((IUnknown**)&m_row_footer);
    rel((IUnknown**)&m_lbl_src); rel((IUnknown**)&m_lbl_issue);
    rel((IUnknown**)&m_tab_window); rel((IUnknown**)&m_tab_styles);
    rel((IUnknown**)&m_tab_about); rel((IUnknown**)&m_page_control);
    if (m_form) { static_cast<IUnknown*>(m_form)->Release(); m_form = nullptr; }
    rel((IUnknown**)&m_ui_svc);
    rel((IUnknown**)&m_mui);
    rel((IUnknown**)&m_opt_svc);
    m_core->Release();
}

HRESULT OptionsFrame::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IAIMPOptionsDialogFrame)
        { *ppv = static_cast<IAIMPOptionsDialogFrame*>(this); AddRef(); return S_OK; }
    *ppv = nullptr; return E_NOINTERFACE;
}
ULONG OptionsFrame::AddRef()  { return InterlockedIncrement(&m_ref); }
ULONG OptionsFrame::Release() {
    LONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r;
}

// ---- helpers ---------------------------------------------------------------

IAIMPString* OptionsFrame::S(const wchar_t* s) {
    IAIMPString* str = nullptr;
    m_core->CreateObject(IID_IAIMPString, (void**)&str);
    if (str) str->SetData((TChar*)s, (int)wcslen(s));
    return str;
}

static void top_ctl(IUnknown* c, int w, int h, int marginTop = 0) {
    TAIMPUIControlPlacement pl = {};
    pl.Alignment = ualTop;
    pl.AlignmentMargins.top = marginTop;
    pl.Bounds.right = w; pl.Bounds.bottom = h;
    ((IAIMPUIControl*)c)->SetPlacement(pl);
}
// A control inside a row panel: ualLeft stacks it right of its neighbours,
// AlignmentMargins provide the spacing (no absolute coordinates). Symmetric
// top/bottom margins can center controls of different heights in one row.
static void left_ctl(IUnknown* c, int w, int h, int marginLeft = 0,
                     int marginTop = 0, int marginBottom = 0) {
    TAIMPUIControlPlacement pl = {};
    pl.Alignment = ualLeft;
    pl.AlignmentMargins.left = marginLeft;
    pl.AlignmentMargins.top = marginTop;
    pl.AlignmentMargins.bottom = marginBottom;
    pl.Bounds.right = w; pl.Bounds.bottom = h;
    ((IAIMPUIControl*)c)->SetPlacement(pl);
}
// Right-aligned inside a row panel (e.g. the size spin, the percentage label).
static void right_ctl(IUnknown* c, int w, int h, int marginRight = 0,
                      int marginTop = 0, int marginBottom = 0) {
    TAIMPUIControlPlacement pl = {};
    pl.Alignment = ualRight;
    pl.AlignmentMargins.right = marginRight;
    pl.AlignmentMargins.top = marginTop;
    pl.AlignmentMargins.bottom = marginBottom;
    pl.Bounds.right = w; pl.Bounds.bottom = h;
    ((IAIMPUIControl*)c)->SetPlacement(pl);
}
// Fills all free horizontal space (Qt "Horizontal Expanding") - the slider
// grows with the row width instead of having a fixed short width.
static void fill_ctl(IUnknown* c, int marginLeft = 0, int marginRight = 0, int marginTop = 0) {
    TAIMPUIControlPlacement pl = {};
    pl.Alignment = ualClient;
    pl.AlignmentMargins.left = marginLeft;
    pl.AlignmentMargins.right = marginRight;
    pl.AlignmentMargins.top = marginTop;
    ((IAIMPUIControl*)c)->SetPlacement(pl);
}

// Reads a translated string from the merged localization.
std::wstring OptionsFrame::Tr(const wchar_t* key, const wchar_t* fallback) {
    if (!m_mui) return fallback;
    std::wstring path = L"aimp.desktop.lyric\\";
    path += key;
    IAIMPString* p = S(path.c_str());
    IAIMPString* v = nullptr;
    std::wstring out;
    if (p && SUCCEEDED(m_mui->GetValue(p, &v)) && v) {
        out.assign(v->GetData(), v->GetLength());
        v->Release();
    }
    if (p) p->Release();
    return out.empty() ? std::wstring(fallback) : out;
}

// ---- color & font dialogs (store into pending values, applied on Save) ----

static bool pick_color_dlg(HWND owner, D2D1_COLOR_F& c) {
    CHOOSECOLORW cc = {}; static COLORREF cust[16];
    cc.lStructSize=sizeof(cc); cc.lpCustColors=cust; cc.Flags=CC_RGBINIT|CC_FULLOPEN;
    cc.hwndOwner = owner;
    cc.rgbResult = RGB((int)(c.r*255),(int)(c.g*255),(int)(c.b*255));
    if (ChooseColorW(&cc)) {
        c.r=GetRValue(cc.rgbResult)/255.0f; c.g=GetGValue(cc.rgbResult)/255.0f;
        c.b=GetBValue(cc.rgbResult)/255.0f;
        return true;
    }
    return false;
}

// Opens the system font dialog prefilled with the NORMAL size (the same
// value the size spin shows). Theme sizes are logical DIPs rendered at
// size*dpi/96, so the pixel height for the dialog is MulDiv(size, dpi, 96)
// and the round trip back is |lfHeight|*96/dpi. This keeps the dialog and
// the size spin in sync on any DPI (no 28 -> 34 jump).
static bool pick_font_dlg(HWND owner, std::wstring& name,
                          DWRITE_FONT_WEIGHT& weight, float& size_norm) {
    LOGFONTW lf = {};
    wcscpy_s(lf.lfFaceName, name.c_str());
    lf.lfWeight = (LONG)weight;
    HDC sc = GetDC(nullptr); int dpi = GetDeviceCaps(sc, LOGPIXELSY); ReleaseDC(nullptr, sc);
    lf.lfHeight = -MulDiv((int)(size_norm + 0.5f), dpi, 96);
    CHOOSEFONTW cf = {};
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner   = owner;
    cf.lpLogFont   = &lf;
    cf.Flags       = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT;
    if (ChooseFontW(&cf)) {
        name    = lf.lfFaceName;
        weight  = (DWRITE_FONT_WEIGHT)lf.lfWeight;
        float px = (float)std::abs(lf.lfHeight);
        size_norm = px * 96.0f / dpi;
        return true;
    }
    return false;
}

// Builds a small solid-color image usable as a color-swatch icon.
IAIMPImage2* OptionsFrame::MakeColorImage(IAIMPCore* core, D2D1_COLOR_F c, int w, int h) {
    if (!core || w <= 0 || h <= 0) return nullptr;
    IAIMPImage2* img = nullptr;
    if (FAILED(core->CreateObject(IID_IAIMPImage2, (void**)&img))) return nullptr;
    std::vector<RGBQUAD> bits((size_t)w * h);
    BYTE r = (BYTE)((int)(c.r * 255.0f) & 0xFF);
    BYTE g = (BYTE)((int)(c.g * 255.0f) & 0xFF);
    BYTE b = (BYTE)((int)(c.b * 255.0f) & 0xFF);
    for (auto& q : bits) {
        q.rgbRed = r; q.rgbGreen = g; q.rgbBlue = b; q.rgbReserved = 0xFF;
    }
    if (FAILED(img->LoadFromBits(bits.data(), w, h))) {
        img->Release();
        return nullptr;
    }
    return img;
}

void OptionsFrame::SetSwatch(IAIMPUIControl* ctl, D2D1_COLOR_F c) {
    if (!ctl) return;
    IAIMPImage2* img = MakeColorImage(m_core, c, 22, 18);
    if (!img) return;
    ctl->SetValueAsObject(AIMPUI_IMAGE_PROPID_IMAGE, img);
    img->Release();   // the control keeps its own reference
}

void OptionsFrame::RefreshColorSwatches() {
    SetSwatch(m_sw_cur,  m_color_cur);
    SetSwatch(m_sw_next, m_color_next);
    SetSwatch(m_sw_cur_end,  m_color_cur_end);
    SetSwatch(m_sw_next_end, m_color_next_end);
    SetSwatch(m_sw_out,  m_color_out);
    SetSwatch(m_sw_next_out, m_color_next_out);
    SetSwatch(m_sw_background, m_color_background);
}

void OptionsFrame::UpdateOpacityLabel() {
    if (!m_lbl_opacity_val || !m_opacity) return;
    int v = 0;
    if (SUCCEEDED(m_opacity->GetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, &v))) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%d%%", v);
        m_lbl_opacity_val->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT, S(buf));
    }
}

void OptionsFrame::UpdateOpacityNextLabel() {
    if (!m_lbl_opacity_next_val || !m_opacity_next) return;
    int v = 0;
    if (SUCCEEDED(m_opacity_next->GetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, &v))) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%d%%", v);
        m_lbl_opacity_next_val->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT, S(buf));
    }
}

void OptionsFrame::UpdateBackgroundOpacityLabel() {
    if (!m_lbl_background_opacity_val || !m_background_opacity) return;
    int v = 0;
    if (SUCCEEDED(m_background_opacity->GetValueAsInt32(
            AIMPUI_SLIDER_PROPID_VALUE, &v))) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%d%%", v);
        m_lbl_background_opacity_val->SetValueAsObject(
            AIMPUI_LABEL_PROPID_TEXT, S(buf));
    }
}

// ---- notify AIMP that the page is modified --------------------------------

void OptionsFrame::NotifyChanged() {
    if (m_opt_svc) m_opt_svc->FrameModified(this);
}

// ---- apply -----------------------------------------------------------------

// Copies the controls' current values into the theme and persists.
// Called only from the SAVE notification (Apply / OK buttons).
void OptionsFrame::Apply() {
    if (!m_lyrics) return;
    LyricTheme t = m_lyrics->GetTheme();   // copy, so SetTheme() can rebuild fonts
    int v = 0;
    // Size always comes from the spin (the font dialog transfers its pick there).
    if (m_font_sz && SUCCEEDED(m_font_sz->GetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, &v)) && v >= 8 && v <= 72) {
        t.font_size_current = (float)v * 1.2f;
        t.font_size_normal  = (float)v;
    }
    // Name/style come from the font dialog pick.
    if (m_pick_font) {
        t.font_name   = m_font_name;
        t.font_weight = m_font_weight;
    }
    if (m_lines && SUCCEEDED(m_lines->GetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, &v)) && v >= 0)
        t.visible_lines = v + 1;
    if (m_pick_cur)  t.text_current = m_color_cur;
    if (m_pick_next) t.text_next    = m_color_next;
    if (m_pick_cur_end)  t.text_current_end = m_color_cur_end;
    if (m_pick_next_end) t.text_next_end    = m_color_next_end;
    if (m_pick_out)  t.outline      = m_color_out;
    if (m_pick_next_out) t.outline_next = m_color_next_out;
    t.color_scheme = m_scheme_index;
    if (m_grad) {
        int v = 0;
        if (SUCCEEDED(m_grad->GetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, &v)))
            t.gradient_enabled = (v != 0);
    }
    if (m_line_fade && SUCCEEDED(m_line_fade->GetValueAsInt32(
            AIMPUI_CHECKBOX_PROPID_STATE, &v)))
        t.line_fade_enabled = (v != 0);
    if (m_show_background && SUCCEEDED(m_show_background->GetValueAsInt32(
            AIMPUI_CHECKBOX_PROPID_STATE, &v)))
        t.background_enabled = (v != 0);
    if (m_pick_background)
        t.background = m_color_background;
    if (m_background_opacity && SUCCEEDED(m_background_opacity->GetValueAsInt32(
            AIMPUI_SLIDER_PROPID_VALUE, &v)))
        t.background.a = v / 100.0f;
    // Opacity is applied LAST so a picked color never freezes the alpha
    // (the outline's alpha follows the slider just like the text does).
    if (m_opacity && SUCCEEDED(m_opacity->GetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, &v))) {
        float a = v / 100.0f;
        t.text_current.a = a;
        t.text_current_end.a = a;
        t.outline.a      = a * 0.75f;
    }
    if (m_opacity_next && SUCCEEDED(m_opacity_next->GetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, &v))) {
        t.text_next.a = v / 100.0f;
        t.text_next_end.a = t.text_next.a;
        t.outline_next.a = t.text_next.a * 0.75f;
    }
    m_lyrics->SetTheme(t);
    ApplyPinnedLocked();
    if (m_show_trans) {
        int v = 0;
        if (SUCCEEDED(m_show_trans->GetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, &v)))
            m_lyrics->SetShowTranslation(v != 0, true);
    }
    if (m_lyrics->OnSettingsChanged)
        m_lyrics->OnSettingsChanged();
}

void OptionsFrame::ApplyPinnedLocked() {
    if (!m_lyrics) return;
    int v = 0;
    if (m_pin && SUCCEEDED(m_pin->GetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, &v)))
        m_lyrics->SetPinned(v != 0);
    if (m_lock && SUCCEEDED(m_lock->GetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, &v)))
        m_lyrics->SetLocked(v != 0);
}

// ---- control (re)initialization -------------------------------------------

// Reads the current (config-loaded) theme back into the controls.
void OptionsFrame::InitControls() {
    if (!m_lyrics) return;
    const LyricTheme& t = m_lyrics->GetTheme();
    if (m_font_sz) m_font_sz->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, (int)t.font_size_normal);
    if (m_lines) m_lines->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, (std::max)(0, t.visible_lines - 1));
    if (m_opacity) m_opacity->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, (int)(t.text_current.a * 100));
    UpdateOpacityLabel();
    if (m_opacity_next) m_opacity_next->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, (int)(t.text_next.a * 100));
    UpdateOpacityNextLabel();
    if (m_pin) m_pin->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE,
        m_lyrics->IsPinned() ? AIMPUI_CHECKSTATE_CHECKED : AIMPUI_CHECKSTATE_UNCHECKED);
    if (m_lock) m_lock->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE,
        m_lyrics->IsLocked() ? AIMPUI_CHECKSTATE_CHECKED : AIMPUI_CHECKSTATE_UNCHECKED);
    if (m_show_trans) m_show_trans->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE,
        m_lyrics->IsShowTranslation() ? AIMPUI_CHECKSTATE_CHECKED : AIMPUI_CHECKSTATE_UNCHECKED);
    if (m_line_fade) m_line_fade->SetValueAsInt32(
        AIMPUI_CHECKBOX_PROPID_STATE,
        t.line_fade_enabled ? AIMPUI_CHECKSTATE_CHECKED
                            : AIMPUI_CHECKSTATE_UNCHECKED);
    if (m_grad) m_grad->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE,
        t.gradient_enabled ? AIMPUI_CHECKSTATE_CHECKED : AIMPUI_CHECKSTATE_UNCHECKED);
    if (m_show_background) m_show_background->SetValueAsInt32(
        AIMPUI_CHECKBOX_PROPID_STATE,
        t.background_enabled ? AIMPUI_CHECKSTATE_CHECKED : AIMPUI_CHECKSTATE_UNCHECKED);
    if (m_background_opacity) m_background_opacity->SetValueAsInt32(
        AIMPUI_SLIDER_PROPID_VALUE, (int)(t.background.a * 100));
    UpdateBackgroundOpacityLabel();

    // Reset pending picks so a reopened dialog never re-applies old choices.
    m_pick_cur = m_pick_next = m_pick_cur_end = m_pick_next_end =
        m_pick_out = m_pick_next_out = m_pick_font = m_pick_background = false;
    m_color_cur  = t.text_current;
    m_color_next = t.text_next;
    m_color_cur_end  = t.text_current_end;
    m_color_next_end = t.text_next_end;
    m_color_out  = t.outline;
    m_color_next_out = t.outline_next;
    m_color_background = t.background;
    m_font_name  = t.font_name;
    m_font_weight = t.font_weight;
    // Restore the color scheme combo; set the index first so the change
    // event (if any) recognizes it as a programmatic re-set.
    m_scheme_index = (std::max)(0, (std::min)(kLyricCustomIndex, t.color_scheme));
    if (m_combo_scheme)
        m_combo_scheme->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, m_scheme_index);
    UpdateFontCaption();
    RefreshColorSwatches();
}

// Preset scheme picked in the combo: both lines use the same gradient.
void OptionsFrame::OnSchemeChanged() {
    if (!m_combo_scheme) return;
    int sel = 0;
    if (FAILED(m_combo_scheme->GetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, &sel))) return;
    // The combo can report -1 while it is being rebuilt (Clear/Add); never
    // index the preset array with an invalid selection.
    if (sel < 0 || sel > kLyricCustomIndex) return;
    if (sel == m_scheme_index) return;   // programmatic re-set (InitControls/Reset)
    m_scheme_index = sel;
    if (sel < kLyricPresetCount) {
        const LyricColorPreset& p = kLyricColorPresets[sel];
        m_color_cur  = p.color1;
        m_color_next = p.color1;
        m_color_cur_end  = p.color2;
        m_color_next_end = p.color2;
        m_pick_cur = m_pick_next = m_pick_cur_end = m_pick_next_end = true;
        RefreshColorSwatches();
    } else {
        // "Custom": restore the user's backed-up palette. Selecting a preset
        // overwrites the active colors; this backup brings them back.
        const LyricTheme& t = m_lyrics->GetTheme();
        m_color_cur  = t.custom_text_current;
        m_color_next = t.custom_text_next;
        m_color_cur_end  = t.custom_text_current_end;
        m_color_next_end = t.custom_text_next_end;
        m_pick_cur = m_pick_next = m_pick_cur_end = m_pick_next_end = true;
        RefreshColorSwatches();
    }
    NotifyChanged();
}

// A manual color pick deviates from the preset -> switch to "Custom" so the
// user's palette is saved as a custom scheme.
void OptionsFrame::MarkCustomScheme() {
    m_scheme_index = kLyricCustomIndex;
    if (m_combo_scheme)
        m_combo_scheme->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, kLyricCustomIndex);
}

// (Re)populates the scheme combo with localized preset names, preserving the
// current selection. Used at creation and on language change.
void OptionsFrame::RebuildSchemeItems() {
    if (!m_combo_scheme) return;
    auto* cb = (IAIMPUIBaseComboBox*)m_combo_scheme;
    int idx = 0;
    m_combo_scheme->GetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, &idx);
    cb->Clear();
    for (int i = 0; i < kLyricPresetCount; ++i) {
        wchar_t key[24];
        swprintf(key, 24, L"ColorScheme%d", i);
        IAIMPString* s = S(Tr(key, kLyricColorPresets[i].name).c_str());
        cb->Add(s, 0);
        s->Release();
    }
    IAIMPString* custom = S(Tr(L"ColorSchemeCustom", L"Custom").c_str());
    cb->Add(custom, 0);
    custom->Release();
    if (idx < 0 || idx > kLyricCustomIndex) idx = m_scheme_index;
    cb->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, idx);
}

// Applies translated captions to every control.
void OptionsFrame::ApplyLocalization() {
    auto set_caption = [&](IAIMPUIWinControl* ctl, int prop,
                           const wchar_t* key, const wchar_t* fb) {
        if (ctl) ctl->SetValueAsObject(prop, S(Tr(key, fb).c_str()));
    };
    set_caption(m_tab_window, AIMPUI_TABSHEET_PROPID_CAPTION,
                L"TabWindow", L"Window");
    set_caption(m_tab_styles, AIMPUI_TABSHEET_PROPID_CAPTION,
                L"TabStyles", L"Styles");
    set_caption(m_tab_about, AIMPUI_TABSHEET_PROPID_CAPTION,
                L"TabAbout", L"About");
    set_caption(m_gb_font,  AIMPUI_GROUPBOX_PROPID_CAPTION, L"GroupFont",    L"Font");
    set_caption(m_gb_disp,  AIMPUI_GROUPBOX_PROPID_CAPTION, L"GroupDisplay", L"Display");
    set_caption(m_gb_color, AIMPUI_GROUPBOX_PROPID_CAPTION,
                L"GroupLyricColors", L"Lyric Colors");
    set_caption(m_gb_window, AIMPUI_GROUPBOX_PROPID_CAPTION,
                L"GroupBackground", L"Background");
    set_caption(m_gb_window_behavior, AIMPUI_GROUPBOX_PROPID_CAPTION,
                L"GroupWindowBehavior", L"Window Behavior");
    set_caption(m_gb_about, AIMPUI_GROUPBOX_PROPID_CAPTION,
                L"GroupInstructions", L"Instructions");
    if (m_lbl_size) m_lbl_size->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
        S(Tr(L"SizeLabel", L"Size").c_str()));
    if (m_lbl_lines) m_lbl_lines->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
        S(Tr(L"LinesLabel", L"Lines").c_str()));
    if (m_lbl_opacity) m_lbl_opacity->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
        S(Tr(L"OpacityLabel", L"Opacity").c_str()));
    if (m_lbl_opacity_next) m_lbl_opacity_next->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
        S(Tr(L"OpacityNextLabel", L"Second Line Opacity").c_str()));
    set_caption(m_pin,      AIMPUI_CHECKBOX_PROPID_CAPTION, L"AlwaysOnTop",  L"Always on Top");
    set_caption(m_lock,     AIMPUI_CHECKBOX_PROPID_CAPTION, L"LockPosition", L"Lock Position");
    set_caption(m_show_trans, AIMPUI_CHECKBOX_PROPID_CAPTION, L"ShowTranslation", L"Show Translation");
    set_caption(m_line_fade, AIMPUI_CHECKBOX_PROPID_CAPTION,
                L"SmoothTransition", L"Smooth Line Transition");
    set_caption(m_grad,       AIMPUI_CHECKBOX_PROPID_CAPTION, L"GradientLabel",   L"Gradient");
    set_caption(m_show_background, AIMPUI_CHECKBOX_PROPID_CAPTION,
                L"ShowBackground", L"Show Background");
    set_caption(m_btn_background, AIMPUI_BUTTON_PROPID_CAPTION,
                L"BackgroundColor", L"Background Color");
    if (m_lbl_background_opacity)
        m_lbl_background_opacity->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
            S(Tr(L"BackgroundOpacity", L"Background Opacity").c_str()));
    set_caption(m_btn_cur,  AIMPUI_BUTTON_PROPID_CAPTION,   L"CurrentColor", L"Current 1");
    set_caption(m_btn_cur_end,  AIMPUI_BUTTON_PROPID_CAPTION, L"CurrentColorEnd", L"Current 2");
    set_caption(m_btn_out,  AIMPUI_BUTTON_PROPID_CAPTION,   L"OutlineColor", L"Outline");
    set_caption(m_btn_next, AIMPUI_BUTTON_PROPID_CAPTION,   L"NextColor",    L"Next 1");
    set_caption(m_btn_next_end, AIMPUI_BUTTON_PROPID_CAPTION, L"NextColorEnd", L"Next 2");
    set_caption(m_btn_next_out, AIMPUI_BUTTON_PROPID_CAPTION, L"NextOutlineColor", L"Next Outline");
    if (m_lbl_about) {
        std::wstring about = Tr(
            L"AboutDescription",
            L"AIMP Desktop Lyrics displays synchronized lyrics in a customizable desktop overlay.");
        about += L"\r\n" + Tr(
            L"AboutContextMenu",
            L"Right-click the lyrics window for playback controls and plugin settings.");
        about += L"\r\n" + Tr(
            L"AboutHotkey",
            L"Press Ctrl+D to show or hide desktop lyrics.");
        about += L"\r\n" + Tr(
            L"AboutUnlock",
            L"When locked, hover over the lyrics window and click the unlock button that appears.");
        m_lbl_about->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
                                      S(about.c_str()));
    }
    if (m_lbl_src) m_lbl_src->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
        S(Tr(L"LinkSourceCode", L"Source Code").c_str()));
    if (m_lbl_issue) m_lbl_issue->SetValueAsObject(AIMPUI_LABEL_PROPID_TEXT,
        S(Tr(L"LinkIssue", L"Issue Report").c_str()));

    // Combo box items
    if (m_lines) {
        auto* cb = (IAIMPUIBaseComboBox*)m_lines;
        int idx = 0;
        m_lines->GetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, &idx);
        cb->Clear();
        IAIMPString* l1 = S(Tr(L"Lines1", L"1 Line").c_str()); cb->Add(l1, 0); l1->Release();
        IAIMPString* l2 = S(Tr(L"Lines2", L"2 Lines").c_str()); cb->Add(l2, 0); l2->Release();
        if (idx < 0 || idx > 1) idx = 0;
        cb->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, idx);
    }
    RebuildSchemeItems();
    UpdateFontCaption();
}

// Shows "FontName, Size, Style" on the font button (e.g. "Microsoft YaHei, 32, Regular").
void OptionsFrame::UpdateFontCaption() {
    if (!m_btn_font) return;
    int size = 32;   // fallback if the spin is unavailable
    if (m_font_sz) {
        int v = 0;
        if (SUCCEEDED(m_font_sz->GetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, &v)) && v >= 8 && v <= 72)
            size = v;
    }
    std::wstring style = m_font_weight >= DWRITE_FONT_WEIGHT_BOLD
        ? Tr(L"Bold", L"Bold") : Tr(L"Regular", L"Regular");
    wchar_t buf[160];
    swprintf(buf, 160, L"%s, %d, %s", m_font_name.c_str(), size, style.c_str());
    m_btn_font->SetValueAsObject(AIMPUI_BUTTON_PROPID_CAPTION, S(buf));
}

// ---- IAIMPOptionsDialogFrame ------------------------------------------------

HRESULT OptionsFrame::GetName(IAIMPString** S) {
    std::wstring name = Tr(L"PageName", L"Desktop Lyric");
    *S = this->S(name.c_str());
    return S_OK;
}

HWND OptionsFrame::CreateFrame(HWND parent) {
    if (FAILED(m_core->QueryInterface(IID_IAIMPServiceUI, (void**)&m_ui_svc)) || !m_ui_svc)
        return nullptr;
    m_core->QueryInterface(IID_IAIMPServiceOptionsDialog, (void**)&m_opt_svc);
    // The MUI service reference lives for the whole OptionsFrame lifetime
    // (queried in the ctor, released in the dtor). DestroyFrame() must not
    // release it, or every re-entry of the settings page falls back to the
    // untranslated captions.
    if (!m_mui)
        m_core->QueryInterface(IID_IAIMPServiceMUI, (void**)&m_mui);

    // Create child form
    IAIMPString* fn = S(L"LyricOptions");
    HRESULT hr = m_ui_svc->CreateForm(parent, AIMPUI_SERVICE_CREATEFORM_FLAGS_CHILD,
                                       fn, nullptr, &m_form);
    fn->Release();
    if (FAILED(hr) || !m_form)
        return nullptr;

    // The AIMP options dialog has a fixed content height. Keep each logical
    // settings category on its own native tab so controls never extend below
    // the page at smaller window/DPI combinations.
    IAIMPString* pages_name = S(L"pages");
    hr = m_ui_svc->CreateControl(m_form, m_form, pages_name, nullptr,
                                 IID_IAIMPUIPageControl,
                                 (void**)&m_page_control);
    pages_name->Release();
    if (FAILED(hr) || !m_page_control) {
        DestroyFrame();
        return nullptr;
    }
    fill_ctl(m_page_control);

    auto add_tab = [&](const wchar_t* key, const wchar_t* fallback,
                       IAIMPUITabSheet** page) -> bool {
        IAIMPString* caption = S(Tr(key, fallback).c_str());
        const HRESULT add_hr = m_page_control->Add(caption, page);
        caption->Release();
        return SUCCEEDED(add_hr) && *page;
    };
    if (!add_tab(L"TabWindow", L"Window", &m_tab_window) ||
        !add_tab(L"TabStyles", L"Styles", &m_tab_styles) ||
        !add_tab(L"TabAbout", L"About", &m_tab_about)) {
        DestroyFrame();
        return nullptr;
    }
    m_page_control->SetValueAsObject(AIMPUI_PAGECONTROL_PROPID_ACTIVE,
                                     m_tab_window);

    // Let AIMP handle layout with ualTop and default margins
    auto add_gb = [&](IAIMPUIWinControl* parent_ctl, const wchar_t* key,
                      const wchar_t* fb,
                      IAIMPUIWinControl** out) -> IAIMPUIWinControl* {
        std::wstring caption = Tr(key, fb);
        IAIMPUIWinControl* gb = nullptr;
        m_ui_svc->CreateControl(m_form, parent_ctl, S(caption.c_str()), nullptr,
                                IID_IAIMPUIGroupBox, (void**)&gb);
        if (gb) {
            gb->SetValueAsObject(AIMPUI_GROUPBOX_PROPID_CAPTION, S(caption.c_str()));
            gb->SetValueAsInt32(AIMPUI_GROUPBOX_PROPID_AUTOSIZE, 1);
            TAIMPUIControlPlacement pl = {};
            pl.Alignment = ualTop;
            ((IAIMPUIControl*)gb)->SetPlacement(pl);
            *out = gb;
        }
        return gb;
    };
    // A horizontal row inside a group box: a ualTop panel whose children are
    // aligned ualLeft, so AIMP stacks them side by side using only the
    // AlignmentMargins (no absolute coordinates - layout stays adaptive).
    auto add_row = [&](IAIMPUIWinControl* parent, const wchar_t* name,
                       int height, int marginTop, IAIMPUIWinControl** out,
                       int width = 340) -> IAIMPUIWinControl* {
        IAIMPUIWinControl* row = nullptr;
        m_ui_svc->CreateControl(m_form, parent, S(name), nullptr,
                                IID_IAIMPUIPanel, (void**)&row);
        if (row) {
            row->SetValueAsInt32(AIMPUI_PANEL_PROPID_BORDERS, 0);
            top_ctl(row, width, height, marginTop);
            *out = row;
        }
        return row;
    };
    auto add_label = [&](IAIMPUIWinControl* parent, const wchar_t* name,
                         int w, int h,
                         IAIMPUIWinControl** out) {
        m_ui_svc->CreateControl(m_form, parent, S(name), nullptr,
                                IID_IAIMPUILabel, (void**)out);
        if (*out) {
            left_ctl(*out, w, h, 0, 2);
            // Center the label text vertically so it lines up with the
            // neighbouring control (spin/slider/button).
            (*out)->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTALIGNVERT, AIMPUI_ALIGN_CENTER);
        }
    };

    // ---- Font Group ----
    auto* gb_font = add_gb(m_tab_styles, L"GroupFont", L"Font", &m_gb_font);
    if (gb_font) {
        // One button showing "FontName, Size, Style"; click opens the font dialog.
        m_ui_svc->CreateControl(m_form, gb_font, S(L"font_btn"),
            static_cast<IAIMPUIChangeEvents*>(&m_evt_font_btn), IID_IAIMPUIButton, (void**)&m_btn_font);
        if (m_btn_font) top_ctl(m_btn_font, 340, 24);
        m_evt_font_btn.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (!h) return;
            float norm = 32.0f;
            if (m_font_sz) {
                int v = 0;
                if (SUCCEEDED(m_font_sz->GetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, &v)) && v >= 8 && v <= 72)
                    norm = (float)v;
            }
            if (pick_font_dlg(h, m_font_name, m_font_weight, norm)) {
                m_pick_font = true;
                if (m_font_sz) m_font_sz->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, (int)(norm + 0.5f));
                UpdateFontCaption();
                NotifyChanged();
            }
        };

        // Quick size adjuster: "Size" label on the left, spin right-aligned.
        // Both controls are vertically centered in the 30px row using
        // The Label uses asymmetric 0+4 margins to shift its visual baseline
        // 2px upward; the SpinEdit remains geometrically centered at 3+3.
        auto* row_size = add_row(gb_font, L"row_size", 30, 10, &m_row_size);
        if (row_size) {
            add_label(row_size, L"size_lbl", 44, 20, &m_lbl_size);
            if (m_lbl_size) left_ctl(m_lbl_size, 44, 20, 0, 0, 4);
            m_ui_svc->CreateControl(m_form, row_size, S(L"font_sz"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_font), IID_IAIMPUISpinEdit, (void**)&m_font_sz);
            if (m_font_sz) {
                right_ctl(m_font_sz, 104, 24, 0, 3, 3);  // 2x wider, centered
                m_font_sz->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_MINVALUE, 8);
                m_font_sz->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_MAXVALUE, 72);
                m_font_sz->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_INCREMENT, 2);
            }
            m_evt_font.cb = [this](IUnknown*) {
                UpdateFontCaption();
                NotifyChanged();
            };
        }
    }

    // ---- Display Group ----
    auto* gb_disp = add_gb(m_tab_window, L"GroupDisplay", L"Display",
                           &m_gb_disp);
    if (gb_disp) {
        // "Lines" label on the left, combo right-aligned on the same row.
        auto* row_lines = add_row(gb_disp, L"row_lines", 24, 0, &m_row_lines);
        if (row_lines) {
            add_label(row_lines, L"lines_lbl", 44, 20, &m_lbl_lines);
            m_ui_svc->CreateControl(m_form, row_lines, S(L"lines"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_lines), IID_IAIMPUIComboBox, (void**)&m_lines);
            if (m_lines) {
                right_ctl(m_lines, 90, 24);
                auto* cb = (IAIMPUIBaseComboBox*)m_lines;
                cb->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_STYLE, AIMPUI_COMBOBOX_STYLE_LIST);
                IAIMPString* l1 = S(L"1 Line"); cb->Add(l1, 0); l1->Release();
                IAIMPString* l2 = S(L"2 Lines"); cb->Add(l2, 0); l2->Release();
            }
            m_evt_lines.cb = [this](IUnknown*) { NotifyChanged(); };
        }

        // "Opacity" label + expanding slider + live percentage label on one row
        auto* row_opacity = add_row(gb_disp, L"row_opacity", 24, 10, &m_row_opacity);
        if (row_opacity) {
            add_label(row_opacity, L"opacity_lbl", 130, 20, &m_lbl_opacity);
            add_label(row_opacity, L"opacity_val", 40, 20, &m_lbl_opacity_val);
            if (m_lbl_opacity_val) right_ctl(m_lbl_opacity_val, 40, 20, 0, 2);
            m_ui_svc->CreateControl(m_form, row_opacity, S(L"opacity"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_opacity), IID_IAIMPUISlider, (void**)&m_opacity);
            if (m_opacity) {
                fill_ctl(m_opacity, 8, 8, 3);   // expands to fill free space
                m_opacity->SetValueAsInt32(AIMPUI_SLIDER_PROPID_HORIZONTAL, 1);
                m_opacity->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUEMIN, 10);
                m_opacity->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUEMAX, 100);
            }
            m_evt_opacity.cb = [this](IUnknown*) {
                UpdateOpacityLabel();
                NotifyChanged();
            };
        }

        // "Second Line Opacity": independent slider for the next line's alpha.
        auto* row_opacity_next = add_row(gb_disp, L"row_opacity_next", 24, 10, &m_row_opacity_next);
        if (row_opacity_next) {
            add_label(row_opacity_next, L"opacity_next_lbl", 130, 20, &m_lbl_opacity_next);
            add_label(row_opacity_next, L"opacity_next_val", 40, 20, &m_lbl_opacity_next_val);
            if (m_lbl_opacity_next_val) right_ctl(m_lbl_opacity_next_val, 40, 20, 0, 2);
            m_ui_svc->CreateControl(m_form, row_opacity_next, S(L"opacity_next"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_opacity_next),
                IID_IAIMPUISlider, (void**)&m_opacity_next);
            if (m_opacity_next) {
                fill_ctl(m_opacity_next, 8, 8, 3);   // expands to fill free space
                m_opacity_next->SetValueAsInt32(AIMPUI_SLIDER_PROPID_HORIZONTAL, 1);
                m_opacity_next->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUEMIN, 10);
                m_opacity_next->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUEMAX, 100);
            }
            m_evt_opacity_next.cb = [this](IUnknown*) {
                UpdateOpacityNextLabel();
                NotifyChanged();
            };
        }

        // Lyric-content choice stays with the other display settings.
        auto* row_checks = add_row(gb_disp, L"row_checks", 24, 10,
                                   &m_row_checks);
        if (row_checks) {
            m_ui_svc->CreateControl(m_form, row_checks, S(L"show_trans"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_show_trans),
                IID_IAIMPUICheckBox, (void**)&m_show_trans);
            if (m_show_trans) left_ctl(m_show_trans, 150, 20, 0, 2);
            m_evt_show_trans.cb = [this](IUnknown*) { NotifyChanged(); };

            m_ui_svc->CreateControl(m_form, row_checks, S(L"line_fade"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_line_fade),
                IID_IAIMPUICheckBox, (void**)&m_line_fade);
            if (m_line_fade) left_ctl(m_line_fade, 174, 20, 16, 2);
            m_evt_line_fade.cb = [this](IUnknown*) { NotifyChanged(); };
        }

    }

    // ---- Window tab: background ----
    auto* gb_window = add_gb(m_tab_window, L"GroupBackground", L"Background",
                             &m_gb_window);
    if (gb_window) {
        // Background toggle and RGB picker share the first row.
        auto* row_background = add_row(gb_window, L"row_background", 26, 0,
                                        &m_row_background, 460);
        if (row_background) {
            m_ui_svc->CreateControl(m_form, row_background, S(L"show_background"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_show_background),
                IID_IAIMPUICheckBox, (void**)&m_show_background);
            if (m_show_background) left_ctl(m_show_background, 150, 20, 0, 2);
            m_evt_show_background.cb = [this](IUnknown*) { NotifyChanged(); };

            m_ui_svc->CreateControl(m_form, row_background, S(L"background_color"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_background_color),
                IID_IAIMPUIButton, (void**)&m_btn_background);
            if (m_btn_background) left_ctl(m_btn_background, 140, 24, 16, 1);
            m_ui_svc->CreateControl(m_form, row_background, S(L"swatch_background"),
                                    nullptr, IID_IAIMPUIImage,
                                    (void**)&m_sw_background);
            if (m_sw_background) left_ctl(m_sw_background, 26, 22, 4, 2);
            m_evt_background_color.cb = [this](IUnknown*) {
                HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
                if (h && pick_color_dlg(h, m_color_background)) {
                    m_pick_background = true;
                    SetSwatch(m_sw_background, m_color_background);
                    NotifyChanged();
                }
            };
        }

        // Independent 0-100% background alpha.
        auto* row_background_opacity = add_row(
            gb_window, L"row_background_opacity", 24, 10,
            &m_row_background_opacity);
        if (row_background_opacity) {
            add_label(row_background_opacity, L"background_opacity_lbl", 130,
                      20, &m_lbl_background_opacity);
            add_label(row_background_opacity, L"background_opacity_val", 40,
                      20, &m_lbl_background_opacity_val);
            if (m_lbl_background_opacity_val)
                right_ctl(m_lbl_background_opacity_val, 40, 20, 0, 2);
            m_ui_svc->CreateControl(
                m_form, row_background_opacity, S(L"background_opacity"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_background_opacity),
                IID_IAIMPUISlider, (void**)&m_background_opacity);
            if (m_background_opacity) {
                fill_ctl(m_background_opacity, 8, 8, 3);
                m_background_opacity->SetValueAsInt32(
                    AIMPUI_SLIDER_PROPID_HORIZONTAL, 1);
                m_background_opacity->SetValueAsInt32(
                    AIMPUI_SLIDER_PROPID_VALUEMIN, 0);
                m_background_opacity->SetValueAsInt32(
                    AIMPUI_SLIDER_PROPID_VALUEMAX, 100);
            }
            m_evt_background_opacity.cb = [this](IUnknown*) {
                UpdateBackgroundOpacityLabel();
                NotifyChanged();
            };
        }
    }

    // ---- Window tab: behavior ----
    auto* gb_window_behavior = add_gb(
        m_tab_window, L"GroupWindowBehavior", L"Window Behavior",
        &m_gb_window_behavior);
    if (gb_window_behavior) {
        auto* row_window_checks = add_row(
            gb_window_behavior, L"row_window_checks", 24, 0,
            &m_row_window_checks, 340);
        if (row_window_checks) {
            m_ui_svc->CreateControl(m_form, row_window_checks, S(L"pin"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_pin),
                IID_IAIMPUICheckBox, (void**)&m_pin);
            if (m_pin) left_ctl(m_pin, 130, 20, 0, 2);
            m_evt_pin.cb = [this](IUnknown*) { NotifyChanged(); };

            m_ui_svc->CreateControl(m_form, row_window_checks, S(L"lock"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_lock),
                IID_IAIMPUICheckBox, (void**)&m_lock);
            if (m_lock) left_ctl(m_lock, 120, 20, 16, 2);
            m_evt_lock.cb = [this](IUnknown*) { NotifyChanged(); };
        }
    }

    // ---- Styles Group: two rows of three (color 1 / color 2 / outline) ----
    // Row 1 = current line, row 2 = next line. Each row is 3 groups of 104px
    // (74 button + 4 gap + 26 swatch) plus two 14px gaps = 340px.
    auto* gb_color = add_gb(m_tab_styles, L"GroupLyricColors", L"Lyric Colors",
                            &m_gb_color);
    if (gb_color) {
        // Preset color scheme combo on the top row of the colors section.
        auto* row_scheme = add_row(gb_color, L"row_scheme", 24, 0, &m_row_scheme);
        if (row_scheme) {
            m_ui_svc->CreateControl(m_form, row_scheme, S(L"scheme"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_scheme),
                IID_IAIMPUIComboBox, (void**)&m_combo_scheme);
            if (m_combo_scheme) {
                left_ctl(m_combo_scheme, 180, 24);
                auto* cb = (IAIMPUIBaseComboBox*)m_combo_scheme;
                cb->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_STYLE, AIMPUI_COMBOBOX_STYLE_LIST);
                RebuildSchemeItems();
            }
            m_evt_scheme.cb = [this](IUnknown*) { OnSchemeChanged(); };
        }

        auto add_color = [&](IAIMPUIWinControl* row,
                             const wchar_t* btn_name, const wchar_t* sw_name,
                             bool first, ChangeEvents& evt,
                             IAIMPUIWinControl** btn_out, IAIMPUIControl** sw_out) {
            if (!row) return;
            m_ui_svc->CreateControl(m_form, row, S(btn_name),
                static_cast<IAIMPUIChangeEvents*>(&evt), IID_IAIMPUIButton, (void**)btn_out);
            if (*btn_out) left_ctl(*btn_out, 74, 24, first ? 0 : 14, 1);
            m_ui_svc->CreateControl(m_form, row, S(sw_name), nullptr,
                                    IID_IAIMPUIImage, (void**)sw_out);
            if (*sw_out) left_ctl(*sw_out, 26, 22, 4, 2);
        };

        // Row 1: current line color 1, color 2 (gradient end), outline.
        auto* row_colors = add_row(gb_color, L"row_colors", 26, 10, &m_row_colors);
        add_color(row_colors, L"color_cur", L"swatch_cur", true,
                  m_evt_color_cur, &m_btn_cur, &m_sw_cur);
        m_evt_color_cur.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (h && pick_color_dlg(h, m_color_cur)) {
                m_pick_cur = true;
                MarkCustomScheme();
                SetSwatch(m_sw_cur, m_color_cur);
                NotifyChanged();
            }
        };

        add_color(row_colors, L"color_cur_end", L"swatch_cur_end", false,
                  m_evt_color_cur_end, &m_btn_cur_end, &m_sw_cur_end);
        m_evt_color_cur_end.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (h && pick_color_dlg(h, m_color_cur_end)) {
                m_pick_cur_end = true;
                MarkCustomScheme();
                SetSwatch(m_sw_cur_end, m_color_cur_end);
                NotifyChanged();
            }
        };

        add_color(row_colors, L"color_out", L"swatch_out", false,
                  m_evt_color_out, &m_btn_out, &m_sw_out);
        m_evt_color_out.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (h && pick_color_dlg(h, m_color_out)) {
                m_pick_out = true;
                MarkCustomScheme();
                SetSwatch(m_sw_out, m_color_out);
                NotifyChanged();
            }
        };

        // Row 2: next line color 1, color 2 (gradient end), outline.
        auto* row_colors_end = add_row(gb_color, L"row_colors_end", 26, 10, &m_row_colors_end);
        add_color(row_colors_end, L"color_next", L"swatch_next", true,
                  m_evt_color_next, &m_btn_next, &m_sw_next);
        m_evt_color_next.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (h && pick_color_dlg(h, m_color_next)) {
                m_pick_next = true;
                MarkCustomScheme();
                SetSwatch(m_sw_next, m_color_next);
                NotifyChanged();
            }
        };

        add_color(row_colors_end, L"color_next_end", L"swatch_next_end", false,
                  m_evt_color_next_end, &m_btn_next_end, &m_sw_next_end);
        m_evt_color_next_end.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (h && pick_color_dlg(h, m_color_next_end)) {
                m_pick_next_end = true;
                MarkCustomScheme();
                SetSwatch(m_sw_next_end, m_color_next_end);
                NotifyChanged();
            }
        };

        add_color(row_colors_end, L"color_next_out", L"swatch_next_out", false,
                  m_evt_color_next_out, &m_btn_next_out, &m_sw_next_out);
        m_evt_color_next_out.cb = [this](IUnknown*) {
            HWND h = m_form ? ((IAIMPUIWinControl*)m_form)->GetHandle() : nullptr;
            if (h && pick_color_dlg(h, m_color_next_out)) {
                m_pick_next_out = true;
                MarkCustomScheme();
                SetSwatch(m_sw_next_out, m_color_next_out);
                NotifyChanged();
            }
        };

        // "Gradient" checkbox: linear top->bottom fill per line. Lives in the
        // Colors group, left-aligned in its own row.
        auto* row_grad = add_row(gb_color, L"row_grad", 20, 10, &m_row_grad);
        if (row_grad) {
            m_ui_svc->CreateControl(m_form, row_grad, S(L"gradient"),
                static_cast<IAIMPUIChangeEvents*>(&m_evt_grad),
                IID_IAIMPUICheckBox, (void**)&m_grad);
            if (m_grad) left_ctl(m_grad, 160, 20);
            m_evt_grad.cb = [this](IUnknown*) { NotifyChanged(); };
        }
    }

    // ---- About tab: usage instructions followed by project links ----
    auto* gb_about = add_gb(m_tab_about, L"GroupInstructions", L"Instructions",
                            &m_gb_about);
    if (gb_about) {
        m_ui_svc->CreateControl(m_form, gb_about, S(L"about_description"),
                                nullptr, IID_IAIMPUILabel,
                                (void**)&m_lbl_about);
        if (m_lbl_about) {
            top_ctl(m_lbl_about, 340, 140);
            m_lbl_about->SetValueAsInt32(AIMPUI_LABEL_PROPID_WORDWRAP, 1);
            m_lbl_about->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTALIGNVERT,
                                         AIMPUI_ALIGN_NEAR);
        }
    }

    auto* row_footer = add_row(m_tab_about, L"row_footer", 24, 8,
                               &m_row_footer);
    if (row_footer) {
        m_ui_svc->CreateControl(m_form, row_footer, S(L"link_src"), nullptr,
                                IID_IAIMPUILabel, (void**)&m_lbl_src);
        if (m_lbl_src) {
            left_ctl(m_lbl_src, 110, 20, 0, 2);
            m_lbl_src->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTALIGNVERT,
                                       AIMPUI_ALIGN_CENTER);
            m_lbl_src->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTCOLOR,
                                       0xFF0000);   // blue
            m_lbl_src->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTSTYLE,
                                       AIMPUI_FLAGS_FONT_UNDERLINE);
            m_lbl_src->SetValueAsObject(AIMPUI_LABEL_PROPID_URL,
                S(L"https://github.com/cirtuslab/aimp_desktop_lyrics"));
        }
        m_ui_svc->CreateControl(m_form, row_footer, S(L"link_issue"), nullptr,
                                IID_IAIMPUILabel, (void**)&m_lbl_issue);
        if (m_lbl_issue) {
            left_ctl(m_lbl_issue, 100, 20, 12, 2);
            m_lbl_issue->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTALIGNVERT,
                                         AIMPUI_ALIGN_CENTER);
            m_lbl_issue->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTCOLOR,
                                         0xFF0000);   // blue
            m_lbl_issue->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTSTYLE,
                                         AIMPUI_FLAGS_FONT_UNDERLINE);
            m_lbl_issue->SetValueAsObject(AIMPUI_LABEL_PROPID_URL,
                S(L"https://github.com/cirtuslab/aimp_desktop_lyrics/issues"));
        }
    }

    InitControls();
    ApplyLocalization();

    return ((IAIMPUIWinControl*)m_form)->GetHandle();
}

void OptionsFrame::DestroyFrame() {
    auto rel = [](IUnknown** p) { if (*p) { (*p)->Release(); *p = nullptr; } };
    rel((IUnknown**)&m_font_sz); rel((IUnknown**)&m_lines);
    rel((IUnknown**)&m_opacity); rel((IUnknown**)&m_pin); rel((IUnknown**)&m_lock);
    rel((IUnknown**)&m_show_trans); rel((IUnknown**)&m_line_fade);
    rel((IUnknown**)&m_grad);
    rel((IUnknown**)&m_show_background); rel((IUnknown**)&m_btn_background);
    rel((IUnknown**)&m_background_opacity);
    rel((IUnknown**)&m_btn_cur); rel((IUnknown**)&m_btn_next); rel((IUnknown**)&m_btn_out);
    rel((IUnknown**)&m_btn_cur_end); rel((IUnknown**)&m_btn_next_end);
    rel((IUnknown**)&m_btn_next_out);
    rel((IUnknown**)&m_btn_font);
    rel((IUnknown**)&m_lbl_size); rel((IUnknown**)&m_row_size);
    rel((IUnknown**)&m_lbl_lines); rel((IUnknown**)&m_row_lines);
    rel((IUnknown**)&m_lbl_opacity); rel((IUnknown**)&m_lbl_opacity_val); rel((IUnknown**)&m_row_opacity);
    rel((IUnknown**)&m_opacity_next);
    rel((IUnknown**)&m_lbl_opacity_next); rel((IUnknown**)&m_lbl_opacity_next_val); rel((IUnknown**)&m_row_opacity_next);
    rel((IUnknown**)&m_row_colors); rel((IUnknown**)&m_row_colors_end);
    rel((IUnknown**)&m_row_grad);
    rel((IUnknown**)&m_row_checks);
    rel((IUnknown**)&m_row_window_checks);
    rel((IUnknown**)&m_row_background); rel((IUnknown**)&m_row_background_opacity);
    rel((IUnknown**)&m_lbl_background_opacity);
    rel((IUnknown**)&m_lbl_background_opacity_val);
    rel((IUnknown**)&m_row_scheme); rel((IUnknown**)&m_combo_scheme);
    rel((IUnknown**)&m_sw_cur); rel((IUnknown**)&m_sw_next); rel((IUnknown**)&m_sw_out);
    rel((IUnknown**)&m_sw_cur_end); rel((IUnknown**)&m_sw_next_end);
    rel((IUnknown**)&m_sw_next_out);
    rel((IUnknown**)&m_sw_background);
    rel((IUnknown**)&m_gb_font); rel((IUnknown**)&m_gb_disp);
    rel((IUnknown**)&m_gb_color);
    rel((IUnknown**)&m_gb_window);
    rel((IUnknown**)&m_gb_window_behavior);
    rel((IUnknown**)&m_gb_about);
    rel((IUnknown**)&m_lbl_about);
    rel((IUnknown**)&m_row_footer);
    rel((IUnknown**)&m_lbl_src); rel((IUnknown**)&m_lbl_issue);
    rel((IUnknown**)&m_tab_window); rel((IUnknown**)&m_tab_styles);
    rel((IUnknown**)&m_tab_about); rel((IUnknown**)&m_page_control);
    if (m_form) { static_cast<IUnknown*>(m_form)->Release(); m_form = nullptr; }
    rel((IUnknown**)&m_ui_svc);
    rel((IUnknown**)&m_opt_svc);
}

void OptionsFrame::Notification(int ID) {
    switch (ID) {
    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_LOAD:
        // Re-sync controls with the config-loaded theme each time the
        // dialog opens. Re-read the config first so the page always shows
        // the persisted values even if the startup read happened too early.
        if (m_plugin) m_plugin->LoadAimpConfig();
        InitControls();
        ApplyLocalization();
        break;

    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_LOCALIZATION:
        ApplyLocalization();
        break;

    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_SAVE:
        Apply();
        break;

    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_RESET: {
        if (m_font_sz) m_font_sz->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, 32);
        if (m_lines) m_lines->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, 1);
        if (m_opacity) m_opacity->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, 100);
        UpdateOpacityLabel();
        if (m_opacity_next) m_opacity_next->SetValueAsInt32(AIMPUI_SLIDER_PROPID_VALUE, 100);
        UpdateOpacityNextLabel();
        if (m_show_background) m_show_background->SetValueAsInt32(
            AIMPUI_CHECKBOX_PROPID_STATE, AIMPUI_CHECKSTATE_UNCHECKED);
        if (m_background_opacity) m_background_opacity->SetValueAsInt32(
            AIMPUI_SLIDER_PROPID_VALUE, 45);
        UpdateBackgroundOpacityLabel();
        if (m_show_trans) m_show_trans->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, AIMPUI_CHECKSTATE_CHECKED);
        if (m_line_fade) m_line_fade->SetValueAsInt32(
            AIMPUI_CHECKBOX_PROPID_STATE, AIMPUI_CHECKSTATE_CHECKED);
        if (m_grad) m_grad->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, AIMPUI_CHECKSTATE_CHECKED);
        if (m_pin) m_pin->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, AIMPUI_CHECKSTATE_CHECKED);
        if (m_lock) m_lock->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, AIMPUI_CHECKSTATE_UNCHECKED);
        m_pick_cur = m_pick_next = m_pick_cur_end = m_pick_next_end =
            m_pick_out = m_pick_next_out = m_pick_font = false;
        m_pick_background = true;
        m_color_cur  = {0, 1, 1, 1};
        m_color_next = {0.5019608f, 1, 1, 1};
        m_color_cur_end  = {1, 0.5019608f, 0.7529412f, 1};
        m_color_next_end = {1, 0.6588235f, 0.8274510f, 1};
        m_color_out  = {0, 0, 0, 0.75f};
        m_color_next_out = {0, 0, 0, 0.75f};
        m_color_background = {0, 0, 0, 0.45f};
        m_font_name  = L"\u5FAE\u8F6F\u96C5\u9ED1";
        m_font_weight = DWRITE_FONT_WEIGHT_REGULAR;
        m_scheme_index = kLyricCustomIndex;
        if (m_combo_scheme)
            m_combo_scheme->SetValueAsInt32(
                AIMPUI_COMBOBOX_PROPID_ITEMINDEX, kLyricCustomIndex);
        UpdateFontCaption();
        RefreshColorSwatches();
        NotifyChanged();
        break;
    }
    }
}
