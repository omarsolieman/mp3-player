/* YP3 app blob: runs in place from SPI flash (XIP at 0xC00000 + file offset), 4 KiB-sector aligned.
 * build.py places it in the unused zero block inside FIRM (file 0x19000..0x39470, about 130 KiB).
 * 0x1FC000.. holds the device's key/value config store and must never be touched. */
APP_FLASH_BASE = DEFINED(APP_FLASH_BASE) ? APP_FLASH_BASE : 0x00DC4000;

MEMORY
{
  APPFLASH (rx) : ORIGIN = APP_FLASH_BASE, LENGTH = 0x00DFC000 - APP_FLASH_BASE
}

ENTRY(yp3_app_header)

SECTIONS
{
  .text :
  {
    KEEP(*(.yp3_header))
    *(.text .text.*)
    *(.rodata .rodata.*)
    . = ALIGN(4);
    __tb_apps_start = .;            /* app registry: one struct per TB_APP() */
    KEEP(*(SORT(.tb_apps.*)))
    __tb_apps_end = .;
  } > APPFLASH

  /* No writable globals yet: apps keep state in memory from lv_mem_alloc().
   * Lifted once a safe RAM window for apps is confirmed. */
  .data : { *(.data .data.*) } > APPFLASH
  .bss  : { *(.bss .bss.* COMMON) } > APPFLASH
  ASSERT(SIZEOF(.data) == 0 && SIZEOF(.bss) == 0, "apps must not use writable globals (use lv_mem_alloc state)")

  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) *(.note*) }
}
