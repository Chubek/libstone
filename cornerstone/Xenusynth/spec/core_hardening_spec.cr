require "./spec_helper"

# A deliberately small profile that can declare a variable without an
# initializer. The shared checker must then prove that no read observes an
# uninitialized slot. The TillyZ profile always initializes its bindings, so
# this grammar keeps the definite-assignment rules testable directly.
private def hardening_spec_text : String
  <<-XNS
  syntax for Hardening
  {
      SPACE[skip] = RE("[ \\t\\r\\n]+")
      IDENTIFIER = RE("[A-Za-z_][A-Za-z0-9_]*")
      INTEGER = RE("[0-9]+")

      program[start] = items:item* EOF => Program($items)

      item
          = d:definition => DefinitionItem($d)
          | s:statement => StatementItem($s)

      definition
          = "var" id:IDENTIFIER "=" e:expression ";"
            => VariableDefinition([Binding(text($id), none, true)], [$e]) at @span
          | "int" id:IDENTIFIER ";"
            => VariableDefinition([Binding(text($id), PrimitiveType(Integer), true)], []) at @span

      statement
          = "if" "(" c:expression ")" yes:block no:else_arm?
            => ConditionalStatement($c, $yes, $no) at @span
          | "while" "(" c:expression ")" body:block
            => LoopStatement(some($c), [], none, $body) at @span
          | id:IDENTIFIER "=" e:expression ";"
            => AssignmentStatement([NamedVariable(text($id)) at span($id)], [$e]) at @span
          | e:expression ";"
            => ExpressionStatement($e) at @span
          | b:block => $b
          | ";" => EmptyStatement at @span

      else_arm = "else" b:block => $b
      block = "{" items:blockitem* "}" => BlockStatement($items) at @span
      blockitem
          = d:definition => DefinitionStatement($d) at @span
          | s:statement => $s

      expression = e:conjunction => $e
      conjunction = lhs:comparison tail:and_tail*
          => fold_left(LogicalExpression, $lhs, $tail)
      and_tail = "&&" e:comparison => pair(And, $e)
      comparison = lhs:sum tail:eq_tail? => compare_one($lhs, $tail)
      eq_tail = "==" e:sum => pair(Equal, $e)
      sum = lhs:primary tail:sum_tail*
          => fold_left(BinaryExpression, $lhs, $tail)
      sum_tail = "+" e:primary => pair(Add, $e)
      primary
          = n:INTEGER => LiteralExpression(IntegerLiteral(text($n))) at @span
          | "true" => LiteralExpression(BooleanLiteral(true)) at @span
          | "false" => LiteralExpression(BooleanLiteral(false)) at @span
          | id:IDENTIFIER
            => VariableExpression(NamedVariable(text($id)) at span($id)) at @span
          | "(" e:expression ")" => $e
  }

  absyn for Hardening
  {
      program = Program(item* items)
      item = DefinitionItem(definition defn) | StatementItem(statement stmt)
      definition = VariableDefinition(binding+ bindings, expression* initializers)
      binding = (identifier name, datatype? ty, bool mutable)
      datatype = PrimitiveType(primitive ty)
      primitive = Integer | Boolean
      statement
          = ConditionalStatement(expression cond,
                                 statement true_arm,
                                 statement? false_arm)
          | LoopStatement(expression? start_cond,
                          expression* term_cond,
                          statement? loopback_stmt,
                          statement blk)
          | AssignmentStatement(variable+ lhs, expression+ rhs)
          | ExpressionStatement(expression expr)
          | BlockStatement(statement* stmts)
          | DefinitionStatement(definition def)
          | EmptyStatement
      expression
          = LiteralExpression(literal value)
          | VariableExpression(variable var)
          | LogicalExpression(logicalop op, expression lhs, expression rhs)
          | BinaryExpression(binaryop op, expression lhs, expression rhs)
          | ComparisonExpression(expression lhs, cmpop+ ops, expression+ rhs)
      logicalop = And | Or
      binaryop = Add
      cmpop = Equal
      literal = IntegerLiteral(string value) | BooleanLiteral(bool value)
      variable = NamedVariable(identifier name)
  }
  XNS
end

private def hardening_frontend : XenuSynth::Frontend
  XenuSynth::Frontend.new(XenuSynth::Reader.read_text(hardening_spec_text, "hardening.xns"))
end

private def hardening_error(source : String) : XenuSynth::XenuError
  expect_raises(XenuSynth::XenuError) do
    hardening_frontend.check(source, "<hardening>")
  end
end

private def hardening_value(source : String) : String
  hardening_frontend.evaluate(source, "<hardening>").display
end

private def hardening_tillyz : XenuSynth::Frontend
  path = File.expand_path("../examples/TillyZ.xns", __DIR__)
  XenuSynth::Frontend.new(XenuSynth::Reader.read(path))
end

private def hardening_action_code(production_action : String) : String
  text = <<-XNS
  syntax for Bad
  {
      SPACE[skip] = RE("[ \\t\\r\\n]+")
      INTEGER = RE("[0-9]+")
      program[start] = n:INTEGER EOF => #{production_action}
  }
  absyn for Bad
  {
      program = Program(item* items)
      item = Item
  }
  XNS
  expect_raises(XenuSynth::XenuError) do
    XenuSynth::Frontend.new(XenuSynth::Reader.read_text(text, "bad.xns"))
  end.code
end

describe "core hardening: definite assignment" do
  it "rejects a read before an initializing assignment" do
    hardening_error("int x; x;").code.should eq "E_UNINITIALIZED"
    hardening_error("int x; x = x + 1;").code.should eq "E_UNINITIALIZED"
  end

  it "accepts a read after an assignment and records the slot" do
    hardening_value("int x; x = 1; x + 1;").should eq "2"
    hardening_value("int x; x = 3; if (true) { x = x + 1; } x;").should eq "4"
  end

  it "requires both arms of an if to assign" do
    hardening_value("int x; if (true) { x = 1; } else { x = 2; } x;").should eq "1"
    hardening_error("int x; if (false) { x = 1; } x;").code.should eq "E_UNINITIALIZED"
  end

  it "does not credit loop-body assignments after the loop" do
    hardening_error("int x; while (false) { x = 1; } x;").code.should eq "E_UNINITIALIZED"
    hardening_value("int x; x = 1; while (x == 1) { x = 2; } x;").should eq "2"
  end

  it "keeps declaration-only definitions working in the bytecode backend" do
    frontend = hardening_frontend
    bytecode = frontend.compile("int x; x = 1; x;", "<hardening>")
    program = XenuSynth::Runtime::BytecodeProgram.parse(bytecode)
    program.run.display.should eq "1"
  end
end

describe "core hardening: type diagnostics" do
  it "points E_TYPE at the offending operand" do
    error = expect_raises(XenuSynth::XenuError) do
      hardening_tillyz.check("1 + true;", "<source>")
    end
    error.code.should eq "E_TYPE"
    error.span.not_nil!.start_line.should eq 1
    error.span.not_nil!.start_column.should eq 5
  end
end

describe "core hardening: bytecode verifier" do
  it "rejects duplicate labels" do
    text = "tillyz-stack 1\nslots 0\ncode\nL0:\nL0:\n  HALT\nspans\n"
    expect_raises(XenuSynth::XenuError, /duplicate label/) do
      XenuSynth::Runtime::BytecodeProgram.parse(text)
    end
  end

  it "checks branch targets and slots even in unreachable code" do
    bad_branch = "tillyz-stack 1\nslots 0\ncode\n  HALT\n  JUMP missing\nspans\n"
    expect_raises(XenuSynth::XenuError, /unknown label/) do
      XenuSynth::Runtime::BytecodeProgram.parse(bad_branch)
    end

    bad_slot = "tillyz-stack 1\nslots 1\ncode\n  HALT\n  LOAD -1\nspans\n"
    expect_raises(XenuSynth::XenuError, /invalid slot/) do
      XenuSynth::Runtime::BytecodeProgram.parse(bad_slot)
    end
  end

  it "rejects branch targets past the end of the code" do
    text = "tillyz-stack 1\nslots 0\ncode\n  JUMP end\nend:\nspans\n"
    expect_raises(XenuSynth::XenuError, /past the end/) do
      XenuSynth::Runtime::BytecodeProgram.parse(text)
    end
  end

  it "rejects malformed and out-of-range span entries" do
    malformed = "tillyz-stack 1\nslots 0\ncode\n  HALT\nspans\n0 not-a-span\n"
    expect_raises(XenuSynth::XenuError, /bad span/) do
      XenuSynth::Runtime::BytecodeProgram.parse(malformed)
    end

    missing = "tillyz-stack 1\nslots 0\ncode\n  HALT\nspans\n9 <spec>:1:1-1:2\n"
    expect_raises(XenuSynth::XenuError, /missing instruction/) do
      XenuSynth::Runtime::BytecodeProgram.parse(missing)
    end
  end

  it "still parses point spans emitted by a node location" do
    text = "tillyz-stack 1\nslots 0\ncode\n  HALT\nspans\n0 <spec>:2:3\n"
    program = XenuSynth::Runtime::BytecodeProgram.parse(text)
    program.spans[0].start_line.should eq 2
    program.spans[0].start_column.should eq 3
  end

  it "keeps HALT stack discipline" do
    bad_halt = "tillyz-stack 1\nslots 0\ncode\n  PUSH_INT 1\n  HALT\nspans\n"
    expect_raises(XenuSynth::XenuError, /HALT/) do
      XenuSynth::Runtime::BytecodeProgram.parse(bad_halt)
    end
  end
end

describe "core hardening: meta readers" do
  it "checks helper arity" do
    hardening_action_code("pair($n)").should eq "E_ACTION_ARITY"
    hardening_action_code("compare_one($n)").should eq "E_ACTION_ARITY"
    hardening_action_code("text()").should eq "E_ACTION_ARITY"
  end

  it "rejects a syntactically malformed action" do
    hardening_action_code("Program(").should eq "E_ACTION"
  end

  it "rejects unknown constructors, unbound variables, and unknown fields" do
    hardening_action_code("Nope([$n])").should eq "E_ACTION_CONSTRUCTOR"
    hardening_action_code("Program([$other])").should eq "E_ACTION_BINDING"
    hardening_action_code("Program([$n]).missing").should eq "E_ACTION_FIELD"
  end

  it "rejects duplicate rules and duplicate constructors" do
    duplicate_rule = <<-XNS
    syntax for Bad
    {
        SPACE[skip] = RE("[ \\t\\r\\n]+")
        A = "a"
        A = "b"
    }
    XNS
    spec = XenuSynth::Reader.read_text(duplicate_rule, "dup.xns")
    error = expect_raises(XenuSynth::XenuError, /duplicate rule/) do
      XenuSynth::Meta::GrammarReader.parse(spec.require_block("syntax"))
    end
    error.code.should eq "E_SYNTAX_BLOCK"

    duplicate_constructor = <<-XNS
    absyn for Bad
    {
        t = A | A
    }
    XNS
    spec = XenuSynth::Reader.read_text(duplicate_constructor, "dup.xns")
    error = expect_raises(XenuSynth::XenuError, /duplicate constructor/) do
      XenuSynth::Meta::SchemaReader.parse(spec.require_block("absyn"))
    end
    error.code.should eq "E_ABSYN_BLOCK"
  end

  it "rejects left recursion while reading the grammar" do
    text = <<-XNS
    syntax for Bad
    {
        SPACE[skip] = RE("[ \\t\\r\\n]+")
        INTEGER = RE("[0-9]+")
        expr[start] = e:expr "+" n:INTEGER => $e | n:INTEGER => $n
    }
    XNS
    spec = XenuSynth::Reader.read_text(text, "left.xns")
    error = expect_raises(XenuSynth::XenuError, /left recursion/) do
      XenuSynth::Meta::GrammarReader.parse(spec.require_block("syntax"))
    end
    error.code.should eq "E_LEFT_RECURSION"
  end
end

describe "core hardening: lexer and parser" do
  it "commits to a delimited token even when its opener is also a literal" do
    text = <<-XNS
    syntax for Delim
    {
        SPACE[skip] = RE("[ \\t\\r\\n]+")
        BLOCK = delimited("/*", "*/", nonnested, E_UNTERMINATED_COMMENT)
        start[start] = "/" EOF => Program([])
    }
    XNS
    spec = XenuSynth::Reader.read_text(text, "delim.xns")
    grammar = XenuSynth::Meta::GrammarReader.parse(spec.require_block("syntax"))
    expect_raises(XenuSynth::XenuError, /unterminated/) do
      XenuSynth::Runtime::Lexer.new("/* open", grammar, "delim.xns").tokenize
    end
  end

  it "reports the furthest failing token, not the production start" do
    error = expect_raises(XenuSynth::XenuError) do
      hardening_tillyz.parse("let x = ;", "<source>")
    end
    error.code.should eq "E_PARSE"
    error.span.not_nil!.start_line.should eq 1
    # The semicolon is the furthest token the expression parser could not use.
    error.span.not_nil!.start_column.should eq 9
  end
end

describe "core hardening: generated frontend" do
  it "round-trips a manifest and keeps check/run/compile available" do
    path = File.expand_path("../examples/TillyZ.xns", __DIR__)
    spec = XenuSynth::Reader.read(path)
    frontend = XenuSynth::Generated.frontend(spec.to_manifest_json)
    frontend.evaluate("let x = 2; x + 3;", "<generated>").display.should eq "5"
    frontend.compile("let x = 2; x + 3;", "<generated>").should contain "HALT"
  end
end
