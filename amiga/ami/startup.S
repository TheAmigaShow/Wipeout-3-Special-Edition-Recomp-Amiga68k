| AmigaOS startup for the W3 port (GNU as, m68k).
| Handles CLI and Workbench launch, sets SysBase, calls main().
	.section .startup,"ax"
	.globl	_start
_start:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	%sp,__saved_sp
	move.l	4.w,%a6
	move.l	%a6,SysBase
	| FindTask(NULL)
	sub.l	%a1,%a1
	jsr	-294(%a6)
	move.l	%d0,%a4
	clr.l	__wbmsg
	tst.l	172(%a4)		| pr_CLI
	bne.s	1f
	lea	92(%a4),%a0		| pr_MsgPort
	jsr	-384(%a6)		| WaitPort
	lea	92(%a4),%a0
	jsr	-372(%a6)		| GetMsg
	move.l	%d0,__wbmsg
1:
	jsr	main
.Lafter_main:
	move.l	%d0,%d7
	move.l	__wbmsg,%d0
	beq.s	2f
	move.l	SysBase,%a6
	jsr	-132(%a6)		| Forbid (reply after we exit)
	move.l	__wbmsg,%a1
	jsr	-378(%a6)		| ReplyMsg
2:
	move.l	%d7,%d0
	move.l	__saved_sp,%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| void amiga_exit(int code) - unwind straight back to the OS
	.globl	amiga_exit
amiga_exit:
	move.l	4(%sp),%d0
	bra.s	.Lafter_main
	.text
	.globl	__wbmsg
	.bss
	.align	2
__saved_sp:	.skip 4
__wbmsg:	.skip 4
	.globl	SysBase
SysBase:	.skip 4
