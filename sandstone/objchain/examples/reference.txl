obj::target elf64-x86-64
obj::section .data progbits {alloc write} 8
obj::symbol payload_ptr global object 8
obj::zero 8
obj::reloc 0 ABS64 payload
obj::import payload
obj::section .note.GNU-stack progbits {} 1
