#include "TabStrip.h"

#include "ChildControls.h"
#include "DarkColors.h"

#include "inkpages/Toolbar.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"

#include <windowsx.h>

#include <algorithm>
#include <utility>

namespace xournal::app
{
    namespace
    {
        constexpr UINT_PTR SubclassId = 1;
        constexpr UINT CloseCommand = 1, CloseOthersCommand = 2;
        constexpr int CloseBarId = 0x7AB1; // the toolbar's control id (its button sends the close command)
        constexpr wchar_t CloseGlyph = 0xE711; // Segoe Fluent Icons: Cancel
        constexpr int CloseSizeDip = 16;

        std::wstring Label(TabEntry const& tab)
        {
            std::wstring text = tab.modified ? L"• " + tab.name : tab.name;
            std::wstring escaped; // the control reads '&' as an access key
            for (wchar_t c : text)
            {
                escaped += c;
                if (c == L'&') escaped += L'&';
            }
            return escaped;
        }
    }

    TabStrip::TabStrip(HWND parent, int closeCommand) : closeCommand(closeCommand)
    {
        strip = ChildControls::Create(parent, WC_TABCONTROLW, L"", WS_CLIPSIBLINGS | TCS_TOOLTIPS | TCS_FOCUSNEVER, 0);
        ChildControls::UseMessageFont(strip);
        if (!SetWindowSubclass(strip, SubclassProc, SubclassId, reinterpret_cast<DWORD_PTR>(this)))
            ThrowLastError("SetWindowSubclass (tab strip)");
        // The button's text is its name for UI Automation and, not shown (mixed buttons), its tooltip.
        closeBar = ChildControls::Create(parent, TOOLBARCLASSNAMEW, L"Tab", WS_CLIPSIBLINGS | TBSTYLE_FLAT | TBSTYLE_LIST |
            TBSTYLE_TOOLTIPS | CCS_NODIVIDER | CCS_NORESIZE | CCS_NOPARENTALIGN, CloseBarId);
        SendMessageW(closeBar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
        SendMessageW(closeBar, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_MIXEDBUTTONS);
        TBBUTTON button{};
        button.iBitmap = 0;
        button.idCommand = closeCommand;
        button.fsState = 0; // enabled once there is a tab
        button.fsStyle = BTNS_BUTTON | BTNS_AUTOSIZE;
        button.iString = reinterpret_cast<INT_PTR>(L"Tab schlie\u00DFen (Strg+W)");
        if (!SendMessageW(closeBar, TB_ADDBUTTONSW, 1, reinterpret_cast<LPARAM>(&button)))
            ThrowHr("TB_ADDBUTTONS (tab strip)", E_FAIL);
        UpdateImages();
    }

    void TabStrip::UpdateImages()
    {
        int size = MulDiv(CloseSizeDip, static_cast<int>(GetDpiForWindow(strip)), 96);
        std::unique_ptr<std::remove_pointer_t<HIMAGELIST>, decltype(&ImageList_Destroy)> next(
            ImageList_Create(size, size, ILC_COLOR32, 1, 0), ImageList_Destroy);
        if (!next) ThrowHr("ImageList_Create (tab strip)", E_FAIL);
        HBITMAP bitmap = inkpages::CreateFluentGlyphBitmap(CloseGlyph, darkMode ? DarkColors::Text : GetSysColor(COLOR_BTNTEXT), size);
        if (!bitmap) ThrowHr("CreateFluentGlyphBitmap (tab strip)", E_FAIL);
        int index = ImageList_Add(next.get(), bitmap, nullptr);
        if (!DeleteObject(bitmap)) LogError("DeleteObject (tab strip bitmap) failed");
        if (index < 0) ThrowHr("ImageList_Add (tab strip)", E_FAIL);
        SendMessageW(closeBar, TB_SETBITMAPSIZE, 0, MAKELPARAM(size, size));
        SendMessageW(closeBar, TB_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(next.get()));
        SendMessageW(closeBar, TB_AUTOSIZE, 0, 0);
        images = std::move(next); // the toolbar does not own its list: the old one goes here
        if (!InvalidateRect(closeBar, nullptr, TRUE)) LogError("InvalidateRect (tab strip close button)");
    }

    SIZE TabStrip::ButtonSize() const
    {
        RECT item{};
        if (!SendMessageW(closeBar, TB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&item)))
            ThrowHr("TB_GETITEMRECT (tab strip)", E_FAIL);
        return { item.right, item.bottom };
    }

    void TabStrip::Place(int x, int y, int width, int height)
    {
        int button = std::min<int>(ButtonSize().cx, width);
        if (!MoveWindow(closeBar, x, y, button, height, TRUE)) LogError("MoveWindow (tab strip close button)");
        if (!MoveWindow(strip, x + button, y, width - button, height, TRUE)) LogError("MoveWindow (tab strip)");
    }

    void TabStrip::SetDarkMode(bool dark)
    {
        if (darkMode == dark) return;
        darkMode = dark;
        UpdateImages();
        if (heightChanged) heightChanged();
    }

    TabStrip::~TabStrip()
    {
        if (closeBar && IsWindow(closeBar)) SendMessageW(closeBar, TB_SETIMAGELIST, 0, 0);
        if (strip && IsWindow(strip) && !RemoveWindowSubclass(strip, SubclassProc, SubclassId))
            LogError("RemoveWindowSubclass (tab strip)");
    }

    int TabStrip::Height() const
    {
        RECT rc{ 0, 0, 100, 0 };
        TabCtrl_AdjustRect(strip, TRUE, &rc); // the display area of an empty rectangle: its height is the strip's
        return std::max<int>(rc.bottom - rc.top, ButtonSize().cy);
    }

    void TabStrip::Set(std::vector<TabEntry> const& tabs, int active)
    {
        bool same = tabs.size() == shown.size();
        for (size_t i = 0; same && i < tabs.size(); ++i)
            same = tabs[i].name == shown[i].name && tabs[i].modified == shown[i].modified && tabs[i].tip == shown[i].tip;
        if (!same)
        {
            ChildControls::BatchRedraw batch(strip);
            if (tabs.size() != shown.size())
            {
                if (!TabCtrl_DeleteAllItems(strip)) ThrowHr("TCM_DELETEALLITEMS", E_FAIL);
                for (size_t i = 0; i < tabs.size(); ++i)
                {
                    TCITEMW item{ TCIF_TEXT };
                    item.pszText = const_cast<LPWSTR>(L"");
                    if (TabCtrl_InsertItem(strip, static_cast<int>(i), &item) == -1) ThrowHr("TCM_INSERTITEM", E_FAIL);
                }
            }
            for (size_t i = 0; i < tabs.size(); ++i)
            {
                std::wstring label = Label(tabs[i]);
                TCITEMW item{ TCIF_TEXT };
                item.pszText = label.data();
                if (!TabCtrl_SetItem(strip, static_cast<int>(i), &item)) ThrowHr("TCM_SETITEM", E_FAIL);
            }
            shown = tabs;
            SendMessageW(closeBar, TB_ENABLEBUTTON, closeCommand, MAKELPARAM(!tabs.empty(), 0));
            if (heightChanged) heightChanged(); // the row is as high as its tabs
        }
        if (TabCtrl_GetCurSel(strip) != active) TabCtrl_SetCurSel(strip, active);
    }

    bool TabStrip::OnNotify(NMHDR const& header, LRESULT& result)
    {
        if (header.hwndFrom == closeBar)
        {
            // Dark: the toolbar's own custom draw colors (as the panes' toolbars).
            if (!darkMode || header.code != NM_CUSTOMDRAW) return false;
            auto& draw = const_cast<NMTBCUSTOMDRAW&>(reinterpret_cast<NMTBCUSTOMDRAW const&>(header));
            result = CDRF_DODEFAULT;
            if (draw.nmcd.dwDrawStage == CDDS_PREPAINT)
            {
                SetDCBrushColor(draw.nmcd.hdc, DarkColors::Background);
                if (!FillRect(draw.nmcd.hdc, &draw.nmcd.rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH))))
                    LogError("FillRect (dark tab strip close button)");
                result = CDRF_NOTIFYITEMDRAW;
            }
            else if (draw.nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
            {
                draw.clrHighlightHotTrack = DarkColors::Selected;
                result = TBCDRF_USECDCOLORS | TBCDRF_HILITEHOTTRACK;
            }
            return true;
        }
        if (header.hwndFrom != strip && header.hwndFrom != reinterpret_cast<HWND>(TabCtrl_GetToolTips(strip))) return false;
        result = 0;
        switch (header.code)
        {
        case TCN_SELCHANGE:
            if (chosen) chosen(TabCtrl_GetCurSel(strip));
            return true;
        case NM_RCLICK:
        {
            POINT p;
            GetCursorPos(&p);
            TCHITTESTINFO hit{ p, 0 };
            ScreenToClient(strip, &hit.pt);
            int tab = TabCtrl_HitTest(strip, &hit);
            if (tab >= 0) ShowMenu(tab);
            return true;
        }
        case TTN_GETDISPINFOW:
        {
            auto& info = *reinterpret_cast<NMTTDISPINFOW*>(const_cast<NMHDR*>(&header));
            size_t tab = static_cast<size_t>(info.hdr.idFrom);
            if (tab < shown.size())
            {
                tipText = shown[tab].tip.empty() ? shown[tab].name : shown[tab].tip;
                info.lpszText = tipText.data();
            }
            return true;
        }
        }
        return false;
    }

    void TabStrip::ShowMenu(int tab)
    {
        HMENU menu = CreatePopupMenu();
        if (!menu) ThrowLastError("CreatePopupMenu (tab)");
        AppendMenuW(menu, MF_STRING, CloseCommand, L"&Schließen");
        AppendMenuW(menu, MF_STRING | (shown.size() > 1 ? MF_ENABLED : MF_GRAYED), CloseOthersCommand,
            L"&Andere schließen");
        POINT p;
        GetCursorPos(&p);
        UINT command = static_cast<UINT>(TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, GetParent(strip), nullptr));
        if (!DestroyMenu(menu)) LogError("DestroyMenu (tab menu)");
        // After the menu is gone: closing may open a question.
        if (command == CloseCommand && closeRequested) closeRequested(tab);
        if (command == CloseOthersCommand && closeOthersRequested) closeOthersRequested(tab);
    }

    LRESULT CALLBACK TabStrip::SubclassProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
    {
        auto* self = reinterpret_cast<TabStrip*>(data);
        if (message == WM_MBUTTONUP)
        {
            // A middle click closes the tab under the pointer, as in browsers and IDEs.
            TCHITTESTINFO hit{ { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }, 0 };
            int tab = TabCtrl_HitTest(hwnd, &hit);
            if (tab >= 0 && self->closeRequested) self->closeRequested(tab);
            return 0;
        }
        if (message == WM_DPICHANGED_AFTERPARENT)
        {
            LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
            ChildControls::UseMessageFont(hwnd);
            self->UpdateImages();
            if (self->heightChanged) self->heightChanged();
            return result;
        }
        if (message == WM_NCDESTROY) RemoveWindowSubclass(hwnd, SubclassProc, SubclassId);
        return DefSubclassProc(hwnd, message, wp, lp);
    }
}
