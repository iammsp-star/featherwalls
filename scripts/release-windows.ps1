# Makes build\release\FeatherWall-VERSION-windows-x64.zip and its checksum. Run it in Windows
# PowerShell or PowerShell 7 from the main folder, with Blood 0.0.23 and Clang on PATH.
#   -Exe FILE   packs this featherwall.exe, for example the one that was measured, and builds none
param([string]$Exe = "")
$ErrorActionPreference = "Stop"

function Stop-IfFailed($what) { if ($LASTEXITCODE -ne 0) { throw "$what failed" } }
# The format of sha256sum: small letters, two spaces, the name, and a Unix line end.
function Write-Checksums($files, $to) {
    $lines = $files | ForEach-Object {
        (Get-FileHash -Algorithm SHA256 $_.FullName).Hash.ToLower() + "  " + $_.Name + "`n"
    }
    [IO.File]::WriteAllText($to, -join $lines)
}

$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$version = [regex]::Match((Get-Content -Raw package.blood), 'version: "([^"]+)"').Groups[1].Value
$name = "FeatherWall-$version-pre-alpha-windows-x64"
$out = Join-Path $root "build\release"
$folder = Join-Path $out $name
if (Test-Path $folder) { throw "$folder is already there. Remove it first" }
New-Item -ItemType Directory -Force $folder | Out-Null

if (-not $Exe) {
    $Exe = Join-Path $root "build\featherwall.exe"
    blood check; Stop-IfFailed "blood check"
    blood test; Stop-IfFailed "blood test"
    $env:BLOOD_CPU = "x86-64" # otherwise the program needs a processor with AVX2
    blood build featherwall.main -o $Exe; Stop-IfFailed "blood build"
}
Copy-Item $Exe (Join-Path $folder "featherwall.exe")
Copy-Item release\README.txt, release\THIRD-PARTY.txt $folder
Copy-Item LICENSE (Join-Path $folder "LICENSE.txt")

Write-Checksums (Get-ChildItem $folder -File | Sort-Object Name) (Join-Path $folder "SHA256SUMS.txt")
$zip = Join-Path $out "$name.zip"
Compress-Archive -Force -Path $folder -DestinationPath $zip
Write-Checksums @(Get-Item $zip) "$zip.sha256"
Get-Content "$zip.sha256"
