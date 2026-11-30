#pragma once

// One line of a todo.txt file, read and written exactly by its format rules (https://github.com/todotxt/todo.txt):
// "x" + completion date + creation date, or priority "(A)" + creation date, only at the very start of the line; then the
// description, kept verbatim (tags of other apps included), so a task is written back as other apps wrote it. In the
// description: projects ("+GET"), contexts ("@uni") and key:value tags ("due:2026-11-05"; the key holds no colon, the
// value no whitespace). The app's own tags: due:, time: (the due time), doc: (a linked document page), pri: (the
// priority of a done task, as todo.txt apps keep it).
//
// The app groups by a task's first project (todo.txt's own term; the list offers the projects used in the file).

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xournal
{
    struct Date
    {
        int year = 0, month = 0, day = 0;
        bool operator==(Date const&) const = default;
    };

    struct TimeOfDay
    {
        int hour = 0, minute = 0;
        bool operator==(TimeOfDay const&) const = default;
    };

    struct TodoTask
    {
        bool done = false;
        std::optional<wchar_t> priority;
        std::optional<Date> completed;
        std::optional<Date> created;
        std::wstring description;

        /// The value of the first key:value tag with this key, as todo.txt defines tags: the key = the token up to its
        /// first colon (no whitespace, no colon, at least one character), the value = the rest (no whitespace, at least
        /// one character; colons allowed: time:10:30). "10:30" is a tag with the key "10", "https://x" one with "https".
        std::optional<std::wstring> Tag(std::wstring_view key) const;
        /// due:YYYY-MM-DD.
        std::optional<Date> Due() const;
        /// time:HH:MM, the due time (kept apart from due: so other apps still understand the date).
        std::optional<TimeOfDay> Time() const;
        /// The description without its key:value tags, for showing. A display rule, not the format's: tags a person reads
        /// as text stay - times of day (a key that does not start with a letter: "10:30") and links ("https://...").
        std::wstring Title() const;
        /// The first project without '+' (nothing: none).
        std::optional<std::wstring> Project() const;
        /// All projects / contexts without '+' / '@', in the order they appear, each once (case-sensitive).
        std::vector<std::wstring> Projects() const;
        std::vector<std::wstring> Contexts() const;

        /// Done today. The priority goes into a pri: tag, as todo.txt apps do (a done task has none).
        TodoTask Complete(Date today) const;
        /// Open again (the priority back from pri:).
        TodoTask Reopen() const;

        std::wstring ToString() const;
    };

    namespace TodoTxt
    {
        /// Parses a line; nothing for blank lines.
        std::optional<TodoTask> Parse(std::wstring_view line);
        std::wstring Format(TodoTask const& task);
        /// A new task created today, with an optional due date.
        TodoTask Create(std::wstring_view text, Date today, std::optional<Date> due);
        /// Sets (or with nothing removes) a key:value tag; an existing one keeps its place. The value is literal.
        std::wstring SetTag(std::wstring_view description, std::wstring_view key, std::optional<std::wstring> const& value);
        /// Sets the first project: replaces the first +project (it keeps its place), adds one at the end, or with
        /// nothing removes it.
        std::wstring SetProject(std::wstring_view description, std::optional<std::wstring> const& project);
        /// The project field's change applied to a description: `from` (the project it showed) replaced by `to` where it
        /// stands, or removed (`to` none); `to` added at the end when `from` is not there; a +to already in the text is
        /// kept and +from removed. Nothing changes when `from` == `to` (other projects in the text are never touched).
        std::wstring ReplaceProject(std::wstring_view description, std::optional<std::wstring> const& from,
            std::optional<std::wstring> const& to);
        /// The edit dialog's text (shown without its first +project, which the project field shows) with the field's
        /// project put back: where it stood in `original` (the text with it) when the words before it are unchanged,
        /// else before the unchanged words that followed it, else at the start (it stood there) or the end. Nothing
        /// (empty field) or a +project the text names already: the text as typed.
        std::wstring PutProjectBack(std::wstring_view original, std::wstring_view edited,
            std::optional<std::wstring> const& project);
        /// A typed project name as a +project can hold it: trimmed, without leading '+', whitespace runs as '-' (a
        /// project ends at whitespace). Nothing when empty.
        std::optional<std::wstring> ProjectName(std::wstring_view typed);
        /// The priority of an open task set (A-Z) or removed; a done task's priority is its pri: tag.
        TodoTask WithPriority(TodoTask const& task, std::optional<wchar_t> priority);
        /// The text a task is edited as in the dialog: the description without due: and doc: (shown as the date and the
        /// link); its projects stay in it.
        std::wstring TitleText(TodoTask const& task);

        /// The text an in-place edit starts with: the priority as todo.txt writes it ("(A) ", open tasks only) and the
        /// description without the due: and doc: tags (shown apart as the due date and the link).
        std::wstring EditText(TodoTask const& task);
        /// The task with an edited EditText: an open task's priority read the todo.txt way ("(B) ..." sets it, no
        /// "(X) " removes it), due: and doc: kept as they were, everything else (done, dates) unchanged. A done task's
        /// text is taken as written (todo.txt gives done tasks no priority).
        TodoTask WithEditText(TodoTask const& task, std::wstring_view text);

        /// A date as todo.txt writes it, YYYY-MM-DD, that names a day of the calendar ("2026-02-30" is no date: it stays
        /// text of the description).
        std::optional<Date> ParseDate(std::wstring_view text);
        std::wstring FormatDate(Date date);

        /// The value of a doc: tag linking a document page: relative to the task file's folder with '/' (whitespace,
        /// % and # percent-encoded as UTF-8: they would end the tag or the path), the 1-based page as "#pN" - as the
        /// GTK Xournal Studio wrote.
        std::wstring DocumentLink(std::filesystem::path const& taskFile, std::filesystem::path const& document, int pageIndex);
        /// The document and 0-based page (-1: none) of a doc: value of a task in `taskFile`.
        std::optional<std::pair<std::filesystem::path, int>> ResolveDocumentLink(std::filesystem::path const& taskFile,
            std::wstring_view value);
    }
}
