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
function Has([string]$text, [string]$part) { if (-not $text.Contains($part)) { Fail "``$part`` is not in: $text" } }
# `mud <arguments>`, whose standard output holds the text.
function Prints([string]$text, [string[]]$arguments) {
  $out = (& mud @arguments) -join "`n"
  Check "mud $arguments"
  Write-Host $out
  Has $out $text
}
# A second build in this folder finds everything done.
function BuildsNothing {
  $said = (& mud build 2>&1 | ForEach-Object { "$_" }) -join "`n"
  Check 'the second build'
  Write-Host $said
  if ($said -match 'Building|Configuring|Fetching') { Fail 'the second build did something' }
  Has $said 'Finished dev in'
}

# What the server serves: the scripts, the archives, and a copy of them with a wrong checksum.
$www = "$work\www"
New-Item -ItemType Directory -Path "$www\good", "$www\bad", "$work\home" | Out-Null
Copy-Item "$Dist\*" "$www\good\"
Copy-Item "$Dist\*" "$www\bad\"
Get-ChildItem "$www\bad\*.zip" | ForEach-Object { Add-Content -NoNewline -Path $_.FullName -Value 'x' }
Copy-Item "$repo\install.ps1" "$www\install.ps1"
# And the newest release, at GitHub's addresses with the server's in front of them. releases/latest is
# a 404 there, as it is at GitHub when every release is a pre-release.
$newest = (Get-Content -Raw "$repo\.github\release\newest.txt").Trim()
$releases = 'github.com/flicksell/mudskipper/releases'
$raw = "$www\raw.githubusercontent.com\flicksell\mudskipper\main\.github\release"
New-Item -ItemType Directory -Path "$www\$releases\download\$newest", $raw | Out-Null
Copy-Item "$repo\.github\release\newest.txt" $raw
foreach ($name in 'mud-x86_64-pc-windows-msvc.zip', 'mud-x86_64-pc-windows-msvc.zip.sha256') {
  Invoke-WebRequest -MaximumRetryCount 3 -RetryIntervalSec 5 "https://$releases/download/$newest/$name" -OutFile "$www\$releases\download\$newest\$name"
}
Invoke-WebRequest -MaximumRetryCount 3 -RetryIntervalSec 5 https://raw.githubusercontent.com/flicksell/mudskipper/v0.1.1/install.ps1 -OutFile "$www\latest.ps1"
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

  Step 'install.ps1 again: it takes the place of what is there, and says how to uninstall'
  $said = (powershell -NoProfile -Command "irm $url/install.ps1 | iex") -join "`n"; Check 'install.ps1 again'
  Write-Host $said
  Has $said "to $installed, in place of mud "
  Has $said "Remove-Item -Recurse -Force `"$env:LOCALAPPDATA\mud`", `"$installed`""

  Step 'install.ps1 piped into PowerShell 7, into a given folder'
  $env:MUD_INSTALL_DIR = "$work\elsewhere"
  pwsh -NoProfile -Command "irm $url/install.ps1 | iex"; Check 'install.ps1 in pwsh'
  & "$work\elsewhere\mud.exe" --version; Check 'mud --version'
  Remove-Item env:MUD_INSTALL_DIR, env:MUD_DOWNLOAD_URL

  Step 'install.ps1 takes the newest release when all are pre-releases'
  # The scripts as they are, with an Invoke-WebRequest that asks the server for every https address.
  $asks = "function Invoke-WebRequest([switch]`$UseBasicParsing, `$Uri, `$OutFile) {
    Microsoft.PowerShell.Utility\Invoke-WebRequest -UseBasicParsing -Uri (`$Uri -replace '^https://', '$url/') -OutFile `$OutFile }"
  foreach ($shell in 'powershell', 'pwsh') {
    $env:MUD_INSTALL_DIR = "$work\newest-$shell"
    # That of 0.1.1 asks for releases/latest, so it shows that the server has none.
    $said = (& $shell -NoProfile -Command "$asks; irm $url/latest.ps1 | iex" 2>&1 | ForEach-Object { "$_" }) -join "`n"
    if ($LASTEXITCODE -eq 0) { Fail "the server has a latest release: $said" }
    Write-Host $said
    Has ($said -replace '\s') '404'
    $said = (& $shell -NoProfile -Command "$asks; irm $url/install.ps1 | iex") -join "`n"; Check "install.ps1 in $shell"
    Write-Host $said
    Has $said "downloading https://$releases/download/$newest/"
    Has $said "installed mud $($newest.Substring(1)) ("
  }
  Remove-Item env:MUD_INSTALL_DIR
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

Step 'the licences in the archive'
Expand-Archive -Path "$Dist\mud-x86_64-pc-windows-msvc.zip" -DestinationPath "$work\archive"
$licence = Get-Content -Raw "$work\archive\LICENSE"
Has $licence 'MIT License'
$others = Get-Content -Raw "$work\archive\THIRD-PARTY-LICENSES"
foreach ($name in 'bzip2', 'miniz', 'nlohmann', 'tomlplusplus', 'xz', 'zstd') { Has $others "= $name`n" }

Step 'mud --version'
$version = [regex]::Match((Get-Content -Raw "$repo\CMakeLists.txt"), '(?m)^project\(mudskipper VERSION (\S+)').Groups[1].Value
$commit = if ($env:GITHUB_SHA) { $env:GITHUB_SHA.Substring(0, 12) } else { '' }
Prints "mud $version ($commit" '--version'
Prints ' x86_64-pc-windows-msvc)' '--version'

Set-Location $work
Step 'mud new hello'
mud new hello; Check 'mud new'
Set-Location hello
Step 'mud build'
mud build; Check 'mud build'
Step 'mud run'
Prints 'Hello from hello!' 'run'

Step 'an existing CMake project, unchanged'
Copy-Item -Recurse "$repo\.github\release\packer" "$work\packer"
Set-Location "$work\packer"
Prints 'packer with' 'run' # or "without": the machine may have no zlib
BuildsNothing
$files = (Get-ChildItem -Force -Name | Sort-Object) -join ' '
if ($files -ne '.mud CMakeLists.txt main.cpp') { Fail "mud build left files in the project: $files" }
$machine = (& mud -q run) -join "`n"

Step 'one library moved with mud add zlib'
mud add zlib; Check 'mud add zlib'
Prints 'packer with zlib' 'run'
Prints 'mud store' 'status'
BuildsNothing
Step 'and moved back'
mud remove zlib; Check 'mud remove zlib'
Prints $machine 'run'
BuildsNothing

$main = @'
#include <fmt/core.h>

int main() { fmt::print("Hello from fmt {}!\n", FMT_VERSION); }
'@
Set-Location "$work\hello"
Step 'mud add fmt'
mud add fmt; Check 'mud add'
Set-Content -Path src\main.cpp -Value $main
Step 'mud run with fmt'
Prints 'Hello from fmt ' 'run'
BuildsNothing

Step 'two libraries in one mud add'
Set-Location $work
mud new two; Check 'mud new two'
Set-Location two
mud add fmt nlohmann-json; Check 'mud add fmt nlohmann-json'
Set-Content -Path src\main.cpp -Value @'
#include <fmt/core.h>
#include <nlohmann/json.hpp>

int main() { fmt::print("{}\n", nlohmann::json{{"libraries", 2}}.dump()); }
'@
Prints '{"libraries":2}' 'run'
BuildsNothing

Step 'a version that is not the newest'
Set-Location $work
mud new older; Check 'mud new older'
Set-Location older
mud add fmt@11.2.0; Check 'mud add fmt@11.2.0'
Set-Content -Path src\main.cpp -Value $main
Prints 'Hello from fmt 110200!' 'run'
BuildsNothing

Step 'a project and the libraries of the newest release'
$env:MUD_INSTALL_DIR = "$work\before"
$env:MUD_DOWNLOAD_URL = "https://$releases/download/$newest"
& $repo\install.ps1
Remove-Item env:MUD_INSTALL_DIR, env:MUD_DOWNLOAD_URL
$before = "$work\before\mud.exe"
$emptyHome = $env:MUD_HOME
New-Item -ItemType Directory -Path "$work\used" | Out-Null
Copy-Item -Recurse "$emptyHome\tools" "$work\used\tools"
$env:MUD_HOME = "$work\used"
Set-Location $work
& $before new upgraded; Check 'mud new of the newest release'
Set-Location upgraded
& $before add fmt; Check 'mud add of the newest release'
Set-Content -Path src\main.cpp -Value $main
& $before build; Check 'mud build of the newest release'
$lock = Get-Content -Raw mud.lock
$said = (& mud build 2>&1 | ForEach-Object { "$_" }) -join "`n"
Write-Host $said
Check 'the first build after the upgrade'
if ($said.Contains('Building fmt') -and -not $said.Contains('each is built once more')) {
  Fail 'the library is built again, and nothing says why'
}
if ((Get-Content -Raw mud.lock) -cne $lock) { Fail 'the upgrade changed mud.lock' }
Prints 'Hello from fmt ' 'run'
BuildsNothing
$env:MUD_HOME = $emptyHome

Step 'mud doctor'
mud doctor; Check 'mud doctor'
Step 'passed'
