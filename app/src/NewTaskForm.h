#pragma once

// The Aufgaben tab's form for a new task: its title (Enter adds), its project (todo.txt's "+project"; a combo box offering
// the projects already used; typing a new one is allowed; it stays for the next task), an optional due date (a "Fällig am:" check box
// that enables the date picker, as Windows' own dialogs offer optional dates), "Mit dieser Seite verknüpfen" and the
// Hinzufügen button. The priority is set with Bearbeiten or the context menu. It only collects; TaskCommands writes the
// task. The fields take as few rows as the width allows (one field per row in the side pane). The todo.txt tab offers no
// page link: no page is in view there.

#include "xournal/model/TodoTxt.h"

#include <windows.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace xournal::app
{
    class NewTaskForm
    {
    public:
        struct Entry
        {
            std::wstring text;
            std::optional<std::wstring> project; // a valid project name (TodoTxt::ProjectName)
            std::optional<Date> due;
            bool linkPage = false;
        };

        NewTaskForm(HWND parent, int firstId, bool offersLink); // uses ids firstId .. firstId + 6
        ~NewTaskForm();
        NewTaskForm(NewTaskForm const&) = delete;
        NewTaskForm& operator=(NewTaskForm const&) = delete;

        /// Places the controls from `top`: all in one row when `width` holds them, else the title and Hinzufügen above
        /// the project and the date, else one field per row (labels above their fields when even that is too narrow); returns the y below them.
        int Layout(int left, int top, int width, int dpi);
        void UpdateFonts();
        void Show(bool shown);
        void EnableLink(bool enabled);
        /// The projects the combo box offers (what is typed stays).
        void SetProjects(std::vector<std::wstring> const& projects);

        Entry Read() const;
        /// After adding: the title, the date and the link cleared; the project stays.
        void Clear();

        /// The parent forwards WM_COMMAND; true when it was the form's.
        bool OnCommand(int id);

        /// Enter in the text box or Hinzufügen.
        std::function<void()> submitted;

    private:
        static LRESULT CALLBACK EditProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
        void UpdateDueEnabled();

        int addId, hasDueId;
        HWND text = nullptr, hasDue = nullptr, due = nullptr, linkPage = nullptr, addButton = nullptr;
        HWND projectLabel = nullptr, project = nullptr;
        std::vector<std::wstring> offered;
        bool offersLink;
    };
}
