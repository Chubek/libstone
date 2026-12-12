module XenuSynth
  module Runtime
    record ParseResult, value : XValue, index : Int32

    # Recursive-descent parser generated from the productions. Alternatives
    # are tried in source order and memoized by production and token index.
    # The grammar contained in a .xns file must be non-left-recursive; the
    # parser reports a cycle instead of looping.
    class GeneratedParser
      def initialize(@grammar : Meta::Grammar, @schema : Meta::Schema,
                     @tokens : Array(Token), @path : String = "<source>")
        @memo = {} of Tuple(String, Int32) => ParseResult?
        @in_progress = Set(Tuple(String, Int32)).new
        @furthest = 0
        @expected = Set(String).new
      end

      def parse : AstNode
        start = @grammar.start_name
        result = parse_production(start, 0)
        unless result
          raise parse_error
        end
        unless @tokens[result.index].eof?
          record_expectation(result.index, "end of input")
          raise parse_error
        end
        result.value.as?(AstNode) || raise XenuError.new("E_PARSE",
          "start production did not build a node", @tokens[0].span)
      end

      private def parse_production(name : String, index : Int32) : ParseResult?
        key = {name, index}
        if @memo.has_key?(key)
          return @memo[key]
        end
        if @in_progress.includes?(key)
          raise XenuError.new("E_LEFT_RECURSION",
            "left recursion in production #{name}", @tokens[index].span)
        end
        @in_progress << key
        production = @grammar.production(name)
        unless production
          raise XenuError.new("E_PARSE", "unknown production #{name}", @tokens[index].span)
        end

        result = nil
        begin
          production.alternatives.each do |alternative|
            result = parse_alternative(name, alternative, index)
            break if result
          end
        ensure
          @in_progress.delete(key)
        end

        @memo[key] = result
        result
      end

      private def parse_alternative(name : String, alternative : Meta::Alternative,
                                    index : Int32) : ParseResult?
        position = index
        bindings = {} of String => XValue
        start_token = @tokens[index]

        alternative.items.each do |item|
          case item.quantifier
          when Meta::Quantifier::One
            match = parse_item(item, position)
            unless match
              record_expectation(position, describe(item))
              return nil
            end
            if binding = item.binding
              bindings[binding] = match.value
            end
            position = match.index
          when Meta::Quantifier::Optional
            match = parse_item(item, position)
            if match
              if binding = item.binding
                bindings[binding] = XOptional.new(match.value)
              end
              position = match.index
            else
              if binding = item.binding
                bindings[binding] = XOptional.new(nil)
              end
            end
          when Meta::Quantifier::ZeroOrMore
            values = [] of XValue
            while match = parse_item(item, position)
              values << match.value
              break if match.index == position
              position = match.index
            end
            if binding = item.binding
              bindings[binding] = XList.new(values)
            end
          when Meta::Quantifier::OneOrMore
            values = [] of XValue
            while match = parse_item(item, position)
              values << match.value
              break if match.index == position
              position = match.index
            end
            if values.empty?
              record_expectation(position, describe(item))
              return nil
            end
            if binding = item.binding
              bindings[binding] = XList.new(values)
            end
          end
        end

        span = span_between(start_token, position > index ? @tokens[position - 1] : start_token)
        value = if action = alternative.action
                  ActionEvaluator.new(@schema, bindings, span).evaluate(action)
                else
                  AstNode.new(name, bindings, span)
                end
        ParseResult.new(value, position)
      end

      private def parse_item(item : Meta::Item, index : Int32) : ParseResult?
        return nil if index >= @tokens.size
        token = @tokens[index]
        case item.kind
        when :literal
          return nil unless token.type == "literal" && token.text == item.name
          ParseResult.new(XToken.new(token), index + 1)
        when :token
          if item.name == "EOF"
            return token.eof? ? ParseResult.new(XToken.new(token), index) : nil
          end
          return nil unless token.type == item.name
          ParseResult.new(XToken.new(token), index + 1)
        when :nonterminal
          parse_production(item.name, index)
        else
          nil
        end
      end

      private def describe(item : Meta::Item) : String
        case item.kind
        when :literal then item.name.inspect
        when :token   then item.name
        else               item.name
        end
      end

      private def record_expectation(index : Int32, expected : String) : Nil
        if index > @furthest
          @furthest = index
          @expected.clear
          @expected << expected
        elsif index == @furthest
          @expected << expected
        end
      end

      private def parse_error : XenuError
        position = @furthest.clamp(0, @tokens.size - 1)
        token = @tokens[position]
        expected = @expected.empty? ? "a valid token" : @expected.to_a.sort.join(" or ")
        found = token.eof? ? "end of input" : token.text.inspect
        XenuError.new("E_PARSE",
          "expected #{expected}, found #{found}", token.span)
      end

      private def span_between(start : Token, finish : Token) : Span
        start.span.covering(finish.span)
      end
    end
  end
end
