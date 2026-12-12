module XenuSynth
  module Blocks
    class SyntaxHandler < SDK::BlockHandler
      def kind : String
        "syntax"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        Meta::GrammarReader.parse(block)
      end
    end

    class AbsynHandler < SDK::BlockHandler
      def kind : String
        "absyn"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        Meta::SchemaReader.parse(block)
      end
    end

    class StaticChecksHandler < SDK::BlockHandler
      def kind : String
        "static checks"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        ctx.error("E_BLOCK_EMPTY", "static checks block is empty", block.span) if block.body.strip.empty?
      end
    end

    class PrimitivesHandler < SDK::BlockHandler
      def kind : String
        "semantic primitives"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        ctx.error("E_BLOCK_EMPTY", "semantic primitives block is empty", block.span) if block.body.strip.empty?
      end
    end

    class SemanticHandler < SDK::BlockHandler
      def initialize(@kind : String)
      end

      def kind : String
        @kind
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        ctx.error("E_BLOCK_EMPTY", "#{kind} block is empty", block.span) if block.body.strip.empty?
      end
    end

    class EvaluatorHandler < SDK::BlockHandler
      def kind : String
        "evaluator"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        ctx.error("E_BLOCK_EMPTY", "evaluator block is empty", block.span) if block.body.strip.empty?
      end
    end

    class CodegenHandler < SDK::BlockHandler
      def kind : String
        "codegen"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        ctx.error("E_BLOCK_EMPTY", "codegen block is empty", block.span) if block.body.strip.empty?
      end
    end

    def self.install! : Nil
      SDK::Registry.register(SyntaxHandler.new)
      SDK::Registry.register(AbsynHandler.new)
      SDK::Registry.register(StaticChecksHandler.new)
      SDK::Registry.register(PrimitivesHandler.new)
      SDK::Registry.register(SemanticHandler.new("denotational semantics"))
      SDK::Registry.register(SemanticHandler.new("action semantics"))
      SDK::Registry.register(SemanticHandler.new("hoare triples"))
      SDK::Registry.register(EvaluatorHandler.new)
      SDK::Registry.register(CodegenHandler.new)
      install_extensions!
      Plugins.install!
    end
  end

  # Checks that belong to the specification as a whole rather than to one
  # block. The policy is the one stated in the .xns draft profile.
  module SpecValidator
    extend self

    SEMANTICS = {"denotational semantics", "action semantics", "hoare triples"}

    def canonical_semantics(value : String?) : String?
      case value
      when nil            then nil
      when "denotational" then "denotational semantics"
      when "action"       then "action semantics"
      when "hoare"        then "hoare triples"
      else                     value
      end
    end

    def validate(spec : Spec, ctx : Context, semantics : String? = nil,
                 require_execution : Bool = false) : Nil
      semantics = canonical_semantics(semantics)
      seen = Set(String).new
      spec.blocks.each do |block|
        key = "#{block.kind}\u0000#{block.name}"
        if seen.includes?(key)
          ctx.error("E_DUPLICATE_BLOCK",
            "duplicate #{block.label} block", block.span)
        end
        seen << key
      end

      present = spec.blocks.map(&.kind).select { |kind| SEMANTICS.includes?(kind) }
      if present.empty?
        ctx.error("E_SEMANTICS",
          "at least one of denotational, action, or Hoare semantics is required",
          spec.blocks.first?.try(&.span))
      end

      if semantics
        unless SEMANTICS.includes?(semantics)
          ctx.error("E_SEMANTICS", "unknown semantics #{semantics.inspect}")
        else
          unless spec.blocks.any? { |block| block.kind == semantics }
            ctx.error("E_SEMANTICS", "requested #{semantics} block is absent",
              spec.blocks.first?.try(&.span))
          end
        end
      end

      {"syntax", "absyn"}.each do |kind|
        unless spec.blocks.any? { |block| block.kind == kind }
          ctx.error("E_BLOCK", "specification is missing a #{kind} block",
            spec.blocks.first?.try(&.span))
        end
      end

      if require_execution
        {"static checks", "evaluator", "codegen"}.each do |kind|
          unless spec.blocks.any? { |block| block.kind == kind }
            ctx.error("E_BLOCK", "specification is missing a #{kind} block",
              spec.blocks.first?.try(&.span))
          end
        end
      end
    end
  end
end
