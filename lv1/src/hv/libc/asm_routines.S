#define FUNC(name) \
	.section ".opd","aw"; .align 3; .globl name; \
name:	.quad .name, .TOC.@tocbase, 0; \
	.text; .align 2; .globl .name; .type .name,@function; \
.name:
#define END(name) \
	.long 0; .long 1; .long 0; \
	.size .name,.-.name

FUNC(memcpy)
	mr	11,3
	cmpldi	5,32
	ble	.Ltail
	neg	0,11
	clrldi	0,0,61
	cmpldi	0,0
	beq	.Lwords
	subf	5,0,5
	mtctr	0
1:	lbz	0,0(4)
	addi	4,4,1
	stb	0,0(11)
	addi	11,11,1
	bdnz+	1b
.Lwords:
	neg	0,11
	clrldi	0,0,57
	cmpld	0,5
	bgt-	.Ltail
	cmpldi	0,0
	beq-	.Llines
	subf	5,0,5
	rldicl	0,0,61,3
	mtctr	0
1:	ld	0,0(4)
	addi	4,4,8
	std	0,0(11)
	addi	11,11,8
	bdnz+	1b
.Llines:
	cmpldi	1,5,1152
	rldicl	10,5,57,7
	clrldi	5,5,57
	cmpldi	10,0
	beq-	.Ltail
	ble	1,.Lshort
	li	0,8
	addi	10,10,-8
	mtctr	0
	li	0,1024
1:	dcbz	11,0
	nop
	bdnz+	1b
	mtctr	10
.Lfar:
	dcbt	4,0
	dcbz	11,0
	ld	6,0(4)
	ld	7,8(4)
	ld	8,16(4)
	ld	9,24(4)
	nop
	nop
	nop
	std	6,0(11)
	std	7,8(11)
	std	8,16(11)
	std	9,24(11)
	ld	6,32(4)
	ld	7,40(4)
	ld	8,48(4)
	ld	9,56(4)
	nop
	nop
	nop
	std	6,32(11)
	std	7,40(11)
	std	8,48(11)
	std	9,56(11)
	ld	6,64(4)
	ld	7,72(4)
	ld	8,80(4)
	ld	9,88(4)
	nop
	nop
	nop
	std	6,64(11)
	std	7,72(11)
	std	8,80(11)
	std	9,88(11)
	ld	6,96(4)
	ld	7,104(4)
	ld	8,112(4)
	ld	9,120(4)
	nop
	nop
	nop
	std	6,96(11)
	std	7,104(11)
	std	8,112(11)
	std	9,120(11)
	addi	11,11,128
	addi	4,4,128
	bdnz+	.Lfar
	li	10,8
.Lshort:
	mtctr	10
.Lline:
	ld	6,0(4)
	ld	7,8(4)
	ld	8,16(4)
	ld	9,24(4)
	nop
	nop
	nop
	std	6,0(11)
	std	7,8(11)
	std	8,16(11)
	std	9,24(11)
	ld	6,32(4)
	ld	7,40(4)
	ld	8,48(4)
	ld	9,56(4)
	nop
	nop
	nop
	std	6,32(11)
	std	7,40(11)
	std	8,48(11)
	std	9,56(11)
	ld	6,64(4)
	ld	7,72(4)
	ld	8,80(4)
	ld	9,88(4)
	nop
	nop
	nop
	std	6,64(11)
	std	7,72(11)
	std	8,80(11)
	std	9,88(11)
	ld	6,96(4)
	ld	7,104(4)
	ld	8,112(4)
	ld	9,120(4)
	nop
	nop
	nop
	std	6,96(11)
	std	7,104(11)
	std	8,112(11)
	std	9,120(11)
	addi	11,11,128
	addi	4,4,128
	bdnz+	.Lline
.Ltail:
	rldicl	0,5,61,3
	cmpldi	0,0
	clrldi	5,5,61
	beq-	2f
	mtctr	0
1:	ld	0,0(4)
	addi	4,4,8
	std	0,0(11)
	addi	11,11,8
	bdnz+	1b
2:	cmpldi	5,0
	beqlr
	mtctr	5
1:	lbz	0,0(4)
	addi	4,4,1
	stb	0,0(11)
	addi	11,11,1
	bdnz+	1b
	blr
END(memcpy)
	.align	4

FUNC(dump_registers_and_hang)
	stdu	1,-624(1)
	std	0,112(1)
	std	1,120(1)
	std	2,128(1)
	std	3,136(1)
	std	4,144(1)
	std	5,152(1)
	std	6,160(1)
	std	7,168(1)
	std	8,176(1)
	std	9,184(1)
	std	10,192(1)
	std	11,200(1)
	std	12,208(1)
	std	13,216(1)
	std	14,224(1)
	std	15,232(1)
	std	16,240(1)
	std	17,248(1)
	std	18,256(1)
	std	19,264(1)
	std	20,272(1)
	std	21,280(1)
	std	22,288(1)
	std	23,296(1)
	std	24,304(1)
	std	25,312(1)
	std	26,320(1)
	std	27,328(1)
	std	28,336(1)
	std	29,344(1)
	std	30,352(1)
	std	31,360(1)
	mflr	7
	std	7,640(1)
	ld	7,0(1)
	addi	8,1,112
	bl	.sub_2BA660
1:	b	1b
END(dump_registers_and_hang)

FUNC(get_stack_pointer)
	mr	3,1
	blr
END(get_stack_pointer)

FUNC(empty_routine)
	blr
END(empty_routine)
