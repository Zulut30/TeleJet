<#
TeleJet smoke test: start a build against a fresh temporary profile, wait
until it reports startup, keep it running a few seconds, quit it through the
app and scan its logs for assertion failures. Never touches the user's own
profile in out\Release\tdata.

Usage: powershell -NoProfile -File tools\smoke_win64.ps1 [-Exe path] [-Show]
  -Show  show the window instead of starting in the tray (it takes focus)
#>
param(
    [string]$Exe = (Join-Path $PSScriptRoot '..\out\Release\TeleJet.exe'),
    [int]$TimeoutSeconds = 60,
    [int]$SettleSeconds = 5,
    [switch]$Show
)
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path
$work = Join-Path $env:TEMP ('telejet-smoke-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $work | Out-Null
# A fresh profile counts as a new version, and a new version registers the
# tg://, ton:// and tonsite:// handlers with its own -workdir: links from a
# browser would then open this temporary profile instead of the user's TeleJet.
$tdata = Join-Path $work 'tdata'
New-Item -ItemType Directory -Path $tdata | Out-Null
[IO.File]::WriteAllText((Join-Path $tdata 'experimental_options.json'), '{ "skip-url-scheme-register": true }')
$arguments = @('-workdir', "`"$work`"", '-debug')
if (-not $Show) { $arguments += '-startintray' }

$watch = [Diagnostics.Stopwatch]::StartNew()
$process = Start-Process -FilePath $Exe -ArgumentList $arguments -PassThru
$log = Join-Path $work 'log.txt'
$ready = $null
while ($watch.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
    Start-Sleep -Milliseconds 300
    if ($process.HasExited) { break }
    if (Test-Path $log) {
        $ready = Select-String -Path $log -Pattern 'Cold startup ready in \d+ ms.*' | Select-Object -Last 1
        if ($ready) { break }
    }
}

$failure = $null
if ($process.HasExited) {
    $failure = "exited during startup with code $($process.ExitCode)"
} elseif (-not $ready) {
    $failure = "no startup line in $TimeoutSeconds s"
} else {
    Start-Sleep -Seconds $SettleSeconds
    if ($process.HasExited) {
        $failure = "exited $SettleSeconds s after startup with code $($process.ExitCode)"
    }
}

# Quit through the app itself, so its shutdown path runs as well.
if (-not $process.HasExited) {
    Start-Process -FilePath $Exe -ArgumentList @('-workdir', "`"$work`"", '-quit') | Out-Null
    if (-not $process.WaitForExit(20000)) {
        $process.Kill()
        if (-not $failure) { $failure = 'did not quit in 20 s' }
    } elseif (-not $failure -and $process.ExitCode -ne 0) {
        $failure = "quit with code $($process.ExitCode)"
    }
}

$asserts = Get-ChildItem $work -Recurse -Filter '*.txt' -ErrorAction SilentlyContinue |
    Select-String -Pattern 'Assertion Failed!' | Select-Object -First 3
if ($asserts -and -not $failure) { $failure = 'assertion failed' }

if ($failure) {
    "FAIL  $failure ($([math]::Round($watch.Elapsed.TotalSeconds)) s)"
    $asserts | ForEach-Object { '      ' + $_.Line }
    if (Test-Path $log) { Get-Content $log -Tail 15 | ForEach-Object { '      ' + $_ } }
    "      profile kept for inspection: $work"
    exit 1
}
$startup = $ready.Matches[0].Value
"ok    $startup; quit cleanly ($([math]::Round($watch.Elapsed.TotalSeconds)) s)"
Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
exit 0
