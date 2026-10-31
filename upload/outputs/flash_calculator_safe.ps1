param([string]$DevicePath = '\\.\E:', [string]$SmtExe = '..\work\smartlink_flash\smtlink_winpt.exe')
Write-Host '=== SAFE CALCULATOR FLASHER ===' -ForegroundColor Cyan
Write-Host '[+] Flashing patch_sector_000cc000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_000cc000.bin'
& $SmtExe $DevicePath init write_flash 0xCC000 0x0 4096 $f
Write-Host '[+] Flashing patch_sector_00157000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_00157000.bin'
& $SmtExe $DevicePath init write_flash 0x157000 0x0 4096 $f
Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green
