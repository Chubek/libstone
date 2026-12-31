.globl _start
.text
_start:
    mov $42, %edi
    mov $60, %eax
    syscall
