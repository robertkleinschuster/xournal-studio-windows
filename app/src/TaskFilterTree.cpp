#include "TaskFilterTree.h"

#include "ChildControls.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"

#include <uxtheme.h>

#include <format>

namespace xournal::app
{
    TaskFilterTree::TaskFilterTree(HWND parent, int id)
    {
        // TVS_LINESATROOT (only effective with TVS_HASLINES): the top-level entries get their chevron too; the Explorer
        // theme draws chevrons, no lines.
        tree = ChildControls::Create(parent, WC_TREEVIEWW, L"Filter", WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES |
            TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT, id);
        HRESULT hr = SetWindowTheme(tree, L"Explorer", nullptr);
        if (FAILED(hr)) LogError(std::format("task filter: theme not set: {}", DescribeHr(hr)));
        TreeView_SetExtendedStyle(tree, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    }

    void TaskFilterTree::Show(TaskRows const& all)
    {
        filling = true;
        ChildControls::BatchRedraw redraw(tree);
        if (!TreeView_DeleteAllItems(tree)) ThrowHr("TVM_DELETEITEM (task filter)", E_FAIL);
        filters = { TaskFilter{} };
        auto counts = all.FilterCounts();
        size_t open = static_cast<size_t>(std::ranges::count_if(all.rows, [](TaskRow const& r) { return !r.task.done; }));
        HTREEITEM chosen = nullptr;
        auto insert = [&](HTREEITEM parentItem, std::wstring const& text, LPARAM param)
        {
            TVINSERTSTRUCTW item{};
            item.hParent = parentItem;
            item.hInsertAfter = TVI_LAST;
            item.item.mask = TVIF_TEXT | TVIF_PARAM;
            item.item.pszText = const_cast<wchar_t*>(text.c_str());
            item.item.lParam = param;
            HTREEITEM inserted = TreeView_InsertItem(tree, &item);
            if (!inserted) ThrowHr("TVM_INSERTITEM (task filter)", E_FAIL);
            return inserted;
        };
        HTREEITEM allItem = insert(TVI_ROOT, std::format(L"Alle Aufgaben ({})", open), 0);
        chosen = allItem;
        struct Axis { TaskGrouping by; wchar_t const* title; };
        for (Axis axis : { Axis{ TaskGrouping::Project, L"Projekte" }, Axis{ TaskGrouping::Context, L"Kontexte" },
            Axis{ TaskGrouping::Priority, L"Priorität" }, Axis{ TaskGrouping::Due, L"Fälligkeit" } })
        {
            HTREEITEM heading = nullptr;
            for (auto const& [filter, count] : counts)
            {
                if (filter.by != axis.by) continue;
                if (!heading) heading = insert(TVI_ROOT, axis.title, 0);
                filters.push_back(filter);
                HTREEITEM item = insert(heading, std::format(L"{} ({})", filter.value, count), static_cast<LPARAM>(filters.size() - 1));
                if (filter == selected) chosen = item;
            }
            if (heading) TreeView_Expand(tree, heading, TVE_EXPAND);
        }
        if (chosen == allItem) selected = {};
        TreeView_SelectItem(tree, chosen);
        filling = false;
    }

    LRESULT TaskFilterTree::OnNotify(NMHDR const& note)
    {
        if (note.code == TVN_SELCHANGEDW && !filling)
        {
            auto const& change = reinterpret_cast<NMTREEVIEWW const&>(note);
            size_t index = static_cast<size_t>(change.itemNew.lParam);
            TaskFilter filter = index < filters.size() ? filters[index] : TaskFilter{};
            if (filter != selected)
            {
                selected = filter;
                Log(std::format("tasks: filter {} '{}'", static_cast<int>(filter.by), ToUtf8(filter.value)));
                if (changed) changed();
            }
        }
        return 0;
    }
}
