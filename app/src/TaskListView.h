#pragma once

// A list of todo.txt tasks: a comctl32 ListView in report view as File Explorer shows lists (Explorer theme, column
// headers, check boxes = done, full-row selection) with group view: TaskRows::Groups under the chosen grouping, each
// header with its count and how many are overdue. Two sets of columns:
// - Compact (the Aufgaben side pane): Aufgabe, Dokument (at most 80 DIP), Fällig; the priority is in the info tip.
// - Full (the todo.txt tab): Aufgabe, Priorität, Fällig, Dokument, Projekte, Kontexte, Erstellt, Erledigt; a click on a
//   column header sorts by it (again: the other way round; the header shows the arrow), within the groups.
// Everything as the app names it, not in todo.txt's notation: the title is the task's words; priority, projects and
// contexts are columns. The Dokument column names the linked document in the link color - a click or tap on it opens
// it at the linked page; the due column "heute 10:00", "morgen", "Mo 24.11." (overdue red, today/tomorrow in the
// caution color, done tasks gray); the info tip has it all. F2 or a click on the selected row
// edits the text in place, a double-click asks to edit the whole task. The check box, the in-place edit, a double-click,
// a click on the link and the context menu are reported with the row; the list never changes the file.

#include "xournal/tasks/TaskRows.h"

#include <windows.h>
#include <commctrl.h>

#include <functional>
#include <string>
#include <vector>

namespace xournal::app
{
    class TaskListView
    {
    public:
        enum class Columns { Compact, Full };

        TaskListView(HWND parent, int id, Columns columns);
        TaskListView(TaskListView const&) = delete;
        TaskListView& operator=(TaskListView const&) = delete;

        HWND Window() const { return list; }
        /// A copy of the selected task (nothing selected: none).
        std::optional<tasks::TaskRow> Selected() const;
        void Show(tasks::TaskRows const& rows, tasks::TaskGrouping grouping);
        void Layout(int left, int top, int width, int height, int dpi);

        /// The parent forwards the list's WM_NOTIFY here.
        LRESULT OnNotify(NMHDR const& note);

        /// The check box was switched (reported after the list's own notification: the handler may refill the list).
        std::function<void(tasks::TaskRow const&)> toggled;
        /// The text was edited in place (`text` as typed; reported after the list's notification, like toggled).
        std::function<void(tasks::TaskRow const&, std::wstring const& text)> renamed;
        /// A double-click on the row: edit the whole task (reported after the list's notification, like toggled).
        std::function<void(tasks::TaskRow const&)> editRequested;
        /// A click or tap on the Dokument column of a linked task (reported after the list's notification).
        std::function<void(tasks::TaskRow const&)> linkRequested;
        std::function<void(tasks::TaskRow const&, POINT screen)> menuRequested;

    private:
        enum class Column { Title, Priority, Projects, Contexts, Document, Due, Created, Completed }; // as tasks::TaskSort

        tasks::TaskRow const* RowOfItem(int item) const;
        void Fill();
        void ShowSortArrow();
        std::wstring CellText(tasks::TaskRow const& row, Column column) const;
        LRESULT OnCustomDraw(NMLVCUSTOMDRAW& draw);
        void FitColumns();

        HWND list = nullptr;
        std::vector<Column> columns;
        bool sortable = false;
        std::optional<tasks::TaskSort> sort;
        bool ascending = true;
        tasks::TaskRows source;            // as given to Show (unsorted)
        tasks::TaskGrouping grouping = tasks::TaskGrouping::Project;
        std::vector<tasks::TaskRow> rows;  // as shown (sorted)
        bool fitted = false;
        UINT columnsDpi = 0;
        bool filling = false; // the check boxes change while the list is filled: not the user's
    };
}
