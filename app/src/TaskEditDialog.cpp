#include "TaskEditDialog.h"

#include "Dialogs.h"
#include "NamePicker.h"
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
            std::vector<std::wstring> projects, contexts;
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

        void Init(HWND dialog, State const& state)
        {
            if (!SetDlgItemTextW(dialog, IDC_TASK_TEXT, state.values.text.c_str()))
                ThrowLastError("SetDlgItemText (task edit)");

            // Priorität: Keine, then A-Z as todo.txt writes them; item i (> 0) is 'A' + i - 1.
            HWND priority = GetDlgItem(dialog, IDC_TASK_PRIORITY);
            if (ComboBox_AddString(priority, L"Keine") < 0) ThrowHr("CB_ADDSTRING (task priority)", E_FAIL);
            for (wchar_t p = L'A'; p <= L'Z'; ++p)
            {
                wchar_t text[2]{ p };
                if (ComboBox_AddString(priority, text) < 0) ThrowHr("CB_ADDSTRING (task priority)", E_FAIL);
            }
            if (ComboBox_SetCurSel(priority, state.values.priority ? *state.values.priority - L'A' + 1 : 0) == CB_ERR)
                ThrowHr("CB_SETCURSEL (task priority)", E_FAIL);

            for (auto [id, names] : { std::pair(IDC_TASK_PROJECT, &state.values.projects), std::pair(IDC_TASK_CONTEXT, &state.values.contexts) })
            {
                HWND box = GetDlgItem(dialog, id);
                if (!Edit_SetCueBannerTextFocused(box, L"Keine", FALSE)) LogError("EM_SETCUEBANNER (task edit names) failed");
                if (!SetWindowTextW(box, NamePicker::Joined(*names).c_str())) ThrowLastError("SetWindowText (task edit names)");
            }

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

        // False: the text is empty (the dialog stays open).
        bool Read(HWND dialog, Values& values)
        {
            HWND text = GetDlgItem(dialog, IDC_TASK_TEXT);
            std::wstring typed = TextOf(text);
            // Words are needed unless the task had none (a task of only projects, contexts and a date stays editable).
            auto const* state = reinterpret_cast<State const*>(GetWindowLongPtrW(dialog, DWLP_USER));
            if (Trim(typed).empty() && !state->values.text.empty())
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
            int priority = ComboBox_GetCurSel(GetDlgItem(dialog, IDC_TASK_PRIORITY));
            values.text = std::wstring(Trim(typed));
            values.priority = priority > 0 ? std::optional(static_cast<wchar_t>(L'A' + priority - 1)) : std::nullopt;
            values.projects = NamePicker::Read(GetDlgItem(dialog, IDC_TASK_PROJECT), NamePicker::Kind::Projects);
            values.contexts = NamePicker::Read(GetDlgItem(dialog, IDC_TASK_CONTEXT), NamePicker::Kind::Contexts);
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
                    return TRUE; // the text box gets the focus
                case WM_COMMAND:
                {
                    auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(dialog, DWLP_USER));
                    switch (LOWORD(wp))
                    {
                    case IDC_TASK_PROJECT_PICK:
                    case IDC_TASK_CONTEXT_PICK:
                    {
                        bool projects = LOWORD(wp) == IDC_TASK_PROJECT_PICK;
                        NamePicker::Show(dialog, GetDlgItem(dialog, projects ? IDC_TASK_PROJECT : IDC_TASK_CONTEXT),
                            GetDlgItem(dialog, LOWORD(wp)), projects ? state->projects : state->contexts,
                            projects ? NamePicker::Kind::Projects : NamePicker::Kind::Contexts);
                        return TRUE;
                    }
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

    std::optional<Values> Show(HWND owner, Values const& values, std::vector<std::wstring> const& projects,
        std::vector<std::wstring> const& contexts, std::wstring const& linkText, bool canLink)
    {
        State state{ values, projects, contexts, linkText, canLink };
        INT_PTR result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_TASK_EDIT), owner, Proc,
            reinterpret_cast<LPARAM>(&state));
        if (result <= 0)
        {
            ThrowLastError("DialogBoxParam(task)");
        }
        return result == IDOK ? std::optional(state.values) : std::nullopt;
    }
}
