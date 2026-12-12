require "json"

module XenuSynth
  # The SDK is the only surface a block author needs. Everything in this
  # file is deliberately independent of any particular .xns profile.
  module SDK
    VERSION     = "0.1.0"
    SPEC_SCHEMA = "xenusynth/spec@1"

    # A source range. Lines and columns are one-based; the end column is
    # exclusive, matching the convention used by the .xns draft profile.
    struct Span
      include JSON::Serializable

      getter source : String
      getter start_line : Int32
      getter start_column : Int32
      getter end_line : Int32
      getter end_column : Int32

      def initialize(@source : String, @start_line : Int32, @start_column : Int32,
                     @end_line : Int32, @end_column : Int32)
      end

      def self.point(source : String, line : Int32, column : Int32) : Span
        new(source, line, column, line, column)
      end

      def to_s(io : IO) : Nil
        io << @source << ':' << @start_line << ':' << @start_column
        unless @start_line == @end_line && @start_column == @end_column
          io << '-' << @end_line << ':' << @end_column
        end
      end

      def covering(other : Span) : Span
        return self if @source != other.source
        start_line = Math.min(@start_line, other.start_line)
        start_column = if @start_line < other.start_line
                         @start_column
                       elsif other.start_line < @start_line
                         other.start_column
                       else
                         Math.min(@start_column, other.start_column)
                       end
        end_line = Math.max(@end_line, other.end_line)
        end_column = if @end_line > other.end_line
                       @end_column
                     elsif other.end_line > @end_line
                       other.end_column
                     else
                       Math.max(@end_column, other.end_column)
                     end
        Span.new(@source, start_line, start_column, end_line, end_column)
      end
    end

    enum Severity
      Error
      Warning
      Note

      def label : String
        case self
        when Error   then "error"
        when Warning then "warning"
        else              "note"
        end
      end

      def error? : Bool
        self == Error
      end
    end

    struct Diagnostic
      getter severity : Severity
      getter code : String
      getter message : String
      getter span : Span?

      def initialize(@severity : Severity, @code : String, @message : String,
                     @span : Span? = nil)
      end

      def render(io : IO) : Nil
        if span = @span
          io << span << ": "
        end
        io << @severity.label << '[' << @code << "]: " << @message
      end

      def to_s(io : IO) : Nil
        render(io)
      end
    end

    # Base class for every failure that should become a user-facing
    # diagnostic rather than a Crystal backtrace.
    class XenuError < Exception
      getter code : String
      getter span : Span?

      def initialize(@code : String, message : String, @span : Span? = nil)
        super(message)
      end

      def diagnostic : Diagnostic
        Diagnostic.new(Severity::Error, @code, message || "", @span)
      end
    end

    # A named block in a specification. The reader knows only the framing:
    # the kind, the profile name, the raw body, and its source range.
    class Block
      getter kind : String
      getter name : String
      getter body : String
      getter span : Span
      getter body_line : Int32
      getter index : Int32

      def initialize(@kind : String, @name : String, @body : String,
                     @span : Span, @body_line : Int32, @index : Int32)
      end

      def label : String
        name.empty? ? kind : "#{kind} for #{name}"
      end

      def to_json(json : JSON::Builder) : Nil
        json.object do
          json.field "kind", kind
          json.field "name", name
          json.field "body", body
          json.field "body_line", body_line
          json.field "index", index
          json.field "span" do
            span.to_json(json)
          end
        end
      end

      def self.from_json(json : JSON::PullParser) : Block
        kind = ""
        name = ""
        body = ""
        body_line = 1
        index = 0
        span = Span.point("", 1, 1)
        json.read_object do |key|
          case key
          when "kind"      then kind = json.read_string
          when "name"      then name = json.read_string
          when "body"      then body = json.read_string
          when "body_line" then body_line = json.read_int.to_i32
          when "index"     then index = json.read_int.to_i32
          when "span"      then span = Span.from_json(json)
          else                  json.skip
          end
        end
        new(kind, name, body, span, body_line, index)
      end
    end

    # A complete .xns file. Blocks are kept in source order.
    class Spec
      getter path : String
      getter name : String
      getter blocks : Array(Block)

      def initialize(@path : String, @name : String, @blocks : Array(Block))
      end

      def blocks_of(kind : String) : Array(Block)
        @blocks.select { |block| block.kind == kind }
      end

      def block(kind : String, name : String? = nil) : Block?
        @blocks.find do |block|
          block.kind == kind && (name.nil? || block.name == name)
        end
      end

      def require_block(kind : String, span : Span? = nil) : Block
        block(kind) || raise XenuError.new("E_BLOCK", "missing #{kind} block", span)
      end

      def kinds : Array(String)
        @blocks.map(&.kind).uniq
      end

      def to_manifest_json : String
        JSON.build do |json|
          json.object do
            json.field "schema", SPEC_SCHEMA
            json.field "path", path
            json.field "name", name
            json.field "blocks" do
              json.array do
                blocks.each { |block| block.to_json(json) }
              end
            end
          end
        end
      end

      def self.from_manifest_json(text : String, fallback_path : String = "<manifest>") : Spec
        json = JSON.parse(text)
        schema = json["schema"]?.try(&.as_s?) || SPEC_SCHEMA
        unless schema == SPEC_SCHEMA
          raise XenuError.new("E_INTEROP", "unsupported specification schema #{schema.inspect}")
        end
        path = json["path"]?.try(&.as_s?) || fallback_path
        name = json["name"]?.try(&.as_s?) || ""
        blocks = (json["blocks"]?.try(&.as_a?) || [] of JSON::Any).map_with_index do |entry, index|
          span_json = entry["span"]?
          span = if span_json
                   Span.new(
                     span_json["source"].as_s,
                     span_json["start_line"].as_i.to_i32,
                     span_json["start_column"].as_i.to_i32,
                     span_json["end_line"].as_i.to_i32,
                     span_json["end_column"].as_i.to_i32)
                 else
                   Span.point(path, 1, 1)
                 end
          Block.new(
            entry["kind"].as_s,
            entry["name"].as_s,
            entry["body"].as_s,
            span,
            entry["body_line"]?.try(&.as_i.to_i32) || 1,
            entry["index"]?.try(&.as_i.to_i32) || index)
        end
        new(path, name, blocks)
      end
    end

    # An artifact is an intermediate or final product emitted by a plugin
    # pass. Artifacts are named by stage so the CLI can select one without
    # knowing what produced it.
    struct Artifact
      getter stage : String
      getter name : String
      getter media_type : String
      getter content : String

      def initialize(@stage : String, @name : String, @content : String,
                     @media_type : String = "text/plain")
      end

      def to_json(json : JSON::Builder) : Nil
        json.object do
          json.field "stage", stage
          json.field "name", name
          json.field "media_type", media_type
          json.field "bytes", content.bytesize
          json.field "content", content
        end
      end
    end

    # Handlers receive a Context so that they can report diagnostics
    # without knowing how the CLI renders them. Plugins also emit artifacts
    # through it so that a command can request a single stage.
    class Context
      getter diagnostics : Array(Diagnostic)
      getter options : Hash(String, String)
      getter artifacts : Array(Artifact)

      def initialize(@diagnostics = [] of Diagnostic,
                     @options = {} of String => String,
                     @artifacts = [] of Artifact)
      end

      def emit(stage : String, name : String, content : String,
               media_type : String = "text/plain") : Artifact
        artifact = Artifact.new(stage, name, content, media_type)
        @artifacts << artifact
        artifact
      end

      def artifact(stage : String) : Artifact?
        @artifacts.reverse_each { |artifact| return artifact if artifact.stage == stage }
        nil
      end

      def error(code : String, message : String, span : Span? = nil) : Nil
        @diagnostics << Diagnostic.new(Severity::Error, code, message, span)
      end

      def warning(code : String, message : String, span : Span? = nil) : Nil
        @diagnostics << Diagnostic.new(Severity::Warning, code, message, span)
      end

      def note(code : String, message : String, span : Span? = nil) : Nil
        @diagnostics << Diagnostic.new(Severity::Note, code, message, span)
      end

      def fail!(code : String, message : String, span : Span? = nil) : NoReturn
        raise XenuError.new(code, message, span)
      end

      def failed? : Bool
        @diagnostics.any?(&.severity.error?)
      end
    end

    # A block handler is the unit of extension. The core never asks what a
    # block means; it asks the registry for the handler that owns its kind.
    abstract class BlockHandler
      abstract def kind : String
      abstract def validate(block : Block, spec : Spec, ctx : Context) : Nil

      def process(block : Block, spec : Spec, ctx : Context) : Nil
      end
    end

    # In-process registry. Registration is intentionally global so that a
    # plugin can be a normal Crystal file loaded before the CLI runs.
    class Registry
      @@handlers = {} of String => BlockHandler

      def self.register(handler : BlockHandler) : Nil
        @@handlers[handler.kind] = handler
      end

      def self.handler(kind : String) : BlockHandler?
        @@handlers[kind]?
      end

      def self.kinds : Array(String)
        @@handlers.keys.sort
      end

      def self.handlers : Array(BlockHandler)
        @@handlers.values
      end

      def self.validate(spec : Spec, ctx : Context) : Nil
        spec.blocks.each do |block|
          if handler = handler(block.kind)
            begin
              handler.validate(block, spec, ctx)
            rescue error : XenuError
              ctx.diagnostics << error.diagnostic
            rescue error : Exception
              ctx.error("E_BLOCK_FAILURE",
                "#{block.label} failed: #{error.message}", block.span)
            end
          else
            ctx.error("E_BLOCK_KIND",
              "no handler registered for block kind #{block.kind.inspect}", block.span)
          end
        end
      end
    end

    # An analyzer is the second extension point: it observes a validated
    # frontend and can add diagnostics or artifacts without owning a block.
    abstract class Analyzer
      abstract def name : String
      abstract def analyze(spec : Spec, ctx : Context) : Nil
    end

    class AnalyzerRegistry
      @@analyzers = [] of Analyzer

      def self.register(analyzer : Analyzer) : Nil
        @@analyzers << analyzer
      end

      def self.analyzers : Array(Analyzer)
        @@analyzers
      end

      def self.run(spec : Spec, ctx : Context) : Nil
        @@analyzers.each { |analyzer| analyzer.analyze(spec, ctx) }
      end
    end
  end

  # Convenience aliases. The short names keep the runtime code readable
  # without hiding the public SDK boundary.
  alias Span = SDK::Span
  alias Severity = SDK::Severity
  alias Diagnostic = SDK::Diagnostic
  alias XenuError = SDK::XenuError
  alias Block = SDK::Block
  alias Spec = SDK::Spec
  alias Context = SDK::Context
  alias BlockHandler = SDK::BlockHandler
  alias Registry = SDK::Registry
  alias Analyzer = SDK::Analyzer
  alias AnalyzerRegistry = SDK::AnalyzerRegistry

  VERSION = SDK::VERSION
end
