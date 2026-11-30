#pragma once

// The todo.txt tab: a tab after the documents' tabs (as an IDE shows a file of another kind) that holds the TodoView.
// Opened by clicking todo.txt in the explorer or "Vollansicht öffnen" in the Aufgaben pane; shown instead of the
// writing surface while chosen; closed like a document tab (nothing to save: every change is written at once). When
// another document comes into view (opened, a link followed, another tab chosen) the documents are shown again.

#include "TaskCommands.h"
#include "TodoView.h"

#include <windows.h>

#include <functional>
#include <memory>

namespace xournal::app
{
    class TodoTab
    {
    public:
        TodoTab(HWND parent, TaskCommands& commands) : view(std::make_unique<TodoView>(parent, commands)) {}

        TodoView& View() { return *view; }
        bool IsOpen() const { return open; }
        bool IsShown() const { return shown; }

        /// Opens the tab (if needed) and shows it; `document` is the document in view now (see DocumentShown).
        void Open(void const* document);
        /// Shows the documents again (the tab stays open).
        void Hide();
        void Close();
        /// The session shows `document`: when it is another one than when the tab was shown, the documents come back.
        void DocumentShown(void const* document);

        /// The tab strip and the layout must follow (opened, shown, hidden, closed).
        std::function<void()> changed;

    private:
        std::unique_ptr<TodoView> view;
        bool open = false, shown = false;
        void const* documentWhenShown = nullptr;
    };
}
