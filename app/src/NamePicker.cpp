#include "NamePicker.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"
#include "xournal/model/TodoTxt.h"

#include <algorithm>
#include <format>

namespace xournal::app::NamePicker
{
    namespace
    {
        // A menu destroyed when it goes out of scope (TrackPopupMenuEx with TPM_RETURNCMD returns after the choice).
        struct Menu
        {
            HMENU handle = CreatePopupMenu();
            ~Menu() { if (handle && !DestroyMenu(handle)) LogError("DestroyMenu (name picker) failed"); }
        };

        std::wstring TextOf(HWND control)
        {
            int length = GetWindowTextLengthW(control);
            std::wstring value(static_cast<size_t>(length) + 1, L'\0');
            GetWindowTextW(control, value.data(), length + 1);
            value.resize(static_cast<size_t>(length));
            return value;
        }
    }

    std::wstring Joined(std::vector<std::wstring> const& names)
    {
        std::wstring text;
        for (auto const& name : names)
        {
            if (!text.empty()) text += L", ";
            text += name;
        }
        return text;
    }

    std::vector<std::wstring> Read(HWND edit, Kind kind)
    {
        std::wstring text = TextOf(edit);
        return kind == Kind::Projects ? TodoTxt::ProjectNames(text) : TodoTxt::ContextNames(text);
    }

    void Show(HWND owner, HWND edit, HWND button, std::vector<std::wstring> const& offered, Kind kind)
    {
        std::vector<std::wstring> chosen = Read(edit, kind);
        std::vector<std::wstring> items = offered;
        for (auto const& name : chosen)
        {
            if (std::ranges::find(items, name) == items.end()) items.push_back(name); // typed, not in the file yet
        }
        Menu menu;
        if (!menu.handle) ThrowLastError("CreatePopupMenu (name picker)");
        if (items.empty())
        {
            wchar_t const* none = kind == Kind::Projects ? L"Noch keine Projekte – einen Namen eintippen"
                : L"Noch keine Kontexte – einen Namen eintippen";
            if (!AppendMenuW(menu.handle, MF_STRING | MF_GRAYED, 1, none)) ThrowLastError("AppendMenu (name picker)");
        }
        for (size_t i = 0; i < items.size(); ++i)
        {
            bool checked = std::ranges::find(chosen, items[i]) != chosen.end();
            std::wstring label; // '&' marks a menu's access key: doubled to show itself ("R&D")
            for (wchar_t c : items[i]) label += c == L'&' ? std::wstring(L"&&") : std::wstring(1, c);
            if (!AppendMenuW(menu.handle, MF_STRING | (checked ? MF_CHECKED : 0), i + 1, label.c_str()))
                ThrowLastError("AppendMenu (name picker)");
        }
        RECT anchor{};
        if (!GetWindowRect(button, &anchor)) ThrowLastError("GetWindowRect (name picker button)");
        // Below the button, right-aligned to it (it sits at the field's right end); TPMPARAMS keeps the button free.
        TPMPARAMS params{ sizeof(params), anchor };
        SetLastError(ERROR_SUCCESS);
        UINT command = static_cast<UINT>(TrackPopupMenuEx(menu.handle, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN |
            TPM_VERTICAL, anchor.right, anchor.bottom, owner, &params));
        if (command == 0)
        {
            // 0: dismissed - or failed (documented: GetLastError tells).
            if (DWORD error = GetLastError(); error != ERROR_SUCCESS) ThrowHr("TrackPopupMenuEx (name picker)", HRESULT_FROM_WIN32(error));
            return;
        }
        if (command > items.size()) return;
        std::wstring const& name = items[command - 1];
        auto found = std::ranges::find(chosen, name);
        bool removed = found != chosen.end();
        if (removed) chosen.erase(found);
        else chosen.push_back(name);
        Log(std::format("tasks: {} '{}' in the {} field", removed ? "took out" : "added", ToUtf8(name),
            kind == Kind::Projects ? "Projekte" : "Kontexte"));
        if (!SetWindowTextW(edit, Joined(chosen).c_str())) ThrowLastError("SetWindowText (name picker)");
    }
}
