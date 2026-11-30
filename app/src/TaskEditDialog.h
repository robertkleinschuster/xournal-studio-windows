#pragma once

// "Aufgabe bearbeiten": a modal dialog (a dialog resource, comctl32 controls) with todo.txt's fields of a task: its text
// (the description without due: and doc:), its priority (Keine, A-Z), its first project (a combo box offering the
// projects already used; a new one may be typed; changing it changes that +project in the text), its due date ("Fällig am:" check box + date picker) and
// its page link (keep / remove, or link the page in view). It only asks; TaskCommands writes the line.

#include "xournal/model/TodoTxt.h"

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

namespace xournal::app::TaskEditDialog
{
    struct Values
    {
        std::wstring text;              // the description without due: and doc: (its projects stay)
        std::optional<wchar_t> priority;
        std::wstring project;           // as typed (empty: none)
        std::optional<Date> due;
        bool link = false;              // keep the link (or link the page in view when there is none)
        bool operator==(Values const&) const = default;
    };

    /// `projects`: offered in the combo box; `linkText`: what the task links to ("Blatt 3.xopp, Seite 2"), empty when
    /// it has no link; `canLink`: a page is in view that a task without link could get. Nothing when cancelled.
    std::optional<Values> Show(HWND owner, Values const& values, std::vector<std::wstring> const& projects,
        std::wstring const& linkText, bool canLink);
}
