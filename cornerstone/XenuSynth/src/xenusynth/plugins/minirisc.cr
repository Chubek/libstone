require "big"
require "../backend"
require "./ir"
require "./ctrlflow"
require "./isel"
require "./isched"
require "./regalloc"

module XenuSynth
  module Plugins
    # The MiniRISC target: a small register machine with a frame, integer and
    # boolean values, and textual assembly. This file owns the pass pipeline
    # and the machine interpreter; the individual passes live in their own
    # plugin files.
    module MiniRISC
      extend self

      # ---------------------------------------------------------------------
      # Emission
      # ---------------------------------------------------------------------

      # Assemble the scheduled and allocated function into textual MiniRISC
      # assembly.
      #
      # Every instruction in the IR is emitted. Source operands that live in
      # the frame are materialised into a scratch register first; a destination
      # that lives in the frame is computed in a scratch register and stored
      # back afterwards. Three scratch registers are enough for any single
      # instruction (two sources plus a distinct destination).
      def emit(function : MFunction, allocation : RegAlloc::Allocation) : String
        unless function.entry
          emit_error("function #{function.name} has no entry block")
        end
        if allocation.frame_size < 0
          emit_error("negative frame size #{allocation.frame_size}")
        end

        labels = validate_function!(function)

        # Resolve and validate every operand before producing output. This
        # keeps malformed IR from yielding a partially valid artifact.
        function.blocks.each do |machine_block|
          machine_block.instructions.each do |instruction|
            validate_instruction!(function, allocation, instruction, labels)
          end
        end

        used = sorted_registers(allocation.used_registers, "used register")
        scratch = sorted_registers(allocation.scratch_registers, "scratch register")
        scratch.each { |name| validate_register_name!(name, nil) }

        String.build do |io|
          io << ".function " << function.name << '\n'
          io << ".frame " << allocation.frame_size << '\n'
          io << ".result " << IR.result(function.result_type) << '\n'
          io << ".registers"
          used.each { |name| io << ' ' << name }
          io << '\n'
          io << ".scratch"
          scratch.each { |name| io << ' ' << name }
          io << '\n'
          function.blocks.each do |machine_block|
            io << machine_block.label << ":\n"
            machine_block.instructions.each do |instruction|
              render_instruction!(io, allocation, instruction)
            end
          end
        end
      end

      private def emit_error(message : String, span : Span? = nil) : NoReturn
        raise XenuError.new("E_EMIT", message, span)
      end

      private def validate_function!(function : MFunction) : Set(String)
        labels = Set(String).new
        function.blocks.each do |machine_block|
          if machine_block.label.empty?
            emit_error("block with empty label in function #{function.name}")
          end
          unless labels.add?(machine_block.label)
            emit_error("duplicate block label #{machine_block.label}", machine_block.span)
          end
        end
        labels
      end

      private def validate_instruction!(function : MFunction,
                                        allocation : RegAlloc::Allocation,
                                        instruction : MInstr,
                                        labels : Set(String)) : Nil
        op = instruction.op
        span = instruction.span

        case op
        when MOp::Mov
          require_dst!(instruction)
          require_sources!(instruction, 1)
        when MOp::MovImm
          require_dst!(instruction)
          require_sources!(instruction, 0)
          unless instruction.imm
            emit_error("#{op.mnemonic} is missing its immediate operand", span)
          end
        when MOp::Add, MOp::Sub, MOp::Mul, MOp::Div, MOp::Mod,
             MOp::And, MOp::Or,
             MOp::CmpEq, MOp::CmpNe, MOp::CmpLt, MOp::CmpLe,
             MOp::CmpGt, MOp::CmpGe
          require_dst!(instruction)
          require_sources!(instruction, 2)
        when MOp::Neg, MOp::Not
          require_dst!(instruction)
          require_sources!(instruction, 1)
        when MOp::LoadSlot
          require_dst!(instruction)
          require_sources!(instruction, 0)
          slot = require_slot!(instruction)
          validate_memory_slot!(function, slot, span)
        when MOp::StoreSlot
          if instruction.dst
            emit_error("store must not have a destination", span)
          end
          require_sources!(instruction, 1)
          slot = require_slot!(instruction)
          validate_memory_slot!(function, slot, span)
        when MOp::Jmp
          if instruction.dst
            emit_error("jump must not have a destination", span)
          end
          require_sources!(instruction, 0)
          require_target!(instruction, labels)
        when MOp::BrZ, MOp::BrNZ
          if instruction.dst
            emit_error("branch must not have a destination", span)
          end
          require_sources!(instruction, 1)
          require_target!(instruction, labels)
        when MOp::Ret
          if instruction.dst
            emit_error("ret must not have a destination", span)
          end
          if instruction.srcs.size > 1
            emit_error("ret takes at most one operand", span)
          end
        when MOp::Halt, MOp::Nop
          if instruction.dst
            emit_error("#{op.mnemonic} must not have a destination", span)
          end
          require_sources!(instruction, 0)
        end

        # Every register the instruction names must have a physical location.
        instruction.defs.each { |vreg| resolve_location!(allocation, vreg, instruction) }
        instruction.uses.each { |vreg| resolve_location!(allocation, vreg, instruction) }
      end

      private def require_dst!(instruction : MInstr) : Nil
        unless instruction.dst
          emit_error("#{instruction.op.mnemonic} is missing its destination", instruction.span)
        end
      end

      private def require_sources!(instruction : MInstr, count : Int32) : Nil
        actual = instruction.srcs.size
        unless actual == count
          emit_error("#{instruction.op.mnemonic} expects #{count} source operand#{count == 1 ? "" : "s"}, got #{actual}",
            instruction.span)
        end
      end

      private def require_slot!(instruction : MInstr) : Int32
        instruction.slot || emit_error("#{instruction.op.mnemonic} is missing its frame slot",
          instruction.span)
      end

      private def require_target!(instruction : MInstr, labels : Set(String)) : Nil
        target = instruction.label
        unless target
          emit_error("#{instruction.op.mnemonic} is missing its target label", instruction.span)
        end
        unless labels.includes?(target)
          emit_error("#{instruction.op.mnemonic} targets unknown label #{target}", instruction.span)
        end
      end

      private def validate_memory_slot!(function : MFunction, slot : Int32,
                                        span : Span?) : Nil
        unless 0 <= slot < function.frame_size
          emit_error("invalid frame slot #{slot} (frame has #{function.frame_size} slots)", span)
        end
      end

      private def resolve_location!(allocation : RegAlloc::Allocation, vreg : VReg,
                                    instruction : MInstr) : RegAlloc::Location
        location = allocation.locations[vreg.id]?
        unless location
          emit_error("no allocation for virtual register #{vreg.name}", instruction.span)
        end
        case location.kind
        when RegAlloc::LocationKind::Register
          validate_register_name!(location.register, instruction.span)
          if location.register.nil?
            emit_error("register location for #{vreg.name} has no register name",
              instruction.span)
          end
        when RegAlloc::LocationKind::Stack
          spill_slot!(location, instruction)
        end
        location
      end

      private def spill_slot!(location : RegAlloc::Location, instruction : MInstr) : Int32
        slot = location.slot
        unless slot
          emit_error("stack location is missing its frame slot", instruction.span)
        end
        if slot < 0
          emit_error("negative spill slot #{slot}", instruction.span)
        end
        slot
      end

      private def validate_register_name!(name : String?, span : Span?) : String
        unless name
          emit_error("missing register name", span)
        end
        unless name.matches?(/\Ar\d+\z/)
          emit_error("invalid register name #{name.inspect}", span)
        end
        name
      end

      private def register_sort_key(name : String) : Tuple(Int32, String)
        if match = name.match(/\Ar(\d+)\z/)
          {match[1].to_i32, name}
        else
          {Int32::MAX, name}
        end
      end

      private def sorted_registers(names : Array(String), role : String) : Array(String)
        names.each do |name|
          unless name.matches?(/\Ar\d+\z/)
            emit_error("invalid #{role} name #{name.inspect}")
          end
        end
        names.uniq.sort_by { |name| register_sort_key(name) }
      end

      # A per-instruction pool of scratch registers. Spilled sources are
      # loaded first, in source order, and a spilled destination takes a
      # register that no source is using.
      private class ScratchPool
        def initialize(@names : Array(String))
          @next = 0
        end

        def take!(span : Span?, context : String) : String
          if @next >= @names.size
            raise XenuError.new("E_EMIT",
              "not enough scratch registers for #{context} (have #{@names.size})", span)
          end
          name = @names[@next]
          @next += 1
          name
        end
      end

      private def render_instruction!(io : IO, allocation : RegAlloc::Allocation,
                                      instruction : MInstr) : Nil
        pool = ScratchPool.new(allocation.scratch_registers)
        op = instruction.op

        case op
        when MOp::Jmp
          io << "  j " << instruction.label << '\n'
        when MOp::Halt, MOp::Nop
          io << "  " << op.mnemonic << '\n'
        when MOp::Ret
          if value = instruction.srcs.first?
            source = source_operand!(io, allocation, value, pool, instruction)
            io << "  ret " << source << '\n'
          else
            io << "  ret\n"
          end
        when MOp::BrZ, MOp::BrNZ
          condition = source_operand!(io, allocation, instruction.srcs.first, pool, instruction)
          io << "  " << op.mnemonic << ' ' << condition << ", " << instruction.label << '\n'
        when MOp::StoreSlot
          source = source_operand!(io, allocation, instruction.srcs.first, pool, instruction)
          io << "  store " << source << ", " << instruction.slot.not_nil! << '\n'
        when MOp::LoadSlot
          dest, dest_slot = destination!(allocation, instruction, pool)
          io << "  load " << dest << ", " << instruction.slot.not_nil! << '\n'
          store_back!(io, dest, dest_slot)
        when MOp::Mov
          source = source_operand!(io, allocation, instruction.srcs.first, pool, instruction)
          dest, dest_slot = destination!(allocation, instruction, pool)
          io << "  mov " << dest << ", " << source << '\n'
          store_back!(io, dest, dest_slot)
        when MOp::MovImm
          dest, dest_slot = destination!(allocation, instruction, pool)
          io << "  li " << dest << ", " << instruction.imm.not_nil! << '\n'
          store_back!(io, dest, dest_slot)
        when MOp::Neg, MOp::Not
          source = source_operand!(io, allocation, instruction.srcs.first, pool, instruction)
          dest, dest_slot = destination!(allocation, instruction, pool)
          io << "  " << op.mnemonic << ' ' << dest << ", " << source << '\n'
          store_back!(io, dest, dest_slot)
        else
          # Binary arithmetic, boolean and comparison operations.
          left = source_operand!(io, allocation, instruction.srcs[0], pool, instruction)
          right = source_operand!(io, allocation, instruction.srcs[1], pool, instruction)
          dest, dest_slot = destination!(allocation, instruction, pool)
          io << "  " << op.mnemonic << ' ' << dest << ", " << left << ", " << right << '\n'
          store_back!(io, dest, dest_slot)
        end
      end

      private def source_operand!(io : IO, allocation : RegAlloc::Allocation,
                                  vreg : VReg, pool : ScratchPool,
                                  instruction : MInstr) : String
        location = resolve_location!(allocation, vreg, instruction)
        if location.register?
          location.register.not_nil!
        else
          scratch = pool.take!(instruction.span, "spilled source #{vreg.name}")
          io << "  load " << scratch << ", " << spill_slot!(location, instruction) << '\n'
          scratch
        end
      end

      private def destination!(allocation : RegAlloc::Allocation, instruction : MInstr,
                               pool : ScratchPool) : Tuple(String, Int32?)
        vreg = instruction.dst.not_nil!
        location = resolve_location!(allocation, vreg, instruction)
        if location.register?
          {location.register.not_nil!, nil}
        else
          scratch = pool.take!(instruction.span, "spilled destination #{vreg.name}")
          {scratch, spill_slot!(location, instruction)}
        end
      end

      private def store_back!(io : IO, register : String, slot : Int32?) : Nil
        if slot
          io << "  store " << register << ", " << slot << '\n'
        end
      end

      # ---------------------------------------------------------------------
      # Interpreter
      # ---------------------------------------------------------------------

      # The parsed form of one assembly instruction. Operands are kept as
      # text for registers and labels; immediates and slots are validated
      # during parsing.
      private class AsmInstruction
        getter op : String
        getter registers : Array(String)
        getter imm : BigInt?
        getter slot : Int32?
        getter target : String?
        getter line : Int32

        def initialize(@op : String, @registers : Array(String) = [] of String,
                       @imm : BigInt? = nil, @slot : Int32? = nil,
                       @target : String? = nil, @line : Int32 = 0)
        end
      end

      private class AsmProgram
        getter name : String
        getter frame : Int32
        getter result : String
        getter instructions : Array(AsmInstruction)
        getter labels : Hash(String, Int32)
        getter line_count : Int32

        def initialize(@name : String, @frame : Int32, @result : String,
                       @instructions : Array(AsmInstruction),
                       @labels : Hash(String, Int32), @line_count : Int32)
        end
      end

      # Parse and execute MiniRISC assembly, returning the displayed result.
      def run_assembly(text : String) : String
        program = Assembler.new(text).assemble
        Machine.new(program).run
      end

      private class Assembler
        getter name : String? = nil
        getter frame : Int32? = nil
        getter result : String? = nil
        getter declared : Set(String)? = nil
        getter instructions = [] of AsmInstruction
        getter labels = {} of String => Int32
        @body_started = false
        @registers_seen = false
        @scratch_seen = false
        @line_count = 0

        def initialize(@text : String)
        end

        def assemble : AsmProgram
          @text.each_line.with_index(1) do |raw, number|
            @line_count = number
            line = strip_comment(raw).strip
            next if line.empty?
            if line.starts_with?('.')
              directive(line, number)
            elsif line.ends_with?(':')
              define_label(line, number)
            else
              parse_instruction(line, number)
            end
          end

          function_name = @name || asm_error("missing .function directive")
          frame_size = @frame || asm_error("missing .frame directive")
          result_type = @result || asm_error("missing .result directive")

          @instructions.each do |instruction|
            if target = instruction.target
              unless @labels.has_key?(target)
                asm_error("branch to unknown label #{target.inspect}", instruction.line)
              end
            end
          end

          AsmProgram.new(function_name, frame_size, result_type, @instructions,
            @labels, @line_count)
        end

        private def strip_comment(line : String) : String
          if index = line.index('#')
            line[0, index]
          else
            line
          end
        end

        private def asm_error(message : String, line : Int32? = nil) : NoReturn
          location = line || @line_count
          prefix = location > 0 ? "line #{location}: " : ""
          raise XenuError.new("E_ASM", prefix + message)
        end

        private def tokens(line : String) : Array(String)
          line.gsub(',', ' ').split.reject(&.empty?)
        end

        private def directive(line : String, number : Int32) : Nil
          if @body_started
            asm_error("directive after code: #{line}", number)
          end
          parts = tokens(line)
          name = parts.first
          args = parts[1..]
          case name
          when ".function"
            unless args.size == 1
              asm_error("malformed .function directive", number)
            end
            if @name
              asm_error("duplicate .function directive", number)
            end
            @name = args[0]
          when ".frame"
            unless args.size == 1
              asm_error("malformed .frame directive", number)
            end
            if @frame
              asm_error("duplicate .frame directive", number)
            end
            value = args[0]
            unless value.matches?(/\A\d+\z/)
              asm_error("invalid frame size #{value.inspect}", number)
            end
            size = parse_int(value, number)
            if size > Int32::MAX
              asm_error("frame size #{value} is too large", number)
            end
            @frame = size.to_i32
          when ".result"
            unless args.size == 1
              asm_error("malformed .result directive", number)
            end
            if @result
              asm_error("duplicate .result directive", number)
            end
            value = args[0]
            unless value.in?(%w[Int Bool Unit])
              asm_error("invalid result type #{value.inspect}", number)
            end
            @result = value
          when ".registers"
            if @registers_seen
              asm_error("duplicate .registers directive", number)
            end
            @registers_seen = true
            args.each { |arg| check_register!(arg, number) }
            @declared ||= Set(String).new
            args.each { |arg| @declared.not_nil! << arg }
          when ".scratch"
            if @scratch_seen
              asm_error("duplicate .scratch directive", number)
            end
            @scratch_seen = true
            args.each { |arg| check_register!(arg, number) }
            @declared ||= Set(String).new
            args.each { |arg| @declared.not_nil! << arg }
          else
            asm_error("unknown directive #{name.inspect}", number)
          end
        end

        private def define_label(line : String, number : Int32) : Nil
          @body_started = true
          parts = tokens(line)
          unless parts.size == 1
            asm_error("malformed label #{line.inspect}", number)
          end
          label = parts[0]
          unless label.ends_with?(':')
            asm_error("malformed label #{line.inspect}", number)
          end
          name = label[0, label.size - 1]
          unless name.matches?(/\A[A-Za-z_.][A-Za-z0-9_.]*\z/)
            asm_error("invalid label name #{name.inspect}", number)
          end
          if @labels.has_key?(name)
            asm_error("duplicate label #{name.inspect}", number)
          end
          @labels[name] = @instructions.size
        end

        private def parse_instruction(line : String, number : Int32) : Nil
          @body_started = true
          parts = tokens(line)
          op = parts[0]
          args = parts[1..]

          case op
          when "mov"
            expect_arity(args, 2, op, number)
            registers = [register!(args[0], number), register!(args[1], number)]
            @instructions << AsmInstruction.new(op, registers, line: number)
          when "li"
            expect_arity(args, 2, op, number)
            registers = [register!(args[0], number)]
            immediate = immediate!(args[1], number)
            @instructions << AsmInstruction.new(op, registers, imm: immediate, line: number)
          when "add", "sub", "mul", "div", "mod", "and", "or",
               "seq", "sne", "slt", "sle", "sgt", "sge"
            expect_arity(args, 3, op, number)
            registers = args.map { |arg| register!(arg, number) }
            @instructions << AsmInstruction.new(op, registers, line: number)
          when "neg", "not"
            expect_arity(args, 2, op, number)
            registers = args.map { |arg| register!(arg, number) }
            @instructions << AsmInstruction.new(op, registers, line: number)
          when "load"
            expect_arity(args, 2, op, number)
            registers = [register!(args[0], number)]
            slot = slot!(args[1], number)
            @instructions << AsmInstruction.new(op, registers, slot: slot, line: number)
          when "store"
            expect_arity(args, 2, op, number)
            registers = [register!(args[0], number)]
            slot = slot!(args[1], number)
            @instructions << AsmInstruction.new(op, registers, slot: slot, line: number)
          when "j"
            expect_arity(args, 1, op, number)
            @instructions << AsmInstruction.new(op, target: label!(args[0], number),
              line: number)
          when "jz", "jnz"
            expect_arity(args, 2, op, number)
            registers = [register!(args[0], number)]
            @instructions << AsmInstruction.new(op, registers,
              target: label!(args[1], number), line: number)
          when "ret"
            if args.size > 1
              asm_error("ret takes at most one operand", number)
            end
            registers = args.map { |arg| register!(arg, number) }
            @instructions << AsmInstruction.new(op, registers, line: number)
          when "halt", "nop"
            expect_arity(args, 0, op, number)
            @instructions << AsmInstruction.new(op, line: number)
          else
            asm_error("unknown opcode #{op.inspect}", number)
          end
        end

        private def expect_arity(args : Array(String), count : Int32, op : String,
                                 number : Int32) : Nil
          unless args.size == count
            asm_error("#{op} expects #{count} operand#{count == 1 ? "" : "s"}, got #{args.size}",
              number)
          end
        end

        private def check_register!(token : String, number : Int32) : Nil
          unless token.matches?(/\Ar\d+\z/)
            asm_error("invalid register #{token.inspect}", number)
          end
        end

        private def register!(token : String, number : Int32) : String
          check_register!(token, number)
          token
        end

        private def immediate!(token : String, number : Int32) : BigInt
          unless token.matches?(/\A[+-]?\d+\z/)
            asm_error("invalid immediate #{token.inspect}", number)
          end
          BigInt.new(token)
        end

        private def slot!(token : String, number : Int32) : Int32
          unless token.matches?(/\A\d+\z/)
            asm_error("invalid frame slot #{token.inspect}", number)
          end
          frame_size = @frame
          unless frame_size
            asm_error("frame slot used before .frame directive", number)
          end
          value = parse_int(token, number)
          unless value < frame_size
            asm_error("frame slot #{token} is outside the frame (#{frame_size} slots)", number)
          end
          value.to_i32
        end

        private def label!(token : String, number : Int32) : String
          unless token.matches?(/\A[A-Za-z_.][A-Za-z0-9_.]*\z/)
            asm_error("invalid label #{token.inspect}", number)
          end
          token
        end

        private def parse_int(text : String, number : Int32) : BigInt
          BigInt.new(text)
        rescue
          asm_error("invalid integer #{text.inspect}", number)
        end
      end

      private class Machine
        def initialize(@program : AsmProgram)
        end

        def run : String
          registers = Hash(String, BigInt).new { BigInt.new(0) }
          memory = Array(BigInt).new(@program.frame) { BigInt.new(0) }
          instructions = @program.instructions
          labels = @program.labels

          pc = 0
          returned : BigInt? = nil
          terminated = false

          while pc < instructions.size
            instruction = instructions[pc]
            pc += 1

            case instruction.op
            when "mov"
              registers[instruction.registers[0]] = registers[instruction.registers[1]]
            when "li"
              registers[instruction.registers[0]] = instruction.imm.not_nil!
            when "add"
              registers[instruction.registers[0]] =
                registers[instruction.registers[1]] + registers[instruction.registers[2]]
            when "sub"
              registers[instruction.registers[0]] =
                registers[instruction.registers[1]] - registers[instruction.registers[2]]
            when "mul"
              registers[instruction.registers[0]] =
                registers[instruction.registers[1]] * registers[instruction.registers[2]]
            when "div"
              left = registers[instruction.registers[1]]
              right = registers[instruction.registers[2]]
              trap_zero!(right, instruction.line)
              registers[instruction.registers[0]] = left.tdiv(right)
            when "mod"
              left = registers[instruction.registers[1]]
              right = registers[instruction.registers[2]]
              trap_zero!(right, instruction.line)
              registers[instruction.registers[0]] = left.remainder(right)
            when "neg"
              registers[instruction.registers[0]] = -registers[instruction.registers[1]]
            when "not"
              registers[instruction.registers[0]] =
                boolean(registers[instruction.registers[1]] == 0)
            when "and"
              left = registers[instruction.registers[1]]
              right = registers[instruction.registers[2]]
              registers[instruction.registers[0]] = boolean(left != 0 && right != 0)
            when "or"
              left = registers[instruction.registers[1]]
              right = registers[instruction.registers[2]]
              registers[instruction.registers[0]] = boolean(left != 0 || right != 0)
            when "seq"
              registers[instruction.registers[0]] = boolean(
                registers[instruction.registers[1]] == registers[instruction.registers[2]])
            when "sne"
              registers[instruction.registers[0]] = boolean(
                registers[instruction.registers[1]] != registers[instruction.registers[2]])
            when "slt"
              registers[instruction.registers[0]] = boolean(
                registers[instruction.registers[1]] < registers[instruction.registers[2]])
            when "sle"
              registers[instruction.registers[0]] = boolean(
                registers[instruction.registers[1]] <= registers[instruction.registers[2]])
            when "sgt"
              registers[instruction.registers[0]] = boolean(
                registers[instruction.registers[1]] > registers[instruction.registers[2]])
            when "sge"
              registers[instruction.registers[0]] = boolean(
                registers[instruction.registers[1]] >= registers[instruction.registers[2]])
            when "load"
              registers[instruction.registers[0]] = memory[instruction.slot.not_nil!]
            when "store"
              memory[instruction.slot.not_nil!] = registers[instruction.registers[0]]
            when "j"
              pc = labels[instruction.target.not_nil!]
            when "jz"
              if registers[instruction.registers[0]] == 0
                pc = labels[instruction.target.not_nil!]
              end
            when "jnz"
              unless registers[instruction.registers[0]] == 0
                pc = labels[instruction.target.not_nil!]
              end
            when "ret"
              returned = if instruction.registers.empty?
                           nil
                         else
                           registers[instruction.registers[0]]
                         end
              terminated = true
              break
            when "halt"
              terminated = true
              break
            when "nop"
              # Nothing to do.
            else
              # The assembler rejects unknown opcodes; this is unreachable.
              raise XenuError.new("E_ASM", "unknown opcode #{instruction.op.inspect}")
            end
          end

          unless terminated
            raise XenuError.new("E_ASM", "execution fell off the end of the program")
          end

          display(returned)
        end

        private def boolean(value : Bool) : BigInt
          value ? BigInt.new(1) : BigInt.new(0)
        end

        private def trap_zero!(divisor : BigInt, line : Int32) : Nil
          if divisor == 0
            raise XenuError.new("E_DIV_ZERO", "line #{line}: division by zero")
          end
        end

        private def display(value : BigInt?) : String
          case @program.result
          when "Int"
            (value || BigInt.new(0)).to_s
          when "Bool"
            (value || BigInt.new(0)) != 0 ? "true" : "false"
          else
            "Unit"
          end
        end
      end

      # The backend used by `xenusynth lower`. Stages are ordered so a caller
      # can stop after any of them and inspect a deterministic artifact.
      class Backend < SDK::Backend
        def name : String
          "MiniRISC"
        end

        def targets : Array(String)
          ["minirisc", "mini-risc"]
        end

        def stages : Array(String)
          ["cfg", "isel", "schedule", "regalloc", "emit"]
        end

        def compile(spec : Spec, checked : Runtime::Checked,
                    options : Hash(String, String), ctx : Context) : String
          function = ISel.select(checked, options)
          IR.validate(function)
          ctx.emit("isel", "minirisc.isel", IR.dump(function))
          cfg = CtrlFlow.build(function)
          cfg.validate!
          scheduled = ISched.schedule(function, cfg, options)
          ctx.emit("schedule", "minirisc.schedule", IR.dump(scheduled))
          allocated = RegAlloc.allocate(scheduled, CtrlFlow.build(scheduled), options)
          ctx.emit("regalloc", "minirisc.regalloc", allocated.to_text)
          assembly = MiniRISC.emit(scheduled, allocated)
          ctx.emit("emit", "minirisc.asm", assembly)
          assembly
        end

        def stage(spec : Spec, checked : Runtime::Checked, stage : String,
                  options : Hash(String, String), ctx : Context) : String?
          function = ISel.select(checked, options)
          case stage
          when "cfg"
            cfg = CtrlFlow.build(function)
            cfg.validate!
            text = cfg.to_text
            ctx.emit("cfg", "minirisc.cfg", text)
            ctx.emit("cfg-dot", "minirisc.cfg.dot", cfg.to_dot, "text/vnd.graphviz")
            text
          when "isel", "select"
            text = IR.dump(function)
            ctx.emit("isel", "minirisc.isel", text)
            text
          when "schedule", "isched"
            cfg = CtrlFlow.build(function)
            cfg.validate!
            scheduled = ISched.schedule(function, cfg, options)
            text = IR.dump(scheduled)
            ctx.emit("schedule", "minirisc.schedule", text)
            text
          when "regalloc", "allocate"
            cfg = CtrlFlow.build(function)
            cfg.validate!
            scheduled = ISched.schedule(function, cfg, options)
            allocated = RegAlloc.allocate(scheduled, CtrlFlow.build(scheduled), options)
            text = allocated.to_text
            ctx.emit("regalloc", "minirisc.regalloc", text)
            text
          when "emit"
            compile(spec, checked, options, ctx)
          else
            nil
          end
        end

        def execute(artifact : String) : String?
          MiniRISC.run_assembly(artifact)
        end
      end
    end
  end
end
