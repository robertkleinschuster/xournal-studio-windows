#include "NewTaskForm.h"

#include "ChildControls.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>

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
        for (HWND control : { text, projectLabel, project, hasDue, due, linkPage, addButton }) ChildControls::UseMessageFont(control);
    }

    NewTaskForm::NewTaskForm(HWND parent, int firstId, bool link) : addId(firstId + 3), hasDueId(firstId + 4), offersLink(link)
    {
        text = ChildControls::Create(parent, WC_EDITW, L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, firstId);
        Edit_SetCueBannerTextFocused(text, L"Neue Aufgabe (Eingabe fügt hinzu)", TRUE);
        projectLabel = ChildControls::Create(parent, WC_STATICW, L"Projekt:", SS_CENTERIMAGE, firstId + 5);
        project = ChildControls::Create(parent, WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL,
            firstId + 6);
        if (!ComboBox_SetCueBannerText(project, L"Keines")) LogError("CB_SETCUEBANNER (new task project) failed");
        hasDue = ChildControls::Create(parent, WC_BUTTONW, L"Fällig am:", WS_TABSTOP | BS_AUTOCHECKBOX, hasDueId);
        due = ChildControls::Create(parent, DATETIMEPICK_CLASSW, L"", WS_TABSTOP | DTS_SHORTDATEFORMAT, firstId + 1);
        linkPage = ChildControls::Create(parent, WC_BUTTONW, L"Mit dieser Seite verknüpfen", WS_TABSTOP | BS_AUTOCHECKBOX, firstId + 2);
        if (!offersLink) ShowWindow(linkPage, SW_HIDE);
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
        // Windows' sizes: text boxes and buttons 23 DIP high, 7 DIP between related controls; a check box's text starts
        // about 20 DIP after its left edge.
        int y = top, height = px(23), gap = px(7), addWidth = px(84);
        int projectLabelWidth = ChildControls::TextWidth(projectLabel) + gap;
        int dueWidth = ChildControls::TextWidth(hasDue) + px(24), pickerWidth = px(110), projectWidth = px(150);
        // A drop-down combo box's height includes its list (comctl32 sizes the closed box by its font).
        auto projectAndDue = [&](int x, int row)
        {
            MoveWindow(projectLabel, x, row, projectLabelWidth, height, TRUE);
            x += projectLabelWidth;
            MoveWindow(project, x, row, projectWidth, px(200), TRUE);
            x += projectWidth + 2 * gap;
            MoveWindow(hasDue, x, row, dueWidth, height, TRUE);
            MoveWindow(due, x + dueWidth, row, pickerWidth, height, TRUE);
        };
        int fieldsWidth = projectLabelWidth + projectWidth + 2 * gap + dueWidth + pickerWidth;
        int bottom = 0;
        if (width >= fieldsWidth + px(240) + 3 * gap + addWidth)
        {
            // One row: the title takes what the others leave.
            int textWidth = width - fieldsWidth - 3 * gap - addWidth;
            MoveWindow(text, left, y, textWidth, height, TRUE);
            projectAndDue(left + textWidth + 2 * gap, y);
            MoveWindow(addButton, left + width - addWidth, y, addWidth, height, TRUE);
            bottom = y + height;
        }
        else if (width >= fieldsWidth)
        {
            // The title and Hinzufügen, below them the project and the date.
            MoveWindow(text, left, y, width - addWidth - gap, height, TRUE);
            MoveWindow(addButton, left + width - addWidth, y, addWidth, height, TRUE);
            y += height + gap;
            projectAndDue(left, y);
            bottom = y + height;
        }
        else if (width - std::max(px(84), std::max(projectLabelWidth, dueWidth)) < px(110))
        {
            // Too narrow for a label beside its field: each above its field, Hinzufügen last.
            for (HWND control : { text, projectLabel, project, hasDue, due })
            {
                MoveWindow(control, left, y, width, control == project ? px(200) : height, TRUE);
                y += height + (control == projectLabel || control == hasDue ? px(2) : gap);
            }
            MoveWindow(addButton, left + std::max(0, width - addWidth), y, std::min(width, addWidth), height, TRUE);
            bottom = y + height;
        }
        else
        {
            MoveWindow(text, left, y, width, height, TRUE);
            y += height + gap;
            int labelWidth = std::max(px(84), std::max(projectLabelWidth, dueWidth));
            MoveWindow(projectLabel, left, y, labelWidth, height, TRUE);
            MoveWindow(project, left + labelWidth, y, width - labelWidth, px(200), TRUE);
            y += height + gap;
            MoveWindow(hasDue, left, y, labelWidth, height, TRUE);
            // Hinzufügen beside the date, or below it when the date would get too narrow.
            bool besideDate = width - labelWidth - addWidth - gap >= px(80);
            MoveWindow(due, left + labelWidth, y, besideDate ? width - labelWidth - addWidth - gap : width - labelWidth, height, TRUE);
            if (!besideDate) y += height + gap;
            MoveWindow(addButton, left + width - addWidth, y, addWidth, height, TRUE);
            bottom = y + height;
        }
        if (offersLink)
        {
            y = bottom + gap;
            MoveWindow(linkPage, left, y, width, px(20), TRUE);
            bottom = y + px(20);
        }
        return bottom + px(10);
    }

    void NewTaskForm::Show(bool visible)
    {
        for (HWND control : { text, projectLabel, project, hasDue, due, addButton })
        {
            ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
        }
        ShowWindow(linkPage, visible && offersLink ? SW_SHOW : SW_HIDE);
    }

    void NewTaskForm::EnableLink(bool enabled)
    {
        EnableWindow(linkPage, enabled);
        if (!enabled) Button_SetCheck(linkPage, BST_UNCHECKED);
    }

    void NewTaskForm::SetProjects(std::vector<std::wstring> const& projects)
    {
        if (projects == offered) return; // refilling would clear what is being typed
        std::wstring typed = TextOf(project);
        ComboBox_ResetContent(project);
        for (auto const& name : projects)
        {
            int index = ComboBox_AddString(project, name.c_str());
            if (index == CB_ERR || index == CB_ERRSPACE) ThrowHr("CB_ADDSTRING (task projects)", E_FAIL);
        }
        offered = projects;
        SetWindowTextW(project, typed.c_str());
    }

    void NewTaskForm::UpdateDueEnabled()
    {
        EnableWindow(due, Button_GetCheck(hasDue) == BST_CHECKED);
    }

    NewTaskForm::Entry NewTaskForm::Read() const
    {
        Entry entry;
        entry.text = TextOf(text);
        entry.project = TodoTxt::ProjectName(TextOf(project));
        if (Button_GetCheck(hasDue) == BST_CHECKED)
        {
            SYSTEMTIME chosen{};
            if (DateTime_GetSystemtime(due, &chosen) != GDT_VALID) ThrowHr("DTM_GETSYSTEMTIME (new task)", E_FAIL);
            entry.due = Date{ chosen.wYear, chosen.wMonth, chosen.wDay };
        }
        entry.linkPage = offersLink && Button_GetCheck(linkPage) == BST_CHECKED;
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
