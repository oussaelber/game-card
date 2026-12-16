# smoke.ps1 - smoke tests the REAL game.exe via redirected stdin.
# Run from the project root: powershell -ExecutionPolicy Bypass -File tests\smoke.ps1
# Never leaves a process running; 5-second hard timeout per run.

$ErrorActionPreference = 'Stop'
$script:Failures = 0
$script:Passes = 0

function Write-Pass([string]$name) {
    Write-Host "PASS - $name"
    $script:Passes++
}
function Write-Fail([string]$name, [string]$detail) {
    Write-Host "FAIL - ${name}: $detail"
    $script:Failures++
}

function Invoke-GameExe {
    param(
        [string]$ExePath,
        [string]$InputText,
        [string]$WorkingDir,
        [int]$TimeoutMs = 5000
    )

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $ExePath
    $psi.WorkingDirectory = $WorkingDir
    $psi.RedirectStandardInput = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true

    $p = New-Object System.Diagnostics.Process
    $p.StartInfo = $psi
    $null = $p.Start()

    # Write input (may be empty) then close stdin so the game sees EOF.
    try {
        if ($null -ne $InputText) {
            $p.StandardInput.Write($InputText)
        }
        $p.StandardInput.Close()
    } catch {
        # process may have exited early; ignore write errors
    }

    # Read stdout/stderr asynchronously to avoid pipe deadlock when output is large.
    $stdoutTask = $p.StandardOutput.ReadToEndAsync()
    $stderrTask = $p.StandardError.ReadToEndAsync()

    $exited = $p.WaitForExit($TimeoutMs)
    $timedOut = $false
    if (-not $exited) {
        $timedOut = $true
        try { $p.Kill($true) } catch { try { $p.Kill() } catch {} }
        try { $p.WaitForExit(2000) } catch {}
    }

    $stdout = ""
    $stderr = ""
    try { $stdout = $stdoutTask.GetAwaiter().GetResult() } catch {}
    try { $stderr = $stderrTask.GetAwaiter().GetResult() } catch {}

    $code = $null
    try { $code = $p.ExitCode } catch {}

    return [pscustomobject]@{
        TimedOut = $timedOut
        ExitCode = $code
        StdOut   = $stdout
        StdErr   = $stderr
    }
}

# Resolve paths
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$exe = Join-Path $root "game.exe"

if (-not (Test-Path $exe)) {
    Write-Fail "smoke setup" "game.exe not found at $exe (build it first)"
    Write-Host "SUMMARY: PASS=$($script:Passes) FAIL=$($script:Failures)"
    exit 1
}

# Temp workspace for smoke files
$tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("game_card_smoke_" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $tmp -Force | Out-Null

try {
    # Case 1: p1, p2 then 260 lines of "5" -> exit 0 and output contains "Draw!"
    $input1 = "p1`n" + "p2`n" + ((1..260 | ForEach-Object { "5" }) -join "`n") + "`n"
    $r1 = Invoke-GameExe -ExePath $exe -InputText $input1 -WorkingDir $root -TimeoutMs 5000
    if ($r1.TimedOut) {
        Write-Fail "case1: 260x end-turn exits cleanly" "process timed out (5s)"
    } elseif ($r1.ExitCode -ne 0) {
        Write-Fail "case1: 260x end-turn exits cleanly" "exit code $($r1.ExitCode) (expected 0)"
    } elseif (($r1.StdOut + $r1.StdErr) -notmatch "Draw!") {
        Write-Fail "case1: 260x end-turn exits cleanly" "output did not contain 'Draw!'"
    } else {
        Write-Pass "case1: p1/p2 + 260x '5' exits 0 and prints Draw!"
    }

    # Case 2: empty stdin -> exit 0 and prints "Input closed"
    $r2 = Invoke-GameExe -ExePath $exe -InputText "" -WorkingDir $root -TimeoutMs 5000
    $combined2 = $r2.StdOut + $r2.StdErr
    if ($r2.TimedOut) {
        Write-Fail "case2: empty stdin exits cleanly" "process timed out (5s)"
    } elseif ($r2.ExitCode -ne 0) {
        Write-Fail "case2: empty stdin exits cleanly" "exit code $($r2.ExitCode) (expected 0); output: $combined2"
    } elseif ($combined2 -notmatch "Input closed") {
        Write-Fail "case2: empty stdin exits cleanly" "output did not contain 'Input closed'; output: $combined2"
    } else {
        Write-Pass "case2: empty stdin exits 0 and prints 'Input closed'"
    }

    # Case 3: menu fuzz - 150 random scripts
    $rand = New-Object System.Random(424242)
    $tokens = @("0","1","2","3","4","5","6","7","abc","-1")
    $fuzzOk = 0
    $fuzzFail = 0
    $fuzzFailDetails = @()
    for ($i = 0; $i -lt 150; $i++) {
        $lines = New-Object System.Collections.Generic.List[string]
        $lines.Add("p1")
        $lines.Add("p2")
        $lineCount = 200
        for ($j = 0; $j -lt $lineCount; $j++) {
            $lines.Add($tokens[$rand.Next(0, $tokens.Count)])
        }
        $input = ($lines -join "`n") + "`n"
        $r = Invoke-GameExe -ExePath $exe -InputText $input -WorkingDir $root -TimeoutMs 5000
        $combined = $r.StdOut + $r.StdErr
        $bad = $false
        $reason = ""
        if ($r.TimedOut) { $bad = $true; $reason = "timeout" }
        elseif ($r.ExitCode -ne 0) { $bad = $true; $reason = "exit code $($r.ExitCode)" }
        elseif ($combined -match "Assertion") { $bad = $true; $reason = "output contains 'Assertion'" }
        elseif ($combined -match "terminate called") { $bad = $true; $reason = "output contains 'terminate called'" }
        elseif ($combined -match "what\(\):") { $bad = $true; $reason = "output contains 'what():'" }
        elseif ($combined -match "C0000005") { $bad = $true; $reason = "output contains C0000005" }
        # negative exit codes already covered by -ne 0

        if ($bad) {
            $fuzzFail++
            if ($fuzzFailDetails.Count -lt 5) { $fuzzFailDetails += "run#$($i+1): $reason" }
        } else {
            $fuzzOk++
        }
    }
    if ($fuzzFail -eq 0) {
        Write-Pass "case3: menu fuzz 150 runs terminated cleanly (exit 0, no crash markers)"
    } else {
        Write-Fail "case3: menu fuzz" "$fuzzFail/150 runs failed; first: $($fuzzFailDetails -join ' | ')"
    }

    # Case 4: run from folder WITHOUT data/ -> exit 1 and prints "No cards were loaded"
    $emptyDir = Join-Path $tmp "empty_workdir"
    New-Item -ItemType Directory -Path $emptyDir -Force | Out-Null
    # Run with full path to exe but working dir without data/
    $r4 = Invoke-GameExe -ExePath $exe -InputText "p1`np2`n5`n" -WorkingDir $emptyDir -TimeoutMs 5000
    $combined4 = $r4.StdOut + $r4.StdErr
    if ($r4.TimedOut) {
        Write-Fail "case4: missing data dir exits with error" "process timed out (5s)"
    } elseif ($r4.ExitCode -ne 1) {
        Write-Fail "case4: missing data dir exits with error" "exit code $($r4.ExitCode) (expected 1); output: $combined4"
    } elseif ($combined4 -notmatch "No cards were loaded") {
        Write-Fail "case4: missing data dir exits with error" "output did not contain 'No cards were loaded'; output: $combined4"
    } else {
        Write-Pass "case4: missing data dir exits 1 and prints 'No cards were loaded'"
    }

} finally {
    try { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue } catch {}
}

Write-Host "SMOKE SUMMARY: PASS=$($script:Passes) FAIL=$($script:Failures)"
if ($script:Failures -gt 0) { exit 1 } else { exit 0 }