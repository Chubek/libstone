For x86-64, the best searchable opcode reference is probably:

* [Felix Cloutier x86/x64 Instruction Reference](https://www.felixcloutier.com/x86/?utm_source=chatgpt.com) — includes mnemonics, encodings/opcodes, operand forms, flags, and Intel manual excerpts. ([felixcloutier.com][1])
* [x86 Opcode and Instruction Reference (ref.x86asm.net)](https://ref.x86asm.net/?utm_source=chatgpt.com) — lower-level and more opcode-centric, very useful for assembler/disassembler work. ([ref.x86asm.net][2])
* [OSDev x86-64 Instruction Encoding](https://wiki.osdev.org/X86-64_Instruction_Encoding?utm_source=chatgpt.com) — explains ModR/M, SIB, prefixes, VEX, opcode maps, etc. ([OSDev Wiki][3])

For AArch64 (ARM64):

* [ARM A64 Base Instruction Reference](https://developer.arm.com/documentation/ddi0596/latest/Base-Instructions?utm_source=chatgpt.com)
* [ARM Architecture Reference Manual (Arm ARM)](https://developer.arm.com/documentation/ddi0487/latest?utm_source=chatgpt.com)
* [Stanford ARM64 Instruction Encoding Index](https://www.scs.stanford.edu/~zyedidia/arm64/?utm_source=chatgpt.com) — excellent unofficial opcode + encoding reference with bit layouts.

For WebAssembly (WASM):

* [MDN WebAssembly Instruction Reference](https://developer.mozilla.org/docs/WebAssembly/Reference?utm_source=chatgpt.com) — categorized instruction reference for control flow, memory, numeric, SIMD, etc. ([MDN Web Docs][4])
* [WebAssembly Binary Encoding Spec](https://webassembly.github.io/spec/core/binary/instructions.html?utm_source=chatgpt.com) — official opcode encodings.
* [WABT wasm-objdump Documentation](https://github.com/WebAssembly/wabt?utm_source=chatgpt.com) — useful for inspecting raw WASM opcodes and binaries.

If you want the most “assembler hacker / disassembler developer” friendly stack, I’d use:

* x86-64 → Felix Cloutier + ref.x86asm.net
* AArch64 → Stanford ARM64 index
* WASM → official binary encoding spec + MDN reference

[1]: https://www.felixcloutier.com/x86/?utm_source=chatgpt.com "x86 and amd64 instruction reference"
[2]: https://ref.x86asm.net/?utm_source=chatgpt.com "X86 Opcode and Instruction Reference"
[3]: https://wiki.osdev.org/X86-64_Instruction_Encoding?utm_source=chatgpt.com "X86-64 Instruction Encoding - OSDev Wiki"
[4]: https://developer.mozilla.org/docs/WebAssembly/Reference?utm_source=chatgpt.com "WebAssembly instruction reference - WebAssembly | MDN"
