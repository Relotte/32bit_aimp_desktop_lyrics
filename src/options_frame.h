#pragma once

#define NOMINMAX
#include <windows.h>
#include <unknwn.h>

#include "apiCore.h"
#include "apiGUI.h"
#include "apiMUI.h"
#include "apiObjects.h"
#include "apiOptions.h"

#include "lyrics_window.h"
#include <functional>

class AimpLyricPlugin;

// Reusable event adapter: forwards IAIMPUIChangeEvents to a lambda
class ChangeEvents : public IAIMPUIChangeEvents {
public:
    std::function<void(IUnknown*)> cb;
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IAIMPUIChangeEvents)
            { *ppv = static_cast<IAIMPUIChangeEvents*>(this); return S_OK; }
        *ppv = nullptr; return E_NOINTERFACE;
    }
    ULONG WINAPI AddRef() override  { return 1; }
    ULONG WINAPI Release() override { return 1; }
    void WINAPI OnChanged(IUnknown* Sender) override { if (cb) cb(Sender); }
};

// Preset color schemes (main color + gradient end). When a preset is
// selected both lines share the same gradient colors.
struct LyricColorPreset {
    const wchar_t* name;
    D2D1_COLOR_F   color1;   // top
    D2D1_COLOR_F   color2;   // bottom (gradient end)
};
// Defined once in options_frame.cpp so every TU (plugin.cpp, options_frame.cpp)
// shares the same colors - a per-TU static copy would go stale on rebuilds.
extern const LyricColorPreset kLyricColorPresets[];
extern const int kLyricPresetCount;
static const int kLyricCustomIndex = 6;   // custom scheme (user's own colors)

// Settings page embedded in AIMP's Preferences dialog
class OptionsFrame : public IAIMPOptionsDialogFrame {
public:
    OptionsFrame(IAIMPCore* core, AimpLyricPlugin* plugin, LyricsWindow* lyrics);
    LyricsWindow* GetLyrics() const { return m_lyrics; }

    // IUnknown
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG   WINAPI AddRef() override;
    ULONG   WINAPI Release() override;

    // IAIMPOptionsDialogFrame
    HRESULT WINAPI GetName(IAIMPString** S) override;
    HWND    WINAPI CreateFrame(HWND ParentWnd) override;
    void    WINAPI DestroyFrame() override;
    void    WINAPI Notification(int ID) override;

private:
    ~OptionsFrame();
    // Reads the merged localization via IAIMPServiceMUI; falls back to
    // the default English string when no translation exists.
    std::wstring Tr(const wchar_t* key, const wchar_t* fallback);
    // (Re)initializes all controls from the current (config-loaded) theme.
    void InitControls();
    void OnSchemeChanged();
    void MarkCustomScheme();
    void RebuildSchemeItems();
    // Sets localized captions on all controls.
    void ApplyLocalization();
    // Composes "FontName, Size, Style" into the font button caption.
    void UpdateFontCaption();
    // Rebuilds the small color-swatch images next to the color buttons.
    void RefreshColorSwatches();
    void SetSwatch(IAIMPUIControl* ctl, D2D1_COLOR_F c);
    // Shows the slider value as a percentage label ("60%").
    void UpdateOpacityLabel();
    // Same for the second (upcoming) line's opacity slider.
    void UpdateOpacityNextLabel();
    // Same for the optional window background's opacity slider.
    void UpdateBackgroundOpacityLabel();
    void ApplyPinnedLocked();
    void Apply();
    void NotifyChanged();
    IAIMPString* S(const wchar_t* s);
    static IAIMPImage2* MakeColorImage(IAIMPCore* core, D2D1_COLOR_F c, int w, int h);

    LONG m_ref = 1;
    IAIMPCore*      m_core    = nullptr;
    AimpLyricPlugin* m_plugin = nullptr;
    LyricsWindow*   m_lyrics  = nullptr;
    IAIMPServiceUI*          m_ui_svc  = nullptr;
    IAIMPServiceMUI*         m_mui     = nullptr;
    IAIMPUIForm*             m_form    = nullptr;
    IAIMPServiceOptionsDialog* m_opt_svc = nullptr;

    // AIMP controls (IAIMPPropertyList / IAIMPUIWinControl)
    IAIMPUIPageControl* m_page_control = nullptr;
    IAIMPUITabSheet*    m_tab_window = nullptr;
    IAIMPUITabSheet*    m_tab_styles = nullptr;
    IAIMPUITabSheet*    m_tab_about = nullptr;
    IAIMPUIWinControl* m_font_sz  = nullptr;  // SpinEdit
    IAIMPUIWinControl* m_lines    = nullptr;  // ComboBox
    IAIMPUIWinControl* m_opacity  = nullptr;  // Slider
    IAIMPUIWinControl* m_pin      = nullptr;  // CheckBox
    IAIMPUIWinControl* m_lock     = nullptr;  // CheckBox
    IAIMPUIWinControl* m_show_trans = nullptr; // CheckBox (show translation)
    IAIMPUIWinControl* m_line_fade = nullptr; // CheckBox (smooth line transition)
    IAIMPUIWinControl* m_grad     = nullptr;  // CheckBox (gradient fill)
    IAIMPUIWinControl* m_show_background = nullptr; // CheckBox (window background)
    IAIMPUIWinControl* m_btn_background = nullptr;  // Button (background color)
    IAIMPUIWinControl* m_background_opacity = nullptr; // Slider (background opacity)
    IAIMPUIWinControl* m_btn_cur  = nullptr;  // Button (current color)
    IAIMPUIWinControl* m_btn_next = nullptr;  // Button (next color)
    IAIMPUIWinControl* m_btn_cur_end  = nullptr;  // Button (current gradient end)
    IAIMPUIWinControl* m_btn_next_end = nullptr;  // Button (next gradient end)
    IAIMPUIWinControl* m_btn_out  = nullptr;  // Button (outline color)
    IAIMPUIWinControl* m_btn_next_out = nullptr;  // Button (next line outline color)
    IAIMPUIWinControl* m_btn_font = nullptr;  // Button (font dialog)
    IAIMPUIWinControl* m_lbl_size = nullptr;  // Label ("Size")
    IAIMPUIWinControl* m_row_size = nullptr;  // Panel (size label + spin)
    IAIMPUIWinControl* m_lbl_lines = nullptr; // Label ("Lines")
    IAIMPUIWinControl* m_row_lines = nullptr; // Panel (lines label + combo)
    IAIMPUIWinControl* m_lbl_opacity = nullptr;      // Label ("Opacity")
    IAIMPUIWinControl* m_lbl_opacity_val = nullptr;  // Label ("60%")
    IAIMPUIWinControl* m_row_opacity = nullptr;      // Panel (opacity row)
    IAIMPUIWinControl* m_opacity_next = nullptr;     // Slider (second line)
    IAIMPUIWinControl* m_lbl_opacity_next = nullptr;      // Label ("Second Line Opacity")
    IAIMPUIWinControl* m_lbl_opacity_next_val = nullptr;  // Label ("45%")
    IAIMPUIWinControl* m_row_opacity_next = nullptr;      // Panel (second opacity row)
    IAIMPUIWinControl* m_row_colors = nullptr;       // Panel (all 3 color rows)
    IAIMPUIWinControl* m_row_colors_end = nullptr;   // Panel (gradient end colors row)
    IAIMPUIWinControl* m_row_grad = nullptr;         // Panel (gradient checkbox row)
    IAIMPUIWinControl* m_row_checks = nullptr;       // Panel (show translation row)
    IAIMPUIWinControl* m_row_window_checks = nullptr; // Panel (pin/lock row)
    IAIMPUIWinControl* m_row_background = nullptr;   // Panel (background checkbox/color)
    IAIMPUIWinControl* m_row_background_opacity = nullptr; // Panel (background opacity)
    IAIMPUIWinControl* m_lbl_background_opacity = nullptr;
    IAIMPUIWinControl* m_lbl_background_opacity_val = nullptr;
    IAIMPUIWinControl* m_row_scheme = nullptr;       // Panel (preset scheme combo row)
    IAIMPUIWinControl* m_combo_scheme = nullptr;     // ComboBox (color scheme)
    IAIMPUIControl*    m_sw_cur   = nullptr;  // Image (current color swatch)
    IAIMPUIControl*    m_sw_next  = nullptr;  // Image (next color swatch)
    IAIMPUIControl*    m_sw_cur_end  = nullptr;  // Image (current gradient end)
    IAIMPUIControl*    m_sw_next_end = nullptr;  // Image (next gradient end)
    IAIMPUIControl*    m_sw_out   = nullptr;  // Image (outline color swatch)
    IAIMPUIControl*    m_sw_next_out = nullptr;  // Image (next line outline swatch)
    IAIMPUIControl*    m_sw_background = nullptr; // Image (background color swatch)
    IAIMPUIWinControl* m_gb_font  = nullptr;  // GroupBox (Font)
    IAIMPUIWinControl* m_gb_disp  = nullptr;  // GroupBox (Display)
    IAIMPUIWinControl* m_gb_color = nullptr;  // GroupBox (Styles)
    IAIMPUIWinControl* m_gb_window = nullptr; // GroupBox (Background)
    IAIMPUIWinControl* m_gb_window_behavior = nullptr; // GroupBox (Window behavior)
    IAIMPUIWinControl* m_gb_about = nullptr; // GroupBox (usage instructions)
    IAIMPUIWinControl* m_lbl_about = nullptr; // Label (localized usage instructions)
    IAIMPUIWinControl* m_row_footer = nullptr;  // Panel (footer links row)
    IAIMPUIWinControl* m_lbl_src   = nullptr;  // Label (Source Code link)
    IAIMPUIWinControl* m_lbl_issue = nullptr;  // Label (Issue Report link)

    // Event adapters
    ChangeEvents m_evt_font, m_evt_lines, m_evt_opacity, m_evt_opacity_next;
    ChangeEvents m_evt_pin, m_evt_lock, m_evt_show_trans, m_evt_line_fade;
    ChangeEvents m_evt_font_btn, m_evt_grad;
    ChangeEvents m_evt_show_background, m_evt_background_color;
    ChangeEvents m_evt_background_opacity;
    ChangeEvents m_evt_color_cur, m_evt_color_next, m_evt_color_out;
    ChangeEvents m_evt_color_cur_end, m_evt_color_next_end;
    ChangeEvents m_evt_color_next_out;
    ChangeEvents m_evt_scheme;

    // Pending values picked via modal dialogs - applied only on Save.
    bool          m_pick_cur  = false;
    bool          m_pick_next = false;
    bool          m_pick_cur_end  = false;
    bool          m_pick_next_end = false;
    bool          m_pick_out  = false;
    bool          m_pick_next_out = false;
    bool          m_pick_font = false;
    bool          m_pick_background = false;
    D2D1_COLOR_F  m_color_cur  = {0, 1, 1, 1};               // 00FFFF
    D2D1_COLOR_F  m_color_next = {0.5019608f, 1, 1, 1};      // 80FFFF
    D2D1_COLOR_F  m_color_cur_end  = {1, 0.5019608f, 0.7529412f, 1}; // FF80C0
    D2D1_COLOR_F  m_color_next_end = {1, 0.6588235f, 0.8274510f, 1}; // FFA8D3
    D2D1_COLOR_F  m_color_out  = {0, 0, 0, 0.75f};
    D2D1_COLOR_F  m_color_next_out = {0, 0, 0, 0.75f};
    D2D1_COLOR_F  m_color_background = {0, 0, 0, 0.45f};
    std::wstring  m_font_name  = L"\u5FAE\u8F6F\u96C5\u9ED1"; // Microsoft YaHei
    DWRITE_FONT_WEIGHT m_font_weight = DWRITE_FONT_WEIGHT_REGULAR;
    int           m_scheme_index = kLyricCustomIndex;  // selected scheme
};
