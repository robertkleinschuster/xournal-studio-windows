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
        for (HWND control : { text, projectLabel, project, contextLabel, context, hasDue, due, linkPage, addButton })
            ChildControls::UseMessageFont(control);
    }

    NewTaskForm::NewTaskForm(HWND parent, int firstId, bool link) : addId(firstId + 3), hasDueId(firstId + 4), offersLink(link)
    {
        text = ChildControls::Create(parent, WC_EDITW, L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, firstId);
        Edit_SetCueBannerTextFocused(text, L"Neue Aufgabe (Eingabe fügt hinzu)", TRUE);
        projectLabel = ChildControls::Create(parent, WC_STATICW, L"Projekt:", SS_CENTERIMAGE, firstId + 5);
        project = ChildControls::Create(parent, WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL,
            firstId + 6);
        if (!ComboBox_SetCueBannerText(project, L"Keines")) LogError("CB_SETCUEBANNER (new task project) failed");
        contextLabel = ChildControls::Create(parent, WC_STATICW, L"Kontext:", SS_CENTERIMAGE, firstId + 7);
        context = ChildControls::Create(parent, WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL,
            firstId + 8);
        if (!ComboBox_SetCueBannerText(context, L"Keiner")) LogError("CB_SETCUEBANNER (new task context) failed");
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
        // about 20 DIP after its left edge. A drop-down combo box's height includes its list (comctl32 sizes the closed
        // box by its font).
        int y = top, height = px(23), gap = px(7), addWidth = px(84), listHeight = px(200);
        struct Field { HWND label, box; int labelWidth, boxWidth; };
        Field fields[] = {
            { projectLabel, project, ChildControls::TextWidth(projectLabel) + gap, px(130) },
            { contextLabel, context, ChildControls::TextWidth(contextLabel) + gap, px(130) },
            { hasDue, due, ChildControls::TextWidth(hasDue) + px(24), px(110) },
        };
        auto place = [&](Field const& f, int x, int row, int boxWidth)
        {
            MoveWindow(f.label, x, row, f.labelWidth, height, TRUE);
            MoveWindow(f.box, x + f.labelWidth, row, boxWidth, f.box == due ? height : listHeight, TRUE);
        };
        int fieldsWidth = 0;
        for (auto const& f : fields) fieldsWidth += f.labelWidth + f.boxWidth;
        fieldsWidth += 2 * 2 * gap;
        auto inRow = [&](int x, int row)
        {
            for (auto const& f : fields)
            {
                place(f, x, row, f.boxWidth);
                x += f.labelWidth + f.boxWidth + 2 * gap;
            }
        };
        int labelWidth = px(84);
        for (auto const& f : fields) labelWidth = std::max(labelWidth, f.labelWidth);
        int bottom = 0;
        if (width >= fieldsWidth + px(240) + 3 * gap + addWidth)
        {
            // One row: the title takes what the others leave.
            int textWidth = width - fieldsWidth - 3 * gap - addWidth;
            MoveWindow(text, left, y, textWidth, height, TRUE);
            inRow(left + textWidth + 2 * gap, y);
            MoveWindow(addButton, left + width - addWidth, y, addWidth, height, TRUE);
            bottom = y + height;
        }
        else if (width >= fieldsWidth)
        {
            // The title and Hinzufügen, below them the project, the context and the date.
            MoveWindow(text, left, y, width - addWidth - gap, height, TRUE);
            MoveWindow(addButton, left + width - addWidth, y, addWidth, height, TRUE);
            y += height + gap;
            inRow(left, y);
            bottom = y + height;
        }
        else if (width - labelWidth < px(110))
        {
            // Too narrow for a label beside its field: each above its field, Hinzufügen last.
            MoveWindow(text, left, y, width, height, TRUE);
            y += height + gap;
            for (auto const& f : fields)
            {
                MoveWindow(f.label, left, y, width, height, TRUE);
                y += height + px(2);
                MoveWindow(f.box, left, y, width, f.box == due ? height : listHeight, TRUE);
                y += height + gap;
            }
            MoveWindow(addButton, left + std::max(0, width - addWidth), y, std::min(width, addWidth), height, TRUE);
            bottom = y + height;
        }
        else
        {
            // One field per row, labels in one column; Hinzufügen beside the date, or below it when the date would get
            // too narrow.
            MoveWindow(text, left, y, width, height, TRUE);
            y += height + gap;
            bool besideDate = width - labelWidth - addWidth - gap >= px(80);
            for (auto const& f : fields)
            {
                Field aligned = f;
                aligned.labelWidth = labelWidth;
                bool last = f.box == due;
                place(aligned, left, y, last && besideDate ? width - labelWidth - addWidth - gap : width - labelWidth);
                if (!last) y += height + gap;
            }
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
        for (HWND control : { text, projectLabel, project, contextLabel, context, hasDue, due, addButton })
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

    void NewTaskForm::SetOffered(std::vector<std::wstring> const& projects, std::vector<std::wstring> const& contexts)
    {
        auto fill = [](HWND box, std::vector<std::wstring> const& names, std::vector<std::wstring>& shown)
        {
            if (names == shown) return; // refilling would clear what is being typed
            std::wstring typed = TextOf(box);
            ComboBox_ResetContent(box);
            for (auto const& name : names)
            {
                int index = ComboBox_AddString(box, name.c_str());
                if (index == CB_ERR || index == CB_ERRSPACE) ThrowHr("CB_ADDSTRING (new task names)", E_FAIL);
            }
            shown = names;
            SetWindowTextW(box, typed.c_str());
        };
        fill(project, projects, offeredProjects);
        fill(context, contexts, offeredContexts);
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
        entry.context = TodoTxt::ContextName(TextOf(context));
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
