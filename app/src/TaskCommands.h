#pragma once

// The changes to the project folder's todo.txt (services' TaskFile), shared by the Aufgaben side pane and the todo.txt
// tab: a new task (optional project, due date and link to the page in view - doc: tag as the GTK Xournal Studio wrote),
// completing or reopening, editing in place (F2; due: and doc: kept) or with TaskEditDialog, the priority, deleting
// (asked), opening the linked page, and a task's native context menu. Every change rewrites only its own line; nothing
// is written while a sync runs. After every attempt the views are told to show the file again (`AddChangedListener`).

#include "NewTaskForm.h"
#include "TaskRows.h"
#include "MessageKind.h"

#include "xournal/tasks/TaskFile.h"

#include <windows.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace xournal::app
{
    class TaskCommands
    {
    public:
        using Messages = std::function<void(std::wstring const&, MessageKind)>;

        explicit TaskCommands(Messages messages) : messages(std::move(messages)) {}

        /// The todo.txt of the folder (nothing: no folder).
        void SetFolder(std::optional<std::filesystem::path> const& folder);
        tasks::TaskFile const* File() const { return file ? &*file : nullptr; }
        /// The rows of the file (empty when there is none); a read error is said and logged.
        TaskRows Read(bool withDone) const;

        bool Add(NewTaskForm::Entry const& entry);
        void Toggle(TaskRow const& row);
        void Edit(HWND owner, TaskRow const& row);
        void Rename(TaskRow const& row, std::wstring const& text);
        void SetPriority(TaskRow const& row, std::optional<wchar_t> priority);
        void Delete(HWND owner, TaskRow const& row);
        void Open(TaskRow const& row);
        void CreateTaskFile();
        /// Erledigte archivieren (asked first): the done tasks move to done.txt next to todo.txt, as todo.txt tools
        /// archive - each line appended there first, then removed here (nothing is lost if a step fails).
        void ArchiveDone(HWND owner);
        /// The task's context menu: Verknüpfte Seite öffnen (the default when linked), Bearbeiten…, Priorität (A-E,
        /// Keine), Löschen.
        void ShowMenu(HWND owner, TaskRow const& row, POINT screen);

        void AddChangedListener(std::function<void()> listener) { changedListeners.push_back(std::move(listener)); }
        void NotifyChanged() const;

        /// The open document (nothing if never saved) and the page in view, for links.
        std::function<std::pair<std::optional<std::filesystem::path>, int>()> currentPage;
        /// True (and said) while a sync runs: the file is not changed then.
        std::function<bool()> refusedWhileSyncing;
        /// A task's linked page should be opened (document, 0-based page or -1).
        std::function<void(std::filesystem::path const&, int)> openRequested;

    private:
        bool Change(char const* what, std::function<bool(tasks::TaskFile&)> const& change);
        bool ReplaceLine(char const* what, TaskRow const& row, TodoTask const& changed);

        Messages messages;
        std::optional<tasks::TaskFile> file;
        std::vector<std::function<void()>> changedListeners;
    };
}
