param([Parameter(Mandatory)][string]$Sdk)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$Sdk = (Resolve-Path -LiteralPath $Sdk).Path
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio x64 C++ tools are required' }
$version = (Get-Content "$vs/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt" -Raw).Trim()
$tools = "$vs/VC/Tools/MSVC/$version/bin/Hostx64/x64"

foreach ($dll in 'avcodec-62.dll','avformat-62.dll','avutil-60.dll','swresample-6.dll','swscale-9.dll') {
    $name = ($dll -split '-')[0]
    $exports = @(& "$tools/dumpbin.exe" /nologo /exports "$Sdk/bin/$dll" | ForEach-Object {
        if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+(\S+)') { $Matches[1] }
    })
    if (!$exports.Count) { throw "No exports found in $dll" }
    $def = "$Sdk/lib/$name.def"
    [IO.File]::WriteAllLines($def, [string[]](@("LIBRARY $dll", 'EXPORTS') + $exports))
    & "$tools/lib.exe" /nologo /machine:x64 "/def:$def" "/out:$Sdk/lib/$name.lib"
    & "$tools/dumpbin.exe" /nologo /dependents "$Sdk/bin/$dll"
}
