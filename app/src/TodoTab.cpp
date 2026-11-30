#include "TodoTab.h"

#include "xournal/base/Log.h"

namespace xournal::app
{
    void TodoTab::Open(void const* document)
    {
        Log("tasks: todo.txt tab shown");
        if (!open) view->SetActive(true); // shows the file again
        open = true;
        shown = true;
        documentWhenShown = document;
        if (changed) changed();
    }

    void TodoTab::Hide()
    {
        if (!shown) return;
        shown = false;
        if (changed) changed();
    }

    void TodoTab::Close()
    {
        if (!open) return;
        Log("tasks: todo.txt tab closed");
        open = false;
        shown = false;
        view->SetActive(false);
        if (changed) changed();
    }

    void TodoTab::DocumentShown(void const* document)
    {
        if (shown && document != documentWhenShown) Hide();
    }
}
