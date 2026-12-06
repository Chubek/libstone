require "option_parser"
require "file_utils"

module XenuSynth
  module CLI
    extend self

    def run(argv : Array(String)) : Nil
      command = argv.shift?
      case command
      when nil, "help", "--help", "-h"
        puts help
      when "version", "--version", "-v"
        puts "xenusynth #{VERSION}"
      when "describe"
        describe(argv)
      when "check"
        check(argv)
      when "run", "eval"
        run_source(argv)
      when "compile", "bytecode"
        compile(argv)
      when "build"
        build(argv)
      when "execute", "vm"
        execute(argv)
      when "lower", "asm"
        lower(argv)
      when "emulate", "run-asm"
        emulate(argv)
      else
        STDERR.puts "xenusynth: unknown command #{command.inspect}"
        STDERR.puts help
        exit 2
      end
    rescue error : XenuError
      STDERR.puts error.diagnostic
      exit 1
    rescue error : OptionParser::InvalidOption
      STDERR.puts "xenusynth: #{error.message}"
      exit 2
    end

    private def check(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth check SPEC.xns [--semantics=KIND]"
      parser.on("--semantics=KIND", "require a particular semantics block") { |value| options.semantics = value }
      parser.on("--json", "emit machine-readable diagnostics") { options.json = true }
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = require_path(options)

      spec = Reader.read(path)
      context = Context.new
      Registry.validate(spec, context)
      SpecValidator.validate(spec, context, options.semantics)
      AnalyzerRegistry.run(spec, context)
      begin
        Frontend.new(spec)
      rescue error : XenuError
        context.diagnostics << error.diagnostic
      end

      if options.json
        puts({
          "ok"          => !context.failed?,
          "name"        => spec.name,
          "blocks"      => spec.blocks.size,
          "diagnostics" => diagnostics_json(context),
        }.to_json)
        exit 1 if context.failed?
      else
        print_diagnostics(context)
        exit 1 if context.failed?
        puts "ok #{spec.name} (#{spec.blocks.size} blocks)"
      end
    end

    private def run_source(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth run SPEC.xns [--source=TEXT | --source-file=FILE] [--json]"
      parser.on("-s TEXT", "--source=TEXT", "source text") { |value| options.source = value }
      parser.on("-f FILE", "--source-file=FILE", "source file") { |value| options.source_file = value }
      parser.on("--semantics=KIND", "require a particular semantics block") { |value| options.semantics = value }
      parser.on("--json", "emit a JSON result") { options.json = true }
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = require_path(options)

      spec, frontend = load_frontend(path, options.semantics, require_execution: true)
      source = read_source(options)
      source_path = options.source_file || "<source>"
      value = frontend.evaluate(source, source_path)
      if options.json
        puts({"value" => value.display, "type" => value.class.to_s.split("::").last}.to_json)
      else
        puts value.display
      end
    end

    private def compile(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth compile SPEC.xns [--source=TEXT] [--out=FILE]"
      parser.on("-s TEXT", "--source=TEXT", "source text") { |value| options.source = value }
      parser.on("-f FILE", "--source-file=FILE", "source file") { |value| options.source_file = value }
      parser.on("-o FILE", "--out=FILE", "write bytecode to a file") { |value| options.output = value }
      parser.on("--semantics=KIND", "require a particular semantics block") { |value| options.semantics = value }
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = require_path(options)

      spec, frontend = load_frontend(path, options.semantics, require_execution: true)
      source = read_source(options)
      source_path = options.source_file || "<source>"
      bytecode = frontend.compile(source, source_path)
      if options.output
        File.write(options.output.not_nil!, bytecode)
      else
        print bytecode
      end
    end

    private def build(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth build SPEC.xns [--out=DIR]"
      parser.on("-o DIR", "--out=DIR", "output directory") { |value| options.output = value }
      parser.on("--semantics=KIND", "require a particular semantics block") { |value| options.semantics = value }
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = require_path(options)

      spec, _frontend = load_frontend(path, options.semantics, require_execution: true)
      name = spec.name.empty? ? "profile" : spec.name.downcase
      out_dir = options.output || File.join("build", "xenusynth", name)
      Dir.mkdir_p(out_dir)

      manifest = spec.to_manifest_json
      manifest_path = File.join(out_dir, "#{name}.xsm.json")
      File.write(manifest_path, manifest)

      driver_path = File.join(out_dir, "#{name}.cr")
      File.write(driver_path, driver_source(manifest))

      source_root = File.expand_path("..", __DIR__)
      target_root = File.join(out_dir, "src", "xenusynth")
      FileUtils.rm_rf(target_root)
      FileUtils.mkdir_p(File.dirname(target_root))
      FileUtils.cp_r(File.join(source_root, "xenusynth"), target_root)

      puts "manifest #{manifest_path}"
      puts "driver   #{driver_path}"
      puts "compile  crystal build --release #{driver_path} -o #{File.join(out_dir, name)}"
    end

    private def execute(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth execute FILE.xsm"
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = options.positional.first? || raise XenuError.new("E_USAGE", "execute needs a bytecode file")
      program = Runtime::BytecodeProgram.parse(File.read(path), path)
      puts program.run.display
    end

    # Lower a checked source program through a plugin backend. The backend is
    # selected by `target` in the specification's lowering block, or by
    # --target on the command line. `--stage` stops the pipeline early so a
    # caller can inspect the CFG, selected IR, schedule, or allocation.
    private def lower(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth lower SPEC.xns [--source=TEXT | --source-file=FILE] " \
                      "[--target=NAME] [--stage=STAGE] [--out=FILE] [--json]"
      parser.on("-s TEXT", "--source=TEXT", "source text") { |value| options.source = value }
      parser.on("-f FILE", "--source-file=FILE", "source file") { |value| options.source_file = value }
      parser.on("-t NAME", "--target=NAME", "backend target") { |value| options.target = value }
      parser.on("--stage=STAGE", "stop after a named stage") { |value| options.stage = value }
      parser.on("-o FILE", "--out=FILE", "write the artifact to a file") { |value| options.output = value }
      parser.on("--semantics=KIND", "require a particular semantics block") { |value| options.semantics = value }
      parser.on("--json", "emit a JSON artifact report") { options.json = true }
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = require_path(options)

      spec, frontend = load_frontend(path, options.semantics, require_execution: true)
      source = read_source(options)
      source_path = options.source_file || "<source>"
      checked = frontend.check(source, source_path)

      overrides = {} of String => String
      overrides["target"] = options.target.not_nil! if options.target
      config = Ext::LoweringConfig.merged(spec, overrides)
      target = config["target"]?
      unless target
        raise XenuError.new("E_LOWERING",
          "no target selected; add `target NAME` to a lowering block or pass --target")
      end
      backend = SDK::BackendRegistry.backend(target)
      unless backend
        raise XenuError.new("E_LOWERING",
          "no backend registered for target #{target.inspect}; known targets: " \
          "#{SDK::BackendRegistry.targets.join(", ")}")
      end

      context = Context.new(options: config)
      content = if stage = options.stage
                  backend.stage(spec, checked, stage, config, context) ||
                    raise XenuError.new("E_STAGE",
                      "backend #{backend.name} has no stage #{stage.inspect}; " \
                      "available: #{(backend.stages + ["emit"]).uniq.join(", ")}")
                else
                  backend.compile(spec, checked, config, context)
                end
      print_diagnostics(context)
      exit 1 if context.failed?

      if options.json
        puts({
          "target"    => backend.name,
          "stage"     => options.stage || "emit",
          "artifacts" => context.artifacts,
          "content"   => content,
        }.to_json)
      elsif options.output
        File.write(options.output.not_nil!, content)
      else
        print content
      end
    end

    private def emulate(argv : Array(String)) : Nil
      options = Options.new
      parser = OptionParser.new
      parser.banner = "usage: xenusynth emulate FILE [--target=NAME]"
      parser.on("-t NAME", "--target=NAME", "backend target") { |value| options.target = value }
      parser.unknown_args { |before, after| options.positional.concat(before); options.positional.concat(after) }
      parser.parse(argv)
      path = options.positional.first? || raise XenuError.new("E_USAGE", "emulate needs an artifact file")
      text = path == "-" ? STDIN.gets_to_end : File.read(path)
      target = options.target || "minirisc"
      backend = SDK::BackendRegistry.backend(target)
      unless backend
        raise XenuError.new("E_LOWERING", "no backend registered for target #{target.inspect}")
      end
      result = backend.execute(text)
      unless result
        raise XenuError.new("E_EMULATE", "target #{backend.name} cannot execute artifacts")
      end
      puts result
    end

    private def describe(argv : Array(String)) : Nil
      json = false
      parser = OptionParser.new
      parser.banner = "usage: xenusynth describe [--json]"
      parser.on("--json", "emit JSON") { json = true }
      parser.parse(argv)

      kinds = Registry.kinds
      if json
        puts({
          "tool"     => "xenusynth",
          "version"  => VERSION,
          "schema"   => SDK::SPEC_SCHEMA,
          "handlers" => kinds,
          "targets"  => SDK::BackendRegistry.targets,
          "backends" => SDK::BackendRegistry.backends.map(&.name).uniq.sort,
          "commands" => ["check", "run", "compile", "build", "execute", "lower", "emulate", "describe"],
        }.to_json)
      else
        puts "xenusynth #{VERSION}"
        puts "spec schema #{SDK::SPEC_SCHEMA}"
        puts "block handlers:"
        kinds.each { |kind| puts "  #{kind}" }
        unless SDK::BackendRegistry.targets.empty?
          puts "backends:"
          SDK::BackendRegistry.backends.map(&.name).uniq.sort.each { |name| puts "  #{name}" }
          puts "targets: " + SDK::BackendRegistry.targets.join(", ")
        end
      end
    end

    private def load_frontend(path : String, semantics : String?,
                              require_execution : Bool) : {Spec, Frontend}
      spec = Reader.read(path)
      context = Context.new
      Registry.validate(spec, context)
      SpecValidator.validate(spec, context, semantics, require_execution)
      AnalyzerRegistry.run(spec, context)
      print_diagnostics(context)
      exit 1 if context.failed?
      {spec, Frontend.new(spec)}
    end

    private def require_path(options : Options) : String
      options.positional.first? || raise XenuError.new("E_USAGE", "a specification path is required")
    end

    private def read_source(options : Options) : String
      if source = options.source
        source
      elsif file = options.source_file
        File.read(file)
      else
        STDIN.gets_to_end
      end
    end

    private def driver_source(manifest : String) : String
      delimiter = "XENUSYNTH_SPEC"
      while manifest.includes?(delimiter)
        delimiter = "#{delimiter}_"
      end
      <<-CRYSTAL
require "./src/xenusynth/api"

MANIFEST = <<-'#{delimiter}'
#{manifest}
#{delimiter}

XenuSynth::Blocks.install!
XenuSynth::Generated.main(MANIFEST, ARGV)
CRYSTAL
    end

    private def print_diagnostics(context : Context) : Nil
      context.diagnostics.each { |diagnostic| STDERR.puts diagnostic }
    end

    private def diagnostics_json(context : Context) : Array(NamedTuple(
      severity: String, code: String, message: String, span: String?))
      context.diagnostics.map do |diagnostic|
        {
          severity: diagnostic.severity.label,
          code:     diagnostic.code,
          message:  diagnostic.message,
          span:     diagnostic.span.try(&.to_s),
        }
      end
    end

    private def help : String
      <<-HELP
xenusynth #{VERSION} - a block-oriented language workbench

usage: xenusynth COMMAND [options]

commands:
  check SPEC.xns       validate the specification
  run SPEC.xns         parse, check, and evaluate source from --source or stdin
  compile SPEC.xns     emit TillyZ textual bytecode
  build SPEC.xns       emit a manifest and a generated Crystal frontend
  execute FILE         run textual bytecode
  lower SPEC.xns       lower source through the plugin compiler backend
  emulate FILE         execute a plugin backend artifact
  describe             list registered block handlers and backends
  version              print the version
HELP
    end

    private class Options
      property source : String?
      property source_file : String?
      property semantics : String?
      property output : String?
      property target : String?
      property stage : String?
      property json : Bool = false
      property positional : Array(String) = [] of String
    end
  end
end
