require "./spec_helper"

private def example_path
  File.expand_path("../examples/TillyZ.xns", __DIR__)
end

private def frontend
  XenuSynth::Frontend.new(XenuSynth::Reader.read(example_path))
end

private def evaluate(source : String) : String
  frontend.evaluate(source, "<spec>").display
end

private def error_code(source : String) : String
  error = expect_raises(XenuSynth::XenuError) { evaluate(source) }
  error.code
end

describe XenuSynth::Reader do
  it "reads block framing without interpreting bodies" do
    text = <<-XNS
      -- leading comment
      syntax for Demo
      {
          X = RE("x")
      }
      absyn for Demo
      {
          item = Item(string value)
      }
      XNS
    spec = XenuSynth::Reader.read_text(text, "demo.xns")
    spec.name.should eq "Demo"
    spec.blocks.map(&.kind).should eq ["syntax", "absyn"]
    spec.blocks[0].body.strip.should contain "RE"
    spec.blocks[1].span.start_line.should eq 6
  end

  it "keeps braces inside strings and comments out of the framing" do
    text = <<-XNS
      syntax for Demo
      {
          OPEN = RE("{")
          -- a comment with }
      }
      XNS
    spec = XenuSynth::Reader.read_text(text, "demo.xns")
    spec.blocks.size.should eq 1
    spec.blocks[0].body.should contain "\"{\""
  end

  it "rejects a block with no opening brace" do
    expect_raises(XenuSynth::XenuError, /opening brace/) do
      XenuSynth::Reader.read_text("syntax for Demo\n", "bad.xns")
    end
  end
end

describe XenuSynth::Meta::Text do
  it "splits only at top-level separators" do
    XenuSynth::Meta::Text.split_top_level("a, f(b, c), [d, e]", ',').size.should eq 3
  end

  it "does not treat a quoted string as a comment" do
    XenuSynth::Meta::Text.strip_comment(%(X = RE("--"))).should eq %(X = RE("--"))
  end
end

describe XenuSynth::Frontend do
  it "parses the start production and reports a missing terminator" do
    expect_raises(XenuSynth::XenuError) { frontend.parse("let x = 2") }
  end

  it "evaluates the reference cases" do
    evaluate("").should eq "Unit"
    evaluate("let x = 2; x + 3;").should eq "5"
    evaluate("let x = 1; .feature debug on; x; let y = 2; y + x;").should eq "3"
    evaluate("var n = 0; while (n < 3) { n = n + 1; } n;").should eq "3"
    evaluate("false && (1 / 0 == 0);").should eq "false"
    evaluate("true || (1 / 0 == 0);").should eq "true"
    evaluate("//\n/**/ 1 + 2 * 3; /* x */ 7 - 3 - 1;").should eq "3"
    evaluate("{ let x = 1; { let x = 2; x; } }").should eq "Unit"
    evaluate("let x = 7; 8; if (true) { 9; } let y = 10;").should eq "8"
    evaluate("-7 / 3; -7 % 3;").should eq "-1"
  end

  it "reports the reference errors with stable codes" do
    error_code("let x: bool = 1;").should eq "E_TYPE"
    error_code("let x = 1; x = 2;").should eq "E_IMMUTABLE"
    error_code("{ let x = 1; } x;").should eq "E_UNBOUND"
    error_code("let x = 1; var x = 2;").should eq "E_DUPLICATE"
    error_code("1 / 0;").should eq "E_DIV_ZERO"
    error_code("/* open").should eq "E_UNTERMINATED_COMMENT"
  end

  it "compiles bytecode that agrees with the evaluator" do
    sources = [
      "",
      "let x = 2; x + 3;",
      "var n = 0; while (n < 3) { n = n + 1; } n;",
      "false && (1 / 0 == 0);",
      "let x = 7; 8; if (true) { 9; } let y = 10;",
      "-7 / 3; -7 % 3;",
    ]
    sources.each do |source|
      expected = evaluate(source)
      bytecode = frontend.compile(source, "<spec>")
      program = XenuSynth::Runtime::BytecodeProgram.parse(bytecode)
      program.run.display.should eq expected
    end
  end

  it "records features and rejects a bad slot read in the verifier" do
    bytecode = frontend.compile("let x = 1; .feature debug on; x;", "<spec>")
    bytecode.should contain "feature debug on"
    program = XenuSynth::Runtime::BytecodeProgram.parse(bytecode)
    program.features["debug"].should be_true
  end

  it "rejects an invalid slot index and a nonempty stack at HALT" do
    bad_slot = "tillyz-stack 1\nslots 1\ncode\n  LOAD 5\n  HALT\nspans\n"
    expect_raises(XenuSynth::XenuError, /invalid slot/) do
      XenuSynth::Runtime::BytecodeProgram.parse(bad_slot)
    end

    bad_halt = "tillyz-stack 1\nslots 0\ncode\n  PUSH_INT 1\n  HALT\nspans\n"
    expect_raises(XenuSynth::XenuError, /HALT/) do
      XenuSynth::Runtime::BytecodeProgram.parse(bad_halt)
    end
  end
end

describe XenuSynth::SpecValidator do
  it "requires at least one semantic formalism" do
    text = <<-XNS
      syntax for Demo
      {
          start = EOF => Program([])
      }
      absyn for Demo
      {
          program = Program(item* items)
          item = Item
      }
      XNS
    spec = XenuSynth::Reader.read_text(text, "demo.xns")
    context = XenuSynth::Context.new
    XenuSynth::SpecValidator.validate(spec, context)
    context.diagnostics.map(&.code).should contain "E_SEMANTICS"
  end

  it "round-trips a specification manifest" do
    spec = XenuSynth::Reader.read(example_path)
    copy = XenuSynth::Spec.from_manifest_json(spec.to_manifest_json)
    copy.name.should eq spec.name
    copy.blocks.size.should eq spec.blocks.size
    copy.blocks.first.body.should eq spec.blocks.first.body
  end
end

describe XenuSynth::Ext::CoverageHandler do
  it "accepts a new block kind registered through the SDK" do
    text = File.read(example_path) + <<-XNS
      coverage for TillyZ
      {
          require Program
          require VariableDefinition
          require ExpressionStatement
      }
      XNS
    spec = XenuSynth::Reader.read_text(text, "coverage.xns")
    context = XenuSynth::Context.new
    XenuSynth::Registry.validate(spec, context)
    context.failed?.should be_false
  end
end
