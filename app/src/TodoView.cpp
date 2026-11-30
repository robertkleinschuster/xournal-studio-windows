#include "TodoView.h"
#include "DarkColors.h"

#include "ChildControls.h"
#include "Dialogs.h"
#include "TasksPane.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <format>

namespace xournal::app
{
    namespace
    {
        constexpr wchar_t ClassName[] = L"XournalStudioTodoView";
        // Ids of their own (the Aufgaben pane uses 10..26; UI Automation and the UI tests tell them apart by them):
        // ListId 41 = the task list; FormId: the new task's text box, the form uses FormId .. FormId + 8.
        enum ControlId : int { TreeId = 40, ListId, GroupId, GroupLabelId, ShowDoneId, ArchiveId, FormId = 50 };
    }

    TodoView::TodoView(HWND parent, TaskCommands& taskCommands) : commands(taskCommands)
    {
        HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{ sizeof(wc) };
        if (!GetClassInfoExW(instance, ClassName, &wc))
        {
            wc = { sizeof(wc) };
            wc.lpfnWndProc = Proc;
            wc.hInstance = instance;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            wc.lpszClassName = ClassName;
            if (!RegisterClassExW(&wc)) ThrowLastError("RegisterClassEx(todo view)");
        }
        window = CreateWindowExW(WS_EX_CONTROLPARENT, ClassName, L"todo.txt", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, parent,
            nullptr, instance, this);
        if (!window) ThrowLastError("CreateWindowEx(todo view)");
        ChildControls::PendingPaneWindow pending(window);
        form = std::make_unique<NewTaskForm>(window, FormId, false);
        form->submitted = [this] { Add(); };
        filter = std::make_unique<TaskFilterTree>(window, TreeId);
        filter->changed = [this] { Reload(); };
        list = std::make_unique<TaskListView>(window, ListId, TaskListView::Columns::Full);
        list->toggled = [this](tasks::TaskRow const& row) { commands.Toggle(row); };
        list->renamed = [this](tasks::TaskRow const& row, std::wstring const& text) { commands.Rename(row, text); };
        list->editRequested = [this](tasks::TaskRow const& row) { commands.Edit(window, row); };
        list->linkRequested = [this](tasks::TaskRow const& row) { commands.Open(row); };
        list->menuRequested = [this](tasks::TaskRow const& row, POINT screen) { commands.ShowMenu(window, row, screen); };
        groupLabel = ChildControls::Create(window, WC_STATICW, L"Gruppieren nach:", SS_CENTERIMAGE, GroupLabelId);
        groupBox = ChildControls::Create(window, WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, GroupId);
        for (auto const& choice : GroupingChoices)
        {
            if (ComboBox_AddString(groupBox, choice.text) < 0) ThrowHr("CB_ADDSTRING (todo grouping)", E_FAIL);
        }
        showDoneBox = ChildControls::Create(window, WC_BUTTONW, L"Erledigte anzeigen", WS_TABSTOP | BS_AUTOCHECKBOX, ShowDoneId);
        archiveButton = ChildControls::Create(window, WC_BUTTONW, L"Erledigte archivieren…", WS_TABSTOP | BS_PUSHBUTTON, ArchiveId);
        noFile = ChildControls::Create(window, WC_STATICW, L"Im Projektordner gibt es keine todo.txt.", SS_LEFT, 0);
        SetGrouping(grouping);
        listener = commands.AddChangedListener([this] { if (active) Reload(); });
        pending.Release();
    }

    TodoView::~TodoView()
    {
        commands.RemoveChangedListener(listener);
        if (window && IsWindow(window)) ChildControls::SetWindowData(window, nullptr);
    }

    void TodoView::DeleteSelected()
    {
        if (auto row = list->Selected()) commands.Delete(window, *row);
    }

    void TodoView::SetActive(bool value)
    {
        active = value;
        if (active) Reload();
    }

    void TodoView::SetGrouping(tasks::TaskGrouping value)
    {
        grouping = value;
        for (int i = 0; i < static_cast<int>(std::size(GroupingChoices)); ++i)
        {
            if (GroupingChoices[i].grouping == value && ComboBox_SetCurSel(groupBox, i) == CB_ERR)
                ThrowHr("CB_SETCURSEL (todo grouping)", E_FAIL);
        }
        if (active) Reload();
    }

    void TodoView::SetShowsDone(bool value)
    {
        showDone = value;
        Button_SetCheck(showDoneBox, value ? BST_CHECKED : BST_UNCHECKED);
        if (active) Reload();
    }

    // On the left the filter tree, below it the view's options (as the Aufgaben pane has them below its list); on the
    // right the form above the list, which gets all the height left. Windows' sizes (23 DIP controls, 7 DIP apart).
    void TodoView::Layout()
    {
        RECT rc{};
        if (!GetClientRect(window, &rc)) ThrowLastError("GetClientRect (todo view)");
        int dpi = static_cast<int>(GetDpiForWindow(window));
        auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
        int margin = px(8), gap = px(7), height = px(23);
        int labelWidth = ChildControls::TextWidth(groupLabel) + gap;
        int sideWidth = std::min(std::max(px(220), labelWidth + px(110) + margin), static_cast<int>(rc.right) / 3);
        // Never narrower than the options' texts (stacked), while the list keeps at least half the width.
        int texts = std::max({ labelWidth, ChildControls::TextWidth(showDoneBox) + px(24), ChildControls::TextWidth(archiveButton) + px(24) });
        sideWidth = std::max(sideWidth, std::min(texts + 2 * margin, static_cast<int>(rc.right) / 2));
        // The options from the bottom: Gruppieren nach and its box in one row when they fit, else one above the other.
        int inner = std::max(0, sideWidth - 2 * margin), boxWidth = inner - labelWidth;
        bool stacked = boxWidth < px(100);
        int rows = stacked ? 4 : 3;
        int optionsTop = std::max(0, static_cast<int>(rc.bottom) - margin - rows * height - (rows - 1) * gap);
        MoveWindow(filter->Window(), 0, 0, sideWidth, std::max(0, optionsTop - margin), TRUE);
        int x = margin, y = optionsTop;
        if (stacked)
        {
            MoveWindow(groupLabel, x, y, inner, height, TRUE);
            y += height + gap;
            MoveWindow(groupBox, x, y, inner, px(200), TRUE);
        }
        else
        {
            MoveWindow(groupLabel, x, y, labelWidth, height, TRUE);
            MoveWindow(groupBox, x + labelWidth, y, boxWidth, px(200), TRUE);
        }
        y += height + gap;
        MoveWindow(showDoneBox, x, y, inner, height, TRUE);
        y += height + gap;
        MoveWindow(archiveButton, x, y, std::min(inner, ChildControls::TextWidth(archiveButton) + px(24)), height, TRUE);

        int left = sideWidth + margin, width = std::max(0, static_cast<int>(rc.right) - left - margin);
        MoveWindow(noFile, left, margin, width, px(40), TRUE);
        int top = form->Layout(left, margin, width, dpi);
        list->Layout(sideWidth, top, std::max(0, static_cast<int>(rc.right) - sideWidth), static_cast<int>(rc.bottom) - top, dpi);
    }

    void TodoView::Reload()
    {
        auto const* file = commands.File();
        bool exists = false;
        try
        {
            exists = file && file->Exists();
        }
        catch (...)
        {
            LogException("todo view: does todo.txt exist");
        }
        tasks::TaskRows rows = commands.Read(showDone);
        form->Show(exists);
        for (HWND control : { filter->Window(), list->Window(), groupLabel, groupBox, showDoneBox, archiveButton })
            ShowWindow(control, exists ? SW_SHOW : SW_HIDE);
        ShowWindow(noFile, exists ? SW_HIDE : SW_SHOW);
        form->EnableLink(commands.currentPage && commands.currentPage().first.has_value());
        form->SetOffered(rows.projects, rows.contexts);
        filter->Show(rows);
        list->Show(rows.Filtered(filter->Selected()), grouping);
        Layout();
    }

    void TodoView::Add()
    {
        if (commands.Add(form->Read())) form->Clear();
    }

    LRESULT TodoView::Handle(UINT message, WPARAM wp, LPARAM lp)
    {
        switch (message)
        {
        case WM_DPICHANGED_AFTERPARENT:
            form->UpdateFonts();
            for (HWND control : { groupLabel, groupBox, showDoneBox, archiveButton, noFile, filter->Window(), list->Window() })
                ChildControls::UseMessageFont(control);
            Layout();
            return 0;
        case WM_SIZE:
            Layout();
            return 0;
        case WM_COMMAND:
            if (form->OnCommand(LOWORD(wp))) return 0;
            switch (LOWORD(wp))
            {
            case ShowDoneId:
                showDone = Button_GetCheck(showDoneBox) == BST_CHECKED;
                Reload();
                if (showsDoneChanged) showsDoneChanged(showDone);
                return 0;
            case ArchiveId:
                commands.ArchiveDone(window);
                return 0;
            case GroupId:
                if (HIWORD(wp) == CBN_SELCHANGE)
                {
                    int chosen = ComboBox_GetCurSel(groupBox);
                    if (chosen >= 0 && chosen < static_cast<int>(std::size(GroupingChoices)))
                    {
                        grouping = GroupingChoices[chosen].grouping;
                        Reload();
                        if (groupingChanged) groupingChanged(grouping);
                    }
                }
                return 0;
            }
            break;
        case WM_NOTIFY:
        {
            auto const& note = *reinterpret_cast<NMHDR const*>(lp);
            if (DarkColors::Enabled(window)) Dialogs::SetDarkCalendarPalette(note);
            if (note.hwndFrom == list->Window()) return list->OnNotify(note);
            if (note.hwndFrom == filter->Window()) return filter->OnNotify(note);
            break;
        }
        case WM_ERASEBKGND:
            if (DarkColors::Enabled(window))
            {
                if (!DarkColors::PaintBackground(window, reinterpret_cast<HDC>(wp))) ThrowHr("PaintBackground (todo view)", E_FAIL);
                return TRUE;
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            if (DarkColors::Enabled(window))
                return reinterpret_cast<LRESULT>(DarkColors::ControlBrush(reinterpret_cast<HDC>(wp), DarkColors::Input));
            break;
        case WM_CTLCOLORBTN:
            if (DarkColors::Enabled(window))
                return reinterpret_cast<LRESULT>(DarkColors::ControlBrush(reinterpret_cast<HDC>(wp), DarkColors::Background));
            break;
        case WM_CTLCOLORSTATIC:
            if (DarkColors::Enabled(window))
                return reinterpret_cast<LRESULT>(DarkColors::ControlBrush(reinterpret_cast<HDC>(wp), DarkColors::Background));
            SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW));
            SetTextColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }
        return DefWindowProcW(window, message, wp, lp);
    }

    LRESULT CALLBACK TodoView::Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
    {
        if (message == WM_NCCREATE)
        {
            if (!ChildControls::SetWindowData(hwnd, reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams)) return FALSE;
        }
        auto self = reinterpret_cast<TodoView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self || !self->window || !self->list)
        {
            return DefWindowProcW(hwnd, message, wp, lp);
        }
        try
        {
            return self->Handle(message, wp, lp);
        }
        catch (...)
        {
            LogException(std::format("todo view: message 0x{:X}", message));
            return 0;
        }
    }
}
