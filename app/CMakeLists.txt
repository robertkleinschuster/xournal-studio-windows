# app: XournalStudio.exe - the window and its feature classes (menu, toolbar, side pane, document session, page ink
# bridge, page underlay, messages, PDF export, explorer, sync, tasks, recovery copies). Depends on pdf, io (and so
# model, base), the services (project, git, tasks, recovery, settings) and InkPages.
add_executable(XournalStudio WIN32
    src/main.cpp
    src/AppFolder.cpp
    src/UiQueue.cpp
    src/MainMenu.cpp
    src/AppToolbar.cpp
    src/MainWindow.cpp
    src/SidePane.cpp
    src/TabStrip.cpp
    src/ExplorerTree.cpp
    src/ProjectSnapshot.cpp
    src/ProjectExplorer.cpp
    src/ExplorerCommands.cpp
    src/SyncController.cpp
    src/RemoteFetch.cpp
    src/TaskCommands.cpp
    src/TaskFilterTree.cpp
    src/TodoTab.cpp
    src/TodoView.cpp
    src/TaskListView.cpp
    src/NamePicker.cpp
    src/NewTaskForm.cpp
    src/TaskEditDialog.cpp
    src/TasksPane.cpp
    src/ChildControls.cpp
    src/RecoveryCopies.cpp
    src/DelayedAction.cpp
    src/Questions.cpp
    src/Dialogs.cpp
    src/NativeTheme.cpp
    src/ErrorText.cpp
    src/PdfExportCommand.cpp
    src/PageCommands.cpp
    src/PageThumbnails.cpp
    src/PagesPane.cpp
    src/OutlinePane.cpp
    src/PdfLinks.cpp
    src/PdfTextSelection.cpp
    src/LinkHover.cpp
    src/ViewNavigation.cpp
    src/GoToPageDialog.cpp
    src/StatusBar.cpp
    src/PageContextMenu.cpp
    src/FileDrop.cpp
    src/PdfOutline.cpp
    src/DocumentSearch.cpp
    src/SearchPane.cpp
    src/ThumbnailDrawing.cpp
    src/InsertPagesDialog.cpp
    src/InsertPagesCommand.cpp
    src/PdfImportCommand.cpp
    src/PdfPages.cpp
    src/DocumentSession.cpp
    src/DocumentView.cpp
    src/InkConvert.cpp
    src/PageInkBridge.cpp
    src/PageInkBridges.cpp
    src/PageUnderlay.cpp
    src/PdfPageRenderer.cpp
    src/RenderQueue.cpp
    src/Bitmaps.cpp
    src/DarkPdf.cpp
    src/PdfBackground.cpp
    src/PictureBitmaps.cpp
    src/TextDrawing.cpp
    src/FilePictures.cpp
    src/FileTexts.cpp
    src/SelectionClipboard.cpp
    app.rc
)
include(${CMAKE_CURRENT_LIST_DIR}/Darkmodelib.cmake)
target_link_libraries(XournalStudio PRIVATE XournalDarkmodelib)
target_compile_options(XournalStudio PRIVATE ${XOURNAL_COMPILE_OPTIONS})
target_link_options(XournalStudio PRIVATE /MANIFEST:NO) # the manifest is a resource (app.manifest)
# The pen cursors come from InkPages' demo (a dot per palette color x width step), included by app.rc.
target_include_directories(XournalStudio PRIVATE src ${INKPAGES_DIR}/demo)
target_link_libraries(XournalStudio PRIVATE XournalIo XournalPdf XournalSearch XournalImport
    XournalProject XournalGit XournalTasks XournalRecovery XournalSettings InkPages shell32 ole32 windowsapp comctl32 shlwapi d2d1 dwrite d3d11 dxgi dxguid windowscodecs windows.data.pdf dwmapi uxtheme msimg32)
# Search reads the PDF's text with PDFium (delay-loaded): pdfium.dll and its licenses next to the exe (install.ps1 stages
# the DLLs it finds there).
xournal_deploy_pdfium(XournalStudio)
