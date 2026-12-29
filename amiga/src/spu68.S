| The voice mixer: four-point interpolation and two volumes, 25 instructions a sample.
	.text
	.even
	.globl	spu_mix68
spu_mix68:				| (MixArg *a)
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	movem.l	(%a6),%a4/%a5		| mix, samples
	move.l	%a5,%a0
	move.l	16(%a6),%d0
	lea	(%a4,%d0.l*8),%a5	| end of the mix
	move.l	8(%a6),%d7		| position and step, 20.12: turned round so that the
	moveq	#12,%d0			| fraction is on top and the whole part is the low word
	ror.l	%d0,%d7
	move.l	12(%a6),%d2
	ror.l	%d0,%d2
	movem.l	20(%a6),%d4/%d5		| volumes
	move.l	28(%a6),%a1		| interpolation table
	moveq	#0,%d3
	moveq	#24,%d6
1:	move.l	%d7,%d0
	lsr.l	%d6,%d0
	lea	(%a0,%d7.w*2),%a2
	lea	(%a1,%d0.l*8),%a3
	add.l	%d2,%d7
	addx.l	%d3,%d7			| the fraction's carry goes into the whole part
	move.w	(%a2)+,%d0
	muls.w	(%a3)+,%d0
	move.w	(%a2)+,%d1
	muls.w	(%a3)+,%d1
	add.l	%d1,%d0
	move.w	(%a2)+,%d1
	muls.w	(%a3)+,%d1
	add.l	%d1,%d0
	move.w	(%a2),%d1
	muls.w	(%a3),%d1
	add.l	%d1,%d0
	add.l	%d0,%d0
	swap	%d0
	move.w	%d0,%d1
	muls.w	%d4,%d0
	muls.w	%d5,%d1
	add.l	%d0,(%a4)+
	add.l	%d1,(%a4)+
	cmp.l	%a4,%a5
	bne.s	1b
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
