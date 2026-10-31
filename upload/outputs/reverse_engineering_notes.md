# Jointbees / SMTLINK Firmware Reverse Engineering Notes

## Identification

- File: `jointbees_smtlink_stock_2m.bin`
- Size: `2,097,152` bytes
- USB bootloader observed earlier: `301A:2800`, `SMTLINK DEVICE 2.00`, serial `20201111000001`
- Firmware version string found: `yp3_2.0.40`
- Public references found: Smartlink dumper by ilyakurdyukov; Shenju/Jointbees YP3 family.

## Header / Fixed Offsets

- Offset `0x00000000`: `HLKJ` magic-like marker
- `0x000000` first words: `4a4b4c48 0081fbc0 00820001 00000060`
- `0x000100` first words: `008239d9 0000825d 008239d9 008239d9`
- `0x001000` first words: `40085000 0001b080 4d16b570 2b01782b`
- `0x054000` first words: `00c558ad 00c55892 00c5553a 00c55552`
- `0x059000` first words: `95bde500 e6b39fe9 89e794af 878ee7b9`
- `0x080000` first words: `8ce06780 e4e00780 44e04780 42e0ef80`
- `0x0c0000` first words: `0f0f0f0f 0f0f0f0f 0f0f0f0f 0f0f0f0f`
- `0x100000` first words: `8156cdf3 8157c44c 8158c44d 8159c44e`

## Entropy Map

16 KiB windows. Low entropy often means tables/resources; high entropy may be compressed media/data.

| Offset | Entropy | Zero % | FF % |
|---:|---:|---:|---:|
| `0x000000` | 6.698 | 14.2 | 1.5 |
| `0x004000` | 7.129 | 4.9 | 1.5 |
| `0x008000` | 6.287 | 19.4 | 1.0 |
| `0x00c000` | 4.686 | 48.6 | 0.5 |
| `0x010000` | 7.163 | 4.7 | 0.9 |
| `0x014000` | 6.919 | 4.7 | 0.3 |
| `0x018000` | 1.683 | 84.3 | 0.1 |
| `0x01c000` | -0.000 | 100.0 | 0.0 |
| `0x020000` | -0.000 | 100.0 | 0.0 |
| `0x024000` | -0.000 | 100.0 | 0.0 |
| `0x028000` | -0.000 | 100.0 | 0.0 |
| `0x02c000` | -0.000 | 100.0 | 0.0 |
| `0x030000` | -0.000 | 100.0 | 0.0 |
| `0x034000` | -0.000 | 100.0 | 0.0 |
| `0x038000` | 5.622 | 35.0 | 0.7 |
| `0x03c000` | 7.188 | 4.7 | 1.1 |
| `0x040000` | 7.133 | 5.5 | 1.1 |
| `0x044000` | 5.239 | 38.8 | 0.5 |
| `0x048000` | 5.647 | 13.3 | 0.1 |
| `0x04c000` | 4.909 | 4.4 | 0.0 |
| `0x050000` | 5.766 | 22.3 | 1.6 |
| `0x054000` | 4.977 | 5.3 | 0.0 |
| `0x058000` | 6.040 | 19.0 | 2.6 |
| `0x05c000` | 5.291 | 17.1 | 1.3 |
| `0x060000` | 5.577 | 13.1 | 1.5 |
| `0x064000` | 5.408 | 14.2 | 1.4 |
| `0x068000` | 5.572 | 12.2 | 0.8 |
| `0x06c000` | 5.676 | 13.7 | 0.5 |
| `0x070000` | 5.677 | 12.9 | 1.3 |
| `0x074000` | 5.636 | 13.0 | 1.9 |
| `0x078000` | 5.544 | 12.9 | 3.0 |
| `0x07c000` | 5.845 | 11.6 | 0.5 |
| `0x080000` | 5.814 | 12.1 | 1.0 |
| `0x084000` | 2.757 | 62.7 | 0.0 |
| `0x088000` | 2.603 | 62.5 | 0.0 |
| `0x08c000` | 2.604 | 61.2 | 0.1 |
| `0x090000` | 2.782 | 56.2 | 0.1 |
| `0x094000` | 2.766 | 56.2 | 0.1 |
| `0x098000` | 2.840 | 56.3 | 0.2 |
| `0x09c000` | 4.064 | 46.3 | 0.1 |
| `0x0a0000` | 6.793 | 16.9 | 6.9 |
| `0x0a4000` | 2.722 | 59.2 | 20.9 |
| `0x0a8000` | 4.108 | 45.5 | 16.4 |
| `0x0ac000` | 4.709 | 32.0 | 20.0 |
| `0x0b0000` | 5.318 | 26.1 | 19.4 |
| `0x0b4000` | 5.286 | 29.4 | 17.3 |
| `0x0b8000` | 4.196 | 51.1 | 4.1 |
| `0x0bc000` | 3.852 | 5.3 | 3.1 |
| `0x0c0000` | 4.280 | 6.6 | 2.0 |
| `0x0c4000` | 7.534 | 3.1 | 2.3 |
| `0x0c8000` | 6.203 | 27.6 | 9.2 |
| `0x0cc000` | 4.922 | 4.5 | 0.0 |
| `0x0d0000` | 5.899 | 12.9 | 0.6 |
| `0x0d4000` | 4.679 | 38.1 | 16.1 |
| `0x0d8000` | 5.518 | 23.1 | 0.5 |
| `0x0dc000` | 7.375 | 2.4 | 0.1 |
| `0x0e0000` | 7.415 | 0.2 | 0.7 |
| `0x0e4000` | 7.407 | 0.1 | 0.1 |
| `0x0e8000` | 7.422 | 0.1 | 0.1 |
| `0x0ec000` | 7.423 | 0.1 | 0.1 |
| `0x0f0000` | 7.469 | 0.2 | 0.1 |
| `0x0f4000` | 7.350 | 0.1 | 0.1 |
| `0x0f8000` | 7.341 | 0.1 | 0.1 |
| `0x0fc000` | 7.389 | 0.1 | 0.1 |
| `0x100000` | 7.363 | 0.1 | 0.1 |
| `0x104000` | 7.418 | 0.4 | 0.7 |
| `0x108000` | 5.493 | 6.3 | 1.0 |
| `0x10c000` | 6.028 | 11.4 | 0.0 |
| `0x110000` | 4.620 | 42.2 | 0.0 |
| `0x114000` | 5.383 | 36.0 | 0.0 |
| `0x118000` | 7.093 | 7.3 | 1.3 |
| `0x11c000` | 7.160 | 5.8 | 1.1 |
| `0x120000` | 7.108 | 5.8 | 1.6 |
| `0x124000` | 7.068 | 5.8 | 1.2 |
| `0x128000` | 7.114 | 5.3 | 1.5 |
| `0x12c000` | 7.036 | 5.7 | 1.2 |
| `0x130000` | 7.169 | 5.9 | 1.6 |
| `0x134000` | 7.258 | 4.5 | 1.1 |
| `0x138000` | 7.142 | 4.9 | 0.9 |
| `0x13c000` | 7.203 | 3.0 | 0.9 |
| `0x140000` | 7.210 | 3.2 | 1.2 |
| `0x144000` | 6.904 | 4.8 | 1.7 |
| `0x148000` | 6.868 | 4.6 | 1.8 |
| `0x14c000` | 6.898 | 5.5 | 1.4 |
| `0x150000` | 6.945 | 5.5 | 1.0 |
| `0x154000` | 6.982 | 5.2 | 1.1 |
| `0x158000` | 6.899 | 5.4 | 1.2 |
| `0x15c000` | 7.046 | 5.8 | 1.3 |
| `0x160000` | 7.025 | 5.6 | 1.0 |
| `0x164000` | 7.128 | 6.4 | 1.8 |
| `0x168000` | 6.966 | 4.7 | 1.9 |
| `0x16c000` | 7.085 | 3.7 | 1.4 |
| `0x170000` | 7.076 | 4.0 | 1.2 |
| `0x174000` | 7.137 | 4.9 | 1.7 |
| `0x178000` | 7.115 | 4.7 | 1.7 |
| `0x17c000` | 7.026 | 3.6 | 1.5 |
| `0x180000` | 7.193 | 4.6 | 1.5 |
| `0x184000` | 7.146 | 6.1 | 0.9 |
| `0x188000` | 7.111 | 6.2 | 1.8 |
| `0x18c000` | 6.979 | 4.1 | 1.8 |
| `0x190000` | 7.000 | 4.2 | 2.2 |
| `0x194000` | 7.120 | 4.4 | 1.6 |
| `0x198000` | 7.036 | 5.1 | 1.8 |
| `0x19c000` | 6.978 | 5.8 | 1.4 |
| `0x1a0000` | 7.103 | 6.7 | 0.8 |
| `0x1a4000` | 7.181 | 4.2 | 0.8 |
| `0x1a8000` | 7.249 | 4.4 | 0.7 |
| `0x1ac000` | 7.230 | 4.8 | 0.7 |
| `0x1b0000` | 7.148 | 4.9 | 1.4 |
| `0x1b4000` | 7.191 | 4.9 | 1.4 |
| `0x1b8000` | 7.182 | 4.4 | 1.3 |
| `0x1bc000` | 7.090 | 6.9 | 1.0 |
| `0x1c0000` | 4.574 | 7.9 | 50.9 |
| `0x1c4000` | -0.000 | 0.0 | 100.0 |
| `0x1c8000` | -0.000 | 0.0 | 100.0 |
| `0x1cc000` | -0.000 | 0.0 | 100.0 |
| `0x1d0000` | -0.000 | 0.0 | 100.0 |
| `0x1d4000` | -0.000 | 0.0 | 100.0 |
| `0x1d8000` | -0.000 | 0.0 | 100.0 |
| `0x1dc000` | -0.000 | 0.0 | 100.0 |
| `0x1e0000` | -0.000 | 0.0 | 100.0 |
| `0x1e4000` | -0.000 | 0.0 | 100.0 |
| `0x1e8000` | -0.000 | 0.0 | 100.0 |
| `0x1ec000` | -0.000 | 0.0 | 100.0 |
| `0x1f0000` | -0.000 | 0.0 | 100.0 |
| `0x1f4000` | -0.000 | 0.0 | 100.0 |
| `0x1f8000` | -0.000 | 0.0 | 100.0 |
| `0x1fc000` | 4.261 | 26.4 | 29.0 |

## String Regions

- `0x054000`: 809 strings
- `0x04c000`: 710 strings
- `0x0cc000`: 622 strings
- `0x0d0000`: 564 strings
- `0x068000`: 531 strings
- `0x05c000`: 494 strings
- `0x048000`: 492 strings
- `0x148000`: 486 strings
- `0x108000`: 428 strings
- `0x064000`: 423 strings
- `0x07c000`: 421 strings
- `0x058000`: 381 strings
- `0x1fc000`: 363 strings
- `0x070000`: 360 strings
- `0x10c000`: 355 strings
- `0x074000`: 354 strings
- `0x0d8000`: 345 strings
- `0x078000`: 303 strings
- `0x144000`: 302 strings
- `0x18c000`: 294 strings

## Notable String Offsets

- `yp3_2.0.40`: `0x04f450`
- `Musica`: `0x054325`
- `Ebook`: `0x05432c`, `0x054620`, `0x05783f`, `0x0594c7`
- `Bluetooth`: `0x05435f`, `0x054807`, `0x05598a`, `0x056978`, `0x057a5a`, `0x059658`
- `Factory Settings`: `0x059415`
- `No Ebooks Detected`: `0x0594c4`
- `pstr_enter_page1`: `0x04cabb`, `0x04ccaa`, `0x04cdb9`, `0x04ce73`, `0x04cf30`, `0x04cfc2`, `0x04d00e`, `0x04d05a`, `0x04d10a`, `0x04d210`
- `lvgl`: `0x0d1ec1`, `0x0d1fe9`, `0x0d2097`, `0x0d20fa`, `0x0d221b`, `0x0d22af`, `0x0d2336`, `0x0d23b0`, `0x0d2443`, `0x0d2510`, `0x0d2623`, `0x0d27e4`

## Pointer-Base Clue

- At `0x054000` the first pointer-like word is `0x00c558ad`.
- `Musica` is at file offset `0x054325`.
- `0x00c558ad - 0x054325 = 0x00c01588`.
- Nearby menu-label pointers also fit this mapping, so data around `0x54000` likely stores virtual addresses with base `0x00c01588`.

## Code / CPU Hypothesis

- The firmware contains many valid-looking ARM Thumb/Thumb-2 instruction sequences.
- The upstream Smartlink dumper executes payloads at odd addresses like `addr + 1`, which is the ARM Thumb-state convention.
- Working hypothesis: SL6801 runs an ARM Thumb-capable core, with flash/resources mapped at vendor-specific virtual addresses.

### Sample Thumb Disassembly at File `0x1000`

```asm

C:\Users\omarm\Documents\Codex\2026-06-03\i-have-a-chinese-mp3-player\work\code_0x1000_0x200.bin:     file format binary


Disassembly of section .data:

00001000 <.data>:
    1000:	5000      	str	r0, [r0, r0]
    1002:	4008      	ands	r0, r1
    1004:	b080      	sub	sp, #0
    1006:	0001      	movs	r1, r0
    1008:	b570      	push	{r4, r5, r6, lr}
    100a:	4d16      	ldr	r5, [pc, #88]	@ (0x1064)
    100c:	782b      	ldrb	r3, [r5, #0]
    100e:	2b01      	cmp	r3, #1
    1010:	4604      	mov	r4, r0
    1012:	460e      	mov	r6, r1
    1014:	d101      	bne.n	0x101a
    1016:	f001 fb4b 	bl	0x26b0
    101a:	4a13      	ldr	r2, [pc, #76]	@ (0x1068)
    101c:	4b13      	ldr	r3, [pc, #76]	@ (0x106c)
    101e:	ea42 2204 	orr.w	r2, r2, r4, lsl #8
    1022:	f8c3 6108 	str.w	r6, [r3, #264]	@ 0x108
    1026:	f8c3 2104 	str.w	r2, [r3, #260]	@ 0x104
    102a:	f8d3 2104 	ldr.w	r2, [r3, #260]	@ 0x104
    102e:	f042 4200 	orr.w	r2, r2, #2147483648	@ 0x80000000
    1032:	f8c3 2104 	str.w	r2, [r3, #260]	@ 0x104
    1036:	f8d3 2104 	ldr.w	r2, [r3, #260]	@ 0x104
    103a:	2a00      	cmp	r2, #0
    103c:	dbfb      	blt.n	0x1036
    103e:	f8d3 4110 	ldr.w	r4, [r3, #272]	@ 0x110
    1042:	f414 4470 	ands.w	r4, r4, #61440	@ 0xf000
    1046:	d006      	beq.n	0x1056
    1048:	7828      	ldrb	r0, [r5, #0]
    104a:	b2c4      	uxtb	r4, r0
    104c:	2c01      	cmp	r4, #1
    104e:	d107      	bne.n	0x1060
    1050:	f001 fb44 	bl	0x26dc
    1054:	e002      	b.n	0x105c
    1056:	782b      	ldrb	r3, [r5, #0]
    1058:	2b01      	cmp	r3, #1
    105a:	d0f9      	beq.n	0x1050
    105c:	4620      	mov	r0, r4
    105e:	bd70      	pop	{r4, r5, r6, pc}
    1060:	2401      	movs	r4, #1
    1062:	e7fb      	b.n	0x105c
    1064:	ca65      	ldmia	r2, {r0, r2, r5, r6}
    1066:	0082      	lsls	r2, r0, #2
    1068:	0060      	lsls	r0, r4, #1
    106a:	4000      	ands	r0, r0
    106c:	5000      	str	r0, [r0, r0]
    106e:	4008      	ands	r0, r1
    1070:	b538      	push	{r3, r4, r5, lr}
    1072:	4c10      	ldr	r4, [pc, #64]	@ (0x10b4)
    1074:	7822      	ldrb	r2, [r4, #0]
```

## Page / UI Clues

- `0x04ca96` `page1_img_process`
- `0x04caa8` `pstr_page1_process`
- `0x04cabb` `pstr_enter_page1`
- `0x04cc4c` `page10_scr_process`
- `0x04cc5f` `page10_btn_process`
- `0x04cc72` `page10_mbox_process`
- `0x04cc86` `pstr_page10_process`
- `0x04ccaa` `pstr_enter_page10`
- `0x04cd7f` `page11_scr_process`
- `0x04cd92` `page11_btn_process`
- `0x04cda5` `pstr_page11_process`
- `0x04cdb9` `pstr_enter_page11`
- `0x04ce10` `page12_scr_process`
- `0x04ce23` `page12_cont_process`
- `0x04ce37` `page12_btn_process`
- `0x04ce4a` `page12_index_process`
- `0x04ce5f` `pstr_page12_process`
- `0x04ce73` `pstr_enter_page12`
- `0x04cee1` `page13_scr_process`
- `0x04cef4` `page13_btn_process`
- `0x04cf07` `page13_label_process`
- `0x04cf1c` `pstr_page13_process`
- `0x04cf30` `pstr_enter_page13`
- `0x04cf88` `page14_scr_process`
- `0x04cf9b` `page14_btn_process`
- `0x04cfae` `pstr_page14_process`
- `0x04cfc2` `pstr_enter_page14`
- `0x04cfd4` `page15_scr_process`
- `0x04cfe7` `page15_btn_process`
- `0x04cffa` `pstr_page15_process`
- `0x04d00e` `pstr_enter_page15`
- `0x04d020` `page16_scr_process`
- `0x04d033` `page16_btn_process`
- `0x04d046` `pstr_page16_process`
- `0x04d05a` `pstr_enter_page16`
- `0x04d06c` `page17_scr_process`
- `0x04d07f` `page17_btnm_process`
- `0x04d093` `pstr_page17_process`
- `0x04d0bc` `page18_scr_process`
- `0x04d0cf` `page18_btn_process`
- `0x04d0e2` `page18_mbox_process`
- `0x04d0f6` `pstr_page18_process`
- `0x04d10a` `pstr_enter_page18`
- `0x04d1c2` `page19_scr_process`
- `0x04d1d5` `page19_cont_process`
- `0x04d1e9` `page19_btn_process`
- `0x04d1fc` `pstr_page19_process`
- `0x04d210` `pstr_enter_page19`
- `0x04d27c` `page2_scr_process`
- `0x04d28e` `page2_btn_process`
- `0x04d2b9` `pstr_page2_process`
- `0x04d2cc` `pstr_enter_page2`
- `0x04d389` `page20_scr_process`
- `0x04d39c` `page20_video_process`
- `0x04d3b1` `pstr_page20_process`
- `0x04d3fe` `pstr_enter_page20`
- `0x04d572` `page21_scr_process`
- `0x04d585` `page21_cont_process`
- `0x04d599` `page21_btn_process`
- `0x04d5ac` `pstr_page21_process`
- `0x04d5c0` `pstr_enter_page21`
- `0x04d615` `page22_scr_process`
- `0x04d628` `pstr_page22_process`
- `0x04d652` `pstr_enter_page22`
- `0x04d6e1` `page23_scr_process`
- `0x04d6f4` `page23_btn_process`
- `0x04d707` `pstr_page23_process`
- `0x04d71b` `pstr_enter_page23`
- `0x04d7ec` `page24_scr_process`
- `0x04d7ff` `page24_btn_process`
- `0x04d812` `pstr_page24_process`
- `0x04d826` `pstr_enter_page24`
- `0x04d873` `-page24_btn_process no ctrl_grp: %d `
- `0x04d91c` `page25_scr_process`
- `0x04d92f` `page25_btn_process`
- `0x04d97b` `page25_mbox_process`
- `0x04d9a9` `pstr_page25_process`
- `0x04d9bd` `pstr_enter_page25`
- `0x04de7d` `page26_scr_process`
- `0x04de90` `page26_btnm_process`
- `0x04dea4` `pstr_page26_process`
- `0x04deb8` `pstr_enter_page26`
- `0x04dedf` `page27_scr_process`
- `0x04def2` `page27_btn_process`
- `0x04df05` `page27_mbox_process`
- `0x04df19` `pstr_page27_process`
- `0x04df2d` `pstr_enter_page27`
- `0x04df6a` `page28_scr_process`
- `0x04df7d` `page28_btn_process`
- `0x04df90` `pstr_page28_process`
- `0x04dfa4` `pstr_enter_page28`
- `0x04dff7` `page29_scr_process`
- `0x04e00a` `page29_btn_process`
- `0x04e01d` `page29_mbox_process`
- `0x04e031` `pstr_page29_process`
- `0x04e045` `pstr_enter_page29`
- `0x04e0a2` `page3_scr_process`
- `0x04e0b4` `page3_cont_process`
- `0x04e0c7` `page3_btn_process`
- `0x04e0d9` `page3_index_process`
- `0x04e0ed` `pstr_page3_process`
- `0x04e100` `pstr_enter_page3`
- `0x04e214` `page30_scr_process`
- `0x04e227` `page30_btn_process`
- `0x04e23a` `pstr_page30_process`
- `0x04e24e` `pstr_enter_page30`
- `0x04e27c` `page31_scr_process`
- `0x04e28f` `page31_btn_process`
- `0x04e2a2` `pstr_page31_process`
- `0x04e2b6` `pstr_enter_page31`
- `0x04e2e4` `page32_scr_process`
- `0x04e2f7` `page32_btn_process`
- `0x04e30a` `pstr_page32_process`
- `0x04e31e` `pstr_enter_page32`
- `0x04e34b` `page33_btn_process`
- `0x04e35e` `pstr_page33_process`
- `0x04e372` `pstr_enter_page33`
- `0x04e3de` `page34_scr_process`
- `0x04e3f1` `page34_label_process`
- `0x04e406` `page34_cont_process`

## Practical Next Steps

1. Use the pointer-base clue to map menu label tables and find neighboring handler/icon fields.
2. Identify the main menu item table containing `Musica`, `Tbook/Ebook`, `Video`, `Bluetooth`.
3. Correlate page handler strings with pointer tables, then test a menu-entry redirect to an existing page.
4. Only after table redirects are understood, consider code injection for a real calculator/custom app.