<#
.SYNOPSIS
Publishes a TeleJet release from a commit that CI already packaged.

.DESCRIPTION
  powershell -NoProfile -File tools\release.ps1
      Shows which commit the release would use and writes a release notes
      draft to out\release-notes-<version>.md.
  powershell -NoProfile -File tools\release.ps1 -Notes out\release-notes-<version>.md
      Tags that commit with the notes and pushes the tag; CI publishes the
      release. Then dev moves to the next version (-Next, by default the last
      number plus one), so the following nightly build already carries it.

The version is kVersionStr in Telegram/SourceFiles/telejet/telejet_version.h.
When a nightly or manual full build of the commit finished, CI publishes its
packages in a few minutes. Commits after it that only change tools/, docs/,
.agents/ or Markdown files do not change the packages, so the release uses
that commit. -Build tags HEAD even without a full build: the tag then builds
all three platforms, about 2.5 hours.
#>
param(
    [string]$Notes,
    [string]$Next,
    [switch]$Build
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$github = 'Zulut30/TeleJet'
$versionPath = 'Telegram/SourceFiles/telejet/telejet_version.h'
$packages = 'TeleJet-Linux-x64', 'TeleJet-Windows-x64', 'TeleJet-macOS'

function Write-Step([string]$text) {
    Write-Host "[release] $text"
}

function Stop-Release([string]$text, [int]$code = 1) {
    Write-Host "[release] $text" -ForegroundColor Red
    exit $code
}

function Invoke-Git {
    $output = & git -C $repo @args
    if ($LASTEXITCODE -ne 0) {
        throw "git $($args -join ' ') failed"
    }
    $output
}

function Invoke-GhJson {
    $output = & gh @args
    if ($LASTEXITCODE -ne 0) {
        throw "gh $($args -join ' ') failed"
    }
    $text = $output -join "`n"
    if ($text) {
        # Windows PowerShell passes a parsed JSON array on as one object.
        (ConvertFrom-Json $text) | ForEach-Object { $_ }
    }
}

# CI skips commits that only change these paths (paths-ignore).
function Test-PackagedPath([string]$path) {
    -not ($path -like 'docs/*' -or $path -like '*.md' -or $path -like '.agents/*' -or $path -like 'tools/*')
}

if ((Invoke-Git rev-parse --abbrev-ref HEAD) -ne 'dev') {
    Stop-Release 'Switch to dev first.'
}
Invoke-Git fetch --quiet --tags origin dev
if (Invoke-Git status --porcelain --untracked-files=no) {
    Stop-Release 'Commit or stash the changes first.'
}
$head = Invoke-Git rev-parse HEAD
if ($head -ne (Invoke-Git rev-parse origin/dev)) {
    Stop-Release 'HEAD differs from origin/dev: push or pull first.'
}

$versionFile = Join-Path $repo $versionPath
$versionText = [IO.File]::ReadAllText($versionFile)
$version = [regex]::Match($versionText, 'kVersionStr = "([^"]+)"_cs').Groups[1].Value
if (-not $version) {
    Stop-Release "No kVersionStr in $versionPath."
}
$tag = "v$version"
if (Invoke-Git tag --list $tag) {
    Stop-Release "$tag is already released: set the next version in $versionPath."
}
Write-Step "Version $version"

# The newest full build on dev whose packages are still available.
$target = $null
$runs = Invoke-GhJson run list -R $github --workflow telejet-build.yml --branch dev `
    --status success --limit 30 --json 'databaseId,headSha,createdAt'
foreach ($run in $runs) {
    # Packages only: a run also uploads the compiled objects for later builds.
    $names = & gh api "repos/$github/actions/runs/$($run.databaseId)/artifacts" `
        --jq '.artifacts[] | select(.expired | not) | .name' | Where-Object { $_ -clike 'TeleJet-*' }
    if ((@($names | Sort-Object) -join ' ') -ne (@($packages | Sort-Object) -join ' ')) {
        continue
    }
    & git -C $repo merge-base --is-ancestor $run.headSha $head
    if ($LASTEXITCODE -ne 0) {
        continue
    }
    $changed = @(Invoke-Git diff --name-only $run.headSha $head | Where-Object { Test-PackagedPath $_ })
    if ($changed.Count -eq 0) {
        $target = $run.headSha
        Write-Step ("Packages: full build {0} of {1} ({2})" -f $run.databaseId, $target.Substring(0, 10), $run.createdAt)
    } else {
        Write-Step ("The newest full build {0} lacks {1} files changed since." -f $run.databaseId, $changed.Count)
    }
    break
}

if (-not $target) {
    $full = @(Invoke-GhJson run list -R $github --workflow telejet-build.yml --commit $head `
        --json 'databaseId,status,conclusion,event' | Where-Object {
            $_.event -eq 'schedule' -or $_.event -eq 'workflow_dispatch'
        })
    $active = @($full | Where-Object { $_.status -ne 'completed' })
    # GitHub sometimes starts no macOS runner ("not acquired"): rerunning only
    # the failed jobs keeps the run's other packages.
    $failed = @($full | Where-Object { $_.conclusion -eq 'failure' } | Select-Object -First 1)
    if ($failed.Count -gt 0 -and $active.Count -eq 0 -and -not $Build) {
        Write-Step ("The full build {0} of HEAD failed. If a job never started, rerun only the failed ones:" -f $failed[0].databaseId)
        Write-Step ("  gh run rerun {0} --failed -R $github" -f $failed[0].databaseId)
    }
    if ($Build) {
        $target = $head
        Write-Step 'No full build of HEAD: the tag builds all three platforms (about 2.5 hours).'
    } elseif ($active.Count -gt 0) {
        Stop-Release ("A full build of HEAD is running: https://github.com/$github/actions/runs/{0}. Run this again when it finishes, or pass -Build." -f $active[0].databaseId) 2
    } else {
        Write-Step 'No full build of HEAD yet. Start one (about 2.5 hours) and run this again when it is green:'
        Write-Step "  gh workflow run telejet-build.yml -R $github --ref dev"
        Stop-Release 'Or pass -Build: the tag builds the packages itself.' 2
    }
}

if (-not $Notes) {
    $previous = (& gh release list -R $github --limit 1 --json tagName --jq '.[0].tagName') -join ''
    $range = if ($previous -and (Invoke-Git tag --list $previous)) { "$previous..$target" } else { $target }
    $changes = @(Invoke-Git log --first-parent --no-merges --format=%s $range |
        Where-Object { $_ -notmatch '^\[ai\]' } |
        ForEach-Object { "- $_" })
    $template = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release_notes_template.md'))
    $draft = $template.Replace('{{changes}}', ($changes -join "`n")) -replace "`r`n", "`n"
    $draftPath = Join-Path $repo "out\release-notes-$version.md"
    [IO.File]::WriteAllText($draftPath, $draft, (New-Object Text.UTF8Encoding $false))
    Write-Step "Notes draft with $($changes.Count) commits since ${previous}: $draftPath"
    Write-Step 'Rewrite it for users, then publish:'
    Write-Step "  powershell -NoProfile -File tools\release.ps1 -Notes `"$draftPath`""
    exit 0
}

$notesPath = (Resolve-Path $Notes).Path
$notesText = [IO.File]::ReadAllText($notesPath) -replace "`r`n", "`n"
if (-not $notesText.Trim()) {
    Stop-Release "$Notes is empty."
}
$tagMessage = Join-Path ([IO.Path]::GetTempPath()) "telejet-$tag.md"
[IO.File]::WriteAllText($tagMessage, $notesText, (New-Object Text.UTF8Encoding $false))

# Verbatim keeps the Markdown headings, which the default cleanup strips as comments.
Invoke-Git tag -a $tag $target --cleanup=verbatim -F $tagMessage
Remove-Item $tagMessage
Invoke-Git push --quiet origin "refs/tags/$tag"
Write-Step "Pushed $tag on $($target.Substring(0, 10)). CI publishes https://github.com/$github/releases/tag/$tag"
Write-Step "Progress: https://github.com/$github/actions?query=branch%3A$tag"

if (-not $Next) {
    $parts = [regex]::Match($version, '^(.*?)(\d+)$')
    $Next = $parts.Groups[1].Value + ([int]$parts.Groups[2].Value + 1)
}
$nextText = $versionText.Replace("kVersionStr = `"$version`"_cs", "kVersionStr = `"$Next`"_cs")
[IO.File]::WriteAllText($versionFile, $nextText, (New-Object Text.UTF8Encoding $false))
Invoke-Git commit --quiet -m "Set the development version to $Next" -- $versionPath
Invoke-Git push --quiet origin dev
Write-Step "dev now builds $Next."
