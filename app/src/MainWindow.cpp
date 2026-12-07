#include "MainWindow.h"

#include "xournal/project/ProjectFiles.h"

#include "AppFolder.h"
#include "AppToolbar.h"
#include "ChildControls.h"
#include "Commands.h"
#include "DarkColors.h"
#include "NativeTheme.h"
#include "Dialogs.h"
#include "ErrorText.h"
#include "FileDrop.h"
#include "PageContextMenu.h"
#include "Resources.h"
#include "UiQueue.h"

#include "xournal/base/Error.h"
#include "xournal/base/Log.h"
#include "xournal/base/Text.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <format>

namespace xournal::app
{
    namespace
    {
        constexpr wchar_t ClassName[] = L"XournalStudioWindow";
        constexpr int PaneWidthDip = 280;

        // Seite -> Hintergrund: the menu items and the paper styles they set (upstream's names).
        constexpr std::pair<int, BackgroundStyle> PaperCommands[]{ { CmdPaperPlain, BackgroundStyle::Plain },
            { CmdPaperGraph, BackgroundStyle::Graph }, { CmdPaperRuled, BackgroundStyle::Ruled }, { CmdPaperDotted, BackgroundStyle::Dotted } };

        BOOL CALLBACK ApplyControlColors(HWND control, LPARAM dark)
        {
            wchar_t name[64]{};
            if (!GetClassNameW(control, name, ARRAYSIZE(name))) return TRUE;
            COLORREF bg = dark ? DarkColors::Background : GetSysColor(COLOR_WINDOW);
            COLORREF text = dark ? DarkColors::Text : GetSysColor(COLOR_WINDOWTEXT);
            if (EqualsIgnoreCase(name, WC_LISTVIEWW))
            {
                if (!ListView_SetBkColor(control, bg) || !ListView_SetTextBkColor(control, CLR_NONE) ||
                    !ListView_SetTextColor(control, text))
                    LogError("ListView color update (dark mode)");
            }
            if (EqualsIgnoreCase(name, WC_TREEVIEWW))
            {
                // The tree-view messages use -1 (CLR_NONE) to restore system colors.
                TreeView_SetBkColor(control, dark ? bg : CLR_NONE);
                TreeView_SetTextColor(control, dark ? text : CLR_NONE);
            }
            return TRUE;
        }

        // Keys typed into an edit box (the explorer's rename, a new task) are the box's, not the menu's shortcuts
        // (Entf, Strg+C/V/X/A would otherwise act on the document).
        // The app's icon at a size the system asks for (LoadIconMetric scales the best image of app.ico for the DPI).
        HICON AppIcon(HINSTANCE instance, _LI_METRIC size)
        {
            HICON icon = nullptr;
            HRESULT hr = LoadIconMetric(instance, MAKEINTRESOURCEW(IDI_APP), size, &icon);
            if (FAILED(hr))
            {
                LogError(std::format("LoadIconMetric (app icon): {}", DescribeHr(hr))); // the window shows the default icon
                return nullptr;
            }
            return icon;
        }

        bool TypingInEdit()
        {
            wchar_t name[16]{};
            HWND focus = GetFocus();
            return focus && GetClassNameW(focus, name, ARRAYSIZE(name)) && EqualsIgnoreCase(name, WC_EDITW);
        }
    }

    MainWindow::MainWindow(HINSTANCE instance, AppSettings appSettings, std::optional<std::filesystem::path> startFile)
        : settings(std::move(appSettings))
    {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = AppIcon(instance, LIM_LARGE);
        wc.hIconSm = AppIcon(instance, LIM_SMALL);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = ClassName;
        if (!RegisterClassExW(&wc))
        {
            ThrowLastError("RegisterClassEx(main window)");
        }
        window = CreateWindowExW(0, ClassName, L"Xournal Studio", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, menu.Bar(), instance, this);
        if (!window)
        {
            ThrowLastError("CreateWindowEx(main window)");
        }
        menu.WindowOwnsBar();
        try
        {
            UiQueue::Attach();
            CreateParts(std::move(startFile));
            if (settings.darkMode) ApplyAppearance();
        }
        catch (...)
        {
            if (!DestroyWindow(window))
            {
                LogError(std::format("DestroyWindow (startup): {}", DescribeHr(HRESULT_FROM_WIN32(GetLastError()))));
                UiQueue::Detach();
            }
            throw;
        }
    }

    MainWindow::~MainWindow()
    {
        if (window && IsWindow(window) && !DestroyWindow(window))
        {
            LogError(std::format("DestroyWindow (main window): {}", DescribeHr(HRESULT_FROM_WIN32(GetLastError()))));
        }
    }

    void MainWindow::CreateParts(std::optional<std::filesystem::path> startFile)
    {
        statusBar = std::make_unique<StatusBar>(window);
        statusBar->pageDoubleClicked = [this] { OnCommand(CmdGoToPage); };
        surface = inkpages::WritingSurface::Create(window);
        navigation = std::make_unique<ViewNavigation>(window, *surface);
        view = std::make_unique<DocumentView>(*surface);
        session = std::make_unique<DocumentSession>(window, *surface, *view);
        // The last position of each document (by its file, or the PDF it was opened from) and the recent files.
        session->leaving = [this] { RememberPlace(); };
        session->placeOf = [this](std::filesystem::path const& key) -> std::optional<inkpages::ViewPlace>
        {
            auto it = settings.documentPositions.find(key.native());
            if (it == settings.documentPositions.end()) return std::nullopt;
            auto const& p = it->second;
            return inkpages::ViewPlace{ p.page, { static_cast<float>(p.x), static_cast<float>(p.y) }, static_cast<float>(p.zoom) };
        };
        session->fileUsed = [this](std::filesystem::path const& file)
        {
            settings.RememberRecent(file);
            menu.SetRecentFiles(settings.recentFiles);
            SaveSettings();
        };
        menu.SetRecentFiles(settings.recentFiles);
        view->pagesRemapped = [this](inkpages::PageMap const& map) { navigation->PagesRemapped(map); };
        session->changed = [this]
        {
            UpdateTitle();
            UpdateCommands();
            if (explorerCommands) explorerCommands->DocumentShown();
            if (projectExplorer) projectExplorer->Refresh(); // a save changes the git colors
        };
        session->message = [this](std::wstring const& text, MessageKind kind) { Message(text, kind); };
        tabStrip = std::make_unique<TabStrip>(window, CmdCloseTab);
        // The todo.txt tab (when open) comes after the documents' tabs: index TabCount().
        tabStrip->chosen = [this](int tab)
        {
            if (todoTab && tab == session->TabCount())
            {
                todoTab->Open(session->Document().get());
                return;
            }
            if (todoTab) todoTab->Hide();
            if (!session->Activate(tab)) UpdateTabs(); // could not leave the shown one: the strip goes back to it
        };
        tabStrip->closeRequested = [this](int tab)
        {
            if (todoTab && tab == session->TabCount())
            {
                todoTab->Close();
                return;
            }
            // A document tab closed while the todo.txt tab is shown: that one stays in view.
            bool todoShown = todoTab && todoTab->IsShown();
            session->CloseTab(tab);
            if (todoShown) todoTab->Open(session->Document().get());
        };
        tabStrip->closeOthersRequested = [this](int keep) { CloseOtherTabs(keep); };
        session->tabsChanged = [this]
        {
            UpdateTabs();
            if (recovery) recovery->Update(); // a tab dropped in the background ends its copy
        };
        tabStrip->heightChanged = [this] { Layout(); };
        exportCommand = std::make_unique<PdfExportCommand>(window, *view,
            [this](std::wstring const& text, MessageKind kind) { Message(text, kind); });
        pageCommands = std::make_unique<PageCommands>(window, *surface, *view);
        insertCommand = std::make_unique<InsertPagesCommand>(window, *session, *view,
            [this](std::wstring const& text, MessageKind kind) { Message(text, kind); });
        importCommand = std::make_unique<PdfImportCommand>(window, *session,
            [this](std::wstring const& text, MessageKind kind) { Message(text, kind); });
        view->pagesChanged = [this]
        {
            session->NotePagesChanged();
            UpdateCommands();
            if (thumbnails) thumbnails->PagesChanged();
            if (pagesPane) pagesPane->SetCount(view->PageCount());
            if (search) search->PagesChanged();
            textSelection->Clear();
            UpdateStatus();
        };
        // Set before the toolbar: it chains these handlers.
        surface->historyChanged = [this] { if (session) session->NoteEdit(); UpdateTitle(); UpdateCommands(); };
        // The mouse selects the PDF's text (a drag on it, double/triple click); a selection of ink clears it.
        textSelection = std::make_unique<PdfTextSelection>(window, *view);
        surface->selectionChanged = [this] { textSelection->Clear(); };
        surface->mouseClaims = [this](int page, inkpages::PointF point) { return textSelection->TextAt(page, point); };
        surface->mouseGesture = [this](inkpages::MouseGesture const& gesture) { textSelection->Gesture(gesture); };
        surface->touchHeld = [this](int page, inkpages::PointF point, POINT screen)
        {
            if (!textSelection->TextAt(page, point)) return;
            surface->ClearSelection();
            if (textSelection->SelectWord(page, point) && PageContextMenu::ShowCopy(window, screen)) CopyPdfText();
        };
        surface->textEditingChanged = [this](bool) { textSelection->Clear(); };
        clipboard = std::make_unique<SelectionClipboard>(window, *surface, *view);
        surface->deferPaste = [this](inkpages::PointF at) { return clipboard->DeferPaste(at); };
        surface->copyArea = [this](int page, inkpages::RectF area, inkpages::Clip objects)
        {
            auto completed = [this](std::wstring const& error) {
                if (error.empty()) Message(L"PDF-Bereich kopiert.", MessageKind::Info);
                else Message(std::format(L"PDF-Bereich konnte nicht kopiert werden: {}", error), MessageKind::Error);
            };
            auto const& choices = toolbar->Choices();
            try { clipboard->CopyPdfArea(page, area, objects, { choices.copyAreaBackground, choices.copyAreaFrame }, completed); }
            catch (...)
            {
                LogException("copy PDF area");
                completed(ErrorText());
            }
        };
        surface->copyToClipboard = [this](inkpages::Clip const& clip)
        {
            try
            {
                clipboard->Copy(clip);
                return true;
            }
            catch (...)
            {
                LogException("clipboard: copy");
                Message(std::format(L"Kopieren fehlgeschlagen: {}", ErrorText()), MessageKind::Error);
                return false; // Ausschneiden keeps the selection
            }
        };
        surface->pasteFromClipboard = [this](inkpages::PointF at) -> std::optional<inkpages::Clip>
        {
            try
            {
                auto clip = clipboard->Paste(at);
                if (clip && !clip->pictures.empty() && toolbar->Choices().tool == inkpages::Tool::CopyArea)
                {
                    auto choices = toolbar->Choices();
                    choices.tool = inkpages::Tool::Select;
                    toolbar->Choose(std::move(choices));
                }
                return clip;
            }
            catch (...)
            {
                LogException("clipboard: paste");
                Message(std::format(L"Einfügen fehlgeschlagen: {}", ErrorText()), MessageKind::Error);
                return inkpages::Clip{}; // nothing pasted (not Windows ink instead)
            }
        };

        toolbar = CreateAppToolbar(window, *surface, inkpages::ToolChoices::Parse(settings.toolChoices), {
            [this] { OnCommand(CmdSave); },
            [this] { OnCommand(CmdExportPdf); },
            [this] { OnCommand(CmdInsertPage); },
            [this] { OnCommand(CmdDeletePage); },
        });
        toolbar->SetLargeIcons(settings.largeToolbarIcons);
        toolbar->sizeChanged = [this] { Layout(); };
        menu.Check(CmdLargeToolbarIcons, settings.largeToolbarIcons);
        toolbar->choicesChanged = [this](inkpages::ToolChoices const& choices)
        {
            settings.toolChoices = choices.Serialize();
            SaveSettings();
        };

        pane = std::make_unique<SidePane>(window, [this](std::wstring const& text, MessageKind kind) { Message(text, kind); });
        pane->SetTab(settings.paneTab);
        pane->tabChanged = [this](int tab)
        {
            settings.paneTab = tab;
            SaveSettings();
            UpdatePagesPane();
        };
        CreatePagesPane();
        // The background PDF's outline (Gliederung) and links: a mouse click or finger tap follows a link.
        links = std::make_unique<PdfLinks>(window, *surface, *view);
        links->jumping = [this] { navigation->Remember(); }; // links and outline entries: Zurück returns
        linkHover = std::make_unique<LinkHover>(window, *links);
        // The cursor over the pages: the hand over a link (with its tooltip), the I-beam over the PDF's text.
        surface->cursorAt = [this](int page, inkpages::PointF point) -> LPCWSTR
        {
            if (LPCWSTR link = linkHover->CursorAt(page, point)) return link;
            return page >= 0 && textSelection->TextAt(page, point) ? IDC_IBEAM : nullptr;
        };
        outline = std::make_unique<PdfOutline>(*pane, *view, *links);
        view->pdfLoaded = [this]
        {
            outline->Update();
            textSelection->PdfLoaded();
        };
        surface->tapped = [this](int page, inkpages::PointF point, inkpages::PointerKind)
        {
            textSelection->Clear(); // a click beside it
            links->Tapped(page, point);
        };
        CreateSearch();
        surface->firstPenStroke = [this]
        {
            if (settings.penHasWritten) return;
            settings.penHasWritten = true;
            SaveSettings();
        };
        surface->mousePannedWithWriteTool = [this]
        {
            if (settings.penHasWritten || settings.mouseHintShown) return;
            settings.mouseHintShown = true;
            SaveSettings();
            Message(L"Zum Schreiben den Stift verwenden. Mit Maus und Finger blättern, Text markieren und Links öffnen. "
                L"Auswählen und Text gehen auch mit der Maus.", MessageKind::Info);
        };
        DragAcceptFiles(window, TRUE); // a .xopp or PDF dropped on the window opens
        CreateProjectParts();

        if (settings.window)
        {
            WINDOWPLACEMENT placement{ sizeof(placement) };
            placement.rcNormalPosition = settings.window->normal;
            placement.showCmd = settings.window->maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
            if (!SetWindowPlacement(window, &placement))
            {
                ThrowLastError("SetWindowPlacement");
            }
        }
        else
        {
            ShowWindow(window, SW_SHOWMAXIMIZED);
        }
        SetPaneOpen(settings.paneOpen);
        Layout();

        if (!recovery->OfferAtStart())
        {
            // The command line's file, else the tabs of the last session (the shown one last, so it is the one in view).
            std::vector<std::filesystem::path> files;
            if (startFile)
            {
                files.push_back(*startFile);
            }
            else
            {
                for (auto const& file : settings.openFiles) files.push_back(file);
                if (settings.lastFile) files.push_back(*settings.lastFile);
            }
            bool any = false;
            for (auto const& file : files)
            {
                if (!std::filesystem::exists(file)) continue;
                session->Open(file);
                any = true;
            }
            if (!any && session->TabCount() == 0) session->New();
        }
        UpdateTitle();
    }

    int MainWindow::Run()
    {
        MSG message;
        BOOL result;
        while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0)
        {
            // Keys while typing (an edit box, a text on the page) are the typing's, not shortcuts.
            bool typing = TypingInEdit() || (surface && surface->EditingText());
            if (typing || !TranslateAcceleratorW(window, menu.Accelerators(), &message))
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (result < 0)
        {
            ThrowLastError("GetMessage");
        }
        return static_cast<int>(message.wParam);
    }

    void MainWindow::Layout()
    {
        if (!surface || !toolbar || !pane || !statusBar || !tabStrip)
        {
            return;
        }
        RECT rc;
        GetClientRect(window, &rc);
        statusBar->Layout();
        rc.bottom = std::max(0L, rc.bottom - statusBar->Height());
        int top = toolbar->HeightForWidth(rc.right);
        MoveWindow(toolbar->Window(), 0, 0, rc.right, top, TRUE);
        // 280 DIP, but never narrower than the tabs need (one row, no scroll arrows - with the font they really have).
        int paneWidth = settings.paneOpen
            ? std::max(MulDiv(PaneWidthDip, static_cast<int>(GetDpiForWindow(window)), 96), pane->TabsWidth()) : 0;
        LONG height = std::max(0L, rc.bottom - top);
        MoveWindow(pane->Window(), 0, top, paneWidth, height, TRUE);
        int documentWidth = static_cast<int>(std::max(0L, rc.right - paneWidth));
        int tabsHeight = std::min<int>(tabStrip->Height(), static_cast<int>(height));
        tabStrip->Place(paneWidth, top, documentWidth, tabsHeight);
        int documentHeight = std::max(0, static_cast<int>(height) - tabsHeight);
        bool todoShown = todoTab && todoTab->IsShown();
        if (todoTab)
        {
            HWND todo = todoTab->View().Window();
            MoveWindow(todo, paneWidth, top + tabsHeight, documentWidth, documentHeight, TRUE);
            ShowWindow(todo, todoShown ? SW_SHOW : SW_HIDE);
        }
        MoveWindow(surface->Window(), paneWidth, top + tabsHeight, documentWidth, documentHeight, TRUE);
        ShowWindow(surface->Window(), todoShown ? SW_HIDE : SW_SHOW);
    }

    void MainWindow::SetPaneOpen(bool open)
    {
        settings.paneOpen = open;
        ShowWindow(pane->Window(), open ? SW_SHOW : SW_HIDE);
        menu.Check(CmdTogglePane, open);
        Layout();
        UpdatePagesPane();
    }

    void MainWindow::CreatePagesPane()
    {
        thumbnails = std::make_unique<PageThumbnails>(*view, *surface); // the pane sets their size
        pagesPane = std::make_unique<PagesPane>(pane->Window(), *thumbnails);
        pane->SetPagesContent(pagesPane->Window());
        thumbnails->updated = [this](int index) { pagesPane->Redraw(index); };
        view->shown = [this]
        {
            if (outline) outline->Update(); // the new document's PDF is not loaded yet: the tab goes until it is
            if (search) search->DocumentShown();
            textSelection->DocumentShown();
            thumbnails->Reset();
            pagesPane->SetCount(view->PageCount());
            pagesPane->Select(surface->PageInView().value_or(0));
            navigation->DocumentShown();
            UpdateStatus();
        };
        view->pagesEdited = [this](std::set<int> const& pages) { thumbnails->Edited(pages); };
        view->paperChanged = [this](int page)
        {
            session->NotePagesChanged();
            thumbnails->Edited({ page });
        };
        view->viewMoved = [this]
        {
            pagesPane->Select(surface->PageInView().value_or(0));
            UpdateStatus();
        };
        pagesPane->goTo = [this](int index) { navigation->Jump([this, index] { surface->ScrollToPage(index); }); };
        pagesPane->insertBlank = [this](int index) { pageCommands->InsertBlankAt(index); };
        pagesPane->insertFromFile = [this](int index) { insertCommand->Insert(index); };
        pagesPane->move = [this](int from, int to)
        {
            pageCommands->Move(from, to);
            pagesPane->Select(to); // the selection follows the page (the view does already)
        };
        pagesPane->remove = [this](int index) { pageCommands->DeleteAt(index); };
    }

    void MainWindow::CreateSearch()
    {
        search = std::make_unique<DocumentSearch>(*view);
        searchPane = std::make_unique<SearchPane>(pane->Window());
        pane->SetSearchContent(searchPane->Window());
        searchPane->searchRequested = [this](std::wstring const& query) { search->Start(query); };
        searchPane->next = [this] { search->Next(); };
        searchPane->previous = [this] { search->Previous(); };
        searchPane->chosen = [this](size_t index)
        {
            navigation->Remember(); // a hit picked from the list is a jump (F3 steps are not)
            search->Show(index);
        };
        searchPane->leave = [this] { SetFocus(surface->Window()); };
        search->changed = [this] { searchPane->Show(search->Hits(), search->Current(), search->Running(), search->Query()); };
        // The hit into view, scrolled only as far as needed (all its lines).
        search->shown = [this](search::SearchHit const& hit)
        {
            if (hit.rects.empty()) { surface->ScrollToPage(hit.page); return; }
            Rect all = hit.rects.front();
            for (auto const& r : hit.rects)
            {
                double left = std::min(all.Left(), r.Left()), top = std::min(all.Top(), r.Top());
                all = { left, top, std::max(all.Right(), r.Right()) - left, std::max(all.Bottom(), r.Bottom()) - top };
            }
            surface->RevealRect(hit.page, { static_cast<float>(all.Left()), static_cast<float>(all.Top()),
                static_cast<float>(all.Right()), static_cast<float>(all.Bottom()) });
        };
    }

    void MainWindow::ShowSearch()
    {
        if (!settings.paneOpen) SetPaneOpen(true);
        pane->SetTab(SidePane::SearchTab);
        settings.paneTab = SidePane::SearchTab;
        SaveSettings();
        UpdatePagesPane();
        searchPane->FocusField();
    }

    void MainWindow::UpdatePagesPane()
    {
        if (thumbnails && pane) thumbnails->SetActive(settings.paneOpen && pane->Tab() == SidePane::PagesTab);
    }

    void MainWindow::UpdateTitle()
    {
        if (!session) return;
        if (todoTab) todoTab->DocumentShown(session->Document().get()); // another document came into view
        SetWindowTextW(window, todoTab && todoTab->IsShown() ? L"todo.txt – Xournal Studio" : session->Title().c_str());
        settings.lastFile = session->FilePath();
        if (pane) pane->SetCurrentFile(session->PlaceKey());
        UpdateTabs();
        if (recovery) recovery->Update();
    }

    void MainWindow::UpdateTabs()
    {
        if (!session || !tabStrip) return;
        std::vector<TabEntry> entries;
        for (int i = 0; i < session->TabCount(); ++i)
        {
            auto file = session->TabFile(i);
            entries.push_back({ session->TabName(i), file ? file->native() : std::wstring(), session->TabModified(i) });
        }
        bool todoShown = todoTab && todoTab->IsShown();
        if (todoTab && todoTab->IsOpen())
        {
            auto const* file = pane->Tasks().Commands().File();
            entries.push_back({ L"todo.txt", file ? file->Path().native() : std::wstring(), false });
        }
        tabStrip->Set(entries, todoShown ? session->TabCount() : session->ActiveTab());
    }

    // "Andere schließen": every other tab is closed (each with changes asks; Abbrechen stops). Kept the todo.txt tab: the
    // documents are closed (the last leaves a new one, as closing it always does).
    void MainWindow::CloseOtherTabs(int keep)
    {
        if (todoTab && keep == session->TabCount())
        {
            for (int count = session->TabCount(); count > 0; --count)
            {
                if (!session->CloseTab(0)) break;
            }
            todoTab->Open(session->Document().get()); // closing documents showed another one: the kept tab stays in view
            return;
        }
        if (todoTab) todoTab->Close();
        auto kept = session->Documents().at(static_cast<size_t>(keep));
        while (session->TabCount() > 1)
        {
            int other = session->TabOf(kept) == 0 ? 1 : 0;
            if (!session->CloseTab(other)) return;
        }
    }

    void MainWindow::SwitchTab(int step)
    {
        if (todoTab && todoTab->IsShown())
        {
            todoTab->Hide(); // back to the documents (the one shown before)
            return;
        }
        int count = session->TabCount();
        if (count > 1) session->Activate((session->ActiveTab() + step + count) % count);
    }

    void MainWindow::UpdateCommands()
    {
        if (!toolbar || !view) return;
        // The todo.txt tab shown: the pen tools and page buttons act on the hidden document, so they are off (as its
        // menu commands, UpdateMenu); Speichern and Exportieren stay, as in the menu.
        bool documentShown = !(todoTab && todoTab->IsShown());
        toolbar->SetSurfaceButtonsEnabled(documentShown);
        toolbar->EnableButton(CmdInsertPage, documentShown);
        bool deletable = view->PageCount() > 1;
        toolbar->EnableButton(CmdDeletePage, documentShown && deletable);
        menu.Enable(CmdDeletePage, deletable);
    }

    void MainWindow::UpdateMenu()
    {
        bool selection = surface->HasSelection();
        bool text = textSelection->HasSelection(); // read-only: copied, never cut or deleted
        menu.Enable(CmdUndo, surface->CanUndo());
        menu.Enable(CmdRedo, surface->CanRedo());
        bool tree = pane->Explorer().HasFocus(); // Strg+X/C, Entf act on the tree's files then
        for (int command : { CmdCut, CmdCopy, CmdDuplicate, CmdDelete })
        {
            menu.Enable(command, selection || (tree && command != CmdDuplicate) || (text && command == CmdCopy && !tree));
        }
        menu.Enable(CmdClearSelection, selection || text);
        menu.Enable(CmdSync, !sync->IsSyncing());
        menu.Enable(CmdPull, !sync->IsSyncing());
        menu.Enable(CmdMovePageUp, pageCommands->CanMoveCurrent(-1));
        menu.Enable(CmdMovePageDown, pageCommands->CanMoveCurrent(1));
        // Seite -> Hintergrund: the paper style of the page in view; a PDF or picture page has none to choose.
        auto paper = pageCommands->PaperOfCurrent();
        for (auto [command, style] : PaperCommands)
        {
            menu.Enable(command, paper.has_value());
            menu.CheckRadio(command, paper == style);
        }
        menu.Enable(CmdBack, navigation->CanGoBack());
        menu.Enable(CmdForward, navigation->CanGoForward());
        // The todo.txt tab shown: the hidden document's commands are off; Löschen (Entf) deletes the selected task.
        // TranslateAccelerator sends WM_INITMENUPOPUP before it runs a menu command and skips disabled items
        // (documented), so the keys follow this too.
        if (todoTab && todoTab->IsShown())
        {
            for (int command = CmdUndo; command <= CmdFindPrevious; ++command) menu.Enable(command, false);
            for (int command = CmdInsertPage; command <= CmdPaperDotted; ++command) menu.Enable(command, false);
            for (int command = CmdFitWidth; command <= CmdForward; ++command) menu.Enable(command, false);
            menu.Enable(CmdDelete, todoTab->View().HasSelection());
        }
    }

    void MainWindow::UpdateStatus()
    {
        if (!statusBar || !view) return;
        int page = surface->PageInView().value_or(-1);
        statusBar->Show(page, view->PageCount(), navigation->ZoomPercent());
        bool usesDarkPaper = false;
        if (settings.darkMode && page >= 0 && page < view->PageCount())
        {
            auto document = view->Document();
            if (document)
            {
                auto const& content = *document->Pages()[page];
                usesDarkPaper = !content.IsImageBackground();
            }
        }
        if (toolbar) toolbar->SetDarkPaperPreview(usesDarkPaper);
    }

    void MainWindow::RememberPlace()
    {
        auto key = session ? session->PlaceKey() : std::nullopt;
        auto place = surface->CurrentPlace();
        if (!key || !place) return;
        settings.documentPositions[key->native()] = { place->page, place->point.x, place->point.y, place->zoom };
    }

    void MainWindow::ShowPageMenu(LPARAM lp)
    {
        RECT area;
        GetWindowRect(surface->Window(), &area);
        POINT center{ (area.left + area.right) / 2, (area.top + area.bottom) / 2 }; // a keyboard request
        int command = PageContextMenu::Show(window, { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }, center,
            { surface->HasSelection(), textSelection->HasSelection(), navigation->CanGoBack(), navigation->CanGoForward() });
        if (command) OnCommand(command);
    }

    void MainWindow::OpenDropped(HDROP drop)
    {
        size_t others = 0;
        auto documents = FileDrop::Documents(drop, others);
        if (documents.empty())
        {
            Message(L"Nur Xournal++-Dokumente (.xopp), MrWriter-Dokumente (.moj) und PDF-Dateien können geöffnet werden.",
                MessageKind::Warning);
            return;
        }
        if (documents.size() + others > 1)
        {
            Message(std::format(L"Nur „{}“ wird geöffnet - eine Datei auf einmal.", documents.front().filename().native()),
                MessageKind::Info);
        }
        SetForegroundWindow(window);
        session->Open(documents.front());
    }

    void MainWindow::OpenRecent(int index)
    {
        if (index < 0 || index >= static_cast<int>(settings.recentFiles.size())) return;
        session->Open(settings.recentFiles[index]);
    }

    void MainWindow::OpenFolder()
    {
        auto folder = Dialogs::PickFolder(window, settings.projectFolder);
        if (!folder) return;
        settings.projectFolder = *folder;
        SetProjectFolder(folder);
        SetPaneOpen(true);
        pane->SetTab(0);
        SaveSettings();
    }

    // ---- project folder: explorer, tasks, sync, recovery copies

    void MainWindow::CreateProjectParts()
    {
        auto messages = [this](std::wstring const& text, MessageKind kind) { Message(text, kind); };
        sync = std::make_unique<SyncController>(window, *session, messages);
        sync->stateChanged = [this] { OnSyncStateChanged(); };
        sync->finished = [this](bool succeeded) { remoteFetch->SyncEnded(succeeded); };
        remoteFetch = std::make_unique<RemoteFetch>();
        remoteFetch->fetched = [this] { projectExplorer->Refresh(); }; // the fetch wrote only inside .git (not watched)
        session->refusedWhileSyncing = [this](std::wstring const& what) { return sync->RefusedWhileSyncing(what); };
        session->saveDeferredWhileSyncing = [this] { return sync->DeferSave(); };
        session->folderForNew = [this]() -> std::optional<std::filesystem::path>
        {
            if (auto selected = pane->Explorer().SelectedFolder()) return selected;
            return projectExplorer ? projectExplorer->Folder() : std::nullopt;
        };

        projectExplorer = std::make_unique<ProjectExplorer>(pane->Explorer());
        projectExplorer->refreshed = [this]
        {
            pane->Tasks().Commands().NotifyChanged(); // both task views show the file again
            pane->UpdateCurrentFileButton();
            UpdateSyncButton();
        };
        explorerCommands = std::make_unique<ExplorerCommands>(window, *session, *sync, *projectExplorer, pane->Explorer(), messages);
        explorerCommands->focusDocument = [this]
        {
            if (todoTab) todoTab->Hide(); // a document was opened (or chosen again) in the explorer: it is shown
            SetFocus(surface->Window());
        };
        // todo.txt of the project folder opens as the todo.txt tab (other files in their Windows app).
        explorerCommands->openInApp = [this](std::filesystem::path const& file)
        {
            auto const* tasksFile = pane->Tasks().Commands().File();
            if (!todoTab || !tasksFile || !project::ProjectFiles::SamePath(file, tasksFile->Path())) return false;
            todoTab->Open(session->Document().get());
            return true;
        };
        explorerCommands->scrollToPage = [this](int page) { surface->ScrollToPage(page); };
        pane->Explorer().requested = [this](ExplorerRequest const& request) { explorerCommands->Run(request); };
        pane->syncRequested = [this] { OnCommand(CmdSync); };
        pane->pullRequested = [this] { OnCommand(CmdPull); };

        TasksPane& tasks = pane->Tasks();
        TaskCommands& taskCommands = tasks.Commands();
        taskCommands.currentPage = [this] { return std::pair(session->FilePath(), surface->PageInView().value_or(-1)); };
        taskCommands.refusedWhileSyncing = [this] { return sync->RefusedWhileSyncing(L"Das Ändern der Aufgaben"); };
        taskCommands.openRequested = [this](std::filesystem::path const& document, int page) { explorerCommands->Open(document, page); };
        // Gruppieren nach and Erledigte anzeigen are settings shared by both task views: a change in one shows in the other.
        todoTab = std::make_unique<TodoTab>(window, taskCommands);
        auto showDone = [this](bool shown)
        {
            settings.doneTasksShown = shown;
            pane->Tasks().SetShowsDone(shown);
            todoTab->View().SetShowsDone(shown);
            SaveSettings();
        };
        auto group = [this](tasks::TaskGrouping grouping)
        {
            settings.tasksGrouping = tasks::GroupingKey(grouping);
            pane->Tasks().SetGrouping(grouping);
            todoTab->View().SetGrouping(grouping);
            SaveSettings();
        };
        tasks.showsDoneChanged = showDone;
        tasks.groupingChanged = group;
        todoTab->View().showsDoneChanged = showDone;
        todoTab->View().groupingChanged = group;
        tasks.SetShowsDone(settings.doneTasksShown);
        tasks.SetGrouping(tasks::GroupingFromKey(settings.tasksGrouping));
        todoTab->View().SetShowsDone(settings.doneTasksShown);
        todoTab->View().SetGrouping(tasks::GroupingFromKey(settings.tasksGrouping));
        todoTab->changed = [this]
        {
            UpdateTabs();
            UpdateTitle();
            UpdateCommands();
            pane->Tasks().SetFullViewShown(todoTab->IsShown());
            Layout();
            if (todoTab->IsShown()) SetFocus(todoTab->View().Window());
            else SetFocus(surface->Window());
        };
        tasks.fullViewRequested = [this] { todoTab->Open(session->Document().get()); };
        SetProjectFolder(settings.projectFolder);

        recovery = std::make_unique<RecoveryCopies>(window, AppFolder::Path(), *session, *view, messages);
    }

    void MainWindow::SetProjectFolder(std::optional<std::filesystem::path> const& folder)
    {
        projectExplorer->SetFolder(folder);
        pane->Tasks().SetFolder(folder);
        remoteFetch->SetFolder(folder);
    }

    void MainWindow::UpdateSyncButton()
    {
        git::SyncStatus status = projectExplorer->SyncStatus();
        status.remoteKnown = remoteFetch->RemoteKnown();
        pane->SetSyncDetails(status.Details());
        if (!statusBar) return;
        // The status bar's git part: nothing without a repository, else the counts or that everything is in sync.
        std::wstring counts = status.CountsText();
        std::wstring text;
        if (status.repository)
            text = !counts.empty() ? L"Git: " + counts : status.divergence ? L"Git: aktuell" : L"Git: kein Upstream-Zweig";
        statusBar->ShowGit(text, status.Details());
    }

    void MainWindow::OnSyncStateChanged()
    {
        pane->SetSyncing(sync->IsSyncing());
        if (sync->IsSyncing())
        {
            remoteFetch->Cancel(); // the sync fetches itself; it would wait behind a slow background fetch
            if (statusBar) statusBar->ShowGit(L"Git: synchronisiere …", L"");
        }
        else
        {
            projectExplorer->Refresh();
        }
    }

    void MainWindow::ApplyAppearance()
    {
        bool dark = settings.darkMode;
        Log(dark ? "appearance: applying dark mode" : "appearance: applying light mode");
        if (dark)
        {
            if (!SetPropW(window, DarkColors::WindowProperty, reinterpret_cast<HANDLE>(1)))
                ThrowLastError("SetProp (dark mode)");
        }
        else RemovePropW(window, DarkColors::WindowProperty);
        menu.Check(CmdDarkMode, dark);
        NativeTheme::ApplyMainWindow(window, dark);
        if (!DrawMenuBar(window)) ThrowLastError("DrawMenuBar (theme)");
        EnumChildWindows(window, ApplyControlColors, dark);
        surface->SetWorkspaceColor(dark ? inkpages::Color{ 255, 23, 24, 26 } : inkpages::SurfaceOptions{}.background);
        thumbnails->SetDarkPaper(dark);
        view->SetDarkPaper(dark);
        Log("appearance: list and tree colors updated");
        toolbar->SetColors(dark ? std::optional{ inkpages::ToolbarColors{ DarkColors::Background, DarkColors::Text,
            DarkColors::Selected } } : std::nullopt);
        pane->SetDarkMode(dark);
        linkHover->SetDarkMode(dark);
        pagesPane->SetDarkMode(dark);
        tabStrip->SetDarkMode(dark);
        UpdateStatus();
        if (!RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN))
            LogError("RedrawWindow (dark mode)");
        Log("appearance: controls updated");
    }

    void MainWindow::OnCommand(int command)
    {
        // While the todo.txt tab is shown, the commands that edit, navigate or search the (hidden) document do not run:
        // their keys (Entf, Strg+V, Strg+Z, ...) were meant for the task list. Entf deletes the selected task (asked).
        bool documentCommand = (command >= CmdUndo && command <= CmdFindPrevious) ||
            (command >= CmdInsertPage && command <= CmdPaperDotted) || (command >= CmdFitWidth && command <= CmdForward);
        if (todoTab && todoTab->IsShown() && documentCommand)
        {
            Log(std::format("command {} not run: the todo.txt tab is shown", command));
            if (command == CmdDelete) todoTab->View().DeleteSelected();
            return;
        }
        if (command == CmdLargeToolbarIcons)
        {
            bool large = !settings.largeToolbarIcons;
            toolbar->SetLargeIcons(large);
            settings.largeToolbarIcons = large;
            menu.Check(CmdLargeToolbarIcons, large);
            SaveSettings();
            return;
        }
        if (command == CmdDarkMode)
        {
            // Let Win32 finish dispatching the menu command before changing the process theme.
            if (!UiQueue::Post("toggle appearance", [this] {
                settings.darkMode = !settings.darkMode;
                ApplyAppearance();
                SaveSettings();
            })) LogError("Could not queue appearance change");
            return;
        }
        // A text being typed is part of the document before any command acts on it (save, export, leave, ...).
        if (surface && surface->EditingText()) surface->EndTextEditing();
        switch (command)
        {
        case CmdNew: session->New(); break;
        case CmdOpen: session->Open(); break;
        case CmdCloseTab:
            if (todoTab && todoTab->IsShown()) todoTab->Close();
            else session->CloseTab(session->ActiveTab());
            break;
        case CmdNextTab: SwitchTab(1); break;
        case CmdPreviousTab: SwitchTab(-1); break;
        case CmdSave: session->Save(); break;
        case CmdSaveAs: session->SaveAs(); break;
        case CmdExportPdf: exportCommand->Export(session->Document()); break;
        case CmdExportIpad: exportCommand->Export(session->Document(), PdfExportCommand::Kind::Ipad); break;
        case CmdInsertPage: pageCommands->InsertAfterCurrent(); break;
        case CmdInsertFromFile: insertCommand->Insert(surface->PageInView().value_or(0)); break;
        case CmdImportPdf: importCommand->Import(); break;
        case CmdDeletePage: pageCommands->DeleteCurrent(); break;
        case CmdMovePageUp: pageCommands->MoveCurrent(-1); break;
        case CmdMovePageDown: pageCommands->MoveCurrent(1); break;
        case CmdPaperPlain:
        case CmdPaperGraph:
        case CmdPaperRuled:
        case CmdPaperDotted:
            for (auto [paperCommand, style] : PaperCommands)
                if (paperCommand == command) pageCommands->SetPaperOfCurrent(style);
            break;
        case CmdOpenFolder: OpenFolder(); break;
        case CmdSync: sync->Sync(projectExplorer->Folder()); break;
        case CmdPull: sync->Pull(projectExplorer->Folder()); break;
        case CmdExit:
            if (!PostMessageW(window, WM_CLOSE, 0, 0)) ThrowLastError("PostMessageW (close main window)");
            break;
        case CmdUndo: surface->Undo(); break;
        case CmdRedo: surface->Redo(); break;
        // Strg+X/C/V in the explorer tree are its files'.
        case CmdCut:
            if (pane->Explorer().HasFocus()) pane->Explorer().RequestForSelection(ExplorerCommand::Cut);
            else surface->Cut();
            break;
        case CmdCopy:
            if (pane->Explorer().HasFocus()) pane->Explorer().RequestForSelection(ExplorerCommand::Copy);
            else if (textSelection->HasSelection()) CopyPdfText();
            else surface->Copy();
            break;
        case CmdPaste:
            if (pane->Explorer().HasFocus()) pane->Explorer().RequestForSelection(ExplorerCommand::Paste);
            else surface->Paste();
            break;
        case CmdDuplicate: surface->Duplicate(); break;
        case CmdDelete:
            if (pane->Explorer().HasFocus()) pane->Explorer().RequestForSelection(ExplorerCommand::Delete); // Entf in the tree
            else surface->DeleteSelection();
            break;
        case CmdSelectAll: surface->SelectAll(); break;
        case CmdClearSelection:
            surface->ClearSelection();
            textSelection->Clear();
            break;
        case CmdTogglePane: SetPaneOpen(!settings.paneOpen); SaveSettings(); break;
        case CmdFind: ShowSearch(); break;
        case CmdFindNext: if (search->Hits().empty()) ShowSearch(); else search->Next(); break;
        case CmdFindPrevious: if (search->Hits().empty()) ShowSearch(); else search->Previous(); break;
        case CmdFitWidth: surface->FitWidth(); break;
        case CmdFitPage: surface->FitPage(); break;
        case CmdActualSize: navigation->ActualSize(); break;
        case CmdZoomIn: navigation->ZoomIn(); break;
        case CmdZoomOut: navigation->ZoomOut(); break;
        case CmdGoToPage: navigation->GoToPage(); break;
        case CmdBack: navigation->Back(); break;
        case CmdForward: navigation->Forward(); break;
        default:
            if (command >= CmdRecentFirst && command <= CmdRecentLast)
            {
                OpenRecent(command - CmdRecentFirst);
                break;
            }
            Log(std::format("command {} is not available yet", command)); // disabled in the menu; an accelerator may still come
            break;
        }
    }

    void MainWindow::CopyPdfText()
    {
        try
        {
            textSelection->Copy();
        }
        catch (...)
        {
            LogException("clipboard: copy the PDF's text");
            Message(std::format(L"Kopieren fehlgeschlagen: {}", ErrorText()), MessageKind::Error);
        }
    }

    void MainWindow::Message(std::wstring const& text, MessageKind kind)
    {
        if (statusBar) statusBar->ShowMessage(text, kind);
    }

    void MainWindow::RememberWindow()
    {
        WINDOWPLACEMENT placement{ sizeof(placement) };
        if (!GetWindowPlacement(window, &placement))
        {
            ThrowLastError("GetWindowPlacement");
        }
        settings.window = settings::WindowState{ placement.rcNormalPosition, placement.showCmd == SW_SHOWMAXIMIZED };
    }

    void MainWindow::SaveSettings()
    {
        try
        {
            settings.Save();
        }
        catch (...)
        {
            LogException("settings: save");
            Message(L"Die Einstellungen konnten nicht gespeichert werden.", MessageKind::Error);
        }
    }

    bool MainWindow::Close()
    {
        // Ending the process mid fetch/rebase/push could leave the repository mid-rebase or locked: the window waits.
        if (sync->RefusedWhileSyncing(L"Schließen")) return false;
        auto shown = session->Document();
        if (!session->ConfirmLeaveAll())
        {
            return false;
        }
        recovery->End(); // saved or discarded: nothing to recover
        RememberPlace();
        RememberWindow();
        // The next start shows the same tabs again (documents never saved have no file and are not kept).
        settings.openFiles.clear();
        for (int i = 0; i < session->TabCount(); ++i)
        {
            if (auto file = session->TabFile(i); file && i != session->TabOf(shown)) settings.openFiles.push_back(*file);
        }
        // The tab that was shown (the questions may have shown others) is the one shown at the next start.
        settings.lastFile = session->TabOf(shown) >= 0 ? session->TabFile(session->TabOf(shown)) : std::nullopt;
        SaveSettings();
        return true;
    }

    LRESULT MainWindow::Handle(UINT message, WPARAM wp, LPARAM lp)
    {
        switch (message)
        {
        case WM_NCDESTROY:
            RemovePropW(window, DarkColors::WindowProperty);
            break;
        case WM_SIZE:
            Layout();
            return 0;
        case WM_DPICHANGED:
        {
            auto const& bounds = *reinterpret_cast<RECT const*>(lp);
            if (!SetWindowPos(window, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                    bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE))
            {
                ThrowLastError("SetWindowPos (DPI change)");
            }
            return 0;
        }
        case WM_COMMAND:
            OnCommand(LOWORD(wp));
            return 0;
        case WM_NOTIFY:
            if (statusBar && statusBar->OnNotify(*reinterpret_cast<NMHDR const*>(lp))) return 0;
            if (tabStrip)
            {
                LRESULT result = 0;
                if (tabStrip->OnNotify(*reinterpret_cast<NMHDR const*>(lp), result)) return result;
            }
            break;
        case WM_CONTEXTMENU:
            // The pages' menu (InkPages leaves the right click to the parent); other children have their own.
            if (surface && reinterpret_cast<HWND>(wp) == surface->Window())
            {
                ShowPageMenu(lp);
                return 0;
            }
            break;
        case WM_APPCOMMAND:
            // The mouse's back/forward buttons (Windows makes them from WM_XBUTTONUP) and the keyboard's browser keys.
            switch (GET_APPCOMMAND_LPARAM(lp))
            {
            case APPCOMMAND_BROWSER_BACKWARD: OnCommand(CmdBack); return TRUE;
            case APPCOMMAND_BROWSER_FORWARD: OnCommand(CmdForward); return TRUE;
            }
            break;
        case WM_DROPFILES:
            OpenDropped(reinterpret_cast<HDROP>(wp));
            return 0;
        case WM_SETFOCUS:
            // The keyboard goes back where it was (the tree, the search box), else to the pages (scroll keys).
            if (surface)
            {
                HWND target = focusBefore && IsWindow(focusBefore) && IsChild(window, focusBefore) && IsWindowVisible(focusBefore)
                    ? focusBefore : surface->Window();
                SetFocus(target);
                return 0;
            }
            break;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE)
            {
                focusBefore = GetFocus();
                if (recovery) recovery->Deactivated(); // maybe for good (shutdown, log off): the copy now
            }
            else if (projectExplorer)
            {
                projectExplorer->Refresh(); // files may have changed in another app
                if (remoteFetch) remoteFetch->FetchIfDue(); // and the server (at most every few minutes)
            }
            break; // and the default handling (focus)
        case WM_INITMENUPOPUP:
            UpdateMenu();
            return 0;
        case WM_CLOSE:
            if (Close() && !DestroyWindow(window)) ThrowLastError("DestroyWindow (close main window)");
            return 0;
        case WM_DESTROY:
            UiQueue::Detach();
            // The parts go before the window's children do (the surface's ink thread hands its last pages back).
            recovery.reset();
            explorerCommands.reset();
            remoteFetch.reset();
            todoTab.reset(); // before the pane: its view listens to the pane's task commands
            projectExplorer.reset();
            sync.reset();
            // The feature classes that hold the surface go before it (the view takes its callbacks back).
            if (surface)
            {
                surface->tapped = nullptr;
                surface->mouseClaims = nullptr;
                surface->copyArea = nullptr;
                surface->deferPaste = nullptr;
                surface->firstPenStroke = nullptr;
                surface->mousePannedWithWriteTool = nullptr;
                surface->mouseGesture = nullptr;
                surface->touchHeld = nullptr;
                surface->selectionChanged = nullptr;
                surface->historyChanged = nullptr;
                surface->textEditingChanged = nullptr;
                surface->cursorAt = nullptr;
            }
            linkHover.reset();
            if (view) view->pdfLoaded = nullptr;
            search.reset();
            searchPane.reset();
            outline.reset();
            links.reset();
            pagesPane.reset();
            thumbnails.reset();
            importCommand.reset();
            insertCommand.reset();
            pageCommands.reset();
            exportCommand.reset();
            session.reset();
            tabStrip.reset();
            view.reset();
            textSelection.reset(); // after the view: its handlers call it
            toolbar.reset();
            surface.reset();
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wp, lp);
    }

    LRESULT CALLBACK MainWindow::Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
    {
        if (message == WM_NCCREATE)
        {
            auto self = reinterpret_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            if (!ChildControls::SetWindowData(hwnd, self)) return FALSE;
            self->window = hwnd;
        }
        auto self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self)
        {
            return DefWindowProcW(hwnd, message, wp, lp);
        }
        try
        {
            return self->Handle(message, wp, lp);
        }
        catch (...)
        {
            LogException(std::format("main window: message 0x{:X}", message));
            if (self->statusBar)
            {
                self->Message(L"Ein Fehler ist aufgetreten (Einzelheiten in errors.log).", MessageKind::Error);
            }
            return 0;
        }
    }
}
