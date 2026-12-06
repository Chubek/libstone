require "../spec_helper"

private def example_path
  File.expand_path("../../examples/TillyZ.xns", __DIR__)
end

private def frontend
  XenuSynth::Frontend.new(XenuSynth::Reader.read(example_path))
end

private def selected(source : String) : XenuSynth::Plugins::MFunction
  checked = frontend.check(source, "<spec>")
  XenuSynth::Plugins::ISel.select(checked)
end

private def ops(function : XenuSynth::Plugins::MFunction) : Array(XenuSynth::Plugins::MOp)
  function.all_instructions.map(&.op)
end

private def block_with(function : XenuSynth::Plugins::MFunction,
                       op : XenuSynth::Plugins::MOp) : XenuSynth::Plugins::MBlock?
  function.blocks.find { |block| block.instructions.any? { |instruction| instruction.op == op } }
end

private def assert_all_terminated(function : XenuSynth::Plugins::MFunction) : Nil
  function.blocks.each do |block|
    block.terminator.should_not be_nil
  end
end

describe XenuSynth::Plugins::ISel do
  it "lowers arithmetic into integer temporaries" do
    function = selected("1 + 2 * 3;")

    function.name.should eq "main"
    function.frame_size.should eq 0
    function.result_type.should eq XenuSynth::Plugins::RegClass::Int
    ops(function).should contain XenuSynth::Plugins::MOp::Add
    ops(function).should contain XenuSynth::Plugins::MOp::Mul

    function.all_instructions.count { |instruction| instruction.op == XenuSynth::Plugins::MOp::MovImm }.should eq 3
    ret = function.all_instructions.last
    ret.op.should eq XenuSynth::Plugins::MOp::Ret
    ret.srcs.size.should eq 1
    ret.srcs.first.reg_class.should eq XenuSynth::Plugins::RegClass::Int

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "keeps variables in frame slots and supports assignment" do
    function = selected("var x = 2; x = x + 3; x;")

    function.frame_size.should eq 1
    function.result_type.should eq XenuSynth::Plugins::RegClass::Int
    ops(function).should contain XenuSynth::Plugins::MOp::LoadSlot
    ops(function).should contain XenuSynth::Plugins::MOp::StoreSlot
    ops(function).should contain XenuSynth::Plugins::MOp::Add

    stores = function.all_instructions.select { |instruction| instruction.op == XenuSynth::Plugins::MOp::StoreSlot }
    stores.size.should eq 2
    stores.each { |instruction| instruction.slot.should eq 0 }

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "uses explicit blocks and branches for if/else" do
    function = selected("if (1 < 2) { 7; } else { 9; }")

    function.result_type.should be_nil
    ops(function).should contain XenuSynth::Plugins::MOp::CmpLt
    ops(function).should contain XenuSynth::Plugins::MOp::BrZ
    ops(function).should contain XenuSynth::Plugins::MOp::Jmp
    function.blocks.size.should be >= 4

    entry = function.entry.not_nil!
    entry.terminator.not_nil!.op.should eq XenuSynth::Plugins::MOp::BrZ

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "lowers while loops with a header, body, and explicit back edge" do
    function = selected("var n = 0; while (n < 3) { n = n + 1; } n;")

    function.frame_size.should eq 1
    function.result_type.should eq XenuSynth::Plugins::RegClass::Int
    ops(function).should contain XenuSynth::Plugins::MOp::BrZ
    ops(function).should contain XenuSynth::Plugins::MOp::Jmp
    function.blocks.size.should be >= 4

    header = block_with(function, XenuSynth::Plugins::MOp::BrZ).not_nil!
    header.terminator.not_nil!.op.should eq XenuSynth::Plugins::MOp::BrZ

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "short-circuits logical and in a separate block" do
    function = selected("false && (1 / 0 == 0);")

    function.result_type.should eq XenuSynth::Plugins::RegClass::Bool
    ops(function).should contain XenuSynth::Plugins::MOp::BrZ
    ops(function).should contain XenuSynth::Plugins::MOp::Div
    ops(function).should contain XenuSynth::Plugins::MOp::Jmp

    entry = function.entry.not_nil!
    entry.terminator.not_nil!.op.should eq XenuSynth::Plugins::MOp::BrZ

    # The right-hand side is lowered into its own block; the entry block ends
    # before any division is emitted.
    entry.instructions.none? { |instruction| instruction.op == XenuSynth::Plugins::MOp::Div }.should be_true
    division_block = block_with(function, XenuSynth::Plugins::MOp::Div).not_nil!
    division_block.should_not eq entry

    # The short-circuit path materialises the Bool false constant.
    false_constant = function.blocks.any? do |block|
      block.instructions.any? do |instruction|
        instruction.op == XenuSynth::Plugins::MOp::MovImm &&
          instruction.imm == BigInt.new(0) &&
          instruction.dst.try(&.reg_class) == XenuSynth::Plugins::RegClass::Bool
      end
    end
    false_constant.should be_true

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "short-circuits logical or in a separate block" do
    function = selected("true || (1 / 0 == 0);")

    function.result_type.should eq XenuSynth::Plugins::RegClass::Bool
    ops(function).should contain XenuSynth::Plugins::MOp::BrNZ
    ops(function).should contain XenuSynth::Plugins::MOp::Div

    entry = function.entry.not_nil!
    entry.terminator.not_nil!.op.should eq XenuSynth::Plugins::MOp::BrNZ
    block_with(function, XenuSynth::Plugins::MOp::Div).should_not eq entry

    true_constant = function.blocks.any? do |block|
      block.instructions.any? do |instruction|
        instruction.op == XenuSynth::Plugins::MOp::MovImm &&
          instruction.imm == BigInt.new(1) &&
          instruction.dst.try(&.reg_class) == XenuSynth::Plugins::RegClass::Bool
      end
    end
    true_constant.should be_true

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "lowers comparisons to Bool-producing compare ops" do
    function = selected("1 < 2;")

    function.result_type.should eq XenuSynth::Plugins::RegClass::Bool
    ops(function).should contain XenuSynth::Plugins::MOp::CmpLt
    ret = function.all_instructions.last
    ret.op.should eq XenuSynth::Plugins::MOp::Ret
    ret.srcs.first.reg_class.should eq XenuSynth::Plugins::RegClass::Bool

    XenuSynth::Plugins::IR.validate(function)
  end

  it "lowers unary positive, negative, and logical not" do
    function = selected("+5; -5; !true;")

    function.result_type.should eq XenuSynth::Plugins::RegClass::Bool
    ops(function).should contain XenuSynth::Plugins::MOp::Mov
    ops(function).should contain XenuSynth::Plugins::MOp::Neg
    ops(function).should contain XenuSynth::Plugins::MOp::Not

    XenuSynth::Plugins::IR.validate(function)
  end

  it "lowers a boolean literal result with MovImm and Bool class" do
    function = selected("true;")

    function.result_type.should eq XenuSynth::Plugins::RegClass::Bool
    constant = function.all_instructions.find { |instruction| instruction.op == XenuSynth::Plugins::MOp::MovImm }
    constant.not_nil!.imm.should eq BigInt.new(1)
    constant.not_nil!.dst.not_nil!.reg_class.should eq XenuSynth::Plugins::RegClass::Bool

    ret = function.all_instructions.last
    ret.op.should eq XenuSynth::Plugins::MOp::Ret
    ret.srcs.first.reg_class.should eq XenuSynth::Plugins::RegClass::Bool

    XenuSynth::Plugins::IR.validate(function)
  end

  it "allocates one frame slot per checked slot" do
    function = selected("let a = 1; let b = 2; a + b;")

    function.frame_size.should eq 2
    stores = function.all_instructions.select { |instruction| instruction.op == XenuSynth::Plugins::MOp::StoreSlot }
    stores.map(&.slot.not_nil!).sort.should eq [0, 1]

    XenuSynth::Plugins::IR.validate(function)
  end

  it "returns Unit when there is no top-level expression statement" do
    function = selected("")

    function.frame_size.should eq 0
    function.result_type.should be_nil
    function.blocks.size.should eq 1
    ret = function.all_instructions.last
    ret.op.should eq XenuSynth::Plugins::MOp::Ret
    ret.srcs.empty?.should be_true

    XenuSynth::Plugins::IR.validate(function)
  end

  it "ignores directives and nested expression statements for the result" do
    function = selected(".feature debug on; let x = 1; { x + 1; } if (false) { x; }")

    function.result_type.should be_nil
    function.frame_size.should eq 1

    XenuSynth::Plugins::IR.validate(function)
    assert_all_terminated(function)
  end

  it "produces deterministic IR for the same source" do
    source = "var x = 1; if (x < 2) { x = x + 1; } else { x = x - 1; } x;"
    first = selected(source)
    second = selected(source)

    XenuSynth::Plugins::IR.dump(first).should eq XenuSynth::Plugins::IR.dump(second)
  end

  it "raises E_ISEL for a checker-incompatible node" do
    bogus = XenuSynth::Runtime::AstNode.new("BogusStatement",
      {} of String => XenuSynth::Runtime::XValue)
    item = XenuSynth::Runtime::AstNode.new("StatementItem",
      {"stmt" => bogus.as(XenuSynth::Runtime::XValue)})
    program = XenuSynth::Runtime::AstNode.new("Program",
      {"items" => XenuSynth::Runtime::XList.new([item.as(XenuSynth::Runtime::XValue)]).as(XenuSynth::Runtime::XValue)})
    checked = XenuSynth::Runtime::Checked.new(program,
      {} of Int32 => XenuSynth::Runtime::BindingInfo,
      {} of Int32 => XenuSynth::Runtime::XType,
      {} of String => Bool,
      [] of XenuSynth::Runtime::SlotInfo)

    error = expect_raises(XenuSynth::XenuError, /unsupported statement/) do
      XenuSynth::Plugins::ISel.select(checked)
    end
    error.code.should eq "E_ISEL"
  end
end
