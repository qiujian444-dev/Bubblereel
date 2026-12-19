param(
    [Parameter(Mandatory = $true)]
    [string]$Exe
)

# Publish an already-built executable into release/ under its versioned,
# ASCII-safe download name. This script never rebuilds the executable.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$source = (Resolve-Path -LiteralPath $Exe).Path
if (-not (Test-Path -LiteralPath $source -PathType Leaf)) { throw "Executable not found: $source" }

$manifestPath = Join-Path $root 'src\app.manifest'
$manifest = [IO.File]::ReadAllText($manifestPath, [Text.Encoding]::UTF8)
$match = [regex]::Match($manifest, '<assemblyIdentity\s+version="(\d+\.\d+\.\d+)\.\d+"')
if (-not $match.Success) { throw 'Cannot read the x.y.z version from src/app.manifest' }
$version = $match.Groups[1].Value

$releaseDir = Join-Path $root 'release'
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
$name = "Bubblereel-v$version-windows-x64.exe"
$target = Join-Path $releaseDir $name
$temp = Join-Path $releaseDir ($name + '.tmp')
$sourceHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $source).Hash

try {
    Copy-Item -LiteralPath $source -Destination $temp -Force
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $temp).Hash -ne $sourceHash) { throw 'Copy verification failed: SHA-256 differs from the built exe' }
    Move-Item -LiteralPath $temp -Destination $target -Force
} finally {
    if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Force }
}

$artifact = Get-Item -LiteralPath $target
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $artifact.FullName).Hash
if ($hash -ne $sourceHash) { throw 'Published file SHA-256 differs from the built exe' }

# SHA256SUMS.txt lists every versioned release exe in this directory.
$exes = @(Get-ChildItem -LiteralPath $releaseDir -Filter 'Bubblereel-*.exe' -File | Sort-Object Name)
$lines = @($exes | ForEach-Object { '{0} *{1}' -f (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash, $_.Name })
$ascii = New-Object System.Text.ASCIIEncoding
[IO.File]::WriteAllLines((Join-Path $releaseDir 'SHA256SUMS.txt'), [string[]]$lines, $ascii)

Write-Host ("Published: {0} ({1:N0} bytes, {2:N2} MiB)" -f $artifact.FullName, $artifact.Length, ($artifact.Length / 1MB)) -ForegroundColor Green
Write-Host ("SHA-256:   {0}" -f $hash)
Write-Host "Checksums: release\SHA256SUMS.txt"
