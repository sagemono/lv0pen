	.text
	.globl	system_reset_entry
	.type	system_reset_entry,@function
system_reset_entry:
	mfspr	4,1023
	lis	5,53
	lis	3,0
	li	6,1
	ori	5,5,45508
	ori	3,3,11264
	stbx	6,4,5
1:	lwarx	5,0,3
	cmpwi	5,0
	bge+	2f
	stwcx.	4,0,3
	bne-	1b
	mr	5,4
2:	cmplw	4,5
	bne+	3f

	lis	3,54
	li	0,0
	ld	1,-20040(3)
	std	0,-20040(3)
	lis	2,53
	mfspr	3,305
	ori	2,2,41016
	stdu	0,-112(1)
	bl	lv1_start
	addi	1,1,112
	mtspr	304,3
	mr	13,3
	lis	3,54
	li	0,1
	stw	0,-20032(3)
	b	4f

3:	or	1,1,1
5:	lis	3,54
	lwz	4,-20032(3)
	cmplwi	4,0
	beq-	5b
	or	2,2,2
	isync
	lis	3,53
	li	4,0
	ori	3,3,45496
	or	1,1,1
6:	ldarx	1,0,3
	cmpldi	1,0
	beq-	6b
	stdcx.	4,0,3
	bne-	6b
	or	2,2,2
	isync
	lis	2,53
	li	3,0
	ori	2,2,41016
	stdu	3,-112(1)
	bl	lv1_start
	addi	1,1,112
	mtspr	304,3
	mr	13,3

4:	sync
	lis	3,54
	std	1,-20040(3)
	li	3,0
	ld	1,-27064(13)
	stdu	3,-112(1)
	addi	3,13,-28544
	bl	ppe_context__resume
	ld	3,-28392(13)
	ld	4,-28384(13)
	ld	5,-28376(13)
	ld	6,-28368(13)
	ld	7,-28360(13)
	bl	lv1_thread_main
7:	b	7b
	.size	system_reset_entry,.-system_reset_entry
