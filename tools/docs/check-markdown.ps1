[CmdletBinding()]
param()

# Documentation governance for Atlas Reader.
# 1. Every relative Markdown link resolves.
# 2. Live status markers agree.
# 3. Closed evidence records keep their historical status.
# 4. docs/ROADMAP.md keeps Automated QA / Owner review / Stop gate for the stages to come.
# 5. Key cross-references exist.

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$sep = [IO.Path]::DirectorySeparatorChar
$ignoredSegments = @('artifacts', 'build', 'out', 'vendor', 'third_party') |
    ForEach-Object { $sep + ($_ -replace '/', $sep) + $sep }
$markdownFiles = Get-ChildItem -LiteralPath $repoRoot -Recurse -File -Filter '*.md' |
    Where-Object {
        $path = $_.FullName
        -not ($ignoredSegments | Where-Object { $path.Contains($_) })
    }

$errors = [System.Collections.Generic.List[string]]::new()

foreach ($file in $markdownFiles) {
    $text = Get-Content -LiteralPath $file.FullName -Raw
    foreach ($match in [regex]::Matches($text, '\[[^\]]*\]\(([^)]+)\)')) {
        $target = $match.Groups[1].Value.Trim()
        if ($target -match '^(https?://|mailto:|#|codex:)' -or $target -match '^<.*>$') {
            continue
        }

        $pathPart = ($target -split '#', 2)[0]
        if ([string]::IsNullOrWhiteSpace($pathPart)) {
            continue
        }

        $decoded = [uri]::UnescapeDataString($pathPart)
        $resolved = Join-Path $file.DirectoryName $decoded
        if (-not (Test-Path -LiteralPath $resolved)) {
            $relative = [IO.Path]::GetRelativePath($repoRoot, $file.FullName)
            $errors.Add("Broken Markdown link: $relative -> $target")
        }
    }
}

$liveStatusFiles = @(
    'README.md',
    'docs/PLAN.md',
    'docs/ROADMAP.md',
    'AGENTS.md',
    'CHANGELOG.md',
    'docs/README.md'
)

$expectedStatus = $null
foreach ($relativePath in $liveStatusFiles) {
    $path = Join-Path $repoRoot $relativePath
    if (-not (Test-Path -LiteralPath $path)) {
        $errors.Add("Missing live-status document: $relativePath")
        continue
    }

    $text = Get-Content -LiteralPath $path -Raw
    $match = [regex]::Match($text, '<!--\s*atlas-status:\s*([^>]+?)\s*-->')
    if (-not $match.Success) {
        $errors.Add("Missing atlas-status marker: $relativePath")
        continue
    }

    $status = $match.Groups[1].Value.Trim()
    if ($null -eq $expectedStatus) {
        $expectedStatus = $status
    }
    elseif ($status -ne $expectedStatus) {
        $errors.Add("Divergent atlas-status marker: $relativePath has '$status', expected '$expectedStatus'")
    }
}

# Closed evidence records keep their historical status when the active stage advances.
$acceptedHistoryFiles = @{
    'docs/baselines/N6_INK_ANNOTATIONS_EVIDENCE.md' = 'N6|accepted'
    'docs/N6_REVIEW.md' = 'N6|accepted'
}
foreach ($acceptedHistory in $acceptedHistoryFiles.GetEnumerator()) {
    $acceptedHistoryText = Get-Content -LiteralPath (Join-Path $repoRoot $acceptedHistory.Key) -Raw
    $acceptedHistoryMatch = [regex]::Match(
        $acceptedHistoryText,
        '<!--\s*atlas-status:\s*([^>]+?)\s*-->'
    )
    if (-not $acceptedHistoryMatch.Success -or $acceptedHistoryMatch.Groups[1].Value.Trim() -ne $acceptedHistory.Value) {
        $errors.Add("Closed evidence record must retain historical status $($acceptedHistory.Value): $($acceptedHistory.Key)")
    }
}

$checkpointText = Get-Content -LiteralPath (Join-Path $repoRoot 'docs/ROADMAP.md') -Raw
foreach ($number in 7..11) {
    $sectionMatch = [regex]::Match(
        $checkpointText,
        "(?ms)^## N$number\b.*?(?=^## |\z)"
    )
    if (-not $sectionMatch.Success) {
        $errors.Add("Missing stage section N$number in docs/ROADMAP.md")
        continue
    }

    $section = $sectionMatch.Value
    foreach ($requiredHeading in @('Automated QA', 'Owner review', 'Stop gate')) {
        if ($section -notmatch "(?m)^### $([regex]::Escape($requiredHeading))\s*$") {
            $errors.Add("N$number is missing '### $requiredHeading' in docs/ROADMAP.md")
        }
    }
    if ($section -notmatch "N$number PASS") {
        $errors.Add("N$number stop gate must name the explicit owner result 'N$number PASS'")
    }
}

$requiredReferences = @(
    @{ File = 'README.md'; Text = 'docs/GETTING_STARTED.md' },
    @{ File = 'README.md'; Text = 'docs/ROADMAP.md' },
    @{ File = 'docs/PLAN.md'; Text = 'AFTER_2_0.md' },
    @{ File = 'docs/ROADMAP.md'; Text = 'RECORDS.md' },
    @{ File = 'AGENTS.md'; Text = 'DESIGN.md' },
    @{ File = 'docs/README.md'; Text = 'WORKFLOW.md' },
    @{ File = 'docs/README.md'; Text = 'QUALITY.md' }
)
foreach ($reference in $requiredReferences) {
    $text = Get-Content -LiteralPath (Join-Path $repoRoot $reference.File) -Raw
    if (-not $text.Contains($reference.Text)) {
        $errors.Add("$($reference.File) must reference $($reference.Text)")
    }
}

if ($errors.Count -gt 0) {
    $errors | ForEach-Object { Write-Error $_ -ErrorAction Continue }
    throw "Markdown governance validation failed with $($errors.Count) error(s)."
}

Write-Host "Markdown governance PASS: $($markdownFiles.Count) files, status '$expectedStatus'."
