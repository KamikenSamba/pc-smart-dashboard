$repo = Split-Path -Parent $PSScriptRoot
$python = Join-Path $repo '.venv\Scripts\python.exe'
$monitor = Join-Path $PSScriptRoot 'monitor.py'
if (-not (Test-Path -LiteralPath $python -PathType Leaf)) {
    Write-Error 'Python virtual environment is missing. Run the setup steps in README.md.'
    exit 2
}

$logRoot = Join-Path $env:LOCALAPPDATA 'PCSmartDashboard'
$log = Join-Path $logRoot 'monitor.log'
Write-Host "Default log: $log"
& $python -u $monitor --log $log @args
exit $LASTEXITCODE
