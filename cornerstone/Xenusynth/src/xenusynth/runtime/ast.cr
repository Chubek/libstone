module XenuSynth
  module Runtime
    # The values manipulated by semantic actions. This is deliberately a
    # small algebra rather than a Crystal class per .xns constructor: the
    # absyn schema is data, so an extension can add constructors without
    # recompiling a host class hierarchy.
    abstract class XValue
      def display : String
        to_s
      end
    end

    class XToken < XValue
      getter token : Token
      def initialize(@token : Token)
      end
      def display : String
        @token.text
      end
    end

    class XList < XValue
      getter items : Array(XValue)
      def initialize(@items : Array(XValue))
      end
      def display : String
        "[#{@items.map(&.display).join(", ")}]"
      end
    end

    class XOptional < XValue
      getter value : XValue?
      def initialize(@value : XValue?)
      end
      def display : String
        @value ? "some(#{@value.display})" : "none"
      end
    end

    class XBool < XValue
      getter value : Bool
      def initialize(@value : Bool)
      end
      def display : String
        @value.to_s
      end
    end

    class XInt < XValue
      getter value : Int32
      def initialize(@value : Int32)
      end
      def display : String
        @value.to_s
      end
    end

    class XString < XValue
      getter value : String
      def initialize(@value : String)
      end
      def display : String
        @value
      end
    end

    class XIdentifier < XValue
      getter text : String
      getter span : Span?
      def initialize(@text : String, @span : Span? = nil)
      end
      def display : String
        @text
      end
    end

    class XSymbol < XValue
      getter name : String
      def initialize(@name : String)
      end
      def display : String
        @name
      end
    end

    class XPair < XValue
      getter first : XValue
      getter second : XValue
      def initialize(@first : XValue, @second : XValue)
      end
      def display : String
        "(#{@first.display}, #{@second.display})"
      end
    end

    class XSpanValue < XValue
      getter span : Span
      def initialize(@span : Span)
      end
      def display : String
        @span.to_s
      end
    end

    # A constructed abstract-syntax node. Fields are named, not positional,
    # so two consumers can rely on the schema rather than on an argument
    # order buried in an action.
    class AstNode < XValue
      @@next_id = 0

      getter id : Int32
      getter kind : String
      getter fields : Hash(String, XValue)
      property location : Span?

      def initialize(@kind : String, @fields : Hash(String, XValue),
                     @location : Span? = nil)
        @@next_id += 1
        @id = @@next_id
      end

      def self.reset_ids : Nil
        @@next_id = 0
      end

      def [](name : String) : XValue
        @fields[name]? || raise XenuError.new("E_AST",
          "node #{@kind} has no field #{name}", @location)
      end

      def []?(name : String) : XValue?
        @fields[name]?
      end

      def node(name : String) : AstNode
        value = self[name]
        value.as?(AstNode) || raise XenuError.new("E_AST",
          "field #{name} of #{@kind} is not a node", @location)
      end

      def node?(name : String) : AstNode?
        self[name]?.try(&.as?(AstNode))
      end

      def list(name : String) : Array(XValue)
        value = self[name]
        value.as?(XList).try(&.items) || raise XenuError.new("E_AST",
          "field #{name} of #{@kind} is not a list", @location)
      end

      def nodes(name : String) : Array(AstNode)
        list(name).map do |item|
          item.as?(AstNode) || raise XenuError.new("E_AST",
            "field #{name} of #{@kind} contains a non-node", @location)
        end
      end

      def optional(name : String) : XValue?
        value = self[name]
        if optional = value.as?(XOptional)
          optional.value
        else
          value
        end
      end

      def bool(name : String) : Bool
        value = self[name]
        if boolean = value.as?(XBool)
          boolean.value
        else
          raise XenuError.new("E_AST",
            "field #{name} of #{@kind} is not a boolean", @location)
        end
      end

      def string(name : String) : String
        value = self[name]
        case value
        when XString     then value.value
        when XIdentifier then value.text
        when XToken      then value.token.text
        else
          raise XenuError.new("E_AST",
            "field #{name} of #{@kind} is not a string", @location)
        end
      end

      def identifier(name : String) : String
        string(name)
      end

      def identifier_span(name : String) : Span?
        case value = self[name]
        when XIdentifier then value.span
        when XToken      then value.token.span
        else                  @location
        end
      end

      def symbol(name : String) : String
        value = self[name]
        if symbol = value.as?(XSymbol)
          symbol.name
        else
          raise XenuError.new("E_AST",
            "field #{name} of #{@kind} is not a symbol", @location)
        end
      end

      def token(name : String) : Token
        value = self[name]
        if token = value.as?(XToken)
          token.token
        else
          raise XenuError.new("E_AST",
            "field #{name} of #{@kind} is not a token", @location)
        end
      end

      def each_child(&block : AstNode ->) : Nil
        @fields.each_value do |value|
          case value
          when AstNode
            yield value
          when XList
            value.items.each { |item| yield item if item.is_a?(AstNode) }
          when XOptional
            if item = value.value
              yield item if item.is_a?(AstNode)
            end
          end
        end
      end

      def display : String
        "#{@kind}(#{@fields.keys.join(", ")})"
      end

      def to_s(io : IO) : Nil
        io << @kind << '('
        first = true
        @fields.each do |name, value|
          io << ", " unless first
          first = false
          io << name << '=' << value.display
        end
        io << ')'
      end
    end
  end
end
