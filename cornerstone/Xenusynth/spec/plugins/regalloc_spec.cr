require "../spec_helper"

alias P = XenuSynth::Plugins

# A CFG whose liveness sets are supplied directly, so allocator tests can
# assert exact interference without depending on other passes.
private class TestCFG < P::CtrlFlow::CFG
  @live_in : Hash(String, Set(Int32))
  @live_out : Hash(String, Set(Int32))

  def initialize(function : P::MFunction,
                 live_in : Hash(String, Set(Int32)) = {} of String => Set(Int32),
                 live_out : Hash(String, Set(Int32)) = {} of String => Set(Int32))
    super(function)
    @live_in = live_in
    @live_out = live_out
  end

  def live_in : Hash(String, Set(Int32))
    @live_in
  end

  def live_out : Hash(String, Set(Int32))
    @live_out
  end
end

private def cfg_for(function : P::MFunction,
                    live_in : Hash(String, Set(Int32)) = {} of String => Set(Int32),
                    live_out : Hash(String, Set(Int32)) = {} of String => Set(Int32)) : TestCFG
  TestCFG.new(function, live_in, live_out)
end

private def simple_function : {P::MFunction, P::VReg, P::VReg}
  function = P::MFunction.new("simple", frame_size: 2)
  block = function.new_block
  v0 = function.new_vreg
  v1 = function.new_vreg
  block.push(P::MInstr.imm(P::MOp::MovImm, v0, BigInt.new(4)))
  block.push(P::MInstr.reg(P::MOp::Add, v1, [v0, v0]))
  block.push(P::MInstr.ret(v1))
  {function, v0, v1}
end

private def reuse_function : {P::MFunction, P::VReg, P::VReg, P::VReg}
  function = P::MFunction.new("reuse", frame_size: 0)
  block = function.new_block
  v0 = function.new_vreg
  v1 = function.new_vreg
  v2 = function.new_vreg
  block.push(P::MInstr.imm(P::MOp::MovImm, v0, BigInt.new(1)))
  block.push(P::MInstr.reg(P::MOp::Add, v1, [v0, v0]))
  block.push(P::MInstr.imm(P::MOp::MovImm, v2, BigInt.new(2)))
  block.push(P::MInstr.ret(v1))
  {function, v0, v1, v2}
end

private def spill_function(frame_size : Int32 = 7) : {P::MFunction, P::VReg, P::VReg, P::VReg, P::VReg}
  function = P::MFunction.new("spill", frame_size: frame_size)
  block = function.new_block
  v0 = function.new_vreg
  v1 = function.new_vreg
  v2 = function.new_vreg
  v3 = function.new_vreg
  block.push(P::MInstr.imm(P::MOp::MovImm, v0, BigInt.new(1)))
  block.push(P::MInstr.imm(P::MOp::MovImm, v1, BigInt.new(2)))
  block.push(P::MInstr.reg(P::MOp::Add, v2, [v0, v0]))
  block.push(P::MInstr.imm(P::MOp::MovImm, v3, BigInt.new(3)))
  block.push(P::MInstr.ret(v3))
  {function, v0, v1, v2, v3}
end

describe XenuSynth::Plugins::RegAlloc do
  it "allocates every virtual register and reserves scratch registers" do
    function, v0, v1 = simple_function

    allocation = P::RegAlloc.allocate(function, cfg_for(function),
      {"registers" => "4", "scratch" => "3"})

    allocation.frame_size.should eq 2
    allocation.spilled.should be_empty
    allocation.used_registers.should eq ["r0", "r1"]
    allocation.scratch_registers.should eq ["r4", "r5", "r6"]
    allocation.location(v0).register?.should be_true
    allocation.location(v1).register?.should be_true
    allocation.location(v0).register.should_not eq allocation.location(v1).register
  end

  it "uses the documented defaults of eight registers and three scratch registers" do
    function, _v0, _v1 = simple_function

    allocation = P::RegAlloc.allocate(function, cfg_for(function))

    allocation.scratch_registers.should eq ["r8", "r9", "r10"]
    allocation.used_registers.all? { |name| name[0] == 'r' && name[1..].to_i < 8 }.should be_true
  end

  it "reuses a register after its previous value dies" do
    function, v0, v1, v2 = reuse_function

    allocation = P::RegAlloc.allocate(function, cfg_for(function),
      {"registers" => "2"})

    allocation.spilled.should be_empty
    allocation.location(v0).register.should eq allocation.location(v2).register
    allocation.location(v0).register.should_not eq allocation.location(v1).register
    allocation.used_registers.should eq ["r0", "r1"]
  end

  it "gives interfering values distinct registers" do
    function = P::MFunction.new("interference")
    block = function.new_block
    v0 = function.new_vreg
    v1 = function.new_vreg
    v2 = function.new_vreg
    v3 = function.new_vreg
    block.push(P::MInstr.imm(P::MOp::MovImm, v0, BigInt.new(1)))
    block.push(P::MInstr.imm(P::MOp::MovImm, v1, BigInt.new(2)))
    block.push(P::MInstr.reg(P::MOp::Add, v2, [v0, v1]))
    block.push(P::MInstr.reg(P::MOp::Add, v3, [v1, v2]))
    block.push(P::MInstr.ret(v3))

    allocation = P::RegAlloc.allocate(function, cfg_for(function),
      {"registers" => "3"})

    allocation.location(v0).register.should_not eq allocation.location(v1).register
    allocation.location(v0).register.should_not eq allocation.location(v2).register
    allocation.location(v1).register.should_not eq allocation.location(v2).register
  end

  it "honours boundary liveness supplied by the CFG" do
    function = P::MFunction.new("boundary")
    block = function.new_block
    v0 = function.new_vreg
    v1 = function.new_vreg
    block.push(P::MInstr.imm(P::MOp::MovImm, v0, BigInt.new(1)))
    block.push(P::MInstr.imm(P::MOp::MovImm, v1, BigInt.new(2)))
    block.push(P::MInstr.ret(v1))

    # The instruction-level range for v0 ends at position 0, but the CFG says
    # it remains live to the end of the block, so it must occupy a register
    # through v1's definition.
    live_in = {"B0" => Set(Int32).new}
    live_out = {"B0" => Set{v0.id}}
    allocation = P::RegAlloc.allocate(function, cfg_for(function, live_in, live_out),
      {"registers" => "1"})

    allocation.spilled.should eq [v1.id]
    allocation.location(v1).stack?.should be_true
    allocation.location(v0).register?.should be_true
  end

  it "spills the interval with the farthest end under pressure" do
    function, v0, v1, _v2, _v3 = spill_function(frame_size: 7)

    allocation = P::RegAlloc.allocate(function, cfg_for(function),
      {"registers" => "1", "spills" => "on"})

    # v0 is live through the add, while v1 dies immediately; the allocator
    # keeps the shorter interval in the register and spills v0.
    allocation.spilled.should eq [v0.id]
    allocation.location(v0).stack?.should be_true
    allocation.location(v0).slot.should eq 7
    allocation.location(v1).register?.should be_true
    allocation.frame_size.should eq 8
  end

  it "numbers spill slots consecutively starting at function.frame_size" do
    function = P::MFunction.new("many-spills", frame_size: 3)
    block = function.new_block
    vregs = Array(P::VReg).new(7) { function.new_vreg }
    vregs.each_with_index do |vreg, index|
      block.push(P::MInstr.imm(P::MOp::MovImm, vreg, BigInt.new(index + 1)))
    end
    block.push(P::MInstr.reg(P::MOp::Add, function.new_vreg, [vregs[0], vregs[1]]))
    block.push(P::MInstr.reg(P::MOp::Add, function.new_vreg, [vregs[2], vregs[3]]))
    sum = function.new_vreg
    block.push(P::MInstr.reg(P::MOp::Add, sum, [vregs[4], vregs[5]]))
    last = function.new_vreg
    block.push(P::MInstr.reg(P::MOp::Add, last, [sum, vregs[6]]))
    block.push(P::MInstr.ret(last))

    allocation = P::RegAlloc.allocate(function, cfg_for(function),
      {"registers" => "2"})

    allocation.spilled.size.should be >= 2
    allocation.spilled.each_with_index do |id, index|
      allocation.locations[id].slot.should eq 3 + index
    end
    allocation.frame_size.should eq 3 + allocation.spilled.size
  end

  it "produces deterministic, id-sorted allocation text" do
    function, _v0, _v1, _v2 = reuse_function
    options = {"registers" => "3", "scratch" => "2"}

    first = P::RegAlloc.allocate(function, cfg_for(function), options)
    second = P::RegAlloc.allocate(function, cfg_for(function), options)

    first.to_text.should eq second.to_text
    first.locations.should eq second.locations

    ids = [] of Int32
    first.to_text.each_line do |line|
      if match = line.match(/\A(\d+) /)
        ids << match[1].to_i
      end
    end
    ids.should eq ids.sort
  end

  it "raises E_REGALLOC when spills are disabled under pressure" do
    function, _v0, _v1, _v2, _v3 = spill_function

    error = expect_raises(XenuSynth::XenuError) do
      P::RegAlloc.allocate(function, cfg_for(function),
        {"registers" => "1", "spills" => "off"})
    end

    error.code.should eq "E_REGALLOC"
    error.message.to_s.should contain "spills are disabled"
  end

  it "keeps a loop-carried value live across the back edge" do
    function = P::MFunction.new("loop")
    header = function.new_block
    body = function.new_block
    carried = function.new_vreg
    temporary = function.new_vreg
    later = function.new_vreg

    header.push(P::MInstr.imm(P::MOp::MovImm, carried, BigInt.new(0)))
    header.push(P::MInstr.jump(body.label))
    body.push(P::MInstr.reg(P::MOp::Add, temporary, [carried, carried]))
    body.push(P::MInstr.imm(P::MOp::MovImm, later, BigInt.new(7)))
    body.push(P::MInstr.jump(body.label))

    allocation = P::RegAlloc.allocate(function, cfg_for(function),
      {"registers" => "2"})

    # `carried` is live out of the body because the back edge re-enters it.
    # `later` must therefore not reuse its register even though the last
    # textual use of `carried` is earlier in the block.
    allocation.location(later).register?.should be_true
    allocation.location(later).register.should_not eq allocation.location(carried).register
  end
end
