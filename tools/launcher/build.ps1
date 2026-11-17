# Build dist\f103_tool.exe from tools\launcher\f103_tool.cs
# ASCII only (no BOM needed).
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
# classic path first, then the GAC (version folder varies per machine).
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

$refs = @(
    'System.dll',
    'System.Core.dll',
    'System.Windows.Forms.dll',
    'System.Drawing.dll',
    $sma
)

Write-Host ("source : {0}" -f $src)
Add-Type -TypeDefinition (Get-Content -LiteralPath $src -Raw -Encoding ASCII) `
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

$bars = Join-Path $root 'tools\color_bars.png'
if (Test-Path -LiteralPath $bars) {
    Copy-Item -LiteralPath $bars -Destination (Join-Path $OutDir 'color_bars.png') -Force
    Write-Host ("copied : color_bars.png")
}

Write-Host ''
Write-Host 'package contents:'
Get-ChildItem -LiteralPath $OutDir | Select-Object Name, Length |
    Format-Table -AutoSize | Out-String | Write-Host
