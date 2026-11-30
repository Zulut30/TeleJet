<#
TeleJet development loop on Windows in one call: build, check, smoke-test.

  powershell -NoProfile -File tools\dev_win64.ps1 [-ReleaseLike] [-NoClang] [-NoSmoke] [-Restart]

- Loads the MSVC environment from a cache (out\dev_msvc_env.json) instead of
  running vcvars64.bat (2.6 s) for every build and check.
- Runs tools\clang_check.py on the changed C++ files next to the build, for
  the errors that only GCC and Clang report.
- Runs tools\build_win64.cmd and prints only compiler, linker and CMake
  errors, decoded from UTF-8 and without repeats.
- After a successful build runs tools\smoke_win64.ps1 on a temporary profile
  and compresses the new objects (tools\compact_objects.py): a link that
  finds its inputs out of memory reads 1.8 GB from the disk instead of 16 GB.
- -Restart quits the TeleJet that runs on the out\Release profile (the
  user's) through -quit and starts the new build there. -Workdir points it at
  another profile folder instead.
Exit code 0 means every step passed.
#>
param(
    [switch]$ReleaseLike,
    [switch]$NoClang,
    [switch]$NoSmoke,
    [switch]$Restart,
    [string]$Workdir = ''
)
# Not 'Stop': Windows PowerShell turns stderr lines of native tools into
# terminating errors under it.
$ErrorActionPreference = 'Continue'
$repo = Split-Path -Parent $PSScriptRoot
$out = Join-Path $repo 'out'
$release = Join-Path $out 'Release'
$exe = Join-Path $release 'TeleJet.exe'
$total = [Diagnostics.Stopwatch]::StartNew()
$failed = $false

function Write-Step([string]$name, [double]$seconds, [string]$text) {
    '[dev] {0,-7} {1,5:N1} s  {2}' -f $name, $seconds, $text
}

function Import-MsvcEnvironment {
    if ("$env:VCToolsVersion".StartsWith('14.44')) { return }
    $vcvars = @(
        'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat',
        'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat',
        'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
    ) | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $vcvars) { return } # build_win64.cmd reports it
    $cache = Join-Path $out 'dev_msvc_env.json'
    $stamp = '{0}|{1}|14.44' -f $vcvars, (Get-Item $vcvars).LastWriteTimeUtc.Ticks
    $data = $null
    if (Test-Path $cache) {
        try { $data = Get-Content $cache -Raw | ConvertFrom-Json } catch { $data = $null }
    }
    if (-not $data -or $data.stamp -ne $stamp) {
        $before = @{}
        Get-ChildItem env: | ForEach-Object { $before[$_.Name] = $_.Value }
        $probe = Join-Path $env:TEMP "telejet-vcvars-$PID.cmd"
        Set-Content $probe "@echo off`r`ncall `"$vcvars`" -vcvars_ver=14.44 >nul 2>&1`r`nset" -Encoding ASCII
        $lines = cmd /c $probe
        Remove-Item $probe -ErrorAction SilentlyContinue
        # Keep only what vcvars adds: new ASCII variables and new PATH entries.
        $vars = [ordered]@{}
        $newPath = ''
        foreach ($line in $lines) {
            $at = $line.IndexOf('=')
            if ($at -le 0) { continue }
            $name = $line.Substring(0, $at)
            $value = $line.Substring($at + 1)
            if ($name -eq 'Path') {
                $newPath = $value
            } elseif (-not $before.ContainsKey($name) -and $value -match '^[\x20-\x7e]*$') {
                $vars[$name] = $value
            }
        }
        if (-not $vars.Contains('VCToolsVersion')) { return }
        $oldPath = "$($before['Path'])" -split ';'
        $prefix = @($newPath -split ';' | Where-Object { $_ -and ($oldPath -notcontains $_) })
        [pscustomobject]@{ stamp = $stamp; vars = $vars; path = $prefix } |
            ConvertTo-Json -Depth 4 | Set-Content $cache -Encoding UTF8
        $data = Get-Content $cache -Raw | ConvertFrom-Json
    }
    foreach ($property in $data.vars.PSObject.Properties) {
        Set-Item -Path "env:$($property.Name)" -Value $property.Value
    }
    $env:Path = (@($data.path) + @($env:Path)) -join ';'
}

function Select-BuildErrors([string[]]$lines) {
    $seen = @{}
    $result = New-Object System.Collections.Generic.List[string]
    $context = 0
    foreach ($line in $lines) {
        $text = $line.TrimEnd()
        $isError = ($text -match '\)\s*: (fatal error|error) [A-Z]+\d+') -or
            ($text -match '^(lld-link|LINK)\b.*error') -or
            ($text -match '^CMake Error') -or
            ($text -match '^ninja: error')
        if ($text -match '^FAILED: (.+)$') {
            $result.Add('  FAILED ' + (Split-Path -Leaf $Matches[1].Trim()))
            $context = 0
        } elseif ($isError) {
            $short = $text.Replace("$repo\Telegram\SourceFiles\", '').Replace("$repo\", '')
            if ($seen.ContainsKey($short)) {
                $seen[$short]++
            } else {
                $seen[$short] = 1
                $result.Add('  ' + $short)
            }
            $context = 2
        } elseif ($context -gt 0 -and ($text -match '\(\d+(,\d+)?\)\s*: [^\s:]+: ' -or $text -match '^\s*>>> ')) {
            # "file(12): note: ..." in any interface language of the compiler.
            $result.Add('    ' + $text.Trim().Replace("$repo\Telegram\SourceFiles\", ''))
            $context--
        } else {
            $context = 0
        }
    }
    if ($result.Count -gt 40) {
        $rest = $result.Count - 40
        $result = $result.GetRange(0, 40)
        $result.Add("  ... $rest more lines")
    }
    $result
}

function Restart-TeleJet {
    $quitArgs = @('-quit')
    $startArgs = @()
    if ($Workdir) {
        $quitArgs = @('-workdir', "`"$Workdir`"", '-quit')
        $startArgs = @('-workdir', "`"$Workdir`"")
    }
    # The user's TeleJet runs from out\Release on its portable profile, so
    # without -workdir; smoke runs and other profiles pass -workdir.
    $running = @(Get-CimInstance Win32_Process -Filter "Name LIKE 'TeleJet%'" | Where-Object {
        $line = "$($_.CommandLine)"
        $ours = if ($Workdir) { $line.Contains($Workdir) } else { -not $line.Contains('-workdir') }
        $_.ExecutablePath -and $ours -and
            $_.ExecutablePath.StartsWith($release, [StringComparison]::OrdinalIgnoreCase)
    })
    if ($running) {
        Start-Process -FilePath $exe -ArgumentList $quitArgs -WorkingDirectory $release | Out-Null
        foreach ($process in $running) {
            try { Wait-Process -Id $process.ProcessId -Timeout 20 -ErrorAction Stop } catch {
                return "the running TeleJet (pid $($process.ProcessId)) did not quit in 20 s"
            }
        }
    }
    $started = Get-Date
    $process = if ($startArgs) {
        Start-Process -FilePath $exe -ArgumentList $startArgs -WorkingDirectory $release -PassThru
    } else {
        Start-Process -FilePath $exe -WorkingDirectory $release -PassThru
    }
    $log = if ($Workdir) { Join-Path $Workdir 'log.txt' } else { Join-Path $release 'log.txt' }
    for ($i = 0; $i -lt 100; $i++) {
        Start-Sleep -Milliseconds 300
        if ($process.HasExited) { return "the new TeleJet exited with code $($process.ExitCode)" }
        $ready = Get-Content $log -Tail 60 -ErrorAction SilentlyContinue |
            Select-String -Pattern 'Cold startup ready in (\d+) ms' |
            Where-Object { [datetime]::ParseExact($_.Line.Substring(1, 19), 'yyyy.MM.dd HH:mm:ss', $null) -ge $started.AddSeconds(-1) } |
            Select-Object -Last 1
        if ($ready) { return "restarted (pid $($process.Id), startup $($ready.Matches[0].Groups[1].Value) ms)" }
    }
    "started pid $($process.Id), no startup line in 30 s"
}

$oldEncoding = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = [Text.Encoding]::UTF8
    $watch = [Diagnostics.Stopwatch]::StartNew()
    Import-MsvcEnvironment
    $envSeconds = $watch.Elapsed.TotalSeconds

    $clang = $null
    if (-not $NoClang) {
        $clangOut = Join-Path $env:TEMP "telejet-clang-$PID.txt"
        $env:PYTHONIOENCODING = 'utf-8'
        $clang = Start-Process -FilePath python -ArgumentList @("`"$repo\tools\clang_check.py`"") `
            -WorkingDirectory $repo -NoNewWindow -PassThru `
            -RedirectStandardOutput $clangOut -RedirectStandardError "$clangOut.err"
        $null = $clang.Handle # keeps ExitCode readable after the process ends
    }

    $buildArgs = if ($ReleaseLike) { 'Release --release-like' } else { 'Release' }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $lines = @(cmd /c "$repo\tools\build_win64.cmd $buildArgs 2>&1" | ForEach-Object { "$_" })
    $buildCode = $LASTEXITCODE
    $watch.Stop()
    $linked = [bool]($lines | Select-String -Pattern 'Linking CXX executable' -SimpleMatch)
    if ($buildCode -eq 0) {
        $mode = ($lines | Select-String -Pattern 'Link mode: (\S+)' | Select-Object -Last 1).Matches.Groups[1].Value
        $what = if ($linked) { "linked TeleJet.exe ({0:N0} MB, {1})" -f ((Get-Item $exe).Length / 1MB), $mode } else { 'up to date' }
        Write-Step 'build' ($watch.Elapsed.TotalSeconds + $envSeconds) "ok, $what"
    } else {
        $failed = $true
        $errors = @(Select-BuildErrors $lines)
        Write-Step 'build' ($watch.Elapsed.TotalSeconds + $envSeconds) "FAILED (exit $buildCode)"
        if ($errors) { $errors } else { $lines | Select-Object -Last 15 | ForEach-Object { '  ' + $_ } }
    }

    if ($clang) {
        $clang.WaitForExit()
        $report = @(Get-Content $clangOut -Encoding UTF8 -ErrorAction SilentlyContinue)
        $report += @(Get-Content "$clangOut.err" -Encoding UTF8 -ErrorAction SilentlyContinue)
        Remove-Item $clangOut, "$clangOut.err" -ErrorAction SilentlyContinue
        $summary = ($report | Select-Object -Last 1)
        $clangSeconds = ($clang.ExitTime - $clang.StartTime).TotalSeconds
        if ($clang.ExitCode -ne 0) {
            $failed = $true
            Write-Step 'clang' $clangSeconds 'FAILED'
            $report | Where-Object { $_ -notmatch '^ok  ' } | Select-Object -First 30 | ForEach-Object { '  ' + $_ }
        } else {
            Write-Step 'clang' $clangSeconds "$summary"
        }
    }

    # Compresses the objects the link reads (tools\compact_objects.py) next to
    # the smoke test: a link that finds them out of memory reads 12x less.
    $compact = $null
    if ($buildCode -eq 0 -and $linked) {
        $compactOut = Join-Path $env:TEMP "telejet-compact-$PID.txt"
        $compact = Start-Process -FilePath python -ArgumentList @("`"$repo\tools\compact_objects.py`"") `
            -WorkingDirectory $repo -NoNewWindow -PassThru `
            -RedirectStandardOutput $compactOut -RedirectStandardError "$compactOut.err"
        $null = $compact.Handle
    }

    if ($buildCode -eq 0 -and -not $NoSmoke) {
        $watch = [Diagnostics.Stopwatch]::StartNew()
        $smoke = @(powershell -NoProfile -ExecutionPolicy Bypass -File "$repo\tools\smoke_win64.ps1" | ForEach-Object { "$_" })
        $smokeCode = $LASTEXITCODE
        if ($smokeCode -ne 0) {
            $failed = $true
            Write-Step 'smoke' $watch.Elapsed.TotalSeconds 'FAILED'
            $smoke | ForEach-Object { '  ' + $_ }
        } else {
            Write-Step 'smoke' $watch.Elapsed.TotalSeconds ($smoke[-1] -replace '^ok\s+', '')
        }
    }

    if ($compact) {
        $compact.WaitForExit()
        $report = @(Get-Content $compactOut, "$compactOut.err" -ErrorAction SilentlyContinue)
        Remove-Item $compactOut, "$compactOut.err" -ErrorAction SilentlyContinue
        # Compression only speeds up later links: a failure is reported, not fatal.
        Write-Step 'compact' ($compact.ExitTime - $compact.StartTime).TotalSeconds `
            $(if ($compact.ExitCode -eq 0) { $report[-1] } else { "skipped: $($report[-1])" })
    }

    if ($Restart -and -not $failed) {
        $watch = [Diagnostics.Stopwatch]::StartNew()
        $result = Restart-TeleJet
        Write-Step 'restart' $watch.Elapsed.TotalSeconds $result
    }
} finally {
    [Console]::OutputEncoding = $oldEncoding
}
Write-Step 'total' $total.Elapsed.TotalSeconds $(if ($failed) { 'FAILED' } else { 'OK' })
if ($failed) { exit 1 }
exit 0
