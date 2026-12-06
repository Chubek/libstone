module XenuSynth
  module Meta
    enum Quantifier
      One
      Optional
      ZeroOrMore
      OneOrMore
    end

    abstract class Matcher
    end

    class RegexMatcher < Matcher
      getter pattern : String
      getter regex : Regex

      def initialize(@pattern : String)
        @regex = Regex.new(@pattern)
      end
    end

    class DelimitedMatcher < Matcher
      getter opener : String
      getter closer : String
      getter error_code : String?

      def initialize(@opener : String, @closer : String, @error_code : String? = nil)
      end
    end

    class LiteralMatcher < Matcher
      getter text : String

      def initialize(@text : String)
      end
    end

    class TokenRule
      getter name : String
      getter skip : Bool
      getter matchers : Array(Matcher)
      getter span : Span?

      def initialize(@name : String, @skip : Bool, @matchers : Array(Matcher),
                     @span : Span? = nil)
      end
    end

    class Item
      getter binding : String?
      getter name : String
      property kind : Symbol
      getter quantifier : Quantifier

      def initialize(@binding : String?, @name : String, @kind : Symbol,
                     @quantifier : Quantifier)
      end
    end

    class Alternative
      getter items : Array(Item)
      getter action : Action?
      getter span : Span?

      def initialize(@items : Array(Item), @action : Action?, @span : Span? = nil)
      end
    end

    class Production
      getter name : String
      getter alternatives : Array(Alternative)
      getter start : Bool
      getter span : Span?

      def initialize(@name : String, @alternatives : Array(Alternative),
                     @start : Bool, @span : Span? = nil)
      end
    end

    class Grammar
      getter token_rules : Hash(String, TokenRule)
      getter productions : Hash(String, Production)
      getter start_name : String
      getter literal_tokens : Array(String)

      def initialize(@token_rules, @productions, @start_name, @literal_tokens)
      end

      def token_rule(name : String) : TokenRule?
        @token_rules[name]?
      end

      def production(name : String) : Production?
        @productions[name]?
      end
    end

    class GrammarReader
      @token_rules = {} of String => TokenRule
      @productions = {} of String => Production
      @start_name = ""
      @literals = Set(String).new
      @kind = :production

      def initialize(@block : Block)
      end

      def self.parse(block : Block) : Grammar
        new(block).parse
      end

      def parse : Grammar
        sections = Text.sections(@block.body, @block.body_line)
        raise error("syntax block is empty") if sections.empty?

        sections.each do |section|
          parse_section(section)
        end

        if @start_name.empty?
          raise error("syntax block has no [start] production")
        end
        if @productions.size == 0
          raise error("syntax block has no productions")
        end
        classify_deferred_items
        validate_nonterminals
        validate_left_recursion
        literals = @literals.to_a.sort_by { |literal| {-literal.bytesize, literal} }
        Grammar.new(@token_rules, @productions, @start_name, literals)
      end

      private def parse_section(section : Text::Section) : Nil
        text = section.text.strip
        return if text.empty?
        eq = Text.find_top_level(text, "=")
        raise error("definition has no = near line #{section.line}") unless eq
        left = text[0, eq].strip
        right = text[eq + 1..].strip
        match = left.match(/\A([A-Za-z_][A-Za-z0-9_]*)(?:\[([A-Za-z_]+)\])?\z/)
        raise error("bad definition head #{left.inspect}") unless match
        name = match[1]
        modifier = match[2]?

        if @token_rules.has_key?(name) || @productions.has_key?(name)
          raise error("duplicate rule #{name} near line #{section.line}")
        end

        if right.starts_with?("RE(") || right.starts_with?("delimited(") || right.starts_with?("literal(")
          parse_token_rule(name, right, modifier == "skip", section)
        else
          production = parse_production(name, right, modifier == "start", section)
          if modifier == "start"
            unless @start_name.empty?
              raise error("syntax block has more than one [start] production")
            end
            @start_name = name
          end
          @productions[name] = production
        end
      end

      private def parse_token_rule(name : String, right : String, skip : Bool,
                                   section : Text::Section) : Nil
        raise error("duplicate token rule #{name}") if @token_rules.has_key?(name)
        matchers = Text.split_top_level(right, '|').map do |part|
          parse_matcher(part.strip, section)
        end
        @token_rules[name] = TokenRule.new(name, skip, matchers, @block.span)
      end

      private def parse_matcher(text : String, section : Text::Section) : Matcher
        if text.starts_with?("RE(")
          args = call_arguments(text, "RE", section)
          raise error("RE expects one string argument") unless args.size == 1
          begin
            RegexMatcher.new(Text.unquote(args[0]))
          rescue exception : Regex::Error
            raise error("bad regular expression #{args[0].inspect}: #{exception.message}")
          end
        elsif text.starts_with?("literal(")
          args = call_arguments(text, "literal", section)
          raise error("literal expects one string argument") unless args.size == 1
          LiteralMatcher.new(Text.unquote(args[0]))
        elsif text.starts_with?("delimited(")
          args = call_arguments(text, "delimited", section)
          unless args.size == 3 || args.size == 4
            raise error("delimited expects opened, closed, nonnested, and an optional code")
          end
          opened = Text.unquote(args[0])
          closed = Text.unquote(args[1])
          code = args.size == 4 && args[3].strip != "none" ? args[3].strip : nil
          DelimitedMatcher.new(opened, closed, code)
        else
          raise error("unknown token matcher near line #{section.line}: #{text.inspect}")
        end
      end

      private def call_arguments(text : String, name : String,
                                 section : Text::Section) : Array(String)
        open = text.index('(')
        unless open && text.ends_with?(')')
          raise error("malformed #{name}(...) near line #{section.line}")
        end
        inside = text[(open + 1)..-2]
        Text.split_top_level(inside, ',')
      end

      private def parse_production(name : String, right : String, start : Bool,
                                   section : Text::Section) : Production
        alternatives = Text.split_top_level(right, '|').map do |part|
          parse_alternative(part.strip, section)
        end
        Production.new(name, alternatives, start, @block.span)
      end

      private def parse_alternative(text : String, section : Text::Section) : Alternative
        action = nil
        sequence = text
        if arrow = Text.find_top_level(text, "=>")
          sequence = text[0, arrow].strip
          action_text = text[(arrow + 2)..].strip
          action = ActionParser.new(action_text, @block.span).parse
        end
        items = parse_items(sequence, section)
        seen_bindings = Set(String).new
        items.each do |item|
          if binding = item.binding
            if seen_bindings.includes?(binding)
              raise error("duplicate binding #{binding} in alternative near line #{section.line}")
            end
            seen_bindings << binding
          end
        end
        Alternative.new(items, action, @block.span)
      end

      private def parse_items(text : String, section : Text::Section) : Array(Item)
        tokens = seq_tokens(text)
        items = [] of Item
        index = 0
        while index < tokens.size
          token = tokens[index]
          case token.kind
          when :string
            @literals << token.text
            items << Item.new(nil, token.text, :literal, Quantifier::One)
            index += 1
          when :ident
            binding = nil
            name = token.text
            index += 1
            if index < tokens.size && tokens[index].kind == :symbol && tokens[index].text == ":"
              binding = name
              index += 1
              if index >= tokens.size || tokens[index].kind != :ident
                raise error("expected a rule after #{binding}: near line #{section.line}")
              end
              name = tokens[index].text
              index += 1
            end
            quantifier = Quantifier::One
            if index < tokens.size && tokens[index].kind == :symbol
              case tokens[index].text
              when "*" then quantifier = Quantifier::ZeroOrMore; index += 1
              when "?" then quantifier = Quantifier::Optional; index += 1
              when "+" then quantifier = Quantifier::OneOrMore; index += 1
              end
            end
            kind = classify(name)
            items << Item.new(binding, name, kind, quantifier)
          else
            raise error("unexpected #{token.text.inspect} in production near line #{section.line}")
          end
        end
        items
      end

      private def classify(name : String) : Symbol
        return :token if name == "EOF"
        return :token if @token_rules.has_key?(name)
        :unknown
      end

      # Token rules may appear after the productions that use them. Resolve
      # names only after every section has been read.
      private def classify_deferred_items : Nil
        @productions.each_value do |production|
          production.alternatives.each do |alternative|
            alternative.items.each do |item|
              next unless item.kind == :unknown
              item.kind = @token_rules.has_key?(item.name) ? :token : :nonterminal
            end
          end
        end
      end

      private def validate_nonterminals : Nil
        @productions.each_value do |production|
          production.alternatives.each do |alternative|
            alternative.items.each do |item|
              next unless item.kind == :nonterminal
              unless @productions.has_key?(item.name)
                raise error("production #{production.name} refers to unknown rule #{item.name}")
              end
            end
          end
        end
      end

      # Left recursion is rejected before any source program is read. The
      # parser also guards itself at runtime, but a grammar error should be
      # reported once even when the recursive production is never reached.
      private def validate_left_recursion : Nil
        nullable = compute_nullable
        edges = Hash(String, Array(String)).new do |hash, key|
          hash[key] = [] of String
        end

        @productions.each_value do |production|
          production.alternatives.each do |alternative|
            alternative.items.each do |item|
              case item.kind
              when :nonterminal
                edges[production.name] << item.name
                break unless nullable_item?(item, nullable)
              else
                break
              end
            end
          end
        end

        visiting = Set(String).new
        visited = Set(String).new
        @productions.each_key do |name|
          if cycle = find_left_cycle(name, edges, visiting, visited)
            production = @productions[cycle]?
            raise XenuError.new("E_LEFT_RECURSION",
              "left recursion in production #{cycle}",
              production.try(&.span) || @block.span)
          end
        end
      end

      private def compute_nullable : Set(String)
        nullable = Set(String).new
        changed = true
        while changed
          changed = false
          @productions.each do |name, production|
            next if nullable.includes?(name)
            if production.alternatives.any? do |alternative|
                 alternative.items.all? { |item| nullable_item?(item, nullable) }
               end
              nullable << name
              changed = true
            end
          end
        end
        nullable
      end

      private def nullable_item?(item : Item, nullable : Set(String)) : Bool
        case item.quantifier
        when Quantifier::Optional, Quantifier::ZeroOrMore
          true
        when Quantifier::One, Quantifier::OneOrMore
          # EOF matches without consuming input, so it can also introduce
          # left recursion in front of another item.
          (item.kind == :token && item.name == "EOF") ||
            (item.kind == :nonterminal && nullable.includes?(item.name))
        else
          false
        end
      end

      private def find_left_cycle(name : String, edges : Hash(String, Array(String)),
                                  visiting : Set(String), visited : Set(String)) : String?
        return nil if visited.includes?(name)
        return name if visiting.includes?(name)
        visiting << name
        if successors = edges[name]?
          successors.each do |next_name|
            if cycle = find_left_cycle(next_name, edges, visiting, visited)
              return cycle
            end
          end
        end
        visiting.delete(name)
        visited << name
        nil
      end

      private def seq_tokens(text : String) : Array(ActionToken)
        lexer = ActionLexer.new(text, @block.span)
        lexer.tokens.reject { |token| token.kind == :eof }
      end

      private def error(message : String) : XenuError
        XenuError.new("E_SYNTAX_BLOCK", message, @block.span)
      end
    end
  end
end
