module XenuSynth
  module Plugins
    # Install every compiler plugin. Called once from Blocks.install!, after
    # the built-in handlers and the coverage extension.
    def self.install! : Nil
      SDK::Registry.register(Ext::LoweringHandler.new)
      SDK::BackendRegistry.register(MiniRISC::Backend.new)
    end
  end
end
