module XenuSynth
  # A validated frontend assembled from one specification. The grammar and
  # schema are read once; every source program then reuses the same parser
  # and the same checked-slot contract.
  class Frontend
    getter spec : Spec
    getter grammar : Meta::Grammar
    getter schema : Meta::Schema

    def initialize(@spec : Spec)
      syntax = spec.require_block("syntax")
      absyn = spec.require_block("absyn")
      @grammar = Meta::GrammarReader.parse(syntax)
      @schema = Meta::SchemaReader.parse(absyn)
      Meta::ActionValidator.validate(@grammar, @schema, syntax.span)
    end

    def parse(source : String, path : String = "<source>") : Runtime::AstNode
      Runtime::AstNode.reset_ids
      tokens = Runtime::Lexer.new(source, @grammar, path).tokenize
      Runtime::GeneratedParser.new(@grammar, @schema, tokens, path).parse
    end

    def check(source : String, path : String = "<source>") : Runtime::Checked
      Runtime::Checker.new(source, path).check(parse(source, path))
    end

    def evaluate(source : String, path : String = "<source>") : Runtime::Value
      checked = check(source, path)
      Runtime::Evaluator.new(checked, path).run
    end

    def compile(source : String, path : String = "<source>") : String
      checked = check(source, path)
      Runtime::BytecodeCompiler.new(checked, path).compile
    end

    def compile_checked(checked : Runtime::Checked) : String
      Runtime::BytecodeCompiler.new(checked, spec.path).compile
    end
  end
end
