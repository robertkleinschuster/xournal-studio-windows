# The todo.txt tab (the full view of todo.txt) in Windows Sandbox: opened with a double-click on todo.txt in the explorer,
# its filter tree (a project filters the list, Alle Aufgaben shows all again), sorting by a column header (twice: the
# other way round), Bearbeiten saved unchanged (two projects stay), Entf deleting the selected task, Erledigte
# archivieren (done tasks moved to done.txt), a linked page opened from its Dokument column (the
# document comes into view), and the tab opened from the Aufgaben pane and closed with Strg+W.
#   UiTests\Run-AppTest.ps1 -Test UiTests\TodoViewTest.ps1 -Extra D:\src\InkPages\.local-build\tools\uiaprobe.exe
. C:\sbx\TestKit.ps1

function Lines($file = 'C:\work\todo.txt') {
    for ($try = 1; ; $try++) {
        try { if (Test-Path $file) { return [IO.File]::ReadAllText($file) } else { return '' } }
        catch [IO.IOException] {
            if ($try -ge 20) { throw }
            Start-Sleep -Milliseconds 100
        }
    }
}
function WaitFor($what, [scriptblock]$condition) {
    for ($i = 0; $i -lt 20 -and -not (& $condition); $i++) { Start-Sleep -Milliseconds 500 }
    if (-not (& $condition)) { Shot "failed-$what"; throw "timed out: $what - todo.txt: $(Lines)" }
}
# comctl32 controls through the native UI Automation client (InkPages' uiaprobe): ASCII parts of names.
function Probe($text) {
    $r = & C:\sbx\data\uiaprobe.exe XournalStudioWindow $text
    if ($LASTEXITCODE -eq 0) { $p = "$r".Trim() -split ' '; return @([int]$p[0], [int]$p[1]) }
    return $null
}
function At($class, $text) {
    for ($i = 0; $i -lt 10; $i++) {
        $r = & C:\sbx\data\uiaprobe.exe $class $text
        if ($LASTEXITCODE -eq 0) { $p = "$r".Trim() -split ' '; return @([int]$p[0], [int]$p[1]) }
        Start-Sleep -Milliseconds 300
    }
    Shot ("missing-" + ($text -replace '[^A-Za-z0-9]', '_')) | Out-Null
    throw "'$text' not found in a $class window"
}
function DocumentCellClick($rowText) {
    # The Dokument cell of a linked task: the visible Dokument header's column at the row's line (the document's name
    # is in the explorer too; the hidden side pane's list is not on the screen).
    $header = & C:\sbx\data\uiaprobe.exe XournalStudioWindow 'Dokument' --exact --visible
    if ($LASTEXITCODE -ne 0) { Shot 'missing-document-header' | Out-Null; throw 'no visible Dokument column header' }
    $row = & C:\sbx\data\uiaprobe.exe XournalStudioWindow $rowText --visible
    if ($LASTEXITCODE -ne 0) { Shot 'missing-row' | Out-Null; throw "no visible row '$rowText'" }
    $x = [int](("$header".Trim() -split ' ')[0]); $y = [int](("$row".Trim() -split ' ')[1])
    [Inj]::ClickPixel($x, $y); Start-Sleep -Milliseconds 700
    "click the Dokument cell of $rowText"
}
function ClickAt($class, $text) { $a = At $class $text; [Inj]::ClickPixel($a[0], $a[1]); Start-Sleep -Milliseconds 700; "click $text" }
function AppTitle {
    # The app window's title (Process.MainWindowTitle may name another top-level window of the process, such as a
    # list's label tip, and then reads empty).
    $cond = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ClassNameProperty, 'XournalStudioWindow')
    $window = [System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children, $cond)
    if ($null -eq $window) { return '' }
    $window.Current.Name
}
function Title { AppTitle }
function WaitTitle($pattern) {
    for ($i = 0; $i -lt 20 -and (Title) -notmatch $pattern; $i++) { Start-Sleep -Milliseconds 500 }
    if ((Title) -notmatch $pattern) { Shot "failed-title"; throw "window title '$(Title)' does not match '$pattern'" }
    "title: $(Title)"
}

Invoke-Test {
    New-Item -ItemType Directory -Force C:\work | Out-Null
    Copy-Item C:\sbx\data\Schaltungen.xopp, C:\sbx\data\Schaltungen.pdf C:\work
    $lines = @(
        '(A) 2026-11-15 Blatt 3 rechnen +Mathe @uni',
        '2026-11-15 HUE abgeben +GET +Mathe @home due:2026-01-01',
        '(B) 2026-11-16 Altklausur +GET',
        '2026-11-15 Schaltung lesen +GET doc:Schaltungen.xopp#p2',
        'x 2026-11-20 2026-11-15 Fertig +Mathe')
    [IO.File]::WriteAllText('C:\work\todo.txt', ($lines -join "`r`n") + "`r`n")
    New-Item -ItemType Directory -Force "$out\config" | Out-Null
    Set-Content "$out\config\settings-native.json" '{"paneOpen":true,"paneTab":0,"projectFolder":"C:\\work","doneTasksShown":true}'
    $env:XOURNAL_STUDIO_CONFIG_DIR = "$out\config"
    $env:XOURNAL_STUDIO_LOG = "$out\app.log"

    Start-TestApp 'XournalStudio.exe'
    Start-Sleep 2

    # 1. A double-click on todo.txt in the explorer opens the todo.txt tab.
    $file = At 'XournalStudioWindow' 'todo.txt'
    [Inj]::ClickPixel($file[0], $file[1]); Start-Sleep -Milliseconds 80; [Inj]::ClickPixel($file[0], $file[1])
    WaitTitle '^todo\.txt'
    Start-Sleep -Milliseconds 500
    Shot '01-todo-tab'
    & C:\sbx\data\uiaprobe.exe XournalStudioWindow | Out-File "$out\uia-tree.txt" -Encoding utf8
    foreach ($title in 'Blatt 3', 'Altklausur', 'Schaltung lesen', 'Alle Aufgaben (4)', 'Mathe (2)', 'GET (3)', 'home (1)') {
        At 'XournalStudioWindow' $title | Out-Null
    }

    # 2. The filter: +Mathe shows only its tasks (HUE has it as its second project); Alle Aufgaben all again.
    ClickAt 'XournalStudioWindow' 'Mathe (2)' | Out-Null
    Start-Sleep -Milliseconds 500
    Shot '02-filter-mathe'
    if (Probe 'Altklausur') { throw 'the +Mathe filter still shows Altklausur' }
    At 'XournalStudioWindow' 'Blatt 3' | Out-Null
    At 'XournalStudioWindow' 'HUE abgeben' | Out-Null
    ClickAt 'XournalStudioWindow' 'Alle Aufgaben' | Out-Null
    Start-Sleep -Milliseconds 500
    At 'XournalStudioWindow' 'Altklausur' | Out-Null
    'filter: ok'

    # 3. Sorting by the Aufgabe column: a click on its header (the list's first column, at the list's top left - the
    # list found by its control id 41; the hidden Aufgaben pane has a header of the same name), first ascending
    # (Altklausur before HUE in +GET), then descending.
    function ClickHeader {
        $cond = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, '41')
        $list = [System.Windows.Automation.AutomationElement]::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $cond)
        if ($null -eq $list) { Shot 'missing-list'; throw 'the todo.txt list (id 41) was not found' }
        $r = $list.Current.BoundingRectangle
        "list at $($r.X),$($r.Y) $($r.Width)x$($r.Height)"
        # The header row is at least 24 px high (96 DPI) and Aufgabe at least 220 px wide: 12 px down, 60 px in.
        [Inj]::ClickPixel([int]($r.X + 60), [int]($r.Y + 12)); Start-Sleep -Milliseconds 800
    }
    ClickHeader
    $alt = At 'XournalStudioWindow' 'Altklausur'; $hue = At 'XournalStudioWindow' 'HUE abgeben'
    if ($alt[1] -ge $hue[1]) { throw "ascending: Altklausur ($($alt[1])) should come before HUE ($($hue[1]))" }
    ClickHeader
    Shot '03-sorted-descending'
    $alt = At 'XournalStudioWindow' 'Altklausur'; $hue = At 'XournalStudioWindow' 'HUE abgeben'
    if ($alt[1] -le $hue[1]) { throw "descending: Altklausur ($($alt[1])) should follow HUE ($($hue[1]))" }
    'sort: ok'

    # 3b. Bearbeiten, Speichern without a change: the line with two projects stays exactly as it was.
    $before = Lines
    $row = At 'XournalStudioWindow' 'HUE abgeben'
    [Inj]::RightClickPixel($row[0], $row[1]); Start-Sleep -Milliseconds 700
    ClickAt '#32768' 'Bearbeiten' | Out-Null
    Start-Sleep -Milliseconds 800
    Shot '03b-edit-two-projects'
    ClickAt '#32770' 'Speichern' | Out-Null
    Start-Sleep -Milliseconds 800
    if ((Lines) -ne $before) { throw "saving unchanged rewrote todo.txt: $(Lines)" }
    'unchanged save: ok'

    # 3c. Entf on a selected task deletes it (asked) - not the hidden document's selection.
    ClickAt 'XournalStudioWindow' 'Altklausur' | Out-Null
    [Inj]::Key(0x2E); Start-Sleep -Milliseconds 800   # Entf
    Shot '03c-delete-question'
    ClickAnywhere ('L' + [char]0x00F6 + 'schen') | Out-Null   # ASCII script: Windows PowerShell 5.1 reads it as ANSI
    WaitFor 'delete with Entf' { (Lines) -notmatch 'Altklausur' }
    'Entf: ok'

    # 4. Erledigte archivieren: asked, then the done task is in done.txt and no longer in todo.txt.
    ClickAt 'XournalStudioWindow' 'Erledigte archivieren' | Out-Null
    Start-Sleep -Milliseconds 800
    Shot '04-archive-question'
    ClickAnywhere 'Archivieren' | Out-Null
    WaitFor 'archive' { (Lines 'C:\work\done.txt') -match 'x 2026-11-20 2026-11-15 Fertig \+Mathe' -and (Lines) -notmatch 'Fertig' }
    "todo.txt after archiving: $(Lines)"
    "done.txt: $(Lines 'C:\work\done.txt')"

    # 5. The Dokument column of a linked task opens its document: the documents come into view.
    DocumentCellClick 'Schaltung lesen' | Out-Null
    WaitTitle 'Schaltungen'
    Shot '05-link-opened'

    # 6. Vollansicht öffnen in the Aufgaben pane opens the tab again; Strg+W closes it.
    $tab = & C:\sbx\data\uiaprobe.exe XournalStudioWindow 'Aufgaben' --exact
    if ($LASTEXITCODE -ne 0) { throw 'the Aufgaben tab was not found' }
    $x, $y = "$tab".Trim() -split ' '; [Inj]::ClickPixel([int]$x, [int]$y); Start-Sleep -Milliseconds 700
    ClickAt 'XournalStudioWindow' 'Vollansicht' | Out-Null
    WaitTitle '^todo\.txt'
    Shot '06-full-view-again'
    [Inj]::Ctrl(0x57); Start-Sleep -Milliseconds 800   # Strg+W
    WaitTitle 'Schaltungen'
    Shot '07-closed'

    Get-Content "$out\config\errors.log" -ErrorAction SilentlyContinue | ForEach-Object { "errors.log: $_" }
}
