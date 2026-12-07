#include "PageCommands.h"

#include "Dialogs.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/model/XoppFormat.h"

#include <algorithm>
#include <format>

namespace xournal::app
{
    PageCommands::PageCommands(HWND owner, inkpages::WritingSurface& surface, DocumentView& view)
        : owner(owner), surface(surface), view(view)
    {
    }

    int PageCommands::Current() const
    {
        return surface.PageInView().value_or(0);
    }

    void PageCommands::InsertAfterCurrent()
    {
        InsertBlankAt(view.PageCount() == 0 ? 0 : Current() + 1);
    }

    void PageCommands::DeleteCurrent()
    {
        DeleteAt(Current());
    }

    void PageCommands::InsertBlankAt(int index)
    {
        index = std::clamp(index, 0, view.PageCount());
        auto like = view.PageAt(index > 0 ? index - 1 : 0);
        double width = like ? like->Width() : XoppFormat::A4Width;
        double height = like ? like->Height() : XoppFormat::A4Height;
        auto style = like && like->IsSolidBackground() ? like->Style() : BackgroundStyle::Graph;
        view.InsertPage(index, XoppPage::CreateSolid(width, height, style));
    }

    void PageCommands::DeleteAt(int page)
    {
        if (view.PageCount() <= 1 || page < 0 || page >= view.PageCount())
        {
            return; // a document keeps one page (menu and button are disabled then)
        }
        if (Dialogs::Confirm(owner, std::format(L"Seite {} löschen?", page + 1),
                L"Das Löschen einer Seite kann nicht rückgängig gemacht werden.", L"Löschen"))
        {
            view.RemovePage(page);
        }
    }

    void PageCommands::Move(int from, int to)
    {
        int count = view.PageCount();
        if (from < 0 || to < 0 || from >= count || to >= count || from == to) return;
        view.MovePage(from, to);
        surface.ScrollToPage(to);
    }

    bool PageCommands::CanMoveCurrent(int delta) const
    {
        int to = Current() + delta;
        return view.PageCount() > 1 && to >= 0 && to < view.PageCount();
    }

    std::optional<BackgroundStyle> PageCommands::PaperOfCurrent() const
    {
        auto page = view.PageAt(Current());
        if (!page || !page->IsSolidBackground()) return std::nullopt;
        return page->Style();
    }

    void PageCommands::SetPaperOfCurrent(BackgroundStyle style)
    {
        view.SetPaperStyle(Current(), style);
    }

    void PageCommands::MoveCurrent(int delta)
    {
        if (CanMoveCurrent(delta)) Move(Current(), Current() + delta);
    }
}
