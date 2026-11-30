#pragma once

// "Aufgabe bearbeiten": a modal dialog (a dialog resource, comctl32 controls) with the task's title, its category (a
// combo box offering the categories already used; a new one may be typed), its description (several lines), its due
// date ("Fällig am:" check box + date picker) and its page link (keep / remove, or link the page in view). It only
// asks; TasksPane writes the line.

#include "xournal/model/TodoTxt.h"

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

namespace xournal::app::TaskEditDialog
{
    struct Values
    {
        std::wstring text;              // the title: the description without category, due:, doc: and desc:
        std::wstring category;          // as typed (empty: none)
        std::wstring details;           // the description, lines separated by LF
        std::optional<Date> due;
        bool link = false;              // keep the link (or link the page in view when there is none)
    };

    /// `categories`: offered in the combo box; `linkText`: what the task links to ("Blatt 3.xopp, Seite 2"), empty when
    /// it has no link; `canLink`: a page is in view that a task without link could get. Nothing when cancelled.
    std::optional<Values> Show(HWND owner, Values const& values, std::vector<std::wstring> const& categories,
        std::wstring const& linkText, bool canLink);
}
