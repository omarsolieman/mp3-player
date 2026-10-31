# Apply patches using smtlink_winpt.exe helper
param(
  [string]$DevicePath = "\\.\E:",
  [string]$SmtExe = "work\smartlink_flash\smtlink_winpt.exe",
  [switch]$DryRun
)

$patches = @(
  @{addr=0x001C4000; file='patch_sector_001c4000.bin'; size=4096; file_off=0x001C4000},
  @{addr=0x00054000; file='patch_sector_00054000.bin'; size=4096; file_off=0x00054000},
  @{addr=0x00059000; file='patch_sector_00059000_hello.bin'; size=4096; file_off=0x00059000}
)

foreach ($p in $patches) {
  $f = Join-Path -Path (Split-Path -Parent $MyInvocation.MyCommand.Definition) -ChildPath "..\outputs\$($p.file)"
  if (-not (Test-Path $f)) { Write-Error "Missing patch file: $f"; exit 1 }
  $cmd = "`"$SmtExe`" '$DevicePath' init write_flash 0x{0:x} 0x{1:x} {2} '$f'" -f $p.addr, $p.file_off, $p.size
  Write-Host "Running: $cmd"
  if (-not $DryRun) {
    $out = & $SmtExe $DevicePath init write_flash 0x{0:x} 0x{1:x} {2} $f -f $p.addr, $p.file_off, $p.size
    Write-Host $out
  }
}

Write-Host "All patches attempted. Verify device and reboot."