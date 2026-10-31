# flash_calculator.ps1
param(
  # NOTE: Change E: if your MP3 player mounts to a different drive letter!
  [string]$DevicePath = "\\.\E:",  
  [string]$SmtExe = "..\work\smartlink_flash\smtlink_winpt.exe"
)

Write-Host "=== CALCULATOR FLASHER ===" -ForegroundColor Cyan

if (-not (Test-Path $SmtExe)) {
    Write-Host "[-] Flasher not found at $SmtExe." -ForegroundColor Red
    Write-Host "    Please edit this script and put the correct path to smtlink_winpt.exe" -ForegroundColor Red
    exit 1
}

$patches = @(
  # 1. The Menu Hijack (Redirects 'Ebook' to 'Dictionary')
  @{addr=0x00054000; file='patch_sector_00054000.bin'; size=4096; file_off=0x00054000},
  # 2. The Visual Transformation (Changes Dictionary strings to Calculator strings)
  @{addr=0x000CC000; file='patch_sector_000cc000.bin'; size=4096; file_off=0x000CC000}
)

foreach ($p in $patches) {
  $f = Join-Path -Path $PWD -ChildPath $p.file
  if (-not (Test-Path $f)) { 
      Write-Host "[-] Missing patch file: $f" -ForegroundColor Red
      exit 1 
  }
  
  Write-Host "[+] Flashing $($p.file) to 0x$($p.addr.ToString('X6'))..." -ForegroundColor Yellow
  
  # Format the exact command your device expects
  $hexAddr = "0x{0:x}" -f $p.addr
  $hexOff  = "0x{0:x}" -f $p.file_off
  
  # Execute the flasher
  $out = & $SmtExe $DevicePath init write_flash $hexAddr $hexOff $p.size $f
  Write-Host $out
}

Write-Host "[+] Flash complete! Safely eject the device, reboot, and click 'Ebook'!" -ForegroundColor Green