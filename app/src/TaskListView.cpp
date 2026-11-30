#include "TaskListView.h"
#include "DarkColors.h"

#include "ChildControls.h"
#include "UiQueue.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"

#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <format>

namespace xournal::app
{
    namespace
    {
        LRESULT CALLBACK DrawTaskHeader(HWND list, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR)
        {
            if (message == WM_NOTIFY && DarkColors::Enabled(list))
            {
                auto const& note = *reinterpret_cast<NMHDR const*>(lp);
                if (note.code == NM_CUSTOMDRAW && note.hwndFrom == ListView_GetHeader(list))
                {
                    auto const& draw = reinterpret_cast<NMCUSTOMDRAW const&>(note);
                    if (draw.dwDrawStage == CDDS_PREPAINT)
                    {
                        if (DarkColors::PaintBackground(note.hwndFrom, draw.hdc)) return CDRF_NOTIFYITEMDRAW;
                        LogError("FillRect (task header background)");
                    }
                    if (draw.dwDrawStage == CDDS_ITEMPREPAINT)
                    {
                        wchar_t title[64]{};
                        HDITEMW item{ HDI_TEXT };
                        item.pszText = title;
                        item.cchTextMax = ARRAYSIZE(title);
                        auto color = draw.uItemState & CDIS_HOT ? DarkColors::Selected : DarkColors::Input;
                        if (Header_GetItem(note.hwndFrom, static_cast<int>(draw.dwItemSpec), &item) &&
                            FillRect(draw.hdc, &draw.rc, DarkColors::ControlBrush(draw.hdc, color)))
                        {
                            RECT label = draw.rc;
                            label.left += MulDiv(6, GetDpiForWindow(note.hwndFrom), 96);
                            SetBkMode(draw.hdc, TRANSPARENT);
                            DrawTextW(draw.hdc, title, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                            return CDRF_SKIPDEFAULT;
                        }
                        LogError("HDM_GETITEM/FillRect (task header item)");
                    }
                }
            }
            return DefSubclassProc(list, message, wp, lp);
        }

        // Names as the app shows them: without todo.txt's marks, comma-separated.
        std::wstring Joined(std::vector<std::wstring> const& names)
        {
            std::wstring text;
            for (auto const& name : names)
            {
                if (!text.empty()) text += L", ";
                text += name;
            }
            return text;
        }

        std::wstring DateText(std::optional<Date> date)
        {
            return date ? std::format(L"{:02}.{:02}.{}", date->day, date->month, date->year) : L"";
        }

        // Everything about the row, for the info tip.
        std::wstring Details(tasks::TaskRow const& row)
        {
            std::wstring text = row.words;
            auto pri = row.task.done ? row.task.Tag(L"pri") : std::optional<std::wstring>();
            if (row.task.priority) text += std::format(L"\nPriorität {}", *row.task.priority);
            else if (pri && pri->size() == 1 && (*pri)[0] >= L'A' && (*pri)[0] <= L'Z') text += L"\nPriorität " + *pri;
            if (!row.projects.empty()) text += L"\nProjekte: " + Joined(row.projects);
            if (!row.contexts.empty()) text += L"\nKontexte: " + Joined(row.contexts);
            if (!row.dueText.empty()) text += std::format(L"\n{} {}", row.overdue ? L"Überfällig seit" : L"Fällig", row.dueText);
            if (row.task.created) text += L"\nErstellt am " + DateText(row.task.created);
            if (row.task.done && row.task.completed) text += L"\nErledigt am " + DateText(row.task.completed);
            if (row.link) text += std::format(L"\nVerknüpft mit {} (Klick auf die Spalte Dokument öffnet es)", row.linkText);
            return text;
        }

        wchar_t const* Title(int column)
        {
            static constexpr wchar_t const* titles[] = { L"Aufgabe", L"Priorität", L"Projekte", L"Kontexte", L"Dokument", L"Fällig",
                L"Erstellt", L"Erledigt" };
            return titles[column];
        }
    }

    TaskListView::TaskListView(HWND parent, int id, Columns set)
    {
        columns = set == Columns::Full
            ? std::vector{ Column::Title, Column::Priority, Column::Due, Column::Document, Column::Projects, Column::Contexts,
                Column::Created, Column::Completed }
            : std::vector{ Column::Title, Column::Document, Column::Due };
        sortable = set == Columns::Full;
        list = ChildControls::Create(parent, WC_LISTVIEWW, L"Aufgaben", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL |
            LVS_SHOWSELALWAYS | (sortable ? 0 : LVS_NOSORTHEADER) | LVS_EDITLABELS, id);
        ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_INFOTIP | LVS_EX_LABELTIP |
            LVS_EX_DOUBLEBUFFER);
        HRESULT hr = SetWindowTheme(list, L"Explorer", nullptr); // File Explorer's look: selection, group headers
        if (FAILED(hr))
        {
            LogError(std::format("tasks: list theme not set: {}", DescribeHr(hr)));
        }
        if (!SetWindowSubclass(list, DrawTaskHeader, 1, 0))
            ThrowHr("SetWindowSubclass (task header)", E_FAIL);
        for (size_t i = 0; i < columns.size(); ++i)
        {
            LVCOLUMNW column{ LVCF_TEXT | LVCF_WIDTH };
            column.pszText = const_cast<wchar_t*>(Title(static_cast<int>(columns[i])));
            column.cx = 100;
            if (ListView_InsertColumn(list, static_cast<int>(i), &column) < 0) ThrowLastError("ListView_InsertColumn (tasks)");
        }
        if (ListView_EnableGroupView(list, TRUE) < 0) ThrowLastError("ListView_EnableGroupView (tasks)");
    }

    void TaskListView::Layout(int left, int top, int width, int height, int)
    {
        if (!MoveWindow(list, left, top, width, std::max(0, height), TRUE))
            ThrowLastError("MoveWindow (task list)");
        FitColumns();
    }

    // Every column but Aufgabe as wide as its widest text or its header; Aufgabe the rest of the visible width.
    void TaskListView::FitColumns()
    {
        UINT dpi = GetDpiForWindow(list);
        if (!dpi) ThrowHr("GetDpiForWindow (task list)", E_FAIL);
        HWND header = ListView_GetHeader(list);
        if (!fitted || columnsDpi != dpi)
        {
            // The widest cell (LVSCW_AUTOSIZE) or the header's text with its padding, whichever is wider -
            // LVSCW_AUTOSIZE_USEHEADER would give the last column all the remaining width (documented).
            for (int i = 1; i < static_cast<int>(columns.size()); ++i)
            {
                wchar_t title[64]{};
                LVCOLUMNW column{ LVCF_TEXT };
                column.pszText = title;
                column.cchTextMax = ARRAYSIZE(title);
                if (!ListView_GetColumn(list, i, &column)) ThrowHr("LVM_GETCOLUMN (task column)", E_FAIL);
                int headerWidth = ListView_GetStringWidth(list, title) + MulDiv(16, static_cast<int>(dpi), 96);
                if (!ListView_SetColumnWidth(list, i, LVSCW_AUTOSIZE)) ThrowHr("LVM_SETCOLUMNWIDTH (measure task column)", E_FAIL);
                if (ListView_GetColumnWidth(list, i) < headerWidth && !ListView_SetColumnWidth(list, i, headerWidth))
                    ThrowHr("LVM_SETCOLUMNWIDTH (task column)", E_FAIL);
                // The side pane's Dokument column at most 80 DIP: long names end in "..." (the info tip names it).
                int most = MulDiv(80, static_cast<int>(dpi), 96);
                if (!sortable && columns[static_cast<size_t>(i)] == Column::Document && ListView_GetColumnWidth(list, i) > most &&
                    !ListView_SetColumnWidth(list, i, most))
                    ThrowHr("LVM_SETCOLUMNWIDTH (task documents)", E_FAIL);
            }
            fitted = header != nullptr;
            columnsDpi = dpi;
        }
        int others = 0;
        for (int i = 1; i < static_cast<int>(columns.size()); ++i) others += ListView_GetColumnWidth(list, i);
        RECT client{};
        if (!GetClientRect(list, &client)) ThrowLastError("GetClientRect (task list)");
        // At least 80 DIP (compact) or 220 DIP (full: the list scrolls sideways rather than cut every title).
        int titleWidth = std::max(MulDiv(sortable ? 220 : 80, static_cast<int>(dpi), 96), static_cast<int>(client.right) - others);
        if (ListView_GetColumnWidth(list, 0) != titleWidth && !ListView_SetColumnWidth(list, 0, titleWidth))
            ThrowHr("LVM_SETCOLUMNWIDTH (task titles)", E_FAIL);
    }

    std::wstring TaskListView::CellText(tasks::TaskRow const& row, Column column) const
    {
        switch (column)
        {
        // The words; priority, projects and contexts are columns (and the info tip), not todo.txt notation.
        case Column::Title: return row.words;
        case Column::Priority:
        {
            auto pri = row.task.done ? row.task.Tag(L"pri") : std::optional<std::wstring>();
            return row.task.priority ? std::wstring(1, *row.task.priority) : pri.value_or(L"");
        }
        case Column::Projects: return Joined(row.projects);
        case Column::Contexts: return Joined(row.contexts);
        case Column::Document: return row.document;
        case Column::Due: return row.dueText;
        case Column::Created: return DateText(row.task.created);
        case Column::Completed: return DateText(row.task.completed);
        }
        return {};
    }

    void TaskListView::Show(tasks::TaskRows const& given, tasks::TaskGrouping by)
    {
        source = given;
        grouping = by;
        Fill();
    }

    // The header's arrow on the sorted column (HDF_SORTUP / HDF_SORTDOWN, as File Explorer shows it).
    void TaskListView::ShowSortArrow()
    {
        HWND header = ListView_GetHeader(list);
        if (!header) return;
        for (int i = 0; i < static_cast<int>(columns.size()); ++i)
        {
            HDITEMW item{ HDI_FORMAT };
            if (!Header_GetItem(header, i, &item)) ThrowHr("HDM_GETITEM (task sort)", E_FAIL);
            item.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if (sort && static_cast<int>(columns[static_cast<size_t>(i)]) == static_cast<int>(*sort))
                item.fmt |= ascending ? HDF_SORTUP : HDF_SORTDOWN;
            if (!Header_SetItem(header, i, &item)) ThrowHr("HDM_SETITEM (task sort)", E_FAIL);
        }
    }

    void TaskListView::Fill() try
    {
        filling = true;
        fitted = false;
        ChildControls::BatchRedraw redraw(list);
        if (!ListView_DeleteAllItems(list)) ThrowHr("LVM_DELETEALLITEMS (tasks)", E_FAIL);
        tasks::TaskRows shown = sort ? source.Sorted(*sort, ascending) : source;
        rows = shown.rows;
        ListView_RemoveAllGroups(list);
        int item = 0, groupId = 0;
        for (tasks::TaskGroup const& group : shown.Groups(grouping))
        {
            ++groupId;
            std::wstring header = group.overdue && grouping != tasks::TaskGrouping::Due
                ? std::format(L"{} ({}, {} überfällig)", group.name, group.rows.size(), group.overdue)
                : std::format(L"{} ({})", group.name, group.rows.size());
            LVGROUP g{ sizeof(g) };
            g.mask = LVGF_HEADER | LVGF_GROUPID;
            g.pszHeader = header.data();
            g.iGroupId = groupId;
            if (ListView_InsertGroup(list, -1, &g) < 0)
                ThrowHr("LVM_INSERTGROUP (tasks)", E_FAIL);
            for (size_t index : group.rows)
            {
                tasks::TaskRow const& row = rows[index];
                std::wstring title = CellText(row, Column::Title);
                LVITEMW lv{ LVIF_TEXT | LVIF_PARAM | LVIF_GROUPID };
                lv.iItem = item++;
                lv.pszText = title.data();
                lv.lParam = static_cast<LPARAM>(index);
                lv.iGroupId = groupId;
                int inserted = ListView_InsertItem(list, &lv);
                if (inserted < 0)
                    ThrowHr("LVM_INSERTITEM (tasks)", E_FAIL);
                for (size_t c = 1; c < columns.size(); ++c)
                {
                    std::wstring text = CellText(row, columns[c]);
                    ListView_SetItemText(list, inserted, static_cast<int>(c), text.data());
                }
                ListView_SetCheckState(list, inserted, row.task.done);
            }
        }
        FitColumns();
        if (sortable) ShowSortArrow();
        filling = false;
    }
    catch (...)
    {
        filling = false;
        throw;
    }

    std::optional<tasks::TaskRow> TaskListView::Selected() const
    {
        tasks::TaskRow const* row = RowOfItem(ListView_GetNextItem(list, -1, LVNI_SELECTED));
        return row ? std::optional(*row) : std::nullopt;
    }

    tasks::TaskRow const* TaskListView::RowOfItem(int item) const
    {
        if (item < 0) return nullptr;
        LVITEMW lv{ LVIF_PARAM, item };
        if (!ListView_GetItem(list, &lv)) return nullptr;
        size_t index = static_cast<size_t>(lv.lParam);
        return index < rows.size() ? &rows[index] : nullptr;
    }

    LRESULT TaskListView::OnCustomDraw(NMLVCUSTOMDRAW& draw)
    {
        if (draw.dwItemType == LVCDI_GROUP && draw.nmcd.dwDrawStage == CDDS_PREPAINT &&
            DarkColors::Enabled(list) && !IsRectEmpty(&draw.rcText))
        {
            wchar_t title[256]{};
            LVGROUP group{ sizeof(group) };
            group.mask = LVGF_HEADER;
            group.pszHeader = title;
            group.cchHeader = ARRAYSIZE(title);
            auto id = static_cast<int>(draw.nmcd.dwItemSpec);
            if (ListView_GetGroupInfo(list, id, &group) == -1)
                ThrowHr("LVM_GETGROUPINFO (task group header)", E_FAIL);

            HDC dc = draw.nmcd.hdc;
            int saved = SaveDC(dc);
            if (!saved) ThrowHr("SaveDC (task group header)", E_FAIL);
            auto color = SetTextColor(dc, DarkColors::Text);
            auto mode = SetBkMode(dc, TRANSPARENT);
            RECT label = draw.rcText;
            int drawn = DrawTextW(dc, title, -1, &label, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            if (!RestoreDC(dc, saved)) ThrowHr("RestoreDC (task group header)", E_FAIL);
            if (color == CLR_INVALID || !mode || !drawn) ThrowHr("DrawText (task group header)", E_FAIL);
            return CDRF_SKIPDEFAULT;
        }
        if (draw.nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw.dwItemType != LVCDI_ITEM) return CDRF_DODEFAULT;
        if (draw.nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
        if (draw.nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM))
        {
            size_t index = static_cast<size_t>(draw.nmcd.lItemlParam);
            if (index < rows.size() && static_cast<size_t>(draw.iSubItem) < columns.size())
            {
                tasks::TaskRow const& row = rows[index];
                Column column = columns[static_cast<size_t>(draw.iSubItem)];
                bool due = column == Column::Due, link = column == Column::Document;
                if (DarkColors::Enabled(list))
                {
                    draw.clrText = row.task.done ? RGB(170, 172, 178)
                        : due && row.overdue ? RGB(255, 153, 146)
                        : due && row.dueSoon ? RGB(0xFC, 0xE1, 0x00)
                        : link ? RGB(153, 198, 255)
                        : DarkColors::Text;
                    return CDRF_DODEFAULT;
                }
                // Windows 11's critical and caution text colors (Fluent: SystemFillColorCritical/-Caution); links blue.
                draw.clrText = row.task.done && !link ? GetSysColor(COLOR_GRAYTEXT)
                    : due && row.overdue ? RGB(0xC4, 0x2B, 0x1C)
                    : due && row.dueSoon ? RGB(0x9D, 0x5D, 0x00)
                    : link ? GetSysColor(COLOR_HOTLIGHT)
                    : GetSysColor(COLOR_WINDOWTEXT);
            }
        }
        return CDRF_DODEFAULT;
    }

    LRESULT TaskListView::OnNotify(NMHDR const& note)
    {
        switch (note.code)
        {
        case LVN_ITEMCHANGED:
        {
            auto const& change = reinterpret_cast<NMLISTVIEW const&>(note);
            bool checkChanged = (change.uChanged & LVIF_STATE) && ((change.uNewState ^ change.uOldState) & LVIS_STATEIMAGEMASK) &&
                (change.uOldState & LVIS_STATEIMAGEMASK); // 0: the item was just inserted
            size_t index = static_cast<size_t>(change.lParam);
            if (!filling && checkChanged && index < rows.size() && toggled)
            {
                // Not inside the list's own notification: the change refills the list.
                UiQueue::Post("tasks: complete", [this, copy = rows[index]] { toggled(copy); });
            }
            return 0;
        }
        case LVN_KEYDOWN:
            // F2 renames, as in File Explorer: the ListView leaves the key to its owner (it edits labels by itself only
            // on a click on the selected item); LVM_EDITLABEL on the focused, selected item.
            if (reinterpret_cast<NMLVKEYDOWN const&>(note).wVKey == VK_F2)
            {
                int item = ListView_GetNextItem(list, -1, LVNI_FOCUSED | LVNI_SELECTED);
                Log(std::format("tasks: F2 on row {}", item));
                if (item >= 0 && !ListView_EditLabel(list, item)) LogError(std::format("tasks: LVM_EDITLABEL of row {} started no edit", item));
            }
            return 0;
        case LVN_BEGINLABELEDITW:
        {
            auto const& info = reinterpret_cast<NMLVDISPINFOW const&>(note);
            tasks::TaskRow const* row = RowOfItem(info.item.iItem);
            if (!row || !renamed)
            {
                Log(std::format("tasks: no in-place edit of row {} ({})", info.item.iItem, row ? "no handler" : "no task"));
                return TRUE;
            }
            // The edit takes the words (priority, projects, contexts and dates are set with their fields and menus).
            HWND edit = ListView_GetEditControl(list);
            if (!edit)
            {
                LogError("tasks: in-place edit without the list's edit control (not started)");
                return TRUE;
            }
            if (!SetWindowTextW(edit, TodoTxt::Words(row->task).c_str())) ThrowLastError("SetWindowText (task edit)");
            Edit_SetSel(edit, 0, -1);
            Log(std::format("tasks: editing row {} in place", info.item.iItem));
            return FALSE;
        }
        case LVN_ENDLABELEDITW:
        {
            auto const& info = reinterpret_cast<NMLVDISPINFOW const&>(note);
            tasks::TaskRow const* row = RowOfItem(info.item.iItem);
            if (info.item.pszText && row && renamed)
            {
                UiQueue::Post("tasks: edit in place", [this, copy = *row, text = std::wstring(info.item.pszText)] { renamed(copy, text); });
            }
            return FALSE; // the list is refilled from the file
        }
        case LVN_GETINFOTIPW:
        {
            auto& tip = const_cast<NMLVGETINFOTIPW&>(reinterpret_cast<NMLVGETINFOTIPW const&>(note));
            if (tasks::TaskRow const* row = RowOfItem(tip.iItem); row && tip.pszText && tip.cchTextMax > 0)
            {
                wcsncpy_s(tip.pszText, static_cast<size_t>(tip.cchTextMax), Details(*row).c_str(), _TRUNCATE);
            }
            return 0;
        }
        case LVN_GETEMPTYMARKUP:
        {
            auto& empty = const_cast<NMLVEMPTYMARKUP&>(reinterpret_cast<NMLVEMPTYMARKUP const&>(note));
            empty.dwFlags = EMF_CENTERED;
            wcsncpy_s(empty.szMarkup, L"Keine offenen Aufgaben.", _TRUNCATE);
            return TRUE;
        }
        case NM_CLICK:
        {
            // A click or tap on the Dokument cell of a linked task opens it at the linked page (LVM_SUBITEMHITTEST: which cell).
            auto const& activate = reinterpret_cast<NMITEMACTIVATE const&>(note);
            LVHITTESTINFO hit{ activate.ptAction };
            if (ListView_SubItemHitTest(list, &hit) < 0 || hit.iSubItem < 0 || static_cast<size_t>(hit.iSubItem) >= columns.size() ||
                columns[static_cast<size_t>(hit.iSubItem)] != Column::Document)
            {
                return 0;
            }
            if (tasks::TaskRow const* row = RowOfItem(hit.iItem); row && row->link && linkRequested)
            {
                Log(std::format("tasks: link of row {} clicked", hit.iItem));
                UiQueue::Post("tasks: open link", [this, copy = *row] { linkRequested(copy); });
            }
            return 0;
        }
        case NM_DBLCLK:
            // A double-click (mouse or pen) on a row edits the task (the dialog) - after the list's own notification,
            // since the change refills the list. Not on the Dokument cell: its click opens the document.
            if (tasks::TaskRow const* row = RowOfItem(reinterpret_cast<NMITEMACTIVATE const&>(note).iItem); row && editRequested)
            {
                LVHITTESTINFO hit{ reinterpret_cast<NMITEMACTIVATE const&>(note).ptAction };
                if (ListView_SubItemHitTest(list, &hit) >= 0 && hit.iSubItem >= 0 && static_cast<size_t>(hit.iSubItem) < columns.size() &&
                    columns[static_cast<size_t>(hit.iSubItem)] == Column::Document && row->link)
                {
                    return 0;
                }
                Log(std::format("tasks: double-click on row {}", reinterpret_cast<NMITEMACTIVATE const&>(note).iItem));
                UiQueue::Post("tasks: edit", [this, copy = *row] { editRequested(copy); });
            }
            return 0;
        case NM_RCLICK:
        {
            auto const& activate = reinterpret_cast<NMITEMACTIVATE const&>(note);
            if (tasks::TaskRow const* row = RowOfItem(activate.iItem); row && menuRequested)
            {
                POINT screen = activate.ptAction;
                ClientToScreen(list, &screen);
                menuRequested(*row, screen);
            }
            return TRUE;
        }
        case LVN_COLUMNCLICK:
        {
            // A header click sorts by that column; again: the other way round.
            int column = reinterpret_cast<NMLISTVIEW const&>(note).iSubItem;
            if (!sortable || column < 0 || static_cast<size_t>(column) >= columns.size()) return 0;
            auto by = static_cast<tasks::TaskSort>(columns[static_cast<size_t>(column)]);
            ascending = sort == by ? !ascending : true;
            sort = by;
            Log(std::format("tasks: sort by column {} {}", column, ascending ? "ascending" : "descending"));
            UiQueue::Post("tasks: sort", [this] { Fill(); });
            return 0;
        }
        case NM_CUSTOMDRAW:
            return OnCustomDraw(const_cast<NMLVCUSTOMDRAW&>(reinterpret_cast<NMLVCUSTOMDRAW const&>(note)));
        }
        return 0;
    }
}
