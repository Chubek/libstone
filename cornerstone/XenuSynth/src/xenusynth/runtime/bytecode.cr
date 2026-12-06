module XenuSynth
  module Runtime
    # Deterministic textual bytecode. The format has no pointers, host
    # addresses, or timestamps, so two runs on the same checked tree can be
    # compared byte for byte.
    class BytecodeCompiler
      UNARY = {
        "Positive"   => "POS",
        "Negative"   => "NEG",
        "LogicalNot" => "NOT",
      }

      BINARY = {
        "Add"           => "ADD",
        "Subtract"      => "SUB",
        "Multiply"      => "MUL",
        "IntegerDivide" => "IDIV",
        "Modulo"        => "MOD",
      }

      COMPARE = {
        "Equal"        => "EQ",
        "NotEqual"     => "NE",
        "LessThan"     => "LT",
        "LessEqual"    => "LE",
        "GreaterThan"  => "GT",
        "GreaterEqual" => "GE",
      }

      def initialize(@checked : Checked, @path : String = "<source>")
        @code = [] of String
        @spans = [] of {Int32, Span?}
        @label_count = 0
        @instruction_count = 0
      end

      def compile : String
        lower_program
        String.build do |io|
          io << "tillyz-stack 1\n"
          io << "slots " << @checked.slots.size << '\n'
          @checked.features.keys.sort.each do |name|
            io << "feature " << name << ' '
            io << (@checked.features[name] ? "on" : "off") << '\n'
          end
          io << "code\n"
          @code.each { |line| io << line << '\n' }
          io << "spans\n"
          @spans.each do |index, span|
            next unless span
            io << index << ' ' << span << '\n'
          end
        end
      end

      private def lower_program : Nil
        @checked.program.nodes("items").each do |item|
          case item.kind
          when "DefinitionItem"
            lower_definition(item.node("defn"))
          when "DirectiveItem"
            # Features have already been collected by the checker.
          when "StatementItem"
            statement = item.node("stmt")
            if statement.kind == "ExpressionStatement"
              lower_expr(statement.node("expr"))
              emit("SET_RESULT", statement)
            else
              lower_statement(statement)
            end
          else
            raise error("E_UNSUPPORTED", "unsupported program item #{item.kind}", item)
          end
        end
        emit("HALT", @checked.program)
      end

      private def lower_definition(node : AstNode) : Nil
        unless node.kind == "VariableDefinition"
          raise error("E_UNSUPPORTED", "unsupported definition #{node.kind}", node)
        end
        bindings = node.nodes("bindings")
        initializers = node.nodes("initializers")
        unless bindings.size == 1 && initializers.size <= 1
          raise error("E_UNSUPPORTED", "the active profile defines one variable", node)
        end
        if initializer = initializers.first?
          lower_expr(initializer)
          emit("STORE #{slot_for(bindings.first)}", node)
        end
      end

      private def lower_statement(node : AstNode) : Nil
        case node.kind
        when "EmptyStatement"
          nil
        when "ExpressionStatement"
          lower_expr(node.node("expr"))
          emit("POP", node)
        when "BlockStatement"
          node.nodes("stmts").each { |statement| lower_statement(statement) }
        when "DefinitionStatement"
          lower_definition(node.node("def"))
        when "AssignmentStatement"
          lhs = node.nodes("lhs")
          rhs = node.nodes("rhs")
          lower_expr(rhs.first)
          emit("STORE #{slot_for(lhs.first)}", node)
        when "ConditionalStatement"
          otherwise = new_label
          done = new_label
          lower_expr(node.node("cond"))
          emit("JUMP_IF_FALSE #{otherwise}", node)
          lower_statement(node.node("true_arm"))
          emit("JUMP #{done}", node)
          label(otherwise)
          if false_arm = node.optional("false_arm")
            lower_statement(false_arm.as(AstNode))
          end
          label(done)
        when "LoopStatement"
          condition = node.optional("start_cond")
          unless condition
            raise error("E_UNSUPPORTED", "active profile needs a start condition", node)
          end
          head = new_label
          done = new_label
          label(head)
          lower_expr(condition.as(AstNode))
          emit("JUMP_IF_FALSE #{done}", node)
          lower_statement(node.node("blk"))
          emit("JUMP #{head}", node)
          label(done)
        else
          raise error("E_UNSUPPORTED", "unsupported statement #{node.kind}", node)
        end
      end

      private def lower_expr(node : AstNode) : Nil
        case node.kind
        when "LiteralExpression"
          literal = node.node("value")
          case literal.kind
          when "IntegerLiteral"
            value = BigInt.new(literal.string("value")).to_s
            emit("PUSH_INT #{value}", node)
          when "BooleanLiteral"
            emit("PUSH_BOOL #{literal.bool("value")}", node)
          else
            raise error("E_UNSUPPORTED", "unsupported literal #{literal.kind}", literal)
          end
        when "VariableExpression"
          emit("LOAD #{slot_for(node.node("var"))}", node)
        when "UnaryExpression"
          lower_expr(node.node("operand"))
          op = UNARY[node.symbol("op")]?
          raise error("E_UNSUPPORTED", "unsupported unary operator", node) unless op
          emit(op, node)
        when "BinaryExpression"
          lower_expr(node.node("lhs"))
          lower_expr(node.node("rhs"))
          op = BINARY[node.symbol("op")]?
          raise error("E_UNSUPPORTED", "unsupported binary operator", node) unless op
          emit(op, node)
        when "ComparisonExpression"
          lower_expr(node.node("lhs"))
          lower_expr(node.nodes("rhs").first)
          symbol = node.list("ops").first.as?(XSymbol)
          raise error("E_UNSUPPORTED", "comparison operator is not a symbol", node) unless symbol
          op = COMPARE[symbol.name]?
          raise error("E_UNSUPPORTED", "unsupported comparison #{symbol.name}", node) unless op
          emit(op, node)
        when "LogicalExpression"
          short = new_label
          done = new_label
          lower_expr(node.node("lhs"))
          case node.symbol("op")
          when "And"
            emit("JUMP_IF_FALSE #{short}", node)
            lower_expr(node.node("rhs"))
            emit("JUMP #{done}", node)
            label(short)
            emit("PUSH_BOOL false", node)
          when "Or"
            emit("JUMP_IF_TRUE #{short}", node)
            lower_expr(node.node("rhs"))
            emit("JUMP #{done}", node)
            label(short)
            emit("PUSH_BOOL true", node)
          else
            raise error("E_UNSUPPORTED", "unsupported logical operator", node)
          end
          label(done)
        else
          raise error("E_UNSUPPORTED", "unsupported expression #{node.kind}", node)
        end
      end

      private def slot_for(node : AstNode) : Int32
        info = @checked.resolution[node.id]?
        unless info
          raise error("E_INTERNAL", "no resolved slot for #{node.kind}", node)
        end
        info.slot
      end

      private def new_label : String
        label = "L#{@label_count}"
        @label_count += 1
        label
      end

      private def label(name : String) : Nil
        @code << "#{name}:"
      end

      private def emit(instruction : String, node : AstNode? = nil) : Nil
        @code << "  #{instruction}"
        @spans << {@instruction_count, node.try(&.location)}
        @instruction_count += 1
      end

      private def error(code : String, message : String, node : AstNode) : XenuError
        XenuError.new(code, message, node.location)
      end
    end

    record Instruction, op : String, arg : String?

    # Parser and verifier for the textual bytecode. The verifier computes
    # operand-stack heights and rejects inconsistent joins before execution.
    class BytecodeProgram
      getter instructions : Array(Instruction)
      getter labels : Hash(String, Int32)
      getter slot_count : Int32
      getter features : Hash(String, Bool)
      getter spans : Hash(Int32, Span)

      def initialize(@instructions, @labels, @slot_count, @features, @spans)
      end

      def self.parse(text : String, path : String = "<bytecode>") : BytecodeProgram
        lines = text.lines
        unless lines.first? == "tillyz-stack 1"
          raise XenuError.new("E_BYTECODE", "missing tillyz-stack 1 header",
            Span.point(path, 1, 1))
        end
        index = 1
        slot_count = 0
        features = {} of String => Bool
        instructions = [] of Instruction
        labels = {} of String => Int32
        spans = {} of Int32 => Span
        in_code = false
        in_spans = false

        while index < lines.size
          line = lines[index].strip
          line_number = index + 1
          index += 1
          next if line.empty?
          if !in_code
            case line
            when /\Aslots\s+(\d+)\z/
              count = $1.to_i?
              unless count
                raise XenuError.new("E_BYTECODE",
                  "slot count is too large: #{$1}",
                  Span.point(path, line_number, 1))
              end
              slot_count = count
            when /\Afeature\s+(\S+)\s+(on|off)\z/
              features[$1] = $2 == "on"
            when "code"
              in_code = true
            else
              raise XenuError.new("E_BYTECODE", "unexpected header line #{line.inspect}",
                Span.point(path, line_number, 1))
            end
            next
          end

          if line == "spans"
            in_spans = true
            next
          end

          if in_spans
            match = line.match(/\A(\d+)\s+(.+)\z/)
            unless match
              raise XenuError.new("E_BYTECODE", "bad span entry #{line.inspect}",
                Span.point(path, line_number, 1))
            end
            pc = match[1].to_i?
            unless pc && 0 <= pc < instructions.size
              raise XenuError.new("E_BYTECODE",
                "span entry refers to missing instruction #{match[1]}",
                Span.point(path, line_number, 1))
            end
            spans[pc] = parse_span(match[2].strip)
            next
          end

          if line.ends_with?(':')
            name = line[0...-1].strip
            if name.empty? || name.matches?(/\s/)
              raise XenuError.new("E_VERIFY", "invalid label #{line.inspect}",
                Span.point(path, line_number, 1))
            end
            if labels.has_key?(name)
              raise XenuError.new("E_VERIFY", "duplicate label #{name}",
                Span.point(path, line_number, 1))
            end
            labels[name] = instructions.size
          else
            parts = line.split(/\s+/, 2)
            argument = parts[1]?.try(&.strip)
            argument = nil if argument && argument.empty?
            instructions << Instruction.new(parts[0], argument)
          end
        end

        program = new(instructions, labels, slot_count, features, spans)
        program.verify(path)
        program
      end

      def verify(path : String = "<bytecode>") : Nil
        validate_instructions(path)

        heights = {} of Int32 => Int32
        work = [0]
        heights[0] = 0

        while pc = work.pop?
          height = heights[pc]
          instruction = @instructions[pc]?
          unless instruction
            raise XenuError.new("E_VERIFY", "fallthrough past end of code")
          end
          delta = effect(instruction)
          after = height + delta
          if after < 0
            raise XenuError.new("E_VERIFY", "operand stack underflow at #{pc}")
          end
          if instruction.op == "HALT" && after != 0
            raise XenuError.new("E_VERIFY", "HALT with a nonempty operand stack")
          end
          if jump = target(instruction)
            destination = @labels[jump]
            if existing = heights[destination]?
              if existing != after
                raise XenuError.new("E_VERIFY",
                  "stack height mismatch at label #{jump}: #{existing} vs #{after}")
              end
            else
              heights[destination] = after
              work << destination
            end
          end
          unless instruction.op.in?({"HALT", "JUMP", "JUMP_IF_FALSE", "JUMP_IF_TRUE"})
            next_pc = pc + 1
            if next_pc >= @instructions.size
              raise XenuError.new("E_VERIFY", "fallthrough past end of code")
            end
            if existing = heights[next_pc]?
              if existing != after
                raise XenuError.new("E_VERIFY",
                  "stack height mismatch at #{next_pc}: #{existing} vs #{after}")
              end
            else
              heights[next_pc] = after
              work << next_pc
            end
          end
        end
        nil
      end

      # Validate every instruction, including unreachable ones. A verifier
      # that only walked reachable code would accept a dead branch to an
      # unknown label or a dead LOAD of a negative slot.
      private def validate_instructions(path : String) : Nil
        @instructions.each_with_index do |instruction, pc|
          op = instruction.op
          argument = instruction.arg
          effect(instruction) # rejects unknown opcodes
          case op
          when "PUSH_INT"
            unless argument && argument.matches?(/\A-?\d+\z/)
              raise verify_error("PUSH_INT needs a decimal integer, got " \
                                 "#{argument.inspect}", pc, path)
            end
          when "PUSH_BOOL"
            unless argument.in?({"true", "false"})
              raise verify_error("PUSH_BOOL needs true or false, got " \
                                 "#{argument.inspect}", pc, path)
            end
          when "LOAD", "STORE"
            parse_slot(argument, pc, path)
          when "JUMP", "JUMP_IF_FALSE", "JUMP_IF_TRUE"
            unless argument
              raise verify_error("branch without a label", pc, path)
            end
            destination = @labels[argument]?
            unless destination
              raise verify_error("unknown label #{argument.inspect}", pc, path)
            end
            if destination >= @instructions.size
              raise verify_error("branch target #{argument.inspect} is past the " \
                                 "end of code", pc, path)
            end
          else
            unless argument.nil?
              raise verify_error("#{op} takes no argument, got #{argument.inspect}",
                pc, path)
            end
          end
        end
      end

      private def parse_slot(argument : String?, pc : Int32, path : String) : Int32
        match = argument.try(&.match(/\A(-?\d+)\z/))
        unless match
          raise verify_error("invalid slot index #{argument.inspect}", pc, path)
        end
        slot = match[1].to_i?
        unless slot && 0 <= slot < @slot_count
          raise verify_error("invalid slot index #{argument.inspect}", pc, path)
        end
        slot
      end

      private def verify_error(message : String, pc : Int32, path : String) : XenuError
        span = @spans[pc]?
        span ||= Span.point(path, pc + 1, 1)
        XenuError.new("E_VERIFY", "#{message} at instruction #{pc}", span)
      end

      def run : Value
        stack = [] of Value
        slots = Array(Value?).new(@slot_count, nil)
        result = VUnit.new.as(Value)
        pc = 0

        while instruction = @instructions[pc]?
          case instruction.op
          when "PUSH_INT"
            stack << VInt.new(BigInt.new(instruction.arg || "0"))
          when "PUSH_BOOL"
            stack << VBool.new(instruction.arg == "true")
          when "LOAD"
            slot = (instruction.arg || "-1").to_i
            value = slots[slot]?
            unless value
              raise trap("E_UNINITIALIZED", "uninitialized slot #{slot}", pc)
            end
            stack << value
          when "STORE"
            slot = (instruction.arg || "-1").to_i
            slots[slot] = pop(stack, pc)
          when "POS"
            stack << VInt.new(int(pop(stack, pc), pc))
          when "NEG"
            stack << VInt.new(-int(pop(stack, pc), pc))
          when "NOT"
            stack << VBool.new(!bool(pop(stack, pc), pc))
          when "ADD", "SUB", "MUL", "IDIV", "MOD"
            right = int(pop(stack, pc), pc)
            left = int(pop(stack, pc), pc)
            case instruction.op
            when "ADD" then stack << VInt.new(left + right)
            when "SUB" then stack << VInt.new(left - right)
            when "MUL" then stack << VInt.new(left * right)
            when "IDIV"
              raise trap("E_DIV_ZERO", "integer division by zero", pc) if right == 0
              stack << VInt.new(trunc_div(left, right))
            when "MOD"
              raise trap("E_DIV_ZERO", "integer division by zero", pc) if right == 0
              stack << VInt.new(left - trunc_div(left, right) * right)
            end
          when "EQ", "NE", "LT", "LE", "GT", "GE"
            right = pop(stack, pc)
            left = pop(stack, pc)
            stack << compare(instruction.op, left, right, pc)
          when "JUMP_IF_FALSE"
            if bool(pop(stack, pc), pc)
              pc += 1
            else
              pc = label(instruction.arg, pc)
            end
            next
          when "JUMP_IF_TRUE"
            if bool(pop(stack, pc), pc)
              pc = label(instruction.arg, pc)
            else
              pc += 1
            end
            next
          when "JUMP"
            pc = label(instruction.arg, pc)
            next
          when "POP"
            pop(stack, pc)
          when "SET_RESULT"
            result = pop(stack, pc)
          when "HALT"
            return result
          else
            raise XenuError.new("E_BYTECODE", "unknown instruction #{instruction.op}")
          end
          pc += 1
        end

        raise XenuError.new("E_BYTECODE", "bytecode ended without HALT")
      end

      private def effect(instruction : Instruction) : Int32
        case instruction.op
        when "PUSH_INT", "PUSH_BOOL", "LOAD" then 1
        when "POS", "NEG", "NOT"             then 0
        when "ADD", "SUB", "MUL", "IDIV", "MOD",
             "EQ", "NE", "LT", "LE", "GT", "GE"
          -1
        when "STORE", "POP", "SET_RESULT", "JUMP_IF_FALSE", "JUMP_IF_TRUE"
          -1
        when "JUMP" then 0
        when "HALT" then 0
        else
          raise XenuError.new("E_VERIFY", "unknown instruction #{instruction.op}")
        end
      end

      private def target(instruction : Instruction) : String?
        case instruction.op
        when "JUMP", "JUMP_IF_FALSE", "JUMP_IF_TRUE" then instruction.arg
        else                                              nil
        end
      end

      private def label(name : String?, pc : Int32) : Int32
        unless name && (destination = @labels[name]?)
          raise XenuError.new("E_BYTECODE", "unknown label #{name.inspect}")
        end
        destination
      end

      private def pop(stack : Array(Value), pc : Int32) : Value
        stack.pop? || raise trap("E_VERIFY", "operand stack underflow", pc)
      end

      private def int(value : Value, pc : Int32) : BigInt
        value.as?(VInt).try(&.value) || raise trap("E_TYPE", "expected Int", pc)
      end

      private def bool(value : Value, pc : Int32) : Bool
        if boolean = value.as?(VBool)
          boolean.value
        else
          raise trap("E_TYPE", "expected Bool", pc)
        end
      end

      private def compare(op : String, left : Value, right : Value, pc : Int32) : Value
        case op
        when "EQ"
          VBool.new(equal_values(left, right))
        when "NE"
          VBool.new(!equal_values(left, right))
        when "LT"
          VBool.new(int(left, pc) < int(right, pc))
        when "LE"
          VBool.new(int(left, pc) <= int(right, pc))
        when "GT"
          VBool.new(int(left, pc) > int(right, pc))
        when "GE"
          VBool.new(int(left, pc) >= int(right, pc))
        else
          raise trap("E_BYTECODE", "unsupported comparison #{op}", pc)
        end
      end

      private def equal_values(left : Value, right : Value) : Bool
        case left
        when VInt  then right.is_a?(VInt) && left.value == right.value
        when VBool then right.is_a?(VBool) && left.value == right.value
        when VUnit then right.is_a?(VUnit)
        else            false
        end
      end

      private def trunc_div(left : BigInt, right : BigInt) : BigInt
        quotient = left.abs // right.abs
        quotient = -quotient if (left < 0) != (right < 0)
        quotient
      end

      private def trap(code : String, message : String, pc : Int32) : XenuError
        XenuError.new(code, message, @spans[pc]?)
      end

      private def self.parse_span(text : String) : Span
        if match = text.match(/\A(.+):(\d+):(\d+)-(\d+):(\d+)\z/)
          return Span.new(match[1], match[2].to_i, match[3].to_i,
            match[4].to_i, match[5].to_i)
        end
        if match = text.match(/\A(.+):(\d+):(\d+)\z/)
          return Span.new(match[1], match[2].to_i, match[3].to_i,
            match[2].to_i, match[3].to_i)
        end
        raise XenuError.new("E_BYTECODE", "bad span #{text.inspect}")
      end
    end
  end
end
