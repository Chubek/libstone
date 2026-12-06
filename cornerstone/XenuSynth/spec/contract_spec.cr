require "./spec_helper"

private def mini_ir_function
  function = XenuSynth::Plugins::MFunction.new("main", frame_size: 1, result_type: XenuSynth::Plugins::RegClass::Int)
  entry = function.new_block("B")
  value = function.new_vreg
  function.register(value)
  entry.push(XenuSynth::Plugins::MInstr.imm(XenuSynth::Plugins::MOp::MovImm, value, BigInt.new(2)))
  entry.push(XenuSynth::Plugins::MInstr.store_slot(0, value))
  result = function.new_vreg
  function.register(result)
  entry.push(XenuSynth::Plugins::MInstr.load_slot(result, 0))
  entry.push(XenuSynth::Plugins::MInstr.ret(result))
  function
end

describe XenuSynth::SDK::Artifact do
  it "records artifacts in emission order and finds them by stage" do
    context = XenuSynth::Context.new
    context.emit("cfg", "main.cfg", "block B0")
    context.emit("emit", "main.asm", "ret")
    context.artifact("cfg").not_nil!.content.should eq "block B0"
    context.artifact("missing").should be_nil
    context.artifacts.size.should eq 2
  end
end

describe XenuSynth::SDK::BackendRegistry do
  it "registers the MiniRISC backend under all of its target spellings" do
    XenuSynth::SDK::BackendRegistry.backend("minirisc").not_nil!.name.should eq "MiniRISC"
    XenuSynth::SDK::BackendRegistry.backend("Mini-RISC").not_nil!.name.should eq "MiniRISC"
    XenuSynth::SDK::BackendRegistry.targets.should contain "minirisc"
  end
end

describe XenuSynth::Ext::LoweringConfig do
  it "parses key/value entries and normalizes keys" do
    text = <<-XNS
      syntax for Demo
      {
          start = EOF => Program([])
      }
      absyn for Demo
      {
          program = Program(item* items)
          item = Item
      }
      lowering for Demo
      {
          Target MiniRISC
          registers = 8
          spills on
      }
      XNS
    spec = XenuSynth::Reader.read_text(text, "demo.xns")
    options = XenuSynth::Ext::LoweringConfig.from(spec)
    options["target"].should eq "MiniRISC"
    options["registers"].should eq "8"
    options["spills"].should eq "on"
  end

  it "merges command-line overrides over the specification" do
    text = <<-XNS
      syntax for Demo
      {
          start = EOF => Program([])
      }
      absyn for Demo
      {
          program = Program(item* items)
          item = Item
      }
      lowering for Demo
      {
          target MiniRISC
          registers 4
      }
      XNS
    spec = XenuSynth::Reader.read_text(text, "demo.xns")
    merged = XenuSynth::Ext::LoweringConfig.merged(spec, {"registers" => "12"})
    merged["registers"].should eq "12"
    merged["target"].should eq "MiniRISC"
  end
end

describe XenuSynth::Plugins::IR do
  it "validates a well-formed function and dumps deterministically" do
    function = mini_ir_function
    XenuSynth::Plugins::IR.validate(function)
    first = XenuSynth::Plugins::IR.dump(function)
    second = XenuSynth::Plugins::IR.dump(function)
    first.should eq second
    first.should contain "function main"
    first.should contain "store"
    first.should contain "ret"
  end

  it "rejects unknown branch labels and invalid frame slots" do
    function = mini_ir_function
    entry = function.entry.not_nil!
    entry.push(XenuSynth::Plugins::MInstr.jump("missing"))
    expect_raises(XenuSynth::XenuError, /unknown label/) do
      XenuSynth::Plugins::IR.validate(function)
    end

    broken = XenuSynth::Plugins::MFunction.new("broken", frame_size: 1)
    block = broken.new_block("B")
    value = broken.new_vreg
    block.push(XenuSynth::Plugins::MInstr.store_slot(9, value))
    expect_raises(XenuSynth::XenuError, /frame slot/) do
      XenuSynth::Plugins::IR.validate(broken)
    end
  end
end
