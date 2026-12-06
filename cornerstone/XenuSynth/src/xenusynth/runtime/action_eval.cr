module XenuSynth
  module Runtime
    class ActionEvaluator
      def initialize(@schema : Meta::Schema, @bindings : Hash(String, XValue),
                     @span : Span)
      end

      def evaluate(action : Meta::Action) : XValue
        case action
        when Meta::VarAction
          @bindings[action.name]? || raise XenuError.new("E_ACTION_BINDING",
            "action refers to unbound $#{action.name}", @span)
        when Meta::BareAction
          bare(action.name)
        when Meta::StringAction
          XString.new(action.value)
        when Meta::IntAction
          XInt.new(action.value)
        when Meta::ListAction
          XList.new(action.items.map { |item| evaluate(item) })
        when Meta::CallAction
          call(action)
        when Meta::AtAction
          value = evaluate(action.value)
          span = annotation_span(action.annotation)
          case value
          when AstNode
            value.location = span
            value
          else
            raise XenuError.new("E_ACTION_LOCATION",
              "at can only annotate a constructed node", @span)
          end
        when Meta::FieldAction
          field(action)
        else
          raise XenuError.new("E_ACTION", "unsupported action", @span)
        end
      end

      private def bare(name : String) : XValue
        case name
        when "true"  then XBool.new(true)
        when "false" then XBool.new(false)
        when "none"  then XOptional.new(nil)
        else              XSymbol.new(name)
        end
      end

      private def call(action : Meta::CallAction) : XValue
        args = action.args.map { |arg| evaluate(arg) }
        case action.name
        when "text"
          token = args.first?.try(&.as?(XToken))
          raise argument_error("text expects a token") unless token
          XIdentifier.new(token.token.text, token.token.span)
        when "span"
          value = args.first?
          span = case value
          when XToken      then value.token.span
          when XSpanValue  then value.span
          when AstNode     then value.location
          else                  nil
          end
          raise argument_error("span expects a token or located node") unless span
          XSpanValue.new(span)
        when "some"
          XOptional.new(args.first?)
        when "pair"
          raise argument_error("pair expects two arguments") unless args.size == 2
          XPair.new(args[0], args[1])
        when "fold_left"
          fold_left(args)
        when "compare_one"
          compare_one(args)
        else
          build_constructor(action.name, args)
        end
      end

      private def fold_left(args : Array(XValue)) : XValue
        raise argument_error("fold_left expects a constructor, an initial value, and a list") unless args.size == 3
        constructor = args[0].as?(XSymbol)
        accumulator = args[1]
        tail = args[2].as?(XList)
        raise argument_error("fold_left expects a constructor name") unless constructor
        raise argument_error("fold_left expects a list of operator/value pairs") unless tail
        tail.items.each do |entry|
          pair = entry.as?(XPair)
          raise argument_error("fold_left expects operator/value pairs") unless pair
          accumulator = build_node(constructor.name,
            [pair.first, accumulator, pair.second],
            combine_location(accumulator, pair.second))
        end
        accumulator
      end

      private def compare_one(args : Array(XValue)) : XValue
        raise argument_error("compare_one expects a left operand and an optional operator") unless args.size == 2
        lhs = args[0]
        tail = args[1].as?(XOptional)
        raise argument_error("compare_one expects an optional operator") unless tail
        value = tail.value
        return lhs unless value
        pair = value.as?(XPair)
        raise argument_error("compare_one expects an operator/value pair") unless pair
        build_node("ComparisonExpression",
          [lhs, XList.new([pair.first]), XList.new([pair.second])],
          combine_location(lhs, pair.second))
      end

      private def build_constructor(name : String, args : Array(XValue)) : XValue
        constructor = @schema.constructor(name)
        unless constructor
          raise XenuError.new("E_ACTION_CONSTRUCTOR",
            "action calls unknown constructor #{name}", @span)
        end
        build_node(name, args, nil)
      end

      private def build_node(name : String, args : Array(XValue), location : Span?) : AstNode
        constructor = @schema.constructor(name)
        unless constructor
          raise XenuError.new("E_ACTION_CONSTRUCTOR",
            "action calls unknown constructor #{name}", @span)
        end
        if constructor.fields.size != args.size
          raise XenuError.new("E_ACTION_ARITY",
            "constructor #{name} expects #{constructor.fields.size} fields, " \
            "action supplies #{args.size}", @span)
        end

        fields = {} of String => XValue
        constructor.fields.each_with_index do |field, index|
          value = args[index]
          if field.list?
            unless value.is_a?(XList)
              raise XenuError.new("E_ACTION_SHAPE",
                "field #{field.name} of #{name} expects a list", @span)
            end
          elsif field.optional?
            value = XOptional.new(value) unless value.is_a?(XOptional)
          end
          fields[field.name] = value
        end
        AstNode.new(name, fields, location)
      end

      private def combine_location(left : XValue, right : XValue) : Span?
        left_span = left.as?(AstNode).try(&.location)
        right_span = right.as?(AstNode).try(&.location)
        if left_span && right_span
          left_span.covering(right_span)
        else
          left_span || right_span
        end
      end

      private def annotation_span(location_annotation : Meta::Annotation) : Span
        case location_annotation
        when Meta::CurrentSpanAnnotation
          @span
        when Meta::SpanOfAnnotation
          value = evaluate(location_annotation.value)
          case value
          when XToken     then value.token.span
          when XSpanValue then value.span
          when AstNode    then value.location || @span
          else                 raise argument_error("span(...) expects a token or located node")
          end
        else
          @span
        end
      end

      private def field(action : Meta::FieldAction) : XValue
        receiver = evaluate(action.receiver)
        node = receiver.as?(AstNode)
        raise argument_error("field access expects a node") unless node
        node[action.name]
      end

      private def argument_error(message : String) : XenuError
        XenuError.new("E_ACTION_ARGUMENT", message, @span)
      end
    end
  end
end
