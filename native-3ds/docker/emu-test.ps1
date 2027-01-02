# Run the emulator tests (Azahar) inside Docker on Windows: emu-test.sh for PowerShell, with the same arguments and
# environment variables. Start it with docker\emu-test.cmd, which works whatever this PC's script policy is.
# What runs inside the containers is shared with emu-test.sh: container-build-dev.sh and container-emu-test.sh.
# The arguments are read from $args, without param(), so that the tests' own --options pass through.
$ErrorActionPreference = 'Stop'
$Builder = 'melee3ds-builder'
$Image = 'linuxserver/azahar:latest'
$LiveImage = 'melee3ds-live-test'
$Here = Split-Path -Parent $PSScriptRoot
$Volume = if ($env:MELEE_VOLUME) { $env:MELEE_VOLUME } else { 'melee3ds-slippi-work' }
$Out = if ($env:MELEE_TEST_OUT) { $env:MELEE_TEST_OUT } else { Join-Path $Here 'build/emu-test' }

function Stop-Test($Message) {
    [Console]::Error.WriteLine($Message)
    exit 2
}

# docker's messages on stderr are not errors by themselves: only its exit code counts.
function Invoke-Docker($Arguments) {
    $ErrorActionPreference = 'Continue'
    & docker @Arguments | Out-Host
    return $LASTEXITCODE
}

function Build-Image($Arguments) {
    & docker build -q @Arguments | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Stop-Test 'Could not make the Docker image. Is Docker Desktop running (with Linux containers)?'
    }
}

$Command = if ($args.Count) { [string]$args[0] } else { '' }
$Rest = @(if ($args.Count -gt 1) { $args[1..($args.Count - 1)] })
$Script = @()
switch ($Command) {
    '--clean' {
        $null = Invoke-Docker @('rmi', $LiveImage, $Image)
        Write-Host "Removed $LiveImage and $Image. The work volume $Volume and the $Builder image are kept."
        exit 0
    }
    'build-dev' {
        Build-Image @('-f', "$Here/docker/Dockerfile", '-t', $Builder, $Here)
        exit (Invoke-Docker @('run', '--rm', '-e', 'MELEE_BUILD_ARGS', '-v', "${Volume}:/work", '-v', "${Here}:/src:ro",
            '--entrypoint', 'sh', $Builder, '/src/docker/container-build-dev.sh'))
    }
    'pair' { $Script = @('tools/slippi/online_pair_test.py') }
    'net' { $Script = @('tools/slippi/net_test.py') }
    'group' { $Script = @('tools/group/group_test.py') }
    'run' {
        if (-not $Rest.Count) { Stop-Test 'run needs a script path (relative to native-3ds)' }
        # A path typed with Tab has backslashes; the container wants slashes.
        $Script = @($Rest[0] -replace '\\', '/')
        $Rest = @(if ($Rest.Count -gt 1) { $Rest[1..($Rest.Count - 1)] })
    }
    'live' {
        $Script = @('tools/live_tests.py')
        Build-Image @('--platform', 'linux/amd64', '-f', "$Here/docker/Dockerfile.live", '-t', $LiveImage, "$Here/docker")
        $Image = $LiveImage
    }
    'shell' { $Rest = @() }
    default {
        Stop-Test 'usage: docker\emu-test.cmd build-dev | pair | net | group | live | run SCRIPT | shell | --clean (docker/emu-test.sh describes them)'
    }
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$Options = @('-e', ('MELEE_GRAPHICS=' + $(if ($env:MELEE_GRAPHICS) { $env:MELEE_GRAPHICS } else { 'opengl' })))
if ($env:MELEE_CFL_RES) {   # as docker/cfl_res.sh
    if (-not (Test-Path -PathType Leaf $env:MELEE_CFL_RES)) { Stop-Test "MELEE_CFL_RES: no file at $env:MELEE_CFL_RES" }
    $Resource = (Resolve-Path $env:MELEE_CFL_RES).Path
    $Packed = Join-Path $Here 'build/cfl-res'
    New-Item -ItemType Directory -Force -Path $Packed | Out-Null
    if ((Invoke-Docker @('run', '--rm', '--entrypoint', 'python3', '-v', "${Resource}:/in/CFL_Res.dat:ro",
            '-v', "$Here/tools:/tools:ro", '-v', "${Packed}:/out", '-v', "${Volume}:/work:ro", $Builder,
            '/tools/cfl_res_cia.py', '/in/CFL_Res.dat', '/out/cfl-res.cia')) -ne 0) { Stop-Test 'Could not pack CFL_Res.dat' }
    $Options += @('-v', "$Packed/cfl-res.cia:/cfl-res.cia:ro", '-e', 'MELEE_CFL_RES_CIA=/cfl-res.cia')
}
if ($env:MELEE_CFL_DB) {
    if (-not (Test-Path (Join-Path $env:MELEE_CFL_DB 'CFL_DB.dat'))) { Stop-Test "MELEE_CFL_DB: no CFL_DB.dat in $env:MELEE_CFL_DB" }
    $Options += @('-v', ((Resolve-Path $env:MELEE_CFL_DB).Path + ':/cfl-db:ro'), '-e', 'MELEE_CFL_DB_DIR=/cfl-db')
}
if ($Command -eq 'shell') {   # not through Invoke-Docker: a shell needs the console itself
    & docker run --rm -it --platform linux/amd64 --entrypoint sh @Options -v "${Here}:/src:ro" -v "${Volume}:/work:ro" `
        -v "${Out}:/out" $Image /src/docker/container-emu-test.sh
    exit $LASTEXITCODE
}
exit (Invoke-Docker (@('run', '--rm', '--platform', 'linux/amd64', '--entrypoint', 'sh') + $Options + @(
    '-v', "${Here}:/src:ro", '-v', "${Volume}:/work:ro", '-v', "${Out}:/out",
    $Image, '/src/docker/container-emu-test.sh') + $Script + $Rest))
