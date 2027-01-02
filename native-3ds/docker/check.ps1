# Every check to run before a merge, in Docker on Windows: check.sh for PowerShell, with the same arguments.
# Start it with docker\check.cmd, which works whatever this PC's script policy is. Needs only Docker Desktop with
# Linux containers; "emulator" and "all" also need Python 3 (tools/group/run_azahar_suite.py runs next to Docker).
#
#   docker\check.cmd              host tests and the PC-to-PC network and group play tests: about 4 minutes
#   docker\check.cmd host [name]  only the host tests, under a minute; needs nothing else
#   docker\check.cmd setup DISC   once, for everything that reads the disc or a build: a release build from your disc
#   docker\check.cmd emulator     build-dev, then group play and Slippi in the emulator: about half an hour
#   docker\check.cmd live         build-dev, then the renderer, menu and match tests in the emulator
#   docker\check.cmd all          everything
#
# docker/check.sh explains what each needs. Logs: native-3ds\build\emu-test\check (MELEE_TEST_OUT changes
# native-3ds\build\emu-test).
$ErrorActionPreference = 'Stop'
$Here = Split-Path -Parent $PSScriptRoot
$Repo = Split-Path -Parent $Here
$Volume = if ($env:MELEE_VOLUME) { $env:MELEE_VOLUME } else { 'melee3ds-slippi-work' }
if (-not $env:MELEE_TEST_OUT) { $env:MELEE_TEST_OUT = Join-Path $Here 'build/emu-test' }
New-Item -ItemType Directory -Force -Path (Join-Path $env:MELEE_TEST_OUT 'check') | Out-Null
$env:MELEE_TEST_OUT = (Resolve-Path $env:MELEE_TEST_OUT).Path
$Logs = Join-Path $env:MELEE_TEST_OUT 'check'
$Shell = (Get-Process -Id $PID).Path     # this PowerShell, for the checks that run side by side
$Failed = @()

# docker's messages on stderr are not errors by themselves: only its exit code counts.
function Invoke-Docker($Arguments) {
    $ErrorActionPreference = 'Continue'
    & docker @Arguments | Out-Host
    return $LASTEXITCODE
}

function Build-Builder {
    & docker build -q -f "$Here/docker/Dockerfile" -t melee3ds-builder $Here | Out-Null
    if ($LASTEXITCODE -ne 0) {
        [Console]::Error.WriteLine('Could not make the Docker image. Is Docker Desktop running (with Linux containers)?')
        exit 2
    }
}

function Test-Host($Names) {
    Build-Builder
    $mounts = @('-v', "${Repo}:/repo:ro", '--entrypoint', 'sh', 'melee3ds-builder')
    $code = Invoke-Docker (@('run', '--rm', '-v', "${Volume}:/work") + $mounts + '/repo/native-3ds/docker/container-prepare.sh')
    if ($code -ne 0) { return $code }
    return Invoke-Docker (@('run', '--rm', '-v', "${Volume}:/work:ro") + $mounts +
        '/repo/native-3ds/docker/container-host-tests.sh' + $Names)
}

# Starts a check with its output in $Logs; Wait-Check prints how it ended.
function Start-Check($Name, $Program, $Arguments) {
    $quoted = $Arguments | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }
    $process = Start-Process -FilePath $Program -ArgumentList $quoted -NoNewWindow -PassThru `
        -RedirectStandardOutput (Join-Path $Logs "$Name.log") -RedirectStandardError (Join-Path $Logs "$Name.err.log")
    $null = $process.Handle              # without it, ExitCode stays empty
    return @{ Name = $Name; Process = $process }
}

function Start-Emu($Name, $Arguments) {
    return Start-Check $Name $Shell (@('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', (Join-Path $PSScriptRoot 'emu-test.ps1')) + $Arguments)
}

function Wait-Check($Checks) {
    $ok = $true
    foreach ($check in @($Checks)) {
        $check.Process.WaitForExit()
        if ($check.Process.ExitCode -eq 0) {
            Write-Host "PASS  $($check.Name)"
        } else {
            Write-Host "FAIL  $($check.Name) ($(Join-Path $Logs "$($check.Name).log"), and .err.log)"
            $script:Failed += $check.Name
            $ok = $false
        }
    }
    return $ok
}

function Test-Fast {
    if ((Test-Host @()) -ne 0) { $script:Failed += 'host' }
    # Separate containers, so their ports do not meet.
    $null = Wait-Check @((Start-Emu 'group-pc' @('run', 'tools/group/run_pc_suite.py')),
        (Start-Emu 'net-pc-pair' @('net', 'pc-pair')), (Start-Emu 'net-pc-client' @('net', 'pc-client')))
}

function Build-Dev { return Wait-Check (Start-Emu 'build-dev' @('build-dev')) }

function Test-Emulator {
    # Running it, not just finding it: without Python, Windows has a "python" that only opens the Store.
    $python = $null
    foreach ($name in 'py', 'python3', 'python') {
        if (-not (Get-Command $name -ErrorAction SilentlyContinue)) { continue }
        $ErrorActionPreference = 'Continue'
        $version = & $name -c 'import sys; print(sys.version_info[0])' 2>$null
        $ErrorActionPreference = 'Stop'
        if ($version -eq '3') { $python = $name; break }
    }
    if ($python) {
        $null = Wait-Check (Start-Check 'group-emulator' $python @((Join-Path $Here 'tools/group/run_azahar_suite.py')))
    } else {
        Write-Host 'FAIL  group-emulator (needs Python 3: https://www.python.org)'
        $script:Failed += 'group-emulator'
    }
    $null = Wait-Check @((Start-Emu 'slippi-pair' @('pair', '--games', '2', '--end-frame', '900')),
        (Start-Emu 'slippi-menus' @('run', 'tools/slippi/ui/ui_test.py')))
}

function Test-Live { $null = Wait-Check (Start-Emu 'live' @('live')) }

$Command = if ($args.Count) { [string]$args[0] } else { 'fast' }
$Rest = @(if ($args.Count -gt 1) { $args[1..($args.Count - 1)] })
switch ($Command) {
    'host' { exit (Test-Host $Rest) }
    'setup' {
        if ($Rest.Count -ne 1 -or -not (Test-Path -PathType Leaf -LiteralPath $Rest[0])) {
            [Console]::Error.WriteLine('usage: docker\check.cmd setup DISC (your Melee US v1.02 .iso, .gcm or .ciso)')
            exit 2
        }
        $disc = (Resolve-Path -LiteralPath $Rest[0]).Path
        $release = Join-Path $env:MELEE_TEST_OUT 'release'
        New-Item -ItemType Directory -Force -Path $release | Out-Null
        Build-Builder
        exit (Invoke-Docker @('run', '--rm', '--init', '-e', 'MELEE_WITH_SLIPPI=1', '-v', "${Volume}:/work",
            '-v', "${Here}:/src:ro", '-v', "${disc}:/input/game:ro", '-v', "${release}:/out", 'melee3ds-builder'))
    }
    'fast' { Test-Fast }
    'emulator' { if (Build-Dev) { Test-Emulator } }
    'live' { if (Build-Dev) { Test-Live } }
    'all' { Test-Fast; if (Build-Dev) { Test-Emulator; Test-Live } }
    default {
        [Console]::Error.WriteLine('usage: docker\check.cmd [host [name ...] | setup DISC | emulator | live | all]')
        exit 2
    }
}
if ($Failed.Count) { Write-Host "FAILED: $($Failed -join ' ')"; exit 1 }
Write-Host 'All checks passed.'
