| Rows of a triangle with an unpacked 4-bit texture: 11 instructions a pixel (12 or 13 with see-through texels).
| The two edges stay in d2 and d3 from row to row.
	.text
	.even
	.globl	gpu_rows4
	.macro	ROWSTART next			| to the row's first pixel, its end, and the texture place there
	move.l	(%a6),%a0
	move.l	%d2,%d6
	lea	2048(%a0),%a3
	add.l	16(%a6),%d2
	move.l	%a3,(%a6)
	swap	%d6
	move.l	32(%a6),%d1		| u, v at x = 0
	ext.l	%d6
	move.l	40(%a6),%d5
	move.l	36(%a6),%d0
	add.l	%d5,32(%a6)
	move.l	44(%a6),%d5
	add.l	%d5,36(%a6)
	move.l	%d3,%d5
	add.l	20(%a6),%d3
	swap	%d5
	ext.l	%d5
	cmp.l	24(%a6),%d6
	bge.s	1f
	move.l	24(%a6),%d6
1:	cmp.l	28(%a6),%d5
	ble.s	2f
	move.l	28(%a6),%d5
2:	cmp.l	%d6,%d5
	ble	\next
	lea	(%a0,%d5.l*2),%a3	| end
	lea	(%a0,%d6.l*2),%a0	| start
	move.l	48(%a6),%d5
	muls.l	%d6,%d5
	muls.l	52(%a6),%d6
	add.l	%d5,%d1
	add.l	%d6,%d0
	moveq	#12,%d5
	lsl.l	%d5,%d0			| VVvvv...
	ror.l	%d5,%d1			| uuu.....UU
	.endm
gpu_rows4:				| (Rows *t)
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	move.l	56(%a6),%a1		| texels
	move.l	60(%a6),%a2		| palette
	moveq	#12,%d5
	move.l	52(%a6),%d0
	lsl.l	%d5,%d0
	move.l	%d0,%a4			| v step, whole part on top
	move.l	48(%a6),%d4
	move.l	%d4,%d1
	asr.l	%d5,%d4			| u step: whole part
	ror.l	%d5,%d1
	and.l	#0xFFF00000,%d1
	move.l	%d1,%a5			| and fraction, on top
	moveq	#0,%d7
	movem.l	8(%a6),%d2/%d3		| edges
	tst.l	64(%a6)
	bne	holed
row:	ROWSTART next
3:	move.l	%d0,%d6
	swap	%d6
	move.b	%d1,%d6
	add.l	%a4,%d0
	move.b	(%a1,%d6.w),%d7
	add.l	%a5,%d1
	addx.b	%d4,%d1
	move.w	(%a2,%d7.w*2),(%a0)+
	cmp.l	%a0,%a3
	bne.s	3b
next:	subq.l	#1,4(%a6)
	bne	row
	movem.l	%d2/%d3,8(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
holed:	ROWSTART hnext
holes:	move.l	%d0,%d6
	swap	%d6
	move.b	%d1,%d6
	add.l	%a4,%d0
	move.b	(%a1,%d6.w),%d7
	add.l	%a5,%d1
	addx.b	%d4,%d1
	move.w	(%a2,%d7.w*2),%d5
	beq.s	clear
	move.w	%d5,(%a0)+
	cmp.l	%a0,%a3
	bne.s	holes
hnext:	subq.l	#1,4(%a6)
	bne	holed
	movem.l	%d2/%d3,8(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
clear:	addq.l	#2,%a0
	cmp.l	%a0,%a3
	bne.s	holes
	subq.l	#1,4(%a6)
	bne	holed
	movem.l	%d2/%d3,8(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| Rows of a smooth-shaded triangle. A run whose two ends come out the same colour is filled.
	.globl	gpu_smooth
	.set	MR,0x001F0000
	.set	MG,0x03E00000
	.set	MB,0x7C000000
gpu_smooth:				| (Smooth *t)
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	movem.l	56(%a6),%a3-%a5		| steps across
srow:	move.l	(%a6),%a0
	lea	2048(%a0),%a1
	move.l	%a1,(%a6)
	movem.l	8(%a6),%d6/%d7		| edges
	movem.l	16(%a6),%d0/%d1
	add.l	%d6,%d0
	add.l	%d7,%d1
	movem.l	%d0/%d1,8(%a6)
	movem.l	32(%a6),%d0-%d2		| colours at x = 0
	move.l	44(%a6),%d3
	add.l	%d0,%d3
	move.l	%d3,32(%a6)
	move.l	48(%a6),%d3
	add.l	%d1,%d3
	move.l	%d3,36(%a6)
	move.l	52(%a6),%d3
	add.l	%d2,%d3
	move.l	%d3,40(%a6)
	swap	%d6
	ext.l	%d6
	swap	%d7
	ext.l	%d7
	cmp.l	24(%a6),%d6
	bge.s	1f
	move.l	24(%a6),%d6
1:	cmp.l	28(%a6),%d7
	ble.s	2f
	move.l	28(%a6),%d7
2:	sub.l	%d6,%d7			| d7 = pixels left
	ble	snext
	lea	(%a0,%d6.l*2),%a0
	move.l	%a3,%d3
	muls.l	%d6,%d3
	add.l	%d3,%d0
	move.l	%a4,%d3
	muls.l	%d6,%d3
	add.l	%d3,%d1
	move.l	%a5,%d3
	muls.l	%d6,%d3
	add.l	%d3,%d2
	move.l	%d7,%d6			| d6 = this run
run:	move.l	%d0,%d3			| d3 = colour at its start
	and.l	#MR,%d3
	move.l	%d1,%d4
	and.l	#MG,%d4
	or.l	%d4,%d3
	move.l	%d2,%d4
	and.l	#MB,%d4
	or.l	%d4,%d3
	subq.l	#1,%d6
	move.l	%a3,%d4			| and at its end
	muls.l	%d6,%d4
	add.l	%d0,%d4
	and.l	#MR,%d4
	move.l	%a4,%d5
	muls.l	%d6,%d5
	add.l	%d1,%d5
	and.l	#MG,%d5
	or.l	%d5,%d4
	move.l	%a5,%d5
	muls.l	%d6,%d5
	add.l	%d2,%d5
	and.l	#MB,%d5
	or.l	%d5,%d4
	addq.l	#1,%d6
	cmp.l	%d3,%d4
	bne.s	differ
	sub.l	%d6,%d7			| alike: move the colours on, then fill
	beq.s	3f
	move.l	%a3,%d5
	muls.l	%d6,%d5
	add.l	%d5,%d0
	move.l	%a4,%d5
	muls.l	%d6,%d5
	add.l	%d5,%d1
	move.l	%a5,%d5
	muls.l	%d6,%d5
	add.l	%d5,%d2
3:	swap	%d3
	or.w	70(%a6),%d3
	move.w	%d3,%d4
	swap	%d3
	move.w	%d4,%d3
	move.l	%a0,%d4
	and.w	#2,%d4
	beq.s	4f
	move.w	%d3,(%a0)+
	subq.l	#1,%d6
4:	move.l	%d6,%d4
	lsr.l	#3,%d4
	beq.s	6f
5:	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
	subq.l	#1,%d4
	bne.s	5b
6:	btst	#2,%d6
	beq.s	7f
	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
7:	btst	#1,%d6
	beq.s	8f
	move.l	%d3,(%a0)+
8:	btst	#0,%d6
	beq.s	9f
	move.w	%d3,(%a0)+
9:	moveq	#16,%d6
	cmp.l	%d6,%d7
	bge	run
	move.l	%d7,%d6
	bne	run
snext:	subq.l	#1,4(%a6)
	bne	srow
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
differ:	cmp.l	#16,%d6
	ble.s	1f
	moveq	#16,%d6			| too long: look at it sixteen pixels at a time
	bra	run
1:	sub.l	%d6,%d7
	move.w	70(%a6),%d5
	lea	(%a0,%d6.l*2),%a1	| end of the run
	move.l	#MG,%d6
2:	swap	%d3			| pixel by pixel
	or.w	%d5,%d3
	move.w	%d3,(%a0)+
	add.l	%a3,%d0
	add.l	%a4,%d1
	add.l	%a5,%d2
	move.l	%d0,%d3
	and.l	#MR,%d3
	move.l	%d1,%d4
	and.l	%d6,%d4
	or.l	%d4,%d3
	move.l	%d2,%d4
	and.l	#MB,%d4
	or.l	%d4,%d3
	cmp.l	%a0,%a1
	bne.s	2b
	bra.s	9b
