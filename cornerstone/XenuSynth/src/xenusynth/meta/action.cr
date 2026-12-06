module XenuSynth
  module Meta
    # Semantic actions attached to grammar alternatives. The meta-language
    # is intentionally small: variables, lists, constructor calls, helper
    # calls, and an optional location annotation.
    abstract class Action
    end

    class VarAction < Action
      getter name : String
      def initialize(@name : String)
      end
    end

    class BareAction < Action
      getter name : String
      def initialize(@name : String)
      end
    end

    class StringAction < Action
      getter value : String
      def initialize(@value : String)
      end
    end

    class IntAction < Action
      getter value : Int32
      def initialize(@value : Int32)
      end
    end

    class ListAction < Action
      getter items : Array(Action)
      def initialize(@items : Array(Action))
      end
    end

    class CallAction < Action
      getter name : String
      getter args : Array(Action)
      def initialize(@name : String, @args : Array(Action))
      end
    end

    abstract class Annotation
    end

    class CurrentSpanAnnotation < Annotation
    end

    class SpanOfAnnotation < Annotation
      getter value : Action
      def initialize(@value : Action)
      end
    end

    class AtAction < Action
      getter value : Action
      getter annotation : Annotation
      def initialize(@value : Action, @annotation : Annotation)
      end
    end

    class FieldAction < Action
      getter receiver : Action
      getter name : String
      def initialize(@receiver : Action, @name : String)
      end
    end

    record ActionToken, kind : Symbol, text : String, value : Int32?

    class ActionLexer
      def initialize(@text : String, @span : Span? = nil)
        @tokens = [] of ActionToken
        @index = 0
        tokenize
        @tokens << ActionToken.new(:eof, "", nil)
      end

      def tokens : Array(ActionToken)
        @tokens
      end

      private def tokenize : Nil
        while @index < @text.bytesize
          byte = @text.byte_at(@index)
          char = byte.unsafe_chr
          if char.ascii_whitespace?
            @index += 1
          elsif char == '$'
            @index += 1
            start = @index
            while @index < @text.bytesize && identifier_part?(@text.byte_at(@index).unsafe_chr)
              @index += 1
            end
            name = @text.byte_slice(start, @index - start)
            raise error("expected a name after $") if name.empty?
            @tokens << ActionToken.new(:var, name, nil)
          elsif char == '"'
            @tokens << ActionToken.new(:string, read_string, nil)
          elsif char.ascii_number?
            start = @index
            while @index < @text.bytesize && @text.byte_at(@index).unsafe_chr.ascii_number?
              @index += 1
            end
            text = @text.byte_slice(start, @index - start)
            @tokens << ActionToken.new(:number, text, text.to_i)
          elsif char == '@'
            start = @index
            @index += 1
            while @index < @text.bytesize && identifier_part?(@text.byte_at(@index).unsafe_chr)
              @index += 1
            end
            @tokens << ActionToken.new(:symbol, @text.byte_slice(start, @index - start), nil)
          elsif identifier_start?(char)
            start = @index
            @index += 1
            while @index < @text.bytesize && identifier_part?(@text.byte_at(@index).unsafe_chr)
              @index += 1
            end
            @tokens << ActionToken.new(:ident, @text.byte_slice(start, @index - start), nil)
          else
            @tokens << ActionToken.new(:symbol, char.to_s, nil)
            @index += 1
          end
        end
      end

      private def read_string : String
        @index += 1
        builder = String::Builder.new
        escaped = false
        while @index < @text.bytesize
          char = @text.byte_at(@index).unsafe_chr
          @index += 1
          if escaped
            builder << case char
            when 'n'  then '\n'
            when 'r'  then '\r'
            when 't'  then '\t'
            when '\\' then '\\'
            when '"'  then '"'
            else           char
            end
            escaped = false
          elsif char == '\\'
            escaped = true
          elsif char == '"'
            return builder.to_s
          else
            builder << char
          end
        end
        raise error("unterminated string in action")
      end

      private def identifier_start?(char : Char) : Bool
        char.ascii_letter? || char == '_'
      end

      private def identifier_part?(char : Char) : Bool
        char.ascii_letter? || char.ascii_number? || char == '_'
      end

      private def error(message : String) : XenuError
        XenuError.new("E_ACTION", message, @span)
      end
    end

    class ActionParser
      def initialize(@text : String, @span : Span? = nil)
        @tokens = ActionLexer.new(@text, @span).tokens
        @position = 0
      end

      def parse : Action
        action = parse_expression
        unless peek.kind == :eof
          raise error("unexpected token #{peek.text.inspect} in action")
        end
        action
      end

      private def parse_expression : Action
        value = parse_primary
        loop do
          if accept_symbol?("(")
            args = parse_arguments
            value = call(value, args)
          elsif accept_symbol?(".")
            name = expect_ident
            value = FieldAction.new(value, name)
          elsif accept_ident?("at")
            location_annotation = parse_annotation
            value = AtAction.new(value, location_annotation)
          else
            break
          end
        end
        value
      end

      private def parse_primary : Action
        token = peek
        case token.kind
        when :var
          advance
          VarAction.new(token.text)
        when :string
          advance
          StringAction.new(token.text)
        when :number
          advance
          IntAction.new(token.value || 0)
        when :ident
          advance
          BareAction.new(token.text)
        when :symbol
          case token.text
          when "["
            advance
            ListAction.new(parse_list)
          when "("
            advance
            value = parse_expression
            expect_symbol(")")
            value
          else
            raise error("unexpected symbol #{token.text.inspect} in action")
          end
        else
          raise error("expected an action expression")
        end
      end

      private def parse_arguments : Array(Action)
        args = [] of Action
        unless accept_symbol?(")")
          loop do
            args << parse_expression
            break if accept_symbol?(")")
            expect_symbol(",")
          end
        end
        args
      end

      private def parse_list : Array(Action)
        items = [] of Action
        unless accept_symbol?("]")
          loop do
            items << parse_expression
            break if accept_symbol?("]")
            expect_symbol(",")
          end
        end
        items
      end

      private def parse_annotation : Annotation
        if accept_symbol?("@span")
          CurrentSpanAnnotation.new
        elsif accept_ident?("span")
          expect_symbol("(")
          value = parse_expression
          expect_symbol(")")
          SpanOfAnnotation.new(value)
        else
          raise error("expected @span or span(expression) after at")
        end
      end

      private def call(callee : Action, args : Array(Action)) : Action
        if callee.is_a?(BareAction)
          CallAction.new(callee.name, args)
        else
          raise error("only a name can be called")
        end
      end

      private def peek : ActionToken
        @tokens[@position]
      end

      private def advance : ActionToken
        token = @tokens[@position]
        @position += 1 unless token.kind == :eof
        token
      end

      private def accept_symbol?(text : String) : Bool
        token = peek
        if token.kind == :symbol && token.text == text
          advance
          true
        else
          false
        end
      end

      private def accept_ident?(text : String) : Bool
        token = peek
        if token.kind == :ident && token.text == text
          advance
          true
        else
          false
        end
      end

      private def expect_symbol(text : String) : Nil
        unless accept_symbol?(text)
          raise error("expected #{text.inspect}")
        end
      end

      private def expect_ident : String
        token = peek
        unless token.kind == :ident
          raise error("expected a name")
        end
        advance
        token.text
      end

      private def error(message : String) : XenuError
        XenuError.new("E_ACTION", message, @span)
      end
    end
  end
end
