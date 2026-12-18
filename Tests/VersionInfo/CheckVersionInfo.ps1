# CheckVersionInfo.ps1 -Binary <plug-in binary> -Expected <file>
#
# Compares the VERSIONINFO Windows reads from Binary (Get-Item's VersionInfo)
# with Expected: UTF-8 lines of <property>=<value>, each a FileVersionInfo
# property, compared case-sensitively. Exits 1 on any difference.
param(
    [Parameter(Mandatory = $true)][string]$Binary,
    [Parameter(Mandatory = $true)][string]$Expected)

$info = (Get-Item -LiteralPath $Binary).VersionInfo
$failed = $false

foreach ($line in Get-Content -LiteralPath $Expected -Encoding UTF8)
{
    if ($line -eq '') { continue }

    $key, $value = $line -split '=', 2
    $actual = "$($info.$key)"

    if ($actual -cne $value)
    {
        Write-Output "$key is '$actual', expected '$value'"
        $failed = $true
    }
}

if ($failed) { exit 1 }

Write-Output "$Binary`: VersionInfo as expected"
