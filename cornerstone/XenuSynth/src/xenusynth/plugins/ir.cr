require "big"
require "../sdk"

module XenuSynth
  # Compiler plugins live outside the core. The only thing they share is the
  # machine-oriented IR in this file: a function is a list of basic blocks,
  # each holding three-address instructions over virtual registers.
  #
  # The IR deliberately keeps source spans on every instruction. That lets
  # later stages (scheduling, allocation, emission, the VM) report a useful
  # location even after the abstract syntax tree is gone.
  module Plugins
    VERSION = "0.1.0"

    # Register classes are the only typed distinction the machine IR keeps.
    # Unit is represented by the absence of a result type on a function.
    enum RegClass
      Int
      Bool

      def display : String
        to_s
      end
    end

    # A virtual register. IDs are unique inside one MFunction; names are for
    # diagnostics and deterministic output only.
    struct VReg
      getter id : Int32
      getter name : String
      getter reg_class : RegClass

      def initialize(@id : Int32, @name : String, @reg_class : RegClass = RegClass::Int)
      end

      def to_s(io : IO) : Nil
        io << @name
      end
    end

    # The target instruction set is a small, deterministic RISC: registers are
    # named r0..r(N-1), memory is a frame of fixed-size slots, and branches
    # name labels. Every operation is three-address except compares, which
    # write a Bool.
    enum MOp
      Mov
      MovImm
      Add
      Sub
      Mul
      Div
      Mod
      Neg
      Not
      And
      Or
      CmpEq
      CmpNe
      CmpLt
      CmpLe
      CmpGt
      CmpGe
      LoadSlot
      StoreSlot
      Jmp
      BrZ
      BrNZ
      Ret
      Halt
      Nop

      def branch? : Bool
        case self
        when Jmp, BrZ, BrNZ then true
        else                     false
        end
      end

      def terminator? : Bool
        branch? || self == Ret || self == Halt
      end

      def trap? : Bool
        self == Div || self == Mod
      end

      def memory? : Bool
        self == LoadSlot || self == StoreSlot
      end

      def mnemonic : String
        case self
        when Mov       then "mov"
        when MovImm    then "li"
        when Add       then "add"
        when Sub       then "sub"
        when Mul       then "mul"
        when Div       then "div"
        when Mod       then "mod"
        when Neg       then "neg"
        when Not       then "not"
        when And       then "and"
        when Or        then "or"
        when CmpEq     then "seq"
        when CmpNe     then "sne"
        when CmpLt     then "slt"
        when CmpLe     then "sle"
        when CmpGt     then "sgt"
        when CmpGe     then "sge"
        when LoadSlot  then "load"
        when StoreSlot then "store"
        when Jmp       then "j"
        when BrZ       then "jz"
        when BrNZ      then "jnz"
        when Ret       then "ret"
        when Halt      then "halt"
        when Nop       then "nop"
        else                "nop"
        end
      end
    end

    # One machine instruction.
    #
    #   Mov        dst, srcs[0]
    #   MovImm     dst, imm
    #   Add..Or    dst, srcs[0], srcs[1]
    #   Neg/Not    dst, srcs[0]
    #   CmpXX      dst, srcs[0], srcs[1]
    #   LoadSlot   dst, slot
    #   StoreSlot  srcs[0], slot
    #   Jmp        label
    #   BrZ/BrNZ   srcs[0], label
    #   Ret        optional srcs[0]
    class MInstr
      getter op : MOp
      getter dst : VReg?
      getter srcs : Array(VReg)
      getter imm : BigInt?
      getter label : String?
      getter slot : Int32?
      getter span : Span?
      getter note : String?

      def initialize(@op : MOp, @dst : VReg? = nil,
                     @srcs : Array(VReg) = [] of VReg,
                     @imm : BigInt? = nil, @label : String? = nil,
                     @slot : Int32? = nil, @span : Span? = nil,
                     @note : String? = nil)
      end

      def self.reg(op : MOp, dst : VReg, srcs : Array(VReg) = [] of VReg,
                   span : Span? = nil, note : String? = nil) : MInstr
        new(op, dst, srcs, span: span, note: note)
      end

      def self.imm(op : MOp, dst : VReg, value : BigInt,
                   span : Span? = nil) : MInstr
        new(op, dst, imm: value, span: span)
      end

      def self.cmp(op : MOp, dst : VReg, left : VReg, right : VReg,
                   span : Span? = nil) : MInstr
        new(op, dst, [left, right], span: span)
      end

      def self.load_slot(dst : VReg, slot : Int32, span : Span? = nil) : MInstr
        new(MOp::LoadSlot, dst, span: span, slot: slot)
      end

      def self.store_slot(slot : Int32, src : VReg, span : Span? = nil) : MInstr
        new(MOp::StoreSlot, nil, [src], span: span, slot: slot)
      end

      def self.jump(label : String, span : Span? = nil) : MInstr
        new(MOp::Jmp, label: label, span: span)
      end

      def self.branch(op : MOp, cond : VReg, label : String,
                      span : Span? = nil) : MInstr
        new(op, nil, [cond], label: label, span: span)
      end

      def self.ret(value : VReg? = nil, span : Span? = nil) : MInstr
        new(MOp::Ret, nil, value ? [value] : [] of VReg, span: span)
      end

      def uses : Array(VReg)
        @srcs
      end

      def defs : Array(VReg)
        dst = @dst
        dst ? [dst] : [] of VReg
      end

      def branch_target : String?
        @op.branch? ? @label : nil
      end

      def memory_key : Int32?
        @op.memory? ? @slot : nil
      end

      def with(op : MOp = @op, dst : VReg? = @dst,
               srcs : Array(VReg) = @srcs, imm : BigInt? = @imm,
               label : String? = @label, slot : Int32? = @slot,
               span : Span? = @span, note : String? = @note) : MInstr
        MInstr.new(op, dst, srcs, imm, label, slot, span, note)
      end

      def to_s(io : IO) : Nil
        io << @op.mnemonic
        case @op
        when MOp::MovImm
          io << ' ' << @dst << ", " << @imm
        when MOp::LoadSlot
          io << ' ' << @dst << ", slot" << @slot
        when MOp::StoreSlot
          io << ' ' << @srcs.first? << ", slot" << @slot
        when MOp::Jmp
          io << ' ' << @label
        when MOp::BrZ, MOp::BrNZ
          io << ' ' << @srcs.first? << ", " << @label
        when MOp::Ret
          if value = @srcs.first?
            io << ' ' << value
          end
        when MOp::Halt, MOp::Nop
          # No operands.
        else
          if dst = @dst
            io << ' ' << dst
            @srcs.each_with_index do |src, index|
              io << (index == 0 ? ", " : ", ") << src
            end
          end
        end
      end
    end

    # A basic block. Terminators are ordinary instructions and must be the
    # last element when present.
    class MBlock
      getter label : String
      getter instructions : Array(MInstr)
      getter span : Span?

      def initialize(@label : String, @instructions : Array(MInstr) = [] of MInstr,
                     @span : Span? = nil)
      end

      def terminator : MInstr?
        last = @instructions.last?
        last if last && last.op.terminator?
      end

      def push(instruction : MInstr) : Nil
        @instructions << instruction
      end

      def succ_labels : Array(String)
        terminator.try(&.branch_target).try { |target| [target] } || [] of String
      end

      def to_s(io : IO) : Nil
        io << @label << ':'
        @instructions.each { |instruction| io << "\n  " << instruction }
      end
    end

    # A machine function. `frame_size` is the number of 64-bit memory slots a
    # function reserves; slot indexes are zero-based and local to the frame.
    # `result_type` records how the caller should display the returned value
    # (nil means Unit).
    class MFunction
      getter name : String
      getter blocks : Array(MBlock)
      getter vregs : Hash(Int32, VReg)
      getter features : Hash(String, Bool)
      getter frame_size : Int32
      getter result_type : RegClass?
      property schedule_cycles : Int32

      def initialize(@name : String, @blocks : Array(MBlock) = [] of MBlock,
                     @vregs : Hash(Int32, VReg) = {} of Int32 => VReg,
                     @features : Hash(String, Bool) = {} of String => Bool,
                     @frame_size : Int32 = 0, @result_type : RegClass? = nil,
                     @schedule_cycles : Int32 = 0)
        @next_vreg_id = (@vregs.keys.max? || -1) + 1
        @next_block_id = @blocks.size
        @label_counter = 0
      end

      def entry : MBlock?
        @blocks.first?
      end

      def block(label : String) : MBlock?
        @blocks.find { |candidate| candidate.label == label }
      end

      def <<(block : MBlock) : MFunction
        @blocks << block
        @next_block_id += 1
        self
      end

      def new_vreg(prefix : String = "v", reg_class : RegClass = RegClass::Int) : VReg
        id = @next_vreg_id
        @next_vreg_id += 1
        vreg = VReg.new(id, "#{prefix}#{id}", reg_class)
        @vregs[id] = vreg
        vreg
      end

      def register(vreg : VReg) : VReg
        @vregs[vreg.id] = vreg
        vreg
      end

      def new_block(prefix : String = "B") : MBlock
        label = "#{prefix}#{@next_block_id}"
        @next_block_id += 1
        block = MBlock.new(label)
        @blocks << block
        block
      end

      def new_label(prefix : String = "L") : String
        label = "#{prefix}#{@label_counter}"
        @label_counter += 1
        label
      end

      def each_instruction(&block : MInstr ->) : Nil
        @blocks.each { |machine_block| machine_block.instructions.each(&block) }
      end

      def all_instructions : Array(MInstr)
        result = [] of MInstr
        each_instruction { |instruction| result << instruction }
        result
      end

      def to_s(io : IO) : Nil
        io << "function " << @name << " frame " << @frame_size
        io << " result " << (@result_type || RegClass::Int) << '\n'
        @blocks.each { |machine_block| io << machine_block << '\n' }
      end
    end

    # Deterministic text used by `lower --stage=...` artifacts and by tests.
    module IR
      extend self

      def dump(function : MFunction) : String
        String.build do |io|
          io << "# mini-ir 1\n"
          io << "function " << function.name << '\n'
          io << "frame " << function.frame_size << '\n'
          io << "result " << (function.result_type.try(&.display) || "Unit") << '\n'
          io << "features"
          if function.features.empty?
            io << " none\n"
          else
            function.features.keys.sort.each do |name|
              io << ' ' << name << '=' << (function.features[name] ? "on" : "off")
            end
            io << '\n'
          end
          function.blocks.each do |machine_block|
            io << "block " << machine_block.label << '\n'
            machine_block.instructions.each do |instruction|
              io << "  " << instruction << '\n'
            end
          end
        end
      end

      def validate(function : MFunction) : Nil
        unless function.entry
          raise XenuError.new("E_IR", "function #{function.name} has no entry block")
        end
        labels = Set(String).new
        function.blocks.each do |machine_block|
          unless labels.add?(machine_block.label)
            raise XenuError.new("E_IR", "duplicate block label #{machine_block.label}")
          end
        end
        function.blocks.each do |machine_block|
          machine_block.instructions.each do |instruction|
            if target = instruction.branch_target
              unless labels.includes?(target)
                raise XenuError.new("E_IR",
                  "block #{machine_block.label} branches to unknown label #{target}",
                  instruction.span)
              end
            end
            if instruction.op.memory?
              slot = instruction.slot
              unless slot && 0 <= slot < function.frame_size
                raise XenuError.new("E_IR",
                  "invalid frame slot #{instruction.slot.inspect} in #{machine_block.label}",
                  instruction.span)
              end
            end
          end
        end
      end

      def result(value : RegClass?) : String
        value.try(&.display) || "Unit"
      end
    end
  end
end
