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
	lsl.l	#8,%d0			| VVvvv...
	lsl.l	#4,%d1			| ..UUuuu.
	lsl.l	#4,%d0
	.endm
gpu_rows4:				| (Rows *t)
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	move.l	56(%a6),%a1		| texels
	move.l	60(%a6),%a2		| palette
	move.l	52(%a6),%d0
	lsl.l	#8,%d0
	lsl.l	#4,%d0
	move.l	%d0,%a4			| v step, whole part on top
	move.l	48(%a6),%d1
	lsl.l	#4,%d1
	move.l	%d1,%a5			| u step, whole part in the upper half
	sub.l	%d7,%d7			| (not MOVEQ: this also settles X, which the shifts above have left open)
	movem.l	8(%a6),%d2/%d3		| edges
	move.l	64(%a6),%d0		| what clear texels look like: see Rows
	beq	row
	subq.l	#1,%d0
	beq	holed
	subq.l	#1,%d0
	beq	holed2
	bra	holed3
	.macro	TEXEL				| the next texel, to d7. No carry from one addition to another: emulated processors are slow at that
	move.l	%d0,%d6
	move.l	%d1,%d4
	swap	%d6
	swap	%d4
	add.l	%a4,%d0
	move.b	%d4,%d6
	add.l	%a5,%d1
	move.b	(%a1,%d6.w),%d7
	.endm
	.macro	PIXEL
	TEXEL
	move.w	(%a2,%d7.w*2),(%a0)+
	.endm
row:	ROWSTART next
	move.l	%a3,%d5
	sub.l	%a0,%d5
	subq.l	#8,%d5
	bcs.s	4f
3:	PIXEL				| four at a time: a branch costs more than a pixel on an emulated processor
	PIXEL
	PIXEL
	PIXEL
	subq.l	#8,%d5
	bcc.s	3b
4:	lsr.w	#2,%d5				| and what is left over. Bits by way of the carry: testing them is slow there, too
	bcc.s	5f
	PIXEL
5:	lsr.w	#1,%d5
	bcc.s	next
	PIXEL
	PIXEL
next:	subq.l	#1,4(%a6)
	bne	row
	movem.l	%d2/%d3,8(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.macro	HOLED name, mark, both			| both: the mark for two pixels
\name:	ROWSTART hnext\name
	move.l	%a3,%d5
	sub.l	%a0,%d5
	lsr.w	#2,%d5
	bcc.s	holes\name
	TEXEL				| an odd one first
	move.w	(%a2,%d7.w*2),%d5
	beq.s	1f
	.if	\mark
	eor.w	#\mark,%d5
	.endif
	move.w	%d5,(%a0)
1:	addq.l	#2,%a0
	cmp.l	%a0,%a3
	beq	hnext\name
holes\name:				| two at a time. Mostly both are to be seen, or both clear
	TEXEL
	move.w	(%a2,%d7.w*2),%d5
	swap	%d5
	TEXEL
	move.w	(%a2,%d7.w*2),%d5
	move.l	%d5,%d6
	sub.l	#0x00010001,%d6		| is there a 0 among them? Then a borrow shows
	not.l	%d5
	and.l	%d5,%d6
	not.l	%d5
	and.l	#0x80008000,%d6
	bne.s	clear\name
	.if	\mark
	eor.l	#\both,%d5
	.endif
	move.l	%d5,(%a0)+
	cmp.l	%a0,%a3
	bne	holes\name
hnext\name:
	subq.l	#1,4(%a6)
	bne	\name
	movem.l	%d2/%d3,8(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
clear\name:
	tst.l	%d5
	beq.s	3f
	tst.w	%d5
	beq.s	2f
	.if	\mark
	eor.w	#\mark,%d5
	.endif
	move.w	%d5,2(%a0)
	swap	%d5
	tst.w	%d5
	beq.s	3f
	bra.s	4f
2:	swap	%d5
4:
	.if	\mark
	eor.w	#\mark,%d5
	.endif
	move.w	%d5,(%a0)
3:	addq.l	#4,%a0
	cmp.l	%a0,%a3
	bne	holes\name
	bra	hnext\name
	.endm
	HOLED	holed, 0, 0
	HOLED	holed2, 0x20, 0x200020
	HOLED	holed3, 0x2000, 0x20002000

| Rows of a triangle with a texture that may be see-through, in the screen's format. The colours have bit 5 set if they are
	.globl	gpu_mix00, gpu_mix10, gpu_mix20, gpu_mix30, gpu_mix01, gpu_mix11, gpu_mix21, gpu_mix31
	.macro	ONTO at, ab, sw			| the colour in the low half of d5 onto the picture, unless it is clear
	moveq	#0,%d2
	move.w	%d5,%d2
	beq	3f
	moveq	#0x20,%d3
	and.l	%d2,%d3
	beq	1f
	eor.l	%d3,%d2
	moveq	#0,%d6
	move.w	\at(%a0),%d6
	.if	\sw
	ror.w	#8,%d6
	.endif
	and.l	#0xFFDF,%d6
	.if	\ab == 0			| half and half
	move.l	%d2,%d3
	and.l	%d6,%d3
	and.l	#0xF79E,%d2
	and.l	#0xF79E,%d6
	add.l	%d6,%d2
	and.l	#0x0841,%d3
	lsr.l	#1,%d2
	add.l	%d3,%d2
	.elseif	\ab == 2			| taken away
	move.l	%d6,%d3
	eor.l	%d2,%d3
	sub.l	%d2,%d6
	and.l	#0x10820,%d3
	add.l	#0x10820,%d6
	move.l	%d6,%d2
	sub.l	%d3,%d6
	and.l	#0x10820,%d6
	move.l	%d6,%d3
	sub.l	%d6,%d2
	lsr.l	#5,%d3
	sub.l	%d3,%d6
	and.l	%d6,%d2
	.else					| added, all of it or a quarter
	.if	\ab == 3
	lsr.l	#2,%d2
	and.l	#0x39C7,%d2
	.endif
	move.l	%d6,%d3
	eor.l	%d2,%d3
	and.l	#0xF79E,%d3
	lsr.l	#1,%d3
	move.l	%d3,%d4
	move.l	%d6,%d3
	and.l	%d2,%d3
	add.l	%d4,%d3
	add.l	%d6,%d2
	and.l	#0x8410,%d3
	add.l	%d3,%d3
	sub.l	%d3,%d2
	move.l	%d3,%d4
	lsr.l	#5,%d4
	sub.l	%d4,%d3
	or.l	%d3,%d2
	.endif
1:	moveq	#0x20,%d3			| the sixth bit of green repeats its first
	move.l	%d2,%d6
	lsr.l	#5,%d6
	and.l	%d3,%d6
	or.l	%d6,%d2
	.if	\sw
	ror.w	#8,%d2
	.endif
	move.w	%d2,\at(%a0)
3:
	.endm
	.macro	MIX name, ab, sw
\name:	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	move.l	56(%a6),%a1
	move.l	60(%a6),%a2
	move.l	52(%a6),%d0
	lsl.l	#8,%d0
	lsl.l	#4,%d0
	move.l	%d0,%a4
	move.l	48(%a6),%d1
	lsl.l	#4,%d1
	move.l	%d1,%a5
	moveq	#0,%d7
mrow\name:
	movem.l	8(%a6),%d2/%d3
	ROWSTART mnext\name
	movem.l	%d2/%d3,8(%a6)
	move.l	%a3,%d5
	sub.l	%a0,%d5
	lsr.w	#2,%d5
	bcc.s	mix\name
	TEXEL
	move.w	(%a2,%d7.w*2),%d5
	ONTO	0, \ab, \sw
	addq.l	#2,%a0
	cmp.l	%a0,%a3
	beq	mend\name
mix\name:					| two at a time: mostly both are clear
	TEXEL
	move.w	(%a2,%d7.w*2),%d5
	swap	%d5
	TEXEL
	move.w	(%a2,%d7.w*2),%d5
	tst.l	%d5
	beq	2f
	ONTO	2, \ab, \sw
	swap	%d5
	ONTO	0, \ab, \sw
2:	addq.l	#4,%a0
	cmp.l	%a0,%a3
	bne	mix\name
mend\name:
	subq.l	#1,4(%a6)
	bne	mrow\name
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
mnext\name:
	movem.l	%d2/%d3,8(%a6)
	subq.l	#1,4(%a6)
	bne	mrow\name
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.endm
	MIX	gpu_mix00, 0, 0
	MIX	gpu_mix10, 1, 0
	MIX	gpu_mix20, 2, 0
	MIX	gpu_mix30, 3, 0
	MIX	gpu_mix01, 0, 1
	MIX	gpu_mix11, 1, 1
	MIX	gpu_mix21, 2, 1
	MIX	gpu_mix31, 3, 1

| Rows of a smooth-shaded triangle. A run whose two ends come out the same colour is filled.
	.globl	gpu_smooth, gpu_smooth565, gpu_smooth565s
	.macro	SMOOTH name, mr, mg, mb, nat	| nat: 0 the PlayStation's format, 1 the screen's, 2 the same with its bytes exchanged
\name:					| (Smooth *t)
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	movem.l	56(%a6),%a3-%a5		| steps across
srow\name:	move.l	(%a6),%a0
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
	ble	snext\name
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
run\name:	move.l	%d0,%d3			| d3 = colour at its start
	and.l	#\mr,%d3
	move.l	%d1,%d4
	and.l	#\mg,%d4
	or.l	%d4,%d3
	move.l	%d2,%d4
	and.l	#\mb,%d4
	or.l	%d4,%d3
	subq.l	#1,%d6
	move.l	%a3,%d4			| and at its end
	muls.l	%d6,%d4
	add.l	%d0,%d4
	and.l	#\mr,%d4
	move.l	%a4,%d5
	muls.l	%d6,%d5
	add.l	%d1,%d5
	and.l	#\mg,%d5
	or.l	%d5,%d4
	move.l	%a5,%d5
	muls.l	%d6,%d5
	add.l	%d2,%d5
	and.l	#\mb,%d5
	or.l	%d5,%d4
	addq.l	#1,%d6
	cmp.l	%d3,%d4
	bne	differ\name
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
	.if	\nat
	move.w	%d3,%d4			| the sixth bit of green repeats its first
	lsr.w	#5,%d4
	and.w	#0x20,%d4
	or.w	%d4,%d3
	.if	\nat - 1
	ror.w	#8,%d3
	.endif
	.else
	or.w	70(%a6),%d3
	.endif
	move.w	%d3,%d4
	swap	%d3
	move.w	%d4,%d3
	move.l	%a0,%d4
	and.w	#2,%d4
	beq.s	4f
	move.w	%d3,(%a0)+
	subq.l	#1,%d6
4:	move.l	%d6,%d4
	lsr.l	#3,%d4			| eights, and a four in the carry
	bcc.s	7f
	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
7:	tst.l	%d4
	beq.s	6f
5:	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
	move.l	%d3,(%a0)+
	subq.l	#1,%d4
	bne.s	5b
6:	moveq	#1,%d4
	and.l	%d6,%d4
	lsr.w	#2,%d6
	bcc.s	8f
	move.l	%d3,(%a0)+
8:	tst.l	%d4
	beq.s	9f
	move.w	%d3,(%a0)+
9:	moveq	#16,%d6
	cmp.l	%d6,%d7
	bge	run\name
	move.l	%d7,%d6
	bne	run\name
snext\name:	subq.l	#1,4(%a6)
	bne	srow\name
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
differ\name:	cmp.l	#16,%d6
	ble.s	1f
	moveq	#16,%d6			| too long: look at it sixteen pixels at a time
	bra	run\name
1:	sub.l	%d6,%d7
	.if	\nat
	moveq	#0x20,%d5
	.else
	move.w	70(%a6),%d5
	.endif
	lea	(%a0,%d6.l*2),%a1	| end of the run
	move.l	#\mg,%d6
2:	swap	%d3			| pixel by pixel
	.if	\nat
	move.w	%d3,%d4
	lsr.w	#5,%d4
	and.w	%d5,%d4
	or.w	%d4,%d3
	.if	\nat - 1
	ror.w	#8,%d3
	.endif
	.else
	or.w	%d5,%d3
	.endif
	move.w	%d3,(%a0)+
	add.l	%a3,%d0
	add.l	%a4,%d1
	add.l	%a5,%d2
	move.l	%d0,%d3
	and.l	#\mr,%d3
	move.l	%d1,%d4
	and.l	%d6,%d4
	or.l	%d4,%d3
	move.l	%d2,%d4
	and.l	#\mb,%d4
	or.l	%d4,%d3
	cmp.l	%a0,%a1
	bne.s	2b
	bra.s	9b
	.endm
	SMOOTH	gpu_smooth, 0x001F0000, 0x03E00000, 0x7C000000, 0
	SMOOTH	gpu_smooth565, 0x001F0000, 0x07C00000, 0xF8000000, 1
	SMOOTH	gpu_smooth565s, 0x001F0000, 0x07C00000, 0xF8000000, 2
