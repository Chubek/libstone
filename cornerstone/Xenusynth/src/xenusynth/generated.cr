module XenuSynth
  # A generated frontend is just a specification manifest plus the public
  # runtime. The build command writes the manifest into a small Crystal
  # driver; the driver can then be compiled anywhere the SDK is available.
  module Generated
    extend self

    def frontend(manifest : String) : Frontend
      Blocks.install!
      Frontend.new(Spec.from_manifest_json(manifest))
    end

    def main(manifest : String, argv : Array(String)) : Nil
      spec = Spec.from_manifest_json(manifest)
      Blocks.install!
      context = Context.new
      Registry.validate(spec, context)
      SpecValidator.validate(spec, context, require_execution: true)
      AnalyzerRegistry.run(spec, context)

      # Build the frontend before dispatching so check/run/compile all see
      # the same grammar/absyn/action diagnostics.
      frontend = begin
        Frontend.new(spec)
      rescue error : XenuError
        context.diagnostics << error.diagnostic
        nil
      end

      print_diagnostics(context)
      exit 1 if context.failed? || frontend.nil?

      frontend = frontend.not_nil!
      command = argv[0]? || "run"
      case command
      when "check"
        puts "ok #{spec.name.empty? ? "profile" : spec.name}"
      when "run", "eval"
        source = source_from(argv[1..])
        puts frontend.evaluate(source, "<generated>").display
      when "compile", "bytecode"
        source = source_from(argv[1..])
        print frontend.compile(source, "<generated>")
      else
        STDERR.puts "usage: <frontend> [check|run|compile] [source-file|-]"
        exit 2
      end
    rescue error : XenuError
      STDERR.puts error.diagnostic
      exit 1
    end

    private def source_from(args : Array(String)) : String
      path = args.first? || "-"
      return STDIN.gets_to_end if path == "-"
      File.read(path)
    rescue error : File::Error
      raise XenuError.new("E_IO", "cannot read source #{path.inspect}: #{error.message}")
    end

    private def print_diagnostics(context : Context) : Nil
      context.diagnostics.each { |diagnostic| STDERR.puts diagnostic }
    end
  end
end
