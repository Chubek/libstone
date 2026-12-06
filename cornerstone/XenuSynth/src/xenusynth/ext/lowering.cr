module XenuSynth
  module Ext
    # The `lowering` block selects a compiler backend and configures its
    # passes. It is intentionally a flat key/value block: the core reader
    # does not need to understand any particular target.
    #
    #   lowering for MiniC
    #   {
    #       target MiniRISC
    #       stages cfg isel schedule regalloc emit
    #       registers 8
    #       spills on
    #       schedule list
    #   }
    class LoweringHandler < SDK::BlockHandler
      KNOWN_KEYS = Set{
        "target", "stages", "registers", "spills", "schedule",
        "strategy", "seed", "trace", "verify",
      }

      def kind : String
        "lowering"
      end

      def validate(block : Block, spec : Spec, ctx : Context) : Nil
        options = LoweringConfig.parse(block, ctx)
        target = options["target"]?
        unless target
          ctx.error("E_LOWERING", "lowering block needs `target NAME`", block.span)
          return
        end
        backend = SDK::BackendRegistry.backend(target)
        unless backend
          ctx.error("E_LOWERING",
            "no backend registered for target #{target.inspect}; known targets: " \
            "#{SDK::BackendRegistry.targets.join(", ")}", block.span)
          return
        end
        if stages = options["stages"]?
          stages.split(/[\s,]+/).map(&.strip).reject(&.empty?).each do |stage|
            unless backend.stages.includes?(stage) || stage == "emit"
              ctx.error("E_LOWERING",
                "backend #{backend.name} has no stage #{stage.inspect}; " \
                "available: #{backend.stages.join(", ")}", block.span)
            end
          end
        end
        if value = options["registers"]?
          unless value.matches?(/\A\d+\z/) && value.to_i > 0
            ctx.error("E_LOWERING", "registers must be a positive integer", block.span)
          end
        end
        if value = options["spills"]?
          unless {"on", "off", "true", "false"}.includes?(value.downcase)
            ctx.error("E_LOWERING", "spills must be on or off", block.span)
          end
        end
      end
    end

    module LoweringConfig
      extend self

      # Parse the body into a normalized key/value map. Malformed lines are
      # reported through the context and skipped; a specification with a bad
      # line therefore fails validation rather than silently losing an option.
      def parse(block : Block, ctx : Context? = nil) : Hash(String, String)
        options = {} of String => String
        block.body.lines.each do |line|
          text = Meta::Text.strip_comment(line).strip
          next if text.empty?
          key, value = split_entry(text)
          if key.nil? || value.nil? || value.empty?
            ctx.try(&.error("E_LOWERING",
              "expected `key value` in lowering block, got #{text.inspect}",
              block.span))
            next
          end
          unless LoweringHandler::KNOWN_KEYS.includes?(key)
            ctx.try(&.warning("W_LOWERING",
              "unknown lowering key #{key.inspect}", block.span))
          end
          options[key] = value
        end
        options
      end

      def from(spec : Spec, ctx : Context? = nil) : Hash(String, String)
        if block = spec.block("lowering")
          parse(block, ctx)
        else
          {} of String => String
        end
      end

      # Merge the specification's lowering options with command-line
      # overrides. Command-line values win, matching the rest of the CLI.
      def merged(spec : Spec, overrides : Hash(String, String)) : Hash(String, String)
        options = from(spec)
        overrides.each { |key, value| options[key] = value }
        options
      end

      private def split_entry(text : String) : {String?, String?}
        if index = text.index('=')
          key = text[0, index].strip
          value = text[index + 1..].strip
          return {normalize(key), value}
        end
        parts = text.split(/\s+/, 2)
        return {nil, nil} if parts.size != 2
        {normalize(parts[0]), parts[1].strip}
      end

      private def normalize(key : String) : String
        key.strip.downcase
      end
    end
  end
end
