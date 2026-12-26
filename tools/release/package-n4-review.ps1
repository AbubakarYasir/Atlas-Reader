[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$ImplementationSha = '',
    [string]$CheckoutSha = '',
    [string]$PackageName = 'atlas-reader-review-windows-x64',
    [string]$QpdfBin = '',
    [string]$QpdfCompliance = '',
    [string]$Version = '2.0.0-beta.4',
    [string]$Checkpoint = 'N6',
    [string]$Purpose = 'Owner review build'
)

$ErrorActionPreference = 'Stop'
$writes = $Checkpoint -ne 'N4' # from N5 on Atlas saves into PDFs
if ($writes -and (-not $QpdfBin -or -not $QpdfCompliance)) { throw "$Checkpoint requires the qpdf runtime and notices." }
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$sourceExe = (Resolve-Path -LiteralPath $Executable).Path
if ((Get-Item -LiteralPath $sourceExe).VersionInfo.ProductVersion -ne $Version) { throw 'Package version must match the built executable.' }
$qtPath = (Resolve-Path -LiteralPath $QtRoot).Path
$output = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw 'Use a new output directory; existing review builds are preserved.' }
if (-not $ImplementationSha) { $ImplementationSha = (git -C $repo rev-parse HEAD).Trim() }
if (-not $CheckoutSha) { $CheckoutSha = $ImplementationSha }
if ($ImplementationSha -notmatch '^[a-f0-9]{40}$' -or $CheckoutSha -notmatch '^[a-f0-9]{40}$') {
    throw 'Full implementation and checkout commit IDs are required.'
}

$stage = Join-Path $output $PackageName
$docs = Join-Path $stage 'docs'
$samples = Join-Path $stage 'samples'
$notices = Join-Path $stage 'notices'
New-Item -ItemType Directory -Path $docs,$samples,$notices -Force | Out-Null
Copy-Item -LiteralPath $sourceExe -Destination (Join-Path $stage 'atlas_reader.exe')
Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $stage 'LICENSE.txt')
# Startup measurement the owner can run on a copy of their own profile (review guide, check 10).
Copy-Item -LiteralPath (Join-Path $repo 'tools/perf/measure-startup.ps1') -Destination (Join-Path $stage 'measure-startup.ps1')
$buildDirectory = Split-Path (Split-Path $sourceExe)
$sqliteNotice = Join-Path $buildDirectory 'vcpkg_installed/x64-windows-static-md/share/sqlite3/copyright'
if (-not (Test-Path -LiteralPath $sqliteNotice)) { throw 'Pinned SQLite notice is missing from this build.' }
Copy-Item -LiteralPath $sqliteNotice -Destination (Join-Path $notices 'sqlite3-copyright.txt')
# Bundled interface assets (compiled into the executable): fonts (OFL-1.1) and icons (MIT).
Copy-Item -LiteralPath (Join-Path $repo 'assets/fonts/OFL.txt') -Destination (Join-Path $notices 'fonts-OFL.txt')
Copy-Item -LiteralPath (Join-Path $repo 'assets/fonts/README.md') -Destination (Join-Path $notices 'fonts-README.md')
Copy-Item -LiteralPath (Join-Path $repo 'assets/icons/LICENSE.txt') -Destination (Join-Path $notices 'fluentui-system-icons-LICENSE.txt')
$reviewGuide = "${Checkpoint}_REVIEW.md"
$ledger = @{ N4 = 'N4_READER_FOUNDATION_EVIDENCE.md'; N5 = 'N1_N5_CLOSURE.md'; N6 = 'N6_INK_ANNOTATIONS_EVIDENCE.md' }[$Checkpoint]
if (-not $ledger) { throw "No evidence page is named for $Checkpoint." }
foreach ($doc in @($reviewGuide, 'DEPENDENCIES.md')) {
    Copy-Item -LiteralPath (Join-Path $repo "docs/$doc") -Destination $docs
}
New-Item -ItemType Directory -Force (Join-Path $docs 'baselines') | Out-Null
Copy-Item -LiteralPath (Join-Path $repo "docs/baselines/$ledger") -Destination (Join-Path $docs 'baselines')
$start = if ($Purpose -like 'Accepted beta*') { @"
# Atlas Reader $Version

Unpack the whole folder and run **atlas_reader.exe**. It needs no setup.
The guide for readers: https://github.com/AbubakarYasir/Atlas-Reader/blob/main/docs/GETTING_STARTED.md
It is a beta, so keep a copy of PDFs that matter to you.

What was tested, and what not: docs/baselines/$ledger and docs/$reviewGuide.
The build identity is in BUILD-INFO.json; file hashes are in SHA256SUMS.txt.
"@ } else { @"
# Atlas Reader: $Checkpoint review

Version: $Version. This is an inspection build, not a newly accepted release.

Run **atlas_reader.exe**. Use copies of your books for testing.
Read the [plain-language review guide](docs/$reviewGuide) before testing saves.
The build identity is in BUILD-INFO.json; file hashes are in SHA256SUMS.txt.
The samples are synthetic, redistributable fixtures; their provenance is in samples/PROVENANCE.md.
What remains for your review is listed in the guide and in docs/baselines/$ledger.
"@ }
$start | Set-Content -LiteralPath (Join-Path $stage 'START-HERE.md') -Encoding utf8
foreach ($fixture in @('A001_simple_text.pdf','A002_geometry_labels.pdf','A003_outlines_links.pdf','A006_unicode_semantics.pdf','A008_password_rc4_40.pdf','A015_encrypted_outline_rc4_40.pdf','A010_certification_structure.pdf','A012_xyz_destinations.pdf','A016_malformed_outline.pdf','A017_signed_approval.pdf','A018_self_signed.pdf','A020_annotations.pdf')) {
    Copy-Item -LiteralPath (Join-Path $repo "tests/fixtures/pdf/generated/$fixture") -Destination $samples
}
Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/pdf/README.md') -Destination (Join-Path $samples 'PROVENANCE.md')
Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/pdf/manifest.json') -Destination $samples
if ($writes) {
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/bookmarks/valid-1.0.atlas-bookmarks.json') -Destination $samples
}

& (Join-Path $qtPath 'bin/windeployqt.exe') --release --no-translations --compiler-runtime --qmldir (Join-Path $repo 'qml') (Join-Path $stage 'atlas_reader.exe')
if ($LASTEXITCODE -ne 0) { throw 'Qt deployment failed.' }
# windeployqt may create qt.conf; restore the accepted font-backend setting last.
Copy-Item -LiteralPath (Join-Path $repo 'qt.conf') -Destination (Join-Path $stage 'qt.conf') -Force
foreach ($dll in @('Qt6Core.dll','Qt6Gui.dll','Qt6Quick.dll','Qt6Pdf.dll','Qt6Svg.dll','platforms/qwindows.dll','imageformats/qsvg.dll')) {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $dll))) { throw "Missing packaged runtime: $dll" }
}
if (Test-Path -LiteralPath (Join-Path $stage 'pdfium.dll')) { throw 'Standalone PDFium is qualification-only.' }
# Visual C++ runtime beside the executable (Microsoft's app-local deployment), so
# Atlas starts on a PC that never installed the redistributable (ADR-0011).
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$crt = $null
if (Test-Path -LiteralPath $vswhere) {
    $vsRoot = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
    if ($vsRoot) {
        # The wildcard must reach the CRT folder itself: Get-ChildItem returns the items a
        # wildcard path matches, not their children, so a -Filter on '...\x64' finds nothing.
        $crt = Get-ChildItem -Path (Join-Path $vsRoot 'VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT') -Directory -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
    }
}
if (-not $crt) { throw 'Visual C++ runtime (VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT) not found; it must ship with Atlas.' }
Get-ChildItem -LiteralPath $crt.FullName -Filter '*.dll' | Copy-Item -Destination $stage
foreach ($dll in @('vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll')) {
    if (-not (Test-Path -LiteralPath (Join-Path $stage $dll))) { throw "Missing Visual C++ runtime: $dll" }
}

# First-party qpdf 12.4.1 CLI (structure and security checks, N5), in its own folder.
if ($QpdfBin) {
    $qpdfStage = Join-Path $stage 'qpdf'
    New-Item -ItemType Directory -Force -Path $qpdfStage | Out-Null
    foreach ($name in @('qpdf.exe', 'qpdf30.dll', 'concrt140.dll', 'msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll',
                        'msvcp140_atomic_wait.dll', 'msvcp140_codecvt_ids.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')) {
        $source = Join-Path $QpdfBin $name
        if (-not (Test-Path -LiteralPath $source)) { throw "qpdf runtime file missing: $source" }
        Copy-Item -LiteralPath $source -Destination $qpdfStage
    }
    Copy-Item -LiteralPath (Join-Path $QpdfCompliance 'LICENSE.txt') -Destination (Join-Path $notices 'qpdf-LICENSE.txt')
    Copy-Item -LiteralPath (Join-Path $QpdfCompliance 'NOTICE.md') -Destination (Join-Path $notices 'qpdf-NOTICE.md')
}

# Preserve the same pinned Qt source-license route used by the accepted N2 lane.
$licenseSources = @(
    @{ Module = 'qtbase'; Commit = '7ddbc87d8e14ce51d2957ea72d0a6077593d5ff4' },
    @{ Module = 'qtsvg'; Commit = '77765f981c067cec8f250e13688e5be75ee94a1b' },
    @{ Module = 'qtwebengine'; Commit = '9d3164c951523dfe151cc3799b6a8945de666171' }
)
# The servers of these files are sometimes too busy; one refusal must not stop a build of an hour.
$retry = @{ MaximumRetryCount = 8; RetryIntervalSec = 20 }
$licenseManifest = @()
foreach ($source in $licenseSources) {
    $destination = Join-Path $notices $source.Module
    New-Item -ItemType Directory -Path $destination | Out-Null
    $url = "https://api.github.com/repos/qt/$($source.Module)/contents/LICENSES?ref=$($source.Commit)"
    $files = Invoke-RestMethod @retry -Uri $url
    foreach ($file in $files) {
        if ($file.type -ne 'file') { continue }
        $target = Join-Path $destination $file.name
        $downloadUrl = "https://raw.githubusercontent.com/qt/$($source.Module)/$($source.Commit)/LICENSES/$($file.name)"
        Invoke-WebRequest @retry -Uri $downloadUrl -OutFile $target
        $licenseManifest += [ordered]@{ file = "$($source.Module)/$($file.name)"; source = $downloadUrl; sha256 = (Get-FileHash $target -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
}
$pdfNotices = Join-Path $notices 'qtpdf-attributions'
New-Item -ItemType Directory -Path $pdfNotices | Out-Null
$index = Join-Path $pdfNotices 'qtpdf-licensing.html'
Invoke-WebRequest @retry -Uri 'https://doc.qt.io/qt-6.10/qtpdf-licensing.html' -OutFile $index
$pages = @([regex]::Matches((Get-Content -LiteralPath $index -Raw), 'href="([^"]*qtpdf-3rdparty-[^"]+\.html)"') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
if ($pages.Count -ne 10) { throw 'Qt PDF attribution list changed; review before packaging.' }
foreach ($page in $pages) { Invoke-WebRequest @retry -Uri "https://doc.qt.io/qt-6.10/$page" -OutFile (Join-Path $pdfNotices $page) }
$licenseManifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $notices 'source-manifest.json') -Encoding utf8
Copy-Item -LiteralPath (Join-Path $qtPath 'sbom') -Destination (Join-Path $notices 'qt-sbom') -Recurse

$buildInfo = [ordered]@{
    schemaVersion = 1; checkpoint = $Checkpoint; purpose = $Purpose; publisher = 'DerekSol (https://dereksol.com)'
    version = $Version; implementationSha = $ImplementationSha; checkoutSha = $CheckoutSha
    configuration = 'Release'; qt = '6.10.3'; sqlite = '3.53.4#1'
    sourceExeSha256 = (Get-FileHash -LiteralPath $sourceExe -Algorithm SHA256).Hash.ToLowerInvariant()
    builtUtc = [DateTime]::UtcNow.ToString('o'); pageRendering = $true; pdfWrites = $writes
}
$buildInfo | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $stage 'BUILD-INFO.json') -Encoding utf8

$smokeProfile = Join-Path $output 'smoke-profile'
$smokeArgs = '--profile-directory "{0}" --quit-after-ms 1800' -f $smokeProfile
$smokeLog = Join-Path $output 'smoke-stderr.log'
$savedEnvironment = @{}
foreach ($name in @('PATH','QT_PLUGIN_PATH','QML_IMPORT_PATH','QML2_IMPORT_PATH','ATLAS_QPDF','QT_FORCE_STDERR_LOGGING')) {
    $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $env:QT_FORCE_STDERR_LOGGING = "1"
    foreach ($name in @('QT_PLUGIN_PATH','QML_IMPORT_PATH','QML2_IMPORT_PATH','ATLAS_QPDF')) {
        [Environment]::SetEnvironmentVariable($name, $null, 'Process')
    }
    $smoke = Start-Process -FilePath (Join-Path $stage 'atlas_reader.exe') -ArgumentList $smokeArgs -PassThru -WindowStyle Hidden -RedirectStandardError $smokeLog
    if (-not $smoke.WaitForExit(30000)) { $smoke.Kill(); throw 'Packaged startup timed out.' }
    if ($smoke.ExitCode -ne 0) { throw "Packaged startup failed: $($smoke.ExitCode)" }
} finally {
    foreach ($name in $savedEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process')
    }
}
if ((Get-Content -LiteralPath $smokeLog -Raw) -match 'ReferenceError|TypeError|failed to load component|is not installed') {
    throw 'Packaged startup reported a QML/runtime error; inspect smoke-stderr.log.'
}

Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName | ForEach-Object {
    $relative = [IO.Path]::GetRelativePath($stage, $_.FullName).Replace('\','/')
    "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant())  $relative"
} | Set-Content -LiteralPath (Join-Path $stage 'SHA256SUMS.txt') -Encoding utf8
$archive = Join-Path $output "$PackageName.zip"
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $archive -CompressionLevel Optimal
$hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $PackageName.zip" | Set-Content -LiteralPath "$archive.sha256" -Encoding utf8
Write-Host "Review package: $archive"
Write-Host "SHA-256: $hash"
