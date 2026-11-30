// Ported from XournalStudio.Tests/TodoTxtTests.cs (the TaskFile tests belong to the later tasks service).

#include "TestSupport.h"

#include "xournal/model/TodoTxt.h"

#include <gtest/gtest.h>

namespace xournal::tests
{
    namespace
    {
        constexpr Date Today{ 2026, 11, 15 };
    }

    class TodoLinesAreWrittenBackAsTheyWere : public testing::TestWithParam<wchar_t const*> {};

    TEST_P(TodoLinesAreWrittenBackAsTheyWere, Line)
    {
        EXPECT_EQ(GetParam(), TodoTxt::Parse(GetParam())->ToString());
    }

    INSTANTIATE_TEST_SUITE_P(TodoTxt, TodoLinesAreWrittenBackAsTheyWere, testing::Values(
        L"x 2026-11-05 2026-11-01 GET HÜ Abgabe due:2026-11-05 time:18:00",
        L"2026-11-04 Knotenspannungsverfahren Klassisch (Teilklausur)",
        L"x 2026-11-01 Vorbereitung Mathe A VO bzgl. Funktionen  due:2026-10-28",
        L"(A) 2026-11-06 Polynomdivision +Mathe @uni",
        L"Ohne Datum"));

    TEST(TodoTxt, ReadsDatesTagsAndTitle)
    {
        auto task = *TodoTxt::Parse(L"x 2026-11-05 2026-11-01 GET HÜ Abgabe due:2026-11-05 time:18:00 siehe https://x.at/a");
        EXPECT_TRUE(task.done);
        EXPECT_EQ((Date{ 2026, 11, 5 }), task.completed);
        EXPECT_EQ((Date{ 2026, 11, 1 }), task.created);
        EXPECT_EQ((Date{ 2026, 11, 5 }), task.Due());
        EXPECT_EQ((TimeOfDay{ 18, 0 }), task.Time());
        EXPECT_EQ(L"GET HÜ Abgabe siehe https://x.at/a", task.Title());
        EXPECT_FALSE(TodoTxt::Parse(L"   "));
    }

    TEST(TodoTxt, CompletingMovesThePriorityIntoATagAndReopeningBringsItBack)
    {
        auto task = *TodoTxt::Parse(L"(B) 2026-11-06 Polynomdivision due:2026-11-20");
        auto done = task.Complete(Today);
        EXPECT_EQ(L"x 2026-11-15 2026-11-06 Polynomdivision due:2026-11-20 pri:B", done.ToString());
        EXPECT_EQ(L"(B) 2026-11-06 Polynomdivision due:2026-11-20", done.Reopen().ToString());
    }

    TEST(TodoTxt, NewTaskHasTodaysDateAndItsDueDate)
    {
        EXPECT_EQ(L"2026-11-15 GET Altklausur rechnen due:2026-11-20",
            TodoTxt::Create(L" GET Altklausur rechnen ", Today, Date{ 2026, 11, 20 }).ToString());
        EXPECT_EQ(L"a due:2026-12-01 b", TodoTxt::SetTag(L"a due:2026-11-01 b", L"due", L"2026-12-01"));
        EXPECT_EQ(L"a b", TodoTxt::SetTag(L"a due:2026-11-01 b", L"due", std::nullopt));
    }

    TEST(TodoTxt, DocumentLinksAreRelativeEncodedAndResolve)
    {
        TempFolder temp;
        auto todo = temp / L"todo.txt";
        auto doc = temp.Path() / L"GET" / L"UE 3" / L"Blatt#1.xopp";
        auto link = TodoTxt::DocumentLink(todo, doc, 2);
        EXPECT_EQ(L"GET/UE%203/Blatt%231.xopp#p3", link);
        auto resolved = TodoTxt::ResolveDocumentLink(todo, link);
        ASSERT_TRUE(resolved);
        EXPECT_EQ(doc, resolved->first);
        EXPECT_EQ(2, resolved->second);
        auto withoutPage = TodoTxt::ResolveDocumentLink(todo, L"GET/UE%203/Blatt%231.xopp");
        EXPECT_EQ(doc, withoutPage->first);
        EXPECT_EQ(-1, withoutPage->second);
        EXPECT_EQ(L"Ü.xopp", TodoTxt::ResolveDocumentLink(todo, L"%C3%9C.xopp")->first.filename().native()); // UTF-8 escapes
    }

    TEST(TodoTxt, TagValuesAreLiteral)
    {
        EXPECT_EQ(L"a doc:%C3%9C$_.xopp b", TodoTxt::SetTag(L"a doc:old b", L"doc", L"%C3%9C$_.xopp"));
    }

    // key:value as the todo.txt spec defines it: the key = up to the token's first colon (no whitespace, no colon, at
    // least one character), the value = the rest (no whitespace, at least one character, colons allowed). A time or a
    // link in the text is a tag by that rule; only the shown title keeps them visible (a display rule).
    TEST(TodoTxt, TagsAreReadAsTheSpecDefinesThem)
    {
        auto task = *TodoTxt::Parse(L"2026-11-15 Prüfung GET 10:30 Hörsaal i13 siehe https://x.at/a due:2026-11-20 time:9:05");
        EXPECT_EQ(L"30", task.Tag(L"10"));
        EXPECT_EQ(L"//x.at/a", task.Tag(L"https"));
        EXPECT_EQ(L"9:05", task.Tag(L"time"));
        EXPECT_EQ((TimeOfDay{ 9, 5 }), task.Time());
        EXPECT_EQ(L"Prüfung GET 10:30 Hörsaal i13 siehe https://x.at/a", task.Title());
        // No key or no value: no tag.
        auto none = *TodoTxt::Parse(L"a :b c: d::");
        EXPECT_FALSE(none.Tag(L""));
        EXPECT_FALSE(none.Tag(L"c"));
        EXPECT_EQ(L":", none.Tag(L"d"));    // key "d", value ":" (non-whitespace)
        // Any non-whitespace key: "+p:x" is a project and a tag with the key "+p".
        auto both = *TodoTxt::Parse(L"x +p:x @c:1");
        EXPECT_EQ(L"x", both.Tag(L"+p"));
        EXPECT_EQ(L"1", both.Tag(L"@c"));
        EXPECT_EQ(L"p:x", both.Project());
    }

    // The app shows and edits a task's words; projects, contexts and tags are its fields (todo.txt stays the format).
    TEST(TodoTxt, WordsLeaveTheMarkupToTheFields)
    {
        auto task = *TodoTxt::Parse(L"(A) 2026-11-06 Blatt 3 +Mathe um 10:30 @uni due:2026-11-20 doc:Blatt%203.xopp#p2");
        EXPECT_EQ(L"Blatt 3 um 10:30", TodoTxt::Words(task)); // a time reads as text
        EXPECT_EQ(task.ToString(), TodoTxt::WithWords(task, L" Blatt 3  um 10:30 ").ToString()); // unchanged: the same line
        EXPECT_EQ(L"(A) 2026-11-06 Blatt 4 abgeben +Mathe @uni due:2026-11-20 doc:Blatt%203.xopp#p2",
            TodoTxt::WithWords(task, L"Blatt 4 abgeben").ToString());
        EXPECT_EQ(task.ToString(), TodoTxt::WithWords(task, L"  ").ToString()); // empty: nothing
        EXPECT_EQ(L"Neu +GET +Mathe @uni due:2026-11-20 doc:Blatt%203.xopp#p2", TodoTxt::WithWords(task, L"Neu +GET").description);
        // Only the app's own tags are fields: other key:value tags stay words, seen and edited in place.
        auto tagged = *TodoTxt::Parse(L"Lies Kapitel:3 +Mathe rec:1w due:2026-11-20");
        EXPECT_EQ(L"Lies Kapitel:3 rec:1w", TodoTxt::Words(tagged));
        EXPECT_EQ(L"Lies Kapitel:4 rec:1w +Mathe due:2026-11-20", TodoTxt::WithWords(tagged, L"Lies Kapitel:4 rec:1w").description);
        // A project typed into the words that the task has already is kept once.
        EXPECT_EQ(L"Neu +Mathe due:2026-11-20", TodoTxt::WithWords(tagged, L"Neu +Mathe").description);
        auto done = *TodoTxt::Parse(L"x 2026-11-10 2026-11-06 Blatt 3 pri:A");
        EXPECT_EQ(L"Blatt 3", TodoTxt::Words(done));
        EXPECT_EQ(L"x 2026-11-10 2026-11-06 Blatt 4 pri:A", TodoTxt::WithWords(done, L"Blatt 4").ToString());
    }

    // The Projekte / Kontexte fields: all of a task's names, typed or picked as a list.
    TEST(TodoTxt, NameListsChangeOnlyWhatChanged)
    {
        EXPECT_EQ((std::vector<std::wstring>{ L"GET", L"Lineare-Algebra" }), TodoTxt::ProjectNames(L" +GET, Lineare Algebra;GET ,, "));
        EXPECT_EQ((std::vector<std::wstring>{ L"home", L"uni" }), TodoTxt::ContextNames(L"@home; uni"));
        EXPECT_TRUE(TodoTxt::ProjectNames(L" , ").empty());
        std::wstring text = L"HÜ +GET +Mathe @home due:2026-01-01";
        EXPECT_EQ(text, TodoTxt::ReplaceProjects(text, { L"GET", L"Mathe" }, { L"GET", L"Mathe" }));
        EXPECT_EQ(L"HÜ +Mathe @home +ET due:2026-01-01", TodoTxt::ReplaceProjects(text, { L"GET", L"Mathe" }, { L"Mathe", L"ET" }));
        EXPECT_EQ(L"HÜ @home due:2026-01-01", TodoTxt::ReplaceProjects(text, { L"GET", L"Mathe" }, {}));
        EXPECT_EQ(L"HÜ +GET +Mathe @home @uni due:2026-01-01", TodoTxt::ReplaceContexts(text, { L"home" }, { L"home", L"uni" }));
        // A name written twice goes completely when it is taken out.
        EXPECT_EQ(L"x y", TodoTxt::ReplaceProjects(L"+a x +a y", { L"a" }, {}));
        EXPECT_EQ(L"x y +b", TodoTxt::ReplaceProjects(L"+a x +a y", { L"a" }, { L"b" }));
    }

    // The context field: as the project field, for the first @context.
    TEST(TodoTxt, ContextFieldChangesOnlyItsContext)
    {
        std::wstring text = L"HÜ +GET @home @uni";
        EXPECT_EQ(L"HÜ +GET @bib @uni", TodoTxt::ReplaceContext(text, L"home", L"bib"));
        EXPECT_EQ(L"HÜ +GET @uni", TodoTxt::ReplaceContext(text, L"home", std::nullopt));
        EXPECT_EQ(L"Blatt 2 @home", TodoTxt::ReplaceContext(L"Blatt 2", std::nullopt, L"home"));
        EXPECT_EQ(L"Blatt 2 +GET @home due:2026-01-01", TodoTxt::ReplaceContext(L"Blatt 2 +GET due:2026-01-01", std::nullopt, L"home"));
        EXPECT_EQ(L"Blatt 2 +GET due:2026-01-01", TodoTxt::ReplaceProject(L"Blatt 2 due:2026-01-01", std::nullopt, L"GET"));
        EXPECT_EQ(L"zu-Hause", TodoTxt::ContextName(L" @zu  Hause"));
        EXPECT_FALSE(TodoTxt::ContextName(L"@"));
    }

    // The first project: set in place, added at the end, removed; a typed name made a valid project.
    TEST(TodoTxt, FirstProjectIsSetInPlace)
    {
        auto task = *TodoTxt::Parse(L"2026-11-06 Blatt 3 +Mathe +uni due:2026-11-20");
        EXPECT_EQ(L"Mathe", task.Project());
        EXPECT_FALSE(TodoTxt::Parse(L"2026-11-06 Blatt 3 a+b + due:2026-11-20")->Project());
        EXPECT_EQ(L"Blatt 3 +GET +uni due:2026-11-20", TodoTxt::SetProject(task.description, L"GET"));
        EXPECT_EQ(L"Blatt 3 +uni due:2026-11-20", TodoTxt::SetProject(task.description, std::nullopt));
        EXPECT_EQ(L"Blatt 3 +GET", TodoTxt::SetProject(L"Blatt 3", L"GET"));
        EXPECT_EQ(L"Lineare-Algebra", TodoTxt::ProjectName(L"  +Lineare  Algebra "));
        EXPECT_FALSE(TodoTxt::ProjectName(L" + "));
    }

    // The project field's change: only that project changes where it stands; other projects are never touched.
    TEST(TodoTxt, ProjectFieldChangesOnlyItsProject)
    {
        std::wstring text = L"HÜ +GET +Mathe @home";
        EXPECT_EQ(text, TodoTxt::ReplaceProject(text, L"GET", L"GET"));                    // unchanged: as it was
        EXPECT_EQ(L"HÜ +ET +Mathe @home", TodoTxt::ReplaceProject(text, L"GET", L"ET"));   // in place
        EXPECT_EQ(L"HÜ +Mathe @home", TodoTxt::ReplaceProject(text, L"GET", std::nullopt)); // removed
        EXPECT_EQ(L"HÜ +GET @home", TodoTxt::ReplaceProject(text, L"Mathe", L"GET"));        // already there: kept once
        EXPECT_EQ(L"Blatt 2 +Mathe +GET", TodoTxt::ReplaceProject(L"Blatt 2 +Mathe", std::nullopt, L"GET")); // added
        EXPECT_EQ(L"Blatt 2 +GET", TodoTxt::ReplaceProject(L"Blatt 2 +GET", std::nullopt, L"GET"));          // typed already
        EXPECT_EQ(L"+GET erst", TodoTxt::ReplaceProject(L"+GET erst", L"GET", L"GET"));      // not moved
    }

    // Priority: an open task's "(A) ", a done task's pri: tag; anything but A-Z removes it.
    TEST(TodoTxt, PriorityIsSetTheTodoTxtWay)
    {
        auto open = *TodoTxt::Parse(L"2026-11-06 Blatt 3");
        EXPECT_EQ(L"(B) 2026-11-06 Blatt 3", TodoTxt::WithPriority(open, L'B').ToString());
        EXPECT_EQ(L"2026-11-06 Blatt 3", TodoTxt::WithPriority(*TodoTxt::Parse(L"(B) 2026-11-06 Blatt 3"), std::nullopt).ToString());
        EXPECT_EQ(L"2026-11-06 Blatt 3", TodoTxt::WithPriority(open, L'b').ToString());
        auto done = *TodoTxt::Parse(L"x 2026-11-10 2026-11-06 Blatt 3 pri:A");
        EXPECT_EQ(L"x 2026-11-10 2026-11-06 Blatt 3 pri:C", TodoTxt::WithPriority(done, L'C').ToString());
        EXPECT_EQ(L"x 2026-11-10 2026-11-06 Blatt 3", TodoTxt::WithPriority(done, std::nullopt).ToString());
    }

    // Tag values hold no whitespace: a document link percent-encodes every whitespace (UTF-8), '%', '#' and a leading
    // '/' (it would read as a link), and resolves back to the same file.
    TEST(TodoTxt, DocumentLinksEncodeEveryWhitespace)
    {
        TempFolder temp;
        auto todo = temp / L"todo.txt";
        auto doc = temp.Path() / L"a\u00A0b c.xopp";
        auto link = TodoTxt::DocumentLink(todo, doc, -1);
        EXPECT_EQ(L"a%C2%A0b%20c.xopp", link);
        EXPECT_EQ(doc, TodoTxt::ResolveDocumentLink(todo, link)->first);
    }

    // Every example of the todo.txt format rules (github.com/todotxt/todo.txt, README.md), read as the rules say and
    // written back unchanged.
    struct SpecExample
    {
        wchar_t const* line;
        bool done;
        std::optional<wchar_t> priority;
        std::optional<Date> completed, created;
        wchar_t const* description;
    };

    class TodoTxtSpecExamples : public testing::TestWithParam<SpecExample> {};

    TEST_P(TodoTxtSpecExamples, AreReadAsTheRulesSay)
    {
        auto const& example = GetParam();
        auto task = TodoTxt::Parse(example.line);
        ASSERT_TRUE(task);
        EXPECT_EQ(example.done, task->done);
        EXPECT_EQ(example.priority, task->priority);
        EXPECT_EQ(example.completed, task->completed);
        EXPECT_EQ(example.created, task->created);
        EXPECT_EQ(example.description, task->description);
        EXPECT_EQ(example.line, task->ToString());
    }

    INSTANTIATE_TEST_SUITE_P(TodoTxt, TodoTxtSpecExamples, testing::Values(
        // Incomplete tasks, rule 1: a priority only at the very start, uppercase, followed by a space.
        SpecExample{ L"(A) Thank Mom for the meatballs @phone", false, L'A', {}, {}, L"Thank Mom for the meatballs @phone" },
        SpecExample{ L"@GroceryStore pies", false, {}, {}, {}, L"@GroceryStore pies" },
        SpecExample{ L"Really gotta call Mom (A) @phone @someday", false, {}, {}, {}, L"Really gotta call Mom (A) @phone @someday" },
        SpecExample{ L"(b) Get back to the boss", false, {}, {}, {}, L"(b) Get back to the boss" },
        SpecExample{ L"(B)->Submit TPS report", false, {}, {}, {}, L"(B)->Submit TPS report" },
        // Rule 2: the creation date directly after the priority and a space, or first.
        SpecExample{ L"2011-03-02 Document +TodoTxt task format", false, {}, {}, Date{ 2011, 3, 2 }, L"Document +TodoTxt task format" },
        SpecExample{ L"(A) 2011-03-02 Call Mom", false, L'A', {}, Date{ 2011, 3, 2 }, L"Call Mom" },
        SpecExample{ L"(A) Call Mom 2011-03-02", false, L'A', {}, {}, L"Call Mom 2011-03-02" },
        // Complete tasks: "x " lowercase at the very start; a completion date, then a creation date.
        SpecExample{ L"x 2011-03-03 Call Mom", true, {}, Date{ 2011, 3, 3 }, {}, L"Call Mom" },
        SpecExample{ L"x 2011-03-05 2011-03-03 Call Dad", true, {}, Date{ 2011, 3, 5 }, Date{ 2011, 3, 3 }, L"Call Dad" },
        SpecExample{ L"x (A) pay water bill", true, {}, {}, {}, L"(A) pay water bill" },
        SpecExample{ L"x pay gas bill pri:A", true, {}, {}, {}, L"pay gas bill pri:A" },
        SpecExample{ L"x 2011-03-05 2011-03-03 pay electric bill pri:A", true, {}, Date{ 2011, 3, 5 }, Date{ 2011, 3, 3 }, L"pay electric bill pri:A" },
        SpecExample{ L"x 2011-03-29 pay taxes", true, {}, Date{ 2011, 3, 29 }, {}, L"pay taxes" },
        SpecExample{ L"xylophone lesson", false, {}, {}, {}, L"xylophone lesson" },
        SpecExample{ L"X 2012-01-01 Make resolutions", false, {}, {}, {}, L"X 2012-01-01 Make resolutions" },
        SpecExample{ L"(A) x Find ticket prices", false, L'A', {}, {}, L"x Find ticket prices" },
        SpecExample{ L"x 2011-03-02 2011-03-01 Review Tim's pull request +TodoTxtTouch @github", true, {}, Date{ 2011, 3, 2 },
            Date{ 2011, 3, 1 }, L"Review Tim's pull request +TodoTxtTouch @github" },
        // Nothing but the very start counts, and "directly after ... a space" means one space: the rest is description.
        SpecExample{ L" x 2011-03-03 Call Mom", false, {}, {}, {}, L" x 2011-03-03 Call Mom" },
        SpecExample{ L" (A) Call Mom", false, {}, {}, {}, L" (A) Call Mom" },
        SpecExample{ L"(A)  2011-03-02 Call Mom", false, L'A', {}, {}, L" 2011-03-02 Call Mom" },
        SpecExample{ L"x  2011-03-03 Call Mom", true, {}, {}, {}, L" 2011-03-03 Call Mom" },
        SpecExample{ L"2011-03-02  two spaces  kept ", false, {}, {}, Date{ 2011, 3, 2 }, L" two spaces  kept " }));

    // Projects: '+' after a space (or at the start of the description), any non-whitespace, case-sensitive, several.
    TEST(TodoTxt, ProjectsFollowTheRules)
    {
        EXPECT_EQ(L"Family", TodoTxt::Parse(L"(A) Call Mom +Family +PeaceLoveAndHappiness @iphone @phone")->Project());
        EXPECT_FALSE(TodoTxt::Parse(L"Learn how to add 2+2")->Project());
        EXPECT_EQ(L"GarageSale", TodoTxt::Parse(L"+GarageSale signs")->Project());
        EXPECT_EQ(L"Ü-1:2", TodoTxt::Parse(L"x +Ü-1:2")->Project());
        // key:value: the key has no colon, the value may (time:10:30).
        EXPECT_EQ(L"10:30", TodoTxt::Parse(L"Test time:10:30")->Tag(L"time"));
    }
}
