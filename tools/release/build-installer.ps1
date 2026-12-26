<#
.SYNOPSIS
  Builds the Atlas Reader Windows installer from a staged release folder (ADR-0011).

.DESCRIPTION
  Run only for stage releases and review builds that ask for it, never per step.
  -StageDirectory is the folder package-n4-review.ps1 staged (it holds
  atlas_reader.exe). Writes atlas-reader-<version>-setup-x64.exe and its
  .sha256 into -OutputDirectory. Installs Inno Setup 6 with Chocolatey when
  ISCC.exe is not present (CI runners).
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$StageDirectory,
    [string]$Version = '',
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$stage = (Resolve-Path -LiteralPath $StageDirectory).Path
$exe = Join-Path $stage 'atlas_reader.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "No atlas_reader.exe in $stage" }
$exeVersion = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion
if (-not $Version) { $Version = $exeVersion }
if ($exeVersion -ne $Version) { throw 'Installer version must match the built executable.' }
# Windows file versions are four numbers. The fourth is the prerelease number
# times 100 plus its update: 2.0.0-beta.3 -> 2.0.0.300, 2.0.0-beta.3.1 ->
# 2.0.0.301, 2.0.0-beta.4 -> 2.0.0.400, 2.0.0 -> 2.0.0.0. (The first beta.3
# installer was 2.0.0.3, which every later one outranks.)
if ($Version -notmatch '^(\d+)\.(\d+)\.(\d+)(-[0-9A-Za-z.-]+)?$') { throw "Version $Version is not SemVer" }
$core = '{0}.{1}.{2}' -f $Matches[1], $Matches[2], $Matches[3]
$last = '0'
if ($Matches[4] -and $Matches[4] -match '^-[A-Za-z-]+\.(\d+)(?:\.(\d+))?$') {
    $update = if ($Matches[2]) { [int]$Matches[2] } else { 0 }
    $last = [string]([int]$Matches[1] * 100 + $update)
} elseif ($Matches[4] -match '^-beta\.(\d+)(?:\.\d+)?-n\d+-review\.(\d+)$') {
    $last = [string]([int]$Matches[1] * 100 + 50 + [int]$Matches[2]) # after every update of that beta, before the next beta
}
$numeric = "$core.$last"

$iscc = @(
    (Get-Command ISCC.exe -ErrorAction SilentlyContinue | ForEach-Object Source),
    (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
    (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
    (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
) | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
if (-not $iscc) {
    if (-not (Get-Command choco -ErrorAction SilentlyContinue)) { throw 'Inno Setup 6 (ISCC.exe) is not installed.' }
    choco install innosetup --no-progress -y | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Installing Inno Setup failed.' }
    $iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'
}

$output = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $output | Out-Null
& $iscc /Qp "/DAppVersion=$Version" "/DAppNumericVersion=$numeric" "/DStageDir=$stage" "/DOutputDir=$output" (Join-Path $repo 'installer/atlas-reader.iss')
if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed ($LASTEXITCODE)." }

$name = "atlas-reader-$Version-setup-x64.exe"
$setup = Join-Path $output $name
if (-not (Test-Path -LiteralPath $setup)) { throw "Setup was not written: $setup" }
$hash = (Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $name" | Set-Content -LiteralPath "$setup.sha256" -Encoding ascii
Write-Host "Installer: $setup ($((Get-Item $setup).Length) bytes)"
Write-Host "SHA-256: $hash"
