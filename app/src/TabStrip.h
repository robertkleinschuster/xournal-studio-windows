#pragma once

// The tab strip above the document: one tab per open document, as in an IDE (comctl32 tab control, Windows' own look),
// and before it one close button (a one-button comctl32 toolbar) that closes the shown tab - always at the same place,
// left of the tabs (user, 2026-12-02: instead of an x on every tab; a tab control has no close buttons of its own).
// It only shows what the session says and reports what the user asks: a tab chosen, closed (middle click, context
// menu; the button sends the window its close command). It holds no document logic.

#include <windows.h>
#include <commctrl.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace xournal::app
{
    struct TabEntry
    {
        std::wstring name;
        std::wstring tip; // the full path (empty: none)
        bool modified = false;
    };

    class TabStrip
    {
    public:
        /// `closeCommand`: the WM_COMMAND id the close button sends to `parent` (closing the shown tab).
        TabStrip(HWND parent, int closeCommand);
        ~TabStrip();
        TabStrip(TabStrip const&) = delete;
        TabStrip& operator=(TabStrip const&) = delete;

        /// The height the strip needs (the tabs' row; tabs that do not fit scroll with the control's own arrows).
        int Height() const;
        /// Places the close button and the tabs in this area of the parent.
        void Place(int x, int y, int width, int height);
        /// Shows `tabs` with `active` selected; only what differs is changed.
        void Set(std::vector<TabEntry> const& tabs, int active);
        /// WM_NOTIFY from the strip or its button; true when handled (result in `result`).
        bool OnNotify(NMHDR const& header, LRESULT& result);
        /// The close button in the colors of the window.
        void SetDarkMode(bool dark);

        std::function<void(int)> chosen;
        std::function<void(int)> closeRequested;
        std::function<void(int)> closeOthersRequested;
        /// The strip's height may have changed (its first tab appeared, the font follows the monitor): lay out again.
        std::function<void()> heightChanged;

    private:
        static LRESULT CALLBACK SubclassProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
        void ShowMenu(int tab);
        void UpdateImages();
        SIZE ButtonSize() const;

        HWND strip = nullptr;
        HWND closeBar = nullptr;
        int closeCommand;
        std::vector<TabEntry> shown;
        std::wstring tipText;
        std::unique_ptr<std::remove_pointer_t<HIMAGELIST>, decltype(&ImageList_Destroy)> images{ nullptr, ImageList_Destroy };
        bool darkMode = false;
    };
}
