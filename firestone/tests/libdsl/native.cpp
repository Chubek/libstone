#include "LibDSL.hpp"
#include "mull/native/firestone/Native.hpp"
#include <cassert>
#include <iostream>

struct Width { unsigned bits; };

template <> struct dsl::native::Codec<Width>
{
  static Width read (const dsl::SExpr &x) { return { Codec<unsigned>::read (x) }; }
  static dsl::SExpr write (Width x) { return Codec<unsigned>::write (x.bits); }
};

struct Machine : dsl::DSL<Machine, dsl::LanguageSynthesizer, dsl::FirestonePrimitives>
{
  static void extend_native (dsl::native::Library &lib)
  {
    lib.bind<Width> ("machine.double", [] (Width w) { return Width{ 2 * w.bits }; });
  }
};

template <class Error = std::invalid_argument, class F>
void rejects (F f)
{
  try { f (); }
  catch (const Error &) { return; }
  assert (false);
}

int main ()
{
  mull::Runtime vm;
  assert (vm.run ("return FS:Memory:Align(13, 8);").number () == 16);
  rejects<mull::Error> ([&] {
    vm.extendFirestone ({{ "Extra", {{ "X", 1 }} }, { "Memory", {{ "Align", 2 }} }});
  });
  assert (!vm.get ("FS").object ().contains ("Extra"));
  mull::stdlib::installFirestone (vm);
  assert (vm.run ("return FS:VM:Run(FS:Front:Int(42));").number () == 42);
  mull::Runtime independent;
  assert (!independent.get ("FS").member ("VM").object ().contains ("Run"));

  auto library = Machine::native_library ();
  auto language = Machine::synthesize (std::string_view{ R"(
    (language Machine
      (macro (buffer $bits $count)
        (memory.align (type.array-bytes (machine.double $bits) $count) 8)))
  )" });
  auto layout = library.evaluator ({ "memory.align", "type.array-bytes", "machine.double" });
  assert (layout.evaluate (language.expand ("(buffer 16 3)")).as_syntax ().text == "16");

  auto eval = library.evaluator ();
  auto check = [&] (std::string_view input, std::string_view expected) {
    auto output = eval.evaluate (input).as_syntax ().dump ();
    if (output != expected)
      {
        std::cerr << input << " gave " << output << " instead of " << expected << '\n';
        std::abort ();
      }
  };
  check ("(bignum.gcd -42 56)", "14");
  check ("(bignum.lcm 18446744073709551616 3)", "55340232221128654848");
  check ("(memory.align (type.array-bytes (machine.double 8) 3) 4)", "8");
  check ("(gfx.frame-bytes 3 2 16)", "32");
  check ("(compute.groups (list 12 4 1) (list 3 2 1))", "(4 2 1)");
  check ("(concurrency.try-batch 2 (list 1 2 3))", "((1 2) (3))");
  check ("(intrin.supported \"scalar\")", "true");
  check ("(vm.integer \"*\" 12 3 8)", "36");
  check ("(vm.integer \"+\" 18446744073709551616 1 0)", "18446744073709551617");
  check ("(lr.accepts \"S = 'x' ;\" (quote (x)))", "true");
  check ("(lr.accepts \"S = 'x' ;\" (quote (other)))", "false");
  check ("(front.errors (quote (add \"\" (int 1) (int 2))))", "()");
  check ("(meta.expand (quote ((x 10))) (quote (x y)))", "(\"10\" \"y\")");
  check ("(sema.scope (quote ((a) (a b))) \"a\")", "(1)");
  check ("(object.mro (quote ((A) (B A) (C A) (D B C))) \"D\")", "(\"D\" \"B\" \"C\" \"A\")");
  check ("(ir.topological 3 (quote ((2 1) (1 0))))", "(2 1 0)");
  check ("(cps.same-signature (list 32 8) (list 8 32))", "false");
  check ("(isel.uses (quote (() (0 0) (0 1))))", "(3 1 0)");
  check ("(isched.earliest 3 (quote ((0 1 2) (1 2 4))))", "(0 2 6)");
  check ("(regalloc.intersection 0 3 2 4)", "(2 3)");
  check ("(rewrite.subterm (quote (f (g x))) (list 0))", "(g x)");
  check ("(eqsat.cheapest (quote (add x 0)) (quote x))", "x");
  check ("(trs.replace \"aaaa\" \"aa\" \"a\" 2)", "\"aa\"");
  check ("(synth.productive (quote ((()) ((0 0)) ((2)))))", "(true true false)");

  auto allowed = library.evaluator ({ "memory.align" });
  assert (allowed.evaluate ("(memory.align 7 4)").as_syntax ().text == "8");
  rejects ([&] { allowed.evaluate ("(bignum.gcd 3 4)"); });
  rejects ([&] { library.evaluator ({}).evaluate ("(memory.align 1 1)"); });
  rejects<std::out_of_range> ([&] { library.evaluator ({ "missing" }); });
  rejects ([&] { library.bind ("quote", [] { return true; }); });
  rejects ([&] { library.bind ("memory.align", [] { return true; }); });
  rejects ([&] { eval.evaluate ("(memory.align 1)"); });
  rejects ([&] { eval.evaluate ("(memory.align -1 4)"); });
  rejects ([&] { eval.evaluate ("(memory.align \"2\" 4)"); });
  rejects ([&] { eval.evaluate ("(memory.align (lambda () 1) 4)"); });
  rejects ([&] { eval.evaluate ("(memory.align 2 3)"); });
  rejects ([&] { eval.evaluate ("(isched.earliest 2 (quote ((0 1))))"); });
  rejects<std::length_error> ([&] { eval.evaluate ("(ir.topological 4097 (list))"); });
  rejects<std::out_of_range> ([&] { eval.evaluate ("(synth.productive (quote (((1)))))"); });
  assert (!eval.evaluate ("(front.errors (quote (unknown \"\")))").as_syntax ().items.empty ());
}
