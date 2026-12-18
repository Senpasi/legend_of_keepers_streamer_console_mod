param(
    [string]$Dll = "GameAssembly.dll",
    [string]$Rva = ""
)

# Считает SHA-256 GameAssembly.dll и печатает готовую строку для
# ConsoleMod_offsets.txt. После патча игры RVA (SaveManager.Update)
# берётся из свежего Il2CppInspector-дампа (VA - imagebase 0x10000000).

if (-not (Test-Path $Dll)) {
    Write-Host "File not found: $Dll" -ForegroundColor Red
    exit 1
}

$sha = (Get-FileHash -Algorithm SHA256 $Dll).Hash.ToLower()

if ([string]::IsNullOrWhiteSpace($Rva)) {
    Write-Host "SHA-256 = $sha"
    Write-Host ""
    Write-Host "Now get update_rva from Il2CppInspector dump:"
    Write-Host "  SaveManager.Update VA  (e.g. 0x103EA780)"
    Write-Host "  minus image base       (0x10000000)  => RVA 0x003EA780"
    Write-Host ""
    Write-Host "Then re-run with:  .\dump_offset.ps1 -Dll '$Dll' -Rva 003EA780"
} else {
    $rva = $Rva -replace '^0[xX]',''
    $line = "sha256=$sha update_rva=$rva"
    Write-Host "Append this line to ConsoleMod_offsets.txt:"
    Write-Host ""
    Write-Host $line -ForegroundColor Green
}