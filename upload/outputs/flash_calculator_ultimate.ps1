param(
  [string]$DevicePath = "\\.\E:",
  [string]$SmtExe = "..\work\smartlink_flash\smtlink_winpt.exe"
)
Write-Host "=== ULTIMATE CALCULATOR FLASHER ===" -ForegroundColor Cyan
Write-Host '[+] Flashing patch_sector_000cc000.bin...' -ForegroundColor Yellow
& $SmtExe $DevicePath init write_flash 0xCC000 0xCC000 4096 $PWD\patch_sector_000cc000.bin
Write-Host '[+] Flashing patch_sector_0014d000.bin...' -ForegroundColor Yellow
& $SmtExe $DevicePath init write_flash 0x14D000 0x14D000 4096 $PWD\patch_sector_0014d000.bin
Write-Host '[+] Flashing patch_sector_0014e000.bin...' -ForegroundColor Yellow
& $SmtExe $DevicePath init write_flash 0x14E000 0x14E000 4096 $PWD\patch_sector_0014e000.bin
Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green
