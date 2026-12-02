param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$Configuration = 'Release',
    [switch]$SkipTests,
    [switch]$EnableIPO = $true,
    [switch]$GpuSplit,
    [string]$FFmpegRoot = $env:FFMPEG_ROOT,
    [string]$AssetDirectory = '',
    [ValidateRange(1, 2147483647)]
    [int]$Jobs = [Math]::Min(4, [Environment]::ProcessorCount)
)
$ErrorActionPreference = 'Stop'
if (!$PSBoundParameters.ContainsKey('Jobs') -and $env:CMAKE_BUILD_PARALLEL_LEVEL) {
    $Jobs = $env:CMAKE_BUILD_PARALLEL_LEVEL
}
$projectRoot = $PSScriptRoot
$sourceRoot = $projectRoot
$buildRoot = Join-Path $projectRoot $(if ($GpuSplit) { 'build-gpu-experiment' } else { 'build' })
$cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmakeCommand) { $cmake = $cmakeCommand.Source }
else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'CMake not found; install Visual Studio C++ and CMake tools.' }
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cmake = Join-Path $vs 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
}
# A source-only checkout can build and run checks without local game data.
# Always set the cache value, including empty, to clear a previous asset path.
if ($AssetDirectory -and (Test-Path -LiteralPath $AssetDirectory -PathType Container)) {
    $AssetDirectory = (Resolve-Path -LiteralPath $AssetDirectory).Path
} elseif ($PSBoundParameters.ContainsKey('AssetDirectory') -and $AssetDirectory) {
    throw "Asset directory does not exist: $AssetDirectory"
} else {
    $AssetDirectory = ''
}
if ($AssetDirectory) {
    $bezelDirectory = Join-Path $AssetDirectory 'frontal'
    $bezelDestination = Join-Path $bezelDirectory 'frontal-hd.bmp'
    if (!(Test-Path -LiteralPath $bezelDestination)) {
        New-Item -ItemType Directory -Force -Path $bezelDirectory | Out-Null
        Copy-Item -LiteralPath (Join-Path $projectRoot 'artwork/frontal-hd.bmp') -Destination $bezelDestination
    }
}
if ($FFmpegRoot) {
    & $cmake -S $sourceRoot -B $buildRoot "-DSTARRIDER_ASSETS=$AssetDirectory" "-DFFMPEG_ROOT=$FFmpegRoot" "-DSTARRIDER_ENABLE_IPO=$($EnableIPO.IsPresent)" "-DSTARRIDER_GPU_SPLIT=$($GpuSplit.IsPresent)"
} else {
    & $cmake -S $sourceRoot -B $buildRoot "-DSTARRIDER_ASSETS=$AssetDirectory" "-DSTARRIDER_ENABLE_IPO=$($EnableIPO.IsPresent)" "-DSTARRIDER_GPU_SPLIT=$($GpuSplit.IsPresent)"
}
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
& $cmake --build $buildRoot --parallel $Jobs --config $Configuration
if ($LASTEXITCODE) { throw 'Build failed' }
if ($Configuration -eq 'Debug') {
    & $cmake --build $buildRoot --parallel $Jobs --config Debug --target starrider_diagnostics
    if ($LASTEXITCODE) { throw 'Debug diagnostics build failed' }
}
if (!$SkipTests) {
    & (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $buildRoot -C $Configuration --output-on-failure
    if ($LASTEXITCODE) { throw 'CTest failed' }
}
