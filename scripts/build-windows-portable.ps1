# Build only: requires an installed VS 2022 C++ kit, CMake, Python, MSVC Qt and vcpkg.
# No network mining, wallet or pool access. vcpkg may download dependencies.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$QtRoot,
    [string]$VcpkgRoot = $env:VCPKG_INSTALLATION_ROOT,
    [string]$Generator = 'Visual Studio 17 2022'
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$Source = Split-Path -Parent $PSScriptRoot
$Build = Join-Path $Source 'build-windows-x64'
$Dist = Join-Path $Source 'dist'
$Bundle = Join-Path $Dist 'PrimMiner-0.4.14-alpha-Windows-x64-Portable'
$Archive = "$Bundle.zip"

function Invoke-Checked {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed (exit $LASTEXITCODE)." }
}
function Require-File {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Required file missing: $Path" }
}

if (-not [Environment]::Is64BitOperatingSystem) { throw 'Windows x64 is required.' }
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
if (-not $VcpkgRoot) { throw 'Pass -VcpkgRoot C:\path\to\vcpkg (bootstrapped installation).' }
$VcpkgRoot = (Resolve-Path -LiteralPath $VcpkgRoot).Path
$Vcpkg = Join-Path $VcpkgRoot 'vcpkg.exe'
$Toolchain = Join-Path $VcpkgRoot 'scripts\buildsystems\vcpkg.cmake'
$Deploy = Join-Path $QtRoot 'bin\windeployqt.exe'
Require-File $Vcpkg
Require-File $Toolchain
Require-File $Deploy
Require-File (Join-Path $QtRoot 'lib\cmake\Qt6\Qt6Config.cmake')
$CMake = (Get-Command cmake.exe -ErrorAction Stop).Source
$CTest = (Get-Command ctest.exe -ErrorAction Stop).Source
$Python = (Get-Command python.exe -ErrorAction Stop).Source

# Keep binaries and dependencies on MSVC x64. vcpkg classic mode places OpenSSL in
# installed/x64-windows; no build cache or dependencies copied from untrusted projects.
Invoke-Checked $Vcpkg @('install', 'openssl:x64-windows', '--vcpkg-root', $VcpkgRoot)
Invoke-Checked $CMake @('-S', $Source, '-B', $Build, '-G', $Generator, '-A', 'x64',
    "-DCMAKE_PREFIX_PATH=$QtRoot", "-DCMAKE_TOOLCHAIN_FILE=$Toolchain",
    '-DVCPKG_TARGET_TRIPLET=x64-windows', '-DPRIMMINER_DESKTOP=ON', '-DBUILD_TESTING=ON')
Invoke-Checked $CMake @('--build', $Build, '--config', 'Release', '--parallel', '2')
Invoke-Checked $CTest @('--test-dir', $Build, '-C', 'Release', '--output-on-failure')

# Create a fresh distribution folder without deleting unrelated files.
if (Test-Path -LiteralPath $Bundle) { throw "Output already exists: $Bundle. Move it before rebuilding." }
if (Test-Path -LiteralPath $Archive) { throw "Output already exists: $Archive. Move it before rebuilding." }
New-Item -ItemType Directory -Path $Bundle -Force | Out-Null
$Exe = Join-Path $Build 'Release\PrimMiner.exe'
$Cli = Join-Path $Build 'Release\primminer-cli.exe'
Require-File $Exe
Require-File $Cli
Copy-Item -LiteralPath $Exe,$Cli -Destination $Bundle
$VcpkgBin = Join-Path $VcpkgRoot 'installed\x64-windows\bin'
$Crypto = @(Get-ChildItem -LiteralPath $VcpkgBin -File -Filter 'libcrypto*.dll')
if ($Crypto.Count -eq 0) { throw 'Missing OpenSSL runtime DLL.' }
$Crypto | Copy-Item -Destination $Bundle
Get-ChildItem -LiteralPath $VcpkgBin -File -Filter 'libssl*.dll' | Copy-Item -Destination $Bundle

# Qt and required GUI plugin. Copy app-local Microsoft CRT from installed redist
# files, not a debugger's runtime DLLs. Do not require an installer on a clean PC.
Invoke-Checked $Deploy @('--release','--no-translations','--no-compiler-runtime','--dir',$Bundle,(Join-Path $Bundle 'PrimMiner.exe'))
$VsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
Require-File $VsWhere
$VS = (& $VsWhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
if (-not $VS) { throw 'Visual Studio C++ installation not found.' }
$RedistRoot = Join-Path $VS 'VC\Redist\MSVC'
# MSVC redist roots may also contain the nonnumeric v143 alias.
$CRT = @(Get-ChildItem -LiteralPath $RedistRoot -Directory |
    Where-Object { $_.Name -match '^\d+\.\d+(\.\d+){0,2}$' } |
    Sort-Object { [version]$_.Name } -Descending | ForEach-Object {
        $D = Join-Path $_.FullName 'x64\Microsoft.VC143.CRT'
        if (Test-Path -LiteralPath $D -PathType Container) { $D }
    }) | Select-Object -First 1
if (-not $CRT) {
    $Alias = Join-Path $RedistRoot 'v143\x64\Microsoft.VC143.CRT'
    if (Test-Path -LiteralPath $Alias -PathType Container) { $CRT = $Alias }
}
if (-not $CRT) { throw 'App-local VC143 runtime files not found.' }
Get-ChildItem -LiteralPath $CRT -File -Filter '*.dll' | Copy-Item -Destination $Bundle

$Platforms = Join-Path $Bundle 'platforms'
Require-File (Join-Path $Platforms 'qwindows.dll')
# Offscreen smoke test is intentional (headless Windows CI).
$Offscreen = Join-Path $QtRoot 'plugins\platforms\qoffscreen.dll'
Require-File $Offscreen
Copy-Item -LiteralPath $Offscreen -Destination $Platforms -Force
Require-File (Join-Path $Bundle 'Qt6Widgets.dll')
Require-File (Join-Path $Bundle 'Qt6Core.dll')
Require-File (Join-Path $Bundle 'vcruntime140.dll')
Require-File (Join-Path $Bundle 'msvcp140.dll')

# Package the existing reviewed protocol client as an app-local executable.
# CI installs the pinned PyInstaller version beforehand.
$DiagnosticDist = Join-Path $Bundle 'diagnostics'
Invoke-Checked $Python @('-m','PyInstaller','--onedir','--console','--noupx','--name','primminer-testnet',
    '--paths',(Join-Path $Source 'tools'),'--distpath',$DiagnosticDist,
    '--workpath',(Join-Path $Build 'pyinstaller-work'),'--specpath',$Build,(Join-Path $Source 'tools\testnet_pilot.py'))
$Pilot = Join-Path $DiagnosticDist 'primminer-testnet\primminer-testnet.exe'
Require-File $Pilot

# Validate packaged helper against the independent local-pool fixture.
$SavedPilot = [Environment]::GetEnvironmentVariable('PRIMMINER_PILOT_EXE','Process')
try {
    $env:PRIMMINER_PILOT_EXE = $Pilot
    Invoke-Checked $Python @((Join-Path $Source 'tests\test_pilot.py'),
        (Join-Path $Bundle 'primminer-cli.exe'),'Tests.test_cli_tcp_probe_and_pilot')
    Invoke-Checked $Python @((Join-Path $Source 'tests\test_gpu_mock_pool.py'),
        (Join-Path $Bundle 'primminer-cli.exe'),'Tests.test_reject_public_options_and_invalid_index')
    Invoke-Checked $Python @((Join-Path $Source 'tests\test_gpu_pilot.py'),
        (Join-Path $Bundle 'primminer-cli.exe'),'Tests.test_packaged_bounds')
} finally {
    [Environment]::SetEnvironmentVariable('PRIMMINER_PILOT_EXE',$SavedPilot,'Process')
}

# Validate the installed folder with developer PATH and Qt environment removed.
$Names = @('PATH','QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QTDIR','QT_QPA_PLATFORM')
$Saved = @{}
foreach ($Name in $Names) { $Saved[$Name] = [Environment]::GetEnvironmentVariable($Name,'Process') }
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($Name in $Names | Where-Object { $_ -ne 'PATH' }) { Remove-Item -Path "Env:$Name" -ErrorAction SilentlyContinue }
    Invoke-Checked (Join-Path $Bundle 'primminer-cli.exe') @('benchmark')
    $Process = Start-Process -FilePath (Join-Path $Bundle 'PrimMiner.exe') -ArgumentList '--smoke-test','-platform','offscreen' -WorkingDirectory $Bundle -PassThru
    if (-not $Process.WaitForExit(45000)) { $Process.Kill(); throw 'Packaged GUI smoke test timed out.' }
    if ($Process.ExitCode -ne 0) { throw "Packaged GUI smoke test failed (exit $($Process.ExitCode))." }
    $Process = Start-Process -FilePath (Join-Path $Bundle 'PrimMiner.exe') -ArgumentList '--testnet-ui-smoke-test','-platform','offscreen' -WorkingDirectory $Bundle -PassThru
    if (-not $Process.WaitForExit(45000)) { $Process.Kill(); throw 'Testnet UI smoke test timed out.' }
    if ($Process.ExitCode -ne 0) { throw "Testnet UI smoke test failed (exit $($Process.ExitCode))." }
    Invoke-Checked (Join-Path $Bundle 'primminer-cli.exe') @('cpu-test','1','2','10000')
    $Process = Start-Process -FilePath (Join-Path $Bundle 'PrimMiner.exe') -ArgumentList '--cpu-session-smoke-test','-platform','offscreen' -WorkingDirectory $Bundle -PassThru
    if (-not $Process.WaitForExit(45000)) { $Process.Kill(); throw 'CPU session UI smoke test timed out.' }
    if ($Process.ExitCode -ne 0) { throw "CPU session UI smoke test failed (exit $($Process.ExitCode))." }
    $Process = Start-Process -FilePath (Join-Path $Bundle 'PrimMiner.exe') -ArgumentList '--hardware-ui-smoke-test','-platform','offscreen' -WorkingDirectory $Bundle -PassThru
    if (-not $Process.WaitForExit(45000)) { $Process.Kill(); throw 'Hardware UI smoke test timed out.' }
    if ($Process.ExitCode -ne 0) { throw "Hardware UI smoke test failed (exit $($Process.ExitCode))." }


} finally {
    foreach ($Name in $Names) { [Environment]::SetEnvironmentVariable($Name,$Saved[$Name],'Process') }
}
$Notices = Join-Path $Bundle 'notices'
New-Item -ItemType Directory -Path $Notices | Out-Null
Copy-Item -LiteralPath (Join-Path $Source 'third_party\HS-MINER-LICENSE') -Destination $Notices
Copy-Item -LiteralPath (Join-Path $Source 'docs\PUBLISHER_AND_LICENSING.md') -Destination $Notices
$OpenSSLNotice = Join-Path $VcpkgRoot 'installed\x64-windows\share\openssl\copyright'
Require-File $OpenSSLNotice
Copy-Item -LiteralPath $OpenSSLNotice -Destination (Join-Path $Notices 'OpenSSL-copyright.txt')
$QtLicenses = Join-Path $QtRoot 'LICENSES'
if (Test-Path -LiteralPath $QtLicenses -PathType Container) {
    Copy-Item -LiteralPath $QtLicenses -Destination (Join-Path $Notices 'Qt-LICENSES') -Recurse
}
# Include available Python and PyInstaller notices; publication remains pending review.
$PythonRoot = (& $Python -c 'import sys; print(sys.base_prefix)' | Select-Object -First 1)
$PythonLicense = Join-Path $PythonRoot 'LICENSE.txt'
if (Test-Path -LiteralPath $PythonLicense -PathType Leaf) {
    Copy-Item -LiteralPath $PythonLicense -Destination (Join-Path $Notices 'Python-LICENSE.txt')
}
$PyInstallerNotices = @(& $Python -c "import importlib.metadata as m; d=m.distribution('pyinstaller'); print(*[str(d.locate_file(f)) for f in d.files if 'license' in f.name.lower() or 'copying' in f.name.lower()], sep=chr(10))")
$Index = 0
foreach ($Notice in $PyInstallerNotices) {
    if ($Notice -and (Test-Path -LiteralPath $Notice -PathType Leaf)) {
        $Index++
        Copy-Item -LiteralPath $Notice -Destination (Join-Path $Notices "PyInstaller-$Index-$(Split-Path -Leaf $Notice)")
    }
}
Copy-Item -LiteralPath (Join-Path $Source 'scripts\Run-GPU-Mock-Pool.cmd') -Destination $Bundle
Copy-Item -LiteralPath (Join-Path $Source 'scripts\Run-GPU-Variable-Pilot.cmd') -Destination $Bundle
Copy-Item -LiteralPath (Join-Path $Source 'docs\PORTABLE_README.txt') -Destination (Join-Path $Bundle 'START_HERE.txt')
@('CPU proof-of-work, exact GPU kernel CPU-shim reference fixtures, hardware counter and multi-device inventory fixtures, and localhost protocol tests passed.',
  'Experimental GPU self-check, bounded benchmark, telemetry guard, adaptive dispatch policy, both diagnostic-budget fixtures and eight-worker verifier and fixed target-flag CPU-shim fixtures included; no physical GPU execution or mining performed by Windows CI.',
  'Packaged Hardware page verified start-disabled benchmark controls, CPU thermal parser fixtures, target-search control disabled before discovery and local OpenCL inventory query; no GPU calculation or network discovery. CPU thermal source availability is not certified by CI.',
  'Packaged CPU CLI benchmark and bounded parallel test passed.',
  'Packaged GUI CPU session started explicitly, measured completed hashes, stopped and reset Start/Stop controls.',
  'Packaged Qt GUI offscreen startup and CPU benchmark passed.',
  'Mock-pool CPU surrogate verified stale-job discard, accepted/rejected/unknown acknowledgements, no retries; packaged mock helper rejected invalid index and external endpoint/payout options. No physical GPU mock execution in CI.',
  'Variable-job pilot CPU surrogate passed bounded range, stale job/difficulty and acknowledgement fixtures; packaged helper rejects invalid options. Physical GPU validation pending.',
  'Packaged protocol helper subscribed and submitted one independently checked fixture share on localhost.',
  'CPU pilot regression tests cover strict boolean acknowledgement, unknown response, no retry, timeout/overdue scans, duplicate JSON members and nesting limits; no real pool used.',
  'All four published connection presets and a custom CPU preset verified offline; network actions inactive at startup.',
  'Packaged diagnostic helper --help launched offline; mock-pool authorization used empty password.',
  'No public testnet connection or Windows desktop visual inspection was performed.',
  'Unsigned internal development build; formal distribution license review pending.') |
  Set-Content -LiteralPath (Join-Path $Bundle 'VALIDATION.txt') -Encoding UTF8

Compress-Archive -Path $Bundle -DestinationPath $Archive -CompressionLevel Optimal
$Hash = (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant()
"$Hash  $(Split-Path -Leaf $Archive)" | Set-Content -LiteralPath "$Archive.sha256" -Encoding ASCII
Write-Host "Built and verified (offline): $Archive"
