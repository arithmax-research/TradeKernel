/* TradeKernel v2 (x86_64) — Multiboot2 UEFI Entry
 * Requests a 1280x720x32 linear RGBA framebuffer from GRUB2 UEFI
 * and enters directly in 64-bit long mode.
 */

.set MB2_MAGIC,      0xE85250D6
.set MB2_ARCH_I386,  0
.set MB2_HEADER_LEN, (mb2_header_end - mb2_header_start)
.set MB2_CHECKSUM,   -(MB2_MAGIC + MB2_ARCH_I386 + MB2_HEADER_LEN)

.section .multiboot2, "a"
.align 8
mb2_header_start:
    .long MB2_MAGIC
    .long MB2_ARCH_I386
    .long MB2_HEADER_LEN
    .long MB2_CHECKSUM

    /* Tag 5: Framebuffer request (1920x1080x32 Full-HD RGBA) */
    .align 8
    .short 5        /* type = framebuffer */
    .short 0        /* flags */
    .long 20        /* size */
    .long 1920      /* width */
    .long 1080      /* height */
    .long 32        /* depth (bpp) */

    /* Tag 7: EFI boot services (keep 64-bit long mode active for Tag 9) */
    .align 8
    .short 7        /* type = EFI boot services */
    .short 0        /* flags */
    .long 8         /* size */

    /* Tag 9: EFI amd64 entry address */
    .align 8
    .short 9        /* type = EFI amd64 entry */
    .short 0        /* flags */
    .long 12        /* size */
    .long _start64  /* 32-bit physical entry address */

    /* End tag */
    .align 8
    .short 0
    .short 0
    .long 8
mb2_header_end:

.section .bss
.align 16
stack_bottom:
    .skip 65536     /* 64 KiB kernel stack */
stack_top:

.section .text
.code64
.global _start64
.extern kmain

_start64:
    cli
    /* Save Multiboot2 magic (rax) and info pointer (rbx) into SysV args */
    mov %rax, %rdi
    mov %rbx, %rsi

    /* Set up 64-bit stack */
    lea stack_top(%rip), %rsp
    and $-16, %rsp

    /* Enable SSE/SSE2 so C code can use fast SIMD copies */
    mov %cr0, %rax
    and $~(1 << 2), %ax     /* Clear EM */
    or  $(1 << 1), %ax      /* Set MP */
    mov %rax, %cr0
    mov %cr4, %rax
    or  $(3 << 9), %rax     /* Set OSFXSR and OSXMMEXCPT */
    mov %rax, %cr4

    call kmain

.halt:
    cli
    hlt
    jmp .halt
