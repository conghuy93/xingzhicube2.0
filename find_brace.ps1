$file = "c:\Users\congh\Documents\xingzhidog2-43\xingzhidog2-43b\main\boards\xingzhi-cube-1.54tft-wifi\xingzhi-cube-1.54tft-wifi.cc"
$lines = Get-Content $file
$depth = 0
$lineno = 1

foreach ($line in $lines) {
    $opens = ([regex]::Matches($line, '\{')).Count
    $closes = ([regex]::Matches($line, '\}')).Count
    $depth += $opens - $closes
    
    if ($depth -lt 0) {
        Write-Host "ERROR: Depth went negative at line $lineno (depth=$depth)"
        Write-Host "Line: $line"
        break
    }
    
    $lineno++
}

Write-Host "Final depth: $depth (should be 1 for class closing brace)"
