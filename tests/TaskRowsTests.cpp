// TaskRows: the task lists' rows and their grouping by todo.txt's axes (project, context, priority, due date).

#include "TestSupport.h"

#include "TaskRows.h"

#include <gtest/gtest.h>

#include <windows.h>

#include <format>

namespace xournal::tests
{
    using app::TaskGroup;
    using app::TaskGrouping;
    using app::TaskRows;

    namespace
    {
        std::vector<std::wstring> Summary(TaskRows const& rows, TaskGrouping grouping)
        {
            std::vector<std::wstring> lines;
            for (TaskGroup const& group : rows.Groups(grouping))
            {
                std::wstring line = group.name + L":";
                for (size_t i : group.rows) line += L" " + rows.rows[i].title;
                lines.push_back(line);
            }
            return lines;
        }

        std::wstring Due(int days)
        {
            Date today = app::Today();
            SYSTEMTIME st{ static_cast<WORD>(today.year), static_cast<WORD>(today.month), 0, static_cast<WORD>(today.day) };
            FILETIME ft{};
            SystemTimeToFileTime(&st, &ft);
            ULARGE_INTEGER value{ ft.dwLowDateTime, ft.dwHighDateTime };
            value.QuadPart += static_cast<ULONGLONG>(static_cast<long long>(days)) * 24 * 60 * 60 * 10'000'000;
            ft = { value.LowPart, value.HighPart };
            FileTimeToSystemTime(&ft, &st);
            return std::format(L"due:{:04}-{:02}-{:02}", st.wYear, st.wMonth, st.wDay);
        }
    }

    TEST(TaskRows, GroupsByTheFirstProjectContextPriorityAndDueDate)
    {
        std::vector<std::wstring> lines = {
            L"(B) 2026-11-01 Blatt 3 +Mathe @uni " + Due(1),
            L"2026-11-01 HÜ +GET +Mathe @home " + Due(-2),
            L"(A) 2026-11-01 Anrufen @phone",
            L"2026-11-01 Später " + Due(30),
            L"x 2026-11-10 2026-11-01 Fertig +GET pri:C",
        };
        TaskRows rows = TaskRows::From(lines, L"C:\\work\\todo.txt", true);
        EXPECT_EQ((std::vector<std::wstring>{ L"GET", L"Mathe" }), rows.projects);
        EXPECT_EQ((std::vector<std::wstring>{ L"home", L"phone", L"uni" }), rows.contexts);
        // Open tasks by due date (none last); the first project only is left out of the title.
        EXPECT_EQ((std::vector<std::wstring>{ L"+GET: HÜ +Mathe @home", L"+Mathe: Blatt 3 @uni", L"Ohne Projekt: Später Anrufen @phone",
            L"Erledigt: Fertig" }), Summary(rows, TaskGrouping::Project));
        EXPECT_EQ((std::vector<std::wstring>{ L"@home: HÜ +Mathe @home", L"@phone: Anrufen @phone", L"@uni: Blatt 3 @uni",
            L"Ohne Kontext: Später", L"Erledigt: Fertig" }), Summary(rows, TaskGrouping::Context));
        EXPECT_EQ((std::vector<std::wstring>{ L"(A): Anrufen @phone", L"(B): Blatt 3 @uni", L"Ohne Priorität: HÜ +Mathe @home Später",
            L"Erledigt: Fertig" }), Summary(rows, TaskGrouping::Priority));
        EXPECT_EQ((std::vector<std::wstring>{ L"Überfällig: HÜ +Mathe @home", L"Morgen: Blatt 3 @uni", L"Später: Später",
            L"Ohne Fälligkeit: Anrufen @phone", L"Erledigt: Fertig" }), Summary(rows, TaskGrouping::Due));
        EXPECT_EQ((std::vector<std::wstring>{ L"Offen: HÜ +Mathe @home Blatt 3 @uni Später Anrufen @phone", L"Erledigt: Fertig" }),
            Summary(rows, TaskGrouping::None));
        auto groups = rows.Groups(TaskGrouping::Project);
        EXPECT_EQ(1u, groups[0].overdue);
    }

    TEST(TaskRows, GroupingKeysRoundTrip)
    {
        for (auto grouping : { TaskGrouping::Project, TaskGrouping::Context, TaskGrouping::Priority, TaskGrouping::Due, TaskGrouping::None })
        {
            EXPECT_EQ(grouping, app::GroupingFromKey(app::GroupingKey(grouping)));
        }
        EXPECT_EQ(TaskGrouping::Project, app::GroupingFromKey(L"unknown"));
    }
}
