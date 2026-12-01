param([switch]$Status, [switch]$Stop, [int]$AdjustDelta = 0, [switch]$Log)
$arch = $env:PROCESSOR_ARCHITEW6432
if (-not $arch) { $arch = $env:PROCESSOR_ARCHITECTURE }
$name = switch ($arch) {
    'AMD64' { 'BrilloMonitorHotkeys.exe' }
    'ARM64' { 'BrilloMonitorHotkeys_arm64.exe' }
    'x86'   { 'BrilloMonitorHotkeys_x86.exe' }
    default { throw "Arquitectura desconocida: $arch" }
}
$exe = Join-Path $PSScriptRoot $name
if ($Status) { & $exe -Status | Out-Host; exit $LASTEXITCODE }
if ($Stop) { & $exe -Stop | Out-Host; exit $LASTEXITCODE }
if ($PSBoundParameters.ContainsKey('AdjustDelta')) {
    & $exe -AdjustDelta $AdjustDelta | Out-Host
    exit $LASTEXITCODE
}
if ($Log) { Start-Process -FilePath $exe -ArgumentList '-Log' -WindowStyle Hidden }
else { Start-Process -FilePath $exe -WindowStyle Hidden }

