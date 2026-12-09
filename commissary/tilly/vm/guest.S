.section .text.boot,"ax",@progbits
.global _start
.type _start,@function
_start:
    cli
    cld
    and $-16, %rsp
    call guest_main
    hlt
.size _start, .-_start
.section .note.GNU-stack,"",@progbits
