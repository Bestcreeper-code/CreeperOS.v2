.section .text
.global _start
_start:
    xor %ebp, %ebp
    mov %rsp, %rdi
    lea main(%rip), %rsi
    and $-16, %rsp
    call __mlibc_entry
    ud2

.section .data
.global __dso_handle
__dso_handle:
    .quad 0

.section .note.GNU-stack,"",%progbits
