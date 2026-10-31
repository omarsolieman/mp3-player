param(
  [string]$DevicePath = "\\.\E:",
  [string]$SmtExe = "..\work\smartlink_flash\smtlink_winpt.exe"
)
Write-Host "=== ULTIMATE CALCULATOR FLASHER V2 ===" -ForegroundColor Cyan
Write-Host '[+] Flashing patch_sector_000cc000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_000cc000.bin'
& $SmtExe $DevicePath init write_flash 0xCC000 0x0 4096 $f
Write-Host '[+] Flashing patch_sector_00054000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_00054000.bin'
& $SmtExe $DevicePath init write_flash 0x54000 0x0 4096 $f
Write-Host '[+] Flashing patch_sector_00059000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_00059000.bin'
& $SmtExe $DevicePath init write_flash 0x59000 0x0 4096 $f
Write-Host '[+] Flashing patch_sector_0014d000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_0014d000.bin'
& $SmtExe $DevicePath init write_flash 0x14D000 0x0 4096 $f
Write-Host '[+] Flashing patch_sector_0014e000.bin...' -ForegroundColor Yellow
$f = Join-Path -Path $PWD -ChildPath 'patch_sector_0014e000.bin'
& $SmtExe $DevicePath init write_flash 0x14E000 0x0 4096 $f
Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green
