param(
    [string]$GameRoot = "",
    [switch]$ExternalOnly
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$outExe     = Join-Path $PSScriptRoot "Tsukihime_ITA_Installer.exe"
$bundleFile = Join-Path $PSScriptRoot "payload_bundle.bin"

$root = $null
foreach ($c in @(
    $GameRoot,
    (Join-Path (Split-Path $PSScriptRoot -Parent) "Tsukihime-win-x64"),
    (Split-Path $PSScriptRoot -Parent),
    $PSScriptRoot
)) {
    if ($c -and (Test-Path -LiteralPath (Join-Path $c "resources\www\assets\it\index.json"))) {
        $root = $c
        break
    }
}

if (-not $root) {
    throw "Cartella Tsukihime con resources\www\assets\it\index.json non trovata. Passala con: .\build.ps1 -GameRoot 'C:\percorso\Tsukihime-win-x64'"
}

$wwwDir  = Join-Path $root "resources\www"
$itDir   = Join-Path $wwwDir "assets\it"
$idxPath = Join-Path $itDir "index.json"

Write-Host "[INFO] Sorgente patch rilevata in: $root" -ForegroundColor Cyan

$idx = Get-Content -LiteralPath $idxPath -Raw -Encoding UTF8 | ConvertFrom-Json
if (-not $idx.files -or $idx.files.Count -eq 0) {
    throw "assets\it\index.json non contiene file validi."
}

$entries = New-Object System.Collections.Generic.List[object]
$seen    = New-Object System.Collections.Generic.HashSet[string]

function Add-BundleEntry {
    param([string]$relPath, [string]$fullPath)
    $norm = ($relPath -replace '\\', '/').TrimStart('/')
    if ($seen.Contains($norm)) { return }
    if (-not (Test-Path -LiteralPath $fullPath -PathType Leaf)) {
        throw "File mancante per il pacchetto: $fullPath"
    }
    [void]$seen.Add($norm)
    $entries.Add([PSCustomObject]@{ Rel = $norm; Full = $fullPath })
}

# Esclude il video del prologo dall'installer (mantiene subs/prologue.json)
$excludeItFiles = @("movie/prologue.mp4")
$keptItFiles = @()
foreach ($f in $idx.files) {
    $fNorm = ($f -replace '\\', '/').TrimStart('/')
    if ($excludeItFiles -contains $fNorm) {
        Write-Host "[SKIP] Escluso dal pacchetto: assets/it/$fNorm" -ForegroundColor Yellow
        continue
    }
    $keptItFiles += $fNorm
}
$tmpIdxPath = Join-Path $env:TEMP "tsukihime_it_index_bundle.json"
$idxCopy = [ordered]@{}
foreach ($p in $idx.PSObject.Properties) { $idxCopy[$p.Name] = $p.Value }
$idxCopy["files"] = @($keptItFiles)
[System.IO.File]::WriteAllText($tmpIdxPath, ($idxCopy | ConvertTo-Json -Depth 10 -Compress), [System.Text.UTF8Encoding]::new($false))
Add-BundleEntry "assets/it/index.json" $tmpIdxPath
foreach ($fNorm in $keptItFiles) {
    $full  = Join-Path $itDir ($fNorm -replace '/', '\')
    Add-BundleEntry "assets/it/$fNorm" $full
}

$jsFiles = @(
    "js/chapters.js",
    "js/confart.js",
    "js/sitewords-table.js",
    "js/sitewords.js",
    "js/ui.js",
    "js/words.js"
)
foreach ($jf in $jsFiles) {
    $full = Join-Path $wwwDir ($jf -replace '/', '\')
    Add-BundleEntry $jf $full
}

Write-Host "[PACK] Creazione pacchetto con $($entries.Count) file..." -ForegroundColor Cyan
$fs = [System.IO.File]::Create($bundleFile)
$bw = New-Object System.IO.BinaryWriter($fs)
try {
    $magic = [System.Text.Encoding]::ASCII.GetBytes("TSUKIPK1")
    $bw.Write($magic)
    $bw.Write([uint32]$entries.Count)
    foreach ($e in $entries) {
        $pathBytes = [System.Text.Encoding]::UTF8.GetBytes($e.Rel)
        $dataBytes = [System.IO.File]::ReadAllBytes($e.Full)
        $bw.Write([uint32]$pathBytes.Length)
        $bw.Write($pathBytes)
        $bw.Write([uint64]$dataBytes.Length)
        $bw.Write($dataBytes)
    }
} finally {
    $bw.Dispose()
    $fs.Dispose()
}

$bundleMB  = [math]::Round((Get-Item -LiteralPath $bundleFile).Length / 1MB, 2)
$embedFlag = -not $ExternalOnly
if ($embedFlag) {
    Write-Host "[INFO] Pacchetto pronto ($bundleMB MB, $($entries.Count) file): verra incorporato nell'EXE standalone." -ForegroundColor Cyan
} else {
    Write-Host "[INFO] Modalita leggera: payload_bundle.bin ($bundleMB MB) restera accanto all'EXE." -ForegroundColor Yellow
}

$gpp     = Get-Command g++ -ErrorAction SilentlyContinue
$windres = Get-Command windres -ErrorAction SilentlyContinue

if ($gpp -and $windres) {
    Write-Host "[BUILD] Rilevato MinGW-w64: $($gpp.Source)" -ForegroundColor Green
    $resObj = Join-Path $PSScriptRoot "resource.o"
    $rcArgs = @("resource.rc", "-O", "coff", "-o", $resObj)
    if ($embedFlag) { $rcArgs = @("-DEMBED_PAYLOAD") + $rcArgs }
    & windres @rcArgs
    if ($LASTEXITCODE -ne 0) { throw "windres fallito." }

    $gppArgs = @(
        "-std=c++17", "-O2", "-Wall", "-Wextra", "-mwindows",
        "-static", "-static-libgcc", "-static-libstdc++",
        "installer.cpp", $resObj, "-o", $outExe,
        "-luser32", "-lgdi32", "-lcomctl32", "-lole32", "-luuid", "-lshell32", "-ldwmapi"
    )
    # Il manifesto dell'app e' gia' incluso in resource.rc.
    $specs = & g++ -dumpspecs
    $endIndex = [array]::IndexOf($specs, '*endfile:')
    $defaultManifest = '%{!shared:%:if-exists(default-manifest.o%s)}'
    $customSpecs = $null
    if ($endIndex -ge 0 -and $specs[$endIndex+1].Contains($defaultManifest)) {
        $customSpecs = [IO.Path]::GetTempFileName()
        $endRule = $specs[$endIndex+1].Replace($defaultManifest, '')
        [IO.File]::WriteAllText($customSpecs, "*endfile:`n$endRule`n`n", [Text.Encoding]::ASCII)
        $gppArgs = @("-specs=$customSpecs") + $gppArgs
    }
    try {
        & g++ @gppArgs
    } finally {
        if ($customSpecs) { Remove-Item -LiteralPath $customSpecs }
    }
    if ($LASTEXITCODE -ne 0) { throw "g++ fallito." }

    Remove-Item -LiteralPath $resObj -ErrorAction SilentlyContinue
    if ($embedFlag -and (Test-Path -LiteralPath $bundleFile)) {
        Remove-Item -LiteralPath $bundleFile -ErrorAction SilentlyContinue
    }
    Write-Host "[OK] Installer compilato con successo: $outExe" -ForegroundColor Green
    explorer /select,$outExe
    exit 0
}

$cl = Get-Command cl.exe -ErrorAction SilentlyContinue
$rc = Get-Command rc.exe -ErrorAction SilentlyContinue

if ($cl -and $rc) {
    Write-Host "[BUILD] Rilevato MSVC: $($cl.Source)" -ForegroundColor Green
    $resFile = Join-Path $PSScriptRoot "resource.res"
    $rcArgs  = @("/nologo", "/fo", $resFile, "resource.rc")
    if ($embedFlag) { $rcArgs = @("/dEMBED_PAYLOAD") + $rcArgs }
    & rc.exe @rcArgs
    if ($LASTEXITCODE -ne 0) { throw "rc.exe fallito." }

    $clArgs = @(
        "/nologo", "/std:c++17", "/O2", "/EHsc", "/MT", "/W4", "/utf-8",
        "installer.cpp", $resFile, "/Fe:$outExe",
        "/link", "/SUBSYSTEM:WINDOWS",
        "user32.lib", "gdi32.lib", "comctl32.lib", "ole32.lib", "uuid.lib", "shell32.lib", "dwmapi.lib"
    )
    & cl.exe @clArgs
    if ($LASTEXITCODE -ne 0) { throw "cl.exe fallito." }

    Remove-Item -LiteralPath $resFile, "installer.obj" -ErrorAction SilentlyContinue
    if ($embedFlag -and (Test-Path -LiteralPath $bundleFile)) {
        Remove-Item -LiteralPath $bundleFile -ErrorAction SilentlyContinue
    }
    Write-Host "[OK] Installer compilato con successo: $outExe" -ForegroundColor Green
    explorer /select,$outExe
    exit 0
}

Write-Host "[ERRORE] Nessun compilatore C++ (g++ o cl.exe) trovato nel PATH." -ForegroundColor Red
exit 1
