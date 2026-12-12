require "big"

module XenuSynth
  module Runtime
    abstract class Value
      def display : String
        to_s
      end
    end

    class VInt < Value
      getter value : BigInt

      def initialize(@value : BigInt)
      end

      def display : String
        @value.to_s
      end
    end

    class VBool < Value
      getter value : Bool

      def initialize(@value : Bool)
      end

      def display : String
        @value.to_s
      end
    end

    class VUnit < Value
      def display : String
        "Unit"
      end
    end

    # Reference evaluator. It runs only a checked tree, so it may treat
    # slot resolution and types as facts supplied by Checker.
    class Evaluator
      def initialize(@checked : Checked, @path : String = "<source>")
        @slots = Array(Value?).new(@checked.slots.size, nil)
        @result = VUnit.new.as(Value)
      end

      def run : Value
        @checked.program.nodes("items").each do |item|
          case item.kind
          when "DefinitionItem"
            execute_definition(item.node("defn"))
          when "DirectiveItem"
            # Feature directives are metadata; they do not change execution.
          when "StatementItem"
            statement = item.node("stmt")
            if statement.kind == "ExpressionStatement"
              @result = eval(statement.node("expr"))
            else
              execute_statement(statement)
            end
          else
            raise error("E_UNSUPPORTED", "unsupported program item #{item.kind}", item)
          end
        end
        @result
      end

      private def execute_definition(node : AstNode) : Nil
        unless node.kind == "VariableDefinition"
          raise error("E_UNSUPPORTED", "unsupported definition #{node.kind}", node)
        end
        bindings = node.nodes("bindings")
        initializers = node.nodes("initializers")
        unless bindings.size == 1 && initializers.size <= 1
          raise error("E_UNSUPPORTED", "the active profile defines one variable", node)
        end
        slot = slot_for(bindings.first)
        if initializer = initializers.first?
          @slots[slot] = eval(initializer)
        else
          # A declaration without an initializer leaves the slot
          # uninitialized; the checker proves no read can observe it.
          @slots[slot] = nil
        end
      end

      private def execute_statement(node : AstNode) : Nil
        case node.kind
        when "EmptyStatement"
          nil
        when "ExpressionStatement"
          eval(node.node("expr"))
          nil
        when "BlockStatement"
          node.nodes("stmts").each { |statement| execute_statement(statement) }
        when "DefinitionStatement"
          execute_definition(node.node("def"))
        when "AssignmentStatement"
          lhs = node.nodes("lhs")
          rhs = node.nodes("rhs")
          slot = slot_for(lhs.first)
          @slots[slot] = eval(rhs.first)
        when "ConditionalStatement"
          if as_bool(eval(node.node("cond")), node.node("cond"))
            execute_statement(node.node("true_arm"))
          elsif false_arm = node.optional("false_arm")
            execute_statement(false_arm.as(AstNode))
          end
        when "LoopStatement"
          condition = node.optional("start_cond")
          unless condition
            raise error("E_UNSUPPORTED", "active profile needs a start condition", node)
          end
          condition_node = condition.as(AstNode)
          while as_bool(eval(condition_node), condition_node)
            execute_statement(node.node("blk"))
          end
        else
          raise error("E_UNSUPPORTED", "unsupported statement #{node.kind}", node)
        end
      end

      private def eval(node : AstNode) : Value
        case node.kind
        when "LiteralExpression"
          literal = node.node("value")
          case literal.kind
          when "IntegerLiteral"
            VInt.new(BigInt.new(literal.string("value")))
          when "BooleanLiteral"
            VBool.new(literal.bool("value"))
          else
            raise error("E_UNSUPPORTED", "unsupported literal #{literal.kind}", literal)
          end
        when "VariableExpression"
          variable = node.node("var")
          slot = slot_for(variable)
          value = @slots[slot]
          unless value
            raise error("E_UNINITIALIZED", "read of uninitialized slot", variable)
          end
          value
        when "UnaryExpression"
          operand = eval(node.node("operand"))
          case node.symbol("op")
          when "Positive"
            VInt.new(as_int(operand, node))
          when "Negative"
            VInt.new(-as_int(operand, node))
          when "LogicalNot"
            VBool.new(!as_bool(operand, node))
          else
            raise error("E_UNSUPPORTED", "unsupported unary operator", node)
          end
        when "BinaryExpression"
          left = as_int(eval(node.node("lhs")), node.node("lhs"))
          right = as_int(eval(node.node("rhs")), node.node("rhs"))
          binary(node.symbol("op"), left, right, node)
        when "ComparisonExpression"
          left = eval(node.node("lhs"))
          right = eval(node.nodes("rhs").first)
          op = node.list("ops").first.as?(XSymbol)
          unless op
            raise error("E_UNSUPPORTED", "comparison operator is not a symbol", node)
          end
          compare(op.name, left, right, node)
        when "LogicalExpression"
          left = as_bool(eval(node.node("lhs")), node.node("lhs"))
          case node.symbol("op")
          when "And"
            VBool.new(left ? as_bool(eval(node.node("rhs")), node.node("rhs")) : false)
          when "Or"
            VBool.new(left ? true : as_bool(eval(node.node("rhs")), node.node("rhs")))
          else
            raise error("E_UNSUPPORTED", "unsupported logical operator", node)
          end
        else
          raise error("E_UNSUPPORTED", "unsupported expression #{node.kind}", node)
        end
      end

      private def binary(op : String, left : BigInt, right : BigInt, node : AstNode) : Value
        case op
        when "Add"      then VInt.new(left + right)
        when "Subtract" then VInt.new(left - right)
        when "Multiply" then VInt.new(left * right)
        when "IntegerDivide"
          raise trap("E_DIV_ZERO", node) if right == 0
          VInt.new(trunc_div(left, right))
        when "Modulo"
          raise trap("E_DIV_ZERO", node) if right == 0
          VInt.new(left - trunc_div(left, right) * right)
        else
          raise error("E_UNSUPPORTED", "unsupported binary operator #{op}", node)
        end
      end

      private def compare(op : String, left : Value, right : Value, node : AstNode) : Value
        case op
        when "Equal"
          VBool.new(equal_values(left, right))
        when "NotEqual"
          VBool.new(!equal_values(left, right))
        when "LessThan"
          VBool.new(as_int(left, node) < as_int(right, node))
        when "LessEqual"
          VBool.new(as_int(left, node) <= as_int(right, node))
        when "GreaterThan"
          VBool.new(as_int(left, node) > as_int(right, node))
        when "GreaterEqual"
          VBool.new(as_int(left, node) >= as_int(right, node))
        else
          raise error("E_UNSUPPORTED", "unsupported comparison #{op}", node)
        end
      end

      private def equal_values(left : Value, right : Value) : Bool
        case left
        when VInt
          right.is_a?(VInt) && left.value == right.value
        when VBool
          right.is_a?(VBool) && left.value == right.value
        when VUnit
          right.is_a?(VUnit)
        else
          false
        end
      end

      private def trunc_div(left : BigInt, right : BigInt) : BigInt
        quotient = (left.abs // right.abs)
        quotient = -quotient if (left < 0) != (right < 0)
        quotient
      end

      private def slot_for(node : AstNode) : Int32
        info = @checked.resolution[node.id]?
        unless info
          raise error("E_INTERNAL", "no resolved slot for #{node.kind}", node)
        end
        info.slot
      end

      private def as_int(value : Value, node : AstNode) : BigInt
        value.as?(VInt).try(&.value) || raise error("E_TYPE",
          "expected Int, found #{value.display}", node)
      end

      private def as_bool(value : Value, node : AstNode) : Bool
        if boolean = value.as?(VBool)
          boolean.value
        else
          raise error("E_TYPE", "expected Bool, found #{value.display}", node)
        end
      end

      private def trap(code : String, node : AstNode) : XenuError
        XenuError.new(code, "integer division by zero", node.location)
      end

      private def error(code : String, message : String, node : AstNode) : XenuError
        XenuError.new(code, message, node.location)
      end
    end
  end
end
