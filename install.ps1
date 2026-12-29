<#
.SYNOPSIS
Installs `eider`, the Eider command, on Windows, into %USERPROFILE%\.eider\bin (docs/site/tooling/eider.md).
On Linux and macOS: install.sh.

.DESCRIPTION
  irm https://github.com/eider-lang/eider-lang/releases/latest/download/install.ps1 -OutFile install.ps1
  powershell -ExecutionPolicy Bypass -File install.ps1 -Toolchain

First it looks for what Eider needs: LLVM-MinGW, to build programs, and git, to fetch packages. What is missing it installs
with winget (-Deps), or offers to when a person is there to answer, or else says what to install.

Then it downloads eider-<version>-windows-x86_64.exe from the latest release of eider-lang/eider-lang (or -Version's) with
SHA256SUMS and SHA256SUMS.minisig, and checks before installing:
  1. SHA256SUMS.minisig is a minisign signature (legacy Ed: Ed25519 over the file) of SHA256SUMS by the release key below, its
     trusted comment is signed too, and names this release;
  2. the program's SHA-256 is the one SHA256SUMS lists.
Anything that doesn't match stops the script, and nothing is installed. The check is in this file and needs nothing else.

Windows PowerShell 5.1, which Windows has, is enough. No administrator is needed, except where winget asks for one.
A GitHub token is not needed; GH_TOKEN, GITHUB_TOKEN or `gh auth token` is used when there is one (GitHub allows 60 requests an
hour without). EIDER_HOME is where eider goes. For testing: EIDER_RELEASES (file:///<dir>, or github:<owner>/<repo>),
EIDER_GITHUB_API and EIDER_RELEASE_PUBKEY.

.PARAMETER Version
A release other than the latest.
.PARAMETER Toolchain
Then install the latest toolchain too, as the default: with it, everything is there.
.PARAMETER ToolchainVersion
Then install this toolchain: MAJOR.MINOR.PATCH, or MAJOR.MINOR for its newest patch.
.PARAMETER ModifyPath
Add eider to your user PATH; without it the script only prints how.
.PARAMETER Deps
Install what is missing without asking.
#>
[CmdletBinding()]
param(
  [string]$Version = 'latest',
  [switch]$Toolchain,
  [string]$ToolchainVersion = '',
  [switch]$ModifyPath,
  [switch]$Deps
)

# The release key (minisign public key; scripts/release-key.sh writes this line).
$EiderPubkey = 'RWRU4Lz87RI6U3ezc4ZsUqzalMDhVAQTTCRVYOZngxw1s7sv4LFrSTG4'

# Ed25519 (RFC 8032, 5.1.7): whether $Sig is $Key's signature of $Msg. Everything here is public, so its timing may show.
function Test-Ed25519([byte[]]$Key, [byte[]]$Msg, [byte[]]$Sig) {
  if ($Key.Length -ne 32 -or $Sig.Length -ne 64) { return $false }
  $one = [bigint]1
  $p = [bigint]::Pow(2, 255) - 19
  $l = [bigint]::Pow(2, 252) + [bigint]::Parse('27742317777372353535851937790883648493')
  $d = [bigint]::Parse('37095705934669439343138083508754565189542113879843219016388785533085940283555')
  function Num([byte[]]$b) { [bigint]::new([byte[]]($b + [byte]0)) } # little-endian, never negative
  function Mod($a) { $r = [bigint]::Remainder($a, $p); if ($r.Sign -lt 0) { $r + $p } else { $r } }
  function Add($a, $b) {
    $m = Mod (($a[1] - $a[0]) * ($b[1] - $b[0])); $n = Mod (($a[1] + $a[0]) * ($b[1] + $b[0]))
    $c = Mod ((Mod ($a[3] * $b[3])) * 2 * $d); $z = Mod ($a[2] * $b[2] * 2)
    $e = $n - $m; $f = $z - $c; $g = $z + $c; $h = $n + $m
    , @((Mod ($e * $f)), (Mod ($g * $h)), (Mod ($f * $g)), (Mod ($e * $h)))
  }
  $s = Num $Sig[32..63]
  if ($s -ge $l) { return $false }
  # the key's point: its y, and the x that belongs to it
  $y = Num $Key; $odd = $y -ge [bigint]::Pow(2, 255); if ($odd) { $y = $y - [bigint]::Pow(2, 255) }
  if ($y -ge $p) { return $false }
  $u = Mod ($y * $y - 1); $v = Mod ($d * $y * $y + 1)
  $xx = Mod ($u * [bigint]::ModPow($v, $p - 2, $p))
  $x = [bigint]::ModPow($xx, [bigint]::Divide($p + 3, 8), $p)
  if ((Mod ($x * $x)) -ne $xx) { $x = Mod ($x * [bigint]::ModPow(2, [bigint]::Divide($p - 1, 4), $p)) }
  if ((Mod ($x * $x)) -ne $xx -or ($x.IsZero -and $odd)) { return $false }
  if ((-not $x.IsEven) -ne $odd) { $x = $p - $x }
  $minusA = @(($p - $x), $y, $one, (Mod (($p - $x) * $y)))
  $bx = [bigint]::Parse('15112221349535400772501151409588531511454012693041857206046113283949847762202')
  $by = [bigint]::Parse('46316835694926478169428394003475163141307993866256225615783033603165251855960')
  $base = @($bx, $by, $one, (Mod ($bx * $by)))
  $sha = [Security.Cryptography.SHA512]::Create()
  $k = [bigint]::Remainder((Num $sha.ComputeHash([byte[]]($Sig[0..31] + $Key + $Msg))), $l)
  # s*B - k*A, both products at once, has to be the point R of the signature
  $both = Add $base $minusA
  $q = @([bigint]0, $one, $one, [bigint]0)
  $sb = [byte[]]($s.ToByteArray() + (, [byte]0 * 32)); $kb = [byte[]]($k.ToByteArray() + (, [byte]0 * 32))
  for ($i = 252; $i -ge 0; $i--) {
    $q = Add $q $q
    $byte = [math]::Floor($i / 8); $bit = 1 -shl ($i % 8)
    $inS = ($sb[$byte] -band $bit) -ne 0; $inK = ($kb[$byte] -band $bit) -ne 0
    if ($inS -and $inK) { $q = Add $q $both } elseif ($inS) { $q = Add $q $base } elseif ($inK) { $q = Add $q $minusA }
  }
  $zi = [bigint]::ModPow($q[2], $p - 2, $p)
  $rx = Mod ($q[0] * $zi); $r = Mod ($q[1] * $zi)
  if (-not $rx.IsEven) { $r = $r + [bigint]::Pow(2, 255) }
  $r -eq (Num $Sig[0..31])
}

function Install-Eider {
  $ErrorActionPreference = 'Stop'
  function Say($t) { Write-Host "install.ps1: $t" }
  function Refuse($t) { throw "install.ps1: refusing: $t" }
  if ($env:OS -ne 'Windows_NT') { throw 'install.ps1: this script is for Windows; on Linux and macOS use install.sh' }
  $arch = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
  if ($arch -ne 'AMD64') { throw "install.ps1: there are no Eider releases for Windows on $arch yet (only x86-64)" }
  $target = 'windows-x86_64'
  $eiderHome = if ($env:EIDER_HOME) { $env:EIDER_HOME } else { Join-Path $env:USERPROFILE '.eider' }
  $bin = Join-Path $eiderHome 'bin'
  $releases = if ($env:EIDER_RELEASES) { $env:EIDER_RELEASES } else { 'github:eider-lang/eider-lang' }
  $api = if ($env:EIDER_GITHUB_API) { $env:EIDER_GITHUB_API } else { 'https://api.github.com' }
  $Version = $Version -replace '^v', ''
  $ToolchainVersion = $ToolchainVersion -replace '^v', ''

  # ---- what Eider needs
  # eider uses the curl and the tar of Windows itself (since Windows 10 1803)
  $curl = Join-Path $env:SystemRoot 'System32\curl.exe'
  foreach ($f in 'curl.exe', 'tar.exe') {
    if (-not (Test-Path (Join-Path $env:SystemRoot "System32\$f"))) { throw "install.ps1: needs Windows 10 version 1803 or newer (it has no System32\$f)" }
  }
  function Find-Missing {
    $cc = if ($env:EIDER_LLVM_CC) { $env:EIDER_LLVM_CC } else { 'clang' }
    $why = ''
    if (-not (Get-Command $cc -CommandType Application -ErrorAction SilentlyContinue)) { $why = "$cc was not found" }
    else {
      $said = (& $cc --version) -join "`n"
      if ($said -notmatch 'version (\d+)' -or [int]$Matches[1] -lt 17) { $why = "$cc is older than LLVM 17" }
      elseif ($said -notmatch 'Target: \S*(mingw|windows-gnu)') { $why = "$cc is one for Visual Studio, not LLVM-MinGW" }
    }
    if ($why) { [pscustomobject]@{ Id = 'MartinStorsjo.LLVM-MinGW.UCRT'; What = 'LLVM-MinGW'; For = "to build programs ($why)"; Url = 'https://github.com/mstorsjo/llvm-mingw/releases (the ucrt-x86_64 zip; put its bin directory first on PATH)' } }
    if (-not (Get-Command git -CommandType Application -ErrorAction SilentlyContinue)) {
      [pscustomobject]@{ Id = 'Git.Git'; What = 'Git'; For = 'to fetch packages'; Url = 'https://git-scm.com/downloads/win' }
    }
  }
  # programs installed a moment ago are on the PATH of new windows only: take those directories into this one
  function Update-SessionPath {
    $have = $env:Path -split ';'
    foreach ($scope in 'Machine', 'User') {
      foreach ($d in ([Environment]::GetEnvironmentVariable('Path', $scope) -split ';')) {
        if ($d -and $have -notcontains $d) { $env:Path += ";$d"; $have += $d }
      }
    }
  }
  Update-SessionPath
  $missing = @(Find-Missing)
  if ($missing.Count) {
    Say 'Eider needs programs that are not here:'
    foreach ($m in $missing) { Write-Host "  $($m.What), $($m.For)" }
    $winget = Get-Command winget -CommandType Application -ErrorAction SilentlyContinue
    $go = [bool]$Deps
    if ($winget -and -not $go -and [Environment]::UserInteractive -and -not [Console]::IsInputRedirected -and -not $env:CI -and
        -not ([Environment]::GetCommandLineArgs() -match '^-noni')) {
      $go = (Read-Host "Install $(($missing | ForEach-Object What) -join ' and ') now, with winget? [y/N]") -match '^\s*y'
    }
    if ($go -and -not $winget) { Say 'this Windows has no winget (it is part of "App Installer" in the Microsoft Store), so install them yourself' }
    if ($go -and $winget) {
      foreach ($m in $missing) {
        Say "winget install $($m.Id)"
        & winget install --id $m.Id --exact --source winget --accept-source-agreements --accept-package-agreements --disable-interactivity |
          Where-Object { $_ -match '^\s*(Found|Downloading|Successfully|An? |No |The )|fail|error|0x8' } | ForEach-Object { Write-Host "  $($_.Trim())" }
        if ($LASTEXITCODE -ne 0) { Say "winget could not install $($m.What) (exit $LASTEXITCODE)" }
      }
      Update-SessionPath
      $missing = @(Find-Missing)
    }
  }

  $work = Join-Path ([IO.Path]::GetTempPath()) ('eider-' + [guid]::NewGuid().ToString('n'))
  [void](New-Item -ItemType Directory $work)
  try {
    # ---- the release's files: Get-Asset <name> <file>
    if ($releases -match '^github:(.+)$') {
      $repo = $Matches[1]
      $token = if ($env:GH_TOKEN) { $env:GH_TOKEN } else { $env:GITHUB_TOKEN }
      if (-not $token -and (Get-Command gh -CommandType Application -ErrorAction SilentlyContinue)) {
        $ErrorActionPreference = 'Continue'; $token = & gh auth token 2>$null; $ErrorActionPreference = 'Stop'
      }
      # the token goes to curl in a file of the user's own temporary directory, not on its command line
      $head = "X-GitHub-Api-Version: 2022-11-28`nUser-Agent: eider-install.ps1`n"
      if ($token) { $head += "Authorization: Bearer $token`n" }
      [IO.File]::WriteAllText("$work\headers", $head)
      # https only, unless EIDER_GITHUB_API itself is http (a local test server)
      $proto = if ($api -like 'http:*') { @() } else { @('--proto', '=https') }
      function Get-Url($url, $accept, $file, $what) {
        $code = & $curl -sS -L @proto --retry 2 -H "@$work\headers" -H "Accept: $accept" -o $file -w '%{http_code}' $url
        if ($LASTEXITCODE -ne 0) { throw "install.ps1: curl failed for $what (exit $LASTEXITCODE)" }
        switch ($code) {
          '200' { return }
          '401' { throw 'install.ps1: GitHub rejected the token (401): check GH_TOKEN, GITHUB_TOKEN or `gh auth status`' }
          { $_ -in '403', '429' } { throw "install.ps1: GitHub answered $code for ${what}: the limit of 60 requests an hour without a token was reached (set GH_TOKEN, or log in with ``gh auth login``), or the token may not read $repo" }
          '404' { throw "install.ps1: there is no $what in $repo (404)" }
          default { throw "install.ps1: GitHub answered $code for $what" }
        }
      }
      $where = if ($Version -eq 'latest') { 'latest' } else { "tags/v$Version" }
      Get-Url "$api/repos/$repo/releases/$where" 'application/vnd.github+json' "$work\release.json" "release $Version"
      $release = [IO.File]::ReadAllText("$work\release.json") | ConvertFrom-Json
      $tag = $release.tag_name
      function Get-Asset($name, $file) {
        $a = @($release.assets | Where-Object { $_.name -ceq $name })
        if ($a.Count -ne 1) { throw "install.ps1: release $tag has no $name" }
        Get-Url $a[0].url 'application/octet-stream' $file $name
      }
    }
    elseif ($releases -match '^(?:file:///?)?([A-Za-z]:[/\\].*)$') {
      $dir = $Matches[1]
      if ($Version -eq 'latest') {
        $tag = Get-ChildItem -Directory $dir | Where-Object Name -Match '^v\d+\.\d+\.\d+$' | Sort-Object { [version]$_.Name.Substring(1) } | Select-Object -Last 1 -ExpandProperty Name
      } else { $tag = "v$Version" }
      if (-not $tag -or -not (Test-Path "$dir\$tag")) { throw "install.ps1: no release $Version in $dir" }
      function Get-Asset($name, $file) {
        if (-not (Test-Path "$dir\$tag\$name")) { throw "install.ps1: release $tag has no $name" }
        Copy-Item "$dir\$tag\$name" $file
      }
    }
    else { throw 'install.ps1: EIDER_RELEASES: github:<owner>/<repo> or file:///<dir>' }
    $v = $tag -replace '^v', ''
    if ($v -notmatch '^\d+\.\d+\.\d+$') { throw "install.ps1: the release is called $tag, which is no version" }
    $name = "eider-$v-$target.exe"
    Say "eider $v for $target from $releases"
    Get-Asset 'SHA256SUMS' "$work\SHA256SUMS"
    Get-Asset 'SHA256SUMS.minisig' "$work\SHA256SUMS.minisig"

    # ---- 1. the signature
    $pub = $EiderPubkey
    if ($env:EIDER_RELEASE_PUBKEY) {
      $pub = $env:EIDER_RELEASE_PUBKEY
      if (Test-Path -LiteralPath $pub) { $pub = [IO.File]::ReadAllLines((Resolve-Path -LiteralPath $pub).ProviderPath)[1] }
    }
    $lines = [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes("$work\SHA256SUMS.minisig")) -split "`n"
    if ($lines.Count -ne 5 -or $lines[4] -ne '') { Refuse "SHA256SUMS.minisig is not minisign's four lines" }
    try { $key = [Convert]::FromBase64String($pub.Trim()); $sig = [Convert]::FromBase64String($lines[1]); $global = [Convert]::FromBase64String($lines[3]) }
    catch { Refuse 'the key or the signature is not base64' }
    if ($key.Length -ne 42 -or $sig.Length -ne 74 -or $global.Length -ne 64) { Refuse 'the key or the signature does not have the length of a minisign one' }
    if ($sig[0] -ne 0x45 -or $sig[1] -ne 0x64) { Refuse "the signature's algorithm is not the legacy Ed (Ed25519 over the file)" }
    if (($key[2..9] -join ' ') -ne ($sig[2..9] -join ' ')) { Refuse 'SHA256SUMS was signed by another key than the release key' }
    if (-not $lines[2].StartsWith('trusted comment: ', [StringComparison]::Ordinal)) { Refuse "the signature's third line is not a trusted comment" }
    $trusted = $lines[2].Substring(17)
    $sums = [IO.File]::ReadAllBytes("$work\SHA256SUMS")
    if (-not (Test-Ed25519 $key[10..41] $sums $sig[10..73])) { Refuse 'SHA256SUMS.minisig does not verify (SHA256SUMS was changed, or not signed by the release key)' }
    if (-not (Test-Ed25519 $key[10..41] ($sig[10..73] + [Text.Encoding]::UTF8.GetBytes($trusted)) $global)) { Refuse "the trusted comment's signature does not verify" }
    if (($trusted -split "`t") -cnotcontains "release:eider $v") { Refuse "the signed SHA256SUMS is not for eider $v (trusted comment: $trusted)" }

    # ---- 2. the checksum
    $want = @([Text.Encoding]::ASCII.GetString($sums) -split "`r?`n" | Where-Object { $_ -cmatch '^([0-9a-f]{64}) [ *](.+)$' -and $Matches[2] -ceq $name } | ForEach-Object { $_.Substring(0, 64) })
    if ($want.Count -ne 1) { throw "install.ps1: SHA256SUMS does not list $name" }
    Get-Asset $name "$work\eider.exe"
    $file = [IO.File]::OpenRead("$work\eider.exe")
    try { $got = -join ([Security.Cryptography.SHA256]::Create().ComputeHash($file) | ForEach-Object { $_.ToString('x2') }) } finally { $file.Dispose() }
    if ($got -cne $want[0]) { Refuse "${name}: its SHA-256 is $got, but the signed SHA256SUMS says $($want[0])" }

    # ---- install
    [void](New-Item -ItemType Directory -Force $bin)
    $exe = Join-Path $bin 'eider.exe'
    Copy-Item "$work\eider.exe" "$exe.new" -Force
    if (Test-Path $exe) {
      # a program that runs can be renamed on Windows, not replaced
      Remove-Item "$exe.old" -Force -ErrorAction SilentlyContinue
      Move-Item $exe "$exe.old" -Force
    }
    Move-Item "$exe.new" $exe
    Remove-Item "$exe.old" -Force -ErrorAction SilentlyContinue
  }
  finally { Remove-Item -Recurse -Force $work }
  $is = & $exe --version
  if ($LASTEXITCODE -ne 0) { throw "install.ps1: $exe does not run (exit $LASTEXITCODE)" }
  Say "installed $exe ($is; signature checked with install.ps1, and its SHA-256)"

  if (($env:Path -split ';') -notcontains $bin) { $env:Path = "$bin;$env:Path" }
  if ($ModifyPath) {
    # as it is written there: other entries may hold %VARIABLES%, which stay
    $reg = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment', $true)
    $old = [string]$reg.GetValue('Path', '', 'DoNotExpandEnvironmentNames')
    if (($old -split ';') -notcontains $bin) {
      $reg.SetValue('Path', ((@($bin) + @($old -split ';' | Where-Object { $_ })) -join ';'), 'ExpandString')
      # setting a variable this way tells the other programs that the environment changed
      [Environment]::SetEnvironmentVariable('EIDER_INSTALL_PATH_CHANGED', '1', 'User')
      [Environment]::SetEnvironmentVariable('EIDER_INSTALL_PATH_CHANGED', $null, 'User')
      Say "added $bin to your user PATH: new windows have it"
    }
    $reg.Close()
  }
  elseif (([Environment]::GetEnvironmentVariable('Path', 'User') -split ';') -notcontains $bin) {
    Say 'add eider to your PATH (install.ps1 -ModifyPath does it for you). For this window:'
    Write-Host "  `$env:Path = `"$bin;`$env:Path`""
  }

  if ($Toolchain -or $ToolchainVersion) {
    $a = @('toolchain', 'install') + @($ToolchainVersion | Where-Object { $_ })
    $env:EIDER_HOME, $before = $eiderHome, $env:EIDER_HOME
    try { & $exe @a | Out-Host } finally { $env:EIDER_HOME = $before }
    if ($LASTEXITCODE -ne 0) { throw "install.ps1: eider toolchain install failed (exit $LASTEXITCODE)" }
    Say 'start a project with: eider new hello --template cli   (cli, lib, service or wasm)'
  }
  elseif (-not (Test-Path (Join-Path $eiderHome 'toolchains\*'))) { Say 'then install a toolchain: eider toolchain install' }

  if ($missing.Count) {
    Say 'still to install:'
    foreach ($m in $missing) {
      Write-Host "  $($m.What), $($m.For):"
      Write-Host "    winget install $($m.Id)"
      Write-Host "    or $($m.Url)"
    }
  }
}
try { Install-Eider }
catch {
  # as a file: the message and an exit code; as text in someone's own window: nothing that would close it
  if (-not $PSCommandPath) { throw }
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 1
}
