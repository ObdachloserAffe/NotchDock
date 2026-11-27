[CmdletBinding()]
param(
    [string]$IsccPath,
    [switch]$KeepBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$source = Join-Path $root 'IslandOverlay-Milestone1/IslandOverlay'

function Find-Executable {
    param([string]$Name, [string[]]$Candidates)
    $onPath = Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($onPath) { return $onPath.Source }
    foreach ($candidate in $Candidates) {
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return (Resolve-Path -LiteralPath $candidate).Path }
    }
}

if ($IsccPath) {
    $iscc = (Resolve-Path -LiteralPath $IsccPath).Path
} else {
    $iscc = Find-Executable 'ISCC.exe' @(
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
    )
}
if (!$iscc -or !(Test-Path -LiteralPath $iscc -PathType Leaf)) {
    throw 'ISCC.exe fehlt. Installiere Inno Setup 6.3 oder neuer und gib bei Bedarf -IsccPath an. https://jrsoftware.org/isdl.php'
}

$cmake = Find-Executable 'cmake.exe' @()
if (!$cmake) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere -PathType Leaf) {
        $vs = & $vswhere -latest -products '*' -version '[17.0,18.0)' -property installationPath
        if ($vs) {
            $cmake = Find-Executable 'cmake.exe' @(
                (Join-Path $vs 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')
            )
        }
    }
}
if (!$cmake) { throw 'CMake fehlt. Nutze die VS 2022 Developer PowerShell oder installiere die C++-CMake-Tools.' }

$work = Join-Path $source ('build-installer-' + [guid]::NewGuid().ToString('N'))
$build = Join-Path $work 'cmake'
$stage = Join-Path $work 'stage'
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Path $stage | Out-Null

try {
    & $cmake -S $source -B $build -G 'Visual Studio 17 2022' -A x64 -DNOTCHDOCK_STATIC_RUNTIME=ON
    if ($LASTEXITCODE) { throw "CMake-Konfiguration fehlgeschlagen ($LASTEXITCODE)." }
    & $cmake --build $build --config Release --parallel
    if ($LASTEXITCODE) { throw "x64-Release-Build fehlgeschlagen ($LASTEXITCODE)." }

    $release = Join-Path $build 'Release'
    $exe = Join-Path $release 'NotchDock.exe'
    if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Release-Datei fehlt ($exe)." }
    $extra = @(Get-ChildItem -LiteralPath $release -Force | Where-Object {
        $_.Name -ne 'NotchDock.exe' -and ($_.PSIsContainer -or $_.Extension -ne '.pdb')
    })
    if ($extra.Count) { throw "Unerwartete Release-Dateien. Paketliste prüfen: $($extra.Name -join ', ')." }

    $linker = Select-String -LiteralPath (Join-Path $build 'CMakeCache.txt') -Pattern '^CMAKE_LINKER:FILEPATH=(.+)$'
    if (!$linker) { throw 'MSVC-Linker für die Importprüfung fehlt im CMake-Cache.' }
    $dumpbin = Join-Path (Split-Path -Parent $linker.Matches[0].Groups[1].Value) 'dumpbin.exe'
    $headers = & $dumpbin /headers $exe
    if ($LASTEXITCODE -or !($headers -match '\b8664 machine\b')) { throw 'NotchDock.exe ist keine x64-PE-Datei.' }
    $imports = & $dumpbin /dependents $exe
    if ($LASTEXITCODE) { throw 'PE-Importprüfung fehlgeschlagen.' }
    $dynamic = $imports -match '^\s*(?:VCRUNTIME|MSVCP|MSVCR|CONCRT|UCRTBASE|api-ms-win-crt-)\S*\.dll\s*$'
    if ($dynamic) { throw "Dynamische Runtime-Importe trotz /MT: $($dynamic.Trim() -join ', ')." }
    Write-Host 'PE geprüft: x64, keine dynamischen MSVC-/UCRT-Importe.'

    $version = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion
    if ($version -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw "Ungültige PE-Produktversion ($version)." }
    Copy-Item -LiteralPath $exe -Destination $stage
    New-Item -ItemType Directory -Path $dist -Force | Out-Null
    & $iscc "/DPayloadDir=$stage" "/DOutputPath=$dist" (Join-Path $root 'installer/NotchDock.iss')
    if ($LASTEXITCODE) { throw "Inno Setup fehlgeschlagen ($LASTEXITCODE)." }

    $setup = Join-Path $dist "NotchDock-Setup-$version-x64.exe"
    if (!(Test-Path -LiteralPath $setup -PathType Leaf)) { throw "Setup-Datei fehlt ($setup)." }
    Write-Host "Setup: $setup"
    Write-Host "SHA-256: $((Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash)"
    Write-Host 'Optionale Authenticode-Signierung mit signtool ist in README.md beschrieben.'
} finally {
    if (!$KeepBuild) {
        $resolved = (Resolve-Path -LiteralPath $work).Path
        if ((Split-Path -Parent $resolved) -eq (Resolve-Path -LiteralPath $source).Path -and
            (Split-Path -Leaf $resolved) -match '^build-installer-[0-9a-f]{32}$') {
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}
