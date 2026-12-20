# Release smoke test on Windows: installs mud with install.ps1, piped from a local web server
# that serves the archives in the folder -Dist, then makes a first project with it. Run by
# .github/workflows/release.yml on a clean runner with Visual Studio, Python and Git.
param([Parameter(Mandatory)][string]$Dist)
$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path "$PSScriptRoot\..\..").Path
$work = Join-Path ([IO.Path]::GetTempPath()) ('mud-smoke-' + [guid]::NewGuid())
function Step([string]$text) { Write-Host "`n=== $text" }
function Fail([string]$text) { throw "smoke: FAILED: $text" }
# After a program: fails when it exited with an error.
function Check([string]$what) { if ($LASTEXITCODE -ne 0) { Fail "$what exited with $LASTEXITCODE" } }

# What the server serves: the scripts, the archives, and a copy of them with a wrong checksum.
$www = "$work\www"
New-Item -ItemType Directory -Path "$www\good", "$www\bad", "$work\home" | Out-Null
Copy-Item "$Dist\*" "$www\good\"
Copy-Item "$Dist\*" "$www\bad\"
Get-ChildItem "$www\bad\*.zip" | ForEach-Object { Add-Content -NoNewline -Path $_.FullName -Value 'x' }
Copy-Item "$repo\install.ps1" "$www\install.ps1"
$text = Get-Content -Raw "$repo\install.ps1"

$port = 8765
$url = "http://127.0.0.1:$port"
$server = Start-Process python -ArgumentList '-m', 'http.server', $port, '--bind', '127.0.0.1', '--directory', $www -PassThru -NoNewWindow
try {
  foreach ($attempt in 1..50) {
    try { Invoke-WebRequest -UseBasicParsing "$url/install.ps1" | Out-Null; break } catch { Start-Sleep -Milliseconds 200 }
  }

  # A home of its own for the scripts, whose default folder is ~\.local\bin.
  $savedProfile = $env:USERPROFILE
  $env:USERPROFILE = "$work\home"
  $installed = "$work\home\.local\bin\mud.exe"

  Step 'a truncated install.ps1 runs nothing'
  $env:MUD_DOWNLOAD_URL = "$url/good"
  foreach ($length in 100, 400, 1000, 2000, [int]($text.Length / 2), ($text.Length - 12), ($text.Length - 3)) {
    Set-Content -NoNewline -Path "$www\cut.ps1" -Value $text.Substring(0, $length)
    powershell -NoProfile -Command "irm $url/cut.ps1 | iex" *> $null
    if (Test-Path $installed) { Fail "install.ps1 cut at $length characters installed mud" }
  }

  Step 'a wrong checksum installs nothing'
  $env:MUD_DOWNLOAD_URL = "$url/bad"
  powershell -NoProfile -Command "irm $url/install.ps1 | iex"
  if ($LASTEXITCODE -eq 0) { Fail 'install.ps1 accepted a bad checksum' }
  if (Test-Path $installed) { Fail 'install.ps1 installed mud despite a bad checksum' }

  Step 'install.ps1 piped into Windows PowerShell 5.1'
  $env:MUD_DOWNLOAD_URL = "$url/good"
  powershell -NoProfile -Command "irm $url/install.ps1 | iex"; Check 'install.ps1 in powershell'
  if (-not (Test-Path $installed)) { Fail "install.ps1 did not install $installed" }

  Step 'install.ps1 piped into PowerShell 7, into a given folder'
  $env:MUD_INSTALL_DIR = "$work\elsewhere"
  pwsh -NoProfile -Command "irm $url/install.ps1 | iex"; Check 'install.ps1 in pwsh'
  & "$work\elsewhere\mud.exe" --version; Check 'mud --version'
  Remove-Item env:MUD_INSTALL_DIR, env:MUD_DOWNLOAD_URL
  $env:USERPROFILE = $savedProfile
} finally {
  Stop-Process -Id $server.Id -ErrorAction SilentlyContinue
}

# Only the system's folders, Git and the installed mud: no CMake or Ninja from the runner.
$env:PATH = @(
  "$work\home\.local\bin", "$env:SystemRoot\System32", $env:SystemRoot, "$env:SystemRoot\System32\Wbem",
  "$env:SystemRoot\System32\WindowsPowerShell\v1.0", "$env:ProgramFiles\Git\cmd") -join ';'
$env:MUD_HOME = "$work\mud-home"
if (Get-Command cmake, ninja -ErrorAction SilentlyContinue) { Fail 'cmake or ninja is on PATH' }

Step 'mud --version'
mud --version; Check 'mud --version'
Set-Location $work
Step 'mud new hello'
mud new hello; Check 'mud new'
Set-Location hello
Step 'mud build'
mud build; Check 'mud build'
Step 'mud run'
$out = (& mud run) -join "`n"
if ($LASTEXITCODE -ne 0 -or $out -notmatch 'Hello from hello!') { Fail "mud run printed: $out" }
Write-Host $out

Step 'mud add fmt'
mud add fmt; Check 'mud add'
Set-Content -Path src\main.cpp -Value @'
#include <fmt/core.h>

int main() { fmt::print("Hello from fmt {}!\n", FMT_VERSION); }
'@
Step 'mud run with fmt'
$out = (& mud run) -join "`n"
if ($LASTEXITCODE -ne 0 -or $out -notmatch 'Hello from fmt ') { Fail "mud run printed: $out" }
Write-Host $out
Step 'passed'
