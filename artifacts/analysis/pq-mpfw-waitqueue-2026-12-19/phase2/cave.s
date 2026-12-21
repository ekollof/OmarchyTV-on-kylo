/* PQ_MPFW waitqueue cave for ntkdriver_nondovi.ko runtime patch.
 * Installed at KER_OSD_DrvInit (.init.text dead after load).
 * All external calls go through literal words patched at install
 * time with runtime kernel/module VAs (see
 * tools/boot/pq-waitqueue-runtime-patch.sh).
 *
 * cave_wait(r0 = ms): timed wait on AnnowaitQueueHead, mirroring
 * PQ_OS_Waitqueue_wait but with schedule_timeout_interruptible.
 * Head init is manual (INIT_LIST_HEAD stores only; the spinlock
 * word stays zero = unlocked): calling PQ_OS_Waitqueue_init from
 * the cave clobbered cave word9 with a code pointer and faulted
 * at cave+0x24 on re-entry (live 2026-12-21, writer inside the
 * init call chain — avoid it). init_wait_entry(&wait) is called
 * explicitly before prepare_to_wait_event, mirroring
 * PQ_OS_Waitqueue_wait asm (single-arg in this kernel; prepare
 * does not init the entry here).
 * cave_notify: tail-called from PLAT_PQ_Mpfw_SignalHandler epilogue;
 * ends with the displaced `ldm sp,{fp,sp,pc}` so the handler's
 * frame unwinds exactly as stock.
 */
	.arm
	.text
	.global cave_wait
	.global cave_notify
	.global lit_wq, lit_iwe, lit_prepare, lit_sched, lit_finish
	.global lit_msecs, lit_notify

cave_wait:
	push {r4, r5, r6, lr}
	mov r4, r0
	ldr r5, lit_wq
	ldr r6, [r5, #0x10]
	cmp r6, #0
	bne .Lwait
	add r6, r5, #0x10
	str r6, [r5, #0x10]
	str r6, [r5, #0x14]
.Lwait:
	sub sp, sp, #20
	mov r6, sp
	mov r0, r6
	ldr ip, lit_iwe
	blx ip
	mov r0, r5
	mov r1, r6
	mov r2, #1
	ldr ip, lit_prepare
	blx ip
	cmp r0, #0
	bne .Lout
	mov r0, r4
	ldr ip, lit_msecs
	blx ip
	ldr ip, lit_sched
	blx ip
	mov r0, r5
	mov r1, r6
	ldr ip, lit_finish
	blx ip
.Lout:
	add sp, sp, #20
	pop {r4, r5, r6, lr}
	bx lr

cave_notify:
	push {lr}
	ldr r0, lit_wq
	ldr ip, lit_notify
	blx ip
	pop {lr}
	.word 0xe89da800

	.align 2
lit_wq:		.word 0
lit_iwe:	.word 0
lit_prepare:	.word 0
lit_sched:	.word 0
lit_finish:	.word 0
lit_msecs:	.word 0
lit_notify:	.word 0
