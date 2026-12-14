Here’s a practical, step-by-step guide with code samples and instructions for setting up Exception Level (EL) stacks, memory-mapping the vector table, and setting IRQ handlers on ARM Cortex-A (ARMv7-A/ARMv8-A) using GNU tools (`gcc`, `ld`, `gas`).  
I’ll use a bare-metal style for clarity (typical for embedded, OS kernels, etc).

---

## 1. Memory-map Exception Level Stacks

Each exception mode (e.g., Supervisor, IRQ, FIQ, Abort, Undefined, System) has its own stack pointer (`sp`) in ARMv7-A. You must allocate memory for each stack and set `sp` when switching to the corresponding mode.

### Assembly Example (ARMv7-A)

```assembly name=startup.s
.section .bss
.align 3

.global _stack_end
.global _stack_svc
.global _stack_irq
.global _stack_abt
.global _stack_und
.global _stack_fiq
.global _stack_usr

_stack_end:    .skip 0x2000   // Reserve 8 KB for stacks (total)
_stack_svc:    .skip 0x400    // 1 KB Supervisor mode
_stack_irq:    .skip 0x400    // 1 KB IRQ mode
_stack_abt:    .skip 0x400    // 1 KB Abort mode
_stack_und:    .skip 0x400    // 1 KB Undefined mode
_stack_fiq:    .skip 0x400    // 1 KB FIQ mode
_stack_usr:    .skip 0x400    // 1 KB User mode

.section .text
.global _start

_start:
// Set stack pointer for each mode
CPS #0x13         // Supervisor
LDR sp, =_stack_svc + 0x400

CPS #0x12         // IRQ
LDR sp, =_stack_irq + 0x400

CPS #0x17         // Abort
LDR sp, =_stack_abt + 0x400

CPS #0x1B         // Undefined
LDR sp, =_stack_und + 0x400

CPS #0x11         // FIQ
LDR sp, =_stack_fiq + 0x400

CPS #0x10         // User
LDR sp, =_stack_usr + 0x400

// Return to Supervisor or desired mode to continue setup
CPS #0x13
```

**Instruction:**  
- Place this in your startup assembly (`startup.s`).  
- Link it with your code and ensure your linker script puts the stack section in RAM.

---

## 2. Memory-map the Interrupt Vector Table

The ARM exception vector table is usually at `0x00000000` or `0xFFFF0000`. You must ensure your linker puts your vector table at the desired address.

### Assembly Vector Table Example

```assembly name=vectors.s
.section .vectors, "ax"
.align 5

.global _vector_table

_vector_table:
LDR pc, =reset_handler          // 0x00 Reset
LDR pc, =undefined_handler      // 0x04 Undefined Instruction
LDR pc, =swi_handler            // 0x08 SWI
LDR pc, =prefetch_abort_handler // 0x0C Prefetch Abort
LDR pc, =data_abort_handler     // 0x10 Data Abort
NOP                             // 0x14 Reserved
LDR pc, =irq_handler            // 0x18 IRQ
LDR pc, =fiq_handler            // 0x1C FIQ
```

### Linker Script Excerpt

```ld name=linker.ld
SECTIONS
{
. = 0x00000000;
.vectors : { *(.vectors) }

. = 0x8000; /* example: place code after vectors */
.text : { *(.text*) }
.bss : { *(.bss*) }
}
```

**Instruction:**  
- Use `ld` with your custom linker script:  
```sh
arm-none-eabi-ld -T linker.ld -o image.elf objects.o
```

---

## 3. Set IRQ Handlers

You direct the vector table’s IRQ entry to your IRQ handler.

### Example IRQ Handler in C

```c name=irq_handler.c
void irq_handler(void) {
// Read interrupt source (from GIC or VIC)
// Service interrupt
// Clear or acknowledge interrupt in peripheral and GIC
while (1) {}; // Hang or return, depending on your system
}
```

### Assembly Forward to C Handler

```assembly name=irq_entry.s
.global irq_handler
irq_handler_asm:
SUB lr, lr, #4       // ARM: fix return address
STMFD sp!, {r0-r12, lr}
BL irq_handler
LDMFD sp!, {r0-r12, lr}
SUBS pc, lr, #0      // Return from exception
```

**Instruction:**  
- In your vector table, point IRQ vector to `irq_handler_asm`.
- Implement the handler logic in C.

---

## Example: Minimal Project Structure

```
project/
|-- startup.s         # Stack setup
|-- vectors.s         # Vector table
|-- irq_entry.s       # IRQ entry + forwarder
|-- irq_handler.c     # C handler
|-- linker.ld         # Linker script
```

---

## Compile, Link, and Run

```sh
arm-none-eabi-as -o startup.o startup.s
arm-none-eabi-as -o vectors.o vectors.s
arm-none-eabi-as -o irq_entry.o irq_entry.s
arm-none-eabi-gcc -c -o irq_handler.o irq_handler.c
arm-none-eabi-ld -T linker.ld -o image.elf startup.o vectors.o irq_entry.o irq_handler.o
```

To run in QEMU (Cortex-A15, as example):

```sh
qemu-system-arm -M virt -cpu cortex-a15 -kernel image.elf -nographic
```

---

## Summary Table

| Step          | What You Do                              | How (GNU tools) |
|---------------|------------------------------------------|-----------------|
| Stack setup   | Allocate stack per mode, set `sp`        | Assembly + .bss |
| Vector table  | Place table at 0x0 (or 0xFFFF0000)       | .vectors + linker|
| IRQ handler   | Point vector, write handler, forward     | Assembly + C    |

---

## Compare: ARMv7-A vs ARMv8-A

| Feature           | ARMv7-A (A32)                | ARMv8-A (AArch64)            |
|-------------------|------------------------------|------------------------------|
| Stacks per mode   | Yes, via banked SP           | Yes, but ELx (Exception Level stacks) |
| Vector table addr | 0x00000000 or 0xFFFF0000     | Configurable via `VBAR_ELx`  |
| Vector size       | 32 bytes (8 entries)         | 512 bytes (multiple entries) |
| IRQ mode          | Banked, Mode-specific        | Exception Levels (EL1, EL2…) |

For ARMv8-A/AArch64, you set the vector base via `MSR VBAR_EL1, x0`.

---

**Let me know if you need a full working sample, or ARMv8/AArch64 specifics.**