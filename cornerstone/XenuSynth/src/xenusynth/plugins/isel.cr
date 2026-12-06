require "big"

module XenuSynth
  module Plugins
    # Instruction selection for the MiniRISC target. The selector consumes a
    # checked abstract syntax tree and produces machine IR with virtual
    # registers and basic blocks.
    #
    # Layout is important: every block is appended in program order and every
    # block that has more than one successor starts with an explicit branch.
    # Conditional branches fall through to the block that is appended next,
    # so the selector never relies on accidental fallthrough across blocks.
    module ISel
      extend self

      def select(checked : Runtime::Checked,
                 options : Hash(String, String) = {} of String => String) : MFunction
        function = MFunction.new("main",
          frame_size: checked.slot_count,
          result_type: result_type_of(checked))
        Selector.new(checked, function).run
        IR.validate(function)
        function
      end

      # The active profile only produces Int and Bool expression results. A
      # program with no top-level expression statement has Unit result.
      private def result_type_of(checked : Runtime::Checked) : RegClass?
        result = nil.as(RegClass?)
        checked.program.nodes("items").each do |item|
          next unless item.kind == "StatementItem"
          statement = item.node("stmt")
          next unless statement.kind == "ExpressionStatement"
          expression = statement.node("expr")
          type = checked.types[expression.id]?
          unless type
            raise XenuError.new("E_ISEL",
              "no inferred type for #{expression.kind}", expression.location)
          end
          result = case type
                   when Runtime::XType::Int  then RegClass::Int
                   when Runtime::XType::Bool then RegClass::Bool
                   when Runtime::XType::Unit then nil
                   end
        end
        result
      end

      # One selection pass over a checked tree. Kept as a class so that all
      # mutable state (current block, result vreg) is scoped to one function.
      class Selector
        @current : MBlock
        @result_value : VReg?
        @result_span : Span?

        def initialize(@checked : Runtime::Checked, @function : MFunction)
          @current = @function.new_block
          @result_value = nil
          @result_span = nil
        end

        def run : Nil
          @checked.program.nodes("items").each do |item|
            case item.kind
            when "DefinitionItem"
              lower_definition(item.node("defn"))
            when "StatementItem"
              statement = item.node("stmt")
              if statement.kind == "ExpressionStatement"
                # Only a top-level expression statement replaces the result.
                @result_value = lower_expr(statement.node("expr"))
                @result_span = statement.location
              else
                lower_statement(statement)
              end
            when "DirectiveItem"
              # Feature directives are metadata and emit no code.
            else
              fail(item, "unsupported program item #{item.kind}")
            end
          end

          if value = @result_value
            emit(MInstr.ret(value, @result_span))
          else
            emit(MInstr.ret)
          end
        end

        private def lower_definition(node : Runtime::AstNode) : Nil
          unless node.kind == "VariableDefinition"
            fail(node, "unsupported definition #{node.kind}")
          end
          bindings = node.nodes("bindings")
          initializers = node.nodes("initializers")
          unless bindings.size == 1 && initializers.size <= 1
            fail(node, "the active profile defines one variable per declaration with at most one initializer")
          end
          if initializer = initializers.first?
            value = lower_expr(initializer)
            emit(MInstr.store_slot(slot_for(bindings.first), value, node.location))
          end
        end

        private def lower_statement(node : Runtime::AstNode) : Nil
          case node.kind
          when "EmptyStatement"
            nil
          when "ExpressionStatement"
            # Nested expression statements evaluate for effects and discard
            # their value; they do not replace the program result.
            lower_expr(node.node("expr"))
          when "BlockStatement"
            node.nodes("stmts").each { |statement| lower_statement(statement) }
          when "DefinitionStatement"
            lower_definition(node.node("def"))
          when "AssignmentStatement"
            lhs = node.nodes("lhs")
            rhs = node.nodes("rhs")
            unless lhs.size == 1 && rhs.size == 1
              fail(node, "the active profile assigns one target from one expression")
            end
            target = lhs.first
            unless target.kind == "NamedVariable"
              fail(target, "only named variables are assignable in the active profile")
            end
            value = lower_expr(rhs.first)
            emit(MInstr.store_slot(slot_for(target), value, node.location))
          when "ConditionalStatement"
            lower_conditional(node)
          when "LoopStatement"
            lower_loop(node)
          else
            fail(node, "unsupported statement #{node.kind}")
          end
        end

        private def lower_conditional(node : Runtime::AstNode) : Nil
          condition = lower_expr(node.node("cond"))

          if false_arm = node.optional("false_arm")
            else_label = fresh_label
            done_label = fresh_label
            emit(MInstr.branch(MOp::BrZ, condition, else_label, node.location))

            # Fallthrough target: the true arm, appended immediately.
            append_block(fresh_label)
            lower_statement(node.node("true_arm"))
            emit(MInstr.jump(done_label, node.location))

            append_block(else_label)
            lower_statement(false_arm.as(Runtime::AstNode))
            emit(MInstr.jump(done_label, node.location))

            append_block(done_label)
          else
            done_label = fresh_label
            emit(MInstr.branch(MOp::BrZ, condition, done_label, node.location))

            # Fallthrough target: the true arm, appended immediately.
            append_block(fresh_label)
            lower_statement(node.node("true_arm"))
            emit(MInstr.jump(done_label, node.location))

            append_block(done_label)
          end
        end

        private def lower_loop(node : Runtime::AstNode) : Nil
          start_cond = node.optional("start_cond")
          term_cond = node.list("term_cond")
          loopback = node.optional("loopback_stmt")
          unless start_cond && term_cond.empty? && loopback.nil?
            fail(node, "the active profile only runs while loops with a start condition")
          end

          head_label = fresh_label
          done_label = fresh_label
          emit(MInstr.jump(head_label, node.location))

          append_block(head_label)
          condition = lower_expr(start_cond.as(Runtime::AstNode))
          emit(MInstr.branch(MOp::BrZ, condition, done_label, node.location))

          # Fallthrough target: the body, appended immediately after the test.
          append_block(fresh_label)
          lower_statement(node.node("blk"))
          emit(MInstr.jump(head_label, node.location))

          append_block(done_label)
        end

        private def lower_expr(node : Runtime::AstNode) : VReg
          case node.kind
          when "LiteralExpression"
            lower_literal(node)
          when "VariableExpression"
            variable = node.node("var")
            unless variable.kind == "NamedVariable"
              fail(variable, "unsupported variable #{variable.kind}")
            end
            destination = new_temp(expr_class(node))
            emit(MInstr.load_slot(destination, slot_for(variable), node.location))
            destination
          when "UnaryExpression"
            lower_unary(node)
          when "BinaryExpression"
            lower_binary(node)
          when "ComparisonExpression"
            lower_comparison(node)
          when "LogicalExpression"
            lower_logical(node)
          else
            fail(node, "unsupported expression #{node.kind}")
          end
        end

        private def lower_literal(node : Runtime::AstNode) : VReg
          literal = node.node("value")
          case literal.kind
          when "IntegerLiteral"
            destination = new_temp(RegClass::Int)
            value = BigInt.new(literal.string("value"))
            emit(MInstr.imm(MOp::MovImm, destination, value, node.location))
            destination
          when "BooleanLiteral"
            destination = new_temp(RegClass::Bool)
            value = BigInt.new(literal.bool("value") ? 1 : 0)
            emit(MInstr.imm(MOp::MovImm, destination, value, node.location))
            destination
          else
            fail(literal, "unsupported literal #{literal.kind}")
          end
        end

        private def lower_unary(node : Runtime::AstNode) : VReg
          operand = lower_expr(node.node("operand"))
          destination = new_temp(expr_class(node))
          case node.symbol("op")
          when "Positive"
            emit(MInstr.reg(MOp::Mov, destination, [operand], node.location))
          when "Negative"
            emit(MInstr.reg(MOp::Neg, destination, [operand], node.location))
          when "LogicalNot"
            emit(MInstr.reg(MOp::Not, destination, [operand], node.location))
          else
            fail(node, "unsupported unary operator #{node.symbol("op")}")
          end
          destination
        end

        private def lower_binary(node : Runtime::AstNode) : VReg
          left = lower_expr(node.node("lhs"))
          right = lower_expr(node.node("rhs"))
          destination = new_temp(RegClass::Int)
          op = case node.symbol("op")
               when "Add"           then MOp::Add
               when "Subtract"      then MOp::Sub
               when "Multiply"      then MOp::Mul
               when "IntegerDivide" then MOp::Div
               when "Modulo"        then MOp::Mod
               else
                 fail(node, "unsupported binary operator #{node.symbol("op")}")
               end
          emit(MInstr.reg(op, destination, [left, right], node.location))
          destination
        end

        private def lower_comparison(node : Runtime::AstNode) : VReg
          ops = node.list("ops")
          rhs = node.nodes("rhs")
          unless ops.size == 1 && rhs.size == 1
            fail(node, "comparison chains are not in the active profile")
          end
          symbol = ops.first.as?(Runtime::XSymbol)
          unless symbol
            fail(node, "comparison operator is not a symbol")
          end
          left = lower_expr(node.node("lhs"))
          right = lower_expr(rhs.first)
          destination = new_temp(RegClass::Bool)
          op = case symbol.not_nil!.name
               when "Equal"        then MOp::CmpEq
               when "NotEqual"     then MOp::CmpNe
               when "LessThan"     then MOp::CmpLt
               when "LessEqual"    then MOp::CmpLe
               when "GreaterThan"  then MOp::CmpGt
               when "GreaterEqual" then MOp::CmpGe
               else
                 fail(node, "unsupported comparison #{symbol.not_nil!.name}")
               end
          emit(MInstr.cmp(op, destination, left, right, node.location))
          destination
        end

        # Short-circuit && and ||: the right-hand side is emitted into its own
        # block, reached only when the left-hand side does not decide.
        private def lower_logical(node : Runtime::AstNode) : VReg
          op = node.symbol("op")
          unless op == "And" || op == "Or"
            fail(node, "unsupported logical operator #{op}")
          end

          short_label = fresh_label
          done_label = fresh_label
          left = lower_expr(node.node("lhs"))
          destination = new_temp(RegClass::Bool)

          if op == "And"
            emit(MInstr.branch(MOp::BrZ, left, short_label, node.location))
          else
            emit(MInstr.branch(MOp::BrNZ, left, short_label, node.location))
          end

          # Fallthrough target: evaluate the right-hand side here.
          append_block(fresh_label)
          right = lower_expr(node.node("rhs"))
          emit(MInstr.reg(MOp::Mov, destination, [right], node.location))
          emit(MInstr.jump(done_label, node.location))

          append_block(short_label)
          immediate = BigInt.new(op == "And" ? 0 : 1)
          emit(MInstr.imm(MOp::MovImm, destination, immediate, node.location))
          emit(MInstr.jump(done_label, node.location))

          append_block(done_label)
          destination
        end

        private def fresh_label : String
          @function.new_label("L")
        end

        private def append_block(label : String) : MBlock
          block = MBlock.new(label)
          @function << block
          @current = block
          block
        end

        private def new_temp(reg_class : RegClass) : VReg
          @function.new_vreg("t", reg_class)
        end

        private def emit(instruction : MInstr) : Nil
          @current.push(instruction)
        end

        private def expr_class(node : Runtime::AstNode) : RegClass
          type = @checked.types[node.id]?
          unless type
            fail(node, "no inferred type for #{node.kind}")
          end
          case type
          when Runtime::XType::Int  then RegClass::Int
          when Runtime::XType::Bool then RegClass::Bool
          else
            fail(node, "expression #{node.kind} has no machine register class")
          end
        end

        private def slot_for(node : Runtime::AstNode) : Int32
          info = @checked.resolution[node.id]?
          unless info
            fail(node, "no resolved slot for #{node.kind}")
          end
          info.slot
        end

        private def fail(node : Runtime::AstNode, message : String) : NoReturn
          raise XenuError.new("E_ISEL", message, node.location)
        end
      end
    end
  end
end
