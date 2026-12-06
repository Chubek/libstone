require "./spec_helper"

# End-to-end coverage for the plugin pipeline. These tests deliberately start
# from an .xns file and go through the same public entry points as the CLI:
#
#   Reader -> Frontend#check -> ISel.select -> CtrlFlow.build
#          -> ISched.schedule -> RegAlloc.allocate
#          -> MiniRISC.emit -> MiniRISC.run_assembly
#
# They are independent of the per-plugin unit specs so that a broken pass is
# easiest to localise: a failure here means the assembled pipeline disagrees
# with the reference evaluator or cannot produce runnable MiniRISC.
private def plugin_pipeline_minic_path : String
  File.expand_path("../examples/MiniC.xns", __DIR__)
end

private def plugin_pipeline_minic_ready? : Bool
  path = plugin_pipeline_minic_path
  File.exists?(path) && File.size(path) > 0
end

private def plugin_pipeline_require_minic! : String
  path = plugin_pipeline_minic_path
  unless plugin_pipeline_minic_ready?
    pending!("MiniC profile is missing or empty at #{path}")
  end
  path
end

private def plugin_pipeline_frontend : XenuSynth::Frontend
  XenuSynth::Frontend.new(XenuSynth::Reader.read(plugin_pipeline_require_minic!))
end

# The `// expect: VALUE` line in an example program is the executable oracle
# for that file. Keeping it in the source avoids a second table of expected
# values that can drift.
private def plugin_pipeline_expected(path : String) : String
  File.read_lines(path).each do |line|
    if match = line.match(%r{//\s*expect:\s*(\S+)})
      return match[1]
    end
  end
  raise "missing `// expect: VALUE` comment in #{path}"
end

private def plugin_pipeline_run(source : String,
                                options : Hash(String, String) = {} of String => String)
  frontend = plugin_pipeline_frontend
  checked = frontend.check(source, "<minic>")
  evaluated = XenuSynth::Runtime::Evaluator.new(checked, "<minic>").run.display

  function = XenuSynth::Plugins::ISel.select(checked, options)
  cfg = XenuSynth::Plugins::CtrlFlow.build(function)
  cfg.validate!
  scheduled = XenuSynth::Plugins::ISched.schedule(function, cfg, options)
  allocation = XenuSynth::Plugins::RegAlloc.allocate(
    scheduled, XenuSynth::Plugins::CtrlFlow.build(scheduled), options)
  assembly = XenuSynth::Plugins::MiniRISC.emit(scheduled, allocation)
  vm = XenuSynth::Plugins::MiniRISC.run_assembly(assembly)

  {
    checked:    checked,
    function:   function,
    cfg:        cfg,
    scheduled:  scheduled,
    allocation: allocation,
    assembly:   assembly,
    evaluated:  evaluated,
    vm:         vm,
  }
end

describe "MiniC plugin pipeline (end to end)" do
  it "agrees with the evaluator on the MiniC reference cases" do
    cases = [
      {"int x = 2; x + 3;", "5"},
      {"int n = 0; while (n < 3) { n = n + 1; } n;", "3"},
      {"int s = 0; for (int i = 0; i < 5; i = i + 1) { s = s + i; } s;", "10"},
      {"int x = 0; if (1 < 2) { x = 7; } else { x = 9; } x;", "7"},
      {"bool b = true; b && false;", "false"},
    ]

    cases.each do |source, expected|
      result = plugin_pipeline_run(source)
      result[:evaluated].should eq expected
      result[:vm].should eq expected
    end
  end

  it "agrees with the evaluator on the example programs" do
    files = Dir.glob(File.expand_path("../examples/minic/*.mc", __DIR__)).sort
    plugin_pipeline_require_minic!
    files.empty?.should be_false

    files.each do |path|
      expected = plugin_pipeline_expected(path)
      result = plugin_pipeline_run(File.read(path))
      result[:evaluated].should eq expected
      result[:vm].should eq expected
    end
  end

  it "emits complete assembly and non-empty text for every stage" do
    result = plugin_pipeline_run("int x = 2; x + 3;")

    assembly = result[:assembly]
    assembly.should contain ".function main"
    assembly.should contain ".frame"
    assembly.should contain ".result Int"
    assembly.should contain ".registers"
    assembly.should contain ".scratch"
    assembly.should contain "ret"

    result[:cfg].to_text.should_not be_empty
    XenuSynth::Plugins::IR.dump(result[:function]).should_not be_empty
    XenuSynth::Plugins::IR.dump(result[:scheduled]).should_not be_empty
    result[:allocation].to_text.should_not be_empty
  end

  it "spills under register pressure and still matches the evaluator" do
    source = <<-MINIC
      int a = 1;
      int b = 2;
      int c = 3;
      int d = 4;
      int e = 5;
      (a + b) * (c + d) - (e + a) * (b + c) + (d + e) * (a + c);
      MINIC

    result = plugin_pipeline_run(source, {"registers" => "2", "spills" => "on"})
    result[:evaluated].should eq "27"
    result[:vm].should eq "27"
    result[:allocation].spilled.should_not be_empty
  end

  it "keeps the reference evaluator in charge of immutable errors" do
    frontend = plugin_pipeline_frontend
    error = expect_raises(XenuSynth::XenuError) do
      frontend.check("const int x = 1; x = 2;", "<minic>")
    end
    error.code.should eq "E_IMMUTABLE"
  end
end
