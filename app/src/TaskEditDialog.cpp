#include "TaskEditDialog.h"

#include "Dialogs.h"
#include "Resources.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"

#include <commctrl.h>
#include <windowsx.h>

#include <format>

namespace xournal::app::TaskEditDialog
{
    namespace
    {
        struct State
        {
            Values values;
            std::vector<std::wstring> categories;
            std::wstring linkText;
            bool canLink = false;
        };

        std::wstring TextOf(HWND control)
        {
            int length = GetWindowTextLengthW(control);
            std::wstring value(static_cast<size_t>(length) + 1, L'\0');
            GetWindowTextW(control, value.data(), length + 1);
            value.resize(static_cast<size_t>(length));
            return value;
        }

        // A multi-line edit control separates lines with CR LF.
        std::wstring WithCrLf(std::wstring const& text)
        {
            std::wstring result;
            for (wchar_t c : text)
            {
                if (c == L'\n') result += L'\r';
                result += c;
            }
            return result;
        }

        void Init(HWND dialog, State const& state)
        {
            if (!SetDlgItemTextW(dialog, IDC_TASK_TEXT, state.values.text.c_str()))
                ThrowLastError("SetDlgItemText (task edit)");
            HWND category = GetDlgItem(dialog, IDC_TASK_CATEGORY);
            for (auto const& name : state.categories)
            {
                int index = ComboBox_AddString(category, name.c_str());
                if (index == CB_ERR || index == CB_ERRSPACE) ThrowHr("CB_ADDSTRING (task edit categories)", E_FAIL);
            }
            if (!ComboBox_SetCueBannerText(category, L"Keine")) LogError("CB_SETCUEBANNER (task edit category) failed");
            if (!SetWindowTextW(category, state.values.category.c_str())) ThrowLastError("SetWindowText (task edit category)");
            if (!SetDlgItemTextW(dialog, IDC_TASK_DETAILS, WithCrLf(state.values.details).c_str()))
                ThrowLastError("SetDlgItemText (task edit description)");

            // Without a date the picker shows today, disabled; the check box enables it.
            HWND due = GetDlgItem(dialog, IDC_TASK_DUE);
            SYSTEMTIME day{};
            GetLocalTime(&day);
            if (state.values.due)
            {
                day = { static_cast<WORD>(state.values.due->year), static_cast<WORD>(state.values.due->month), 0,
                    static_cast<WORD>(state.values.due->day) };
            }
            if (!DateTime_SetSystemtime(due, GDT_VALID, &day)) ThrowHr("DTM_SETSYSTEMTIME (task edit)", E_FAIL);
            Button_SetCheck(GetDlgItem(dialog, IDC_TASK_HAS_DUE), state.values.due ? BST_CHECKED : BST_UNCHECKED);
            EnableWindow(due, state.values.due.has_value());

            HWND link = GetDlgItem(dialog, IDC_TASK_LINK);
            if (!state.linkText.empty())
            {
                SetWindowTextW(link, std::format(L"Verknüpft mit {}", state.linkText).c_str());
                Button_SetCheck(link, BST_CHECKED);
            }
            else
            {
                EnableWindow(link, state.canLink);
            }
        }

        // False: the title is empty (the dialog stays open).
        bool Read(HWND dialog, Values& values)
        {
            HWND text = GetDlgItem(dialog, IDC_TASK_TEXT);
            std::wstring title = TextOf(text);
            if (Trim(title).empty())
            {
                MessageBeep(MB_ICONWARNING);
                SetFocus(text);
                return false;
            }
            std::optional<Date> date;
            if (Button_GetCheck(GetDlgItem(dialog, IDC_TASK_HAS_DUE)) == BST_CHECKED)
            {
                SYSTEMTIME chosen{};
                if (DateTime_GetSystemtime(GetDlgItem(dialog, IDC_TASK_DUE), &chosen) != GDT_VALID)
                    ThrowHr("DTM_GETSYSTEMTIME (task edit)", E_FAIL);
                date = Date{ chosen.wYear, chosen.wMonth, chosen.wDay };
            }
            values.text = std::wstring(Trim(title));
            values.category = TextOf(GetDlgItem(dialog, IDC_TASK_CATEGORY));
            values.details = TextOf(GetDlgItem(dialog, IDC_TASK_DETAILS));
            values.due = date;
            values.link = Button_GetCheck(GetDlgItem(dialog, IDC_TASK_LINK)) == BST_CHECKED;
            return true;
        }

        INT_PTR CALLBACK Proc(HWND dialog, UINT message, WPARAM wp, LPARAM lp)
        {
            try
            {
                if (auto result = Dialogs::ControlColor(dialog, message, wp, lp)) return result;
                switch (message)
                {
                case WM_INITDIALOG:
                    Dialogs::SetState(dialog, lp);
                    Init(dialog, *reinterpret_cast<State*>(lp));
                    return TRUE; // the title box gets the focus
                case WM_COMMAND:
                {
                    auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(dialog, DWLP_USER));
                    switch (LOWORD(wp))
                    {
                    case IDC_TASK_HAS_DUE:
                        EnableWindow(GetDlgItem(dialog, IDC_TASK_DUE),
                            Button_GetCheck(GetDlgItem(dialog, IDC_TASK_HAS_DUE)) == BST_CHECKED);
                        return TRUE;
                    case IDOK:
                        if (Read(dialog, state->values) && !EndDialog(dialog, IDOK)) ThrowLastError("EndDialog (task edit)");
                        return TRUE;
                    case IDCANCEL:
                        if (!EndDialog(dialog, IDCANCEL)) ThrowLastError("EndDialog (task edit)");
                        return TRUE;
                    }
                    break;
                }
                }
            }
            catch (...)
            {
                LogException(std::format("task edit dialog: message 0x{:X}", message));
                if (message == WM_INITDIALOG)
                {
                    if (!EndDialog(dialog, IDCANCEL)) LogError("EndDialog (task edit initialization) failed");
                    return TRUE;
                }
            }
            return FALSE;
        }
    }

    std::optional<Values> Show(HWND owner, Values const& values, std::vector<std::wstring> const& categories,
        std::wstring const& linkText, bool canLink)
    {
        State state{ values, categories, linkText, canLink };
        INT_PTR result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TASK_EDIT), owner, Proc,
            reinterpret_cast<LPARAM>(&state));
        if (result <= 0)
        {
            ThrowLastError("DialogBoxParam(task)");
        }
        return result == IDOK ? std::optional(state.values) : std::nullopt;
    }
}
