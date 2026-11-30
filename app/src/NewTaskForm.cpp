#include "NewTaskForm.h"

#include "ChildControls.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"

#include <commctrl.h>
#include <windowsx.h>

namespace xournal::app
{
    namespace
    {
        std::wstring TextOf(HWND control)
        {
            int length = GetWindowTextLengthW(control);
            std::wstring value(static_cast<size_t>(length) + 1, L'\0');
            GetWindowTextW(control, value.data(), length + 1);
            value.resize(static_cast<size_t>(length));
            return value;
        }
    }

    void NewTaskForm::UpdateFonts()
    {
        for (HWND control : { text, categoryLabel, category, hasDue, due, linkPage, addButton }) ChildControls::UseMessageFont(control);
    }

    NewTaskForm::NewTaskForm(HWND parent, int firstId) : addId(firstId + 3), hasDueId(firstId + 4)
    {
        text = ChildControls::Create(parent, WC_EDITW, L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, firstId);
        Edit_SetCueBannerTextFocused(text, L"Neue Aufgabe (Eingabe fügt hinzu)", TRUE);
        categoryLabel = ChildControls::Create(parent, WC_STATICW, L"Kategorie:", SS_CENTERIMAGE, firstId + 5);
        category = ChildControls::Create(parent, WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL,
            firstId + 6);
        if (!ComboBox_SetCueBannerText(category, L"Keine")) LogError("CB_SETCUEBANNER (new task category) failed");
        hasDue = ChildControls::Create(parent, WC_BUTTONW, L"Fällig am:", WS_TABSTOP | BS_AUTOCHECKBOX, hasDueId);
        due = ChildControls::Create(parent, DATETIMEPICK_CLASSW, L"", WS_TABSTOP | DTS_SHORTDATEFORMAT, firstId + 1);
        linkPage = ChildControls::Create(parent, WC_BUTTONW, L"Mit dieser Seite verknüpfen", WS_TABSTOP | BS_AUTOCHECKBOX, firstId + 2);
        addButton = ChildControls::Create(parent, WC_BUTTONW, L"Hinzufügen", WS_TABSTOP | BS_PUSHBUTTON, addId);
        UpdateDueEnabled();
        if (!SetWindowSubclass(text, EditProc, 0, reinterpret_cast<DWORD_PTR>(this)))
            ThrowHr("SetWindowSubclass (new task)", E_FAIL);
    }

    NewTaskForm::~NewTaskForm()
    {
        if (IsWindow(text) && !RemoveWindowSubclass(text, EditProc, 0))
            LogError("RemoveWindowSubclass (new task) failed");
    }

    int NewTaskForm::Layout(int left, int top, int width, int dpi)
    {
        auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
        // Windows' sizes: text boxes and buttons 23 DIP high, 7 DIP between related controls.
        int y = top, height = px(23), gap = px(7);
        MoveWindow(text, left, y, width, height, TRUE);
        y += height + gap;
        int labelWidth = px(84), addWidth = px(84);
        MoveWindow(categoryLabel, left, y, labelWidth, height, TRUE);
        // A drop-down combo box's height includes its list (comctl32 sizes the closed box by its font).
        MoveWindow(category, left + labelWidth, y, width - labelWidth, px(200), TRUE);
        y += height + gap;
        MoveWindow(hasDue, left, y, labelWidth, height, TRUE);
        MoveWindow(due, left + labelWidth, y, width - labelWidth - addWidth - gap, height, TRUE);
        MoveWindow(addButton, left + width - addWidth, y, addWidth, height, TRUE);
        y += height + gap;
        MoveWindow(linkPage, left, y, width, px(20), TRUE);
        return y + px(20) + px(10);
    }

    void NewTaskForm::Show(bool shown)
    {
        for (HWND control : { text, categoryLabel, category, hasDue, due, linkPage, addButton })
        {
            ShowWindow(control, shown ? SW_SHOW : SW_HIDE);
        }
    }

    void NewTaskForm::EnableLink(bool enabled)
    {
        EnableWindow(linkPage, enabled);
        if (!enabled) Button_SetCheck(linkPage, BST_UNCHECKED);
    }

    void NewTaskForm::SetCategories(std::vector<std::wstring> const& categories)
    {
        if (categories == offered) return; // refilling would clear what is being typed
        std::wstring typed = TextOf(category);
        ComboBox_ResetContent(category);
        for (auto const& name : categories)
        {
            int index = ComboBox_AddString(category, name.c_str());
            if (index == CB_ERR || index == CB_ERRSPACE) ThrowHr("CB_ADDSTRING (task categories)", E_FAIL);
        }
        offered = categories;
        SetWindowTextW(category, typed.c_str());
    }

    void NewTaskForm::UpdateDueEnabled()
    {
        EnableWindow(due, Button_GetCheck(hasDue) == BST_CHECKED);
    }

    NewTaskForm::Entry NewTaskForm::Read() const
    {
        Entry entry;
        entry.text = TextOf(text);
        entry.category = TodoTxt::CategoryName(TextOf(category));
        if (Button_GetCheck(hasDue) == BST_CHECKED)
        {
            SYSTEMTIME chosen{};
            if (DateTime_GetSystemtime(due, &chosen) != GDT_VALID) ThrowHr("DTM_GETSYSTEMTIME (new task)", E_FAIL);
            entry.due = Date{ chosen.wYear, chosen.wMonth, chosen.wDay };
        }
        entry.linkPage = Button_GetCheck(linkPage) == BST_CHECKED;
        return entry;
    }

    void NewTaskForm::Clear()
    {
        SetWindowTextW(text, L"");
        SYSTEMTIME today{};
        GetLocalTime(&today);
        if (!DateTime_SetSystemtime(due, GDT_VALID, &today)) LogError("DTM_SETSYSTEMTIME (reset new task date) failed");
        Button_SetCheck(hasDue, BST_UNCHECKED);
        UpdateDueEnabled();
        Button_SetCheck(linkPage, BST_UNCHECKED);
    }

    bool NewTaskForm::OnCommand(int id)
    {
        if (id == hasDueId)
        {
            UpdateDueEnabled();
            return true;
        }
        if (id != addId)
        {
            return false;
        }
        if (submitted) submitted();
        return true;
    }

    LRESULT CALLBACK NewTaskForm::EditProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
    {
        // Enter in the text box adds the task (a single-line edit would only beep).
        if (message == WM_KEYDOWN && wp == VK_RETURN)
        {
            auto* form = reinterpret_cast<NewTaskForm*>(data);
            try
            {
                if (form->submitted) form->submitted();
            }
            catch (...)
            {
                LogException("tasks: add");
            }
            return 0;
        }
        if (message == WM_CHAR && wp == L'\r')
        {
            return 0;
        }
        return DefSubclassProc(hwnd, message, wp, lp);
    }
}
