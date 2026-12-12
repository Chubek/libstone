require "../spec_helper"

include XenuSynth
include XenuSynth::Plugins

# ---------------------------------------------------------------------------
# Helpers: build machine IR and allocation objects by hand so these tests do
# not depend on the instruction selector or the register allocator.
# ---------------------------------------------------------------------------

private def build_function(name : String = "main", frame_size : Int32 = 0,
                           result_type : RegClass? = RegClass::Int) : MFunction
  MFunction.new(name, frame_size: frame_size, result_type: result_type)
end

# `MFunction#new_block` generates a label from the block counter; tests need
# explicit labels so branch targets are easy to read.
private def add_block(function : MFunction, label : String) : MBlock
  block = MBlock.new(label)
  function << block
  block
end

private def build_allocation(registers : Hash(VReg, String),
                             stacks : Hash(VReg, Int32) = {} of VReg => Int32,
                             frame_size : Int32 = 0,
                             used : Array(String)? = nil,
                             scratch : Array(String) = ["r8", "r9", "r10"]) : RegAlloc::Allocation
  locations = {} of Int32 => RegAlloc::Location
  registers.each { |vreg, name| locations[vreg.id] = RegAlloc::Location.register(name) }
  stacks.each { |vreg, slot| locations[vreg.id] = RegAlloc::Location.stack(slot) }
  RegAlloc::Allocation.new(
    locations: locations,
    spilled: stacks.keys.map(&.id),
    used_registers: used || registers.values.uniq,
    scratch_registers: scratch,
    frame_size: frame_size)
end

private def imm(block : MBlock, function : MFunction, value : Int32 | BigInt) : VReg
  vreg = function.new_vreg
  block.push(MInstr.imm(MOp::MovImm, vreg, BigInt.new(value)))
  vreg
end

private def emit_error(function : MFunction,
                       allocation : RegAlloc::Allocation) : XenuError
  expect_raises(XenuError) { MiniRISC.emit(function, allocation) }
end

private def asm_error(text : String) : XenuError
  expect_raises(XenuError) { MiniRISC.run_assembly(text) }
end

private def run_minirisc(source : String) : String
  MiniRISC.run_assembly(source)
end

describe XenuSynth::Plugins::MiniRISC do
  describe ".emit" do
    it "emits deterministic straight-line arithmetic" do
      function = build_function
      block = add_block(function, "B0")
      a = imm(block, function, 2)
      b = imm(block, function, 3)
      product = function.new_vreg
      block.push(MInstr.reg(MOp::Mul, product, [a, b]))
      block.push(MInstr.ret(product))

      allocation = build_allocation({
        a       => "r0",
        b       => "r1",
        product => "r2",
      })

      expected = <<-ASM
        .function main
        .frame 0
        .result Int
        .registers r0 r1 r2
        .scratch r8 r9 r10
        B0:
          li r0, 2
          li r1, 3
          mul r2, r0, r1
          ret r2
        ASM
      expected += "\n"

      MiniRISC.emit(function, allocation).should eq(expected)
      MiniRISC.emit(function, allocation).should eq(expected)
      MiniRISC.run_assembly(expected).should eq "6"
    end

    it "orders registers and scratch registers deterministically" do
      function = build_function
      block = add_block(function, "B0")
      value = imm(block, function, 7)
      block.push(MInstr.ret(value))

      allocation = build_allocation(
        {value => "r1"},
        used: ["r1", "r0", "r10", "r2"],
        scratch: ["r10", "r8", "r9"])

      text = MiniRISC.emit(function, allocation)
      text.should contain ".registers r0 r1 r2 r10\n"
      text.should contain ".scratch r8 r9 r10\n"
      MiniRISC.emit(function, allocation).should eq(text)
    end

    it "emits Bool and Unit result types" do
      bool_function = build_function(result_type: RegClass::Bool)
      bool_block = add_block(bool_function, "B0")
      left = imm(bool_block, bool_function, 1)
      right = imm(bool_block, bool_function, 2)
      compared = bool_function.new_vreg
      bool_block.push(MInstr.cmp(MOp::CmpLt, compared, left, right))
      bool_block.push(MInstr.ret(compared))
      bool_alloc = build_allocation({
        left     => "r0",
        right    => "r1",
        compared => "r2",
      })
      bool_text = MiniRISC.emit(bool_function, bool_alloc)
      bool_text.should contain ".result Bool"
      MiniRISC.run_assembly(bool_text).should eq "true"

      unit_function = build_function(result_type: nil)
      unit_block = add_block(unit_function, "B0")
      unit_block.push(MInstr.ret)
      unit_alloc = build_allocation({} of VReg => String)
      unit_text = MiniRISC.emit(unit_function, unit_alloc)
      unit_text.should contain ".result Unit"
      MiniRISC.run_assembly(unit_text).should eq "Unit"
    end

    it "emits frame loads and stores" do
      function = build_function(frame_size: 1)
      block = add_block(function, "B0")
      value = imm(block, function, 42)
      block.push(MInstr.store_slot(0, value))
      loaded = function.new_vreg
      block.push(MInstr.load_slot(loaded, 0))
      block.push(MInstr.ret(loaded))

      allocation = build_allocation({
        value  => "r0",
        loaded => "r1",
      }, frame_size: 1)

      text = MiniRISC.emit(function, allocation)
      text.should contain "store r0, 0"
      text.should contain "load r1, 0"
      MiniRISC.run_assembly(text).should eq "42"
    end

    it "emits branches and loops" do
      function = build_function
      entry = add_block(function, "B0")
      counter = imm(entry, function, 1)
      sum = imm(entry, function, 0)
      entry.push(MInstr.jump("B1"))

      condition_block = add_block(function, "B1")
      limit = imm(condition_block, function, 4)
      in_range = function.new_vreg
      condition_block.push(MInstr.cmp(MOp::CmpLe, in_range, counter, limit))
      condition_block.push(MInstr.branch(MOp::BrZ, in_range, "B3"))
      condition_block.push(MInstr.jump("B2"))

      body = add_block(function, "B2")
      body.push(MInstr.reg(MOp::Add, sum, [sum, counter]))
      one = imm(body, function, 1)
      body.push(MInstr.reg(MOp::Add, counter, [counter, one]))
      body.push(MInstr.jump("B1"))

      exit_block = add_block(function, "B3")
      exit_block.push(MInstr.ret(sum))

      allocation = build_allocation({
        counter  => "r0",
        sum      => "r1",
        limit    => "r2",
        in_range => "r3",
        one      => "r4",
      })

      text = MiniRISC.emit(function, allocation)
      text.should contain "B0:"
      text.should contain "B1:"
      text.should contain "jz r3, B3"
      text.should contain "j B2"
      text.should contain "j B1"
      text.should contain "sle r3, r0, r2"
      MiniRISC.run_assembly(text).should eq "10"
    end

    it "materialises a spilled source into a scratch register" do
      function = build_function(frame_size: 1)
      block = add_block(function, "B0")
      stored = imm(block, function, 9)
      block.push(MInstr.store_slot(0, stored))
      loaded = function.new_vreg
      block.push(MInstr.load_slot(loaded, 0))
      subtrahend = imm(block, function, 2)
      result = function.new_vreg
      block.push(MInstr.reg(MOp::Sub, result, [loaded, subtrahend]))
      block.push(MInstr.ret(result))

      # `loaded` is spilled to absolute frame slot 1.
      allocation = build_allocation(
        {
          stored     => "r0",
          subtrahend => "r1",
          result     => "r2",
        },
        stacks: {loaded => 1},
        frame_size: 2)

      text = MiniRISC.emit(function, allocation)
      text.should contain "load r8, 1"
      text.should contain "sub r2, r8, r1"
      MiniRISC.run_assembly(text).should eq "7"
    end

    it "computes a spilled destination in scratch and stores it back" do
      function = build_function
      block = add_block(function, "B0")
      left = imm(block, function, 5)
      right = imm(block, function, 3)
      result = function.new_vreg
      block.push(MInstr.reg(MOp::Add, result, [left, right]))
      block.push(MInstr.ret(result))

      allocation = build_allocation(
        {
          left  => "r0",
          right => "r1",
        },
        stacks: {result => 0},
        frame_size: 1)

      text = MiniRISC.emit(function, allocation)
      text.should contain "add r8, r0, r1"
      text.should contain "store r8, 0"
      MiniRISC.run_assembly(text).should eq "8"
    end

    it "uses three scratch registers for two spilled sources and a spill" do
      function = build_function
      block = add_block(function, "B0")
      left = imm(block, function, 20)
      right = imm(block, function, 22)
      result = function.new_vreg
      block.push(MInstr.reg(MOp::Add, result, [left, right]))
      block.push(MInstr.ret(result))

      allocation = build_allocation(
        {} of VReg => String,
        stacks: {left => 0, right => 1, result => 2},
        frame_size: 3)

      text = MiniRISC.emit(function, allocation)
      text.should contain "load r8, 0"
      text.should contain "load r9, 1"
      text.should contain "add r10, r8, r9"
      text.should contain "store r10, 2"
      MiniRISC.run_assembly(text).should eq "42"
    end

    it "renders every binary op mnemonic" do
      ops = {
        MOp::Add   => "add",
        MOp::Sub   => "sub",
        MOp::Mul   => "mul",
        MOp::Div   => "div",
        MOp::Mod   => "mod",
        MOp::And   => "and",
        MOp::Or    => "or",
        MOp::CmpEq => "seq",
        MOp::CmpNe => "sne",
        MOp::CmpLt => "slt",
        MOp::CmpLe => "sle",
        MOp::CmpGt => "sgt",
        MOp::CmpGe => "sge",
      }
      ops.each do |op, mnemonic|
        function = build_function
        block = add_block(function, "B0")
        left = imm(block, function, 8)
        right = imm(block, function, 2)
        dst = function.new_vreg
        block.push(MInstr.reg(op, dst, [left, right]))
        block.push(MInstr.ret(dst))
        allocation = build_allocation({left => "r0", right => "r1", dst => "r2"})
        MiniRISC.emit(function, allocation).should contain "#{mnemonic} r2, r0, r1"
      end
    end

    it "renders unary neg and not mnemonics" do
      {MOp::Neg => "neg", MOp::Not => "not"}.each do |op, mnemonic|
        function = build_function
        block = add_block(function, "B0")
        source = imm(block, function, 8)
        dst = function.new_vreg
        block.push(MInstr.reg(op, dst, [source]))
        block.push(MInstr.ret(dst))
        allocation = build_allocation({source => "r0", dst => "r1"})
        MiniRISC.emit(function, allocation).should contain "#{mnemonic} r1, r0"
      end
    end

    it "emits every control instruction without dropping any" do
      function = build_function
      block = add_block(function, "B0")
      value = imm(block, function, 1)
      block.push(MInstr.new(MOp::Nop))
      block.push(MInstr.branch(MOp::BrNZ, value, "B1"))
      block.push(MInstr.branch(MOp::BrZ, value, "B1"))

      other = add_block(function, "B1")
      other.push(MInstr.new(MOp::Halt))
      block.push(MInstr.jump("B1"))

      allocation = build_allocation({value => "r0"})
      text = MiniRISC.emit(function, allocation)
      text.should contain "nop"
      text.should contain "jnz r0, B1"
      text.should contain "jz r0, B1"
      text.should contain "j B1"
      text.should contain "halt"
    end

    it "raises E_EMIT when there are not enough scratch registers" do
      function = build_function
      block = add_block(function, "B0")
      left = imm(block, function, 1)
      right = imm(block, function, 2)
      result = function.new_vreg
      block.push(MInstr.reg(MOp::Add, result, [left, right]))
      block.push(MInstr.ret(result))

      allocation = build_allocation(
        {} of VReg => String,
        stacks: {left => 0, right => 1, result => 2},
        frame_size: 3,
        scratch: ["r8", "r9"])

      emit_error(function, allocation).code.should eq "E_EMIT"
    end

    it "raises E_EMIT for malformed instructions" do
      function = build_function
      block = add_block(function, "B0")
      destination = function.new_vreg
      block.push(MInstr.new(MOp::MovImm, destination))
      allocation = build_allocation({destination => "r0"})
      emit_error(function, allocation).code.should eq "E_EMIT"

      wrong_arity = build_function
      wrong_block = add_block(wrong_arity, "B0")
      a = imm(wrong_block, wrong_arity, 1)
      b = imm(wrong_block, wrong_arity, 2)
      dst = wrong_arity.new_vreg
      wrong_block.push(MInstr.reg(MOp::Add, dst, [a, b, b]))
      wrong_block.push(MInstr.ret(dst))
      wrong_alloc = build_allocation({a => "r0", b => "r1", dst => "r2"})
      emit_error(wrong_arity, wrong_alloc).code.should eq "E_EMIT"

      missing = build_function
      missing_block = add_block(missing, "B0")
      dangling = missing.new_vreg
      missing_block.push(MInstr.ret(dangling))
      emit_error(missing, build_allocation({} of VReg => String)).code.should eq "E_EMIT"
    end

    it "raises E_EMIT for invalid target labels and frame slots" do
      function = build_function(frame_size: 1)
      block = add_block(function, "B0")
      block.push(MInstr.jump("missing"))
      allocation = build_allocation({} of VReg => String, frame_size: 1)
      emit_error(function, allocation).code.should eq "E_EMIT"

      slot_function = build_function(frame_size: 1)
      slot_block = add_block(slot_function, "B0")
      value = slot_function.new_vreg
      slot_block.push(MInstr.store_slot(5, value))
      slot_alloc = build_allocation({value => "r0"}, frame_size: 1)
      emit_error(slot_function, slot_alloc).code.should eq "E_EMIT"
    end

    it "raises E_EMIT for duplicate block labels and invalid register names" do
      function = build_function
      first = add_block(function, "B0")
      add_block(function, "B0")
      value = imm(first, function, 1)
      first.push(MInstr.ret(value))
      allocation = build_allocation({value => "r0"})
      emit_error(function, allocation).code.should eq "E_EMIT"

      bad_register = build_function
      bad_block = add_block(bad_register, "B0")
      bad_value = imm(bad_block, bad_register, 1)
      bad_block.push(MInstr.ret(bad_value))
      bad_alloc = build_allocation({bad_value => "x0"})
      emit_error(bad_register, bad_alloc).code.should eq "E_EMIT"
    end

    it "does not require scratch registers when nothing spills" do
      function = build_function
      block = add_block(function, "B0")
      value = imm(block, function, 6)
      block.push(MInstr.ret(value))
      allocation = build_allocation({value => "r0"}, scratch: [] of String)
      text = MiniRISC.emit(function, allocation)
      text.should contain ".scratch\n"
      MiniRISC.run_assembly(text).should eq "6"
    end
  end

  describe ".run_assembly" do
    it "executes arithmetic, comparisons, and boolean operators" do
      run_minirisc(<<-ASM).should eq "14"
        .function main
        .frame 0
        .result Int
        .registers r0 r1 r2 r3
        .scratch r8 r9 r10
        B0:
          li r0, 2
          li r1, 3
          mul r2, r0, r1
          add r3, r2, r2
          add r3, r3, r0
          ret r3
        ASM

      run_minirisc(<<-ASM).should eq "true"
        .function main
        .frame 0
        .result Bool
        .registers r0 r1 r2 r3 r4
        .scratch r8 r9 r10
        B0:
          li r0, 0
          not r1, r0
          li r2, 1
          and r3, r1, r2
          or r4, r3, r0
          ret r4
        ASM
    end

    it "truncates division and remainder toward zero" do
      run_minirisc(<<-ASM).should eq "-3"
        .function main
        .frame 0
        .result Int
        .registers r0 r1 r2
        .scratch r8 r9 r10
        B0:
          li r0, -7
          li r1, 2
          div r2, r0, r1
          ret r2
        ASM

      run_minirisc(<<-ASM).should eq "-1"
        .function main
        .frame 0
        .result Int
        .registers r0 r1 r2
        .scratch r8 r9 r10
        B0:
          li r0, -7
          li r1, 2
          mod r2, r0, r1
          ret r2
        ASM
    end

    it "uses arbitrary-precision integers" do
      run_minirisc(<<-ASM).should eq "10000000000000000000000000000000000000000"
        .function main
        .frame 0
        .result Int
        .registers r0 r1
        .scratch r8 r9 r10
        B0:
          li r0, 10000000000000000000000000000000000000000
          ret r0
        ASM
    end

    it "executes memory, branches, and loops" do
      run_minirisc(<<-ASM).should eq "10"
        .function main
        .frame 1
        .result Int
        .registers r0 r1 r2 r3 r4
        .scratch r8 r9 r10
        B0:
          li r0, 1
          li r1, 0
          store r0, 0
          j B1
        B1:
          li r2, 4
          load r3, 0
          sle r3, r3, r2
          jz r3, B3
          j B2
        B2:
          load r3, 0
          add r1, r1, r3
          li r4, 1
          add r3, r3, r4
          store r3, 0
          j B1
        B3:
          ret r1
        ASM
    end

    it "displays Unit and accepts comments and blank lines" do
      run_minirisc(<<-ASM).should eq "Unit"
        # leading comment
        .function main

        .frame 0
        .result Unit
        .registers r0
        .scratch r8 r9 r10

        B0:  # entry
          li r0, 9
          halt
        ASM
    end

    it "traps division by zero with E_DIV_ZERO" do
      text = <<-ASM
        .function main
        .frame 0
        .result Int
        .registers r0 r1 r2
        .scratch r8 r9 r10
        B0:
          li r0, 1
          li r1, 0
          div r2, r0, r1
          ret r2
        ASM
      asm_error(text).code.should eq "E_DIV_ZERO"

      modulo = text.gsub("div", "mod")
      asm_error(modulo).code.should eq "E_DIV_ZERO"
    end

    it "rejects unknown opcodes, directives, and registers" do
      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          frobnicate r0
          ret r0
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .bogus r0
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          li x0, 1
          ret r0
        ASM
    end

    it "rejects duplicates, unknown labels, and out-of-frame slots" do
      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          ret
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          j nowhere
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 1
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          load r0, 1
          ret r0
        ASM
    end

    it "rejects operand count errors and malformed directives" do
      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          add r0, r0
          ret r0
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Integer
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame -1
        .result Int
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        B0:
          ret
        .function other
        ASM
    end

    it "rejects duplicate register directives and missing directives" do
      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .scratch r8 r9 r10
        .scratch r11 r12 r13
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .result Int
        B0:
          ret
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .frame 0
        .result Int
        B0:
          ret
        ASM
    end

    it "rejects malformed immediates and labels" do
      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          li r0, twelve
          ret r0
        ASM

      asm_error(<<-ASM).code.should eq "E_ASM"
        .function main
        .frame 0
        .result Int
        .registers r0
        .scratch r8 r9 r10
        B0:
          j 9bad
        ASM
    end
  end

  describe XenuSynth::Plugins::MiniRISC::Backend do
    it "runs an emitted artifact through its reference machine" do
      function = build_function
      block = add_block(function, "B0")
      value = imm(block, function, 11)
      block.push(MInstr.ret(value))
      allocation = build_allocation({value => "r0"})
      text = MiniRISC.emit(function, allocation)
      MiniRISC::Backend.new.execute(text).should eq "11"
    end
  end
end
