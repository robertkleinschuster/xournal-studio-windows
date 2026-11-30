#include "TaskCommands.h"

#include "MainMenu.h"
#include "Questions.h"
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

    void TaskCommands::NotifyChanged() const
    {
        for (auto const& listener : changedListeners) listener();
    }

    TaskRows TaskCommands::Read(bool withDone) const
    {
        try
        {
            if (file && file->Exists()) return TaskRows::From(file->ReadLines(), file->Path(), withDone);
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

    bool TaskCommands::ReplaceLine(char const* what, TaskRow const& row, TodoTask const& changed)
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
        std::wstring text(Trim(entry.text));
        if (entry.project) text = TodoTxt::SetProject(text, entry.project);
        TodoTask task = TodoTxt::Create(text, Today(), entry.due);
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

    void TaskCommands::Toggle(TaskRow const& row)
    {
        ReplaceLine("complete task", row, row.task.done ? row.task.Reopen() : row.task.Complete(Today()));
    }

    // The dialog shows todo.txt's fields: the description without the first project, due: and doc: (and a done task's
    // pri:), the priority, the project, the due date and the link.
    void TaskCommands::Edit(HWND owner, TaskRow const& row)
    {
        if (!file) return;
        auto [document, page] = currentPage ? currentPage() : std::pair<std::optional<std::filesystem::path>, int>();
        std::wstring text = TodoTxt::TitleText(row.task);
        std::optional<wchar_t> priority = row.task.priority;
        if (row.task.done)
        {
            auto pri = row.task.Tag(L"pri");
            if (pri && pri->size() == 1 && (*pri)[0] >= L'A' && (*pri)[0] <= L'Z') priority = (*pri)[0];
            text = TodoTxt::SetTag(text, L"pri", std::nullopt);
        }
        auto values = TaskEditDialog::Show(owner,
            { text, priority, row.projects.empty() ? L"" : row.projects.front(), row.task.Due(), row.link.has_value() },
            Read(true).projects, row.linkText, document.has_value());
        if (!values)
        {
            return;
        }
        // The project replaces the text's first +project or is added after it; with none chosen the text stays as typed.
        std::wstring description = values->text;
        if (auto project = TodoTxt::ProjectName(values->project))
        {
            description = TodoTxt::SetProject(description, project);
        }
        if (values->due)
        {
            description = TodoTxt::SetTag(description, L"due", TodoTxt::FormatDate(*values->due));
        }
        if (values->link)
        {
            auto doc = row.task.Tag(L"doc");
            std::optional<std::wstring> link = doc ? doc
                : document ? std::optional(TodoTxt::DocumentLink(file->Path(), *document, page)) : std::nullopt;
            if (link) description = TodoTxt::SetTag(description, L"doc", *link);
        }
        TodoTask changed = row.task;
        changed.description = description;
        ReplaceLine("edit task", row, TodoTxt::WithPriority(changed, values->priority));
    }

    // The text edited in place (TodoTxt::EditText): the priority read back, due: and doc: kept as they were.
    void TaskCommands::Rename(TaskRow const& row, std::wstring const& text)
    {
        std::wstring typed(Trim(text));
        if (typed.empty() || typed == TodoTxt::EditText(row.task)) return;
        ReplaceLine("edit task in place", row, TodoTxt::WithEditText(row.task, typed));
    }

    void TaskCommands::SetPriority(TaskRow const& row, std::optional<wchar_t> priority)
    {
        ReplaceLine("set priority", row, TodoTxt::WithPriority(row.task, priority));
    }

    void TaskCommands::Delete(HWND owner, TaskRow const& row)
    {
        if (Questions::Confirm(owner, L"Aufgabe löschen?", std::format(L"„{}“ wird aus der todo.txt entfernt.", row.title), L"Löschen"))
        {
            Change("delete task", [&](tasks::TaskFile& f) { return f.Remove(row.line); });
        }
    }

    void TaskCommands::Open(TaskRow const& row)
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
        tasks::TaskFile archive(file->Path().parent_path() / L"done.txt");
        Change("archive done tasks", [&](tasks::TaskFile& f)
        {
            bool all = true;
            for (auto const& line : done)
            {
                archive.Append(line);
                all = f.Remove(line) && all;
            }
            return all;
        });
    }

    void TaskCommands::ShowMenu(HWND owner, TaskRow const& row, POINT screen)
    {
        HMENU priorities = CreatePopupMenu();
        HMENU menu = CreatePopupMenu();
        if (!menu || !priorities)
        {
            if (menu) DestroyMenu(menu);
            if (priorities) DestroyMenu(priorities);
            ThrowLastError("CreatePopupMenu (task)");
        }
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
            AppendMenuW(priorities, MF_STRING | (current == letter ? MF_CHECKED : 0), MenuPriority + i, text.c_str());
        }
        AppendMenuW(priorities, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(priorities, MF_STRING | (!current ? MF_CHECKED : 0), MenuNoPriority, L"&Keine");
        if (row.link)
        {
            AppendMenuW(menu, MF_STRING, MenuOpenLink, std::format(L"Verknüpfte Seite ö&ffnen ({})", row.linkText).c_str());
            SetMenuDefaultItem(menu, MenuOpenLink, FALSE);
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        AppendMenuW(menu, MF_STRING, MenuEdit, L"&Bearbeiten…");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(priorities), L"&Priorität");
        AppendMenuW(menu, MF_STRING, MenuDelete, L"&Löschen");
        UINT chosen = TrackContextMenu(menu, owner, screen);
        DestroyMenu(menu); // destroys the submenu too
        TaskRow target = row; // the menu ran a message loop: the list may have been refilled meanwhile
        if (chosen == MenuOpenLink) Open(target);
        else if (chosen == MenuEdit) Edit(owner, target);
        else if (chosen == MenuDelete) Delete(owner, target);
        else if (chosen == MenuNoPriority) SetPriority(target, std::nullopt);
        else if (chosen >= MenuPriority && chosen < MenuPriority + MenuPriorities)
            SetPriority(target, static_cast<wchar_t>(L'A' + (chosen - MenuPriority)));
    }
}
