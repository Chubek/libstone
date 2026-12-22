# TMG in Perl

A portable implementation of the Unix dialect of the TransMoGrifier.
The grammar compiler builds an in-memory syntax tree. The runtime interprets
parsing actions and builds delayed translations. The standalone exporter
packages the compiled tree and runtime into one Perl script.

Requires Perl 5.20+ with core modules. Tested on Perl 5.40.1.
From this directory run

    make test
    printf '2 + 3 * 4\n' | perl bin/tmg examples/postfix.t
    perl bin/tmg --compile examples/postfix.t > postfix.pl
    printf '(2 + 3) * 4\n' | perl postfix.pl

The first translation prints "2 3 4 * +" and the second prints "2 3 + 4 *".
The exported script runs anywhere with Perl, without this directory.

## Command line

    bin/tmg [options] grammar.t [input]

Omit the input path or use - to read stdin. Files are read as bytes.
The first parsing label is the entry point. Success exits 0, a rejected
input exits 1, and grammar or runtime exceptions exit 2. Diagnostics go
to stderr. Explicitly emitted output can survive a later failure.

| Option | Effect |
| --- | --- |
| --check | Check grammar syntax. Names and arity are resolved at runtime. |
| --compile | Write a standalone translator to stdout. Uses default run options. |
| --trace | Trace rule entries and zero-based input offsets to stderr. |
| --start NAME | Select another entry point. |
| --full | Reject remaining bytes. Use eof inside the grammar to check before emitting. |
| --render | Also print the entry rule's returned translation. |
| --steps N | Change the action and rendering budget from 1,000,000. |

## Writing a grammar

Save this as swap.t and try printf 'red:blue' | bin/tmg swap.t

    main: parse(pair);
    pair: word <:> word eof = { 1 < > 2 * };
    word: smark any(letter) string(letter) scopy;
    letter: <<abcdefghijklmnopqrstuvwxyz>>;

The two calls to word deliver text. The translation refers to the latest
delivery as 1 and the previous one as 2. The asterisk adds a newline.
Only parse runs the resulting translation, producing "blue red".

* Use /* ... */ comments, angle brackets for literals and double angle
  brackets for character sets. A set enumerates its characters verbatim.
  Adjacent sets form a union. Prefix ! for the complement. An asterisk
  matches a newline. A literal can start with a greater-than sign.
* Match one character with any(c), zero or more with string(c). Each
  appends to the current string. Literal matches leave it alone. smark
  clears it after skipping ignored bytes. scopy returns a snapshot.
  Other operations include append(<text>), size(n), char(n), ignore(c),
  ignore(0) and the extension eof.
* Separate actions by whitespace. A call needs the opening parenthesis
  immediately after the name. A space before a parenthesis introduces a
  separate grouped rule. Empty parentheses as a group always succeed.
* A vertical bar tries the next alternative only when the first unbranched
  action fails. Group a whole sequence to allow retry after partial success.
  A failed rule rewinds its input. Its current string, assignments, table
  changes and emitted output persist. Ignore settings are dynamically scoped.
* Suffix an action with /label to jump on failure or \label to jump on
  success. The opposite outcome continues the sequence. Labels can fall
  through without a semicolon. goto(label) transfers within the same frame.
  succ and fail give unconditional outcomes.
* proc(x,y:local) names arguments and saves a local. params(2) exposes
  $1 (rightmost) and $2. Parenthesized parsing arguments capture their
  caller's parameters. push(2,x,y) saves two variables until rule return.
* Use = { ... } for delayed translations, or = name for a named template.
  A rule returns its deliveries as a bundle whose latest element is public.
  Reference 1.1 selects the penultimate element inside the latest bundle.
  The suffix .alias names a delivery. Templates can take parameters, e.g.
  wrap: (v){ <[> v <]> }; invoked as = { wrap({ 1 }) }.
  bundle collapses all deliveries, reduce(n) the last n. Use numeric
  references across reductions. emit prints and removes the latest delivery.
  parse(rule) and diag(rule) execute a translation on stdout and stderr.
* Initialize a scalar with n: 0; and calculate with [n++] or test with
  [n<10.?]. Constants in arithmetic and data are octal by default. Append
  a dot for decimal. Infix operators share precedence and associate left to
  right. Use parentheses for grouping. Compound assignment uses [n=+2].
  decimal(n) and octal(n) deliver formatted numbers.
* table(t), enter(t,i), find(t,i), getnam(t,i) and discard(t) manage
  interned strings. Indices start at one. For state-based parsing use
  stack, unstack(n), gotab(state,dest,0,fallback) and accept. Place stack
  at the beginning of a labeled state. See t/examples.t for a small test.

## Examples

    printf 'foo bar foo' | bin/tmg examples/symbols.t
    printf 'aa,bb,cc' | bin/tmg examples/list.t
    printf 'aaabbbccc' | bin/tmg examples/equal.t

The last example recognizes equal counts of a, b and c in order by
passing a growing parsing rule recursively. It requires exact input,
including the absence of a trailing newline.

## Embedding

    use lib 'lib';
    use TMG;
    my $parser = TMG->new('main: smark any(<<xyz>>) scopy;');
    my $r = $parser->run('x', full => 1, render => 1);
    die $r->{error} unless $r->{ok};
    print $r->{output};

Each run starts with independent state. Other result fields are consumed
and diagnostic. Catch compilation and runtime exceptions with Perl eval.

## Compatibility and limits

The reference is M. D. McIlroy's [A Manual for the Tmg Compiler-writing
Language](https://www.tuhs.org/Archive/Distributions/Research/1972_stuff/tmg.pdf).
The equal-count example adapts the method in section 3.5.

This is a portable subset. It omits PDP-11 addresses and dereferencing,
array storage, arithmetic class masks, table-entry memory, machine dumps
and assembly generation. Numbers use Perl arithmetic without 16-bit
wraparound. Keep numeric references and argument ordinals in decimal.
The grammar reader accepts some extensions and does not check every
semantic error before execution. Input, output and tables reside in memory.
Rule depth is limited to 1024 and rendering depth to 2048. Long chains
of nested translations can reach this limit. Prefer parse per record.
The step budget does not limit memory or output size. Run trusted grammars.
