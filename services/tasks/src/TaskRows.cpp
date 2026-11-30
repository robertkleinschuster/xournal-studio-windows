#include "xournal/tasks/TaskRows.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"

#include <windows.h>

#include <algorithm>
#include <format>
#include <iterator>
#include <string_view>
#include <tuple>

namespace xournal::tasks
{
    namespace
    {
        SYSTEMTIME Local()
        {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            return now;
        }

        auto Key(Date d) { return std::tuple(d.year, d.month, d.day); }

        ULONGLONG Ticks(Date d)
        {
            SYSTEMTIME st{ static_cast<WORD>(d.year), static_cast<WORD>(d.month), 0, static_cast<WORD>(d.day) };
            FILETIME ft{};
            if (!SystemTimeToFileTime(&st, &ft))
            {
                ThrowLastError("SystemTimeToFileTime");
            }
            return ULARGE_INTEGER{ ft.dwLowDateTime, ft.dwHighDateTime }.QuadPart;
        }

        // Words split at whitespace; a project or context is a word of '+' or '@' and at least one more character.
        std::wstring WithoutProjectsAndContexts(std::wstring_view text)
        {
            std::wstring kept;
            size_t at = 0;
            while (at < text.size())
            {
                size_t start = text.find_first_not_of(L" \t", at);
                if (start == std::wstring_view::npos) break;
                size_t end = std::min(text.find_first_of(L" \t", start), text.size());
                std::wstring_view word = text.substr(start, end - start);
                if (!(word.size() > 1 && (word[0] == L'+' || word[0] == L'@')))
                {
                    if (!kept.empty()) kept += L' ';
                    kept += word;
                }
                at = end;
            }
            return kept;
        }

        constexpr ULONGLONG TicksPerDay = 24ULL * 60 * 60 * 10'000'000;

        Date AddDays(Date d, int days)
        {
            ULARGE_INTEGER value{};
            value.QuadPart = Ticks(d) + static_cast<ULONGLONG>(days) * TicksPerDay;
            FILETIME ft{ value.LowPart, value.HighPart };
            SYSTEMTIME st{};
            if (!FileTimeToSystemTime(&ft, &st))
            {
                ThrowLastError("FileTimeToSystemTime");
            }
            return { st.wYear, st.wMonth, st.wDay };
        }

        int DaysBetween(Date from, Date to)
        {
            auto a = static_cast<long long>(Ticks(from) / TicksPerDay), b = static_cast<long long>(Ticks(to) / TicksPerDay);
            return static_cast<int>(b - a);
        }

        // "Mo 24.11." in German, as Windows formats it.
        std::wstring DayText(Date d)
        {
            SYSTEMTIME st{ static_cast<WORD>(d.year), static_cast<WORD>(d.month), 0, static_cast<WORD>(d.day) };
            wchar_t text[64]{};
            if (!GetDateFormatEx(L"de-AT", 0, &st, L"ddd dd.MM.", text, ARRAYSIZE(text), nullptr))
            {
                ThrowLastError("GetDateFormatEx");
            }
            return text;
        }

        void Describe(TaskRow& row, Date today)
        {
            auto due = row.task.Due();
            if (!due)
            {
                return;
            }
            auto time = row.task.Time();
            SYSTEMTIME now = Local();
            row.overdue = !row.task.done && (Key(*due) < Key(today) ||
                (*due == today && time && std::tuple(time->hour, time->minute) < std::tuple<int, int>(now.wHour, now.wMinute)));
            // Windows' dates start in 1601 (SystemTimeToFileTime, GetDateFormatEx fail before): an earlier due date (valid
            // todo.txt) is long past and shown as written.
            constexpr int FirstWindowsYear = 1601;
            if (due->year < FirstWindowsYear)
            {
                row.dueDays = -1;
                row.dueText = TodoTxt::FormatDate(*due);
                return;
            }
            row.dueDays = DaysBetween(today, *due);
            row.dueSoon = row.dueDays <= 1;
            std::wstring day = row.dueDays == 0 ? L"heute" : row.dueDays == 1 ? L"morgen" : DayText(*due);
            std::wstring at = time ? std::format(L" {:02}:{:02}", time->hour, time->minute) : L"";
            row.dueText = day + at;
        }

        void AddNames(std::vector<std::wstring>& into, std::vector<std::wstring> const& names)
        {
            for (auto const& name : names)
            {
                if (std::ranges::find(into, name) == into.end()) into.push_back(name);
            }
        }

        // The group names of an open row under a grouping, in the order the groups are shown; empty: the "Ohne ..." group.
        std::optional<std::wstring> GroupName(TaskRow const& row, TaskGrouping grouping)
        {
            switch (grouping)
            {
            case TaskGrouping::Project: return row.projects.empty() ? std::nullopt : std::optional(L"+" + row.projects.front());
            case TaskGrouping::Context: return row.contexts.empty() ? std::nullopt : std::optional(L"@" + row.contexts.front());
            case TaskGrouping::Priority:
                return row.task.priority ? std::optional(std::format(L"({})", *row.task.priority)) : std::nullopt;
            case TaskGrouping::Due:
                if (!row.task.Due()) return std::nullopt;
                return std::wstring(row.overdue ? L"Überfällig" : row.dueDays <= 0 ? L"Heute" : row.dueDays == 1 ? L"Morgen" : L"Später");
            case TaskGrouping::None: return std::wstring(L"Offen");
            }
            return std::nullopt;
        }

        wchar_t const* WithoutName(TaskGrouping grouping)
        {
            switch (grouping)
            {
            case TaskGrouping::Project: return L"Ohne Projekt";
            case TaskGrouping::Context: return L"Ohne Kontext";
            case TaskGrouping::Priority: return L"Ohne Priorität";
            case TaskGrouping::Due: return L"Ohne Fälligkeit";
            case TaskGrouping::None: return L"Offen";
            }
            return L"Offen";
        }
    }

    bool TaskRows::NameBefore(std::wstring const& a, std::wstring const& b)
    {
        int order = CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(),
            static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()), nullptr, nullptr, 0);
        if (!order) ThrowLastError("CompareStringEx (task names)");
        return order == CSTR_EQUAL ? a < b : order == CSTR_LESS_THAN;
    }

    Date Today()
    {
        SYSTEMTIME now = Local();
        return { now.wYear, now.wMonth, now.wDay };
    }

    TaskRows TaskRows::From(std::vector<std::wstring> const& lines, std::filesystem::path const& taskFile, bool withDone)
    {
        Date today = Today();
        TaskRows result;
        std::vector<TaskRow> open, done;
        for (auto const& line : lines)
        {
            auto task = TodoTxt::Parse(line);
            if (!task)
            {
                continue;
            }
            TaskRow row{ line, *task };
            row.projects = task->Projects();
            row.contexts = task->Contexts();
            row.title = TodoTxt::SetProject(task->Title(), std::nullopt);
            if (row.title.empty()) row.title = task->Title().empty() ? task->description : task->Title();
            row.words = WithoutProjectsAndContexts(row.title);
            if (row.words.empty()) row.words = row.title;
            AddNames(result.projects, row.projects);
            AddNames(result.contexts, row.contexts);
            if (auto doc = task->Tag(L"doc"))
            {
                row.link = TodoTxt::ResolveDocumentLink(taskFile, *doc);
                if (row.link)
                {
                    row.linkText = row.link->first.filename().native() +
                        (row.link->second >= 0 ? std::format(L", Seite {}", row.link->second + 1) : L"");
                    row.pageText = row.link->second >= 0 ? std::format(L"S. {}", row.link->second + 1) : L"Dokument";
                }
                else
                {
                    Log(std::format("tasks: doc: link '{}' is no path (shown without link)", ToUtf8(*doc)));
                }
            }
            Describe(row, today);
            (task->done ? done : open).push_back(std::move(row));
        }
        auto dueKey = [](TaskRow const& r)
        {
            auto due = r.task.Due();
            auto time = r.task.Time();
            return std::tuple(due ? Key(*due) : std::tuple(9999, 99, 99), time ? std::tuple(time->hour, time->minute) : std::tuple(99, 99));
        };
        std::ranges::stable_sort(open, [&](TaskRow const& a, TaskRow const& b) { return dueKey(a) < dueKey(b); });
        std::ranges::stable_sort(done, [](TaskRow const& a, TaskRow const& b)
        {
            auto ka = a.task.completed ? Key(*a.task.completed) : std::tuple(0, 0, 0);
            auto kb = b.task.completed ? Key(*b.task.completed) : std::tuple(0, 0, 0);
            return ka > kb;
        });
        std::ranges::sort(result.projects, NameBefore);
        std::ranges::sort(result.contexts, NameBefore);
        result.rows = std::move(open);
        if (withDone)
        {
            std::ranges::move(done, std::back_inserter(result.rows));
        }
        return result;
    }

    std::vector<TaskGroup> TaskRows::Groups(TaskGrouping grouping) const
    {
        // The named groups in their order: projects/contexts as sorted, priorities A-Z, due dates by nearness.
        std::vector<std::wstring> names;
        switch (grouping)
        {
        case TaskGrouping::Project: for (auto const& p : projects) names.push_back(L"+" + p); break;
        case TaskGrouping::Context: for (auto const& c : contexts) names.push_back(L"@" + c); break;
        case TaskGrouping::Priority: for (wchar_t p = L'A'; p <= L'Z'; ++p) names.push_back(std::format(L"({})", p)); break;
        case TaskGrouping::Due: names = { L"Überfällig", L"Heute", L"Morgen", L"Später" }; break;
        case TaskGrouping::None: names = { L"Offen" }; break;
        }
        std::vector<TaskGroup> groups;
        for (auto const& name : names) groups.push_back({ name });
        TaskGroup without{ WithoutName(grouping) }, finished{ L"Erledigt" };
        for (size_t i = 0; i < rows.size(); ++i)
        {
            TaskRow const& row = rows[i];
            TaskGroup* group = &without;
            if (row.task.done)
            {
                group = &finished;
            }
            else if (auto name = GroupName(row, grouping))
            {
                auto found = std::ranges::find(groups, *name, &TaskGroup::name);
                if (found != groups.end()) group = &*found;
            }
            group->rows.push_back(i);
            if (row.overdue) ++group->overdue;
        }
        if (grouping != TaskGrouping::None) groups.push_back(std::move(without));
        groups.push_back(std::move(finished));
        std::erase_if(groups, [](TaskGroup const& g) { return g.rows.empty(); });
        return groups;
    }

    namespace
    {
        bool Passes(TaskRow const& row, TaskFilter const& filter)
        {
            auto has = [&](std::vector<std::wstring> const& names, wchar_t mark)
            {
                if (filter.value == WithoutName(filter.by)) return names.empty();
                return std::ranges::any_of(names, [&](std::wstring const& n) { return mark + n == filter.value; });
            };
            switch (filter.by)
            {
            case TaskGrouping::None: return true;
            case TaskGrouping::Project: return has(row.projects, L'+');
            case TaskGrouping::Context: return has(row.contexts, L'@');
            case TaskGrouping::Priority:
            case TaskGrouping::Due:
                if (row.task.done) return false;
                return GroupName(row, filter.by).value_or(WithoutName(filter.by)) == filter.value;
            }
            return true;
        }

        std::optional<std::tuple<int, int, int>> SortDate(TaskRow const& row, TaskSort by)
        {
            std::optional<Date> date = by == TaskSort::Due ? row.task.Due() : by == TaskSort::Created ? row.task.created : row.task.completed;
            return date ? std::optional(Key(*date)) : std::nullopt;
        }

        std::wstring const* SortName(TaskRow const& row, TaskSort by)
        {
            auto const& names = by == TaskSort::Projects ? row.projects : row.contexts;
            return names.empty() ? nullptr : &names.front();
        }

        bool IsEmpty(TaskRow const& row, TaskSort by)
        {
            switch (by)
            {
            case TaskSort::Title: return row.title.empty();
            case TaskSort::Priority: return !row.task.priority;
            case TaskSort::Projects:
            case TaskSort::Contexts: return !SortName(row, by);
            case TaskSort::Page: return !row.link;
            case TaskSort::Due:
            case TaskSort::Created:
            case TaskSort::Completed: return !SortDate(row, by);
            }
            return true;
        }

        // Both values present: -1, 0 or 1.
        int Compare(TaskRow const& a, TaskRow const& b, TaskSort by)
        {
            auto order = [](auto const& x, auto const& y) { return x < y ? -1 : y < x ? 1 : 0; };
            auto names = [](std::wstring const& x, std::wstring const& y)
            {
                return x == y ? 0 : TaskRows::NameBefore(x, y) ? -1 : 1;
            };
            switch (by)
            {
            case TaskSort::Title: return names(a.title, b.title);
            case TaskSort::Priority: return order(*a.task.priority, *b.task.priority);
            case TaskSort::Projects:
            case TaskSort::Contexts: return names(*SortName(a, by), *SortName(b, by));
            case TaskSort::Page:
            {
                int file = names(a.link->first.native(), b.link->first.native());
                return file ? file : order(a.link->second, b.link->second);
            }
            case TaskSort::Due:
            case TaskSort::Created:
            case TaskSort::Completed: return order(*SortDate(a, by), *SortDate(b, by));
            }
            return 0;
        }
    }

    TaskRows TaskRows::Filtered(TaskFilter const& filter) const
    {
        TaskRows result;
        result.projects = projects;
        result.contexts = contexts;
        for (auto const& row : rows)
        {
            if (Passes(row, filter)) result.rows.push_back(row);
        }
        return result;
    }

    TaskRows TaskRows::Sorted(TaskSort by, bool ascending) const
    {
        auto before = [&](TaskRow const& a, TaskRow const& b)
        {
            if (a.task.done != b.task.done) return !a.task.done; // open first
            bool emptyA = IsEmpty(a, by), emptyB = IsEmpty(b, by);
            if (emptyA || emptyB) return !emptyA && emptyB;    // empty values last, in both directions
            int order = Compare(a, b, by);
            return ascending ? order < 0 : order > 0;
        };
        TaskRows result = *this;
        std::ranges::stable_sort(result.rows, before);
        return result;
    }

    std::vector<std::pair<TaskFilter, size_t>> TaskRows::FilterCounts() const
    {
        std::vector<std::pair<TaskFilter, size_t>> counts;
        auto add = [&](TaskGrouping by, std::wstring const& name)
        {
            TaskFilter filter{ by, name };
            size_t count = static_cast<size_t>(std::ranges::count_if(rows, [&](TaskRow const& r) { return !r.task.done && Passes(r, filter); }));
            if (count > 0) counts.push_back({ filter, count });
        };
        for (auto const& p : projects) add(TaskGrouping::Project, L"+" + p);
        add(TaskGrouping::Project, WithoutName(TaskGrouping::Project));
        for (auto const& c : contexts) add(TaskGrouping::Context, L"@" + c);
        add(TaskGrouping::Context, WithoutName(TaskGrouping::Context));
        for (wchar_t p = L'A'; p <= L'Z'; ++p) add(TaskGrouping::Priority, std::format(L"({})", p));
        add(TaskGrouping::Priority, WithoutName(TaskGrouping::Priority));
        for (auto name : { L"Überfällig", L"Heute", L"Morgen", L"Später" }) add(TaskGrouping::Due, name);
        add(TaskGrouping::Due, WithoutName(TaskGrouping::Due));
        return counts;
    }

    wchar_t const* GroupingKey(TaskGrouping grouping)
    {
        switch (grouping)
        {
        case TaskGrouping::Project: return L"project";
        case TaskGrouping::Context: return L"context";
        case TaskGrouping::Priority: return L"priority";
        case TaskGrouping::Due: return L"due";
        case TaskGrouping::None: return L"none";
        }
        return L"project";
    }

    TaskGrouping GroupingFromKey(std::wstring_view key)
    {
        for (auto grouping : { TaskGrouping::Project, TaskGrouping::Context, TaskGrouping::Priority, TaskGrouping::Due, TaskGrouping::None })
        {
            if (key == GroupingKey(grouping)) return grouping;
        }
        return TaskGrouping::Project;
    }
}
