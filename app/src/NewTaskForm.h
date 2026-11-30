#pragma once

// The Aufgaben tab's form for a new task: its title (Enter adds), its category (a combo box offering the categories
// already used; typing a new one is allowed; it stays for the next task), an optional due date (a "Fällig am:" check box
// that enables the date picker, as Windows' own dialogs offer optional dates), "Mit dieser Seite verknüpfen" and the
// Hinzufügen button. A description is added with Bearbeiten. It only collects; TasksPane writes the task.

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
            std::optional<std::wstring> category; // a valid tag name (TodoTxt::CategoryName)
            std::optional<Date> due;
            bool linkPage = false;
        };

        NewTaskForm(HWND parent, int firstId); // uses ids firstId .. firstId + 6
        ~NewTaskForm();
        NewTaskForm(NewTaskForm const&) = delete;
        NewTaskForm& operator=(NewTaskForm const&) = delete;

        /// Places the controls from `top`; returns the y below them.
        int Layout(int left, int top, int width, int dpi);
        void UpdateFonts();
        void Show(bool shown);
        void EnableLink(bool enabled);
        /// The categories the combo box offers (what is typed stays).
        void SetCategories(std::vector<std::wstring> const& categories);

        Entry Read() const;
        /// After adding: the title, the date and the link cleared; the category stays.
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
        HWND categoryLabel = nullptr, category = nullptr;
        std::vector<std::wstring> offered;
    };
}
