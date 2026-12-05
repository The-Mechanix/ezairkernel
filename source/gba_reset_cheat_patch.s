@ AIR A04: equivalent KEYINPUT halfword and count-down cheat-loop optimization.
@;--------------------------------------------------------------------
	.section   	.iwram,"ax",%progbits
		
	.global  CHEAT_ReplaceIRQ_start
	.global  CHEAT_ReplaceIRQ_end
	.global  CHEAT_Return_address_L

	@.global  CHEAT_Reset_key
	@.global	 CHEAT_switch
	
	.global	 Cheat_count
	.global	 CHEAT
	.global  no_CHEAT_end

	
REG_BASE		= 0x4000000
REG_DISPCNT		= 0x00
REG_DISPSTAT	= 0x04
REG_VCOUNT		= 0x06
REG_BG0CNT		= 0x08
REG_BG1CNT		= 0x0A
REG_BG2CNT		= 0x0C
REG_BG3CNT		= 0x0E
REG_BG0HOFS		= 0x10
REG_BG0VOFS		= 0x12
REG_BG1HOFS		= 0x14
REG_BG1VOFS		= 0x16
REG_BG2HOFS		= 0x18
REG_BG2VOFS		= 0x1A
REG_BG3HOFS		= 0x1C
REG_BG3VOFS		= 0x1E
REG_WIN0H		= 0x40
REG_WIN1H		= 0x42
REG_WIN0V		= 0x44
REG_WIN1V		= 0x46
REG_WININ		= 0x48
REG_WINOUT		= 0x4A
REG_BLDCNT		= 0x50
REG_BLDALPHA	= 0x52
REG_BLDY		= 0x54
REG_SOUND1CNT_L	= 0x60
REG_SOUND1CNT_H	= 0x62
REG_SOUND1CNT_X	= 0x64
REG_SOUND2CNT_L	= 0x68
REG_SOUND2CNT_H	= 0x6C
REG_SOUND3CNT_L	= 0x70
REG_SOUND3CNT_H	= 0x72
REG_SOUND3CNT_X	= 0x74
REG_SOUND4CNT_L	= 0x78
REG_SOUND4CNT_H	= 0x7c
REG_SOUNDCNT_L		= 0x80
REG_SOUND2CNT_H		= 0x82
REG_SOUNDCNT_X		= 0x84
REG_SOUNDBIAS		= 0x88
REG_WAVE_RAM0_L		= 0x90
REG_FIFO_A_L	= 0xA0
REG_FIFO_A_H	= 0xA2
REG_FIFO_B_L	= 0xA4
REG_FIFO_B_H	= 0xA6
REG_DM0SAD		= 0xB0
REG_DM0DAD		= 0xB4
REG_DM0CNT_L	= 0xB8
REG_DM0CNT_H	= 0xBA
REG_DM1SAD		= 0xBC
REG_DM1DAD		= 0xC0
REG_DM1CNT_L	= 0xC4
REG_DM1CNT_H	= 0xC6
REG_DM2SAD		= 0xC8
REG_DM2DAD		= 0xCC
REG_DM2CNT_L	= 0xD0
REG_DM2CNT_H	= 0xD2
REG_DM3SAD		= 0xD4
REG_DM3DAD		= 0xD8
REG_DM3CNT_L	= 0xDC
REG_DM3CNT_H	= 0xDE
REG_TM0D		= 0x100
REG_TM0CNT		= 0x102
REG_IE			= 0x200
REG_IF			= 0x202
REG_P1			= 0x130
REG_P1CNT		= 0x132
REG_WAITCNT		= 0x204

@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;	
	.arm
CHEAT_ReplaceIRQ_start:
	MOV             R0, #0x4000000
	ADR             R1, CHEAT_irq
	STR             R1, [R0,#-4] @; 0x3FFFFFC = RTS_irq;
	LDR             R0, =0x12345678
	BX              R0
	.align
CHEAT_Return_address_L:
	.ltorg 			@;return address need modify
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
spend_0x80:
	.word 0x0203FE00   @; default
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
CHEAT_irq:
	LDR			R1, [R0,#0x200]
	TST			R1, #0x10000
	TSTEQ		R1, #0x10000000
	LDREQ		PC, [R0,#-0xC]			@;old_interrupt_handler

	mov		r2,#REG_P1 @ ARM7 LDRH immediate is only 8 bits; use an offset register.
	ldrh	r2,[r0,r2] @ Same low halfword, without two masks.
	
	.global AirResetBranch, AirCheatCheck, AirChainIRQ
	cmp r2,#0xF7			@ L+R+Start
AirResetBranch:				@ Replaced with NOP if reset is disabled.
	beq reset_now
AirCheatCheck:				@ Chain immediately when there are no cheats.
	cmp r2,#0xFB			@ L+R+Select
	beq Set_cheat_switch	


	@ A04: bit0 is enabled; bit1 latches the existing cheat chord. No new RAM.
	adrl 		r2,CheatONOFF
	ldr 		r2,[r2]
	ldr 		r2,[r2]
	tst		r2,#2
	bne		Release_cheat_key
Check_cheat_enabled:
	and		r2,r2,#1
	cmp 		r2,#1
	bne 		nocheat
	stmfd   SP!, {r4-r6}	
	adrl 		r5,CHEAT
	adrl		r6,Cheat_count
	ldr			r2,[r6]
	cmp		r2,#0
	beq			cheat_loop_end
cheat_loop:
	ldmia   r5!,{r3-r4}
	strb		r4,[r3]
	subs	r2,r2,#0x01
	bne			cheat_loop
cheat_loop_end:
	ldmfd   SP!, {r4-r6}
nocheat:
AirChainIRQ:
	ldr 		pc,[r0,#-(0x04000000-0x03FFFFF4)] @;to normal IRQ routine									
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
reset_now:
	@ Disable interrupts and all DMA before copying or remapping game memory.
	mov r2,#0
	add r3,r0,#0x200
	strh r2,[r3,#8]
	strh r2,[r0,#REG_DM0CNT_H]
	strh r2,[r0,#REG_DM1CNT_H]
	strh r2,[r0,#REG_DM2CNT_H]
	strh r2,[r0,#REG_DM3CNT_H]
	adr r1,reset_code
	adr r3,reset_end
	mov r2,#0x02000000
copy_loop:
	ldr r0,[r1],#4
	str r0,[r2],#4
	cmp r1,r3
	blt copy_loop
	mov r0,#0x02000000
	add r0,r0,#1
	bx r0
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
	.align	
	.thumb
reset_code:
	mov r0,#0x20
	lsl r3,r0,#22 @;#0x8000000 r3
	lsl r0,r0,#12 @;#0x0020000
	add r4,r3,r0  @;#0x8020000 r4
	add r5,r4,r0  @;#0x8040000 r5
	lsl r1,r0,#8  @;#0x2000000
	add r2,r3,r1  @;#0xa000000
	lsr r1,r3,#4  @;#0x0800000
	sub r6,r2,r1  @;#0x9800000
	lsr r1,r1,#4  @;#0x0080000
	add r6,r6,r1  @;#0x9880000 r6
	sub r2,r2,r0  @;#0x9fe0000 r2
	sub r7,r2,r0  @;#0x9fc0000 r7

	mov r0,#210
	lsl r0,r0,#8  @;0xd200 r0
	mov r1,#21
	lsl r1,r1,#8  @;0x1500 r1

	strh r0,[r2]
	strh r1,[r3]
	strh r0,[r4]
	strh r1,[r5]

	mov r0,#1			@ Existing Air OS page 0, mode 1.
	strh r0,[r6]
	strh r1,[r7]

	mov r0,#0xfc			@ RegisterRamReset preserves the executing stub.
	swi 0x01
	ldr r1,rom_boot_flag
	mov r0,#0
	strb r0,[r1]			@ SoftReset to cartridge ROM.
	swi 0x00
	.align
rom_boot_flag:
	.word 0x03007FFA
reset_end:
@;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
	.arm
	.align
@;------------------------------------------------------
@;------------------------------------------------------
@;------------------------------------------------------
@;------------------------------------------------------
@;------------------------------------------------------
@;------------------------------------------------------
@ A04: clear the held bit only after the chord is released. Preserve r3.
Release_cheat_key:
	stmfd	sp!,{r3}
	bic		r3,r2,#2
	adrl	r2,CheatONOFF
	ldr		r2,[r2]
	str		r3,[r2]
	mov		r2,r3
	ldmfd	sp!,{r3}
	b		Check_cheat_enabled

Set_cheat_switch:
	adr		r2,CheatONOFF
	ldr		r2,[r2]
	ldr		r3,[r2]
	tst		r3,#2
	bne		Cheat_key_still_held
	add		r3,r0,#0x200 @ IME is REG_BASE+0x208, not decimal208 (DMA2 count).
	mov		r2,#0
	strh	r2,[r3,#8]
	adr		r2,CheatONOFF
	ldr		r2,[r2]
	ldr		r3,[r2]
	cmp		r3,#1 @ Preserve the original fresh-toggle flags at the IRQ continuation.
	eor		r3,r3,#1
	orr		r3,r3,#2
	str		r3,[r2]
	add		r3,r0,#0x200
	mov		r2,#1
	strh	r2,[r3,#8]
	mov		r3,r0
	b		nocheat
Cheat_key_still_held:
	and		r2,r3,#1
	mov		r3,r0
	b		Check_cheat_enabled

	.ltorg	
	@;--------------
CheatONOFF:	
	.word	 0x03007FE0
	@;===================================================	

	.align	
;CHEAT_switch: 
	;.word 0x00000000
Cheat_count:
	.word 0x00000000	
no_CHEAT_end:
CHEAT:
	.space 0x400
	.align
CHEAT_ReplaceIRQ_end:
   .end
