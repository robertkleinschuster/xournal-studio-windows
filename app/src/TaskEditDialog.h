#pragma once

// "Aufgabe bearbeiten": a modal dialog (a dialog resource, comctl32 controls) with a task's fields as the app shows them
// (todo.txt stays the file's notation): its words, its priority (Keine, A-Z), its first project and first context
// (combo boxes offering the ones already used; a new one may be typed), its due date ("Fällig am:" check box + date
// picker) and its page link (keep / remove, or link the page in view; a long document name wraps to a second line).
// It only asks; TaskCommands writes the line.

#include "xournal/model/TodoTxt.h"

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

namespace xournal::app::TaskEditDialog
{
    struct Values
    {
        std::wstring text;              // the words (TodoTxt::Words)
        std::optional<wchar_t> priority;
        std::wstring project;           // as typed (empty: none)
        std::wstring context;           // as typed (empty: none)
        std::optional<Date> due;
        bool link = false;              // keep the link (or link the page in view when there is none)
        bool operator==(Values const&) const = default;
    };

    /// `projects`, `contexts`: offered in the combo boxes; `linkText`: what the task links to ("Blatt 3.xopp, Seite 2"), empty when
    /// it has no link; `canLink`: a page is in view that a task without link could get. Nothing when cancelled.
    std::optional<Values> Show(HWND owner, Values const& values, std::vector<std::wstring> const& projects,
        std::vector<std::wstring> const& contexts, std::wstring const& linkText, bool canLink);
}
