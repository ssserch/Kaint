# Descarga el SDK de .NET 10 para Windows (lo llama build.bat) con el script oficial de Microsoft
# (https://dot.net/v1/dotnet-install.ps1) y lo deja en -Dest, sin tocar el .NET del sistema. Kaint lo
# usa al compilar el sistema de complementos .NET (los de Paint.NET 5), que se publica con su propio
# .NET: quien instala Kaint no necesita nada.
#   powershell -File get-dotnet.ps1 -Dest <carpeta> [-Channel 10.0]
param(
    [Parameter(Mandatory = $true)][string]$Dest,
    [string]$Channel = "10.0"
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

# El SDK, de la arquitectura de este equipo (publica para x64 y para arm64 igual).
$arch = if ($env:PROCESSOR_ARCHITECTURE -eq "ARM64") { "arm64" } else { "x64" }
$work = Join-Path ([IO.Path]::GetTempPath()) ("kaint-dotnet-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force $work | Out-Null
try {
    $curl = Join-Path $env:SystemRoot "System32\curl.exe"
    if (-not (Test-Path $curl)) { $curl = "curl.exe" }
    $script = Join-Path $work "dotnet-install.ps1"
    & $curl -L --fail -s -o $script "https://dot.net/v1/dotnet-install.ps1"
    if ($LASTEXITCODE -ne 0) { throw "No se pudo descargar dotnet-install.ps1." }
    Write-Host "Descargando el SDK de .NET $Channel ($arch)..."
    & $script -Channel $Channel -Architecture $arch -InstallDir $Dest -NoPath
    if (-not (Test-Path (Join-Path $Dest "dotnet.exe"))) { throw "El SDK de .NET no quedó en $Dest." }
    Write-Host "SDK de .NET: $Dest"
} finally {
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}
