#ifdef __linux__
#include <asm/unistd.h>

// Use the selected target's kernel numbers. Slice arguments arrive as
// (address, length). Zen checked the write offset and the path terminator.
.text
.macro entry name, number
    .globl zen_linux_\name
    .type zen_linux_\name, %function
zen_linux_\name:
#if defined(__aarch64__)
    .ifc \name, write
        add x1, x1, x3
        sub x2, x2, x3
    .endif
    .ifc \name, openat
        mov x2, x3
        mov x3, x4
    .endif
    mov x8, #\number
    b .Lkernel
#elif defined(__x86_64__)
    .ifc \name, write
        addq %rcx, %rsi
        subq %rcx, %rdx
    .endif
    .ifc \name, openat
        movl %ecx, %edx
        movl %r8d, %ecx
    .endif
    movl $\number, %eax
    jmp .Lkernel
#else
#error "std.syscall requires Linux arm64 or x86-64"
#endif
    .size zen_linux_\name, .-zen_linux_\name
.endm

entry read, __NR_read
entry write, __NR_write
entry openat, __NR_openat
entry close, __NR_close
entry mmap, __NR_mmap
entry munmap, __NR_munmap

.Lkernel:
#if defined(__aarch64__)
    svc #0
#elif defined(__x86_64__)
    movq %rcx, %r10  // Linux takes argument four in r10.
    syscall
#endif
    ret
.section .note.GNU-stack,"",%progbits
#endif
