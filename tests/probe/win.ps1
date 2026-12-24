Get-MpPreference | Format-List DisableRealtimeMonitoring, ExclusionPath, ScanAvgCPULoadFactor
Get-MpComputerStatus | Format-List RealTimeProtectionEnabled, AMServiceEnabled
Get-PSDrive -PSProvider FileSystem | Format-Table; echo "TEMP $env:TEMP"
New-Item -ItemType Directory -Force D:\t | Out-Null
$c = $env:TEMP
function m($name, $scan, $temp) {
  Set-MpPreference -DisableRealtimeMonitoring (-not $scan); Start-Sleep 2
  $env:TEMP = $temp; $env:TMP = $temp
  $on = (Get-MpComputerStatus).RealTimeProtectionEnabled
  $s = Measure-Command { python tests/e2e/run.py --mud build/mud.exe --jobs 0 --file test_deps_settings.py *> D:\out.txt }
  "{0,-20} scanner {1,-6} {2,7:n1} s  {3}" -f $name, $on, $s.TotalSeconds, (Get-Content D:\out.txt | Select-Object -Last 1)
}
m "warm up" $false $c
m "scanner, C:" $true $c
m "no scanner, C:" $false $c
m "no scanner, D:" $false "D:\t"
m "scanner, D:" $true "D:\t"
m "no scanner, C: again" $false $c
