#pragma once

// The tab strip above the document: one tab per open document, as in an IDE (comctl32 tab control, Windows' own look).
// It only shows what the session says and reports what the user asks: a tab chosen, closed (its x, middle click,
// context menu). It holds no document logic.
// The x is the tab's image (the control's image list; a tab control has no close button of its own): the control puts
// it before the name and reports a click on it with TCHT_ONITEMICON. A press and release on the same x closes the tab
// without selecting it first.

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
        explicit TabStrip(HWND parent);
        ~TabStrip();
        TabStrip(TabStrip const&) = delete;
        TabStrip& operator=(TabStrip const&) = delete;

        HWND Window() const { return strip; }
        /// The height the strip needs (the tabs' row; tabs that do not fit scroll with the control's own arrows).
        int Height() const;
        /// Shows `tabs` with `active` selected; only what differs is changed.
        void Set(std::vector<TabEntry> const& tabs, int active);
        /// WM_NOTIFY from the strip; true when handled (result in `result`).
        bool OnNotify(NMHDR const& header, LRESULT& result);
        /// The x in the color of the tabs' text.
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
        /// The tab whose x is at a point of the strip; -1: none.
        int CloseAt(POINT point) const;

        HWND strip = nullptr;
        std::vector<TabEntry> shown;
        std::wstring tipText;
        std::unique_ptr<std::remove_pointer_t<HIMAGELIST>, decltype(&ImageList_Destroy)> images{ nullptr, ImageList_Destroy };
        bool darkMode = false;
        int closePressed = -1; // the tab whose x the left button went down on
    };
}
