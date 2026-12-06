require "../spec_helper"

alias XPlugins = XenuSynth::Plugins

private def isched_cfg(function : XPlugins::MFunction) : XPlugins::CtrlFlow::CFG
  # Build the CFG directly: scheduling must not require live sets or any other
  # analysis result from the control-flow pass.
  XPlugins::CtrlFlow::CFG.new(function)
end

private def isched_run(function : XPlugins::MFunction) : XPlugins::MFunction
  XPlugins::ISched.schedule(function, isched_cfg(function))
end

private def isched_function(name : String = "main", frame_size : Int32 = 0,
                            result_type : XPlugins::RegClass? = nil) : XPlugins::MFunction
  XPlugins::MFunction.new(name, frame_size: frame_size, result_type: result_type)
end

private def isched_mov_imm(function : XPlugins::MFunction,
                           dst : XPlugins::VReg, value : Int32) : XPlugins::MInstr
  XPlugins::MInstr.imm(XPlugins::MOp::MovImm, dst, BigInt.new(value))
end

private def isched_add(function : XPlugins::MFunction, dst : XPlugins::VReg,
                       src : XPlugins::VReg) : XPlugins::MInstr
  XPlugins::MInstr.reg(XPlugins::MOp::Add, dst, [src, src])
end

private def isched_position(instructions : Array(XPlugins::MInstr),
                            target : XPlugins::MInstr) : Int32
  index = instructions.index { |candidate| candidate.same?(target) }
  index || raise "instruction not found in scheduled block"
end

private def isched_push(block : XPlugins::MBlock,
                        instructions : Array(XPlugins::MInstr)) : Nil
  instructions.each { |instruction| block.push(instruction) }
end

describe XenuSynth::Plugins::ISched do
  it "schedules a longer dependency chain before independent work" do
    function = isched_function("reorder", result_type: XPlugins::RegClass::Int)
    block = function.new_block("B")
    chain = function.new_vreg
    mid = function.new_vreg
    leaf = function.new_vreg
    independent = function.new_vreg

    root = isched_mov_imm(function, chain, 1)
    side = isched_mov_imm(function, independent, 2)
    middle = isched_add(function, mid, chain)
    end_of_chain = isched_add(function, leaf, mid)
    ret = XPlugins::MInstr.ret(leaf)
    isched_push(block, [root, side, middle, end_of_chain, ret])

    scheduled = isched_run(function).blocks.first.instructions
    scheduled.size.should eq 5
    scheduled.last.should be ret

    isched_position(scheduled, root).should be < isched_position(scheduled, middle)
    isched_position(scheduled, middle).should be < isched_position(scheduled, end_of_chain)
    isched_position(scheduled, end_of_chain).should be < isched_position(scheduled, ret)
    # `side` was originally second, but it has no dependants while `middle`
    # continues a critical chain, so it may move later (but never before root).
    isched_position(scheduled, middle).should be < isched_position(scheduled, side)
  end

  it "honours RAW dependencies" do
    function = isched_function
    block = function.new_block("B")
    value = function.new_vreg
    first = function.new_vreg
    second = function.new_vreg

    definition = isched_mov_imm(function, value, 1)
    read = isched_add(function, first, value)
    dependent = isched_add(function, second, first)
    ret = XPlugins::MInstr.ret(second)
    isched_push(block, [definition, read, dependent, ret])

    scheduled = isched_run(function).blocks.first.instructions
    isched_position(scheduled, definition).should be < isched_position(scheduled, read)
    isched_position(scheduled, read).should be < isched_position(scheduled, dependent)
    isched_position(scheduled, dependent).should be < isched_position(scheduled, ret)
  end

  it "honours WAR dependencies" do
    function = isched_function
    block = function.new_block("B")
    value = function.new_vreg
    scratch = function.new_vreg
    result = function.new_vreg

    first_write = isched_mov_imm(function, value, 1)
    read = isched_add(function, scratch, value)
    second_write = isched_mov_imm(function, value, 2)
    use = isched_add(function, result, value)
    ret = XPlugins::MInstr.ret(result)
    isched_push(block, [first_write, read, second_write, use, ret])

    scheduled = isched_run(function).blocks.first.instructions
    isched_position(scheduled, first_write).should be < isched_position(scheduled, read)
    isched_position(scheduled, read).should be < isched_position(scheduled, second_write)
    isched_position(scheduled, second_write).should be < isched_position(scheduled, use)
  end

  it "honours WAW dependencies" do
    function = isched_function
    block = function.new_block("B")
    value = function.new_vreg
    result = function.new_vreg

    first_write = isched_mov_imm(function, value, 1)
    second_write = isched_mov_imm(function, value, 2)
    use = isched_add(function, result, value)
    ret = XPlugins::MInstr.ret(result)
    isched_push(block, [first_write, second_write, use, ret])

    scheduled = isched_run(function).blocks.first.instructions
    isched_position(scheduled, first_write).should be < isched_position(scheduled, second_write)
    isched_position(scheduled, second_write).should be < isched_position(scheduled, use)
  end

  it "orders loads and stores that use the same frame slot" do
    function = isched_function("memory", frame_size: 1,
      result_type: XPlugins::RegClass::Int)
    block = function.new_block("B")
    first_value = function.new_vreg
    second_value = function.new_vreg
    loaded = function.new_vreg
    result = function.new_vreg

    prepare_first = isched_mov_imm(function, first_value, 1)
    first_store = XPlugins::MInstr.store_slot(0, first_value)
    prepare_second = isched_mov_imm(function, second_value, 2)
    second_store = XPlugins::MInstr.store_slot(0, second_value)
    load = XPlugins::MInstr.load_slot(loaded, 0)
    use = isched_add(function, result, loaded)
    ret = XPlugins::MInstr.ret(result)
    isched_push(block, [prepare_first, first_store, prepare_second,
                        second_store, load, use, ret])

    scheduled = isched_run(function).blocks.first.instructions
    isched_position(scheduled, first_store).should be < isched_position(scheduled, second_store)
    isched_position(scheduled, second_store).should be < isched_position(scheduled, load)
    isched_position(scheduled, load).should be < isched_position(scheduled, use)
  end

  it "keeps a branch terminator last and preserves function metadata" do
    function = isched_function("branch", frame_size: 1,
      result_type: XPlugins::RegClass::Int)
    function.features["debug"] = true
    entry = function.new_block("B")
    exit = function.new_block("B")
    value = function.new_vreg
    result = function.new_vreg

    set_up = isched_mov_imm(function, value, 3)
    compute = isched_add(function, result, value)
    jump = XPlugins::MInstr.jump(exit.label)
    ret = XPlugins::MInstr.ret(result)
    isched_push(entry, [set_up, compute, jump])
    exit.push(ret)
    original = function.all_instructions

    scheduled = isched_run(function)
    scheduled.blocks.map(&.label).should eq [entry.label, exit.label]
    scheduled.blocks[0].instructions.last.should be jump
    scheduled.blocks[1].instructions.last.should be ret
    scheduled.frame_size.should eq 1
    scheduled.result_type.should eq XPlugins::RegClass::Int
    scheduled.features["debug"].should be_true
    scheduled.vregs.size.should eq function.vregs.size

    flattened = scheduled.all_instructions
    flattened.size.should eq original.size
    original.each { |instruction| flattened.includes?(instruction).should be_true }
  end

  it "rejects a terminator that is not the last instruction" do
    function = isched_function("bad-terminator")
    entry = function.new_block("B")
    exit = function.new_block("B")
    value = function.new_vreg
    jump = XPlugins::MInstr.jump(exit.label)
    after = isched_mov_imm(function, value, 1)
    isched_push(entry, [jump, after])
    exit.push(XPlugins::MInstr.ret(value))

    error = expect_raises(XenuSynth::XenuError, /terminator.*last/) do
      isched_run(function)
    end
    error.code.should eq "E_SCHEDULE"
  end

  it "is deterministic across repeated runs" do
    function = isched_function("stable", result_type: XPlugins::RegClass::Int)
    block = function.new_block("B")
    first = function.new_vreg
    second = function.new_vreg
    third = function.new_vreg
    instructions = [
      isched_mov_imm(function, first, 1),
      isched_mov_imm(function, second, 2),
      isched_add(function, third, first),
      isched_add(function, first, second),
      XPlugins::MInstr.ret(third),
    ]
    isched_push(block, instructions)

    first_run = isched_run(function)
    second_run = isched_run(function)
    XPlugins::IR.dump(first_run).should eq XPlugins::IR.dump(second_run)
    first_run.schedule_cycles.should eq second_run.schedule_cycles
    first_run.blocks.map(&.label).should eq second_run.blocks.map(&.label)
  end

  it "sets a sane deterministic schedule cycle estimate" do
    function = isched_function("cycles", result_type: XPlugins::RegClass::Int)
    block = function.new_block("B")
    value = function.new_vreg
    result = function.new_vreg
    isched_push(block, [
      isched_mov_imm(function, value, 1),
      isched_add(function, result, value),
      isched_add(function, value, result),
      XPlugins::MInstr.ret(result),
    ])

    scheduled = isched_run(function)
    scheduled.schedule_cycles.should be >= 1
    scheduled.schedule_cycles.should be <= function.all_instructions.size
  end

  it "detects a dependency cycle" do
    error = expect_raises(XenuSynth::XenuError, /cycle/) do
      XPlugins::ISched.topological_order(3, [[1], [2], [0]], [1, 1, 1])
    end
    error.code.should eq "E_SCHEDULE"
  end
end
