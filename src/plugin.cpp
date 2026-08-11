#include "plugin.h"
#include "options_frame.h"

#include "apiMenu.h"
#include "lyrics_provider.h"

#include <commctrl.h>
#include <shellapi.h>

// ---------------------------------------------------------------------------
// IUnknown
// ---------------------------------------------------------------------------

HRESULT WINAPI AimpLyricPlugin::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown) {
        *ppv = static_cast<IAIMPPlugin*>(this);
    } else if (riid == IID_IAIMPExternalSettingsDialog) {
        *ppv = static_cast<IAIMPExternalSettingsDialog*>(this);
    } else if (riid == IID_IAIMPMessageHook) {
        *ppv = static_cast<IAIMPMessageHook*>(this);
    } else if (riid == IID_IAIMPActionEvent) {
        *ppv = static_cast<IAIMPActionEvent*>(this);
    } else {
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

ULONG WINAPI AimpLyricPlugin::AddRef() {
    return (ULONG)InterlockedIncrement(&m_ref);
}

ULONG WINAPI AimpLyricPlugin::Release() {
    LONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return (ULONG)r;
}

// ---------------------------------------------------------------------------
// IAIMPPlugin
// ---------------------------------------------------------------------------

TChar* WINAPI AimpLyricPlugin::InfoGet(int Index) {
    switch (Index) {
    case AIMP_PLUGIN_INFO_NAME:
        return (TChar*)L"AIMP Desktop Lyric";
    case AIMP_PLUGIN_INFO_AUTHOR:
        return (TChar*)L"0x114514BB";
    case AIMP_PLUGIN_INFO_SHORT_DESCRIPTION:
        return (TChar*)L"[v1.0.2] Desktop lyrics overlay.";
    default:
        return nullptr;
    }
}

LongWord WINAPI AimpLyricPlugin::InfoGetCategories() {
    return AIMP_PLUGIN_CATEGORY_ADDONS;
}

// Forward declare make_str (defined in config section below)
static IAIMPString* make_str(IAIMPCore*, const wchar_t*);

HRESULT WINAPI AimpLyricPlugin::Initialize(IAIMPCore* Core) {
    if (!Core) return E_POINTER;
    m_core = Core;
    m_core->AddRef();

    // Query services
    m_core->QueryInterface(IID_IAIMPServicePlayer, (void**)&m_player);
    m_core->QueryInterface(IID_IAIMPServiceLyrics, (void**)&m_lyrics_svc);
    m_core->QueryInterface(IID_IAIMPServiceMessageDispatcher, (void**)&m_dispatcher);
    m_core->QueryInterface(IID_IAIMPServiceThreads, (void**)&m_threads);
    m_core->QueryInterface(IID_IAIMPServiceConfig, (void**)&m_config);
    m_core->QueryInterface(IID_IAIMPServiceMUI, (void**)&m_mui);
    m_core->QueryInterface(IID_IAIMPServiceActionManager, (void**)&m_action_mgr);
    m_core->QueryInterface(IID_IAIMPServiceOptionsDialog, (void**)&m_opt_svc);

    // Register message hook
    if (m_dispatcher) {
        m_dispatcher->Hook(this);
        m_hooked = true;
    }

    // Create lyrics window eagerly
    EnsureWindow();
    MaybeShowWin7PlatformUpdatePrompt();

    // Register options frame (appears inside AIMP Preferences). We keep a
    // pointer so the wrench icon can jump straight to this page.
    m_options_frame = new OptionsFrame(m_core, this, m_window);
    m_core->RegisterExtension(IID_IAIMPServiceOptionsDialog, m_options_frame);

    // Register an action with a default local hotkey (Ctrl+D) to toggle lyrics.
    if (m_action_mgr) {
        m_core->CreateObject(IID_IAIMPAction, (void**)&m_action);
        if (m_action) {
            std::wstring caption = Tr(L"MenuToggle", L"Desktop Lyrics");
            m_action->SetValueAsObject(AIMP_ACTION_PROPID_ID,
                make_str(m_core, L"aimp.desktop_lyric.toggle"));
            m_action->SetValueAsObject(AIMP_ACTION_PROPID_NAME,
                make_str(m_core, caption.c_str()));
            m_action->SetValueAsObject(AIMP_ACTION_PROPID_GROUPNAME,
                make_str(m_core, L"AIMP Desktop Lyric"));
            int hotkey = m_action_mgr->MakeHotkey(AIMP_ACTION_HOTKEY_MODIFIER_CTRL, L'D');
            m_action->SetValueAsInt32(AIMP_ACTION_PROPID_DEFAULTLOCALHOTKEY, hotkey);
            m_action->SetValueAsObject(AIMP_ACTION_PROPID_EVENT,
                static_cast<IAIMPActionEvent*>(this));
            m_core->RegisterExtension(IID_IAIMPServiceActionManager, m_action);
        }
    }

    // Register a checkable "Desktop Lyrics" item in the main player menu.
    IAIMPServiceMenuManager* menu_mgr = nullptr;
    if (SUCCEEDED(m_core->QueryInterface(IID_IAIMPServiceMenuManager, (void**)&menu_mgr))) {
        IAIMPMenuItem* parent = nullptr;
        if (SUCCEEDED(menu_mgr->GetBuiltIn(AIMP_MENUID_PLAYER_MAIN_FUNCTIONS, &parent))) {
            m_core->CreateObject(IID_IAIMPMenuItem, (void**)&m_menu_item);
            if (m_menu_item) {
                m_menu_item->SetValueAsObject(AIMP_MENUITEM_PROPID_ID,
                    make_str(m_core, L"aimp.desktop_lyric.toggle.menu"));
                UpdateMenuCaption();
                m_menu_item->SetValueAsInt32(AIMP_MENUITEM_PROPID_STYLE,
                    AIMP_MENUITEM_STYLE_CHECKBOX);
                m_menu_item->SetValueAsInt32(AIMP_MENUITEM_PROPID_CHECKED,
                    m_window && m_window->IsVisible() ? 1 : 0);
                m_menu_item->SetValueAsObject(AIMP_MENUITEM_PROPID_SHORTCUT,
                    make_str(m_core, L"Ctrl+D"));
                if (m_action)
                    m_menu_item->SetValueAsObject(AIMP_MENUITEM_PROPID_ACTION, m_action);
                else
                    m_menu_item->SetValueAsObject(AIMP_MENUITEM_PROPID_EVENT,
                        static_cast<IAIMPActionEvent*>(this));
                m_menu_item->SetValueAsObject(AIMP_MENUITEM_PROPID_PARENT, parent);
                m_core->RegisterExtension(IID_IAIMPServiceMenuManager, m_menu_item);
            }
            parent->Release();
        }
        menu_mgr->Release();
    }

    return S_OK;
}

HRESULT WINAPI AimpLyricPlugin::Finalize() {
    CancelLrcReload();
    if (m_hooked && m_dispatcher) {
        m_dispatcher->Unhook(this);
        m_hooked = false;
    }
    if (m_window) {
        m_window->Close();
        delete m_window;
        m_window = nullptr;
        m_window_created = false;
    }
    if (m_menu_item) { m_menu_item->Release(); m_menu_item = nullptr; }
    if (m_action)    { m_action->Release();    m_action    = nullptr; }
    if (m_action_mgr){ m_action_mgr->Release(); m_action_mgr = nullptr; }
    if (m_opt_svc)   { m_opt_svc->Release();   m_opt_svc   = nullptr; }
    if (m_mui)       { m_mui->Release();       m_mui       = nullptr; }
    if (m_threads)     { m_threads->Release();     m_threads     = nullptr; }
    if (m_config)      { m_config->Release();      m_config      = nullptr; }
    if (m_dispatcher)  { m_dispatcher->Release();  m_dispatcher  = nullptr; }
    if (m_lyrics_svc)  { m_lyrics_svc->Release();  m_lyrics_svc  = nullptr; }
    if (m_player)      { m_player->Release();      m_player      = nullptr; }
    if (m_core)        { m_core->Release();        m_core        = nullptr; }
    return S_OK;
}

void WINAPI AimpLyricPlugin::SystemNotification(int NotifyID, IUnknown* /*Data*/) {
    switch (NotifyID) {
    case AIMP_MSG_EVENT_LANGUAGE:
        UpdateMenuCaption();
        break;
    }
}

// ---------------------------------------------------------------------------
// IAIMPExternalSettingsDialog
// ---------------------------------------------------------------------------

void WINAPI AimpLyricPlugin::Show(HWND /*ParentWindow*/) {
    // The wrench icon in the plugin list jumps straight to our settings page.
    if (m_opt_svc && m_options_frame)
        m_opt_svc->FrameShow(m_options_frame, TRUE);
}

// ---------------------------------------------------------------------------
// Window helper
// ---------------------------------------------------------------------------

void AimpLyricPlugin::EnsureWindow() {
    if (m_window_created) return;
    m_window = new LyricsWindow();
    HDC screen = GetDC(nullptr);
    float scale = (float)GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
    ReleaseDC(nullptr, screen);
    if (!m_window->Create((int)(1125 * scale), (int)(120 * scale))) {
        delete m_window;
        m_window = nullptr;
        return;
    }
    LoadAimpConfig();
    if (m_player && m_window)
        m_window->SetPlaying(m_player->GetState() == AIMP_PLAYER_STATE_PLAYING);
    m_window->OnSettingsChanged = [this]() { SaveAimpConfig(); };
    m_window->OnSettingsRequested = [this]() {
        // Right-click menu "Settings..." opens the plugin page in AIMP's
        // options dialog (same as the wrench icon).
        if (m_opt_svc && m_options_frame)
            m_opt_svc->FrameShow(m_options_frame, TRUE);
    };
    m_window->OnPlayerCommand = [this](PlayerCommand cmd) {
        if (!m_dispatcher) return;
        switch (cmd) {
        case PlayerCommand::PlayPause:
            m_dispatcher->Send(AIMP_MSG_CMD_PLAYPAUSE, 0, nullptr);
            break;
        case PlayerCommand::Stop:
            m_dispatcher->Send(AIMP_MSG_CMD_STOP, 0, nullptr);
            break;
        case PlayerCommand::Prev:
            m_dispatcher->Send(AIMP_MSG_CMD_PREV, 0, nullptr);
            break;
        case PlayerCommand::Next:
            m_dispatcher->Send(AIMP_MSG_CMD_NEXT, 0, nullptr);
            break;
        case PlayerCommand::ShowMainWindow: {
            HWND hwnd = nullptr;
            m_dispatcher->Send(AIMP_MSG_PROPERTY_HWND, AIMP_MPH_MAINFORM, &hwnd);
            if (hwnd) {
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            }
            break;
        }
        }
    };
    m_window->OnLocalize = [this](const wchar_t* key, const wchar_t* fb) {
        return Tr(key, fb);
    };
    m_window->OnVisibilityChanged = [this]() {
        UpdateMenuChecked();
        SaveAimpConfig();   // remember Ctrl+D / menu / close toggles
    };
    m_window_created = true;
}

void AimpLyricPlugin::MaybeShowWin7PlatformUpdatePrompt() {
    if (!m_window || !m_window->NeedsWin7PlatformUpdate() ||
        m_suppress_win7_platform_update_prompt ||
        m_win7_platform_update_prompt_shown)
        return;
    m_win7_platform_update_prompt_shown = true;

    HWND owner = nullptr;
    if (m_dispatcher)
        m_dispatcher->Send(AIMP_MSG_PROPERTY_HWND, AIMP_MPH_MAINFORM, &owner);

    const std::wstring title = Tr(
        L"PlatformUpdateTitle", L"Windows 7 Platform Update");
    const std::wstring instruction = Tr(
        L"PlatformUpdateInstruction", L"Direct2D 1.1 is not available");
    const std::wstring content = Tr(
        L"PlatformUpdateContent",
        L"Desktop Lyrics has switched to the Direct2D 1.0 compatibility "
        L"renderer. Install the Platform Update for Windows 7 SP1 "
        L"(KB2670838) to enable the modern renderer and future soft-shadow "
        L"and glow effects.");
    const std::wstring open_button = Tr(
        L"PlatformUpdateOpen", L"Open Microsoft support page");
    const std::wstring later_button = Tr(
        L"PlatformUpdateLater", L"Not now");
    const std::wstring suppress_text = Tr(
        L"PlatformUpdateDontShow", L"Don't show this again");

    const TASKDIALOG_BUTTON buttons[] = {
        {1001, open_button.c_str()},
        {IDCANCEL, later_button.c_str()},
    };
    TASKDIALOGCONFIG config = {};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION |
                     TDF_POSITION_RELATIVE_TO_WINDOW |
                     TDF_SIZE_TO_CONTENT;
    config.pszWindowTitle = title.c_str();
    config.pszMainIcon = TD_WARNING_ICON;
    config.pszMainInstruction = instruction.c_str();
    config.pszContent = content.c_str();
    config.cButtons = ARRAYSIZE(buttons);
    config.pButtons = buttons;
    config.nDefaultButton = IDCANCEL;
    config.pszVerificationText = suppress_text.c_str();

    int selected_button = IDCANCEL;
    BOOL suppress = FALSE;
    const HRESULT hr = TaskDialogIndirect(&config, &selected_button, nullptr,
                                          &suppress);
    if (SUCCEEDED(hr) && suppress) {
        m_suppress_win7_platform_update_prompt = true;
        SaveAimpConfig();
    }
    if (SUCCEEDED(hr) && selected_button == 1001) {
        ShellExecuteW(owner, L"open",
            L"https://support.microsoft.com/topic/platform-update-for-windows-7-sp1-and-windows-server-2008-r2-sp1-d97da9ca-c15c-b21f-ebb0-838f7be8d9f6",
            nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// ---------------------------------------------------------------------------
// IAIMPMessageHook
// ---------------------------------------------------------------------------

void WINAPI AimpLyricPlugin::CoreMessage(LongWord AMessage, int AParam1,
                                          void* AParam2, HRESULT* /*AResult*/) {
    switch (AMessage) {
    case AIMP_MSG_EVENT_STREAM_START:
    case AIMP_MSG_EVENT_PLAYING_FILE_INFO:
        if (m_window && m_window->IsVisible())
            FetchLyrics();
        break;

    case AIMP_MSG_EVENT_PLAYER_UPDATE_POSITION_HR:
        if (m_window && m_window->IsVisible() && m_player) {
            double pos = 0;
            if (SUCCEEDED(m_player->GetPosition(&pos)))
                m_window->SetPosition((int)(pos * 1000.0));
        }
        CheckLrcReload();
        break;

    case AIMP_MSG_EVENT_PLAYER_STATE:
        if (m_window)
            m_window->SetPlaying(AParam1 == AIMP_PLAYER_STATE_PLAYING);
        break;

    case AIMP_MSG_EVENT_PROPERTY_VALUE:
        // Fires when the user changes the track position (progress bar drag):
        // AParam2 points to the new position in seconds. Re-anchor the pan
        // clock immediately; the sanity check in SetPosition is the backup.
        if (AParam1 == AIMP_MSG_PROPERTY_PLAYER_POSITION && AParam2 &&
            m_window && m_window->IsVisible()) {
            const float sec = *static_cast<const float*>(AParam2);
            m_window->SetPosition((int)(sec * 1000.0f), true);
        }
        break;

    case AIMP_MSG_EVENT_PLAYER_UPDATE_POSITION:   // ~1 Hz fallback clock
        CheckLrcReload();
        break;
    }
}

// ---------------------------------------------------------------------------
// AIMP Config persistence
// ---------------------------------------------------------------------------

static IAIMPString* make_str(IAIMPCore* core, const wchar_t* s) {
    IAIMPString* str = nullptr;
    if (SUCCEEDED(core->CreateObject(IID_IAIMPString, (void**)&str)))
        str->SetData((TChar*)s, (int)wcslen(s));
    return str;
}

std::wstring AimpLyricPlugin::Tr(const wchar_t* key, const wchar_t* fallback) {
    if (!m_mui) return fallback;
    std::wstring path = L"aimp.desktop.lyric\\";
    path += key;
    IAIMPString* p = make_str(m_core, path.c_str());
    IAIMPString* v = nullptr;
    std::wstring out;
    if (p && SUCCEEDED(m_mui->GetValue(p, &v)) && v) {
        out.assign(v->GetData(), v->GetLength());
        v->Release();
    }
    if (p) p->Release();
    return out.empty() ? std::wstring(fallback) : out;
}

void AimpLyricPlugin::UpdateMenuCaption() {
    std::wstring caption = Tr(L"MenuToggle", L"Desktop Lyrics");
    if (m_menu_item)
        m_menu_item->SetValueAsObject(AIMP_MENUITEM_PROPID_CAPTION,
                                      make_str(m_core, caption.c_str()));
    if (m_action)
        m_action->SetValueAsObject(AIMP_ACTION_PROPID_NAME,
                                   make_str(m_core, caption.c_str()));
}

void AimpLyricPlugin::UpdateMenuChecked() {
    if (m_menu_item)
        m_menu_item->SetValueAsInt32(AIMP_MENUITEM_PROPID_CHECKED,
            m_window && m_window->IsVisible() ? 1 : 0);
}

void AimpLyricPlugin::LoadAimpConfig() {
    if (!m_config || !m_window) return;
    auto rd_str = [&](const wchar_t* key, const wchar_t* def) {
        IAIMPString* k = make_str(m_core, key);
        IAIMPString* v = nullptr;
        if (SUCCEEDED(m_config->GetValueAsString(k, &v)) && v)
            return std::wstring(v->GetData(), v->GetLength());
        return std::wstring(def);
    };
    auto rd_flt = [&](const wchar_t* key, float def) {
        IAIMPString* k = make_str(m_core, key);
        double v = def;
        m_config->GetValueAsFloat(k, &v);
        return (float)v;
    };
    auto rd_int = [&](const wchar_t* key, int def) {
        IAIMPString* k = make_str(m_core, key);
        INT64 v = def;
        m_config->GetValueAsInt64(k, &v);
        return (int)v;
    };
    auto rd_clr = [&](const wchar_t* key, D2D1_COLOR_F def) -> D2D1_COLOR_F {
        IAIMPString* k = make_str(m_core, key);
        IAIMPString* v = nullptr;
        if (SUCCEEDED(m_config->GetValueAsString(k, &v)) && v) {
            // Stored as "RRGGBB" - parse channels directly to avoid
            // COLORREF's BGR layout (GetRValue/GetBValue would swap R/B).
            if (v->GetLength() >= 6) {
                const wchar_t* h = v->GetData();
                auto hex2 = [&](int off) -> float {
                    long val = wcstol(std::wstring(h + off, 2).c_str(), nullptr, 16);
                    return (float)(val & 0xFF) / 255.0f;
                };
                return {hex2(0), hex2(2), hex2(4), def.a};
            }
        }
        return def;
    };

    m_suppress_win7_platform_update_prompt =
        rd_int(L"Compatibility\\SuppressWin7PlatformUpdatePrompt", 0) != 0;

    LyricTheme t = m_window->GetTheme();   // copy, so SetTheme() can rebuild fonts
    t.font_name         = rd_str(L"Lyrics\\FontName", L"\u5FAE\u8F6F\u96C5\u9ED1");
    t.font_weight       = (DWRITE_FONT_WEIGHT)rd_int(L"Lyrics\\FontWeight", (int)DWRITE_FONT_WEIGHT_REGULAR);
    t.font_size_current = rd_flt(L"Lyrics\\FontSizeCurrent", 38.4f);
    t.font_size_normal  = rd_flt(L"Lyrics\\FontSizeNormal", 32.0f);
    t.visible_lines     = rd_int(L"Lyrics\\VisibleLines", 2);
    t.text_current      = rd_clr(L"Lyrics\\ColorCurrent", {0,1,1,1});
    t.text_next         = rd_clr(L"Lyrics\\ColorNext", {0.5019608f,1,1,1});
    t.text_current_end  = rd_clr(L"Lyrics\\ColorCurrentEnd", {1,0.5019608f,0.7529412f,1});
    t.text_next_end     = rd_clr(L"Lyrics\\ColorNextEnd", {1,0.6588235f,0.8274510f,1});
    t.outline           = rd_clr(L"Lyrics\\ColorOutline", {0,0,0,0.75f});
    t.outline_next      = rd_clr(L"Lyrics\\ColorOutlineNext", {0,0,0,0.75f});
    t.gradient_enabled  = rd_int(L"Lyrics\\GradientEnabled", 1) != 0;
    t.background_enabled = rd_int(L"Lyrics\\BackgroundEnabled", 0) != 0;
    t.background         = rd_clr(L"Lyrics\\BackgroundColor", {0,0,0,0.45f});
    t.line_fade_enabled  = rd_int(L"Lyrics\\LineFadeEnabled", 1) != 0;
    t.custom_text_current     = rd_clr(L"Lyrics\\CustomColorCurrent", {0,1,1,1});
    t.custom_text_next        = rd_clr(L"Lyrics\\CustomColorNext", {0.5019608f,1,1,1});
    t.custom_text_current_end = rd_clr(L"Lyrics\\CustomColorCurrentEnd", {1,0.5019608f,0.7529412f,1});
    t.custom_text_next_end    = rd_clr(L"Lyrics\\CustomColorNextEnd", {1,0.6588235f,0.8274510f,1});
    t.color_scheme      = rd_int(L"Lyrics\\ColorScheme", kLyricCustomIndex);
    if (t.color_scheme >= 0 && t.color_scheme < kLyricPresetCount) {
        // Preset scheme: both lines share the same gradient colors.
        const LyricColorPreset& p = kLyricColorPresets[t.color_scheme];
        t.text_current      = p.color1;
        t.text_next         = p.color1;
        t.text_current_end  = p.color2;
        t.text_next_end     = p.color2;
    }
    // Opacity is stored separately (alpha is not part of the RRGGBB string).
    float opacity = rd_flt(L"Lyrics\\Opacity", 1.0f);
    if (opacity < 0.1f) opacity = 0.1f;
    if (opacity > 1.0f) opacity = 1.0f;
    t.text_current.a = opacity;
    t.outline.a      = opacity * 0.75f;
    float opacity_next = rd_flt(L"Lyrics\\OpacityNext", 1.0f);
    if (opacity_next < 0.1f) opacity_next = 0.1f;
    if (opacity_next > 1.0f) opacity_next = 1.0f;
    t.text_next.a    = opacity_next;
    t.outline_next.a = opacity_next * 0.75f;
    t.text_current_end.a = t.text_current.a;
    t.text_next_end.a    = t.text_next.a;
    float background_opacity = rd_flt(L"Lyrics\\BackgroundOpacity", 0.45f);
    if (background_opacity < 0.0f) background_opacity = 0.0f;
    if (background_opacity > 1.0f) background_opacity = 1.0f;
    t.background.a = background_opacity;

    m_window->SetTheme(t);
    m_window->SetPinned(rd_int(L"Lyrics\\Pinned", 1) != 0);
    m_window->SetLocked(rd_int(L"Lyrics\\Locked", 0) != 0);
    m_window->SetShowTranslation(rd_int(L"Lyrics\\ShowTranslation", 0) != 0);
    // Restore the window's visibility (toggled via Ctrl+D / main menu).
    if (rd_int(L"Lyrics\\Visible", 1) != 0)
        m_window->Show();
}

void AimpLyricPlugin::SaveAimpConfig() {
    if (!m_config || !m_window) return;
    auto& t = m_window->GetTheme();
    auto wr_str = [&](const wchar_t* key, const std::wstring& val) {
        IAIMPString* k = make_str(m_core, key);
        IAIMPString* v = make_str(m_core, val.c_str());
        m_config->SetValueAsString(k, v);
    };
    auto wr_flt = [&](const wchar_t* key, float val) {
        IAIMPString* k = make_str(m_core, key);
        m_config->SetValueAsFloat(k, val);
    };
    auto wr_int = [&](const wchar_t* key, int val) {
        IAIMPString* k = make_str(m_core, key);
        m_config->SetValueAsInt64(k, val);
    };
    auto wr_clr = [&](const wchar_t* key, D2D1_COLOR_F c) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%02X%02X%02X",
                 (int)(c.r*255), (int)(c.g*255), (int)(c.b*255));
        wr_str(key, buf);
    };

    wr_str(L"Lyrics\\FontName",       t.font_name);
    wr_int(L"Lyrics\\FontWeight",     (int)t.font_weight);
    wr_flt(L"Lyrics\\FontSizeCurrent", t.font_size_current);
    wr_flt(L"Lyrics\\FontSizeNormal",  t.font_size_normal);
    wr_int(L"Lyrics\\VisibleLines",   t.visible_lines);
    wr_clr(L"Lyrics\\ColorCurrent",   t.text_current);
    wr_clr(L"Lyrics\\ColorNext",      t.text_next);
    wr_clr(L"Lyrics\\ColorCurrentEnd", t.text_current_end);
    wr_clr(L"Lyrics\\ColorNextEnd",    t.text_next_end);
    wr_clr(L"Lyrics\\ColorOutline",   t.outline);
    wr_clr(L"Lyrics\\ColorOutlineNext", t.outline_next);
    wr_int(L"Lyrics\\GradientEnabled", t.gradient_enabled ? 1 : 0);
    wr_int(L"Lyrics\\BackgroundEnabled", t.background_enabled ? 1 : 0);
    wr_clr(L"Lyrics\\BackgroundColor", t.background);
    wr_flt(L"Lyrics\\BackgroundOpacity", t.background.a);
    wr_int(L"Lyrics\\LineFadeEnabled", t.line_fade_enabled ? 1 : 0);
    wr_int(L"Lyrics\\ColorScheme",     t.color_scheme);
    // Keep a separate copy of the custom palette so presets can't destroy it.
    if (t.color_scheme == kLyricCustomIndex) {
        wr_clr(L"Lyrics\\CustomColorCurrent",     t.text_current);
        wr_clr(L"Lyrics\\CustomColorNext",        t.text_next);
        wr_clr(L"Lyrics\\CustomColorCurrentEnd",  t.text_current_end);
        wr_clr(L"Lyrics\\CustomColorNextEnd",     t.text_next_end);
    }
    wr_flt(L"Lyrics\\Opacity",        t.text_current.a);
    wr_flt(L"Lyrics\\OpacityNext",    t.text_next.a);
    wr_int(L"Lyrics\\Visible",        m_window->IsVisible() ? 1 : 0);
    wr_int(L"Lyrics\\Pinned",         m_window->IsPinned() ? 1 : 0);
    wr_int(L"Lyrics\\Locked",         m_window->IsLocked() ? 1 : 0);
    wr_int(L"Lyrics\\ShowTranslation", m_window->IsShowTranslation() ? 1 : 0);
    wr_int(L"Compatibility\\SuppressWin7PlatformUpdatePrompt",
           m_suppress_win7_platform_update_prompt ? 1 : 0);
}

// ---------------------------------------------------------------------------
// Lyrics fetching
// ---------------------------------------------------------------------------

static std::wstring read_aimp_str(IAIMPPropertyList* pl, int prop_id) {
    IAIMPString* s = nullptr;
    if (SUCCEEDED(pl->GetValueAsObject(prop_id, IID_IAIMPString, (void**)&s)) && s) {
        std::wstring r(s->GetData(), s->GetLength());
        s->Release();
        return r;
    }
    return L"";
}

static void show_no_lyrics(LyricsWindow* win, IAIMPFileInfo* fi) {
    if (!win || !fi) return;
    LyricData d;
    d.artist = read_aimp_str(fi, AIMP_FILEINFO_PROPID_ARTIST);
    d.title  = read_aimp_str(fi, AIMP_FILEINFO_PROPID_TITLE);
    win->SetLyrics(d);   // empty lines -> Render shows "Artist - Title"
}

// Splits unsynced text into lines, spaced 3 seconds apart.
static LyricData split_plain_text(const std::wstring& content) {
    LyricData data;
    std::wstring line;
    int t = 0;
    for (size_t i = 0; i <= content.size(); ++i) {
        if (i == content.size() || content[i] == L'\n') {
            // Trim each line: lyrics from external sources (e.g. AIMP's
            // service for CUE tracks) often carry trailing spaces that would
            // otherwise be rendered as-is.
            size_t b = 0, e = line.size();
            while (b < e && (line[b] == L' ' || line[b] == L'\t' || line[b] == L'\r')) ++b;
            while (e > b && (line[e - 1] == L' ' || line[e - 1] == L'\t' ||
                             line[e - 1] == L'\r')) --e;
            line = line.substr(b, e - b);
            if (!line.empty()) { data.lines.push_back({t, line}); t += 3000; }
            line.clear();
        } else if (content[i] != L'\r') {
            line += content[i];
        }
    }
    return data;
}

// Returns true if the content was applied to the window, false if there is
// no usable lyrics at all (the caller should then show the artist-title
// placeholder instead of leaving stale lyrics on screen).
static bool parse_and_apply(const std::wstring& content, int type, LyricsWindow* win) {
    if (!win || content.empty()) return false;

    LyricData data;
    ParseLRC(content, data);

    // Synced lyrics are only usable when they contain real timestamp tags.
    if (data.timed_lines > 0) {
        win->SetLyrics(data);
        return true;
    }
    // Unsynced/unknown text - show as plain lines.
    if (type != AIMP_LYRICS_TYPE_SYNCED) {
        data = split_plain_text(content);
        if (!data.lines.empty()) {
            win->SetLyrics(data);
            return true;
        }
    }
    return false;
}

// Returns 0 = no usable embedded lyrics, 1 = synced lyrics applied,
// 2 = embedded plain text available (used only if no synced source exists).
static int embedded_lyrics_state(const std::wstring& content, LyricsWindow* win,
                                 LyricData* out_plain) {
    if (!win || content.empty()) return 0;
    LyricData data;
    if (ParseLRC(content, data) && data.timed_lines > 0 && !data.lines.empty()) {
        win->SetLyrics(data);
        return 1;
    }
    *out_plain = split_plain_text(content);
    return out_plain->lines.empty() ? 0 : 2;
}

static int count_translations(const LyricData& d) {
    int n = 0;
    for (const auto& l : d.lines)
        if (!l.translation.empty()) ++n;
    return n;
}

// Debug-only log (append-only, %TEMP%\aimp_lyric_debug.log); compiled out
// of release builds so the shipped plugin never writes user data to disk.
#ifdef NDEBUG
static void LogLyric(const std::wstring&) {}
#else
static std::string dbg_utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(),
                                nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n,
                        nullptr, nullptr);
    return s;
}

static void LogLyric(const std::wstring& msg) {
    wchar_t tmp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, tmp)) return;
    const std::wstring path = std::wstring(tmp) + L"aimp_lyric_debug.log";
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t head[64];
    swprintf(head, 64, L"[%02u:%02u:%02u] ", st.wHour, st.wMinute, st.wSecond);
    const std::string out = dbg_utf8(head) + dbg_utf8(msg) + "\r\n";
    DWORD w = 0;
    WriteFile(h, out.c_str(), (DWORD)out.size(), &w, nullptr);
    CloseHandle(h);
}
#endif

void CALLBACK AimpLyricPlugin::OnLyricsReceived(IAIMPLyrics* Lyrics, void* UserData) {
    auto* self = static_cast<AimpLyricPlugin*>(UserData);
    if (!self || !self->m_window) return;

    bool applied = false;
    if (Lyrics) {
        IAIMPString* text = nullptr;
        int type = AIMP_LYRICS_TYPE_UNKNOWN;
        Lyrics->GetValueAsObject(AIMP_LYRICS_PROPID_TEXT, IID_IAIMPString, (void**)&text);
        Lyrics->GetValueAsInt32(AIMP_LYRICS_PROPID_TYPE, &type);
        if (text) {
            std::wstring content(text->GetData(), text->GetLength());
            text->Release();
            applied = parse_and_apply(content, type, self->m_window);
            LogLyric(L"service: callback type=" + std::to_wstring(type) +
                     L" chars=" + std::to_wstring(content.size()) +
                     L" applied=" + std::to_wstring(applied ? 1 : 0));
        }
    }

    // No usable lyrics from the service (e.g. a CUE track whose embedded
    // lyrics are empty for this song). Fall back to a local .lrc before
    // showing the artist-title placeholder, so a timed local LRC still wins
    // over empty CUE lyrics.
    if (!applied) {
        IAIMPFileInfo* fi = nullptr;
        if (self->m_player && SUCCEEDED(self->m_player->GetInfo(&fi)) && fi) {
            if (self->TryLoadLocalLrc(fi)) {
                fi->Release();
                return;
            }
            show_no_lyrics(self->m_window, fi);
            fi->Release();
            return;
        }
        // Cannot even get the track info - clear everything.
        self->m_window->SetLyrics(LyricData{});
    }
}

void AimpLyricPlugin::FetchLyrics() {
    if (!m_player) return;
    CancelLrcReload();

    IAIMPFileInfo* fi = nullptr;
    if (FAILED(m_player->GetInfo(&fi)) || !fi) {
        // Cannot get the current track - clear stale lyrics immediately.
        if (m_window) m_window->SetLyrics(LyricData{});
        return;
    }

    // Default state for this track: artist-title placeholder. Real lyrics
    // (if any) replace it below or via the async callback, so lyrics from
    // the previous song are never left on screen.
    show_no_lyrics(m_window, fi);

    // 1) Local .lrc has the highest priority (same path, .lrc extension, or
    // "Artist - Title.lrc"). It may not exist yet if an external plugin is
    // still downloading it, so failure starts a short background retry
    // schedule (see CheckLrcReload).
    if (TryLoadLocalLrc(fi)) {
        fi->Release();
        return;
    }

    // 2) Embedded lyrics (AIMP_FILEINFO_PROPID_LYRICS = 21). Synced lyrics
    // win immediately; plain text is demoted to a fallback below.
    std::wstring embedded_text;
    LyricData embedded_plain;
    {
        IAIMPString* embedded = nullptr;
        if (SUCCEEDED(fi->GetValueAsObject(21, IID_IAIMPString, (void**)&embedded)) && embedded) {
            embedded_text.assign(embedded->GetData(), embedded->GetLength());
            embedded->Release();
        }
    }
    const int emb_state = embedded_lyrics_state(embedded_text, m_window, &embedded_plain);
    if (emb_state == 1) {
        LogLyric(L"embedded: applied (synced)");
        fi->Release();
        ScheduleLrcReload();   // a late local .lrc still has priority
        return;
    }
    LogLyric(L"embedded: " + std::to_wstring(embedded_text.size()) +
             L" chars, not synced (kept as fallback)");

    // 3) Fallback: untimed embedded plain text (before the online service).
    if (emb_state == 2) {
        m_window->SetLyrics(embedded_plain);
        LogLyric(L"embedded: plain-text fallback applied, lines=" +
                 std::to_wstring(embedded_plain.lines.size()));
        fi->Release();
        ScheduleLrcReload();
        return;
    }

    // 4) Fallback: AIMP lyrics service
    if (m_lyrics_svc) {
        HRESULT hr = m_lyrics_svc->Get(fi, 0, OnLyricsReceived, this, nullptr);
        if (FAILED(hr)) show_no_lyrics(m_window, fi);   // placeholder already shown
        LogLyric(L"service: requested, hr=" + std::to_wstring((long)hr));
    }

    fi->Release();
    ScheduleLrcReload();
}

// Attempts to load a timed .lrc for the current track and apply it.
// Search order: same-name as the audio file first (e.g. "Disc 1.lrc" for
// "Disc 1.flac"), then the entry/track name formatted like the placeholder
// ("Artist - Title.lrc"). Returns true when usable timed lyrics were applied.
bool AimpLyricPlugin::TryLoadLocalLrc(IAIMPFileInfo* fi) {
    if (!fi || !m_window) return false;

    std::wstring audio_path, artist, title;
    IAIMPString* str = nullptr;
    if (SUCCEEDED(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_FILENAME,
                                       IID_IAIMPString, (void**)&str)) && str) {
        audio_path.assign(str->GetData(), str->GetLength());
        str->Release();
    }
    if (SUCCEEDED(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_ARTIST,
                                       IID_IAIMPString, (void**)&str)) && str) {
        artist.assign(str->GetData(), str->GetLength());
        str->Release();
    }
    if (SUCCEEDED(fi->GetValueAsObject(AIMP_FILEINFO_PROPID_TITLE,
                                       IID_IAIMPString, (void**)&str)) && str) {
        title.assign(str->GetData(), str->GetLength());
        str->Release();
    }

    std::vector<std::wstring> candidates;
    auto dot = audio_path.rfind(L'.');
    if (dot != std::wstring::npos)
        candidates.push_back(audio_path.substr(0, dot) + L".lrc");

    if (!artist.empty() && !title.empty()) {
        // Same directory as the audio file; entry name formatted like the
        // placeholder ("Artist - Title.lrc").
        auto slash = audio_path.find_last_of(L"\\/");
        std::wstring dir = slash == std::wstring::npos ? L"" : audio_path.substr(0, slash + 1);
        std::wstring base;
        base.reserve(artist.size() + title.size() + 3);
        base += artist;
        base += L" - ";
        base += title;
        for (auto& ch : base) {
            if (ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
                ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|')
                ch = L'_';
        }
        candidates.push_back(dir + base + L".lrc");
    }

    for (const auto& lrc_path : candidates) {
        HANDLE h = CreateFileW(lrc_path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            LogLyric(L"local-lrc: not found: " + lrc_path);
            continue;
        }
        DWORD size = GetFileSize(h, nullptr);
        if (size <= 0 || size >= 512 * 1024) {
            CloseHandle(h);
            continue;
        }
        std::string buf(size, '\0');
        DWORD read = 0;
        ReadFile(h, &buf[0], size, &read, nullptr);
        CloseHandle(h);
        LyricData data;
        // Only accept files with usable timestamp tags.
        if (ParseLRC(buf, data) && data.timed_lines > 0 && !data.lines.empty()) {
            LogLyric(L"local-lrc: " + lrc_path + L" applied, timed=" +
                     std::to_wstring(data.timed_lines) + L" lines=" +
                     std::to_wstring(data.lines.size()) + L" trans=" +
                     std::to_wstring(count_translations(data)));
            m_window->SetLyrics(data);
            return true;
        }
        LogLyric(L"local-lrc: " + lrc_path + L" read but not timed");
    }
    return false;
}

// Starts the late-.lrc retry schedule (5 attempts at growing delays).
void AimpLyricPlugin::ScheduleLrcReload() {
    if (!m_window || !m_window->IsVisible()) return;
    m_lrc_reload_pending = true;
    m_lrc_reload_step    = 0;
    m_lrc_reload_start_tick = GetTickCount64();
}

void AimpLyricPlugin::CancelLrcReload() {
    m_lrc_reload_pending = false;
    m_lrc_reload_step    = 0;
}

// Called from CoreMessage position updates; retries the local .lrc at the
// requested intervals: 250, 500, 750, 2000, 5000 ms (5 attempts total).
void AimpLyricPlugin::CheckLrcReload() {
    if (!m_lrc_reload_pending || !m_window || !m_player) return;
    static const ULONGLONG kDelays[5] = {250, 500, 750, 2000, 5000};
    ULONGLONG target = 0;
    for (int i = 0; i <= m_lrc_reload_step; ++i) target += kDelays[i];
    if (GetTickCount64() - m_lrc_reload_start_tick < target) return;

    IAIMPFileInfo* fi = nullptr;
    bool applied = false;
    if (SUCCEEDED(m_player->GetInfo(&fi)) && fi) {
        applied = TryLoadLocalLrc(fi);
        fi->Release();
    }
    if (applied) {
        CancelLrcReload();
        return;
    }
    if (++m_lrc_reload_step >= 5)
        CancelLrcReload();
}

// ---------------------------------------------------------------------------
// IAIMPActionEvent
// ---------------------------------------------------------------------------

void WINAPI AimpLyricPlugin::OnExecute(IUnknown* /*Data*/) {
    EnsureWindow();
    if (!m_window) return;

    if (m_window->IsVisible()) {
        m_window->Hide();
    } else {
        m_window->Show();
        FetchLyrics();
    }
    UpdateMenuChecked();
}

// ---------------------------------------------------------------------------
// Destructor
// ---------------------------------------------------------------------------

AimpLyricPlugin::~AimpLyricPlugin() {
    Finalize();
}

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------

extern "C" __declspec(dllexport)
HRESULT WINAPI AIMPPluginGetHeader(IAIMPPlugin** Header) {
    if (!Header) return E_POINTER;
    *Header = new AimpLyricPlugin();
    return *Header ? S_OK : E_OUTOFMEMORY;
}
