# Build dist\f103_tool.exe from tools\launcher\f103_tool.cs
# ASCII only (keeps PowerShell 5.1 happy regardless of file encoding).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\launcher\build.ps1
#
param(
    [string]$OutDir = ''
)

$ErrorActionPreference = 'Stop'

$here = $PSScriptRoot
$root = Split-Path (Split-Path $here -Parent) -Parent
if (-not $OutDir) { $OutDir = Join-Path $root 'dist' }
if (-not (Test-Path -LiteralPath $OutDir)) { New-Item -ItemType Directory -Path $OutDir -Force | Out-Null }

$src = Join-Path $here 'f103_tool.cs'
if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }

# locate System.Management.Automation (PowerShell SDK).
$sma = 'C:\Windows\System32\WindowsPowerShell\v1.0\System.Management.Automation.dll'
if (-not (Test-Path -LiteralPath $sma)) {
    $gac = 'C:\Windows\Microsoft.NET\assembly\GAC_MSIL\System.Management.Automation'
    $hit = Get-ChildItem -LiteralPath $gac -Recurse -Filter 'System.Management.Automation.dll' -ErrorAction SilentlyContinue |
           Sort-Object FullName -Descending | Select-Object -First 1
    if ($hit) { $sma = $hit.FullName }
}
if (-not (Test-Path -LiteralPath $sma)) { throw 'cannot find System.Management.Automation.dll (PowerShell SDK)' }
Write-Host ("PS SDK : {0}" -f $sma)

$exe = Join-Path $OutDir 'f103_tool.exe'
if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }

# The C# encoders live in tools\enc\*.cs (plain source files). Compile them into
# the exe so the packaged app never needs Add-Type at runtime.
$encSrcFile  = Join-Path $root 'tools\enc\encoder.cs'
$encSrcFile2 = Join-Path $root 'tools\enc\adaptive.cs'
$camSrcFile  = Join-Path $root 'tools\enc\cam_decode.cs'
foreach ($f in @($encSrcFile, $encSrcFile2, $camSrcFile)) {
    if (-not (Test-Path -LiteralPath $f)) { throw "missing $f" }
}

function Get-CsBody {
    param([string]$Path)
    $text  = [System.IO.File]::ReadAllText($Path, [System.Text.Encoding]::UTF8)
    $lines = $text -split "`r?`n"
    # C# forbids using-directives after declarations; the launcher has its own.
    return @($lines | Where-Object { $_ -notmatch '^\s*using\s+[\w\.]+\s*;\s*$' })
}

$encBody  = Get-CsBody -Path $encSrcFile
Write-Host ("encoder1: {0} lines from enc\encoder.cs" -f $encBody.Count)
$encBody2 = Get-CsBody -Path $encSrcFile2
Write-Host ("encoder2: {0} lines from enc\adaptive.cs" -f $encBody2.Count)
$camBody  = Get-CsBody -Path $camSrcFile
Write-Host ("camdec  : {0} lines from enc\cam_decode.cs" -f $camBody.Count)

$launcher = Get-Content -LiteralPath $src -Raw -Encoding ASCII
$combined = $launcher + "`r`n`r`n// ---- LcdFrameEncoder (tools/enc/encoder.cs) ----`r`n" +
            ($encBody -join "`r`n") + "`r`n" +
            "`r`n// ---- LcdAdaptiveEncoder (tools/enc/adaptive.cs) ----`r`n" +
            ($encBody2 -join "`r`n") + "`r`n" +
            "`r`n// ---- LcdCamDecoder (tools/enc/cam_decode.cs) ----`r`n" +
            ($camBody -join "`r`n") + "`r`n"

$refs = @(
    'System.dll',
    'System.Core.dll',
    'System.Windows.Forms.dll',
    'System.Drawing.dll',
    $sma
)

Write-Host ("source : {0}" -f $src)
Add-Type -TypeDefinition $combined `
         -Language CSharp `
         -OutputAssembly $exe `
         -OutputType ConsoleApplication `
         -ReferencedAssemblies $refs

if (-not (Test-Path -LiteralPath $exe)) { throw 'compile produced no exe' }
Write-Host ("built  : {0}  ({1:N0} KB)" -f $exe, ((Get-Item -LiteralPath $exe).Length / 1KB))

# the packaged app needs the script (and the test image for --selftest) next to it
$tool = Join-Path $root 'tools\img2lcd_gui.ps1'
Copy-Item -LiteralPath $tool -Destination (Join-Path $OutDir 'img2lcd_gui.ps1') -Force
Write-Host ("copied : img2lcd_gui.ps1")

# camera source (dot-sourced by img2lcd_gui.ps1 on startup)
$camSrc = Join-Path $root 'tools\cam_source.ps1'
if (Test-Path -LiteralPath $camSrc) {
    Copy-Item -LiteralPath $camSrc -Destination (Join-Path $OutDir 'cam_source.ps1') -Force
    Write-Host ("copied : cam_source.ps1")
} else {
    Write-Host ("WARN   : cam_source.ps1 missing, camera group will not load")
}

$bars = Join-Path $root 'tools\color_bars.png'
if (Test-Path -LiteralPath $bars) {
    Copy-Item -LiteralPath $bars -Destination (Join-Path $OutDir 'color_bars.png') -Force
    Write-Host ("copied : color_bars.png")
}

Write-Host ''
Write-Host 'package contents:'
Get-ChildItem -LiteralPath $OutDir | Select-Object Name, Length |
    Format-Table -AutoSize | Out-String | Write-Host

$encDir = Join-Path $root 'tools\enc'
if (Test-Path -LiteralPath $encDir) {
    $destEnc = Join-Path $OutDir 'enc'
    if (Test-Path -LiteralPath $destEnc) { Remove-Item -LiteralPath $destEnc -Recurse -Force }
    Copy-Item -LiteralPath $encDir -Destination $destEnc -Recurse -Force
    Write-Host ("copied : enc\ (C# sources for dev mode)")
}
