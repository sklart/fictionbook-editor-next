function Start-FbeTracyCapture {
    param([string]$Directory, [string]$CliDirectory, [int]$TimeoutSeconds)
    $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
    try {
        $listener.Start()
        $port = $listener.LocalEndpoint.Port
    } finally { $listener.Stop() }
    $trace = Join-Path $Directory 'profile.tracy'
    $process = Start-Process -FilePath (Join-Path $CliDirectory 'tracy-capture.exe') -WindowStyle Hidden -PassThru `
        -ArgumentList @('-a','127.0.0.1','-p',"$port",'-s',"$TimeoutSeconds",'-o',('"{0}"' -f $trace)) `
        -RedirectStandardOutput (Join-Path $Directory 'capture.log') -RedirectStandardError (Join-Path $Directory 'capture-error.log')
    @{process=$process; port=$port; trace=$trace; directory=$Directory; cli=$CliDirectory}
}

function Complete-FbeTracyCapture {
    param($Capture)
    if (!$Capture.process.WaitForExit(20000)) { throw 'Tracy capture did not close after its diagnostic process.' }
    if ($Capture.process.ExitCode -or !(Test-Path -LiteralPath $Capture.trace -PathType Leaf)) {
        throw "Tracy capture failed. See $($Capture.directory)."
    }
    $csv = Join-Path $Capture.directory 'zones-self.csv'
    & (Join-Path $Capture.cli 'tracy-csvexport.exe') -e $Capture.trace | Set-Content -LiteralPath $csv -Encoding utf8
    if ($LASTEXITCODE) { throw 'Tracy zonal CSV export failed.' }
    & (Join-Path $Capture.cli 'tracy-csvexport.exe') $Capture.trace | Set-Content -LiteralPath (Join-Path $Capture.directory 'zones-inclusive.csv') -Encoding utf8
    if ($LASTEXITCODE) { throw 'Tracy inclusive CSV export failed.' }
    $top = @(Import-Csv -LiteralPath $csv | Sort-Object { [double]$_.total_ns } -Descending | Select-Object -First 12)
    if (!$top.Count) { throw 'The Tracy trace has no executed zones.' }
    $top | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Capture.directory 'top-zones.json') -Encoding utf8
    return $top
}
