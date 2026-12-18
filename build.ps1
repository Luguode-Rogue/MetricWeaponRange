$ErrorActionPreference='Stop'
$PSNativeCommandUseErrorActionPreference=$true
Push-Location $PSScriptRoot
try {
    xmake f -y -p windows -a x64 -m releasedbg --runtimes=MT
    xmake -y -j 8 MetricWeaponRange
    # Keep commonlib source diagnostics relative, without shifting offsets.
    $dll = Join-Path $PSScriptRoot 'dist/F4SE/Plugins/MetricWeaponRange.dll'
    $image = [IO.File]::ReadAllBytes($dll)
    $prefix = [Text.Encoding]::UTF8.GetBytes("$PSScriptRoot\")
    $latin = [Text.Encoding]::Latin1
    $path = $latin.GetString($prefix) + 'vendor\commonlibf4\include\F4SE/Interfaces.h' + [char]0
    $pos = $latin.GetString($image).IndexOf($path,[StringComparison]::Ordinal)
    if ($pos -ge 0) {
        [Text.Encoding]::ASCII.GetBytes('MetricWeaponRange/'.PadRight($prefix.Length,'/')).CopyTo($image,$pos)
        [IO.File]::WriteAllBytes($dll,$image)
    }
    Get-FileHash 'dist/F4SE/Plugins/MetricWeaponRange.dll'
} finally { Pop-Location }
