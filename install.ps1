# Installs mud on Windows (x86-64) from a GitHub release. Never needs an administrator.
#
#   irm https://raw.githubusercontent.com/flicksell/mudskipper/main/install.ps1 | iex
#
# MUD_INSTALL_DIR   the folder to install into (default: ~\.local\bin)
# MUD_DOWNLOAD_URL  the folder that holds the archives (default: the newest release); for one
#                   release: https://github.com/flicksell/mudskipper/releases/download/<tag>
#
# Everything happens in Install-Mud, called on the last line: a download cut short runs nothing.

function Install-Mud {
  $ErrorActionPreference = 'Stop'
  $ProgressPreference = 'SilentlyContinue'
  $dir = $env:MUD_INSTALL_DIR
  if (-not $dir) { $dir = Join-Path $env:USERPROFILE '.local\bin' }

  if ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64') {
    throw "mud-install: there is no mud build for $env:PROCESSOR_ARCHITECTURE Windows, only for x86-64"
  }
  $archive = 'mud-x86_64-pc-windows-msvc.zip'

  # Windows PowerShell 5.1 does not offer TLS 1.2, which GitHub requires, unless asked.
  [Net.ServicePointManager]::SecurityProtocol =
    [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

  $tmp = Join-Path ([IO.Path]::GetTempPath()) ('mud-install-' + [guid]::NewGuid())
  New-Item -ItemType Directory -Path $tmp | Out-Null
  try {
    $base = $env:MUD_DOWNLOAD_URL
    if (-not $base) {
      # Not GitHub's own releases/latest, which leaves pre-releases out.
      $newest = 'https://raw.githubusercontent.com/flicksell/mudskipper/main/.github/release/newest.txt'
      Invoke-WebRequest -UseBasicParsing -Uri $newest -OutFile "$tmp\newest.txt"
      $tag = "$(Get-Content -Raw "$tmp\newest.txt")".Trim()
      if ($tag -notmatch '^v[0-9]') { throw "mud-install: $newest names no release" }
      $base = "https://github.com/flicksell/mudskipper/releases/download/$tag"
    }

    Write-Host "mud-install: downloading $base/$archive"
    Invoke-WebRequest -UseBasicParsing -Uri "$base/$archive" -OutFile "$tmp\$archive"
    Invoke-WebRequest -UseBasicParsing -Uri "$base/$archive.sha256" -OutFile "$tmp\$archive.sha256"
    $expected = ((Get-Content -Raw "$tmp\$archive.sha256").Trim() -split '\s+')[0].ToLowerInvariant()
    $actual = (Get-FileHash -Algorithm SHA256 "$tmp\$archive").Hash.ToLowerInvariant()
    if ($expected -ne $actual) {
      throw "mud-install: the checksum of $archive does not match (expected $expected, got $actual)"
    }

    Expand-Archive -Path "$tmp\$archive" -DestinationPath "$tmp\unpacked"
    if (-not (Test-Path "$tmp\unpacked\mud.exe")) { throw "mud-install: $archive holds no mud.exe" }
    # One that does not run here never takes the place of one that does.
    $version = & "$tmp\unpacked\mud.exe" --version
    if ($LASTEXITCODE -ne 0) { throw "mud-install: the mud.exe in $archive does not run on this machine" }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $program = Join-Path $dir 'mud.exe'
    $before = ''
    if (Test-Path $program) { $before = ", in place of $(& $program --version)" }
    Move-Item -Force "$tmp\unpacked\mud.exe" $program
    Write-Host "mud-install: installed $version to $program$before"
  } finally {
    Remove-Item -Recurse -Force $tmp -ErrorAction SilentlyContinue
  }

  $userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
  if (-not (($userPath -split ';') -contains $dir)) {
    Write-Host "mud-install: $dir is not on your PATH. To add it, run this, then open a new terminal:"
    Write-Host ""
    Write-Host "    [Environment]::SetEnvironmentVariable('Path', `"$dir;`" + [Environment]::GetEnvironmentVariable('Path', 'User'), 'User')"
    Write-Host ""
  }

  # Where mud keeps libraries and tools.
  $mudHome = $env:MUD_HOME
  if (-not $mudHome) { $mudHome = Join-Path $env:LOCALAPPDATA 'mud' }
  Write-Host "mud-install: to uninstall mud and all it has built:"
  Write-Host ""
  Write-Host "    Remove-Item -Recurse -Force `"$mudHome`", `"$program`""
  Write-Host ""
}

Install-Mud
