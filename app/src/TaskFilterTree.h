#pragma once

// The todo.txt tab's filter (as todo.txt apps offer: sleek's and Simpletask's filter lists): a comctl32 TreeView in File
// Explorer's look with "Alle Aufgaben" and todo.txt's axes - Projekte (+GET, ...), Kontexte (@uni, ...), Priorität
// ((A), ...), Fälligkeit (Überfällig, Heute, ...) - each entry with its count of open tasks; the "Ohne ..." entries
// select the tasks without one. Choosing an entry reports it; the chosen filter is kept when the tree is filled again.

#include "xournal/tasks/TaskRows.h"

#include <windows.h>
#include <commctrl.h>

#include <functional>
#include <vector>

namespace xournal::app
{
    class TaskFilterTree
    {
    public:
        TaskFilterTree(HWND parent, int id);
        TaskFilterTree(TaskFilterTree const&) = delete;
        TaskFilterTree& operator=(TaskFilterTree const&) = delete;

        HWND Window() const { return tree; }
        /// Fills the tree from all rows (open ones counted); the chosen filter stays chosen while it has tasks.
        void Show(tasks::TaskRows const& all);
        tasks::TaskFilter Selected() const { return selected; }

        /// The parent forwards the tree's WM_NOTIFY here.
        LRESULT OnNotify(NMHDR const& note);

        /// Another filter was chosen.
        std::function<void()> changed;

    private:
        HWND tree = nullptr;
        std::vector<tasks::TaskFilter> filters; // an item's lParam is its index; 0 = Alle Aufgaben
        tasks::TaskFilter selected;
        bool filling = false;
    };
}
