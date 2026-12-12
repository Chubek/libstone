require "./sdk"

module XenuSynth
  module SDK
    # A backend is the compiler-side extension point. Unlike a block handler
    # (which validates a declaration), a backend consumes a checked program
    # and produces a target artifact. Backends are registered by target name,
    # so a `.xns` file selects one with `target NAME` in its lowering block.
    abstract class Backend
      # Human-readable target name, for example "MiniRISC".
      abstract def name : String

      # Every target spelling this backend accepts, lower-cased.
      abstract def targets : Array(String)

      # Compile a checked program and emit the final textual artifact.
      abstract def compile(spec : Spec, checked : Runtime::Checked,
                           options : Hash(String, String),
                           ctx : Context) : String

      # Emit one intermediate stage. The default reports that the backend
      # only exposes a final artifact.
      def stage(spec : Spec, checked : Runtime::Checked, stage : String,
                options : Hash(String, String), ctx : Context) : String?
        nil
      end

      # Stage names this backend can emit, in pipeline order.
      def stages : Array(String)
        ["emit"]
      end

      # Execute a final artifact produced by #compile, when the target has a
      # reference machine. Returning nil means the target cannot be run.
      def execute(artifact : String) : String?
        nil
      end
    end

    class BackendRegistry
      @@backends = {} of String => Backend

      def self.register(backend : Backend) : Nil
        backend.targets.each { |target| @@backends[target.downcase] = backend }
      end

      def self.backend(target : String) : Backend?
        @@backends[target.downcase]?
      end

      def self.registered? : Bool
        !@@backends.empty?
      end

      def self.backends : Array(Backend)
        @@backends.values.uniq
      end

      def self.targets : Array(String)
        @@backends.keys.sort
      end
    end
  end
end
