require "spec"
require "../../src/xenusynth/sdk"
require "../../src/xenusynth/plugins/ir"
require "../../src/xenusynth/plugins/ctrlflow"

private def cf_vreg(function : XenuSynth::Plugins::MFunction, id : Int32) : XenuSynth::Plugins::VReg
  function.register(XenuSynth::Plugins::VReg.new(id, "v#{id}"))
end

private def cf_mov_imm(dst : XenuSynth::Plugins::VReg, value : Int32) : XenuSynth::Plugins::MInstr
  XenuSynth::Plugins::MInstr.imm(XenuSynth::Plugins::MOp::MovImm, dst, BigInt.new(value))
end

private def cf_ret(value : XenuSynth::Plugins::VReg? = nil)
  XenuSynth::Plugins::MInstr.ret(value)
end

private def cf_jmp(label : String) : XenuSynth::Plugins::MInstr
  XenuSynth::Plugins::MInstr.jump(label)
end

private def cf_brz(cond : XenuSynth::Plugins::VReg, label : String) : XenuSynth::Plugins::MInstr
  XenuSynth::Plugins::MInstr.branch(XenuSynth::Plugins::MOp::BrZ, cond, label)
end

private def cf_reg_op(op : XenuSynth::Plugins::MOp, dst : XenuSynth::Plugins::VReg,
                      srcs : Array(XenuSynth::Plugins::VReg) = [] of XenuSynth::Plugins::VReg)
  XenuSynth::Plugins::MInstr.reg(op, dst, srcs)
end

private def cf_cfg_error(function : XenuSynth::Plugins::MFunction) : String
  cfg = XenuSynth::Plugins::CtrlFlow.build(function)
  error = expect_raises(XenuSynth::XenuError) { cfg.validate! }
  error.code
end

describe XenuSynth::Plugins::CtrlFlow do
  it "builds a straight-line CFG with dominators, idoms, and liveness" do
    function = XenuSynth::Plugins::MFunction.new("straight")
    v0 = cf_vreg(function, 0)
    v1 = cf_vreg(function, 1)

    b0 = XenuSynth::Plugins::MBlock.new("B0")
    b0.push(cf_mov_imm(v0, 1))
    b0.push(cf_jmp("B1"))

    b1 = XenuSynth::Plugins::MBlock.new("B1")
    b1.push(cf_reg_op(XenuSynth::Plugins::MOp::Mov, v1, [v0]))
    b1.push(cf_jmp("B2"))

    b2 = XenuSynth::Plugins::MBlock.new("B2")
    b2.push(cf_ret(v1))

    function << b0 << b1 << b2
    cfg = XenuSynth::Plugins::CtrlFlow.build(function)
    cfg.validate!

    cfg.successors.should eq({
      "B0" => ["B1"],
      "B1" => ["B2"],
      "B2" => [] of String,
    })
    cfg.predecessors.should eq({
      "B0" => [] of String,
      "B1" => ["B0"],
      "B2" => ["B1"],
    })
    cfg.reachable.should eq Set{"B0", "B1", "B2"}
    cfg.dominators.should eq({
      "B0" => Set{"B0"},
      "B1" => Set{"B0", "B1"},
      "B2" => Set{"B0", "B1", "B2"},
    })
    cfg.immediate_dominators.should eq({"B1" => "B0", "B2" => "B1"})
    cfg.loops.should be_empty

    cfg.live_in.should eq({
      "B0" => Set(Int32).new,
      "B1" => Set{0},
      "B2" => Set{1},
    })
    cfg.live_out.should eq({
      "B0" => Set{0},
      "B1" => Set{1},
      "B2" => Set(Int32).new,
    })
  end

  it "falls through to the next block when there is no terminator" do
    function = XenuSynth::Plugins::MFunction.new("fallthrough")
    v0 = cf_vreg(function, 0)

    b0 = XenuSynth::Plugins::MBlock.new("B0")
    b0.push(cf_mov_imm(v0, 7))

    b1 = XenuSynth::Plugins::MBlock.new("B1")
    b1.push(cf_ret(v0))

    function << b0 << b1
    cfg = XenuSynth::Plugins::CtrlFlow.build(function)
    cfg.validate!

    cfg.successors["B0"].should eq ["B1"]
    cfg.predecessors["B1"].should eq ["B0"]
    cfg.reachable.should eq Set{"B0", "B1"}
    cfg.immediate_dominators.should eq({"B1" => "B0"})
  end

  it "handles an if/else with a conditional branch and a fallthrough" do
    function = XenuSynth::Plugins::MFunction.new("ifelse")
    v0 = cf_vreg(function, 0)

    b0 = XenuSynth::Plugins::MBlock.new("B0")
    b0.push(cf_brz(v0, "B2"))

    b1 = XenuSynth::Plugins::MBlock.new("B1")
    b1.push(cf_jmp("B3"))

    b2 = XenuSynth::Plugins::MBlock.new("B2")
    b2.push(cf_jmp("B3"))

    b3 = XenuSynth::Plugins::MBlock.new("B3")
    b3.push(cf_ret(v0))

    function << b0 << b1 << b2 << b3
    cfg = XenuSynth::Plugins::CtrlFlow.build(function)
    cfg.validate!

    cfg.successors["B0"].should eq ["B2", "B1"]
    cfg.predecessors["B3"].should eq ["B1", "B2"]
    cfg.immediate_dominators.should eq({"B1" => "B0", "B2" => "B0", "B3" => "B0"})
    cfg.dominators["B3"].should eq Set{"B0", "B3"}
  end

  it "finds a natural loop with a back edge and tracks loop-carried liveness" do
    function = XenuSynth::Plugins::MFunction.new("loop")
    v0 = cf_vreg(function, 0)
    v1 = cf_vreg(function, 1)

    b0 = XenuSynth::Plugins::MBlock.new("B0")
    b0.push(cf_brz(v0, "B2"))

    b1 = XenuSynth::Plugins::MBlock.new("B1")
    b1.push(cf_reg_op(XenuSynth::Plugins::MOp::Add, v1, [v1, v0]))
    b1.push(cf_jmp("B0"))

    b2 = XenuSynth::Plugins::MBlock.new("B2")
    b2.push(cf_ret(v1))

    function << b0 << b1 << b2
    cfg = XenuSynth::Plugins::CtrlFlow.build(function)
    cfg.validate!

    cfg.successors["B0"].should eq ["B2", "B1"]
    cfg.successors["B1"].should eq ["B0"]

    cfg.dominators.should eq({
      "B0" => Set{"B0"},
      "B1" => Set{"B0", "B1"},
      "B2" => Set{"B0", "B2"},
    })
    cfg.immediate_dominators.should eq({"B1" => "B0", "B2" => "B0"})

    cfg.loops.size.should eq 1
    loop_header = cfg.loops.first
    loop_header.header.should eq "B0"
    loop_header.blocks.should eq Set{"B0", "B1"}
    loop_header.back_edges.should eq [
      XenuSynth::Plugins::CtrlFlow::Edge.new("B1", "B0"),
    ]

    # v1 is read and written in B1 and read in B2, so it stays live across
    # the back edge (and is live on entry through the loop header).
    cfg.live_in["B0"].should eq Set{0, 1}
    cfg.live_out["B0"].should eq Set{0, 1}
    cfg.live_in["B1"].should eq Set{0, 1}
    cfg.live_out["B1"].should eq Set{0, 1}
    cfg.live_in["B2"].should eq Set{1}
    cfg.live_out["B2"].should eq Set(Int32).new
  end

  it "keeps unreachable blocks out of reachability, dominance, and liveness" do
    function = XenuSynth::Plugins::MFunction.new("unreachable")
    v0 = cf_vreg(function, 0)

    b0 = XenuSynth::Plugins::MBlock.new("B0")
    b0.push(cf_ret(v0))

    b1 = XenuSynth::Plugins::MBlock.new("B1")
    b1.push(cf_jmp("B0"))

    function << b0 << b1
    cfg = XenuSynth::Plugins::CtrlFlow.build(function)
    cfg.validate!

    cfg.successors["B1"].should eq ["B0"]
    cfg.predecessors["B0"].should eq ["B1"]
    cfg.reachable.should eq Set{"B0"}
    cfg.dominators.should eq({"B0" => Set{"B0"}})
    cfg.immediate_dominators.should be_empty
    cfg.loops.should be_empty
    cfg.live_in.keys.should eq ["B0"]
    cfg.live_out.keys.should eq ["B0"]
  end

  it "raises E_CFG for invalid branch targets, duplicate labels, and misplaced terminators" do
    unknown = XenuSynth::Plugins::MFunction.new("unknown")
    cond = cf_vreg(unknown, 0)
    entry = XenuSynth::Plugins::MBlock.new("B0")
    entry.push(cf_brz(cond, "missing"))
    unknown << entry
    cf_cfg_error(unknown).should eq "E_CFG"

    duplicate = XenuSynth::Plugins::MFunction.new("duplicate")
    first = XenuSynth::Plugins::MBlock.new("B0")
    first.push(cf_ret)
    second = XenuSynth::Plugins::MBlock.new("B0")
    second.push(cf_ret)
    duplicate << first << second
    cf_cfg_error(duplicate).should eq "E_CFG"

    misplaced = XenuSynth::Plugins::MFunction.new("misplaced")
    misplaced_block = XenuSynth::Plugins::MBlock.new("B0")
    misplaced_block.push(cf_jmp("B1"))
    misplaced_block.push(XenuSynth::Plugins::MInstr.new(XenuSynth::Plugins::MOp::Nop))
    tail = XenuSynth::Plugins::MBlock.new("B1")
    tail.push(cf_ret)
    misplaced << misplaced_block << tail
    cf_cfg_error(misplaced).should eq "E_CFG"

    empty = XenuSynth::Plugins::MFunction.new("empty")
    cf_cfg_error(empty).should eq "E_CFG"
  end

  it "renders deterministic text and dot output" do
    function = XenuSynth::Plugins::MFunction.new("straight")
    v0 = cf_vreg(function, 0)
    v1 = cf_vreg(function, 1)

    b0 = XenuSynth::Plugins::MBlock.new("B0")
    b0.push(cf_mov_imm(v0, 1))
    b0.push(cf_jmp("B1"))

    b1 = XenuSynth::Plugins::MBlock.new("B1")
    b1.push(cf_reg_op(XenuSynth::Plugins::MOp::Mov, v1, [v0]))
    b1.push(cf_jmp("B2"))

    b2 = XenuSynth::Plugins::MBlock.new("B2")
    b2.push(cf_ret(v1))

    function << b0 << b1 << b2
    cfg = XenuSynth::Plugins::CtrlFlow.build(function)
    cfg.validate!

    expected = [
      "# cfg 1",
      "function straight",
      "entry B0",
      "blocks 3",
      "reachable",
      "  B0 B1 B2",
      "successors",
      "  B0 -> B1",
      "  B1 -> B2",
      "  B2 -> none",
      "predecessors",
      "  B0 -> none",
      "  B1 -> B0",
      "  B2 -> B1",
      "dominators",
      "  B0 -> B0",
      "  B1 -> B0 B1",
      "  B2 -> B0 B1 B2",
      "idoms",
      "  B1 -> B0",
      "  B2 -> B1",
      "loops",
      "  none",
      "liveness",
      "  B0 live-in: none live-out: 0",
      "  B1 live-in: 0 live-out: 1",
      "  B2 live-in: 1 live-out: none",
    ].join("\n") + "\n"

    cfg.to_text.should eq expected
    cfg.to_text.should eq cfg.to_text

    dot = cfg.to_dot
    dot.should eq dot
    dot.should contain "digraph \"straight\" {"
    dot.should contain "\"B0\" -> \"B1\";"
    dot.should contain "\"B1\" -> \"B2\";"
    dot.should contain "live-in: none"
    dot.should contain "live-out: 1"
    dot.should contain "idom: B1"
  end
end
