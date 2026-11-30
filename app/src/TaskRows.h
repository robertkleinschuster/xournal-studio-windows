#pragma once

// The tasks list as the Aufgaben pane shows it: the todo.txt lines parsed (model's TodoTxt), open tasks by due date and
// time (none last), then - if wanted - the done ones, newest first; each with its due text ("heute 10:00", "morgen",
// "Mo 24.11."; whether it is overdue is a flag), its category (first +project tag), its description (desc: tag) and its
// linked page (doc: tag). The categories used anywhere in the file (done tasks too) are listed for choosing.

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
        std::wstring title;     // without key:value tags and the category
        std::optional<std::wstring> category;
        std::wstring details;   // the description (desc:), LF between lines
        std::wstring dueText;   // empty: no due date
        bool overdue = false;
        bool dueSoon = false;   // today or tomorrow
        std::optional<std::pair<std::filesystem::path, int>> link; // document and 0-based page (-1: none)
        std::wstring linkText;  // "Blatt 3.xopp, Seite 2"
    };

    struct TaskRows
    {
        std::vector<TaskRow> rows;
        std::vector<std::wstring> categories; // used in the file, sorted as File Explorer sorts names

        /// Sorted as File Explorer sorts names (CompareStringEx, numbers by value, ignoring case).
        static bool CategoryBefore(std::wstring const& a, std::wstring const& b);

        static TaskRows From(std::vector<std::wstring> const& lines, std::filesystem::path const& taskFile, bool withDone);
    };

    /// Today in local time.
    Date Today();
}
