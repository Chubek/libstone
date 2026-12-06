module XenuSynth
  module Ext
    # A small SDK example: a coverage block names constructors that a
    # profile promises to exercise. It is deliberately not part of the core
    # block vocabulary; registering it is the only coupling.
    class CoverageHandler < SDK::BlockHandler
      def kind : String
        "coverage"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        absyn = spec.block("absyn")
        unless absyn
          ctx.error("E_COVERAGE", "coverage needs an absyn block", block.span)
          return
        end
        schema = Meta::SchemaReader.parse(absyn)
        count = 0
        block.body.lines.each do |line|
          text = Meta::Text.strip_comment(line).strip
          next if text.empty?
          match = text.match(/\Arequire\s+([A-Za-z_][A-Za-z0-9_]*)\z/)
          unless match
            ctx.error("E_COVERAGE", "expected `require Constructor`", block.span)
            next
          end
          name = match[1]
          unless schema.constructor(name)
            ctx.error("E_COVERAGE", "unknown constructor #{name}", block.span)
          end
          count += 1
        end
        if count == 0
          ctx.error("E_COVERAGE", "coverage block requires no constructors", block.span)
        end
      end
    end
  end

  module Blocks
    def self.install_extensions! : Nil
      SDK::Registry.register(Ext::CoverageHandler.new)
    end
  end
end
