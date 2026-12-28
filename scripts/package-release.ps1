param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][ValidatePattern('^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z]+([.-][0-9A-Za-z]+)*)?$')][string]$Version,
    [Parameter(Mandatory)][string]$QtRoot
)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$qt = (Resolve-Path -LiteralPath $QtRoot).Path
$cache = Join-Path $build 'CMakeCache.txt'
$compilerEntry = Select-String -LiteralPath $cache -Pattern '^CMAKE_CXX_COMPILER:[^=]+=(.+)$' | Select-Object -First 1
if (!$compilerEntry) { throw "CMake compiler not recorded in $cache" }
$compiler = $compilerEntry.Matches[0].Groups[1].Value
if (!(Test-Path -LiteralPath $compiler -PathType Leaf)) { throw "Configured compiler unavailable: $compiler" }
$compilerBin = Split-Path -Parent $compiler
Write-Host "Packaging compiler: $compiler"
$output = [IO.Path]::GetFullPath($OutputDirectory)
$name = "DiskMan-$Version-windows-x64"
$stage = Join-Path $output $name
$zip = Join-Path $output "$name.zip"
$checksum = "$zip.sha256"
$smoke = Join-Path $output "$name-smoke"

# Do not overwrite existing packages or deploy into the build tree.
foreach ($path in @($stage, $zip, $checksum, $smoke)) {
    if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
}
New-Item -ItemType Directory -Path $stage, $smoke -Force | Out-Null
foreach ($exe in @('DiskMan.exe', 'diskman-cli.exe')) {
    Copy-Item -LiteralPath (Join-Path $build $exe) -Destination $stage
}

# Deploy into the isolated portable directory, including Qt Quick imports.
$deploy = Join-Path $qt 'bin\windeployqt.exe'
$originalPath = $env:PATH
try {
    $env:PATH = "$compilerBin;$(Join-Path $qt 'bin');$originalPath"
    & $deploy --release --compiler-runtime --qmldir (Join-Path $project 'ui\qml') (Join-Path $stage 'DiskMan.exe')
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed: $LASTEXITCODE" }
} finally { $env:PATH = $originalPath }

# The CLI links its MinGW runtime statically. The desktop app must use the
# exact dynamic runtime of the compiler selected by CMake, not another g++ on PATH.
foreach ($dll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    Copy-Item -LiteralPath (Join-Path $compilerBin $dll) -Destination $stage -Force
}
if (Test-Path -LiteralPath (Join-Path $compilerBin 'libatomic-1.dll')) {
    Copy-Item -LiteralPath (Join-Path $compilerBin 'libatomic-1.dll') -Destination $stage -Force
}

# Include the offscreen plugin to let CI exercise the deployed QML without a display.
Copy-Item -LiteralPath (Join-Path $qt 'plugins\platforms\qoffscreen.dll') -Destination (Join-Path $stage 'platforms') -Force
foreach ($required in @('Qt6Core.dll', 'Qt6Quick.dll', 'Qt6Qml.dll', 'platforms\qwindows.dll', 'platforms\qoffscreen.dll', 'qml\QtQuick\qmldir', 'qml\QtQuick\Controls\qmldir')) {
    if (!(Test-Path -LiteralPath (Join-Path $stage $required) -PathType Leaf)) {
        throw "Missing deployed dependency: $required"
    }
}

Copy-Item -LiteralPath (Join-Path $project 'README.md') -Destination $stage
$qtVersion = & (Join-Path $qt 'bin\qmake.exe') -query QT_VERSION
if ($LASTEXITCODE -ne 0) { throw 'Could not identify Qt version' }
@"
DiskMan $Version - Windows x64 portable release

Extract the entire ZIP and run DiskMan.exe. No Qt installation is required.
diskman-cli.exe --scan <directory> is the command-line scanner.
The scanner is read-only; cleanup requires separately choosing and confirming items.
This package is not code-signed.

Third-party runtime: Qt $qtVersion and MinGW-w64/GCC.
Qt licensing information: https://www.qt.io/licensing/
Qt source archives: https://download.qt.io/archive/qt/
MinGW-w64: https://www.mingw-w64.org/
GCC: https://gcc.gnu.org/
"@ | Set-Content -LiteralPath (Join-Path $stage 'RELEASE.txt') -Encoding utf8

# Test the packaged binaries with Qt/MinGW SDK paths removed. The fixture is
# disposable and outside the archive; neither command performs cleanup.
$fixture = Join-Path $smoke 'fixture'
New-Item -ItemType Directory -Path $fixture | Out-Null
[IO.File]::WriteAllBytes((Join-Path $fixture 'sample.bin'), [byte[]](1, 2, 3, 4))

function Invoke-PackagedSmoke {
    param([string]$Executable, [string[]]$Arguments, [string]$LogName)
    $stdout = Join-Path $smoke "$LogName.stdout.log"
    $stderr = Join-Path $smoke "$LogName.stderr.log"
    $exe = Join-Path $stage $Executable
    Write-Host "Starting packaged $Executable ($($Arguments -join ' '))"
    $process = Start-Process -FilePath $exe -ArgumentList $Arguments -WorkingDirectory $stage `
        -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr -PassThru
    if (!$process.WaitForExit(30000)) {
        $process.Kill()
        $process.WaitForExit()
        Get-Content -LiteralPath $stdout, $stderr | Write-Host
        throw "Packaged $Executable timed out"
    }
    $code = $process.ExitCode
    $hex = '0x{0:X8}' -f [int]$code
    $outputLines = @(Get-Content -LiteralPath $stdout)
    Write-Host "--- $Executable stdout ---"
    $outputLines | Write-Host
    Write-Host "--- $Executable stderr ---"
    Get-Content -LiteralPath $stderr | Write-Host
    Write-Host "Packaged $Executable exit: $code ($hex)"
    if ($code -ne 0) {
        $hint = switch ($hex) {
            '0xC0000135' { ' (missing DLL)' }
            '0xC0000139' { ' (missing DLL entry point / runtime mismatch)' }
            '0xC000007B' { ' (invalid binary architecture or image)' }
            default { '' }
        }
        throw "Packaged $Executable failed: $code ($hex)$hint"
    }
    return $outputLines
}
$variables = @('PATH', 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QUICK_BACKEND', 'QT_QPA_PLATFORM', 'QT_FORCE_STDERR_LOGGING')
$old = @{}
foreach ($variable in $variables) { $old[$variable] = [Environment]::GetEnvironmentVariable($variable, 'Process') }
try {
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($variable in @('QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH')) {
        [Environment]::SetEnvironmentVariable($variable, $null, 'Process')
    }
    $env:QT_QPA_PLATFORM = 'offscreen'
    $env:QT_QUICK_BACKEND = 'software'
    $env:QT_FORCE_STDERR_LOGGING = '1'
    $result = @(Invoke-PackagedSmoke -Executable 'diskman-cli.exe' -Arguments @('--scan', ('"' + $fixture + '"')) -LogName 'cli')
    foreach ($expected in @('Logical bytes: 4', 'Files: 1', 'Errors: 0')) {
        if ($result -notcontains $expected) { throw "Packaged CLI smoke: missing expected output '$expected'" }
    }
    $null = Invoke-PackagedSmoke -Executable 'DiskMan.exe' -Arguments @('--mft-smoke', ('"' + $fixture + '"')) -LogName 'desktop'
} finally {
    foreach ($variable in $variables) { [Environment]::SetEnvironmentVariable($variable, $old[$variable], 'Process') }
}

# Keep the package self-contained and make verification platform-independent.
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)
$hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $name.zip" | Set-Content -LiteralPath $checksum -Encoding ascii
Write-Host "Package: $zip"
Write-Host "SHA-256: $hash"
