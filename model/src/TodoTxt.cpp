#include "xournal/model/TodoTxt.h"

#include "xournal/base/Paths.h"
#include "xournal/base/Text.h"

#include <windows.h>

#include <algorithm>
#include <format>
#include <vector>

namespace xournal
{
    namespace
    {
        struct Token
        {
            size_t start = 0;
            std::wstring_view text;
        };

        std::vector<Token> Tokens(std::wstring_view text)
        {
            std::vector<Token> tokens;
            size_t i = 0;
            while (i < text.size())
            {
                while (i < text.size() && IsSpace(text[i])) ++i;
                size_t start = i;
                while (i < text.size() && !IsSpace(text[i])) ++i;
                if (i > start)
                {
                    tokens.push_back({ start, text.substr(start, i - start) });
                }
            }
            return tokens;
        }

        bool IsLetter(wchar_t c)
        {
            WORD type = 0;
            return GetStringTypeW(CT_CTYPE1, &c, 1, &type) && (type & C1_ALPHA) != 0;
        }

        struct TagParts
        {
            std::wstring_view key, value;
        };

        // A key:value tag exactly as todo.txt defines it: "key must consist of one or more non-whitespace characters, which
        // are not colons. value must consist of non-whitespace characters. A single colon separates the key and value."
        // (a token holds no whitespace; the key ends at its first colon, the value is the rest: time:10:30 has the value
        // 10:30). So "10:30" is a tag with the key "10" and "https://x.at" one with the key "https".
        std::optional<TagParts> AsTag(std::wstring_view token)
        {
            size_t colon = token.find(L':');
            if (colon == std::wstring_view::npos || colon == 0 || colon + 1 >= token.size())
            {
                return std::nullopt;
            }
            return TagParts{ token.substr(0, colon), token.substr(colon + 1) };
        }

        // Showing only (Title), not reading: a tag the title keeps visible because a person reads it as text - a time of
        // day ("10:30": its key does not start with a letter) or a link ("https://...": its value starts with "//").
        bool ReadsAsText(TagParts const& tag) { return !IsLetter(tag.key[0]) || tag.value.starts_with(L"//"); }

        // Runs of two or more whitespace characters become one space, then the ends are trimmed (as the C# app's
        // Regex.Replace(@"\s{2,}", " ").Trim()).
        std::wstring Collapse(std::wstring_view text)
        {
            std::wstring result;
            size_t i = 0;
            while (i < text.size())
            {
                if (!IsSpace(text[i]))
                {
                    result += text[i++];
                    continue;
                }
                size_t start = i;
                while (i < text.size() && IsSpace(text[i])) ++i;
                result += i - start >= 2 ? std::wstring(L" ") : std::wstring(1, text[start]);
            }
            return std::wstring(Trim(result));
        }

        bool AllDigits(std::wstring_view s)
        {
            if (s.empty()) return false;
            for (wchar_t c : s)
            {
                if (c < L'0' || c > L'9') return false;
            }
            return true;
        }

        int ToInt(std::wstring_view digits)
        {
            int value = 0;
            for (wchar_t c : digits) value = value * 10 + (c - L'0');
            return value;
        }

        bool IsValidDate(int y, int m, int d)
        {
            static constexpr int days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
            if (y < 1 || m < 1 || m > 12 || d < 1) return false;
            bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
            return d <= days[m - 1] + (m == 2 && leap ? 1 : 0);
        }

        // A date at the very start, followed by one space (taken) or the end of the line (todo.txt: "directly after
        // priority and a space", "directly after the x, separated by a space"). Further spaces belong to the description.
        std::optional<Date> TakeDate(std::wstring_view& rest)
        {
            if (rest.size() >= 10)
            {
                auto date = TodoTxt::ParseDate(rest.substr(0, 10));
                if (date && (rest.size() == 10 || rest[10] == L' '))
                {
                    rest = rest.substr(std::min<size_t>(11, rest.size()));
                    return date;
                }
            }
            return std::nullopt;
        }

        // "(A) " at the very start: an uppercase letter A-Z in parentheses followed by a space.
        bool StartsWithPriority(std::wstring_view text)
        {
            return text.size() >= 4 && text[0] == L'(' && text[1] >= L'A' && text[1] <= L'Z' && text[2] == L')' && text[3] == L' ';
        }

        int HexValue(wchar_t c)
        {
            if (c >= L'0' && c <= L'9') return c - L'0';
            if (c >= L'a' && c <= L'f') return c - L'a' + 10;
            if (c >= L'A' && c <= L'F') return c - L'A' + 10;
            return -1;
        }

        bool IsEscape(std::wstring_view text, size_t i)
        {
            return i + 2 < text.size() && text[i] == L'%' && HexValue(text[i + 1]) >= 0 && HexValue(text[i + 2]) >= 0;
        }

        // Percent-decoding as Uri.UnescapeDataString: %XX bytes are UTF-8; a run that is not valid UTF-8 stays as written.
        std::wstring Unescape(std::wstring_view text)
        {
            std::wstring result;
            size_t i = 0;
            while (i < text.size())
            {
                if (!IsEscape(text, i))
                {
                    result += text[i++];
                    continue;
                }
                size_t start = i;
                std::string bytes;
                for (; IsEscape(text, i); i += 3)
                {
                    bytes.push_back(static_cast<char>(HexValue(text[i + 1]) * 16 + HexValue(text[i + 2])));
                }
                int size = static_cast<int>(bytes.size());
                int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), size, nullptr, 0);
                if (length <= 0)
                {
                    result += text.substr(start, i - start); // not UTF-8: kept as written, as .NET does
                    continue;
                }
                std::wstring decoded(static_cast<size_t>(length), L'\0');
                MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), size, decoded.data(), length);
                result += decoded;
            }
            return result;
        }
    }

    namespace
    {
        // todo.txt rule 3: '+' after a space (a token's start), then any non-whitespace.
        bool IsProject(std::wstring_view token) { return token.size() > 1 && token[0] == L'+'; }

        // A tag value: todo.txt's key:value values "must consist of non-whitespace characters", so every whitespace
        // character is percent-encoded (its UTF-8 bytes, as Unescape reads them back), and so are '%' and '#' (the
        // escape itself and doc:'s page mark). Everything else stays readable.
        std::wstring Escape(std::wstring_view text)
        {
            std::wstring encoded;
            for (wchar_t c : text)
            {
                if (c == L'/' && encoded.empty())
                {
                    encoded += L"%2F"; // "key://..." would show as a link in the title (ReadsAsText)
                    continue;
                }
                if (c != L'%' && c != L'#' && !IsSpace(c))
                {
                    encoded += c;
                    continue;
                }
                char bytes[4]{};
                int count = WideCharToMultiByte(CP_UTF8, 0, &c, 1, bytes, sizeof(bytes), nullptr, nullptr);
                for (int i = 0; i < count; ++i)
                {
                    encoded += std::format(L"%{:02X}", static_cast<unsigned char>(bytes[i]));
                }
            }
            return encoded;
        }

        // The names of the tokens starting with `mark` ('+' project, '@' context), each once, in order.
        std::vector<std::wstring> Marked(std::wstring_view description, wchar_t mark)
        {
            std::vector<std::wstring> names;
            for (auto const& token : Tokens(description))
            {
                if (token.text.size() > 1 && token.text[0] == mark)
                {
                    std::wstring name(token.text.substr(1));
                    if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(std::move(name));
                }
            }
            return names;
        }

        // What the app shows apart from a task's words: +projects, @contexts and key:value tags (times and links read as
        // text and stay words, as in Title).
        // Only the app's own tags are fields (due: date, time: its time, doc: the link, pri: a done task's priority);
        // other key:value tags ("Kapitel:3", other apps' tags) stay words the person sees and edits.
        bool IsWordsMarkup(std::wstring_view token)
        {
            if (token.size() > 1 && (token[0] == L'+' || token[0] == L'@')) return true;
            auto tag = AsTag(token);
            return tag && (tag->key == L"due" || tag->key == L"time" || tag->key == L"doc" || tag->key == L"pri");
        }

        // The first `mark`ed word `from` replaced by `to` where it stands (further copies of `from` removed), removed
        // (`to` none) or `to` added (`from` not there); a `to` already there is kept once. Nothing changes when
        // `from` == `to`.
        std::wstring ReplaceMarked(std::wstring_view description, wchar_t mark, std::optional<std::wstring> const& from,
            std::optional<std::wstring> const& to)
        {
            if (from == to) return std::wstring(description);
            auto find = [&](std::wstring const& name) -> std::optional<Token>
            {
                for (auto const& token : Tokens(description))
                {
                    if (token.text.size() == name.size() + 1 && token.text[0] == mark && token.text.substr(1) == name) return token;
                }
                return std::nullopt;
            };
            auto old = from ? find(*from) : std::nullopt;
            bool present = to && find(*to);
            if (old)
            {
                std::wstring replaced(description.substr(0, old->start));
                if (to && !present) replaced += mark + *to;
                replaced += description.substr(old->start + old->text.size());
                return ReplaceMarked(Collapse(replaced), mark, from, std::nullopt); // further copies of `from` go too
            }
            if (!to || present) return std::wstring(description);
            // Added after the words and the other projects/contexts, before the key:value tags (as people write them).
            for (auto const& token : Tokens(description))
            {
                auto tag = AsTag(token.text);
                if (tag && !ReadsAsText(*tag))
                {
                    return Collapse(std::wstring(description.substr(0, token.start)) + mark + *to + L" " +
                        std::wstring(description.substr(token.start)));
                }
            }
            return std::wstring(Trim(std::wstring(description) + L" " + mark + *to));
        }

        // A typed name as a +project / @context can hold it: trimmed, without leading marks, whitespace runs as '-'.
        std::optional<std::wstring> MarkedName(std::wstring_view typed, wchar_t mark)
        {
            std::wstring_view rest = Trim(typed);
            while (!rest.empty() && rest[0] == mark) rest = Trim(rest.substr(1));
            std::wstring name;
            for (auto const& token : Tokens(rest))
            {
                if (!name.empty()) name += L'-';
                name += token.text;
            }
            return name.empty() ? std::nullopt : std::optional(name);
        }
    }

    std::optional<std::wstring> TodoTask::Project() const
    {
        for (auto const& token : Tokens(description))
        {
            if (IsProject(token.text)) return std::wstring(token.text.substr(1));
        }
        return std::nullopt;
    }

    std::vector<std::wstring> TodoTask::Projects() const { return Marked(description, L'+'); }
    std::vector<std::wstring> TodoTask::Contexts() const { return Marked(description, L'@'); }

    std::optional<std::wstring> TodoTask::Tag(std::wstring_view key) const
    {
        for (auto const& token : Tokens(description))
        {
            auto tag = AsTag(token.text);
            if (tag && tag->key == key)
            {
                return std::wstring(tag->value);
            }
        }
        return std::nullopt;
    }

    std::optional<Date> TodoTask::Due() const
    {
        auto due = Tag(L"due");
        return due ? TodoTxt::ParseDate(*due) : std::nullopt;
    }

    std::optional<TimeOfDay> TodoTask::Time() const
    {
        auto time = Tag(L"time");
        if (!time)
        {
            return std::nullopt;
        }
        size_t colon = time->find(L':');
        if (colon == std::wstring::npos)
        {
            return std::nullopt;
        }
        std::wstring_view hours = std::wstring_view(*time).substr(0, colon), minutes = std::wstring_view(*time).substr(colon + 1);
        if (!AllDigits(hours) || hours.size() > 2 || !AllDigits(minutes) || minutes.size() != 2)
        {
            return std::nullopt;
        }
        int h = ToInt(hours), m = ToInt(minutes);
        if (h > 23 || m > 59)
        {
            return std::nullopt;
        }
        return TimeOfDay{ h, m };
    }

    std::wstring TodoTask::Title() const
    {
        std::wstring kept;
        size_t from = 0;
        for (auto const& token : Tokens(description))
        {
            auto tag = AsTag(token.text);
            if (tag && !ReadsAsText(*tag))
            {
                kept += description.substr(from, token.start - from);
                from = token.start + token.text.size();
            }
        }
        kept += description.substr(from);
        return Collapse(kept);
    }

    TodoTask TodoTask::Complete(Date today) const
    {
        if (done)
        {
            return *this;
        }
        TodoTask task = *this;
        task.done = true;
        task.completed = today;
        task.priority.reset();
        if (priority)
        {
            task.description = TodoTxt::SetTag(description, L"pri", std::wstring(1, *priority));
        }
        return task;
    }

    TodoTask TodoTask::Reopen() const
    {
        if (!done)
        {
            return *this;
        }
        auto pri = Tag(L"pri");
        bool hasPriority = pri && pri->size() == 1 && (*pri)[0] >= L'A' && (*pri)[0] <= L'Z';
        TodoTask task = *this;
        task.done = false;
        task.completed.reset();
        if (hasPriority)
        {
            task.priority = (*pri)[0];
            task.description = TodoTxt::SetTag(description, L"pri", std::nullopt);
        }
        return task;
    }

    std::wstring TodoTask::ToString() const { return TodoTxt::Format(*this); }

    namespace
    {
        std::vector<std::wstring> MarkedNames(std::wstring_view typed, wchar_t mark)
        {
            std::vector<std::wstring> names;
            size_t from = 0;
            while (from <= typed.size())
            {
                size_t end = typed.find_first_of(L",;", from);
                if (end == std::wstring_view::npos) end = typed.size();
                auto name = MarkedName(typed.substr(from, end - from), mark);
                if (name && std::find(names.begin(), names.end(), *name) == names.end()) names.push_back(*name);
                from = end + 1;
            }
            return names;
        }

        std::wstring ReplaceAllMarked(std::wstring_view description, wchar_t mark, std::vector<std::wstring> const& from,
            std::vector<std::wstring> const& to)
        {
            std::wstring result(description);
            for (auto const& name : from)
            {
                if (std::find(to.begin(), to.end(), name) == to.end()) result = ReplaceMarked(result, mark, name, std::nullopt);
            }
            for (auto const& name : to)
            {
                if (std::find(from.begin(), from.end(), name) == from.end()) result = ReplaceMarked(result, mark, std::nullopt, name);
            }
            return result;
        }
    }

    namespace TodoTxt
    {
        // Exactly as the todo.txt format rules read a line: "x " (lowercase, followed by a space) at the very start marks
        // it complete, then an optional completion date and - only after one - an optional creation date; otherwise an
        // optional "(A) " priority at the very start, then an optional creation date. The rest is the description,
        // verbatim (spaces included), so Format gives the line back unchanged.
        std::optional<TodoTask> Parse(std::wstring_view line)
        {
            if (Trim(line).empty())
            {
                return std::nullopt;
            }
            std::wstring_view rest = line;
            TodoTask task;
            if (rest.starts_with(L"x "))
            {
                task.done = true;
                rest = rest.substr(2);
                if (auto completed = TakeDate(rest))
                {
                    task.completed = completed;
                    task.created = TakeDate(rest);
                }
            }
            else
            {
                if (StartsWithPriority(rest))
                {
                    task.priority = rest[1];
                    rest = rest.substr(4);
                }
                task.created = TakeDate(rest);
            }
            task.description = rest;
            return task;
        }

        std::wstring Format(TodoTask const& task)
        {
            std::wstring line;
            if (task.done)
            {
                line += L"x ";
                if (task.completed)
                {
                    line += FormatDate(*task.completed) + L" ";
                }
            }
            else if (task.priority)
            {
                line += std::format(L"({}) ", *task.priority);
            }
            if (task.created && (!task.done || task.completed))
            {
                line += FormatDate(*task.created) + L" ";
            }
            return line + task.description;
        }

        TodoTask Create(std::wstring_view text, Date today, std::optional<Date> due)
        {
            TodoTask task;
            task.created = today;
            task.description = Trim(text);
            if (due)
            {
                task.description = SetTag(task.description, L"due", FormatDate(*due));
            }
            return task;
        }

        std::wstring SetProject(std::wstring_view description, std::optional<std::wstring> const& project)
        {
            for (auto const& token : Tokens(description))
            {
                if (IsProject(token.text))
                {
                    std::wstring replaced(description.substr(0, token.start));
                    if (project) replaced += L"+" + *project;
                    replaced += description.substr(token.start + token.text.size());
                    return Collapse(replaced);
                }
            }
            if (!project) return std::wstring(description);
            return std::wstring(Trim(std::wstring(description) + L" +" + *project));
        }

        std::wstring ReplaceProject(std::wstring_view description, std::optional<std::wstring> const& from,
            std::optional<std::wstring> const& to)
        {
            return ReplaceMarked(description, L'+', from, to);
        }

        std::wstring ReplaceContext(std::wstring_view description, std::optional<std::wstring> const& from,
            std::optional<std::wstring> const& to)
        {
            return ReplaceMarked(description, L'@', from, to);
        }

        std::optional<std::wstring> ProjectName(std::wstring_view typed) { return MarkedName(typed, L'+'); }
        std::optional<std::wstring> ContextName(std::wstring_view typed) { return MarkedName(typed, L'@'); }

        std::vector<std::wstring> ProjectNames(std::wstring_view typed) { return MarkedNames(typed, L'+'); }
        std::vector<std::wstring> ContextNames(std::wstring_view typed) { return MarkedNames(typed, L'@'); }

        std::wstring ReplaceProjects(std::wstring_view description, std::vector<std::wstring> const& from,
            std::vector<std::wstring> const& to)
        {
            return ReplaceAllMarked(description, L'+', from, to);
        }

        std::wstring ReplaceContexts(std::wstring_view description, std::vector<std::wstring> const& from,
            std::vector<std::wstring> const& to)
        {
            return ReplaceAllMarked(description, L'@', from, to);
        }

        TodoTask WithPriority(TodoTask const& task, std::optional<wchar_t> priority)
        {
            TodoTask changed = task;
            if (priority && (*priority < L'A' || *priority > L'Z')) priority.reset();
            if (task.done)
            {
                changed.description = SetTag(task.description, L"pri", priority ? std::optional(std::wstring(1, *priority)) : std::nullopt);
            }
            else
            {
                changed.priority = priority;
            }
            return changed;
        }

        std::wstring Words(TodoTask const& task)
        {
            std::wstring words;
            for (auto const& token : Tokens(task.description))
            {
                if (IsWordsMarkup(token.text)) continue;
                if (!words.empty()) words += L' ';
                words += token.text;
            }
            return words;
        }

        TodoTask WithWords(TodoTask const& task, std::wstring_view words)
        {
            std::wstring typed = Collapse(words);
            if (typed.empty() || typed == Words(task)) return task;
            TodoTask changed = task;
            changed.description = typed;
            auto typedTokens = Tokens(typed);
            for (auto const& token : Tokens(task.description))
            {
                if (!IsWordsMarkup(token.text)) continue;
                // A project or context typed into the words again is kept once.
                bool again = std::ranges::any_of(typedTokens, [&](Token const& t) { return t.text == token.text; });
                if (!again) changed.description += L" " + std::wstring(token.text);
            }
            return changed;
        }

        std::wstring SetTag(std::wstring_view description, std::wstring_view key, std::optional<std::wstring> const& value)
        {
            std::wstring prefix = std::wstring(key) + L":";
            for (auto const& token : Tokens(description))
            {
                if (token.text.size() > prefix.size() && token.text.starts_with(prefix))
                {
                    std::wstring replaced(description.substr(0, token.start));
                    if (value)
                    {
                        replaced += prefix + *value;
                    }
                    replaced += description.substr(token.start + token.text.size());
                    return Collapse(replaced);
                }
            }
            if (!value)
            {
                return std::wstring(description);
            }
            return std::wstring(Trim(std::wstring(description) + L" " + prefix + *value));
        }

        std::optional<Date> ParseDate(std::wstring_view text)
        {
            if (text.size() != 10 || text[4] != L'-' || text[7] != L'-' || !AllDigits(text.substr(0, 4)) ||
                !AllDigits(text.substr(5, 2)) || !AllDigits(text.substr(8, 2)))
            {
                return std::nullopt;
            }
            Date date{ ToInt(text.substr(0, 4)), ToInt(text.substr(5, 2)), ToInt(text.substr(8, 2)) };
            return IsValidDate(date.year, date.month, date.day) ? std::optional<Date>(date) : std::nullopt;
        }

        std::wstring FormatDate(Date d) { return std::format(L"{:04}-{:02}-{:02}", d.year, d.month, d.day); }

        std::wstring DocumentLink(std::filesystem::path const& taskFile, std::filesystem::path const& document, int pageIndex)
        {
            std::wstring relative = Paths::WithForwardSlashes(Paths::Relative(Paths::DirectoryOf(taskFile), document));
            std::wstring link = Escape(relative);
            return pageIndex >= 0 ? std::format(L"{}#p{}", link, pageIndex + 1) : link;
        }

        std::optional<std::pair<std::filesystem::path, int>> ResolveDocumentLink(std::filesystem::path const& taskFile,
            std::wstring_view value)
        {
            int page = -1;
            size_t hash = value.rfind(L"#p");
            if (hash != std::wstring_view::npos)
            {
                std::wstring_view digits = value.substr(hash + 2);
                if (!AllDigits(digits) || digits.size() > 9 || ToInt(digits) < 1)
                {
                    return std::nullopt;
                }
                page = ToInt(digits) - 1;
                value = value.substr(0, hash);
            }
            std::wstring path = Unescape(value);
            if (path.empty())
            {
                return std::nullopt;
            }
            for (auto& c : path)
            {
                if (c == L'/') c = L'\\';
            }
            return std::pair{ Paths::Full(Paths::DirectoryOf(taskFile) / path), page };
        }
    }
}
