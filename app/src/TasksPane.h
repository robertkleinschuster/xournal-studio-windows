#pragma once

// The Aufgaben tab (the compact view of todo.txt; the todo.txt tab is the full one): a NewTaskForm above a compact
// TaskListView, below it "Gruppieren nach" (Projekt, Kontext, Priorität, Fälligkeit, Dokument, Keine),
// "Erledigte anzeigen" and "Vollansicht öffnen". The changes are TaskCommands' (owned here, shared with the todo.txt tab);
// the pane shows the file again after each of them. While the todo.txt tab is in view the pane says so instead of
// showing the same list a second time.

#include "NewTaskForm.h"
#include "TaskCommands.h"
#include "TaskListView.h"
#include "xournal/tasks/TaskRows.h"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>

namespace xournal::app
{
    class TasksPane
    {
    public:
        using Messages = TaskCommands::Messages;

        TasksPane(HWND parent, Messages messages);
        ~TasksPane();
        TasksPane(TasksPane const&) = delete;
        TasksPane& operator=(TasksPane const&) = delete;

        HWND Window() const { return window; }
        TaskCommands& Commands() { return commands; }

        /// Shows the todo.txt of the folder (again: after changes on disk).
        void SetFolder(std::optional<std::filesystem::path> const& folder) { commands.SetFolder(folder); }
        void Reload();

        void SetShowsDone(bool value);
        void SetGrouping(tasks::TaskGrouping value);
        /// The todo.txt tab is in view (or no longer).
        void SetFullViewShown(bool value);

        /// The user switched done tasks on or off / chose a grouping (settings).
        std::function<void(bool)> showsDoneChanged;
        std::function<void(tasks::TaskGrouping)> groupingChanged;
        /// Vollansicht öffnen: the todo.txt tab.
        std::function<void()> fullViewRequested;

    private:
        static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp);
        LRESULT Handle(UINT message, WPARAM wp, LPARAM lp);
        void Layout();
        void Add();

        HWND window = nullptr;
        HWND showDoneBox = nullptr, noFile = nullptr, createButton = nullptr;
        HWND groupLabel = nullptr, groupBox = nullptr, fullViewButton = nullptr;
        TaskCommands commands;
        std::unique_ptr<NewTaskForm> form;
        std::unique_ptr<TaskListView> list;
        bool showDone = false, fullViewShown = false;
        tasks::TaskGrouping grouping = tasks::TaskGrouping::Project;
    };

    /// The "Gruppieren nach" choices in their order (combo box items), shared with the todo.txt tab.
    struct GroupingChoice
    {
        tasks::TaskGrouping grouping;
        wchar_t const* text;
    };
    inline constexpr GroupingChoice GroupingChoices[] = { { tasks::TaskGrouping::Project, L"Projekt" },
        { tasks::TaskGrouping::Context, L"Kontext" }, { tasks::TaskGrouping::Priority, L"Priorität" }, { tasks::TaskGrouping::Due, L"Fälligkeit" },
        { tasks::TaskGrouping::Document, L"Dokument" },
        { tasks::TaskGrouping::None, L"Keine" } };
}
