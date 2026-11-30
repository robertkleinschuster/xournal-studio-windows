#pragma once

// The Projekte / Kontexte fields of the task form and the edit dialog: a text box holding the names as a list ("GET,
// Mathe" - typed, or picked) and a button beside it whose menu lists the names used in todo.txt with check marks; a tap
// on one adds it to the list or takes it out (a menu is the native multiple choice that works with the pen and a
// finger). todo.txt's +project / @context notation never shows: TodoTxt::ProjectNames / ContextNames read the list.

#include <windows.h>

#include <string>
#include <vector>

namespace xournal::app::NamePicker
{
    enum class Kind { Projects, Contexts };

    /// The names as the text box shows them.
    std::wstring Joined(std::vector<std::wstring> const& names);
    /// The names the text box lists now.
    std::vector<std::wstring> Read(HWND edit, Kind kind);
    /// The menu below `button` (`owner` gets it): `offered` with check marks for the names in `edit`, plus names typed
    /// there that are new; the chosen one is toggled in `edit`'s list.
    void Show(HWND owner, HWND edit, HWND button, std::vector<std::wstring> const& offered, Kind kind);
}
