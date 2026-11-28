param(
    [string]$TextJson = "",
    [switch]$ExternalOnly
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$outExe = Join-Path $PSScriptRoot "Tsukihime_ITA_Installer.exe"
$payloadFile = Join-Path $PSScriptRoot "payload_text.json"

# 1. Cerca automaticamente text.json tradotto se vogliamo un EXE standalone
$embedFlag = $false
if (-not $ExternalOnly) {
    $candidates = @(
        $TextJson,
        "C:\Users\menal\Downloads\Tsukihime-win-x64\resources\www\assets\it\text.json",
        "C:\Users\menal\Downloads\Tsukihime-win-x64\patch ita\text.json",
        (Join-Path $PSScriptRoot "text.json")
    ) | Where-Object { $_ -and (Test-Path -LiteralPath $_) }

    if ($candidates.Count -gt 0) {
        $src = $candidates[0]
        Write-Host "[INFO] Incorporo text.json dentro l'EXE standalone da: $src" -ForegroundColor Cyan
        Copy-Item -LiteralPath $src -Destination $payloadFile -Force
        $embedFlag = $true
    } else {
        Write-Host "[AVVISO] text.json non trovato: compilo l'installer in modalita leggera (leggera text.json esterno accanto all'EXE)." -ForegroundColor Yellow
    }
}

# 2. Compilazione con MinGW-w64 (g++ + windres) se disponibile
$gpp = Get-Command g++ -ErrorAction SilentlyContinue
$windres = Get-Command windres -ErrorAction SilentlyContinue

if ($gpp -and $windres) {
    Write-Host "[BUILD] Rilevato MinGW-w64: $($gpp.Source)" -ForegroundColor Green
    $resObj = Join-Path $PSScriptRoot "resource.o"
    $rcArgs = @("resource.rc", "-O", "coff", "-o", $resObj)
    if ($embedFlag) { $rcArgs = @("-DEMBED_PAYLOAD") + $rcArgs }
    & windres @rcArgs
    if ($LASTEXITCODE -ne 0) { throw "windres fallito." }

    & g++ -std=c++17 -O2 -Wall -Wextra -mwindows -static -static-libgcc -static-libstdc++ `
        installer.cpp $resObj -o $outExe `
        -luser32 -lgdi32 -lcomctl32 -lole32 -luuid -lshell32 -ldwmapi
    if ($LASTEXITCODE -ne 0) { throw "g++ fallito." }

    Remove-Item -LiteralPath $resObj -ErrorAction SilentlyContinue
    if (Test-Path $payloadFile) { Remove-Item -LiteralPath $payloadFile -ErrorAction SilentlyContinue }
    Write-Host "[OK] Installer compilato con successo: $outExe" -ForegroundColor Green
    explorer /select,$outExe
    exit 0
}

# 3. Compilazione con MSVC (cl.exe + rc.exe) se disponibile
$cl = Get-Command cl.exe -ErrorAction SilentlyContinue
$rc = Get-Command rc.exe -ErrorAction SilentlyContinue

if ($cl -and $rc) {
    Write-Host "[BUILD] Rilevato MSVC: $($cl.Source)" -ForegroundColor Green
    $resFile = Join-Path $PSScriptRoot "resource.res"
    $rcArgs = @("/nologo", "/fo", $resFile, "resource.rc")
    if ($embedFlag) { $rcArgs = @("/dEMBED_PAYLOAD") + $rcArgs }
    & rc.exe @rcArgs
    if ($LASTEXITCODE -ne 0) { throw "rc.exe fallito." }

    & cl.exe /nologo /std:c++17 /O2 /EHsc /MT /W4 /utf-8 `
        installer.cpp $resFile /Fe:$outExe `
        /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib ole32.lib uuid.lib shell32.lib dwmapi.lib
    if ($LASTEXITCODE -ne 0) { throw "cl.exe fallito." }

    Remove-Item -LiteralPath $resFile, "installer.obj" -ErrorAction SilentlyContinue
    if (Test-Path $payloadFile) { Remove-Item -LiteralPath $payloadFile -ErrorAction SilentlyContinue }
    Write-Host "[OK] Installer compilato con successo: $outExe" -ForegroundColor Green
    explorer /select,$outExe
    exit 0
}

Write-Host ""
Write-Host "[ERRORE] Nessun compilatore C++ (g++ o cl.exe) trovato nel PATH." -ForegroundColor Red
Write-Host "Installa MinGW-w64 con un solo comando PowerShell:" -ForegroundColor Yellow
Write-Host "  winget install -e --id BrechtSanders.WinLibs.POSIX.UCRT" -ForegroundColor White
Write-Host "Poi riapri PowerShell e rilancia: .\build.ps1" -ForegroundColor Yellow
exit 1
