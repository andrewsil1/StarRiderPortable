param(
    [string]$AssetDirectory = '',
    [string]$ConfigFile,
    [string[]]$Options = @(),
    [ValidateSet('Debug', 'Release')]
    [string]$Configuration = 'Release'
)
$ErrorActionPreference = 'Stop'
$executable = Join-Path $PSScriptRoot "build/$Configuration/starrider.exe"
# Help is independent of asset/config availability and never starts emulation.
if (($Options -ccontains '--help') -or ($Options -ccontains '-h') -or
    ($Options -ccontains '/?') -or ($Options -ccontains '--help=on')) {
    if (!(Test-Path -LiteralPath $executable)) { throw 'Run Build-StarRider.ps1 first.' }
    & $executable '--help'
    exit $LASTEXITCODE
}
$useAssetArgument = !$ConfigFile -or $PSBoundParameters.ContainsKey('AssetDirectory')
if ($useAssetArgument) {
    if ([string]::IsNullOrWhiteSpace($AssetDirectory)) {
        throw 'Game assets are required. Supply -AssetDirectory or a config file; see README.md.'
    }
    if (!(Test-Path -LiteralPath $AssetDirectory -PathType Container)) {
        throw "Asset directory does not exist or is not a directory: '$AssetDirectory'. Check -AssetDirectory; see README.md."
    }
}
if ($useAssetArgument) { $AssetDirectory = (Resolve-Path -LiteralPath $AssetDirectory).Path }
if ($ConfigFile) { $ConfigFile = (Resolve-Path -LiteralPath $ConfigFile).Path }
if (!(Test-Path -LiteralPath $executable)) { throw 'Run Build-StarRider.ps1 first.' }
$gameArguments = @()
if ($ConfigFile) { $gameArguments += @('--config', $ConfigFile) }
if ($useAssetArgument) { $gameArguments += $AssetDirectory }
$gameArguments += $Options
& $executable @gameArguments
exit $LASTEXITCODE
