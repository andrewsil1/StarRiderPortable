param(
    [string]$AssetDirectory = '',
    [string]$ConfigFile,
    [string[]]$Options = @(),
    [switch]$NoInhibition,
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
$useAssetArgument = !$ConfigFile -or $PSBoundParameters.ContainsKey('AssetDirectory')
if ($useAssetArgument -and !(Test-Path -LiteralPath $AssetDirectory -PathType Container)) {
    throw 'Game assets are required. Supply -AssetDirectory or a config file; see README.md.'
}
if ($useAssetArgument) { $AssetDirectory = (Resolve-Path -LiteralPath $AssetDirectory).Path }
if ($ConfigFile) { $ConfigFile = (Resolve-Path -LiteralPath $ConfigFile).Path }
if ($NoInhibition) { $Configuration = 'Debug' }
$executable = Join-Path $PSScriptRoot "build/$Configuration/starrider.exe"
if (!(Test-Path -LiteralPath $executable)) { throw 'Run Build-StarRider.ps1 first.' }
$gameArguments = @()
if ($ConfigFile) { $gameArguments += @('--config', $ConfigFile) }
if ($useAssetArgument) { $gameArguments += $AssetDirectory }
if ($NoInhibition) { $gameArguments += '--no-inhibition' }
$gameArguments += $Options
& $executable @gameArguments
exit $LASTEXITCODE
