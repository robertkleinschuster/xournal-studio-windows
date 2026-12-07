# The color of selected ink: a generated document with a black pen stroke (with an attribute of another program) and a
# yellow highlighter; Strg+A selects them, the toolbar's "Farbe der ausgewaehlten Striche" -> "Rot" recolors them; saved:
# the pen stroke is #ff0000ff, the highlighter #ff00007f (it keeps its transparency), every other attribute and the
# points stay. Strg+Z and save: both colors are back exactly as they were written.
#   UiTests\Run-AppTest.ps1 -Test UiTests\RecolorTest.ps1 -Extra <uiaprobe.exe>
# (Umlauts as [char] codes: Windows PowerShell 5.1 reads a script without BOM in the ANSI code page.)
. C:\sbx\TestKit.ps1

function Ctrl($k, $label) { [Inj]::Ctrl($k); Start-Sleep -Milliseconds 1500; "ctrl+$label" }

function At($class, $text) {
    for ($i = 0; $i -lt 10; $i++) {
        $r = & C:\sbx\data\uiaprobe.exe $class $text --exact
        if ($LASTEXITCODE -eq 0 -and $r) { $p = "$r".Trim() -split ' '; return @([int]$p[0], [int]$p[1]) }
        Start-Sleep -Milliseconds 300
    }
    throw "'$text' not found in $class by uiaprobe"
}
function ClickAt($class, $text) { $a = At $class $text; [Inj]::ClickPixel($a[0], $a[1]); Start-Sleep -Milliseconds 800; "click $text at $($a[0]),$($a[1])" }

function Write-Document($file) {
    $xml = '<xournal creator="test" fileversion="4"><title>Recolor</title><page width="595" height="842">' +
        '<background type="solid" color="#ffffffff" style="plain"/><layer>' +
        '<stroke tool="pen" color="#000000ff" width="1.41 1.2 1.3" capStyle="round" ts="0" fn="" extra="kept">100 100 200 120 300 140</stroke>' +
        '<stroke tool="highlighter" color="#ffff007f" width="8.5">100 300 300 300</stroke>' +
        '</layer></page></xournal>'
    $stream = [IO.File]::Create($file)
    try {
        $gzip = New-Object IO.Compression.GZipStream($stream, [IO.Compression.CompressionMode]::Compress)
        try { $bytes = [Text.Encoding]::UTF8.GetBytes($xml); $gzip.Write($bytes, 0, $bytes.Length) } finally { $gzip.Dispose() }
    } finally { $stream.Dispose() }
}

function Strokes($file) {
    $stream = [IO.File]::OpenRead($file)
    try {
        $gzip = New-Object IO.Compression.GZipStream($stream, [IO.Compression.CompressionMode]::Decompress)
        $doc = New-Object Xml.XmlDocument
        $doc.LoadXml((New-Object IO.StreamReader($gzip, [Text.Encoding]::UTF8)).ReadToEnd())
        @($doc.SelectNodes('//stroke'))
    } finally { $stream.Dispose() }
}

function Expect-Strokes($file, $pen, $highlighter) {
    $s = Strokes $file
    if ($s.Count -ne 2) { throw "expected 2 strokes, found $($s.Count)" }
    $p = $s | Where-Object { $_.GetAttribute('tool') -eq 'pen' }
    $h = $s | Where-Object { $_.GetAttribute('tool') -eq 'highlighter' }
    "pen: $($p.OuterXml)"
    "highlighter: $($h.OuterXml)"
    if ($p.GetAttribute('color') -ne $pen) { throw "pen color $($p.GetAttribute('color')), expected $pen" }
    if ($h.GetAttribute('color') -ne $highlighter) { throw "highlighter color $($h.GetAttribute('color')), expected $highlighter" }
    if ($p.GetAttribute('extra') -ne 'kept' -or $p.GetAttribute('width') -ne '1.41 1.2 1.3') { throw 'the pen stroke lost an attribute' }
    if ($p.InnerText.Trim() -ne '100 100 200 120 300 140') { throw "the pen stroke's points changed: $($p.InnerText)" }
}

Invoke-Test {
    New-Item -ItemType Directory -Force C:\work | Out-Null
    $file = 'C:\work\Recolor.xopp'
    Write-Document $file
    $env:XOURNAL_STUDIO_CONFIG_DIR = "$out\config"
    $env:XOURNAL_STUDIO_LOG = "$out\app.log"
    New-Item -ItemType Directory -Force $env:XOURNAL_STUDIO_CONFIG_DIR | Out-Null
    Start-TestApp 'XournalStudio.exe' "`"$file`""
    Start-Sleep 3
    [Inj]::MoveMouse([int]([Inj]::W / 2), [int]([Inj]::H / 2))

    Ctrl 0x41 'A'
    Shot '01-selected'
    ClickAt 'XournalStudioWindow' ('Farbe der ausgew' + [char]0xE4 + 'hlten Striche')
    Shot '02-menu'
    ClickAt '#32768' 'Rot'
    Start-Sleep 1
    Shot '03-recolored'
    $log = "$out\app.log.inkpages.log"
    if (-not (Select-String $log -Pattern 'selection: 2 strokes recolored to #ff0000' -Quiet)) { throw "the strokes were not recolored (see $log)" }
    Ctrl 0x53 'S'
    Start-Sleep 2
    Expect-Strokes $file '#ff0000ff' '#ff00007f'

    Ctrl 0x5A 'Z'
    Ctrl 0x53 'S'
    Start-Sleep 2
    Shot '04-undone'
    Expect-Strokes $file '#000000ff' '#ffff007f'
    'recolor: done'
}
