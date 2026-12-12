module XenuSynth
  module Runtime
    # A scanner generated from the token rules in a syntax block. The
    # scanner keeps literal terminals distinct from regular-expression
    # tokens, which is what lets a keyword win over an identifier without
    # a hand-written keyword table.
    class Lexer
      @locator : SourceLocator
      @literals : Array(String)
      @skip_rules : Array(Meta::TokenRule)
      @token_rules : Array(Meta::TokenRule)

      def initialize(@source : String, @grammar : Meta::Grammar, @path : String = "<source>")
        @locator = SourceLocator.new(@source)
        @literals = @grammar.literal_tokens
        @skip_rules = @grammar.token_rules.values.select(&.skip)
        @token_rules = @grammar.token_rules.values.reject(&.skip)
      end

      def tokenize : Array(Token)
        tokens = [] of Token
        index = 0
        bytes = @source.bytesize

        while index < bytes
          index = skip(index)
          break if index >= bytes

          # A delimited opener commits scanning. This matters when the
          # opener shares its first character with a quoted literal: "/*"
          # must be a comment (or an unterminated-comment error), never a
          # "/" token followed by a "*" token.
          if match = match_committed_delimited(index)
            tokens << Token.new(match[0],
              @source.byte_slice(index, match[1] - index),
              span(index, match[1]), tokens.size)
            index = match[1]
            next
          end

          if literal = match_literal(index)
            finish = index + literal.bytesize
            tokens << Token.new("literal", literal, span(index, finish), tokens.size)
            index = finish
            next
          end

          if match = match_token(index)
            tokens << Token.new(match[0], @source.byte_slice(index, match[1] - index),
              span(index, match[1]), tokens.size)
            index = match[1]
            next
          end

          line, column = @locator.line_col(index)
          raise XenuError.new("E_LEX",
            "cannot tokenize #{@source.byte_slice(index, Math.min(20, bytes - index)).inspect}",
            Span.point(@path, line, column))
        end

        tokens << Token.new("EOF", "", span(bytes, bytes), tokens.size)
        tokens
      end

      private def skip(index : Int32) : Int32
        position = index
        loop do
          advanced = false
          @skip_rules.each do |rule|
            rule.matchers.each do |matcher|
              if finish = match_matcher(matcher, position, rule)
                position = finish
                advanced = true
                break
              end
            end
            break if advanced
          end
          break unless advanced
        end
        position
      end

      private def match_committed_delimited(index : Int32) : Tuple(String, Int32)?
        @token_rules.each do |rule|
          rule.matchers.each do |matcher|
            next unless matcher.is_a?(Meta::DelimitedMatcher)
            next unless starts_with?(index, matcher.opener)
            if finish = match_matcher(matcher, index, rule)
              return {rule.name, finish}
            end
          end
        end
        nil
      end

      private def match_literal(index : Int32) : String?
        @literals.each do |literal|
          next unless starts_with?(index, literal)
          if alphabetic?(literal)
            finish = index + literal.bytesize
            if finish < @source.bytesize && identifier_part?(@source.byte_at(finish).unsafe_chr)
              next
            end
          end
          return literal
        end
        nil
      end

      private def match_token(index : Int32) : Tuple(String, Int32)?
        best : Tuple(String, Int32)? = nil
        @token_rules.each do |rule|
          rule.matchers.each do |matcher|
            finish = match_matcher(matcher, index, rule)
            next unless finish
            next if finish == index
            if best.nil? || (finish - index) > (best[1] - index)
              best = {rule.name, finish}
            end
          end
        end
        best
      end

      private def match_matcher(matcher : Meta::Matcher, index : Int32,
                                rule : Meta::TokenRule) : Int32?
        case matcher
        when Meta::RegexMatcher
          match = matcher.regex.match(@source, index)
          return nil unless match
          return nil unless match.byte_begin == index
          return nil if match.byte_end == index
          match.byte_end
        when Meta::LiteralMatcher
          return nil unless starts_with?(index, matcher.text)
          index + matcher.text.bytesize
        when Meta::DelimitedMatcher
          return nil unless starts_with?(index, matcher.opener)
          search_from = index + matcher.opener.bytesize
          close = @source.byte_index(matcher.closer, search_from)
          unless close
            line, column = @locator.line_col(index)
            code = matcher.error_code || "E_DELIMITED"
            raise XenuError.new(code,
              "unterminated #{matcher.opener}#{matcher.closer} delimited token",
              Span.point(@path, line, column))
          end
          close + matcher.closer.bytesize
        else
          nil
        end
      end

      private def starts_with?(index : Int32, text : String) : Bool
        return false if index + text.bytesize > @source.bytesize
        @source.byte_slice(index, text.bytesize) == text
      end

      private def alphabetic?(text : String) : Bool
        return false if text.empty?
        char = text.byte_at(0).unsafe_chr
        char.ascii_letter? || char == '_'
      end

      private def identifier_part?(char : Char) : Bool
        char.ascii_letter? || char.ascii_number? || char == '_'
      end

      private def span(start : Int32, finish : Int32) : Span
        @locator.span(@path, start, finish)
      end
    end
  end
end
