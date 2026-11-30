#pragma once

// The todo.txt tab: the full view of the project's todo.txt (the Aufgaben side pane is the compact one), laid out as
// todo.txt apps do it (sleek, Simpletask): a TaskFilterTree on the left (Alle Aufgaben, Projekte, Kontexte, Priorität,
// Fälligkeit with counts); on the right the NewTaskForm, a row with "Gruppieren nach", "Erledigte anzeigen" and
// "Erledigte archivieren" (to done.txt), and a full TaskListView (all columns, sortable). The changes are TaskCommands'
// (shared with the side pane); the view shows the file again after each of them.

#include "NewTaskForm.h"
#include "TaskCommands.h"
#include "TaskFilterTree.h"
#include "TaskListView.h"

#include <windows.h>

#include <functional>
#include <memory>

namespace xournal::app
{
    class TodoView
    {
    public:
        TodoView(HWND parent, TaskCommands& commands);
        ~TodoView();
        TodoView(TodoView const&) = delete;
        TodoView& operator=(TodoView const&) = delete;

        HWND Window() const { return window; }
        void Reload();
        void SetGrouping(tasks::TaskGrouping value);
        void SetShowsDone(bool value);
        /// Only an open tab reads the file (after each change); opening it shows the file again.
        void SetActive(bool value);
        /// Entf: the selected task is deleted (asked first); nothing without a selection.
        void DeleteSelected();
        bool HasSelection() const { return list->Selected().has_value(); }

        /// The user chose a grouping / switched done tasks (settings, shared with the Aufgaben pane).
        std::function<void(tasks::TaskGrouping)> groupingChanged;
        std::function<void(bool)> showsDoneChanged;

    private:
        static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp);
        LRESULT Handle(UINT message, WPARAM wp, LPARAM lp);
        void Layout();
        void Add();

        TaskCommands& commands;
        HWND window = nullptr;
        HWND groupLabel = nullptr, groupBox = nullptr, showDoneBox = nullptr, archiveButton = nullptr, noFile = nullptr;
        std::unique_ptr<NewTaskForm> form;
        std::unique_ptr<TaskFilterTree> filter;
        std::unique_ptr<TaskListView> list;
        tasks::TaskGrouping grouping = tasks::TaskGrouping::Project;
        bool showDone = false;
        bool active = false;
        int listener = 0;
    };
}
