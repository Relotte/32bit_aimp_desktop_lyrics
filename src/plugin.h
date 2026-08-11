#pragma once

#define NOMINMAX
#include <windows.h>
#include <unknwn.h>

#include "apiActions.h"
#include "apiCore.h"
#include "apiFileManager.h"
#include "apiGUI.h"
#include "apiLyrics.h"
#include "apiMenu.h"
#include "apiMessages.h"
#include "apiMUI.h"
#include "apiOptions.h"
#include "apiPlayer.h"
#include "apiPlugin.h"
#include "apiThreading.h"

#include "lyrics_window.h"

class OptionsFrame;

class AimpLyricPlugin : public IAIMPPlugin,
                        public IAIMPExternalSettingsDialog,
                        public IAIMPMessageHook,
                        public IAIMPActionEvent {
public:
    // IUnknown
    HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override;
    ULONG   WINAPI AddRef() override;
    ULONG   WINAPI Release() override;

    // IAIMPPlugin
    TChar*   WINAPI InfoGet(int Index) override;
    LongWord WINAPI InfoGetCategories() override;
    HRESULT  WINAPI Initialize(IAIMPCore* Core) override;
    HRESULT  WINAPI Finalize() override;
    void     WINAPI SystemNotification(int NotifyID, IUnknown* Data) override;

    // IAIMPExternalSettingsDialog
    void WINAPI Show(HWND ParentWindow) override;

    // IAIMPMessageHook
    void WINAPI CoreMessage(LongWord AMessage, int AParam1, void* AParam2, HRESULT* AResult) override;

    // IAIMPActionEvent
    void WINAPI OnExecute(IUnknown* Data) override;

    // Re-reads all settings from the AIMP config into the lyrics window.
    // Public so the options frame can refresh itself when opened.
    void LoadAimpConfig();

private:
    ~AimpLyricPlugin();

    void EnsureWindow();
    void FetchLyrics();
    // Local .lrc retry: an external plugin may drop a same-named file within
    // a few seconds of playback start, so re-check it at growing intervals.
    bool TryLoadLocalLrc(IAIMPFileInfo* fi);
    void ScheduleLrcReload();
    void CancelLrcReload();
    void CheckLrcReload();
    void SaveAimpConfig();
    void MaybeShowWin7PlatformUpdatePrompt();
    // Reads a translated string from the merged localization.
    std::wstring Tr(const wchar_t* key, const wchar_t* fallback);
    void UpdateMenuCaption();
    void UpdateMenuChecked();
    static void CALLBACK OnLyricsReceived(IAIMPLyrics* Lyrics, void* UserData);

    LONG       m_ref = 1;
    IAIMPCore* m_core = nullptr;

    // AIMP services
    IAIMPServicePlayer*            m_player  = nullptr;
    IAIMPServiceLyrics*            m_lyrics_svc = nullptr;
    IAIMPServiceMessageDispatcher* m_dispatcher = nullptr;
    IAIMPServiceThreads*           m_threads = nullptr;
    IAIMPServiceConfig*            m_config  = nullptr;
    IAIMPServiceMUI*               m_mui     = nullptr;
    IAIMPServiceActionManager*     m_action_mgr = nullptr;
    IAIMPServiceOptionsDialog*     m_opt_svc  = nullptr;
    IAIMPAction*                   m_action   = nullptr;
    IAIMPMenuItem*                 m_menu_item = nullptr;
    OptionsFrame*                  m_options_frame = nullptr;

    LyricsWindow* m_window = nullptr;
    bool          m_window_created = false;
    bool          m_hooked = false;
    bool          m_menu_checked = false;
    bool          m_suppress_win7_platform_update_prompt = false;
    bool          m_win7_platform_update_prompt_shown = false;
    // Late .lrc retry state (driven from CoreMessage position updates).
    bool       m_lrc_reload_pending = false;
    int        m_lrc_reload_step    = 0;
    ULONGLONG  m_lrc_reload_start_tick = 0;
};
