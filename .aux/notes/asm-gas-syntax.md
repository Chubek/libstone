Understanding GAS x86-64 Assembly Syntax 💻

GAS (GNU Assembler) is the default assembler for the GNU Compiler Collection (GCC). When you compile C/C++ code with GCC on an x86-64 Linux system, the assembly output often uses GAS syntax, also known as AT&T syntax. It differs significantly from Intel syntax, which is commonly seen in Windows development.
Key Characteristics of AT&T Syntax

Here are the defining features of AT&T syntax:

Source before Destination: Instructions are generally in the format opcode source, destination. This is the opposite of Intel syntax.

Example: mov %eax, %ebx (Move the content of %eax into %ebx).

Register Names Prefixed with %: All register names begin with a percent sign, e.g., %rax, %rbx, %rcx.

Immediate Values Prefixed with $: Immediate (constant) values are prefixed with a dollar sign, e.g., mov $10, %eax (Move the value 10 into %eax).

Operand Size Suffixes: Instruction mnemonics often have a suffix indicating the operand size:

b for byte (8-bit)

w for word (16-bit)

l for long (32-bit)

q for quad (64-bit)

Example: movq $10, %rax (Move the 64-bit value 10 into %rax).

Memory Operands Parenthesized: Memory operands are specified using parentheses (). The general format for memory addressing is segment:offset(base, index, scale).

Example: movl (%rax), %ebx (Move the 32-bit value from the memory location pointed to by %rax into %ebx).

Example: movl $0x10(%rbp, %rcx, 4), %eax (Move the 32-bit value from memory address (%rbp + %rcx * 4 + 0x10) into %eax).

Registers

x86-64 architecture has 16 general-purpose registers, plus several special-purpose ones.
General-Purpose Registers (GPRs)

These registers can be used for various purposes, including storing data, addresses, and intermediate results. They are 64-bit by default, but can be accessed in smaller sizes.

64-bit (Quad)


32-bit (Long)


16-bit (Word)


8-bit (Byte)


Purpose (Common)

%rax


%eax


%ax


%al/%ah


Accumulator, return value

%rbx


%ebx


%bx


%bl/%bh


Base register (often preserved across calls)

%rcx


%ecx


%cx


%cl/%ch


Counter (for loops)

%rdx


%edx


%dx


%dl/%dh


Data register, used for 64-bit multiplication/division

%rsi


%esi


%si


%sil


Source index for string operations

%rdi


%edi


%di


%dil


Destination index for string operations, 1st argument

%rbp


%ebp


%bp


%bpl


Base pointer, frame pointer

%rsp


%esp


%sp


%spl


Stack pointer

%r8


%r8d


%r8w


%r8b


2nd argument

%r9


%r9d


%r9w


%r9b


3rd argument

%r10


%r10d


%r10w


%r10b


4th argument

%r11


%r11d


%r11w


%r11b


5th argument

%r12


%r12d


%r12w


%r12b


Callee-saved

%r13


%r13d


%r13w


%r13b


Callee-saved

%r14


%r14d


%r14w


%r14b


Callee-saved

%r15


%r15d


%r15w


%r15b


Callee-saved
Special-Purpose Registers

%rip: Instruction Pointer (Program Counter). Points to the next instruction to be executed. You cannot directly manipulate %rip.

%rflags: Flags Register. Contains status and control flags (e.g., Carry Flag, Zero Flag, Sign Flag, Overflow Flag).

Data Types and Sizes

As mentioned, operand size suffixes are crucial in AT&T syntax:

Byte (b): 8-bit (e.g., movb)

Word (w): 16-bit (e.g., movw)

Long (l): 32-bit (e.g., movl)

Quad (q): 64-bit (e.g., movq)

When no suffix is provided for an instruction that can operate on different sizes (like mov), the assembler usually infers the size from the destination operand. However, it's good practice to always specify the suffix for clarity and to avoid ambiguity.
Addressing Modes

These describe how the operand's effective address is calculated.

Immediate Addressing: The operand is a constant value.

movq $0xABC, %rax (Move the hexadecimal value 0xABC into %rax)

Register Addressing: The operand is the content of a register.

movq %rax, %rbx (Move the content of %rax into %rbx)

Direct Addressing: The operand is at a fixed memory address.

movl var_name, %eax (Move the 32-bit value from the memory location var_name into %eax)

Indirect Addressing (Register Indirect): The operand is at the memory address stored in a register.

movq (%rax), %rbx (Move the 64-bit value from the memory location pointed to by %rax into %rbx)

Base-Displacement Addressing: The operand is at an address calculated by adding a displacement (offset) to the content of a base register.

movl 8(%rbp), %eax (Move the 32-bit value from (%rbp + 8) into %eax)

Base-Index Addressing: The operand is at an address calculated by adding the content of a base register and an index register.

movl (%rbp, %rsi), %eax (Move the 32-bit value from (%rbp + %rsi) into %eax)

Scaled-Index Addressing: The operand is at an address calculated by adding a base register, an index register multiplied by a scale factor (1,2,4, or 8), and an optional displacement.

movl 0x10(%rbp, %rcx, 4), %eax (Move the 32-bit value from (%rbp + %rcx * 4 + 0x10) into %eax)

Common Instructions

Here's a list of frequently used instructions:
Data Movement

    mov{b,w,l,q} src, dest: Move data from src to dest.

        movq %rbx, %rax (Move 64-bit value from %rbx to %rax)

        movl $123, %ecx (Move 32-bit immediate 123 to %ecx)

    push{q} src: Push src onto the stack. Decrements %rsp by 8 and stores src at (%rsp).

        pushq %rbp

    pop{q} dest: Pop value from stack into dest. Loads dest from (%rsp) and increments %rsp by 8.

        popq %rbp

    lea{l,q} src, dest: Load Effective Address. Calculates the address of src and stores it in dest. This does not dereference memory.

        leaq (%rax, %rbx, 4), %rcx (Calculates %rax + %rbx * 4 and stores the address in %rcx)

Arithmetic Instructions

    add{b,w,l,q} src, dest: dest = dest + src

    sub{b,w,l,q} src, dest: dest = dest - src

    imul{b,w,l,q} src, dest: Signed multiply. dest = dest * src. Can also be used with one operand (imul src which multiplies src by %rax and stores the 128-bit result in %rdx:%rax).

    idiv{b,w,l,q} src: Signed divide. Divides %rdx:%rax (for q suffix) or %edx:%eax (for l suffix) by src. Quotient is in %rax (or %eax), remainder in %rdx (or %edx).

    inc{b,w,l,q} dest: Increment dest by 1.

    dec{b,w,l,q} dest: Decrement dest by 1.

    neg{b,w,l,q} dest: Negate dest (two's complement).

and{b,w,l,q} src, dest: Bitwise AND.

or{b,w,l,q} src, dest: Bitwise OR.

xor{b,w,l,q} src, dest: Bitwise XOR.

not{b,w,l,q} dest: Bitwise NOT (one's complement).

    shl{b,w,l,q} count, dest: Shift left.

    shr{b,w,l,q} count, dest: Logical shift right.

    sar{b,w,l,q} count, dest: Arithmetic shift right (preserves sign bit).

Control Flow Instructions

    cmp{b,w,l,q} op1, op2: Compare op2 with op1 by performing op2 - op1 and setting flags. The result is discarded.

    test{b,w,l,q} op1, op2: Bitwise AND op1 with op2 and set flags. The result is discarded. Often used to check if a register is zero or if specific bits are set.

    jmp label: Unconditional jump to label.

    Conditional Jumps (based on flags set by cmp or test):

        je label: Jump if Equal (ZF=1)

        jne label: Jump if Not Equal (ZF=0)

        jg label: Jump if Greater (signed)

        jge label: Jump if Greater or Equal (signed)

        jl label: Jump if Less (signed)

        jle label: Jump if Less or Equal (signed)

        ja label: Jump if Above (unsigned)

        jae label: Jump if Above or Equal (unsigned)

        jb label: Jump if Below (unsigned)

        jbe label: Jump if Below or Equal (unsigned)

        jz label: Jump if Zero (ZF=1)

        jnz label: Jump if Not Zero (ZF=0)

        js label: Jump if Sign (SF=1)

        jns label: Jump if Not Sign (SF=0)

        jo label: Jump if Overflow (OF=1)

        jno label: Jump if Not Overflow (OF=0)

    call label: Call a subroutine. Pushes %rip onto the stack and jumps to label.

    ret: Return from subroutine. Pops address from stack into %rip.

Directives

Directives (or pseudo-operations) are instructions to the assembler, not to the CPU. They control how the assembler processes the source code.

    .data: Marks the beginning of the data section (initialized data).

    .bss: Marks the beginning of the BSS section (uninitialized data).

    .text: Marks the beginning of the code section.

    .globl symbol: Declares symbol as a global symbol, making it visible to the linker (e.g., _start, main).

    .type symbol, @function: Declares symbol as a function.

    .size symbol, .-symbol: Specifies the size of a symbol.

    .quad value: Reserves 8 bytes and initializes it with value.

    .long value: Reserves 4 bytes and initializes it with value.

    .word value: Reserves 2 bytes and initializes it with value.

    .byte value: Reserves 1 byte and initializes it with value.

    .asciz "string": Reserves bytes for a null-terminated string.

    .align N: Aligns the next data item on an N-byte boundary.

    .rept count: Repeats a block of code count times.

    .endr: Ends a .rept block.

GAS Macros 🛠️

Macros in GAS assembly are like templates or shortcuts that allow you to define a sequence of instructions or directives and then use that sequence multiple times by simply calling the macro's name. They help make your code shorter, easier to read, and less prone to errors because you write the common code once.

There are two main ways to define and use macros in GAS:
1. Simple Macros (.macro and .endm)

This is the most common and straightforward type of macro. You define a block of code with a name and optionally some arguments, and then the assembler replaces each call to the macro with that block of code.

Syntax:

.macro macro_name arg1, arg2, ...
# Assembly instructions and directives
# Arguments are referenced as \arg1, \arg2, etc.
.endm

Purpose:

Code Reusability: Avoids writing the same sequence of instructions repeatedly.

Readability: Makes the assembly code look cleaner and more organized.

Parameterization: Allows you to pass different values or registers to the macro each time you use it.

Example: Let's create a macro to easily move a 64-bit value into a register.

    .macro mov_reg_q value, reg
        movq \value, \reg
    .endm

    .text
    .globl _start
    _start:
        mov_reg_q $100, %rax   # This expands to: movq $100, %rax
        mov_reg_q $200, %rbx   # This expands to: movq $200, %rbx
        # ... rest of the code
        movq $60, %rax
        movq $0, %rdi
        syscall

    In this example, \value and \reg are placeholders for the arguments passed to the macro.

2. Macros with Local Labels and Iteration (.req, .irp, .irpc)

Sometimes, a macro needs to use temporary labels (like for loops or conditional jumps) that shouldn't conflict if the macro is used multiple times. Also, you might want to repeat a sequence of instructions for a list of items.
Local Labels (%: and %)

To create a label that is unique to each expansion of a macro, you can use local: labels. These are defined by adding %: after the label name. When the macro is expanded, the assembler replaces %: with a unique number.

Example: A macro that jumps to a local label.

.macro my_conditional_jump value
cmpq $0, \value
je 1%:  # This is a local label
# some code if not equal
jmp 2%: # Another local label
1%:
# code if equal
2%:
# code after the jump
.endm

.text
.globl _start
_start:
movq $5, %rax
my_conditional_jump %rax # Expands with unique labels like 10001f, 10002f
movq $0, %rbx
my_conditional_jump %rbx # Expands with different unique labels like 10003f, 10004f
# ... rest of the code
movq $60, %rax
movq $0, %rdi
syscall

The f (forward) or b (backward) suffix on a local label (e.g., 1b or 1f) refers to the nearest local label with that number in the specified direction.

Temporary Register Names (.req and .endr)

When writing complex macros, you might need to use a temporary register without knowing if it's already in use by the calling code. .req allows you to assign an alias to a register, and .endr releases that alias. This helps avoid conflicts.

    Syntax:

    .req alias_name, register_name
    # Use alias_name as if it were register_name
    .endr

    Example:

    .macro add_three_regs reg1, reg2, reg3, dest_reg
        .req temp_reg, %r10  # Assign %r10 as 'temp_reg'
        movq \reg1, \dest_reg
        addq \reg2, \dest_reg
        addq \reg3, \dest_reg
        .endr                # Release 'temp_reg'
    .endm

    .text
    .globl _start
    _start:
        movq $1, %r8
        movq $2, %r9
        movq $3, %r11
        add_three_regs %r8, %r9, %r11, %rax # Adds %r8, %r9, %r11 into %rax
        # ... rest of the code
        movq $60, %rax
        movq $0, %rdi
        syscall

Iteration Macros (.irp and .irpc)

These directives allow you to repeat a block of code for each item in a list or each character in a string.

    .irp (Iterate for parameters): Repeats a block of code, substituting a parameter with each element from a list.

        Syntax:

        .irp parameter, list_of_elements
            # Code block using \parameter
        .endr

        Example: A macro to push multiple registers onto the stack.

        .macro push_multiple_regs regs:vararg
            .irp reg, \regs
                pushq \reg
            .endr
        .endm

        .text
        .globl _start
        _start:
            movq $1, %rax
            movq $2, %rbx
            movq $3, %rcx
            push_multiple_regs %rax, %rbx, %rcx # Pushes %rax, then %rbx, then %rcx
            # ...
            popq %rcx
            popq %rbx
            popq %rax
            # ... rest of the code
            movq $60, %rax
            movq $0, %rdi
            syscall

        Here, regs:vararg means regs can take a variable number of arguments.

    .irpc (Iterate for characters): Repeats a block of code, substituting a parameter with each character from a string.

        Syntax:

        .irpc parameter, string
            # Code block using \parameter
        .endr

        Example: A macro to print each character of a string (conceptual, as printing is complex in pure assembly).

        .macro print_chars text_string
            .irpc char, \text_string
                # Assume a 'print_char' function exists
                # movb $'char', %dil # This won't work directly with 'char' as a character
# call print_char
.endr
.endm

# This example is more illustrative of .irpc usage than a runnable print function
# A real print function would involve system calls and more setup.

Example Program: Summing Two Numbers (with Simple Macro)

This example demonstrates basic data movement, arithmetic, and calling conventions for a simple program that adds two numbers and exits, now using a simple macro.

# File: sum_with_macro.s

.data           # Data section
num1: .quad 10  # Define a 64-bit integer 'num1' with value 10
num2: .quad 20  # Define a 64-bit integer 'num2' with value 20
result: .quad 0 # Define a 64-bit integer 'result' initialized to 0

.macro exit_program status
# syscall number for exit is 60
movq $60, %rax
# exit status is in %rdi
movq \status, %rdi
syscall
.endm

.text           # Code section
.globl _start   # Declare _start as a global symbol (entry point for Linux)

_start:
# Load num1 into %rax
movq num1, %rax

# Load num2 into %rbx
movq num2, %rbx

# Add %rbx to %rax (rax = rax + rbx)
addq %rbx, %rax

# Store the result from %rax into the 'result' variable in memory
movq %rax, result

# Exit the program using the macro
exit_program $0 # Exit with status 0

To assemble and run this program on Linux:

Save: Save the code as sum_with_macro.s.

Assemble: as -o sum_with_macro.o sum_with_macro.s

Link: ld -o sum_with_macro sum_with_macro.o

Run: ./sum_with_macro

You won't see any output directly, but you can check the exit status (which is 0 in this case) using echo $? in your shell.
Conclusion

GAS macros are powerful tools that enhance the readability, maintainability, and reusability of your assembly code. By understanding both simple macros and those that leverage local labels and iteration, you can write more efficient and organized assembly programs. Keep practicing with small examples and refer to the official documentation for more advanced topics!