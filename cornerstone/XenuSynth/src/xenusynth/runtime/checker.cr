module XenuSynth
  module Runtime
    enum XType
      Int
      Bool
      Unit

      def display : String
        to_s
      end
    end

    struct SlotInfo
      getter type : XType
      getter mutable : Bool
      getter name : String

      def initialize(@type : XType, @mutable : Bool, @name : String)
      end
    end

    struct BindingInfo
      getter slot : Int32
      getter type : XType
      getter mutable : Bool
      getter name : String

      def initialize(@slot : Int32, @type : XType, @mutable : Bool, @name : String)
      end
    end

    class Checked
      getter program : AstNode
      getter resolution : Hash(Int32, BindingInfo)
      getter types : Hash(Int32, XType)
      getter features : Hash(String, Bool)
      getter slots : Array(SlotInfo)

      def initialize(@program, @resolution, @types, @features, @slots)
      end

      def slot_count : Int32
        @slots.size
      end
    end

    # The shared static pass. Both the evaluator and the bytecode compiler
    # consume Checked, which is why slot resolution cannot live in either
    # backend.
    #
    # Besides resolving names and checking types, the checker performs a
    # definite-assignment analysis. The set below names every slot that is
    # known to hold a value on *every* path that reaches the current point.
    # Reads consult it and report E_UNINITIALIZED at the identifier span.
    class Checker
      def initialize(@source : String, @path : String)
        @scopes = [{} of String => BindingInfo]
        @slots = [] of SlotInfo
        @resolution = {} of Int32 => BindingInfo
        @types = {} of Int32 => XType
        @features = {} of String => Bool
        @initialized = Set(Int32).new
      end

      def check(program : AstNode) : Checked
        unless program.kind == "Program"
          raise error("E_UNSUPPORTED", "checked root must be Program", program)
        end
        program.nodes("items").each do |item|
          case item.kind
          when "DefinitionItem"
            check_definition(item.node("defn"))
          when "StatementItem"
            check_statement(item.node("stmt"))
          when "DirectiveItem"
            check_directive(item.node("dir"))
          else
            raise error("E_UNSUPPORTED", "unsupported program item #{item.kind}", item)
          end
        end
        Checked.new(program, @resolution, @types, @features, @slots)
      end

      private def check_directive(node : AstNode) : Nil
        case node.kind
        when "FeatureDirective"
          name = node.identifier("name")
          @features[name] = node.bool("enabled")
        else
          raise error("E_UNSUPPORTED", "unsupported directive #{node.kind}", node)
        end
      end

      private def check_definition(node : AstNode) : Nil
        unless node.kind == "VariableDefinition"
          raise error("E_UNSUPPORTED", "unsupported definition #{node.kind}", node)
        end
        bindings = node.nodes("bindings")
        initializers = node.nodes("initializers")
        unless bindings.size == 1
          raise error("E_UNSUPPORTED",
            "the active profile defines one variable per declaration", node)
        end
        unless initializers.size <= 1
          raise error("E_UNSUPPORTED",
            "a declaration has at most one initializer in the active profile", node)
        end

        binding = bindings.first
        initializer = initializers.first?
        name = binding.identifier("name")
        mutable = binding.bool("mutable")
        declared = if type_node = binding.optional("ty")
                     datatype_type(type_node.as(AstNode))
                   end

        # An initializer must be checked before the binding is published:
        # "let x = x;" refers to the outer scope, never to the binding being
        # introduced.
        initializer_type = initializer.try { |value| infer(value) }
        inferred = if initializer_type
                     if declared && declared != initializer_type
                       raise error("E_TYPE",
                         "declared #{declared.display} but initializer has " \
                         "#{initializer_type.display}", initializer.as(AstNode))
                     end
                     initializer_type
                   else
                     declared || raise error("E_TYPE",
                       "cannot infer the type of #{name} without an initializer", binding)
                   end

        if @scopes.last.has_key?(name)
          raise error_span("E_DUPLICATE",
            "duplicate binding #{name} in this scope", binding.identifier_span("name"))
        end

        slot = @slots.size
        @slots << SlotInfo.new(inferred, mutable, name)
        info = BindingInfo.new(slot, inferred, mutable, name)
        @resolution[binding.id] = info
        @types[binding.id] = inferred
        @scopes.last[name] = info
        @initialized << slot if initializer
      end

      private def check_statement(node : AstNode) : Nil
        case node.kind
        when "EmptyStatement"
          nil
        when "ExpressionStatement"
          infer(node.node("expr"))
        when "BlockStatement"
          @scopes << ({} of String => BindingInfo)
          begin
            node.nodes("stmts").each { |statement| check_statement(statement) }
          ensure
            @scopes.pop
          end
        when "AssignmentStatement"
          lhs = node.nodes("lhs")
          rhs = node.nodes("rhs")
          unless lhs.size == 1 && rhs.size == 1
            raise error("E_UNSUPPORTED",
              "the active profile assigns one target from one expression", node)
          end
          target = lhs.first
          unless target.kind == "NamedVariable"
            raise error("E_UNSUPPORTED",
              "only named variables are assignable in the active profile", target)
          end
          name = target.identifier("name")
          info = lookup(name)
          unless info
            raise error_span("E_UNBOUND", "unbound variable #{name}",
              target.identifier_span("name"))
          end
          unless info.mutable
            raise error_span("E_IMMUTABLE", "cannot assign to immutable #{name}",
              target.identifier_span("name"))
          end
          value_type = infer(rhs.first)
          unless value_type == info.type
            raise error("E_TYPE",
              "cannot assign #{value_type.display} to #{info.type.display} #{name}",
              rhs.first)
          end
          @resolution[target.id] = info
          @types[target.id] = info.type
          # The assignment is only definite after the right-hand side has
          # been checked and the types agree.
          @initialized << info.slot
        when "DefinitionStatement"
          check_definition(node.node("def"))
        when "ConditionalStatement"
          require_type(node.node("cond"), XType::Bool)
          before = @initialized.dup
          check_statement(node.node("true_arm"))
          true_state = @initialized
          @initialized = before.dup
          false_state = if false_arm = node.optional("false_arm")
                          check_statement(false_arm.as(AstNode))
                          @initialized
                        else
                          before
                        end
          # A slot is definitely assigned after an if only when both arms
          # assign it. Assignments in a missing else arm do not happen.
          @initialized = true_state & false_state
        when "LoopStatement"
          start_cond = node.optional("start_cond")
          term_cond = node.list("term_cond")
          loopback = node.optional("loopback_stmt")
          unless start_cond && term_cond.empty? && loopback.nil?
            raise error("E_UNSUPPORTED",
              "the active profile only runs while loops with a start condition", node)
          end
          require_type(start_cond.as(AstNode), XType::Bool)
          # A loop body may execute zero times. Discard its assignments when
          # reasoning about the state after the loop.
          before = @initialized.dup
          check_statement(node.node("blk"))
          @initialized = before
        else
          raise error("E_UNSUPPORTED", "unsupported statement #{node.kind}", node)
        end
      end

      private def infer(node : AstNode) : XType
        type = case node.kind
               when "LiteralExpression"
                 literal = node.node("value")
                 case literal.kind
                 when "IntegerLiteral" then XType::Int
                 when "BooleanLiteral" then XType::Bool
                 else
                   raise error("E_UNSUPPORTED", "unsupported literal #{literal.kind}", literal)
                 end
               when "VariableExpression"
                 variable = node.node("var")
                 unless variable.kind == "NamedVariable"
                   raise error("E_UNSUPPORTED", "unsupported variable #{variable.kind}", variable)
                 end
                 name = variable.identifier("name")
                 info = lookup(name)
                 unless info
                   raise error_span("E_UNBOUND", "unbound variable #{name}",
                     variable.identifier_span("name"))
                 end
                 unless @initialized.includes?(info.slot)
                   raise error_span("E_UNINITIALIZED",
                     "variable #{name} may be read before it is initialized",
                     variable.identifier_span("name"))
                 end
                 @resolution[variable.id] = info
                 info.type
               when "UnaryExpression"
                 op = node.symbol("op")
                 operand = node.node("operand")
                 operand_type = infer(operand)
                 case op
                 when "Positive", "Negative"
                   require_equals(operand_type, XType::Int, operand)
                   XType::Int
                 when "LogicalNot"
                   require_equals(operand_type, XType::Bool, operand)
                   XType::Bool
                 else
                   raise error("E_UNSUPPORTED", "unsupported unary operator #{op}", node)
                 end
               when "BinaryExpression"
                 op = node.symbol("op")
                 unless {"Add", "Subtract", "Multiply", "IntegerDivide", "Modulo"}.includes?(op)
                   raise error("E_UNSUPPORTED", "unsupported binary operator #{op}", node)
                 end
                 require_type(node.node("lhs"), XType::Int)
                 require_type(node.node("rhs"), XType::Int)
                 XType::Int
               when "LogicalExpression"
                 op = node.symbol("op")
                 unless {"And", "Or"}.includes?(op)
                   raise error("E_UNSUPPORTED", "unsupported logical operator #{op}", node)
                 end
                 require_type(node.node("lhs"), XType::Bool)
                 require_type(node.node("rhs"), XType::Bool)
                 XType::Bool
               when "ComparisonExpression"
                 ops = node.list("ops")
                 rhs = node.nodes("rhs")
                 unless ops.size == 1 && rhs.size == 1
                   raise error("E_UNSUPPORTED", "comparison chains are not in the active profile", node)
                 end
                 op_value = ops.first.as?(XSymbol)
                 unless op_value
                   raise error("E_UNSUPPORTED", "comparison operator is not a symbol", node)
                 end
                 op = op_value.name
                 lhs_node = node.node("lhs")
                 rhs_node = rhs.first
                 lhs_type = infer(lhs_node)
                 rhs_type = infer(rhs_node)
                 case op
                 when "Equal", "NotEqual"
                   unless {XType::Int, XType::Bool}.includes?(lhs_type) &&
                          {XType::Int, XType::Bool}.includes?(rhs_type)
                     raise error("E_TYPE",
                       "equality requires Int or Bool operands", node)
                   end
                   unless lhs_type == rhs_type
                     raise error("E_TYPE",
                       "cannot compare #{lhs_type.display} with #{rhs_type.display}", rhs_node)
                   end
                 when "LessThan", "LessEqual", "GreaterThan", "GreaterEqual"
                   require_equals(lhs_type, XType::Int, lhs_node)
                   require_equals(rhs_type, XType::Int, rhs_node)
                 else
                   raise error("E_UNSUPPORTED", "unsupported comparison #{op}", node)
                 end
                 XType::Bool
               else
                 raise error("E_UNSUPPORTED", "unsupported expression #{node.kind}", node)
               end
        @types[node.id] = type
        type
      end

      private def datatype_type(node : AstNode) : XType
        unless node.kind == "PrimitiveType"
          raise error("E_UNSUPPORTED", "only primitive type annotations are active", node)
        end
        case node.symbol("ty")
        when "Integer" then XType::Int
        when "Boolean" then XType::Bool
        else
          raise error("E_UNSUPPORTED", "unsupported primitive type", node)
        end
      end

      private def require_type(node : AstNode, expected : XType) : Nil
        actual = infer(node)
        require_equals(actual, expected, node)
      end

      private def require_equals(actual : XType, expected : XType, node : AstNode) : Nil
        return if actual == expected
        raise error("E_TYPE", "expected #{expected.display}, found #{actual.display}", node)
      end

      private def lookup(name : String) : BindingInfo?
        @scopes.reverse_each do |scope|
          if info = scope[name]?
            return info
          end
        end
        nil
      end

      private def error(code : String, message : String, node : AstNode) : XenuError
        XenuError.new(code, message, node.location)
      end

      private def error(code : String, message : String, span : Span) : XenuError
        XenuError.new(code, message, span)
      end

      private def error_span(code : String, message : String, span : Span?) : XenuError
        XenuError.new(code, message, span)
      end
    end
  end
end
