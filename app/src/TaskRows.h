#pragma once

// The tasks list as the Aufgaben views show it: the todo.txt lines parsed (model's TodoTxt), open tasks by due date and
// time (none last), then - if wanted - the done ones, newest first; each with its due text ("heute 10:00", "morgen",
// "Mo 24.11."; whether it is overdue is a flag), its projects and contexts and its linked page (doc: tag). The projects
// and contexts used anywhere in the file (done tasks too) are listed for choosing.
//
// Grouping (todo.txt's axes): by the first project ("+GET"), the first context ("@uni"), the priority ("(A)"), the due
// date (Überfällig, Heute, Morgen, Später) or not at all; the tasks without one follow ("Ohne Projekt", ...), the done
// ones come last ("Erledigt").

#include "xournal/model/TodoTxt.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace xournal::app
{
    struct TaskRow
    {
        std::wstring line;      // as in the file (changes look it up by this)
        TodoTask task;
        std::wstring title;     // without key:value tags and the first project
        std::wstring dueText;   // empty: no due date
        bool overdue = false;
        bool dueSoon = false;   // today or tomorrow
        int dueDays = 0;        // days from today (with a due date)
        std::vector<std::wstring> projects, contexts;
        std::optional<std::pair<std::filesystem::path, int>> link; // document and 0-based page (-1: none)
        std::wstring linkText;  // "Blatt 3.xopp, Seite 2"
        std::wstring pageText;  // "S. 2" ("Dokument" without page): the link column
    };

    enum class TaskGrouping { Project, Context, Priority, Due, None };

    struct TaskGroup
    {
        std::wstring name;          // "+GET", "Ohne Projekt", "Erledigt", ...
        std::vector<size_t> rows;   // indexes into TaskRows::rows, in list order
        size_t overdue = 0;
    };

    struct TaskRows
    {
        std::vector<TaskRow> rows;
        std::vector<std::wstring> projects, contexts; // used in the file, sorted as File Explorer sorts names

        static TaskRows From(std::vector<std::wstring> const& lines, std::filesystem::path const& taskFile, bool withDone);

        /// The groups in their order; groups without tasks are left out.
        std::vector<TaskGroup> Groups(TaskGrouping grouping) const;

        /// Sorted as File Explorer sorts names (CompareStringEx, numbers by value, ignoring case; ties ordinal).
        static bool NameBefore(std::wstring const& a, std::wstring const& b);
    };

    /// The setting's text of a grouping ("project", "context", "priority", "due", "none") and back (unknown: Project).
    wchar_t const* GroupingKey(TaskGrouping grouping);
    TaskGrouping GroupingFromKey(std::wstring_view key);

    /// Today in local time.
    Date Today();
}
