| Getting a frame to the RTG screen. Colours go through a table whose index is the signed 16-bit PS1 pixel.
	.text
	.even
	.globl	blit_512_640, blit_copy, blit_512_640_2
blit_512_640_2:				| (const UWORD *src, ULONG *dst1, ULONG *dst2, const UWORD *middle_of_table): the same, to two lines at once
	movem.l	%d2-%d4/%a2-%a3,-(%sp)
	movem.l	24(%sp),%a0-%a3
	moveq	#63,%d4
1:	move.l	(%a0)+,%d0		| a b
	move.w	(%a3,%d0.w*2),%d2
	swap	%d0
	move.w	(%a3,%d0.w*2),%d1
	swap	%d1
	move.w	%d2,%d1
	move.l	(%a0)+,%d0		| c d
	move.l	%d1,(%a1)+		| a b
	move.w	(%a3,%d0.w*2),%d2
	swap	%d0
	move.l	%d1,(%a2)+
	move.w	(%a3,%d0.w*2),%d1
	swap	%d1
	move.w	%d2,%d1
	swap	%d2
	move.l	(%a0)+,%d0		| e f
	move.l	%d1,(%a1)+		| c d
	move.w	(%a3,%d0.w*2),%d3
	swap	%d0
	move.l	%d1,(%a2)+
	move.w	(%a3,%d0.w*2),%d2
	swap	%d3
	move.l	(%a0)+,%d0		| g h
	move.l	%d2,(%a1)+		| d e
	move.w	(%a3,%d0.w*2),%d1
	swap	%d0
	move.l	%d2,(%a2)+
	move.w	(%a3,%d0.w*2),%d3
	move.w	%d1,%d2
	swap	%d1
	move.l	%d3,(%a1)+		| f g
	move.w	%d2,%d1
	move.l	%d3,(%a2)+
	move.l	%d1,(%a1)+		| h h
	move.l	%d1,(%a2)+
	dbra	%d4,1b
	movem.l	(%sp)+,%d2-%d4/%a2-%a3
	rts
blit_512_640:				| (const UWORD *src, UWORD *dst, const UWORD *middle_of_table): every fourth pixel twice
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	move.l	%a2,-(%sp)
	move.l	16(%sp),%a2
	move.l	%d2,-(%sp)
	moveq	#63,%d2
1:
	.rept	2
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),(%a1)+
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),(%a1)+
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),(%a1)+
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),%d1
	move.w	%d1,(%a1)+
	move.w	%d1,(%a1)+
	.endr
	dbra	%d2,1b
	move.l	(%sp)+,%d2
	move.l	(%sp)+,%a2
	rts
blit_copy:				| (const ULONG *src, ULONG *dst, long pixels / 16)
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	move.l	12(%sp),%d0
1:	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	move.l	(%a0)+,(%a1)+
	subq.l	#1,%d0
	bne.s	1b
	rts

| One screen pixel for each game pixel, straight to the card two at a time
	.globl	blit_plain, blit_double
blit_plain:				| (const UWORD *src, ULONG *dst, const UWORD *middle_of_table, long pixels / 8)
	movem.l	%d2/%a2,-(%sp)
	movem.l	12(%sp),%a0-%a2
	move.l	24(%sp),%d2
1:
	.rept	4
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),%d1
	swap	%d1
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),%d1
	move.l	%d1,(%a1)+
	.endr
	subq.l	#1,%d2
	bne.s	1b
	movem.l	(%sp)+,%d2/%a2
	rts
blit_double:				| the same, but every pixel twice
	movem.l	%d2/%a2,-(%sp)
	movem.l	12(%sp),%a0-%a2
	move.l	24(%sp),%d2
1:
	.rept	8
	move.w	(%a0)+,%d0
	move.w	(%a2,%d0.w*2),%d1
	move.w	%d1,%d0
	swap	%d1
	move.w	%d0,%d1
	move.l	%d1,(%a1)+
	.endr
	subq.l	#1,%d2
	bne.s	1b
	movem.l	(%sp)+,%d2/%a2
	rts
