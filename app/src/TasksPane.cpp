#include "TasksPane.h"
#include "DarkColors.h"

#include "ChildControls.h"
#include "Dialogs.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"

#include <commctrl.h>
#include <windowsx.h>

#include <format>

namespace xournal::app
{
    namespace
    {
        constexpr wchar_t ClassName[] = L"XournalStudioTasksPane";
        // FormId: the new task's text box (UI tests find it by this id); the form uses FormId .. FormId + 8.
        enum ControlId : int { ListId = 10, ShowDoneId, CreateId, GroupId, GroupLabelId, FullViewId, FormId = 20 };
    }

    TasksPane::TasksPane(HWND parent, Messages show) : commands(std::move(show))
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
            if (!RegisterClassExW(&wc))
            {
                ThrowLastError("RegisterClassEx(tasks pane)");
            }
        }
        window = CreateWindowExW(WS_EX_CONTROLPARENT, ClassName, L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, parent, nullptr,
            instance, this);
        if (!window)
        {
            ThrowLastError("CreateWindowEx(tasks pane)");
        }
        ChildControls::PendingPaneWindow pending(window);
        form = std::make_unique<NewTaskForm>(window, FormId, true);
        form->submitted = [this] { Add(); };
        list = std::make_unique<TaskListView>(window, ListId, TaskListView::Columns::Compact);
        list->toggled = [this](tasks::TaskRow const& row) { commands.Toggle(row); };
        list->renamed = [this](tasks::TaskRow const& row, std::wstring const& text) { commands.Rename(row, text); };
        list->editRequested = [this](tasks::TaskRow const& row) { commands.Edit(window, row); };
        list->linkRequested = [this](tasks::TaskRow const& row) { commands.Open(row); };
        list->menuRequested = [this](tasks::TaskRow const& row, POINT screen) { commands.ShowMenu(window, row, screen); };
        groupLabel = ChildControls::Create(window, WC_STATICW, L"Gruppieren nach:", SS_CENTERIMAGE, GroupLabelId);
        groupBox = ChildControls::Create(window, WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, GroupId);
        for (auto const& choice : GroupingChoices)
        {
            if (ComboBox_AddString(groupBox, choice.text) < 0) ThrowHr("CB_ADDSTRING (task grouping)", E_FAIL);
        }
        showDoneBox = ChildControls::Create(window, WC_BUTTONW, L"Erledigte anzeigen", WS_TABSTOP | BS_AUTOCHECKBOX, ShowDoneId);
        fullViewButton = ChildControls::Create(window, WC_BUTTONW, L"Vollansicht öffnen", WS_TABSTOP | BS_PUSHBUTTON, FullViewId);
        noFile = ChildControls::Create(window, WC_STATICW, L"", SS_LEFT, 0);
        createButton = ChildControls::Create(window, WC_BUTTONW, L"todo.txt anlegen", WS_TABSTOP | BS_PUSHBUTTON, CreateId);
        SetGrouping(grouping);
        commands.AddChangedListener([this] { Reload(); });
        Reload();
        pending.Release();
    }

    TasksPane::~TasksPane()
    {
        if (window && IsWindow(window))
        {
            ChildControls::SetWindowData(window, nullptr);
        }
    }

    void TasksPane::Layout()
    {
        RECT rc;
        GetClientRect(window, &rc);
        int dpi = static_cast<int>(GetDpiForWindow(window));
        auto px = [dpi](int dip) { return MulDiv(dip, dpi, 96); };
        int margin = px(8), width = rc.right - 2 * margin, y = margin;
        auto const* file = commands.File();
        if (!file || !file->Exists() || fullViewShown)
        {
            MoveWindow(noFile, margin, y, width, px(40), TRUE);
            MoveWindow(createButton, margin, y + px(44), px(140), px(24), TRUE);
            return;
        }
        y = form->Layout(margin, y, width, dpi);
        // The list from edge to edge (as File Explorer's); below it Gruppieren nach, then Erledigte anzeigen and
        // Vollansicht öffnen (Windows' sizes: 23 DIP controls, 7 DIP apart).
        int height = px(23), gap = px(7), labelWidth = px(110), buttonWidth = px(130);
        int doneRow = rc.bottom - margin - height, groupRow = doneRow - gap - height;
        list->Layout(0, y, rc.right, groupRow - gap - y, dpi);
        MoveWindow(groupLabel, margin, groupRow, labelWidth, height, TRUE);
        MoveWindow(groupBox, margin + labelWidth, groupRow, width - labelWidth, px(200), TRUE);
        MoveWindow(showDoneBox, margin, doneRow, width - buttonWidth - gap, height, TRUE);
        MoveWindow(fullViewButton, margin + width - buttonWidth, doneRow, buttonWidth, height, TRUE);
    }

    void TasksPane::SetShowsDone(bool value)
    {
        showDone = value;
        Button_SetCheck(showDoneBox, value ? BST_CHECKED : BST_UNCHECKED);
        Reload();
    }

    void TasksPane::SetGrouping(tasks::TaskGrouping value)
    {
        grouping = value;
        for (int i = 0; i < static_cast<int>(std::size(GroupingChoices)); ++i)
        {
            if (GroupingChoices[i].grouping == value && ComboBox_SetCurSel(groupBox, i) == CB_ERR)
                ThrowHr("CB_SETCURSEL (task grouping)", E_FAIL);
        }
        Reload();
    }

    void TasksPane::SetFullViewShown(bool value)
    {
        if (fullViewShown == value) return;
        fullViewShown = value;
        Reload();
    }

    void TasksPane::Reload()
    {
        auto const* file = commands.File();
        bool exists = false;
        try
        {
            exists = file && file->Exists();
        }
        catch (...)
        {
            LogException("tasks: does todo.txt exist");
        }
        tasks::TaskRows rows = commands.Read(showDone);
        bool listed = exists && !fullViewShown;
        form->Show(listed);
        for (HWND control : { list->Window(), showDoneBox, groupLabel, groupBox, fullViewButton })
            ShowWindow(control, listed ? SW_SHOW : SW_HIDE);
        ShowWindow(noFile, listed ? SW_HIDE : SW_SHOW);
        ShowWindow(createButton, !exists && file ? SW_SHOW : SW_HIDE);
        SetWindowTextW(noFile, exists ? L"Die Aufgaben sind im Tab „todo.txt“ geöffnet."
            : file ? L"Im Projektordner gibt es keine todo.txt." : L"Kein Ordner geöffnet (Datei → Ordner öffnen).");
        form->EnableLink(commands.currentPage && commands.currentPage().first.has_value());
        form->SetOffered(rows.projects, rows.contexts);
        list->Show(rows, grouping);
        Layout();
    }

    void TasksPane::Add()
    {
        if (commands.Add(form->Read()))
        {
            form->Clear(); // otherwise what was typed stays
        }
    }

    LRESULT TasksPane::Handle(UINT message, WPARAM wp, LPARAM lp)
    {
        switch (message)
        {
        case WM_DPICHANGED_AFTERPARENT:
            form->UpdateFonts();
            for (HWND control : { showDoneBox, noFile, createButton, groupLabel, groupBox, fullViewButton, list->Window() })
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
            case CreateId:
                commands.CreateTaskFile();
                return 0;
            case FullViewId:
                if (fullViewRequested) fullViewRequested();
                return 0;
            case ShowDoneId:
                showDone = Button_GetCheck(showDoneBox) == BST_CHECKED;
                Reload();
                if (showsDoneChanged) showsDoneChanged(showDone);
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
            if (note.hwndFrom == list->Window())
            {
                return list->OnNotify(note);
            }
            break;
        }
        case WM_ERASEBKGND:
            if (DarkColors::Enabled(window))
            {
                if (!DarkColors::PaintBackground(window, reinterpret_cast<HDC>(wp)))
                    ThrowHr("PaintBackground (tasks pane)", E_FAIL);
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
            // The labels and check boxes on the pane's window background (not the dialog color).
            SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW));
            SetTextColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }
        return DefWindowProcW(window, message, wp, lp);
    }

    LRESULT CALLBACK TasksPane::Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
    {
        if (message == WM_NCCREATE)
        {
            if (!ChildControls::SetWindowData(hwnd, reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams)) return FALSE;
        }
        auto self = reinterpret_cast<TasksPane*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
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
            LogException(std::format("tasks pane: message 0x{:X}", message));
            return 0;
        }
    }
}
