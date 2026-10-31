@ View reply-table entry for the app's page. The dispatcher (view_page_msg_analysis, 0xD47CA4)
@ jumps here with `ldr pc, [table, idx]` while {r4,r5,r6,lr} are still pushed and r0 = message,
@ the same way the stock stubs at 0xD47ECC.. are entered: pop, then tail-call the handler.
	.syntax unified
	.thumb
	.section .text.yp3_reply_entry, "ax", %progbits
	.global yp3_reply_entry
	.type yp3_reply_entry, %function
	.thumb_func
yp3_reply_entry:
	pop	{r4, r5, r6, lr}
	b.w	yp3_reply

@ Same stub for the home page (page 1, reply-table entry 0 at file 0x147D8C) in `build.py --home` builds.
	.section .text.yp3_home_reply_entry, "ax", %progbits
	.global yp3_home_reply_entry
	.type yp3_home_reply_entry, %function
	.thumb_func
yp3_home_reply_entry:
	pop	{r4, r5, r6, lr}
	b.w	yp3_home_reply
