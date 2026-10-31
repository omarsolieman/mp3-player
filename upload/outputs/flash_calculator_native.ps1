param([string]$DevicePath = '\\.\E:', [string]$SmtExe = '..\work\smartlink_flash\smtlink_winpt.exe')
Write-Host '=== NATIVE CALCULATOR FLASHER ===' -ForegroundColor Cyan
Write-Host '[!] IF IT FAILS, CHANGE E: TO YOUR MP3 PLAYER DRIVE LETTER IN THIS SCRIPT!' -ForegroundColor Red
Write-Host '[+] Flashing patch_sector_00053000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_00053000.bin'
& $SmtExe $DevicePath init write_flash 0x53000 0x0 4096 $f
Write-Host '[+] Flashing patch_sector_000cc000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_000cc000.bin'
& $SmtExe $DevicePath init write_flash 0xCC000 0x0 4096 $f
Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green
