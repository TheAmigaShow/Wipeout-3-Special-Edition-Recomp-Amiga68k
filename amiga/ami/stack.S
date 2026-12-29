	.text
	.globl	run_on_stack, leave_stack
run_on_stack:				| (struct StackSwapStruct *s, void (*fn)(void))
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a2
	move.l	52(%sp),%a3
	move.l	%a2,rs_swap
	move.l	SysBase,%a6
	move.l	%a2,%a0
	jsr	-732(%a6)		| StackSwap
	move.l	%sp,rs_sp
	jsr	(%a3)
leave_stack:				| from any depth: go back to run_on_stack's caller
	move.l	rs_sp,%sp
	move.l	SysBase,%a6
	move.l	rs_swap,%a0
	jsr	-732(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.globl	vbl_server
vbl_server:				| a1 = &vbl_ticks
	addq.l	#1,(%a1)
	moveq	#1,%d0
	move.l	%d0,ps_irq
	move.l	vbl_task,%d0		| wake the game if it is resting
	beq.s	1f
	move.l	%d0,%a1
	move.l	vbl_sig,%d0
	move.l	4.w,%a6
	jsr	-324(%a6)		| Signal
1:	moveq	#0,%d0
	rts
	.bss
	.align	2
rs_swap:	.skip 4
rs_sp:	.skip 4
