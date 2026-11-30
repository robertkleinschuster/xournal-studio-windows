#include "TaskCommands.h"

#include "MainMenu.h"
#include "Questions.h"
#include "NamePicker.h"
#include "TaskEditDialog.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"
#include "xournal/io/Files.h"

#include <format>

namespace xournal::app
{
    namespace
    {
        enum MenuId : UINT { MenuOpenLink = 1, MenuEdit, MenuDelete, MenuNoPriority, MenuPriority }; // MenuPriority + 0..4 = A..E
        constexpr int MenuPriorities = 5;
    }

    void TaskCommands::SetFolder(std::optional<std::filesystem::path> const& folder)
    {
        file.reset();
        if (folder)
        {
            file.emplace(*folder / L"todo.txt");
        }
        NotifyChanged();
    }

    int TaskCommands::AddChangedListener(std::function<void()> listener)
    {
        changedListeners.emplace_back(nextListener, std::move(listener));
        return nextListener++;
    }

    void TaskCommands::RemoveChangedListener(int id)
    {
        std::erase_if(changedListeners, [id](auto const& entry) { return entry.first == id; });
    }

    void TaskCommands::NotifyChanged() const
    {
        auto listeners = changedListeners; // a listener may add or remove one
        for (auto const& [id, listener] : listeners) listener();
    }

    tasks::TaskRows TaskCommands::Read(bool withDone) const
    {
        try
        {
            if (file && file->Exists()) return tasks::TaskRows::From(file->ReadLines(), file->Path(), withDone);
        }
        catch (...)
        {
            LogException(std::format("tasks: read {}", file ? ToUtf8(file->Path().native()) : ""));
            messages(L"todo.txt konnte nicht gelesen werden (Einzelheiten in errors.log).", MessageKind::Error);
        }
        return {};
    }

    bool TaskCommands::Change(char const* what, std::function<bool(tasks::TaskFile&)> const& change)
    {
        if (!file)
        {
            return false;
        }
        if (refusedWhileSyncing && refusedWhileSyncing())
        {
            NotifyChanged(); // e.g. the check box back to what the file says
            return false;
        }
        bool written = false;
        try
        {
            written = change(*file);
            if (!written)
            {
                messages(L"Die Aufgabe wurde inzwischen geändert (andere App oder Synchronisierung); die Liste ist neu geladen.",
                    MessageKind::Warning);
            }
        }
        catch (...)
        {
            LogException(std::format("tasks: {} in {}", what, ToUtf8(file->Path().native())));
            messages(L"todo.txt konnte nicht geschrieben werden (Einzelheiten in errors.log).", MessageKind::Error);
        }
        NotifyChanged();
        return written;
    }

    bool TaskCommands::ReplaceLine(char const* what, tasks::TaskRow const& row, TodoTask const& changed)
    {
        std::wstring line = changed.ToString();
        if (line == row.line) return false;
        return Change(what, [&](tasks::TaskFile& f) { return f.Replace(row.line, line); });
    }

    bool TaskCommands::Add(NewTaskForm::Entry const& entry)
    {
        if (!file || Trim(entry.text).empty())
        {
            return false;
        }
        // The chosen projects and contexts are added unless the text names them already; typed ones stay.
        std::wstring text = TodoTxt::ReplaceContexts(TodoTxt::ReplaceProjects(Trim(entry.text), {}, entry.projects), {},
            entry.contexts);
        TodoTask task = TodoTxt::Create(text, tasks::Today(), entry.due);
        if (entry.linkPage && currentPage)
        {
            auto [document, page] = currentPage();
            if (document)
            {
                task.description = TodoTxt::SetTag(task.description, L"doc", TodoTxt::DocumentLink(file->Path(), *document, page));
            }
        }
        std::wstring line = task.ToString();
        return Change("add task", [&](tasks::TaskFile& f) { f.Append(line); return true; });
    }

    void TaskCommands::Toggle(tasks::TaskRow const& row)
    {
        ReplaceLine("complete task", row, row.task.done ? row.task.Reopen() : row.task.Complete(tasks::Today()));
    }

    // The dialog shows the task's fields: its words, priority, projects, contexts, due date and link (todo.txt stays the
    // file's notation). Saved unchanged, the line stays as it is.
    void TaskCommands::Edit(HWND owner, tasks::TaskRow const& row)
    {
        if (!file) return;
        auto [document, page] = currentPage ? currentPage() : std::pair<std::optional<std::filesystem::path>, int>();
        std::optional<wchar_t> priority = row.task.priority;
        if (row.task.done)
        {
            auto pri = row.task.Tag(L"pri");
            if (pri && pri->size() == 1 && (*pri)[0] >= L'A' && (*pri)[0] <= L'Z') priority = (*pri)[0];
        }
        // The names as the fields read them back (a name holding ',' or ';' is listed as its parts), so a dialog saved
        // unchanged equals what it showed and the line stays.
        TaskEditDialog::Values shown{ TodoTxt::Words(row.task), priority,
            TodoTxt::ProjectNames(NamePicker::Joined(row.projects)), TodoTxt::ContextNames(NamePicker::Joined(row.contexts)),
            row.task.Due(), row.link.has_value() };
        auto rows = Read(true);
        auto values = TaskEditDialog::Show(owner, shown, rows.projects, rows.contexts, row.linkText, document.has_value());
        if (!values || *values == shown)
        {
            return;
        }
        TodoTask changed = TodoTxt::WithWords(row.task, values->text);
        std::wstring description = TodoTxt::ReplaceProjects(changed.description, shown.projects, values->projects);
        description = TodoTxt::ReplaceContexts(description, shown.contexts, values->contexts);
        // The due date only when it changed: a due: tag the app cannot read (due:morgen) is not shown and stays.
        if (values->due != shown.due)
            description = TodoTxt::SetTag(description, L"due", values->due ? std::optional(TodoTxt::FormatDate(*values->due)) : std::nullopt);
        // The link kept, added (the page in view) or removed; a doc: tag the app cannot resolve is kept as it is.
        auto doc = row.task.Tag(L"doc");
        if (values->link && !doc && document)
            description = TodoTxt::SetTag(description, L"doc", TodoTxt::DocumentLink(file->Path(), *document, page));
        else if (!values->link && row.link)
            description = TodoTxt::SetTag(description, L"doc", std::nullopt);
        changed.description = description;
        ReplaceLine("edit task", row, TodoTxt::WithPriority(changed, values->priority));
    }

    // The words edited in place (TodoTxt::Words): projects, contexts, priority and tags stay as they were.
    void TaskCommands::Rename(tasks::TaskRow const& row, std::wstring const& text)
    {
        std::wstring typed(Trim(text));
        if (typed.empty()) return;
        ReplaceLine("edit task in place", row, TodoTxt::WithWords(row.task, typed)); // unchanged words: the same line
    }

    void TaskCommands::SetPriority(tasks::TaskRow const& row, std::optional<wchar_t> priority)
    {
        ReplaceLine("set priority", row, TodoTxt::WithPriority(row.task, priority));
    }

    void TaskCommands::Delete(HWND owner, tasks::TaskRow const& row)
    {
        if (Questions::Confirm(owner, L"Aufgabe löschen?", std::format(L"„{}“ wird aus der todo.txt entfernt.", row.title), L"Löschen"))
        {
            Change("delete task", [&](tasks::TaskFile& f) { return f.Remove(row.line); });
        }
    }

    void TaskCommands::Open(tasks::TaskRow const& row)
    {
        if (row.link && openRequested)
        {
            Log(std::format("tasks: open {} page {}", ToUtf8(row.link->first.native()), row.link->second));
            openRequested(row.link->first, row.link->second);
        }
    }

    void TaskCommands::CreateTaskFile()
    {
        Change("create todo.txt", [](tasks::TaskFile& f)
        {
            if (!f.Exists()) // another app made one meanwhile: shown, never overwritten
            {
                io::Files::WriteReplacing(f.Path(), {});
            }
            return true;
        });
    }

    void TaskCommands::ArchiveDone(HWND owner)
    {
        if (!file) return;
        std::vector<std::wstring> done;
        try
        {
            for (auto const& line : file->ReadLines())
            {
                if (auto task = TodoTxt::Parse(line); task && task->done) done.push_back(line);
            }
        }
        catch (...)
        {
            LogException("tasks: read for archiving");
            messages(L"todo.txt konnte nicht gelesen werden (Einzelheiten in errors.log).", MessageKind::Error);
            return;
        }
        if (done.empty())
        {
            messages(L"Es gibt keine erledigten Aufgaben zum Archivieren.", MessageKind::Info);
            return;
        }
        if (!Questions::Confirm(owner, L"Erledigte Aufgaben archivieren?",
            std::format(L"{} erledigte Aufgabe(n) werden aus der todo.txt in die done.txt daneben verschoben.", done.size()),
            L"Archivieren"))
        {
            return;
        }
        // The file is read again inside the change (the question ran a message loop: a sync or another app may have
        // changed it): only lines still there and still done move, each appended to done.txt before it is removed.
        tasks::TaskFile archive(file->Path().parent_path() / L"done.txt");
        Change("archive done tasks", [&](tasks::TaskFile& f)
        {
            auto now = f.ReadLines();
            bool all = true;
            for (auto const& line : done)
            {
                auto task = TodoTxt::Parse(line);
                if (std::ranges::find(now, line) == now.end() || !task || !task->done)
                {
                    all = false;
                    continue;
                }
                try
                {
                    archive.Append(line);
                }
                catch (...)
                {
                    LogException(std::format("tasks: append to {}", ToUtf8(archive.Path().native())));
                    messages(L"done.txt konnte nicht geschrieben werden (Einzelheiten in errors.log); die Aufgaben bleiben in der todo.txt.",
                        MessageKind::Error);
                    return true; // said; nothing more is moved
                }
                all = f.Remove(line) && all;
            }
            return all;
        });
    }

    // `row` is a copy: the menu runs a message loop, during which the list may be filled again.
    void TaskCommands::ShowMenu(HWND owner, tasks::TaskRow row, POINT screen)
    {
        HMENU menu = CreatePopupMenu();
        if (!menu) ThrowLastError("CreatePopupMenu (task)");
        HMENU priorities = CreatePopupMenu();
        if (!priorities)
        {
            DestroyMenu(menu);
            ThrowLastError("CreatePopupMenu (task priority)");
        }
        // Owned by `menu` once appended to it (destroyed with it); until then destroyed here on failure.
        bool attached = false;
        auto check = [&](BOOL ok, char const* what)
        {
            if (ok) return;
            DWORD error = GetLastError();
            if (!attached) DestroyMenu(priorities);
            DestroyMenu(menu);
            SetLastError(error);
            ThrowLastError(what);
        };
        std::optional<wchar_t> current = row.task.priority;
        if (row.task.done)
        {
            auto pri = row.task.Tag(L"pri");
            if (pri && pri->size() == 1) current = (*pri)[0];
        }
        for (int i = 0; i < MenuPriorities; ++i)
        {
            wchar_t letter = static_cast<wchar_t>(L'A' + i);
            std::wstring text = std::format(L"&{}", letter);
            check(AppendMenuW(priorities, MF_STRING | (current == letter ? MF_CHECKED : 0), MenuPriority + i, text.c_str()),
                "AppendMenu (task priority)");
        }
        check(AppendMenuW(priorities, MF_SEPARATOR, 0, nullptr), "AppendMenu (task priority)");
        check(AppendMenuW(priorities, MF_STRING | (!current ? MF_CHECKED : 0), MenuNoPriority, L"&Keine"), "AppendMenu (task priority)");
        if (row.link)
        {
            check(AppendMenuW(menu, MF_STRING, MenuOpenLink, std::format(L"Verknüpfte Seite ö&ffnen ({})", row.linkText).c_str()),
                "AppendMenu (task link)");
            check(SetMenuDefaultItem(menu, MenuOpenLink, FALSE), "SetMenuDefaultItem (task link)");
            check(AppendMenuW(menu, MF_SEPARATOR, 0, nullptr), "AppendMenu (task)");
        }
        check(AppendMenuW(menu, MF_STRING, MenuEdit, L"&Bearbeiten…"), "AppendMenu (task)");
        check(AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(priorities), L"&Priorität"), "AppendMenu (task)");
        attached = true;
        check(AppendMenuW(menu, MF_STRING, MenuDelete, L"&Löschen"), "AppendMenu (task)");
        UINT chosen = TrackContextMenu(menu, owner, screen);
        if (!DestroyMenu(menu)) LogError("DestroyMenu (task) failed"); // destroys the submenu too
        if (chosen == MenuOpenLink) Open(row);
        else if (chosen == MenuEdit) Edit(owner, row);
        else if (chosen == MenuDelete) Delete(owner, row);
        else if (chosen == MenuNoPriority) SetPriority(row, std::nullopt);
        else if (chosen >= MenuPriority && chosen < MenuPriority + MenuPriorities)
            SetPriority(row, static_cast<wchar_t>(L'A' + (chosen - MenuPriority)));
    }
}
