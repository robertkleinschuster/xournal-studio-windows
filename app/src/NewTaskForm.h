#pragma once

// The form for a new task (the Aufgaben pane and the todo.txt tab): its words (Enter adds), its projects and contexts
// (NamePicker: a list typed or picked from the used ones - todo.txt's +project and @context, never typed as such; they
// stay for the next task), an optional due date (a "Fällig am:" check box that enables the date picker, as
// Windows' own dialogs offer optional dates), "Mit dieser Seite verknüpfen" and the Hinzufügen button. The priority is
// set with Bearbeiten or the context menu. It only collects; TaskCommands writes the task. The fields take as few rows
// as the width allows (one field per row in the side pane). The todo.txt tab offers no page link: no page is in view
// there.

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
            std::vector<std::wstring> projects; // valid names (TodoTxt::ProjectNames)
            std::vector<std::wstring> contexts; // valid names (TodoTxt::ContextNames)
            std::optional<Date> due;
            bool linkPage = false;
        };

        NewTaskForm(HWND parent, int firstId, bool offersLink); // uses ids firstId .. firstId + 8
        ~NewTaskForm();
        NewTaskForm(NewTaskForm const&) = delete;
        NewTaskForm& operator=(NewTaskForm const&) = delete;

        /// Places the controls from `top`: all in one row when `width` holds them, else the title and Hinzufügen above
        /// the project, the context and the date, else one field per row (labels above their fields when even that is too narrow); returns the y below them.
        int Layout(int left, int top, int width, int dpi);
        void UpdateFonts();
        void Show(bool shown);
        void EnableLink(bool enabled);
        /// The projects and contexts the picker buttons offer.
        void SetOffered(std::vector<std::wstring> const& projects, std::vector<std::wstring> const& contexts);

        Entry Read() const;
        /// After adding: the title, the date and the link cleared; the projects and contexts stay.
        void Clear();

        /// The parent forwards WM_COMMAND; true when it was the form's.
        bool OnCommand(int id);

        /// Enter in the text box or Hinzufügen.
        std::function<void()> submitted;

    private:
        static LRESULT CALLBACK EditProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data);
        void UpdateDueEnabled();

        int addId, hasDueId, projectButtonId, contextButtonId;
        HWND text = nullptr, hasDue = nullptr, due = nullptr, linkPage = nullptr, addButton = nullptr;
        HWND projectLabel = nullptr, project = nullptr, projectButton = nullptr;
        HWND contextLabel = nullptr, context = nullptr, contextButton = nullptr;
        std::vector<std::wstring> offeredProjects, offeredContexts;
        bool offersLink;
    };
}
