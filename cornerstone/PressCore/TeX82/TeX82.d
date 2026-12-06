/**
 * TeX82.d -- Knuth's TeX82 typesetter, ported to D.
 *
 * This is a working, readable port of the program in `TeXSource/TeX.p`, the
 * tangled Pascal-H source of TeX82 (version 3.141592653).  It is not a
 * line-for-line transliteration: Pascal's memory model, Pascal's file model
 * and Pascal's non-local `goto` have been replaced by D idioms, while the
 * algorithms, the section numbers of `tex.web` and the module names are
 * preserved.
 *
 * Build:
 *
 *     dmd -O TeX82/TeX82.d -of=tex82d
 *
 * Run:
 *
 *     ./tex82d '&plain' document.tex                # use a dumped format
 *     ./tex82d '\input PlainTeX \dump' </dev/null   # bootstrap plain TeX
 *     ./tex82d                                      # read from the terminal
 *
 * The program is INITEX.  Words on the command line are handed to TeX as the
 * first line typed at its `**` prompt, so `./tex82d document.tex` and
 * `./tex82d '\relax\end'` both work.  `-ini` is accepted and ignored, and
 * `-interaction=batchmode` (or `nonstopmode`, `scrollmode`, `errorstopmode`)
 * selects the interaction mode, as in web2c.  Input files are searched
 * through TEXINPUTS, fonts through TEXFONTS, format files through TEXFORMATS
 * and the string pool through TEXPOOL; a leading `.` or an empty path element
 * means the current directory.  The string pool of `TeXSource/TeX.pool` is
 * also compiled in, so INITEX works without an installed pool file.
 *
 * Module order:
 *
 *   1. Pascal types            -- §11..§101
 *   2. Pascal I/O emulation    -- alphafile / bytefile / wordfile (§25, §31)
 *   3. Constants and eqtb map  -- §11, §220..§232
 *   4. Global variables        -- §13..§1330
 *   5. Runtime support         -- the few things Pascal did for free
 *   6. The modules of TeX82    -- in the order of `TeX.p`, each preceded by
 *                                 a comment giving its `tex.web` section and
 *                                 its line in `TeX.p`
 *   7. Hand-written file, terminal and main code, then the string pool
 *
 * Memory model.  A TeX memory word packs four quarterwords into four bytes.
 * Pascal's variant record is a D `union` (`memoryword`) with a 32-bit integer
 * view (`ival`), a glue-ratio view (`gr`), and the two structured views
 * (`hh`, `qqqq`).  The Pascal field `int` is called `ival` here because `int`
 * is a D keyword; the rename is the only name change in the data model.
 * `scaled` is a 32-bit signed integer (D's `int`): TeX depends on 32-bit
 * wrapping arithmetic.  `halfword`, `quarterword`, `glueord` and the other
 * Pascal subranges are plain `int` except inside `memoryword`, where the exact
 * 16/8-bit widths matter for packing.
 *
 * Two deliberate differences from TeX Live's binary: the transcript uses the
 * constants of the source (`error_line` = 72, `half_error_line` = 42; TeX
 * Live is configured with 79/50), and file names are searched with the small
 * path resolver in section 2 rather than with kpathsea.
 */
module TeX82;

import core.stdc.stdio : FILE, EOF, stdin, stdout, stderr, fopen, fclose,
    fgetc, fputc, fputs, fflush, fread, fwrite, tmpfile, rewind;
import core.stdc.string : memcpy, memset;
import core.stdc.stdlib : exit, getenv, malloc, free;
import core.stdc.time : time, localtime, tm;
import std.algorithm : canFind, endsWith, startsWith;
import std.array : split;
import std.conv : to;
import std.math : abs, round;
import std.string : fromStringz, toStringz;

// ───────────────────────────────────────────────────────────────────────────
// 1. Pascal types  (§11..§101; TeX.p:2..23)
// ───────────────────────────────────────────────────────────────────────────

/// Pascal `char` values are just bytes in TeX's world.
alias ASCIIcode = int;          ///< 0..255
alias eightbits = int;          ///< 0..255
alias packedASCIIcode = int;    ///< 0..255, a pool character
alias poolpointer = int;        ///< 0..poolsize
alias strnumber = int;          ///< 0..maxstrings
alias scaled = int;             ///< 32-bit signed; wrapping arithmetic matters
alias nonnegativeinteger = int;
alias smallnumber = int;        ///< 0..63
alias glueratio = double;       ///< Pascal `real`
alias quarterword = int;        ///< semantic range 0..255 (packed in memoryword)
alias halfword = int;           ///< semantic range 0..65535
alias glueord = int;            ///< 0..3
alias groupcode = int;          ///< 0..16
alias internalfontnumber = int; ///< 0..fontmax
alias fontindex = int;          ///< 0..fontmemsize
alias dviindex = int;
alias triepointer = int;        ///< 0..triesize
alias hyphpointer = int;        ///< 0..307

/// Pascal `fourquarters`: the four bytes of a memory word.
struct fourquarters
{
    ubyte b0, b1, b2, b3;
}

/**
 * Pascal `twohalves`: `rh` is a halfword, and the variant part holds either
 * `lh` (a halfword) or two quarterwords `b0`, `b1`.  In TeX's packed layout
 * that is four bytes: rh in bytes 0-1, lh/b0/b1 in bytes 2-3, so a memory
 * word can be read as `hh` or as `qqqq` interchangeably.
 *
 * `b0` and `b1` are accessors into `lh` because D has no anonymous struct
 * members; `b0` is the first byte of the pair.
 */
struct twohalves
{
    ushort rh;      ///< bytes 0,1
    ushort lh;      ///< bytes 2,3 (the variant part)

    @property int b0() const { return lh & 0xFF; }
    @property void b0(int value) { lh = cast(ushort)((lh & 0xFF00) | (value & 0xFF)); }
    @property int b1() const { return lh >> 8; }
    @property void b1(int value) { lh = cast(ushort)((lh & 0x00FF) | ((value & 0xFF) << 8)); }
}

/// A TeX memory word (§113).  Pascal's variant record.
union memoryword
{
    int ival;           ///< Pascal `int` (renamed: `int` is a D keyword)
    double gr;          ///< Pascal `gr`, a glue ratio
    twohalves hh;       ///< two halves
    fourquarters qqqq;  ///< four quarters
}

/**
 * The `gr` variant of a TeX memory word, as seen by the code that inspects
 * the *bits* of a glue ratio.
 *
 * Every variant of |memoryword| -- `int`, `hh`, `qqqq` -- is 32 bits, so the
 * word is 32 bits and Pascal's |real|, the type of |gr|, is single
 * precision.  `show_node_list` uses the |int| variant of the same word as a
 * cheap test for "this ratio is too small to print", so the ratio must be
 * rounded to 32 bits before its bits are read.  Reading the low half of a
 * `double` is *not* the same thing: for an exact ratio such as 10.0 those
 * bits are zero and TeX would print `??` instead of `10.0fil`.
 *
 * Arithmetic keeps using `double` (see `memoryword.gr`); only this test
 * reinterpretation is at single precision.
 */
int glueRatioBits(double ratio)
{
    float single = cast(float) ratio;
    int bits;
    memcpy(&bits, &single, 4);
    return bits;
}

/// Nesting record, Pascal `liststaterecord` (§212).
struct ListState
{
    int modefield;
    int headfield, tailfield;
    int pgfield, mlfield;
    memoryword auxfield;
}

/// Input state, Pascal `instaterecord` (§300).
struct InState
{
    int statefield, indexfield;
    int startfield, locfield, limitfield, namefield;
}

// ───────────────────────────────────────────────────────────────────────────
// 2. Pascal I/O emulation  (§25, §31)
// ───────────────────────────────────────────────────────────────────────────
//
// Pascal's `file of char` is a stream with a one-character lookahead: after
// `reset(f)`, `f^` is the first character; `get(f)` advances; `eoln(f)` is
// true when `f^` is a line terminator (or the file is exhausted).  TeX uses
// exactly that model, so instead of sprinkling std.stdio calls through the
// code we keep three tiny wrappers and a set of Pascal-named helpers
// (`reset_`, `get_`, `eoln_`, ...).  They are overloaded on the wrapper
// type, which is how the original Pascal compiler resolved them.

/// Pascal `alphafile` = `packed file of char`.
struct TextFile
{
    FILE* handle;
    int current;        ///< `f^`, the character under the cursor
    int status;         ///< Pascal `ioresult`: 0 means success
    bool atEof;
    bool atEoln;
    bool syntheticEoln; ///< terminal file: the first `readln` is a no-op
    bool skipLf;        ///< a CR was seen; swallow a following LF

    /// Read the next character into `current` and update the flags.
    void prime()
    {
        if (handle is null) return;
        int c = fgetc(handle);
        if (skipLf && c == '\n') c = fgetc(handle);
        skipLf = false;
        if (c == '\r') { skipLf = true; c = '\n'; }
        atEof = c == EOF;
        current = atEof ? ' ' : c;
        atEoln = atEof || current == '\n';
    }

    void openRead(const(char)[] name)
    {
        string path = resolveName(name, true);
        handle = fopen(toStringz(path), "r");
        if (handle is null && path.canFind("TEX.POOL"))
        {
            // TeX's pool is normally compiled in; fall back to ours.
            handle = tmpfile();
            if (handle !is null)
            {
                fwrite(embeddedPool.ptr, 1, embeddedPool.length, handle);
                rewind(handle);
            }
        }
        status = handle is null ? 1 : 0;
        if (handle is null) { atEof = atEoln = true; }
        else prime();
    }

    void openWrite(const(char)[] name)
    {
        if (name.length >= 4 && name[0 .. 4] == "TTY:")
            handle = stdout;
        else
            handle = fopen(toStringz(resolveName(name, false)), "w");
        status = handle is null ? 1 : 0;
    }

    /// Open the terminal (`TTY:`), replaying command-line arguments if any.
    void openTerminal()
    {
        if (commandArguments.length > 1)
        {
            handle = tmpfile();
            if (handle !is null)
            {
                foreach (i, argument; commandArguments[1 .. $])
                {
                    if (i) fputc(' ', handle);
                    fputs(toStringz(argument), handle);
                }
                fputc('\n', handle);
                rewind(handle);
            }
        }
        else
            handle = stdin;
        current = '\n';
        atEoln = true;
        syntheticEoln = true;
        status = 0;
    }

    void get() { if (handle !is null) prime(); }

    void put(int c) { if (handle !is null) fputc(c & 0xFF, handle); }

    void writeStr(const(char)[] s)
    {
        if (handle is null) return;
        fwrite(s.ptr, 1, s.length, handle);
    }

    void newline() { if (handle !is null) fputc('\n', handle); }
    void flush() { if (handle !is null) fflush(handle); }

    void close()
    {
        if (handle !is null && handle != stdin && handle != stdout && handle != stderr)
            fclose(handle);
        handle = null;
    }

    /// Pascal `readln`: skip to the end of the current line.
    void readln()
    {
        if (syntheticEoln) { syntheticEoln = false; return; }
        while (!atEof && !atEoln) get();
        if (!atEof)
        {
            bool wasCr = skipLf;
            get();
            if (!wasCr && skipLf) { /* the CR was consumed by prime() */ }
        }
    }

    bool eof() const { return atEof; }
    bool eoln() const { return atEoln; }
}

/// Pascal `bytefile` = `packed file of eightbits` (TFM files).
struct ByteFile
{
    FILE* handle;
    int current;
    int status;
    bool atEof;

    void prime()
    {
        int c = fgetc(handle);
        atEof = c == EOF;
        current = atEof ? 0 : c;
    }

    void openRead(const(char)[] name)
    {
        handle = fopen(toStringz(resolveName(name, true)), "rb");
        status = handle is null ? 1 : 0;
        if (handle is null) atEof = true; else prime();
    }

    void openWrite(const(char)[] name)
    {
        handle = fopen(toStringz(resolveName(name, false)), "wb");
        status = handle is null ? 1 : 0;
    }

    void get() { if (handle !is null) prime(); }
    void put(int c) { if (handle !is null) fputc(c & 0xFF, handle); }
    void close() { if (handle !is null) fclose(handle); handle = null; }
    bool eof() const { return atEof; }
}

/// Pascal `wordfile` = `file of memoryword` (format dumps).
struct WordFile
{
    FILE* handle;
    memoryword current;
    int status;
    bool atEof;

    void prime()
    {
        atEof = fread(&current, memoryword.sizeof, 1, handle) != 1;
    }

    void openRead(const(char)[] name)
    {
        handle = fopen(toStringz(resolveName(name, true)), "rb");
        status = handle is null ? 1 : 0;
        if (handle is null) atEof = true; else prime();
    }

    void openWrite(const(char)[] name)
    {
        handle = fopen(toStringz(resolveName(name, false)), "wb");
        status = handle is null ? 1 : 0;
    }

    void get() { if (handle !is null) prime(); }
    void putWord()
    {
        if (handle !is null && fwrite(&current, memoryword.sizeof, 1, handle) != 1)
            status = 1;
    }
    void close() { if (handle !is null) fclose(handle); handle = null; }
    bool eof() const { return atEof; }
}

// The Pascal-named helpers.  Each one is overloaded on the file wrapper
// type, exactly as the Pascal compiler did implicitly.

void reset_(ref TextFile f, const(char)[] name, const(char)[] options = null)
{
    if (name.length >= 4 && name[0 .. 4] == "TTY:") f.openTerminal();
    else f.openRead(name);
}
void reset_(ref ByteFile f, const(char)[] name, const(char)[] options = null) { f.openRead(name); }
void reset_(ref WordFile f, const(char)[] name, const(char)[] options = null) { f.openRead(name); }

void rewrite_(ref TextFile f, const(char)[] name, const(char)[] options = null) { f.openWrite(name); }
void rewrite_(ref ByteFile f, const(char)[] name, const(char)[] options = null) { f.openWrite(name); }
void rewrite_(ref WordFile f, const(char)[] name, const(char)[] options = null) { f.openWrite(name); }

int erstat(ref TextFile f) { return f.status; }
int erstat(ref ByteFile f) { return f.status; }
int erstat(ref WordFile f) { return f.status; }

void get_(ref TextFile f) { f.get(); }
void get_(ref ByteFile f) { f.get(); }
void get_(ref WordFile f) { f.get(); }

void put_(ref WordFile f) { f.putWord(); }

bool eof_(ref TextFile f) { return f.eof(); }
bool eof_(ref ByteFile f) { return f.eof(); }
bool eof_(ref WordFile f) { return f.eof(); }

bool eoln_(ref TextFile f) { return f.eoln(); }

void readln_(ref TextFile f) { f.readln(); }
void close_(ref TextFile f) { f.close(); }
void close_(ref ByteFile f) { f.close(); }
void close_(ref WordFile f) { f.close(); }

/// Pascal `break(f)`: flush the file's output buffer.
void break_(ref TextFile f) { f.flush(); }
/// `breakin` would enter the interactive debugger; TeX82 keeps it a no-op.
void breakin(ref TextFile f, bool useEoln) { }

/// Pascal `write(f, x)` for the three kinds of value TeX writes.
void write_(ref ByteFile f, int value) { f.put(value); }
void write_(ref TextFile f, const(char)[] s) { f.writeStr(s); }
void write_(ref TextFile f, char c) { f.put(c); }
void write_(ref TextFile f, int value) { f.writeStr(to!string(value)); }

/// Pascal `write(f, x:width)`.
void write_(ref TextFile f, int value, int width)
{
    auto s = to!string(value);
    while (s.length < width) s = " " ~ s;
    f.writeStr(s);
}

/// Pascal `writeln(f)`.
void writeln_(ref TextFile f) { f.newline(); }
/// Pascal `writeln(f, ...)` for the value combinations TeX uses.
void writeln_(ref TextFile f, const(char)[] s) { f.writeStr(s); f.newline(); }
void writeln_(ref TextFile f, const(char)[] a, const(char)[] b)
{
    f.writeStr(a); f.writeStr(b); f.newline();
}
void writeln_(ref TextFile f, const(char)[] a, const(char)[] b, int value)
{
    f.writeStr(a); f.writeStr(b); f.writeStr(to!string(value)); f.newline();
}

// ───────────────────────────────────────────────────────────────────────────
// 3. Constants  (§11 and the region layout of eqtb, §220..§232)
// ───────────────────────────────────────────────────────────────────────────

enum memmax = 30000;
enum memmin = 0;
enum bufsize = 500;
enum errorline = 72;
enum halferrorline = 42;
enum maxprintline = 79;
enum stacksize = 200;
enum maxinopen = 6;
enum fontmax = 75;
enum fontmemsize = 20000;
enum paramsize = 60;
enum nestsize = 40;
enum maxstrings = 3000;
enum stringvacancies = 8000;
enum poolsize = 32000;
enum savesize = 600;
enum triesize = 8000;
enum trieopsize = 500;
enum dvibufsize = 800;
enum filenamesize = 40;

enum poolname = "TeXformats:TEX.POOL";

// Well-known memory locations (§116).
enum memTop = memmax;                  ///< 30000, end of memory
enum contributionHead = memmax - 1;    ///< 29999
enum pageHead = memmax - 2;            ///< 29998
enum tempHead = memmax - 3;            ///< 29997, "to be read again"
enum holdHead = memmax - 4;            ///< 29996
enum adjustHead = memmax - 5;          ///< 29995

// The regions of `eqtb` (§220..§232), in address order.  A reader should
// never have to decode a bare eqtb subscript: the modules below use these
// names.  The map is given in full, including the bases that are only needed
// to see where one region ends and the next begins.
enum activeBase = 1;            ///< 256 active character commands
enum singleBase = 257;          ///< 256 one-character control sequences
enum nullCs = 513;              ///< \csname\endcsname
enum hashBase = 514;            ///< the hash table itself
enum hashSize = 2100;           ///< number of hash buckets
enum hashPrime = 1777;          ///< the hash modulus
enum skipBase = 2900;           ///< 256 \skip registers
enum muSkipBase = 3156;         ///< 256 \muskip registers
enum toksBase = 3422;           ///< 256 \toks registers
enum boxBase = 3678;            ///< 256 \box registers
enum outputBoxLoc = 3933;       ///< \box255, the page box the output routine sees
enum curFontLoc = 3934;         ///< the current font, in the current math size
enum mathFontBase = 3935;       ///< \textfont; +16 is \scriptfont, +32 \scriptscriptfont
enum scriptFontBase = 3951;     ///< \scriptfont family 0
enum scriptScriptFontBase = 3967; ///< \scriptscriptfont family 0
enum symbolFamily = 2;          ///< math family 2 holds the symbols
enum extensionFamily = 3;       ///< math family 3 holds the extensible pieces
enum mathSymbolFontLoc = mathFontBase + symbolFamily;      ///< \textfont2
enum mathExtensionFontLoc = mathFontBase + extensionFamily; ///< \textfont3
enum catCodeBase = 3983;        ///< 256 category codes
enum lcCodeBase = 4239;         ///< 256 \lccode
enum ucCodeBase = 4495;         ///< 256 \uccode
enum sfCodeBase = 4751;         ///< 256 \sfcode
enum mathCodeBase = 5007;       ///< 256 \mathcode
enum intBase = 5263;            ///< the integer parameters start here
enum countBase = 5318;          ///< 256 \count registers
enum delCodeBase = 5574;        ///< 256 \delcode
enum dimenParamBase = 5830;     ///< the dimension parameters start here
enum dimenBase = 5851;          ///< 256 \dimen registers
enum glueParamBase = 2882;      ///< the glue parameters start here (\lineskip)
enum parShapeLoc = 3412;        ///< \parshape (and the template for the token-list region)

// The parameters themselves, named after the primitives that set them (the
// list is taken from TeX's own primitive table, so the spellings match the
// TeXbook: `eqtb[endlinecharCode]` is `\endlinechar`).
enum pretoleranceCode          = 5263;  ///< \pretolerance
enum toleranceCode             = 5264;  ///< \tolerance
enum linepenaltyCode           = 5265;  ///< \linepenalty
enum hyphenpenaltyCode         = 5266;  ///< \hyphenpenalty
enum exhyphenpenaltyCode       = 5267;  ///< \exhyphenpenalty
enum clubpenaltyCode           = 5268;  ///< \clubpenalty
enum widowpenaltyCode          = 5269;  ///< \widowpenalty
enum displaywidowpenaltyCode   = 5270;  ///< \displaywidowpenalty
enum brokenpenaltyCode         = 5271;  ///< \brokenpenalty
enum binoppenaltyCode          = 5272;  ///< \binoppenalty
enum relpenaltyCode            = 5273;  ///< \relpenalty
enum predisplaypenaltyCode     = 5274;  ///< \predisplaypenalty
enum postdisplaypenaltyCode    = 5275;  ///< \postdisplaypenalty
enum interlinepenaltyCode      = 5276;  ///< \interlinepenalty
enum doublehyphendemeritsCode  = 5277;  ///< \doublehyphendemerits
enum finalhyphendemeritsCode   = 5278;  ///< \finalhyphendemerits
enum adjdemeritsCode           = 5279;  ///< \adjdemerits
enum magCode                   = 5280;  ///< \mag
enum delimiterfactorCode       = 5281;  ///< \delimiterfactor
enum loosenessCode             = 5282;  ///< \looseness
enum timeCode                  = 5283;  ///< \time
enum dayCode                   = 5284;  ///< \day
enum monthCode                 = 5285;  ///< \month
enum yearCode                  = 5286;  ///< \year
enum showboxbreadthCode        = 5287;  ///< \showboxbreadth
enum showboxdepthCode          = 5288;  ///< \showboxdepth
enum hbadnessCode              = 5289;  ///< \hbadness
enum vbadnessCode              = 5290;  ///< \vbadness
enum pausingCode               = 5291;  ///< \pausing
enum tracingonlineCode         = 5292;  ///< \tracingonline
enum tracingmacrosCode         = 5293;  ///< \tracingmacros
enum tracingstatsCode          = 5294;  ///< \tracingstats
enum tracingparagraphsCode     = 5295;  ///< \tracingparagraphs
enum tracingpagesCode          = 5296;  ///< \tracingpages
enum tracingoutputCode         = 5297;  ///< \tracingoutput
enum tracinglostcharsCode      = 5298;  ///< \tracinglostchars
enum tracingcommandsCode       = 5299;  ///< \tracingcommands
enum tracingrestoresCode       = 5300;  ///< \tracingrestores
enum uchyphCode                = 5301;  ///< \uchyph
enum outputpenaltyCode         = 5302;  ///< \outputpenalty
enum maxdeadcyclesCode         = 5303;  ///< \maxdeadcycles
enum hangafterCode             = 5304;  ///< \hangafter
enum floatingpenaltyCode       = 5305;  ///< \floatingpenalty
enum globaldefsCode            = 5306;  ///< \globaldefs
enum famCode                   = 5307;  ///< \fam
enum escapecharCode            = 5308;  ///< \escapechar
enum defaulthyphencharCode     = 5309;  ///< \defaulthyphenchar
enum defaultskewcharCode       = 5310;  ///< \defaultskewchar
enum endlinecharCode           = 5311;  ///< \endlinechar
enum newlinecharCode           = 5312;  ///< \newlinechar
enum languageCode              = 5313;  ///< \language
enum lefthyphenminCode         = 5314;  ///< \lefthyphenmin
enum righthyphenminCode        = 5315;  ///< \righthyphenmin
enum holdinginsertsCode        = 5316;  ///< \holdinginserts
enum errorcontextlinesCode     = 5317;  ///< \errorcontextlines

enum lineskipCode              = 2882;  ///< \lineskip
enum baselineskipCode          = 2883;  ///< \baselineskip
enum parskipCode               = 2884;  ///< \parskip
enum abovedisplayskipCode      = 2885;  ///< \abovedisplayskip
enum belowdisplayskipCode      = 2886;  ///< \belowdisplayskip
enum abovedisplayshortskipCode = 2887;  ///< \abovedisplayshortskip
enum belowdisplayshortskipCode = 2888;  ///< \belowdisplayshortskip
enum leftskipCode              = 2889;  ///< \leftskip
enum rightskipCode             = 2890;  ///< \rightskip
enum topskipCode               = 2891;  ///< \topskip
enum splittopskipCode          = 2892;  ///< \splittopskip
enum tabskipCode               = 2893;  ///< \tabskip
enum spaceskipCode             = 2894;  ///< \spaceskip
enum xspaceskipCode            = 2895;  ///< \xspaceskip
enum parfillskipCode           = 2896;  ///< \parfillskip
enum thinmuskipCode            = 2897;  ///< \thinmuskip
enum medmuskipCode             = 2898;  ///< \medmuskip
enum thickmuskipCode           = 2899;  ///< \thickmuskip

enum outputCode                = 3413;  ///< \output
enum everyparCode              = 3414;  ///< \everypar
enum everymathCode             = 3415;  ///< \everymath
enum everydisplayCode          = 3416;  ///< \everydisplay
enum everyhboxCode             = 3417;  ///< \everyhbox
enum everyvboxCode             = 3418;  ///< \everyvbox
enum everyjobCode              = 3419;  ///< \everyjob
enum everycrCode               = 3420;  ///< \everycr
enum errhelpCode               = 3421;  ///< \errhelp

enum parindentCode             = 5830;  ///< \parindent
enum mathsurroundCode          = 5831;  ///< \mathsurround
enum lineskiplimitCode         = 5832;  ///< \lineskiplimit
enum hsizeCode                 = 5833;  ///< \hsize
enum vsizeCode                 = 5834;  ///< \vsize
enum maxdepthCode              = 5835;  ///< \maxdepth
enum splitmaxdepthCode         = 5836;  ///< \splitmaxdepth
enum boxmaxdepthCode           = 5837;  ///< \boxmaxdepth
enum hfuzzCode                 = 5838;  ///< \hfuzz
enum vfuzzCode                 = 5839;  ///< \vfuzz
enum delimitershortfallCode    = 5840;  ///< \delimitershortfall
enum nulldelimiterspaceCode    = 5841;  ///< \nulldelimiterspace
enum scriptspaceCode           = 5842;  ///< \scriptspace
enum predisplaysizeCode        = 5843;  ///< \predisplaysize
enum displaywidthCode          = 5844;  ///< \displaywidth
enum displayindentCode         = 5845;  ///< \displayindent
enum overfullruleCode          = 5846;  ///< \overfullrule
enum hangindentCode            = 5847;  ///< \hangindent
enum hoffsetCode               = 5848;  ///< \hoffset
enum voffsetCode               = 5849;  ///< \voffset
enum emergencystretchCode      = 5850;  ///< \emergencystretch

// Frozen control sequences (§226): the entries TeX needs before any format
// is loaded.  They live just above the hash table.
enum frozenBase                = 2614;  ///< first frozen cs (\inaccessible); hashused starts here
enum frozenCr                  = 2615;  ///< \cr
enum frozenEndGroup            = 2616;  ///< \endgroup
enum frozenRight               = 2617;  ///< \right
enum frozenFi                  = 2618;  ///< \fi
enum frozenEndTemplate         = 2619;  ///< \endtemplate
enum frozenEndv                = 2620;  ///< the second \endtemplate slot
enum frozenRelax               = 2621;  ///< \relax
enum frozenEndWrite            = 2622;  ///< \endwrite
enum frozenDontExpand          = 2623;  ///< \noexpand
enum fontNameBase              = 2624;  ///< hash slot of font n's name (\nullfont for n = 0)
enum undefinedControlSequence  = 2881;  ///< the entry every undefined cs shares

// Token values that §scanint compares against: a character token is
// `cmd*256+chr`, so a letter `A` is `(letter_command*256)+'A'`.
enum letterTokenA = 11 * 256 + 65;   ///< the token `A` as a letter (§scanint, hex digits)
enum letterTokenF = 11 * 256 + 70;   ///< the token `F` as a letter
enum digitToken0 = 12 * 256 + 48;    ///< the token `0` as an other character
enum digitToken9 = 12 * 256 + 57;    ///< the token `9` as an other character

// Character and category codes used when the tables are initialized (§232).
enum crChar = 13;               ///< carriage return
enum spaceChar = 32;            ///< space
enum percentChar = 37;          ///< %
enum periodChar = 46;           ///< .
enum backslashChar = 92;        ///< backslash
enum delChar = 127;             ///< delete
enum catEscape = 0;             ///< category 0: escape character
enum catIgnored = 9;            ///< category 9: ignored character
enum catEndOfLine = 5;          ///< category 5: end of line
enum catSpace = 10;             ///< category 10: space
enum catComment = 14;           ///< category 14: comment character
enum catInvalid = 15;           ///< category 15: invalid character

/// Month names, one-based just like the Pascal table in §1290.
enum months = " JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC";

// ───────────────────────────────────────────────────────────────────────────
// 4. Global variables  (§13..§1330; TeX.p:24..)
// ───────────────────────────────────────────────────────────────────────────

int bad;
int[256] xord;  // char
char[256] xchr;  // ASCIIcode
char[filenamesize+1] nameoffile;  // 1..filenamesize
int namelength;
int[bufsize+1] buffer;  // 0..bufsize
int first;
int last;
int maxbufstack;
TextFile termin;
TextFile termout;
int[32001] strpool;  // poolpointer
int[3001] strstart;  // strnumber
int poolptr;
int strptr;
int initpoolptr;
int initstrptr;
TextFile poolfile;
TextFile logfile;
int selector;
int[23] dig;  // 0..22
int tally;
int termoffset;
int fileoffset;
int[errorline+1] trickbuf;  // 0..errorline
int trickcount;
int firstcount;
int interaction;
bool deletionsallowed;
bool setboxallowed;
int history;
int errorcount;
int[6] helpline;  // 0..5
int helpptr;
bool useerrhelp;
int interrupt;
bool OKtointerrupt;
bool aritherror;
int remainder;
int tempptr;
memoryword[memmax+1] mem;  // memmin..memmax
int lomemmax;
int himemmin;
int varused, dynused;
int avail;
int memend;
int rover;
int fontinshortdisplay;
int depththreshold;
int breadthmax;
ListState[nestsize+1] nest;  // 0..nestsize
int nestptr;
int maxneststack;
ListState curlist;
int shownmode;
int oldsetting;
int systime, sysday, sysmonth, sysyear;
memoryword[6107] eqtb;  // 1..6106
int[6107] xeqlevel;  // 5263..6106
twohalves[2881] hash;  // 514..2880
int hashused;
bool nonewcontrolsequence;
int cscount;
memoryword[savesize+1] savestack;  // 0..savesize
int saveptr;
int maxsavestack;
int curlevel;
int curgroup;
int curboundary;
int magset;
int curcmd;
int curchr;
int curcs;
int curtok;
InState[stacksize+1] inputstack;  // 0..stacksize
int inputptr;
int maxinstack;
InState curinput;
int inopen;
int openparens;
TextFile[maxinopen+1] inputfile;  // 1..maxinopen
int line;
int[maxinopen+1] linestack;  // 1..maxinopen
int scannerstatus;
int warningindex;
int defref;
int[paramsize+1] paramstack;  // 0..paramsize
int paramptr;
int maxparamstack;
int alignstate;
int baseptr;
int parloc;
int partoken;
bool forceeof;
int[5] curmark;  // 0..4
int longstate;
int[9] pstack;  // 0..8
int curval;
int curvallevel;
int radix;
int curorder;
TextFile[16] readfile;  // 0..15
int[17] readopen;  // 0..16
int condptr;
int iflimit;
int curif;
int ifline;
int skipline;
int curname;
int curarea;
int curext;
int areadelimiter;
int extdelimiter;
char[21] TEXformatdefault;  // 1..20
bool nameinprogress;
int jobname;
bool logopened;
ByteFile dvifile;
int outputfilename;
int logname;
ByteFile tfmfile;
memoryword[20001] fontinfo;  // fontindex
int fmemptr;
int fontptr;
fourquarters[76] fontcheck;  // internalfontnumber
int[76] fontsize;  // internalfontnumber
int[76] fontdsize;  // internalfontnumber
int[76] fontparams;  // internalfontnumber
int[76] fontname;  // internalfontnumber
int[76] fontarea;  // internalfontnumber
int[76] fontbc;  // internalfontnumber
int[76] fontec;  // internalfontnumber
int[76] fontglue;  // internalfontnumber
bool[76] fontused;  // internalfontnumber
int[76] hyphenchar;  // internalfontnumber
int[76] skewchar;  // internalfontnumber
int[76] bcharlabel;  // internalfontnumber
int[76] fontbchar;  // internalfontnumber
int[76] fontfalsebchar;  // internalfontnumber
int[76] charbase;  // internalfontnumber
int[76] widthbase;  // internalfontnumber
int[76] heightbase;  // internalfontnumber
int[76] depthbase;  // internalfontnumber
int[76] italicbase;  // internalfontnumber
int[76] ligkernbase;  // internalfontnumber
int[76] kernbase;  // internalfontnumber
int[76] extenbase;  // internalfontnumber
int[76] parambase;  // internalfontnumber
fourquarters nullcharacter;
int totalpages;
int maxv;
int maxh;
int maxpush;
int lastbop;
int deadcycles;
bool doingleaders;
int c, f;
int ruleht, ruledp, rulewd;
int g;
int lq, lr;
int[801] dvibuf;  // dviindex
int halfbuf;
int dvilimit;
int dviptr;
int dvioffset;
int dvigone;
int downptr, rightptr;
int dvih, dviv;
int curh, curv;
int dvif;
int curs;
int[4] totalstretch, totalshrink;  // glueord
int lastbadness;
int adjusttail;
int packbeginline;
twohalves emptyfield;
fourquarters nulldelimiter;
int curmlist;
int curstyle;
int cursize;
int curmu;
bool mlistpenalties;
int curf;
int curc;
fourquarters curi;
int magicoffset;
int curalign;
int curspan;
int curloop;
int alignptr;
int curhead, curtail;
int justbox;
int passive;
int printednode;
int passnumber;
int[7] activewidth;  // 1..6
int[7] curactivewidth;  // 1..6
int[7] background;  // 1..6
int[7] breakwidth;  // 1..6
bool noshrinkerroryet;
int curp;
bool secondpass;
bool finalpass;
int threshold;
int[4] minimaldemerits;  // 0..3
int minimumdemerits;
int[4] bestplace;  // 0..3
int[4] bestplline;  // 0..3
int discwidth;
int easyline;
int lastspecialline;
int firstwidth;
int secondwidth;
int firstindent;
int secondindent;
int bestbet;
int fewestdemerits;
int bestline;
int actuallooseness;
int linediff;
int[66] hc;  // 0..65
int hn;
int ha, hb;
int hf;
int[64] hu;  // 0..63
int hyfchar;
int curlang, initcurlang;
int lhyf, rhyf, initlhyf, initrhyf;
int hyfbchar;
int[65] hyf;  // 0..64
int initlist;
bool initlig;
bool initlft;
int hyphenpassed;
int curl, curr;
int curq;
int ligstack;
bool ligaturepresent;
bool lfthit, rthit;
twohalves[8001] trie;  // triepointer
int[trieopsize+1] hyfdistance;  // 1..trieopsize
int[trieopsize+1] hyfnum;  // 1..trieopsize
int[trieopsize+1] hyfnext;  // 1..trieopsize
int[256] opstart;  // ASCIIcode
int[308] hyphword;  // hyphpointer
int[308] hyphlist;  // hyphpointer
int hyphcount;
int[2*trieopsize+1] trieophash;  // ?..trieopsize
int[256] trieused;  // ASCIIcode
int[trieopsize+1] trieoplang;  // 1..trieopsize
int[trieopsize+1] trieopval;  // 1..trieopsize
int trieopptr;
int[8001] triec;  // triepointer
int[8001] trieo;  // triepointer
int[8001] triel;  // triepointer
int[8001] trier;  // triepointer
int trieptr;
int[8001] triehash;  // triepointer
bool[triesize+1] trietaken;  // 1..triesize
int[256] triemin;  // ASCIIcode
int triemax;
bool trienotready;
int bestheightplusdepth;
int pagetail;
int pagecontents;
int pagemaxdepth;
int bestpagebreak;
int leastpagecost;
int bestsize;
int[8] pagesofar;  // 0..7
int lastglue;
int lastpenalty;
int lastkern;
int insertpenalties;
bool outputactive;
int mainf;
fourquarters maini;
fourquarters mainj;
int maink;
int mainp;
int mains;
int bchar;
int falsebchar;
bool cancelboundary;
bool insdisc;
int curbox;
int aftertoken;
bool longhelpseen;
int formatident;
WordFile fmtfile;
int readyalready;
TextFile[16] writefile;  // 0..15
bool[18] writeopen;  // 0..17
int writeloc;

// ───────────────────────────────────────────────────────────────────────────
// 5. Runtime support
// ───────────────────────────────────────────────────────────────────────────

/// Command-line words, as handed to the terminal by `initterminal`.
string[] commandArguments;

/**
 * Strip the trailing blanks of a Pascal file name (§30).  TeX builds file
 * names in a fixed-size, blank-padded buffer.
 */
string cleanFileName(const(char)[] raw)
{
    size_t n = raw.length;
    while (n > 0 && (raw[n - 1] == ' ' || raw[n - 1] == '\0')) --n;
    size_t start = 0;
    while (start < n && raw[start] == '\0') ++start;
    return raw[start .. n].idup;
}

/**
 * Resolve a TeX logical file name (§511).  `TeXformats:`, `TeXinputs:` and
 * `TeXfonts:` select the TEXFORMATS / TEXINPUTS / TEXFONTS search paths; a
 * name without such a prefix is looked up in the path that belongs to its
 * extension, and finally in TEXINPUTS (this is the small part of kpathsea
 * that TeX82 itself assumes).
 */
string resolveName(const(char)[] raw, bool forInput)
{
    string name = cleanFileName(raw);
    string env;

    if (name.startsWith("TeXformats:")) { name = name[11 .. $]; env = "TEXFORMATS"; }
    else if (name.startsWith("TeXinputs:")) { name = name[10 .. $]; env = "TEXINPUTS"; }
    else if (name.startsWith("TeXfonts:")) { name = name[9 .. $]; env = "TEXFONTS"; }

    if (!forInput) return name;
    if (name.canFind('/')) return name;
    if (fileExists(name)) return name;

    string[] variables;
    if (env.length) variables ~= env;
    if (name.endsWith(".tfm")) variables ~= "TEXFONTS";
    else if (name.endsWith(".fmt")) variables ~= "TEXFORMATS";
    else if (name.endsWith("TEX.POOL")) variables ~= "TEXPOOL";
    variables ~= "TEXINPUTS";

    foreach (variable; variables)
    {
        string path = getenvString(variable);
        if (path.length == 0) continue;
        foreach (directory; path.split(':'))
        {
            // An empty path element means the current directory.
            string candidate = directory.length ? directory ~ "/" ~ name : name;
            if (fileExists(candidate)) return candidate;
        }
    }
    return name;
}

/// `getenv` without the null-pointer dance.
string getenvString(string name)
{
    const(char)* value = getenv(toStringz(name));
    return value is null ? "" : fromStringz(value).idup;
}

/// Can this file be opened for reading?
bool fileExists(string name)
{
    FILE* f = fopen(toStringz(name), "r");
    if (f is null) return false;
    fclose(f);
    return true;
}

/**
 * The string pool of TeX82 (TeXSource/TeX.pool).  TeX's pool is compiled
 * into the program, so INITEX can always find its strings even when no
 * `TEX.POOL` file is installed.  `getstringsstarted` reads it through a
 * temporary file when the real pool is missing.
 */
immutable string embeddedPool = embeddedPoolData;

/**
 * Non-local `goto 9998` / `goto 9999` of the Pascal program.  `9998` means
 * "close the files and stop"; `9999` means "stop without closing".
 */
class JumpOut : Exception
{
    int target;
    this(int target) { super("TeX jump"); this.target = target; }
}

// ─────────────────────────────────────────────────────────────────────────
// 6. The modules of TeX82, in the order of the tangled source.
//    Each is preceded by its tex.web section number and its line
//    in TeXSource/TeX.p.
// ─────────────────────────────────────────────────────────────────────────
/// §163 — initialize  (TeX.p:187)
void initialize()
{
    int i;
    int k;
    int z;
    xchr[32] = ' ';
    xchr[33] = '!';
    xchr[34] = '\"';
    xchr[35] = '#';
    xchr[36] = '$';
    xchr[37] = '%';
    xchr[38] = '&';
    xchr[39] = '\'';
    xchr[40] = '(';
    xchr[41] = ')';
    xchr[42] = '*';
    xchr[43] = '+';
    xchr[44] = ',';
    xchr[45] = '-';
    xchr[46] = '.';
    xchr[47] = '/';
    xchr[48] = '0';
    xchr[49] = '1';
    xchr[50] = '2';
    xchr[51] = '3';
    xchr[52] = '4';
    xchr[53] = '5';
    xchr[54] = '6';
    xchr[55] = '7';
    xchr[56] = '8';
    xchr[57] = '9';
    xchr[58] = ':';
    xchr[59] = ';';
    xchr[60] = '<';
    xchr[61] = '=';
    xchr[62] = '>';
    xchr[63] = '?';
    xchr[64] = '@';
    xchr[65] = 'A';
    xchr[66] = 'B';
    xchr[67] = 'C';
    xchr[68] = 'D';
    xchr[69] = 'E';
    xchr[70] = 'F';
    xchr[71] = 'G';
    xchr[72] = 'H';
    xchr[73] = 'I';
    xchr[74] = 'J';
    xchr[75] = 'K';
    xchr[76] = 'L';
    xchr[77] = 'M';
    xchr[78] = 'N';
    xchr[79] = 'O';
    xchr[80] = 'P';
    xchr[81] = 'Q';
    xchr[82] = 'R';
    xchr[83] = 'S';
    xchr[84] = 'T';
    xchr[85] = 'U';
    xchr[86] = 'V';
    xchr[87] = 'W';
    xchr[88] = 'X';
    xchr[89] = 'Y';
    xchr[90] = 'Z';
    xchr[91] = '[';
    xchr[92] = '\\';
    xchr[93] = ']';
    xchr[94] = '^';
    xchr[95] = '_';
    xchr[96] = '`';
    xchr[97] = 'a';
    xchr[98] = 'b';
    xchr[99] = 'c';
    xchr[100] = 'd';
    xchr[101] = 'e';
    xchr[102] = 'f';
    xchr[103] = 'g';
    xchr[104] = 'h';
    xchr[105] = 'i';
    xchr[106] = 'j';
    xchr[107] = 'k';
    xchr[108] = 'l';
    xchr[109] = 'm';
    xchr[110] = 'n';
    xchr[111] = 'o';
    xchr[112] = 'p';
    xchr[113] = 'q';
    xchr[114] = 'r';
    xchr[115] = 's';
    xchr[116] = 't';
    xchr[117] = 'u';
    xchr[118] = 'v';
    xchr[119] = 'w';
    xchr[120] = 'x';
    xchr[121] = 'y';
    xchr[122] = 'z';
    xchr[123] = '{';
    xchr[124] = '|';
    xchr[125] = '}';
    xchr[126] = '~';
    for (i = 0; i <= 31; i++) {
        xchr[i] = ' ';
    }
    for (i = 127; i <= 255; i++) {
        xchr[i] = ' ';
    }
    for (i = 0; i <= 255; i++) {
        xord[cast(int)(i)] = 127;
    }
    for (i = 128; i <= 255; i++) {
        xord[xchr[i]] = i;
    }
    for (i = 0; i <= 126; i++) {
        xord[xchr[i]] = i;
    }
    interaction = 3;
    deletionsallowed = true;
    setboxallowed = true;
    errorcount = 0;
    helpptr = 0;
    useerrhelp = false;
    interrupt = 0;
    OKtointerrupt = true;
    nestptr = 0;
    maxneststack = 0;
    curlist.modefield = 1;
    curlist.headfield = contributionHead;
    curlist.tailfield = contributionHead;
    curlist.auxfield.ival = -65536000;
    curlist.mlfield = 0;
    curlist.pgfield = 0;
    shownmode = 0;
    pagecontents = 0;
    pagetail = pageHead;
    mem[pageHead].hh.rh = cast(ushort)(0);
    lastglue = 65535;
    lastpenalty = 0;
    lastkern = 0;
    pagesofar[7] = 0;
    pagemaxdepth = 0;
    for (k = 5263; k <= 6106; k++) {
        xeqlevel[k] = 1;
    }
    nonewcontrolsequence = true;
    hash[hashBase].lh = cast(ushort)(0);
    hash[hashBase].rh = cast(ushort)(0);
    for (k = hashBase + 1; k < undefinedControlSequence; k++) {
        hash[k] = hash[hashBase];
    }
    saveptr = 0;
    curlevel = 1;
    curgroup = 0;
    curboundary = 0;
    maxsavestack = 0;
    magset = 0;
    curmark[0] = 0;
    curmark[1] = 0;
    curmark[2] = 0;
    curmark[3] = 0;
    curmark[4] = 0;
    curval = 0;
    curvallevel = 0;
    radix = 0;
    curorder = 0;
    for (k = 0; k <= 16; k++) {
        readopen[k] = 2;
    }
    condptr = 0;
    iflimit = 0;
    curif = 0;
    ifline = 0;
    copyFileName(TEXformatdefault[], "TeXformats:plain.fmt");
    for (k = 0; k <= fontmax; k++) {
        fontused[k] = false;
    }
    nullcharacter.b0 = cast(ubyte)(0);
    nullcharacter.b1 = cast(ubyte)(0);
    nullcharacter.b2 = cast(ubyte)(0);
    nullcharacter.b3 = cast(ubyte)(0);
    totalpages = 0;
    maxv = 0;
    maxh = 0;
    maxpush = 0;
    lastbop = -1;
    doingleaders = false;
    deadcycles = 0;
    curs = -1;
    halfbuf = dvibufsize / 2;
    dvilimit = dvibufsize;
    dviptr = 0;
    dvioffset = 0;
    dvigone = 0;
    downptr = 0;
    rightptr = 0;
    adjusttail = 0;
    lastbadness = 0;
    packbeginline = 0;
    emptyfield.rh = cast(ushort)(0);
    emptyfield.lh = cast(ushort)(0);
    nulldelimiter.b0 = cast(ubyte)(0);
    nulldelimiter.b1 = cast(ubyte)(0);
    nulldelimiter.b2 = cast(ubyte)(0);
    nulldelimiter.b3 = cast(ubyte)(0);
    alignptr = 0;
    curalign = 0;
    curspan = 0;
    curloop = 0;
    curhead = 0;
    curtail = 0;
    for (z = 0; z <= 307; z++) {
        hyphword[z] = 0;
        hyphlist[z] = 0;
    }
    hyphcount = 0;
    outputactive = false;
    insertpenalties = 0;
    ligaturepresent = false;
    cancelboundary = false;
    lfthit = false;
    rthit = false;
    insdisc = false;
    aftertoken = 0;
    longhelpseen = false;
    formatident = 0;
    for (k = 0; k <= 17; k++) {
        writeopen[k] = false;
    }
    for (k = 1; k <= 19; k++) {
        mem[k].ival = 0;
    }
    k = 0;
    while (k <= 19) {
        mem[k].hh.rh = cast(ushort)(1);
        mem[k].hh.b0 = cast(ubyte)(0);
        mem[k].hh.b1 = cast(ubyte)(0);
        k += 4;
    }
    mem[6].ival = 65536;
    mem[4].hh.b0 = cast(ubyte)(1);
    mem[10].ival = 65536;
    mem[8].hh.b0 = cast(ubyte)(2);
    mem[14].ival = 65536;
    mem[12].hh.b0 = cast(ubyte)(1);
    mem[15].ival = 65536;
    mem[12].hh.b1 = cast(ubyte)(1);
    mem[18].ival = -65536;
    mem[16].hh.b0 = cast(ubyte)(1);
    rover = 20;
    mem[rover].hh.rh = cast(ushort)(65535);
    mem[rover].hh.lh = cast(ushort)(1000);
    mem[rover + 1].hh.lh = cast(ushort)(rover);
    mem[rover + 1].hh.rh = cast(ushort)(rover);
    lomemmax = rover + 1000;
    mem[lomemmax].hh.rh = cast(ushort)(0);
    mem[lomemmax].hh.lh = cast(ushort)(0);
    for (k = 29987; k <= memTop; k++) {
        mem[k] = mem[lomemmax];
    }
    mem[29990].hh.lh = cast(ushort)(6714);
    mem[29991].hh.rh = cast(ushort)(256);
    mem[29991].hh.lh = cast(ushort)(0);
    mem[29993].hh.b0 = cast(ubyte)(1);
    mem[29994].hh.lh = cast(ushort)(65535);
    mem[29993].hh.b1 = cast(ubyte)(0);
    mem[memTop].hh.b1 = cast(ubyte)(255);
    mem[memTop].hh.b0 = cast(ubyte)(1);
    mem[memTop].hh.rh = cast(ushort)(memTop);
    mem[pageHead].hh.b0 = cast(ubyte)(10);
    mem[pageHead].hh.b1 = cast(ubyte)(0);
    avail = 0;
    memend = memTop;
    himemmin = 29987;
    varused = 20;
    dynused = 14;
    eqtb[undefinedControlSequence].hh.b0 = cast(ubyte)(101);
    eqtb[undefinedControlSequence].hh.rh = cast(ushort)(0);
    eqtb[undefinedControlSequence].hh.b1 = cast(ubyte)(0);
    for (k = activeBase; k < undefinedControlSequence; k++) {
        eqtb[k] = eqtb[undefinedControlSequence];
    }
    eqtb[lineskipCode].hh.rh = cast(ushort)(0);
    eqtb[lineskipCode].hh.b1 = cast(ubyte)(1);
    eqtb[lineskipCode].hh.b0 = cast(ubyte)(117);
    for (k = lineskipCode + 1; k < muSkipBase + 256; k++) {
        eqtb[k] = eqtb[lineskipCode];
    }
    mem[0].hh.rh = cast(ushort)(mem[0].hh.rh + 530);
    eqtb[parShapeLoc].hh.rh = cast(ushort)(0);
    eqtb[parShapeLoc].hh.b0 = cast(ubyte)(118);
    eqtb[parShapeLoc].hh.b1 = cast(ubyte)(1);
    for (k = outputCode; k < boxBase; k++) {
        eqtb[k] = eqtb[undefinedControlSequence];
    }
    eqtb[boxBase].hh.rh = cast(ushort)(0);
    eqtb[boxBase].hh.b0 = cast(ubyte)(119);
    eqtb[boxBase].hh.b1 = cast(ubyte)(1);
    for (k = boxBase + 1; k <= outputBoxLoc; k++) {
        eqtb[k] = eqtb[boxBase];
    }
    eqtb[curFontLoc].hh.rh = cast(ushort)(0);
    eqtb[curFontLoc].hh.b0 = cast(ubyte)(120);
    eqtb[curFontLoc].hh.b1 = cast(ubyte)(1);
    for (k = mathFontBase; k < catCodeBase; k++) {
        eqtb[k] = eqtb[curFontLoc];
    }
    eqtb[catCodeBase].hh.rh = cast(ushort)(0);
    eqtb[catCodeBase].hh.b0 = cast(ubyte)(120);
    eqtb[catCodeBase].hh.b1 = cast(ubyte)(1);
    for (k = catCodeBase + 1; k < intBase; k++) {
        eqtb[k] = eqtb[catCodeBase];
    }
    for (k = 0; k <= 255; k++) {
        eqtb[catCodeBase + k].hh.rh = cast(ushort)(12);
        eqtb[mathCodeBase + k].hh.rh = cast(ushort)(k + 0);
        eqtb[sfCodeBase + k].hh.rh = cast(ushort)(1000);
    }
    eqtb[catCodeBase + crChar].hh.rh = cast(ushort)(catEndOfLine);
    eqtb[catCodeBase + spaceChar].hh.rh = cast(ushort)(catSpace);
    eqtb[catCodeBase + backslashChar].hh.rh = cast(ushort)(catEscape);
    eqtb[catCodeBase + percentChar].hh.rh = cast(ushort)(catComment);
    eqtb[catCodeBase + delChar].hh.rh = cast(ushort)(catInvalid);
    eqtb[catCodeBase].hh.rh = cast(ushort)(catIgnored);
    for (k = 48; k <= 57; k++) {
        eqtb[mathCodeBase + k].hh.rh = cast(ushort)(k + 28672);
    }
    for (k = 65; k <= 90; k++) {
        eqtb[catCodeBase + k].hh.rh = cast(ushort)(11);
        eqtb[catCodeBase + k + 32].hh.rh = cast(ushort)(11);
        eqtb[mathCodeBase + k].hh.rh = cast(ushort)(k + 28928);
        eqtb[mathCodeBase + k + 32].hh.rh = cast(ushort)(k + 28960);
        eqtb[lcCodeBase + k].hh.rh = cast(ushort)(k + 32);
        eqtb[lcCodeBase + k + 32].hh.rh = cast(ushort)(k + 32);
        eqtb[ucCodeBase + k].hh.rh = cast(ushort)(k);
        eqtb[ucCodeBase + k + 32].hh.rh = cast(ushort)(k);
        eqtb[sfCodeBase + k].hh.rh = cast(ushort)(999);
    }
    for (k = 5263; k <= 5573; k++) {
        eqtb[k].ival = 0;
    }
    eqtb[magCode].ival = 1000;
    eqtb[toleranceCode].ival = 10000;
    eqtb[hangafterCode].ival = 1;
    eqtb[maxdeadcyclesCode].ival = 25;
    eqtb[escapecharCode].ival = 92;
    eqtb[endlinecharCode].ival = 13;
    for (k = 0; k <= 255; k++) {
        eqtb[delCodeBase + k].ival = -1;
    }
    eqtb[delCodeBase + periodChar].ival = 0;
    for (k = 5830; k <= 6106; k++) {
        eqtb[k].ival = 0;
    }
    hashused = frozenBase;
    cscount = 0;
    eqtb[frozenDontExpand].hh.b0 = cast(ubyte)(116);
    hash[2623].rh = cast(ushort)(502);
    fontptr = 0;
    fmemptr = 7;
    fontname[0] = 801;
    fontarea[0] = 338;
    hyphenchar[0] = 45;
    skewchar[0] = -1;
    bcharlabel[0] = 0;
    fontbchar[0] = 256;
    fontfalsebchar[0] = 256;
    fontbc[0] = 1;
    fontec[0] = 0;
    fontsize[0] = 0;
    fontdsize[0] = 0;
    charbase[0] = 0;
    widthbase[0] = 0;
    heightbase[0] = 0;
    depthbase[0] = 0;
    italicbase[0] = 0;
    ligkernbase[0] = 0;
    kernbase[0] = 0;
    extenbase[0] = 0;
    fontglue[0] = 0;
    fontparams[0] = 7;
    parambase[0] = -1;
    for (k = 0; k <= 6; k++) {
        fontinfo[k].ival = 0;
    }
    for (k = -trieopsize; k <= trieopsize; k++) {
        trieophash[k + trieopsize] = 0;
    }
    for (k = 0; k <= 255; k++) {
        trieused[k] = 0;
    }
    trieopptr = 0;
    trienotready = true;
    triel[0] = 0;
    triec[0] = 0;
    trieptr = 0;
    hash[frozenBase].rh = cast(ushort)(1190);
    formatident = 1257;
    hash[2622].rh = cast(ushort)(1296);
    eqtb[frozenEndWrite].hh.b1 = cast(ubyte)(1);
    eqtb[frozenEndWrite].hh.b0 = cast(ubyte)(113);
    eqtb[frozenEndWrite].hh.rh = cast(ushort)(0);
}
/// §57 — println  (TeX.p:307)
void println()
{
    switch (selector) {
    case 19:
        {
            writeln_(termout);
            writeln_(logfile);
            termoffset = 0;
            fileoffset = 0;
        }
        break;
    case 18:
        {
            writeln_(logfile);
            fileoffset = 0;
        }
        break;
    case 17:
        {
            writeln_(termout);
            termoffset = 0;
        }
        break;
    case 16:
        {}
        break;
    case 20:
        {}
        break;
    case 21:
        {}
        break;
    default:
        writeln_(writefile[selector]);
    }
}
/// §58 — printchar  (TeX.p:311)
void printchar(int s)
{
    if (s == eqtb[newlinecharCode].ival) {
        if (selector < 20) {
            println();
            return;
        }
    }
    switch (selector) {
    case 19:
        {
            write_(termout, xchr[s]);
            write_(logfile, xchr[s]);
            termoffset++;
            fileoffset++;
            if (termoffset == maxprintline) {
                writeln_(termout);
                termoffset = 0;
            }
            if (fileoffset == maxprintline) {
                writeln_(logfile);
                fileoffset = 0;
            }
        }
        break;
    case 18:
        {
            write_(logfile, xchr[s]);
            fileoffset++;
            if (fileoffset == maxprintline) {
                println();
            }
        }
        break;
    case 17:
        {
            write_(termout, xchr[s]);
            termoffset++;
            if (termoffset == maxprintline) {
                println();
            }
        }
        break;
    case 16:
        {}
        break;
    case 20:
        if (tally < trickcount) {
            trickbuf[(tally % errorline)] = s;
        }
        break;
    case 21:
        {
            if (poolptr < poolsize) {
                strpool[poolptr] = s;
                poolptr++;
            }
        }
        break;
    default:
        write_(writefile[selector], xchr[s]);
    }
    tally++;
}
/// §59 — print  (TeX.p:325)
void print(int s)
{
    int j;
    int nl;
    if (s >= strptr) {
        s = 259;
    } else {
        if (s < 256) {
            if (s < 0) {
                s = 259;
            } else {
                if (selector > 20) {
                    printchar(s);
                    return;
                }
                if (s == eqtb[newlinecharCode].ival) {
                    if (selector < 20) {
                        println();
                        return;
                    }
                }
                nl = eqtb[newlinecharCode].ival;
                eqtb[newlinecharCode].ival = -1;
                j = strstart[s];
                while (j < strstart[s + 1]) {
                    printchar(strpool[j]);
                    j++;
                }
                eqtb[newlinecharCode].ival = nl;
                return;
            }
        }
    }
    j = strstart[s];
    while (j < strstart[s + 1]) {
        printchar(strpool[j]);
        j++;
    }
}
/// §60 — slowprint  (TeX.p:334)
void slowprint(int s)
{
    int j;
    if (s >= strptr || s < 256) {
        print(s);
    } else {
        j = strstart[s];
        while (j < strstart[s + 1]) {
            print(strpool[j]);
            j++;
        }
    }
}
/// §62 — printnl  (TeX.p:337)
void printnl(int s)
{
    if (termoffset > 0 && (selector & 1) != 0 || fileoffset > 0 && selector >= 18) {
        println();
    }
    print(s);
}
/// §63 — printesc  (TeX.p:340)
void printesc(int s)
{
    int c;
    c = eqtb[escapecharCode].ival;
    if (c >= 0) {
        if (c < 256) {
            print(c);
        }
    }
    slowprint(s);
}
/// §64 — printthedigs  (TeX.p:342)
void printthedigs(int k)
{
    while (k > 0) {
        k--;
        if (dig[k] < 10) {
            printchar((48 + dig[k]));
        } else {
            printchar((55 + dig[k]));
        }
    }
}
/// §65 — printint  (TeX.p:345)
void printint(int n)
{
    int k;
    int m;
    k = 0;
    if (n < 0) {
        printchar(45);
        if (n > -100000000) {
            n = -n;
        } else {
            m = -1 - n;
            n = m / 10;
            m = m % 10 + 1;
            k = 1;
            if (m < 10) {
                dig[0] = m;
            } else {
                dig[0] = 0;
                n++;
            }
        }
    }
    do {
        dig[k] = n % 10;
        n = n / 10;
        k++;
    } while (!(n == 0));
    printthedigs(k);
}
/// §262 — printcs  (TeX.p:350)
void printcs(int p)
{
    if (p < hashBase) {
        if (p >= 257) {
            if (p == 513) {
                printesc(504);
                printesc(505);
                printchar(32);
            } else {
                printesc((p - 257));
                if (eqtb[catCodeBase + p - 257].hh.rh == 11) {
                    printchar(32);
                }
            }
        } else {
            if (p < 1) {
                printesc(506);
            } else {
                print((p - 1));
            }
        }
    } else {
        if (p >= undefinedControlSequence) {
            printesc(506);
        } else {
            if (hash[p].rh < 0 || hash[p].rh >= strptr) {
                printesc(507);
            } else {
                printesc(hash[p].rh);
                printchar(32);
            }
        }
    }
}
/// §263 — sprintcs  (TeX.p:357)
void sprintcs(int p)
{
    if (p < hashBase) {
        if (p < 257) {
            print((p - 1));
        } else {
            if (p < 513) {
                printesc((p - 257));
            } else {
                printesc(504);
                printesc(505);
            }
        }
    } else {
        printesc(hash[p].rh);
    }
}
/// §518 — printfilename  (TeX.p:361)
void printfilename(int n, int a, int e)
{
    slowprint(a);
    slowprint(n);
    slowprint(e);
}
/// §699 — printsize  (TeX.p:363)
void printsize(int s)
{
    if (s == 0) {
        printesc(412);
    } else {
        if (s == 16) {
            printesc(413);
        } else {
            printesc(414);
        }
    }
}
/// §1355 — printwritewhatsit  (TeX.p:365)
void printwritewhatsit(int s, int p)
{
    printesc(s);
    if (mem[p + 1].hh.lh < 16) {
        printint(mem[(p + 1)].hh.lh);
    } else {
        if (mem[p + 1].hh.lh == 16) {
            printchar(42);
        } else {
            printchar(45);
        }
    }
}
/// §81 — jumpout  (TeX.p:374)
void jumpout()
{
    throw new JumpOut(9998);
}
/// §82 — error  (TeX.p:375)
void error()
{
    int c;
    int s1;
    int s2;
    int s3;
    int s4;
    if (history < 2) {
        history = 2;
    }
    printchar(46);
    showcontext();
    if (interaction == 3) {
        while (true) {
            retry:
            if (interaction != 3) {
                return;
            }
            clearforerrorprompt();
            {
                print(264);
                terminput();
            }
            if (last == first) {
                return;
            }
            c = buffer[first];
            if (c >= 97) {
                c -= 32;
            }
            switch (c) {
            case 48:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 49:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 50:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 51:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 52:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 53:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 54:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 55:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 56:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 57:
                if (deletionsallowed) {
                    s1 = curtok;
                    s2 = curcmd;
                    s3 = curchr;
                    s4 = alignstate;
                    alignstate = 1000000;
                    OKtointerrupt = false;
                    if (last > first + 1 && buffer[first + 1] >= 48 && buffer[first + 1] <= 57) {
                        c = c * 10 + buffer[first + 1] - 48 * 11;
                    } else {
                        c -= 48;
                    }
                    while (c > 0) {
                        gettoken();
                        c--;
                    }
                    curtok = s1;
                    curcmd = s2;
                    curchr = s3;
                    alignstate = s4;
                    OKtointerrupt = true;
                    {
                        helpptr = 2;
                        helpline[1] = 279;
                        helpline[0] = 280;
                    }
                    showcontext();
                    goto retry;
                }
                break;
            case 69:
                if (baseptr > 0) {
                    if (inputstack[baseptr].namefield >= 256) {
                        printnl(265);
                        slowprint(inputstack[baseptr].namefield);
                        print(266);
                        printint(line);
                        interaction = 2;
                        jumpout();
                    }
                }
                break;
            case 72:
                {
                    if (useerrhelp) {
                        giveerrhelp();
                        useerrhelp = false;
                    } else {
                        if (helpptr == 0) {
                            helpptr = 2;
                            helpline[1] = 281;
                            helpline[0] = 282;
                        }
                        do {
                            helpptr--;
                            print(helpline[helpptr]);
                            println();
                        } while (!(helpptr == 0));
                    }
                    {
                        helpptr = 4;
                        helpline[3] = 283;
                        helpline[2] = 282;
                        helpline[1] = 284;
                        helpline[0] = 285;
                    }
                    goto retry;
                }
                break;
            case 73:
                {
                    beginfilereading();
                    if (last > first + 1) {
                        curinput.locfield = first + 1;
                        buffer[first] = 32;
                    } else {
                        {
                            print(278);
                            terminput();
                        }
                        curinput.locfield = first;
                    }
                    first = last;
                    curinput.limitfield = last - 1;
                    return;
                }
                break;
            case 81:
                {
                    errorcount = 0;
                    interaction = 0 + c - 81;
                    print(273);
                    switch (c) {
                    case 81:
                        {
                            printesc(274);
                            selector--;
                        }
                        break;
                    case 82:
                        printesc(275);
                        break;
                    case 83:
                        printesc(276);
                        break;
                    default:
                        break;
                    }
                    print(277);
                    println();
                    break_(termout);
                    return;
                }
                break;
            case 82:
                {
                    errorcount = 0;
                    interaction = 0 + c - 81;
                    print(273);
                    switch (c) {
                    case 81:
                        {
                            printesc(274);
                            selector--;
                        }
                        break;
                    case 82:
                        printesc(275);
                        break;
                    case 83:
                        printesc(276);
                        break;
                    default:
                        break;
                    }
                    print(277);
                    println();
                    break_(termout);
                    return;
                }
                break;
            case 83:
                {
                    errorcount = 0;
                    interaction = 0 + c - 81;
                    print(273);
                    switch (c) {
                    case 81:
                        {
                            printesc(274);
                            selector--;
                        }
                        break;
                    case 82:
                        printesc(275);
                        break;
                    case 83:
                        printesc(276);
                        break;
                    default:
                        break;
                    }
                    print(277);
                    println();
                    break_(termout);
                    return;
                }
                break;
            case 88:
                {
                    interaction = 2;
                    jumpout();
                }
                break;
            default:
                {}
            }
            {
                print(267);
                printnl(268);
                printnl(269);
                if (baseptr > 0) {
                    if (inputstack[baseptr].namefield >= 256) {
                        print(270);
                    }
                }
                if (deletionsallowed) {
                    printnl(271);
                }
                printnl(272);
            }
        }
    }
    errorcount++;
    if (errorcount == 100) {
        printnl(263);
        history = 3;
        jumpout();
    }
    if (interaction > 0) {
        selector--;
    }
    if (useerrhelp) {
        println();
        giveerrhelp();
    } else {
        while (helpptr > 0) {
            helpptr--;
            printnl(helpline[helpptr]);
        }
    }
    println();
    if (interaction > 0) {
        selector++;
    }
    println();
}
/// §93 — fatalerror  (TeX.p:415)
void fatalerror(int s)
{
    normalizeselector();
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(287);
    }
    {
        helpptr = 1;
        helpline[0] = s;
    }
    {
        if (interaction == 3) {
            interaction = 2;
        }
        if (logopened) {
            error();
        }
        history = 3;
        jumpout();
    }
}
/// §94 — overflow  (TeX.p:420)
void overflow(int s, int n)
{
    normalizeselector();
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(288);
    }
    print(s);
    printchar(61);
    printint(n);
    printchar(93);
    {
        helpptr = 2;
        helpline[1] = 289;
        helpline[0] = 290;
    }
    {
        if (interaction == 3) {
            interaction = 2;
        }
        if (logopened) {
            error();
        }
        history = 3;
        jumpout();
    }
}
/// §95 — confusion  (TeX.p:426)
void confusion(int s)
{
    normalizeselector();
    if (history < 2) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(291);
        }
        print(s);
        printchar(41);
        {
            helpptr = 1;
            helpline[0] = 292;
        }
    } else {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(293);
        }
        {
            helpptr = 2;
            helpline[1] = 294;
            helpline[0] = 295;
        }
    }
    {
        if (interaction == 3) {
            interaction = 2;
        }
        if (logopened) {
            error();
        }
        history = 3;
        jumpout();
    }
}
/// §43 — makestring  (TeX.p:468)
int makestring()
{
    if (strptr == maxstrings) {
        overflow(258, (maxstrings - initstrptr));
    }
    strptr++;
    strstart[strptr] = poolptr;
    return strptr - 1;
}
/// §45 — streqbuf  (TeX.p:471)
bool streqbuf(int s, int k)
{
    int j;
    bool result;
    j = strstart[s];
    while (j < strstart[s + 1]) {
        if (strpool[j] != buffer[k]) {
            result = false;
            goto done;
        }
        j++;
        k++;
    }
    result = true;
    done:
    return result;
}
/// §46 — streqstr  (TeX.p:475)
bool streqstr(int s, int t)
{
    int j;
    int k;
    bool result;
    result = false;
    if (strstart[s + 1] - strstart[s] != strstart[t + 1] - strstart[t]) {
        goto done;
    }
    j = strstart[s];
    k = strstart[t];
    while (j < strstart[s + 1]) {
        if (strpool[j] != strpool[k]) {
            goto done;
        }
        j++;
        k++;
    }
    result = true;
    done:
    return result;
}
/// §47 — getstringsstarted  (TeX.p:481)
bool getstringsstarted()
{
    bool ok;
    int k;
    int l;
    int m;
    int n;
    int g;
    int a;
    bool c;
    poolptr = 0;
    strptr = 0;
    strstart[0] = 0;
    for (k = 0; k <= 255; k++) {
        if (k < 32 || k > 126) {
            {
                strpool[poolptr] = 94;
                poolptr++;
            }
            {
                strpool[poolptr] = 94;
                poolptr++;
            }
            if (k < 64) {
                strpool[poolptr] = k + 64;
                poolptr++;
            } else {
                if (k < 128) {
                    strpool[poolptr] = k - 64;
                    poolptr++;
                } else {
                    l = k / 16;
                    if (l < 10) {
                        strpool[poolptr] = l + 48;
                        poolptr++;
                    } else {
                        strpool[poolptr] = l + 87;
                        poolptr++;
                    }
                    l = k % 16;
                    if (l < 10) {
                        strpool[poolptr] = l + 48;
                        poolptr++;
                    } else {
                        strpool[poolptr] = l + 87;
                        poolptr++;
                    }
                }
            }
        } else {
            strpool[poolptr] = k;
            poolptr++;
        }
        g = makestring;
    }
    copyFileName(nameoffile[], poolname);
    if (aopenin(poolfile)) {
        c = false;
        do {
            if (eof_(poolfile)) {
                writeln_(termout, "! TEX.POOL has no check sum.");
                aclose(poolfile);
                ok = false;
                goto done;
            }
            m = poolfile.current;
            get_(poolfile);
            n = poolfile.current;
            get_(poolfile);
            if (m == '*') {
                a = 0;
                k = 1;
                while (true) {
                    if (xord[n] < 48 || xord[n] > 57) {
                        writeln_(termout, "! TEX.POOL check sum doesn't have nine digits.");
                        aclose(poolfile);
                        ok = false;
                        goto done;
                    }
                    a = 10 * a + xord[n] - 48;
                    if (k == 9) {
                        goto loopDone;
                    }
                    k++;
                    n = poolfile.current;
                    get_(poolfile);
                }
                loopDone:
                if (a != 504454778) {
                    writeln_(termout, "! TEX.POOL doesn't match; TANGLE me again.");
                    aclose(poolfile);
                    ok = false;
                    goto done;
                }
                c = true;
            } else {
                if (xord[m] < 48 || xord[m] > 57 || xord[n] < 48 || xord[n] > 57) {
                    writeln_(termout, "! TEX.POOL line doesn't begin with two digits.");
                    aclose(poolfile);
                    ok = false;
                    goto done;
                }
                l = xord[m] * 10 + xord[n] - 48 * 11;
                if (poolptr + l + stringvacancies > poolsize) {
                    writeln_(termout, "! You have to increase POOLSIZE.");
                    aclose(poolfile);
                    ok = false;
                    goto done;
                }
                for (k = 1; k <= l; k++) {
                    if (eoln_(poolfile)) {
                        m = ' ';
                    } else {
                        m = poolfile.current;
                        get_(poolfile);
                    }
                    {
                        strpool[poolptr] = xord[m];
                        poolptr++;
                    }
                }
                readln_(poolfile);
                g = makestring;
            }
        } while (!c);
        aclose(poolfile);
        ok = true;
    } else {
        writeln_(termout, "! I can't read TEX.POOL.");
        aclose(poolfile);
        ok = false;
        goto done;
    }
    done:
    {}
    return ok;
}
/// §66 — printtwo  (TeX.p:522)
void printtwo(int n)
{
    n = abs(n) % 100;
    printchar((48 + (n / 10)));
    printchar((48 + (n % 10)));
}
/// §67 — printhex  (TeX.p:524)
void printhex(int n)
{
    int k;
    k = 0;
    printchar(34);
    do {
        dig[k] = n % 16;
        n = n / 16;
        k++;
    } while (!(n == 0));
    printthedigs(k);
}
/// §69 — printromanint  (TeX.p:526)
void printromanint(int n)
{
    int j;
    int k;
    int u;
    int v;
    j = strstart[260];
    v = 1000;
    while (true) {
        while (n >= v) {
            printchar(strpool[j]);
            n -= v;
        }
        if (n <= 0) {
            return;
        }
        k = j + 2;
        u = v / (strpool[k - 1] - 48);
        if (strpool[k - 1] == 50) {
            k += 2;
            u = u / (strpool[k - 1] - 48);
        }
        if (n + u >= v) {
            printchar(strpool[k]);
            n += u;
        } else {
            j += 2;
            v = v / (strpool[j - 1] - 48);
        }
    }
}
/// §70 — printcurrentstring  (TeX.p:534)
void printcurrentstring()
{
    int j;
    j = strstart[strptr];
    while (j < poolptr) {
        printchar(strpool[j]);
        j++;
    }
}
/// §78 — terminput  (TeX.p:370)
void terminput()
{
    int k;
    break_(termout);
    if (!inputln(termin, true)) {
        fatalerror(261);
    }
    termoffset = 0;
    selector--;
    if (last != first) {
        for (k = first; k <= last - 1; k++) {
            print(buffer[k]);
        }
    }
    println();
    selector++;
}
/// §91 — interror  (TeX.p:541)
void interror(int n)
{
    print(286);
    printint(n);
    printchar(41);
    error();
}
/// §78 — normalizeselector  (TeX.p:369)
void normalizeselector()
{
    if (logopened) {
        selector = 19;
    } else {
        selector = 17;
    }
    if (jobname == 0) {
        openlogfile();
    }
    if (interaction == 0) {
        selector--;
    }
}
/// §98 — pauseforinstructions  (TeX.p:547)
void pauseforinstructions()
{
    if (OKtointerrupt) {
        interaction = 3;
        if (selector == 18 || selector == 16) {
            selector++;
        }
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(296);
        }
        {
            helpptr = 3;
            helpline[2] = 297;
            helpline[1] = 298;
            helpline[0] = 299;
        }
        deletionsallowed = false;
        error();
        deletionsallowed = true;
        interrupt = 0;
    }
}
/// §100 — half  (TeX.p:553)
int half(int x)
{
    int value;
    if ((x & 1) != 0) {
        value = (x + 1) / 2;
    } else {
        value = x / 2;
    }
    return value;
}
/// §102 — rounddecimals  (TeX.p:555)
int rounddecimals(int k)
{
    int a;
    a = 0;
    while (k > 0) {
        k--;
        a = (a + dig[k] * 131072) / 10;
    }
    return (a + 1) / 2;
}
/// §103 — printscaled  (TeX.p:558)
void printscaled(int s)
{
    int delta;
    if (s < 0) {
        printchar(45);
        s = -s;
    }
    printint((s / 65536));
    printchar(46);
    s = 10 * (s % 65536) + 5;
    delta = 10;
    do {
        if (delta > 65536) {
            s -= 17232;
        }
        printchar((48 + (s / 65536)));
        s = 10 * (s % 65536);
        delta = delta * 10;
    } while (!(s <= delta));
}
/// §105 — multandadd  (TeX.p:563)
int multandadd(int n, int x, int y, int maxanswer)
{
    int value;
    if (n < 0) {
        x = -x;
        n = -n;
    }
    if (n == 0) {
        value = y;
    } else {
        if (x <= (maxanswer - y) / n && -x <= (maxanswer + y) / n) {
            value = n * x + y;
        } else {
            aritherror = true;
            value = 0;
        }
    }
    return value;
}
/// §106 — xovern  (TeX.p:567)
int xovern(int x, int n)
{
    int value;
    bool negative;
    negative = false;
    if (n == 0) {
        aritherror = true;
        value = 0;
        remainder = x;
    } else {
        if (n < 0) {
            x = -x;
            n = -n;
            negative = true;
        }
        if (x >= 0) {
            value = x / n;
            remainder = x % n;
        } else {
            value = -(-x / n);
            remainder = -(-x % n);
        }
    }
    if (negative) {
        remainder = -remainder;
    }
    return value;
}
/// §107 — xnoverd  (TeX.p:574)
int xnoverd(int x, int n, int d)
{
    int value;
    bool positive;
    int t;
    int u;
    int v;
    if (x >= 0) {
        positive = true;
    } else {
        x = -x;
        positive = false;
    }
    t = x % 32768 * n;
    u = x / 32768 * n + t / 32768;
    v = u % d * 32768 + t % 32768;
    if (u / d >= 32768) {
        aritherror = true;
    } else {
        u = 32768 * (u / d) + v / d;
    }
    if (positive) {
        value = u;
        remainder = v % d;
    } else {
        value = -u;
        remainder = -(v % d);
    }
    return value;
}
/// §108 — badness  (TeX.p:582)
int badness(int t, int s)
{
    int bad;
    int r;
    if (t == 0) {
        bad = 0;
    } else {
        if (s <= 0) {
            bad = 10000;
        } else {
            if (t <= 7230584) {
                r = t * 297 / s;
            } else {
                if (s >= 1663497) {
                    r = t / (s / 297);
                } else {
                    r = t;
                }
            }
            if (r > 1290) {
                bad = 10000;
            } else {
                bad = (r * r * r + 131072) / 262144;
            }
        }
    }
    return bad;
}
/// §292 — showtokenlist  (TeX.p:594)
void showtokenlist(int p, int q, int l)
{
    int m;
    int c;
    int matchchr;
    int n;
    matchchr = 35;
    n = 48;
    tally = 0;
    while (p != 0 && tally < l) {
        if (p == q) {
            firstcount = tally;
            trickcount = tally + 1 + errorline - halferrorline;
            if (trickcount < errorline) {
                trickcount = errorline;
            }
        }
        if (p < himemmin || p > memend) {
            printesc(309);
            return;
        }
        if (mem[p].hh.lh >= 4095) {
            printcs((mem[p].hh.lh - 4095));
        } else {
            m = mem[p].hh.lh / 256;
            c = mem[p].hh.lh % 256;
            if (mem[p].hh.lh < 0) {
                printesc(555);
            } else {
                switch (m) {
                case 1:
                    print(c);
                    break;
                case 2:
                    print(c);
                    break;
                case 3:
                    print(c);
                    break;
                case 4:
                    print(c);
                    break;
                case 7:
                    print(c);
                    break;
                case 8:
                    print(c);
                    break;
                case 10:
                    print(c);
                    break;
                case 11:
                    print(c);
                    break;
                case 12:
                    print(c);
                    break;
                case 6:
                    {
                        print(c);
                        print(c);
                    }
                    break;
                case 5:
                    {
                        print(matchchr);
                        if (c <= 9) {
                            printchar((c + 48));
                        } else {
                            printchar(33);
                            return;
                        }
                    }
                    break;
                case 13:
                    {
                        matchchr = c;
                        print(c);
                        n++;
                        printchar(n);
                        if (n > 57) {
                            return;
                        }
                    }
                    break;
                case 14:
                    print(556);
                    break;
                default:
                    printesc(555);
                }
            }
        }
        p = mem[p].hh.rh;
    }
    if (p != 0) {
        printesc(554);
    }
}
/// §306 — runaway  (TeX.p:609)
void runaway()
{
    int p;
    if (scannerstatus > 1) {
        printnl(569);
        switch (scannerstatus) {
        case 2:
            {
                print(570);
                p = defref;
            }
            break;
        case 3:
            {
                print(571);
                p = tempHead;
            }
            break;
        case 4:
            {
                print(572);
                p = holdHead;
            }
            break;
        case 5:
            {
                print(573);
                p = defref;
            }
            break;
        default:
            break;
        }
        printchar(63);
        println();
        showtokenlist(mem[p].hh.rh, 0, (errorline - 10));
    }
}
/// §120 — getavail  (TeX.p:615)
int getavail()
{
    int p;
    p = avail;
    if (p != 0) {
        avail = mem[avail].hh.rh;
    } else {
        if (memend < memmax) {
            memend++;
            p = memend;
        } else {
            himemmin--;
            p = himemmin;
            if (himemmin <= lomemmax) {
                runaway();
                overflow(300, ((memmax + 1) - memmin));
            }
        }
    }
    mem[p].hh.rh = cast(ushort)(0);
    return p;
}
/// §123 — flushlist  (TeX.p:622)
void flushlist(int p)
{
    int q;
    int r;
    if (p != 0) {
        r = p;
        do {
            q = r;
            r = mem[r].hh.rh;
        } while (!(r == 0));
        mem[q].hh.rh = cast(ushort)(avail);
        avail = p;
    }
}
/// §125 — getnode  (TeX.p:625)
int getnode(int s)
{
    int spot;
    int p;
    int q;
    int r;
    int t;
    retry:
    p = rover;
    do {
        q = p + mem[p].hh.lh;
        while (mem[q].hh.rh == 65535) {
            t = mem[q + 1].hh.rh;
            if (q == rover) {
                rover = t;
            }
            mem[t + 1].hh.lh = cast(ushort)(mem[q + 1].hh.lh);
            mem[mem[q + 1].hh.lh + 1].hh.rh = cast(ushort)(t);
            q += mem[q].hh.lh;
        }
        r = q - s;
        if (r > p + 1) {
            mem[p].hh.lh = cast(ushort)(r - p);
            rover = p;
            goto done;
        }
        if (r == p) {
            if (mem[p + 1].hh.rh != p) {
                rover = mem[p + 1].hh.rh;
                t = mem[p + 1].hh.lh;
                mem[rover + 1].hh.lh = cast(ushort)(t);
                mem[t + 1].hh.rh = cast(ushort)(rover);
                goto done;
            }
        }
        mem[p].hh.lh = cast(ushort)(q - p);
        p = mem[p + 1].hh.rh;
    } while (!(p == rover));
    if (s == 1073741824) {
        spot = 65535;
        goto done2;
    }
    if (lomemmax + 2 < himemmin) {
        if (lomemmax + 2 <= 65535) {
            if (himemmin - lomemmax >= 1998) {
                t = lomemmax + 1000;
            } else {
                t = lomemmax + 1 + (himemmin - lomemmax) / 2;
            }
            p = mem[rover + 1].hh.lh;
            q = lomemmax;
            mem[p + 1].hh.rh = cast(ushort)(q);
            mem[rover + 1].hh.lh = cast(ushort)(q);
            if (t > 65535) {
                t = 65535;
            }
            mem[q + 1].hh.rh = cast(ushort)(rover);
            mem[q + 1].hh.lh = cast(ushort)(p);
            mem[q].hh.rh = cast(ushort)(65535);
            mem[q].hh.lh = cast(ushort)(t - lomemmax);
            lomemmax = t;
            mem[lomemmax].hh.rh = cast(ushort)(0);
            mem[lomemmax].hh.lh = cast(ushort)(0);
            rover = q;
            goto retry;
        }
    }
    overflow(300, ((memmax + 1) - memmin));
    done:
    mem[r].hh.rh = cast(ushort)(0);
    spot = r;
    done2:
    {}
    return spot;
}
/// §130 — freenode  (TeX.p:644)
void freenode(int p, int s)
{
    int q;
    mem[p].hh.lh = cast(ushort)(s);
    mem[p].hh.rh = cast(ushort)(65535);
    q = mem[rover + 1].hh.lh;
    mem[p + 1].hh.lh = cast(ushort)(q);
    mem[p + 1].hh.rh = cast(ushort)(rover);
    mem[rover + 1].hh.lh = cast(ushort)(p);
    mem[q + 1].hh.rh = cast(ushort)(p);
}
/// §131 — sortavail  (TeX.p:648)
void sortavail()
{
    int p;
    int q;
    int r;
    int oldrover;
    p = getnode(1073741824);
    p = mem[rover + 1].hh.rh;
    mem[rover + 1].hh.rh = cast(ushort)(65535);
    oldrover = rover;
    while (p != oldrover) {
        if (p < rover) {
            q = p;
            p = mem[q + 1].hh.rh;
            mem[q + 1].hh.rh = cast(ushort)(rover);
            rover = q;
        } else {
            q = rover;
            while (mem[q + 1].hh.rh < p) {
                q = mem[q + 1].hh.rh;
            }
            r = mem[p + 1].hh.rh;
            mem[p + 1].hh.rh = cast(ushort)(mem[q + 1].hh.rh);
            mem[q + 1].hh.rh = cast(ushort)(p);
            p = r;
        }
    }
    p = rover;
    while (mem[p + 1].hh.rh != 65535) {
        mem[mem[p + 1].hh.rh + 1].hh.lh = cast(ushort)(p);
        p = mem[p + 1].hh.rh;
    }
    mem[p + 1].hh.rh = cast(ushort)(rover);
    mem[rover + 1].hh.lh = cast(ushort)(p);
}
/// §136 — newnullbox  (TeX.p:658)
int newnullbox()
{
    int p;
    p = getnode(7);
    mem[p].hh.b0 = cast(ubyte)(0);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].ival = 0;
    mem[p + 2].ival = 0;
    mem[p + 3].ival = 0;
    mem[p + 4].ival = 0;
    mem[p + 5].hh.rh = cast(ushort)(0);
    mem[p + 5].hh.b0 = cast(ubyte)(0);
    mem[p + 5].hh.b1 = cast(ubyte)(0);
    mem[p + 6].gr = 0;
    return p;
}
/// §139 — newrule  (TeX.p:662)
int newrule()
{
    int p;
    p = getnode(4);
    mem[p].hh.b0 = cast(ubyte)(2);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].ival = -1073741824;
    mem[p + 2].ival = -1073741824;
    mem[p + 3].ival = -1073741824;
    return p;
}
/// §144 — newligature  (TeX.p:666)
int newligature(int f, int c, int q)
{
    int p;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(6);
    mem[p + 1].hh.b0 = cast(ubyte)(f);
    mem[p + 1].hh.b1 = cast(ubyte)(c);
    mem[p + 1].hh.rh = cast(ushort)(q);
    mem[p].hh.b1 = cast(ubyte)(0);
    return p;
}
/// §144 — newligitem  (TeX.p:669)
int newligitem(int c)
{
    int p;
    p = getnode(2);
    mem[p].hh.b1 = cast(ubyte)(c);
    mem[p + 1].hh.rh = cast(ushort)(0);
    return p;
}
/// §145 — newdisc  (TeX.p:671)
int newdisc()
{
    int p;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(7);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].hh.lh = cast(ushort)(0);
    mem[p + 1].hh.rh = cast(ushort)(0);
    return p;
}
/// §147 — newmath  (TeX.p:673)
int newmath(int w, int s)
{
    int p;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(9);
    mem[p].hh.b1 = cast(ubyte)(s);
    mem[p + 1].ival = w;
    return p;
}
/// §151 — newspec  (TeX.p:676)
int newspec(int p)
{
    int q;
    q = getnode(4);
    mem[q] = mem[p];
    mem[q].hh.rh = cast(ushort)(0);
    mem[q + 1].ival = mem[p + 1].ival;
    mem[q + 2].ival = mem[p + 2].ival;
    mem[q + 3].ival = mem[p + 3].ival;
    return q;
}
/// §152 — newparamglue  (TeX.p:680)
int newparamglue(int n)
{
    int p;
    int q;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(10);
    mem[p].hh.b1 = cast(ubyte)(n + 1);
    mem[p + 1].hh.rh = cast(ushort)(0);
    q = eqtb[glueParamBase + n].hh.rh;
    mem[p + 1].hh.lh = cast(ushort)(q);
    mem[q].hh.rh = cast(ushort)(mem[q].hh.rh + 1);
    return p;
}
/// §153 — newglue  (TeX.p:684)
int newglue(int q)
{
    int p;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(10);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].hh.rh = cast(ushort)(0);
    mem[p + 1].hh.lh = cast(ushort)(q);
    mem[q].hh.rh = cast(ushort)(mem[q].hh.rh + 1);
    return p;
}
/// §154 — newskipparam  (TeX.p:687)
int newskipparam(int n)
{
    int p;
    tempptr = newspec(eqtb[glueParamBase + n].hh.rh);
    p = newglue(tempptr);
    mem[tempptr].hh.rh = cast(ushort)(0);
    mem[p].hh.b1 = cast(ubyte)(n + 1);
    return p;
}
/// §156 — newkern  (TeX.p:690)
int newkern(int w)
{
    int p;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(11);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].ival = w;
    return p;
}
/// §158 — newpenalty  (TeX.p:693)
int newpenalty(int m)
{
    int p;
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(12);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].ival = m;
    return p;
}
/// §174 — shortdisplay  (TeX.p:738)
void shortdisplay(int p)
{
    int n;
    while (p > memmin) {
        if (p >= himemmin) {
            if (p <= memend) {
                if (mem[p].hh.b0 != fontinshortdisplay) {
                    if (mem[p].hh.b0 < 0 || mem[p].hh.b0 > fontmax) {
                        printchar(42);
                    } else {
                        printesc(hash[(fontNameBase + mem[p].hh.b0)].rh);
                    }
                    printchar(32);
                    fontinshortdisplay = mem[p].hh.b0;
                }
                print((mem[p].hh.b1 - 0));
            }
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                print(308);
                break;
            case 1:
                print(308);
                break;
            case 3:
                print(308);
                break;
            case 8:
                print(308);
                break;
            case 4:
                print(308);
                break;
            case 5:
                print(308);
                break;
            case 13:
                print(308);
                break;
            case 2:
                printchar(124);
                break;
            case 10:
                if (mem[p + 1].hh.lh != 0) {
                    printchar(32);
                }
                break;
            case 9:
                printchar(36);
                break;
            case 6:
                shortdisplay(mem[(p + 1)].hh.rh);
                break;
            case 7:
                {
                    shortdisplay(mem[(p + 1)].hh.lh);
                    shortdisplay(mem[(p + 1)].hh.rh);
                    n = mem[p].hh.b1;
                    while (n > 0) {
                        if (mem[p].hh.rh != 0) {
                            p = mem[p].hh.rh;
                        }
                        n--;
                    }
                }
                break;
            default:
                {}
            }
        }
        p = mem[p].hh.rh;
    }
}
/// §176 — printfontandchar  (TeX.p:751)
void printfontandchar(int p)
{
    if (p > memend) {
        printesc(309);
    } else {
        if (mem[p].hh.b0 < 0 || mem[p].hh.b0 > fontmax) {
            printchar(42);
        } else {
            printesc(hash[(fontNameBase + mem[p].hh.b0)].rh);
        }
        printchar(32);
        print((mem[p].hh.b1 - 0));
    }
}
/// §267 — printmark  (TeX.p:755)
void printmark(int p)
{
    printchar(123);
    if (p < himemmin || p > memend) {
        printesc(309);
    } else {
        showtokenlist(mem[p].hh.rh, 0, (maxprintline - 10));
    }
    printchar(125);
}
/// §267 — printruledimen  (TeX.p:758)
void printruledimen(int d)
{
    if (d == -1073741824) {
        printchar(42);
    } else {
        printscaled(d);
    }
}
/// §177 — printglue  (TeX.p:760)
void printglue(int d, int order, int s)
{
    printscaled(d);
    if (order < 0 || order > 3) {
        print(310);
    } else {
        if (order > 0) {
            print(311);
            while (order > 1) {
                printchar(108);
                order--;
            }
        } else {
            if (s != 0) {
                print(s);
            }
        }
    }
}
/// §178 — printspec  (TeX.p:765)
void printspec(int p, int s)
{
    if (p < memmin || p >= lomemmax) {
        printchar(42);
    } else {
        printscaled(mem[(p + 1)].ival);
        if (s != 0) {
            print(s);
        }
        if (mem[p + 2].ival != 0) {
            print(312);
            printglue(mem[(p + 2)].ival, mem[p].hh.b0, s);
        }
        if (mem[p + 3].ival != 0) {
            print(313);
            printglue(mem[(p + 3)].ival, mem[p].hh.b1, s);
        }
    }
}
/// §691 — printfamandchar  (TeX.p:772)
void printfamandchar(int p)
{
    printesc(464);
    printint(mem[p].hh.b0);
    printchar(32);
    print((mem[p].hh.b1 - 0));
}
/// §691 — printdelimiter  (TeX.p:774)
void printdelimiter(int p)
{
    int a;
    a = mem[p].qqqq.b0 * 256 + mem[p].qqqq.b1 - 0;
    a = a * 4096 + mem[p].qqqq.b2 * 256 + mem[p].qqqq.b3 - 0;
    if (a < 0) {
        printint(a);
    } else {
        printhex(a);
    }
}
/// §692 — printsubsidiarydata  (TeX.p:779)
void printsubsidiarydata(int p, int c)
{
    if (poolptr - strstart[strptr] >= depththreshold) {
        if (mem[p].hh.rh != 0) {
            print(314);
        }
    } else {
        {
            strpool[poolptr] = c;
            poolptr++;
        }
        tempptr = p;
        switch (mem[p].hh.rh) {
        case 1:
            {
                println();
                printcurrentstring();
                printfamandchar(p);
            }
            break;
        case 2:
            showinfo();
            break;
        case 3:
            if (mem[p].hh.lh == 0) {
                println();
                printcurrentstring();
                print(860);
            } else {
                showinfo();
            }
            break;
        default:
            {}
        }
        poolptr--;
    }
}
/// §694 — printstyle  (TeX.p:786)
void printstyle(int c)
{
    switch (c / 2) {
    case 0:
        printesc(861);
        break;
    case 1:
        printesc(862);
        break;
    case 2:
        printesc(863);
        break;
    case 3:
        printesc(864);
        break;
    default:
        print(865);
    }
}
/// §225 — printskipparam  (TeX.p:789)
void printskipparam(int n)
{
    switch (n) {
    case 0:
        printesc(376);
        break;
    case 1:
        printesc(377);
        break;
    case 2:
        printesc(378);
        break;
    case 3:
        printesc(379);
        break;
    case 4:
        printesc(380);
        break;
    case 5:
        printesc(381);
        break;
    case 6:
        printesc(382);
        break;
    case 7:
        printesc(383);
        break;
    case 8:
        printesc(384);
        break;
    case 9:
        printesc(385);
        break;
    case 10:
        printesc(386);
        break;
    case 11:
        printesc(387);
        break;
    case 12:
        printesc(388);
        break;
    case 13:
        printesc(389);
        break;
    case 14:
        printesc(390);
        break;
    case 15:
        printesc(391);
        break;
    case 16:
        printesc(392);
        break;
    case 17:
        printesc(393);
        break;
    default:
        print(394);
    }
}
/// §182 — shownodelist  (TeX.p:795)
void shownodelist(int p)
{
    int n;
    double g;
    if (poolptr - strstart[strptr] > depththreshold) {
        if (p > 0) {
            print(314);
        }
        return;
    }
    n = 0;
    while (p > memmin) {
        println();
        printcurrentstring();
        if (p > memend) {
            print(315);
            return;
        }
        n++;
        if (n > breadthmax) {
            print(316);
            return;
        }
        if (p >= himemmin) {
            printfontandchar(p);
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                {
                    if (mem[p].hh.b0 == 0) {
                        printesc(104);
                    } else {
                        if (mem[p].hh.b0 == 1) {
                            printesc(118);
                        } else {
                            printesc(318);
                        }
                    }
                    print(319);
                    printscaled(mem[(p + 3)].ival);
                    printchar(43);
                    printscaled(mem[(p + 2)].ival);
                    print(320);
                    printscaled(mem[(p + 1)].ival);
                    if (mem[p].hh.b0 == 13) {
                        if (mem[p].hh.b1 != 0) {
                            print(286);
                            printint((mem[p].hh.b1 + 1));
                            print(322);
                        }
                        if (mem[p + 6].ival != 0) {
                            print(323);
                            printglue(mem[(p + 6)].ival, mem[(p + 5)].hh.b1, 0);
                        }
                        if (mem[p + 4].ival != 0) {
                            print(324);
                            printglue(mem[(p + 4)].ival, mem[(p + 5)].hh.b0, 0);
                        }
                    } else {
                        g = mem[p + 6].gr;
                        if (g != 0 && mem[p + 5].hh.b0 != 0) {
                            print(325);
                            if (mem[p + 5].hh.b0 == 2) {
                                print(326);
                            }
                            if (abs(glueRatioBits(mem[p + 6].gr)) < 1048576) {
                                print(327);
                            } else {
                                if (abs(g) > 20000) {
                                    if (g > 0) {
                                        printchar(62);
                                    } else {
                                        print(328);
                                    }
                                    printglue((20000 * 65536), mem[(p + 5)].hh.b1, 0);
                                } else {
                                    printglue(cast(int)round((65536 * g)), mem[(p + 5)].hh.b1, 0);
                                }
                            }
                        }
                        if (mem[p + 4].ival != 0) {
                            print(321);
                            printscaled(mem[(p + 4)].ival);
                        }
                    }
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 5)].hh.rh);
                        poolptr--;
                    }
                }
                break;
            case 1:
                {
                    if (mem[p].hh.b0 == 0) {
                        printesc(104);
                    } else {
                        if (mem[p].hh.b0 == 1) {
                            printesc(118);
                        } else {
                            printesc(318);
                        }
                    }
                    print(319);
                    printscaled(mem[(p + 3)].ival);
                    printchar(43);
                    printscaled(mem[(p + 2)].ival);
                    print(320);
                    printscaled(mem[(p + 1)].ival);
                    if (mem[p].hh.b0 == 13) {
                        if (mem[p].hh.b1 != 0) {
                            print(286);
                            printint((mem[p].hh.b1 + 1));
                            print(322);
                        }
                        if (mem[p + 6].ival != 0) {
                            print(323);
                            printglue(mem[(p + 6)].ival, mem[(p + 5)].hh.b1, 0);
                        }
                        if (mem[p + 4].ival != 0) {
                            print(324);
                            printglue(mem[(p + 4)].ival, mem[(p + 5)].hh.b0, 0);
                        }
                    } else {
                        g = mem[p + 6].gr;
                        if (g != 0 && mem[p + 5].hh.b0 != 0) {
                            print(325);
                            if (mem[p + 5].hh.b0 == 2) {
                                print(326);
                            }
                            if (abs(glueRatioBits(mem[p + 6].gr)) < 1048576) {
                                print(327);
                            } else {
                                if (abs(g) > 20000) {
                                    if (g > 0) {
                                        printchar(62);
                                    } else {
                                        print(328);
                                    }
                                    printglue((20000 * 65536), mem[(p + 5)].hh.b1, 0);
                                } else {
                                    printglue(cast(int)round((65536 * g)), mem[(p + 5)].hh.b1, 0);
                                }
                            }
                        }
                        if (mem[p + 4].ival != 0) {
                            print(321);
                            printscaled(mem[(p + 4)].ival);
                        }
                    }
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 5)].hh.rh);
                        poolptr--;
                    }
                }
                break;
            case 13:
                {
                    if (mem[p].hh.b0 == 0) {
                        printesc(104);
                    } else {
                        if (mem[p].hh.b0 == 1) {
                            printesc(118);
                        } else {
                            printesc(318);
                        }
                    }
                    print(319);
                    printscaled(mem[(p + 3)].ival);
                    printchar(43);
                    printscaled(mem[(p + 2)].ival);
                    print(320);
                    printscaled(mem[(p + 1)].ival);
                    if (mem[p].hh.b0 == 13) {
                        if (mem[p].hh.b1 != 0) {
                            print(286);
                            printint((mem[p].hh.b1 + 1));
                            print(322);
                        }
                        if (mem[p + 6].ival != 0) {
                            print(323);
                            printglue(mem[(p + 6)].ival, mem[(p + 5)].hh.b1, 0);
                        }
                        if (mem[p + 4].ival != 0) {
                            print(324);
                            printglue(mem[(p + 4)].ival, mem[(p + 5)].hh.b0, 0);
                        }
                    } else {
                        g = mem[p + 6].gr;
                        if (g != 0 && mem[p + 5].hh.b0 != 0) {
                            print(325);
                            if (mem[p + 5].hh.b0 == 2) {
                                print(326);
                            }
                            if (abs(glueRatioBits(mem[p + 6].gr)) < 1048576) {
                                print(327);
                            } else {
                                if (abs(g) > 20000) {
                                    if (g > 0) {
                                        printchar(62);
                                    } else {
                                        print(328);
                                    }
                                    printglue((20000 * 65536), mem[(p + 5)].hh.b1, 0);
                                } else {
                                    printglue(cast(int)round((65536 * g)), mem[(p + 5)].hh.b1, 0);
                                }
                            }
                        }
                        if (mem[p + 4].ival != 0) {
                            print(321);
                            printscaled(mem[(p + 4)].ival);
                        }
                    }
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 5)].hh.rh);
                        poolptr--;
                    }
                }
                break;
            case 2:
                {
                    printesc(329);
                    printruledimen(mem[(p + 3)].ival);
                    printchar(43);
                    printruledimen(mem[(p + 2)].ival);
                    print(320);
                    printruledimen(mem[(p + 1)].ival);
                }
                break;
            case 3:
                {
                    printesc(330);
                    printint((mem[p].hh.b1 - 0));
                    print(331);
                    printscaled(mem[(p + 3)].ival);
                    print(332);
                    printspec(mem[(p + 4)].hh.rh, 0);
                    printchar(44);
                    printscaled(mem[(p + 2)].ival);
                    print(333);
                    printint(mem[(p + 1)].ival);
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 4)].hh.lh);
                        poolptr--;
                    }
                }
                break;
            case 8:
                switch (mem[p].hh.b1) {
                case 0:
                    {
                        printwritewhatsit(1285, p);
                        printchar(61);
                        printfilename(mem[(p + 1)].hh.rh, mem[(p + 2)].hh.lh, mem[(p + 2)].hh.rh);
                    }
                    break;
                case 1:
                    {
                        printwritewhatsit(594, p);
                        printmark(mem[(p + 1)].hh.rh);
                    }
                    break;
                case 2:
                    printwritewhatsit(1286, p);
                    break;
                case 3:
                    {
                        printesc(1287);
                        printmark(mem[(p + 1)].hh.rh);
                    }
                    break;
                case 4:
                    {
                        printesc(1289);
                        printint(mem[(p + 1)].hh.rh);
                        print(1292);
                        printint(mem[(p + 1)].hh.b0);
                        printchar(44);
                        printint(mem[(p + 1)].hh.b1);
                        printchar(41);
                    }
                    break;
                default:
                    print(1293);
                }
                break;
            case 10:
                if (mem[p].hh.b1 >= 100) {
                    printesc(338);
                    if (mem[p].hh.b1 == 101) {
                        printchar(99);
                    } else {
                        if (mem[p].hh.b1 == 102) {
                            printchar(120);
                        }
                    }
                    print(339);
                    printspec(mem[(p + 1)].hh.lh, 0);
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 1)].hh.rh);
                        poolptr--;
                    }
                } else {
                    printesc(334);
                    if (mem[p].hh.b1 != 0) {
                        printchar(40);
                        if (mem[p].hh.b1 < 98) {
                            printskipparam((mem[p].hh.b1 - 1));
                        } else {
                            if (mem[p].hh.b1 == 98) {
                                printesc(335);
                            } else {
                                printesc(336);
                            }
                        }
                        printchar(41);
                    }
                    if (mem[p].hh.b1 != 98) {
                        printchar(32);
                        if (mem[p].hh.b1 < 98) {
                            printspec(mem[(p + 1)].hh.lh, 0);
                        } else {
                            printspec(mem[(p + 1)].hh.lh, 337);
                        }
                    }
                }
                break;
            case 11:
                if (mem[p].hh.b1 != 99) {
                    printesc(340);
                    if (mem[p].hh.b1 != 0) {
                        printchar(32);
                    }
                    printscaled(mem[(p + 1)].ival);
                    if (mem[p].hh.b1 == 2) {
                        print(341);
                    }
                } else {
                    printesc(342);
                    printscaled(mem[(p + 1)].ival);
                    print(337);
                }
                break;
            case 9:
                {
                    printesc(343);
                    if (mem[p].hh.b1 == 0) {
                        print(344);
                    } else {
                        print(345);
                    }
                    if (mem[p + 1].ival != 0) {
                        print(346);
                        printscaled(mem[(p + 1)].ival);
                    }
                }
                break;
            case 6:
                {
                    printfontandchar((p + 1));
                    print(347);
                    if (mem[p].hh.b1 > 1) {
                        printchar(124);
                    }
                    fontinshortdisplay = mem[p + 1].hh.b0;
                    shortdisplay(mem[(p + 1)].hh.rh);
                    if ((mem[p].hh.b1 & 1) != 0) {
                        printchar(124);
                    }
                    printchar(41);
                }
                break;
            case 12:
                {
                    printesc(348);
                    printint(mem[(p + 1)].ival);
                }
                break;
            case 7:
                {
                    printesc(349);
                    if (mem[p].hh.b1 > 0) {
                        print(350);
                        printint(mem[p].hh.b1);
                    }
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 1)].hh.lh);
                        poolptr--;
                    }
                    {
                        strpool[poolptr] = 124;
                        poolptr++;
                    }
                    shownodelist(mem[(p + 1)].hh.rh);
                    poolptr--;
                }
                break;
            case 4:
                {
                    printesc(351);
                    printmark(mem[(p + 1)].ival);
                }
                break;
            case 5:
                {
                    printesc(352);
                    {
                        {
                            strpool[poolptr] = 46;
                            poolptr++;
                        }
                        shownodelist(mem[(p + 1)].ival);
                        poolptr--;
                    }
                }
                break;
            case 14:
                printstyle(mem[p].hh.b1);
                break;
            case 15:
                {
                    printesc(525);
                    {
                        strpool[poolptr] = 68;
                        poolptr++;
                    }
                    shownodelist(mem[(p + 1)].hh.lh);
                    poolptr--;
                    {
                        strpool[poolptr] = 84;
                        poolptr++;
                    }
                    shownodelist(mem[(p + 1)].hh.rh);
                    poolptr--;
                    {
                        strpool[poolptr] = 83;
                        poolptr++;
                    }
                    shownodelist(mem[(p + 2)].hh.lh);
                    poolptr--;
                    {
                        strpool[poolptr] = 115;
                        poolptr++;
                    }
                    shownodelist(mem[(p + 2)].hh.rh);
                    poolptr--;
                }
                break;
            case 16:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 17:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 18:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 19:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 20:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 21:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 22:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 23:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 24:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 27:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 26:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 29:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 28:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 30:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 31:
                {
                    switch (mem[p].hh.b0) {
                    case 16:
                        printesc(866);
                        break;
                    case 17:
                        printesc(867);
                        break;
                    case 18:
                        printesc(868);
                        break;
                    case 19:
                        printesc(869);
                        break;
                    case 20:
                        printesc(870);
                        break;
                    case 21:
                        printesc(871);
                        break;
                    case 22:
                        printesc(872);
                        break;
                    case 23:
                        printesc(873);
                        break;
                    case 27:
                        printesc(874);
                        break;
                    case 26:
                        printesc(875);
                        break;
                    case 29:
                        printesc(539);
                        break;
                    case 24:
                        {
                            printesc(533);
                            printdelimiter((p + 4));
                        }
                        break;
                    case 28:
                        {
                            printesc(508);
                            printfamandchar((p + 4));
                        }
                        break;
                    case 30:
                        {
                            printesc(876);
                            printdelimiter((p + 1));
                        }
                        break;
                    case 31:
                        {
                            printesc(877);
                            printdelimiter((p + 1));
                        }
                        break;
                    default:
                        break;
                    }
                    if (mem[p].hh.b1 != 0) {
                        if (mem[p].hh.b1 == 1) {
                            printesc(878);
                        } else {
                            printesc(879);
                        }
                    }
                    if (mem[p].hh.b0 < 30) {
                        printsubsidiarydata((p + 1), 46);
                    }
                    printsubsidiarydata((p + 2), 94);
                    printsubsidiarydata((p + 3), 95);
                }
                break;
            case 25:
                {
                    printesc(880);
                    if (mem[p + 1].ival == 1073741824) {
                        print(881);
                    } else {
                        printscaled(mem[(p + 1)].ival);
                    }
                    if (mem[p + 4].qqqq.b0 != 0 || mem[p + 4].qqqq.b1 != 0 || mem[p + 4].qqqq.b2 != 0 || mem[p + 4].qqqq.b3 != 0) {
                        print(882);
                        printdelimiter((p + 4));
                    }
                    if (mem[p + 5].qqqq.b0 != 0 || mem[p + 5].qqqq.b1 != 0 || mem[p + 5].qqqq.b2 != 0 || mem[p + 5].qqqq.b3 != 0) {
                        print(883);
                        printdelimiter((p + 5));
                    }
                    printsubsidiarydata((p + 2), 92);
                    printsubsidiarydata((p + 3), 47);
                }
                break;
            default:
                print(317);
            }
        }
        p = mem[p].hh.rh;
    }
}
/// §198 — showbox  (TeX.p:899)
void showbox(int p)
{
    depththreshold = eqtb[showboxdepthCode].ival;
    breadthmax = eqtb[showboxbreadthCode].ival;
    if (breadthmax <= 0) {
        breadthmax = 5;
    }
    if (poolptr + depththreshold >= poolsize) {
        depththreshold = poolsize - poolptr - 1;
    }
    shownodelist(p);
    println();
}
/// §200 — deletetokenref  (TeX.p:904)
void deletetokenref(int p)
{
    if (mem[p].hh.lh == 0) {
        flushlist(p);
    } else {
        mem[p].hh.lh = cast(ushort)(mem[p].hh.lh - 1);
    }
}
/// §201 — deleteglueref  (TeX.p:906)
void deleteglueref(int p)
{
    if (mem[p].hh.rh == 0) {
        freenode(p, 4);
    } else {
        mem[p].hh.rh = cast(ushort)(mem[p].hh.rh - 1);
    }
}
/// §202 — flushnodelist  (TeX.p:908)
void flushnodelist(int p)
{
    int q;
    while (p != 0) {
        q = mem[p].hh.rh;
        if (p >= himemmin) {
            mem[p].hh.rh = cast(ushort)(avail);
            avail = p;
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                {
                    flushnodelist(mem[(p + 5)].hh.rh);
                    freenode(p, 7);
                    goto done;
                }
                break;
            case 1:
                {
                    flushnodelist(mem[(p + 5)].hh.rh);
                    freenode(p, 7);
                    goto done;
                }
                break;
            case 13:
                {
                    flushnodelist(mem[(p + 5)].hh.rh);
                    freenode(p, 7);
                    goto done;
                }
                break;
            case 2:
                {
                    freenode(p, 4);
                    goto done;
                }
                break;
            case 3:
                {
                    flushnodelist(mem[(p + 4)].hh.lh);
                    deleteglueref(mem[(p + 4)].hh.rh);
                    freenode(p, 5);
                    goto done;
                }
                break;
            case 8:
                {
                    switch (mem[p].hh.b1) {
                    case 0:
                        freenode(p, 3);
                        break;
                    case 1:
                        {
                            deletetokenref(mem[(p + 1)].hh.rh);
                            freenode(p, 2);
                            goto done;
                        }
                        break;
                    case 3:
                        {
                            deletetokenref(mem[(p + 1)].hh.rh);
                            freenode(p, 2);
                            goto done;
                        }
                        break;
                    case 2:
                        freenode(p, 2);
                        break;
                    case 4:
                        freenode(p, 2);
                        break;
                    default:
                        confusion(1295);
                    }
                    goto done;
                }
                break;
            case 10:
                {
                    {
                        if (mem[mem[p + 1].hh.lh].hh.rh == 0) {
                            freenode(mem[(p + 1)].hh.lh, 4);
                        } else {
                            mem[mem[p + 1].hh.lh].hh.rh = cast(ushort)(mem[mem[p + 1].hh.lh].hh.rh - 1);
                        }
                    }
                    if (mem[p + 1].hh.rh != 0) {
                        flushnodelist(mem[(p + 1)].hh.rh);
                    }
                }
                break;
            case 11:
                {}
                break;
            case 9:
                {}
                break;
            case 12:
                {}
                break;
            case 6:
                flushnodelist(mem[(p + 1)].hh.rh);
                break;
            case 4:
                deletetokenref(mem[(p + 1)].ival);
                break;
            case 7:
                {
                    flushnodelist(mem[(p + 1)].hh.lh);
                    flushnodelist(mem[(p + 1)].hh.rh);
                }
                break;
            case 5:
                flushnodelist(mem[(p + 1)].ival);
                break;
            case 14:
                {
                    freenode(p, 3);
                    goto done;
                }
                break;
            case 15:
                {
                    flushnodelist(mem[(p + 1)].hh.lh);
                    flushnodelist(mem[(p + 1)].hh.rh);
                    flushnodelist(mem[(p + 2)].hh.lh);
                    flushnodelist(mem[(p + 2)].hh.rh);
                    freenode(p, 3);
                    goto done;
                }
                break;
            case 16:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 17:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 18:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 19:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 20:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 21:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 22:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 23:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 24:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 27:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 26:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 29:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 28:
                {
                    if (mem[p + 1].hh.rh >= 2) {
                        flushnodelist(mem[(p + 1)].hh.lh);
                    }
                    if (mem[p + 2].hh.rh >= 2) {
                        flushnodelist(mem[(p + 2)].hh.lh);
                    }
                    if (mem[p + 3].hh.rh >= 2) {
                        flushnodelist(mem[(p + 3)].hh.lh);
                    }
                    if (mem[p].hh.b0 == 24) {
                        freenode(p, 5);
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            freenode(p, 5);
                        } else {
                            freenode(p, 4);
                        }
                    }
                    goto done;
                }
                break;
            case 30:
                {
                    freenode(p, 4);
                    goto done;
                }
                break;
            case 31:
                {
                    freenode(p, 4);
                    goto done;
                }
                break;
            case 25:
                {
                    flushnodelist(mem[(p + 2)].hh.lh);
                    flushnodelist(mem[(p + 3)].hh.lh);
                    freenode(p, 6);
                    goto done;
                }
                break;
            default:
                confusion(353);
            }
            freenode(p, 2);
            done:
            {}
        }
        p = q;
    }
}
/// §204 — copynodelist  (TeX.p:937)
int copynodelist(int p)
{
    int h;
    int q;
    int r;
    int words;
    h = getavail;
    q = h;
    while (p != 0) {
        words = 1;
        if (p >= himemmin) {
            r = getavail;
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                {
                    r = getnode(7);
                    mem[r + 6] = mem[p + 6];
                    mem[r + 5] = mem[p + 5];
                    mem[r + 5].hh.rh = cast(ushort)(copynodelist(mem[p + 5].hh.rh));
                    words = 5;
                }
                break;
            case 1:
                {
                    r = getnode(7);
                    mem[r + 6] = mem[p + 6];
                    mem[r + 5] = mem[p + 5];
                    mem[r + 5].hh.rh = cast(ushort)(copynodelist(mem[p + 5].hh.rh));
                    words = 5;
                }
                break;
            case 13:
                {
                    r = getnode(7);
                    mem[r + 6] = mem[p + 6];
                    mem[r + 5] = mem[p + 5];
                    mem[r + 5].hh.rh = cast(ushort)(copynodelist(mem[p + 5].hh.rh));
                    words = 5;
                }
                break;
            case 2:
                {
                    r = getnode(4);
                    words = 4;
                }
                break;
            case 3:
                {
                    r = getnode(5);
                    mem[r + 4] = mem[p + 4];
                    mem[mem[p + 4].hh.rh].hh.rh = cast(ushort)(mem[mem[p + 4].hh.rh].hh.rh + 1);
                    mem[r + 4].hh.lh = cast(ushort)(copynodelist(mem[p + 4].hh.lh));
                    words = 4;
                }
                break;
            case 8:
                switch (mem[p].hh.b1) {
                case 0:
                    {
                        r = getnode(3);
                        words = 3;
                    }
                    break;
                case 1:
                    {
                        r = getnode(2);
                        mem[mem[p + 1].hh.rh].hh.lh = cast(ushort)(mem[mem[p + 1].hh.rh].hh.lh + 1);
                        words = 2;
                    }
                    break;
                case 3:
                    {
                        r = getnode(2);
                        mem[mem[p + 1].hh.rh].hh.lh = cast(ushort)(mem[mem[p + 1].hh.rh].hh.lh + 1);
                        words = 2;
                    }
                    break;
                case 2:
                    {
                        r = getnode(2);
                        words = 2;
                    }
                    break;
                case 4:
                    {
                        r = getnode(2);
                        words = 2;
                    }
                    break;
                default:
                    confusion(1294);
                }
                break;
            case 10:
                {
                    r = getnode(2);
                    mem[mem[p + 1].hh.lh].hh.rh = cast(ushort)(mem[mem[p + 1].hh.lh].hh.rh + 1);
                    mem[r + 1].hh.lh = cast(ushort)(mem[p + 1].hh.lh);
                    mem[r + 1].hh.rh = cast(ushort)(copynodelist(mem[p + 1].hh.rh));
                }
                break;
            case 11:
                {
                    r = getnode(2);
                    words = 2;
                }
                break;
            case 9:
                {
                    r = getnode(2);
                    words = 2;
                }
                break;
            case 12:
                {
                    r = getnode(2);
                    words = 2;
                }
                break;
            case 6:
                {
                    r = getnode(2);
                    mem[r + 1] = mem[p + 1];
                    mem[r + 1].hh.rh = cast(ushort)(copynodelist(mem[p + 1].hh.rh));
                }
                break;
            case 7:
                {
                    r = getnode(2);
                    mem[r + 1].hh.lh = cast(ushort)(copynodelist(mem[p + 1].hh.lh));
                    mem[r + 1].hh.rh = cast(ushort)(copynodelist(mem[p + 1].hh.rh));
                }
                break;
            case 4:
                {
                    r = getnode(2);
                    mem[mem[p + 1].ival].hh.lh = cast(ushort)(mem[mem[p + 1].ival].hh.lh + 1);
                    words = 2;
                }
                break;
            case 5:
                {
                    r = getnode(2);
                    mem[r + 1].ival = copynodelist(mem[p + 1].ival);
                }
                break;
            default:
                confusion(354);
            }
        }
        while (words > 0) {
            words--;
            mem[r + words] = mem[p + words];
        }
        mem[q].hh.rh = cast(ushort)(r);
        q = r;
        p = mem[p].hh.rh;
    }
    mem[q].hh.rh = cast(ushort)(0);
    q = mem[h].hh.rh;
    {
        mem[h].hh.rh = cast(ushort)(avail);
        avail = h;
    }
    return q;
}
/// §211 — printmode  (TeX.p:965)
void printmode(int m)
{
    if (m > 0) {
        switch (m / 101) {
        case 0:
            print(355);
            break;
        case 1:
            print(356);
            break;
        case 2:
            print(357);
            break;
        default:
            break;
        }
    } else {
        if (m == 0) {
            print(358);
        } else {
            switch (-m / 101) {
            case 0:
                print(359);
                break;
            case 1:
                print(360);
                break;
            case 2:
                print(343);
                break;
            default:
                break;
            }
        }
    }
    print(361);
}
/// §216 — pushnest  (TeX.p:970)
void pushnest()
{
    if (nestptr > maxneststack) {
        maxneststack = nestptr;
        if (nestptr == nestsize) {
            overflow(362, nestsize);
        }
    }
    nest[nestptr] = curlist;
    nestptr++;
    curlist.headfield = getavail;
    curlist.tailfield = curlist.headfield;
    curlist.pgfield = 0;
    curlist.mlfield = line;
}
/// §217 — popnest  (TeX.p:975)
void popnest()
{
    {
        mem[curlist.headfield].hh.rh = cast(ushort)(avail);
        avail = curlist.headfield;
    }
    nestptr--;
    curlist = nest[nestptr];
}
/// §218 — showactivities  (TeX.p:979)
void showactivities()
{
    int p;
    int m;
    memoryword a;
    int q;
    int r;
    int t;
    nest[nestptr] = curlist;
    printnl(338);
    println();
    for (p = nestptr; p >= 0; p--) {
        m = nest[p].modefield;
        a = nest[p].auxfield;
        printnl(363);
        printmode(m);
        print(364);
        printint(abs(nest[p].mlfield));
        if (m == 102) {
            if (nest[p].pgfield != 8585216) {
                print(365);
                printint((nest[p].pgfield % 65536));
                print(366);
                printint((nest[p].pgfield / 4194304));
                printchar(44);
                printint(((nest[p].pgfield / 65536) % 64));
                printchar(41);
            }
        }
        if (nest[p].mlfield < 0) {
            print(367);
        }
        if (p == 0) {
            if (pageHead != pagetail) {
                printnl(980);
                if (outputactive) {
                    print(981);
                }
                showbox(mem[pageHead].hh.rh);
                if (pagecontents > 0) {
                    printnl(982);
                    printtotals();
                    printnl(983);
                    printscaled(pagesofar[0]);
                    r = mem[memTop].hh.rh;
                    while (r != memTop) {
                        println();
                        printesc(330);
                        t = mem[r].hh.b1 - 0;
                        printint(t);
                        print(984);
                        if (eqtb[countBase + t].ival == 1000) {
                            t = mem[r + 3].ival;
                        } else {
                            t = xovern(mem[r + 3].ival, 1000) * eqtb[countBase + t].ival;
                        }
                        printscaled(t);
                        if (mem[r].hh.b0 == 1) {
                            q = pageHead;
                            t = 0;
                            do {
                                q = mem[q].hh.rh;
                                if (mem[q].hh.b0 == 3 && mem[q].hh.b1 == mem[r].hh.b1) {
                                    t++;
                                }
                            } while (!(q == mem[r + 1].hh.lh));
                            print(985);
                            printint(t);
                            print(986);
                        }
                        r = mem[r].hh.rh;
                    }
                }
            }
            if (mem[contributionHead].hh.rh != 0) {
                printnl(368);
            }
        }
        showbox(mem[nest[p].headfield].hh.rh);
        switch (abs(m) / 101) {
        case 0:
            {
                printnl(369);
                if (a.ival <= -65536000) {
                    print(370);
                } else {
                    printscaled(a.ival);
                }
                if (nest[p].pgfield != 0) {
                    print(371);
                    printint(nest[p].pgfield);
                    print(372);
                    if (nest[p].pgfield != 1) {
                        printchar(115);
                    }
                }
            }
            break;
        case 1:
            {
                printnl(373);
                printint(a.hh.lh);
                if (m > 0) {
                    if (a.hh.rh > 0) {
                        print(374);
                        printint(a.hh.rh);
                    }
                }
            }
            break;
        case 2:
            if (a.ival != 0) {
                print(375);
                showbox(a.ival);
            }
            break;
        default:
            break;
        }
    }
}
/// §237 — printparam  (TeX.p:1010)
void printparam(int n)
{
    switch (n) {
    case 0:
        printesc(420);
        break;
    case 1:
        printesc(421);
        break;
    case 2:
        printesc(422);
        break;
    case 3:
        printesc(423);
        break;
    case 4:
        printesc(424);
        break;
    case 5:
        printesc(425);
        break;
    case 6:
        printesc(426);
        break;
    case 7:
        printesc(427);
        break;
    case 8:
        printesc(428);
        break;
    case 9:
        printesc(429);
        break;
    case 10:
        printesc(430);
        break;
    case 11:
        printesc(431);
        break;
    case 12:
        printesc(432);
        break;
    case 13:
        printesc(433);
        break;
    case 14:
        printesc(434);
        break;
    case 15:
        printesc(435);
        break;
    case 16:
        printesc(436);
        break;
    case 17:
        printesc(437);
        break;
    case 18:
        printesc(438);
        break;
    case 19:
        printesc(439);
        break;
    case 20:
        printesc(440);
        break;
    case 21:
        printesc(441);
        break;
    case 22:
        printesc(442);
        break;
    case 23:
        printesc(443);
        break;
    case 24:
        printesc(444);
        break;
    case 25:
        printesc(445);
        break;
    case 26:
        printesc(446);
        break;
    case 27:
        printesc(447);
        break;
    case 28:
        printesc(448);
        break;
    case 29:
        printesc(449);
        break;
    case 30:
        printesc(450);
        break;
    case 31:
        printesc(451);
        break;
    case 32:
        printesc(452);
        break;
    case 33:
        printesc(453);
        break;
    case 34:
        printesc(454);
        break;
    case 35:
        printesc(455);
        break;
    case 36:
        printesc(456);
        break;
    case 37:
        printesc(457);
        break;
    case 38:
        printesc(458);
        break;
    case 39:
        printesc(459);
        break;
    case 40:
        printesc(460);
        break;
    case 41:
        printesc(461);
        break;
    case 42:
        printesc(462);
        break;
    case 43:
        printesc(463);
        break;
    case 44:
        printesc(464);
        break;
    case 45:
        printesc(465);
        break;
    case 46:
        printesc(466);
        break;
    case 47:
        printesc(467);
        break;
    case 48:
        printesc(468);
        break;
    case 49:
        printesc(469);
        break;
    case 50:
        printesc(470);
        break;
    case 51:
        printesc(471);
        break;
    case 52:
        printesc(472);
        break;
    case 53:
        printesc(473);
        break;
    case 54:
        printesc(474);
        break;
    default:
        print(475);
    }
}
/// §241 — fixdateandtime  (TeX.p:1025)
void fixdateandtime()
{
    systime = 12 * 60;
    sysday = 4;
    sysmonth = 7;
    sysyear = 1776;
    eqtb[timeCode].ival = systime;
    eqtb[dayCode].ival = sysday;
    eqtb[monthCode].ival = sysmonth;
    eqtb[yearCode].ival = sysyear;
}
/// §245 — begindiagnostic  (TeX.p:1028)
void begindiagnostic()
{
    oldsetting = selector;
    if (eqtb[tracingonlineCode].ival <= 0 && selector == 19) {
        selector--;
        if (history == 0) {
            history = 1;
        }
    }
}
/// §245 — enddiagnostic  (TeX.p:1032)
void enddiagnostic(bool blankline)
{
    printnl(338);
    if (blankline) {
        println();
    }
    selector = oldsetting;
}
/// §247 — printlengthparam  (TeX.p:1034)
void printlengthparam(int n)
{
    switch (n) {
    case 0:
        printesc(478);
        break;
    case 1:
        printesc(479);
        break;
    case 2:
        printesc(480);
        break;
    case 3:
        printesc(481);
        break;
    case 4:
        printesc(482);
        break;
    case 5:
        printesc(483);
        break;
    case 6:
        printesc(484);
        break;
    case 7:
        printesc(485);
        break;
    case 8:
        printesc(486);
        break;
    case 9:
        printesc(487);
        break;
    case 10:
        printesc(488);
        break;
    case 11:
        printesc(489);
        break;
    case 12:
        printesc(490);
        break;
    case 13:
        printesc(491);
        break;
    case 14:
        printesc(492);
        break;
    case 15:
        printesc(493);
        break;
    case 16:
        printesc(494);
        break;
    case 17:
        printesc(495);
        break;
    case 18:
        printesc(496);
        break;
    case 19:
        printesc(497);
        break;
    case 20:
        printesc(498);
        break;
    default:
        print(499);
    }
}
/// §298 — printcmdchr  (TeX.p:1041)
void printcmdchr(int cmd, int chrcode)
{
    switch (cmd) {
    case 1:
        {
            print(557);
            print(chrcode);
        }
        break;
    case 2:
        {
            print(558);
            print(chrcode);
        }
        break;
    case 3:
        {
            print(559);
            print(chrcode);
        }
        break;
    case 6:
        {
            print(560);
            print(chrcode);
        }
        break;
    case 7:
        {
            print(561);
            print(chrcode);
        }
        break;
    case 8:
        {
            print(562);
            print(chrcode);
        }
        break;
    case 9:
        print(563);
        break;
    case 10:
        {
            print(564);
            print(chrcode);
        }
        break;
    case 11:
        {
            print(565);
            print(chrcode);
        }
        break;
    case 12:
        {
            print(566);
            print(chrcode);
        }
        break;
    case 75:
        if (chrcode < 2900) {
            printskipparam((chrcode - 2882));
        } else {
            if (chrcode < 3156) {
                printesc(395);
                printint((chrcode - 2900));
            } else {
                printesc(396);
                printint((chrcode - 3156));
            }
        }
        break;
    case 76:
        if (chrcode < 2900) {
            printskipparam((chrcode - 2882));
        } else {
            if (chrcode < 3156) {
                printesc(395);
                printint((chrcode - 2900));
            } else {
                printesc(396);
                printint((chrcode - 3156));
            }
        }
        break;
    case 72:
        if (chrcode >= 3422) {
            printesc(407);
            printint((chrcode - 3422));
        } else {
            switch (chrcode) {
            case 3413:
                printesc(398);
                break;
            case 3414:
                printesc(399);
                break;
            case 3415:
                printesc(400);
                break;
            case 3416:
                printesc(401);
                break;
            case 3417:
                printesc(402);
                break;
            case 3418:
                printesc(403);
                break;
            case 3419:
                printesc(404);
                break;
            case 3420:
                printesc(405);
                break;
            default:
                printesc(406);
            }
        }
        break;
    case 73:
        if (chrcode < 5318) {
            printparam((chrcode - 5263));
        } else {
            printesc(476);
            printint((chrcode - 5318));
        }
        break;
    case 74:
        if (chrcode < 5851) {
            printlengthparam((chrcode - 5830));
        } else {
            printesc(500);
            printint((chrcode - 5851));
        }
        break;
    case 45:
        printesc(508);
        break;
    case 90:
        printesc(509);
        break;
    case 40:
        printesc(510);
        break;
    case 41:
        printesc(511);
        break;
    case 77:
        printesc(519);
        break;
    case 61:
        printesc(512);
        break;
    case 42:
        printesc(531);
        break;
    case 16:
        printesc(513);
        break;
    case 107:
        printesc(504);
        break;
    case 88:
        printesc(518);
        break;
    case 15:
        printesc(514);
        break;
    case 92:
        printesc(515);
        break;
    case 67:
        printesc(505);
        break;
    case 62:
        printesc(516);
        break;
    case 64:
        printesc(32);
        break;
    case 102:
        printesc(517);
        break;
    case 32:
        printesc(520);
        break;
    case 36:
        printesc(521);
        break;
    case 39:
        printesc(522);
        break;
    case 37:
        printesc(330);
        break;
    case 44:
        printesc(47);
        break;
    case 18:
        printesc(351);
        break;
    case 46:
        printesc(523);
        break;
    case 17:
        printesc(524);
        break;
    case 54:
        printesc(525);
        break;
    case 91:
        printesc(526);
        break;
    case 34:
        printesc(527);
        break;
    case 65:
        printesc(528);
        break;
    case 103:
        printesc(529);
        break;
    case 55:
        printesc(335);
        break;
    case 63:
        printesc(530);
        break;
    case 66:
        printesc(533);
        break;
    case 96:
        printesc(534);
        break;
    case 0:
        printesc(535);
        break;
    case 98:
        printesc(536);
        break;
    case 80:
        printesc(532);
        break;
    case 84:
        printesc(408);
        break;
    case 109:
        printesc(537);
        break;
    case 71:
        printesc(407);
        break;
    case 38:
        printesc(352);
        break;
    case 33:
        printesc(538);
        break;
    case 56:
        printesc(539);
        break;
    case 35:
        printesc(540);
        break;
    case 13:
        printesc(597);
        break;
    case 104:
        if (chrcode == 0) {
            printesc(629);
        } else {
            printesc(630);
        }
        break;
    case 110:
        switch (chrcode) {
        case 1:
            printesc(632);
            break;
        case 2:
            printesc(633);
            break;
        case 3:
            printesc(634);
            break;
        case 4:
            printesc(635);
            break;
        default:
            printesc(631);
        }
        break;
    case 89:
        if (chrcode == 0) {
            printesc(476);
        } else {
            if (chrcode == 1) {
                printesc(500);
            } else {
                if (chrcode == 2) {
                    printesc(395);
                } else {
                    printesc(396);
                }
            }
        }
        break;
    case 79:
        if (chrcode == 1) {
            printesc(669);
        } else {
            printesc(668);
        }
        break;
    case 82:
        if (chrcode == 0) {
            printesc(670);
        } else {
            printesc(671);
        }
        break;
    case 83:
        if (chrcode == 1) {
            printesc(672);
        } else {
            if (chrcode == 3) {
                printesc(673);
            } else {
                printesc(674);
            }
        }
        break;
    case 70:
        switch (chrcode) {
        case 0:
            printesc(675);
            break;
        case 1:
            printesc(676);
            break;
        case 2:
            printesc(677);
            break;
        case 3:
            printesc(678);
            break;
        default:
            printesc(679);
        }
        break;
    case 108:
        switch (chrcode) {
        case 0:
            printesc(735);
            break;
        case 1:
            printesc(736);
            break;
        case 2:
            printesc(737);
            break;
        case 3:
            printesc(738);
            break;
        case 4:
            printesc(739);
            break;
        default:
            printesc(740);
        }
        break;
    case 105:
        switch (chrcode) {
        case 1:
            printesc(758);
            break;
        case 2:
            printesc(759);
            break;
        case 3:
            printesc(760);
            break;
        case 4:
            printesc(761);
            break;
        case 5:
            printesc(762);
            break;
        case 6:
            printesc(763);
            break;
        case 7:
            printesc(764);
            break;
        case 8:
            printesc(765);
            break;
        case 9:
            printesc(766);
            break;
        case 10:
            printesc(767);
            break;
        case 11:
            printesc(768);
            break;
        case 12:
            printesc(769);
            break;
        case 13:
            printesc(770);
            break;
        case 14:
            printesc(771);
            break;
        case 15:
            printesc(772);
            break;
        case 16:
            printesc(773);
            break;
        default:
            printesc(757);
        }
        break;
    case 106:
        if (chrcode == 2) {
            printesc(774);
        } else {
            if (chrcode == 4) {
                printesc(775);
            } else {
                printesc(776);
            }
        }
        break;
    case 4:
        if (chrcode == 256) {
            printesc(898);
        } else {
            print(902);
            print(chrcode);
        }
        break;
    case 5:
        if (chrcode == 257) {
            printesc(899);
        } else {
            printesc(900);
        }
        break;
    case 81:
        switch (chrcode) {
        case 0:
            printesc(970);
            break;
        case 1:
            printesc(971);
            break;
        case 2:
            printesc(972);
            break;
        case 3:
            printesc(973);
            break;
        case 4:
            printesc(974);
            break;
        case 5:
            printesc(975);
            break;
        case 6:
            printesc(976);
            break;
        default:
            printesc(977);
        }
        break;
    case 14:
        if (chrcode == 1) {
            printesc(1026);
        } else {
            printesc(1025);
        }
        break;
    case 26:
        switch (chrcode) {
        case 4:
            printesc(1027);
            break;
        case 0:
            printesc(1028);
            break;
        case 1:
            printesc(1029);
            break;
        case 2:
            printesc(1030);
            break;
        default:
            printesc(1031);
        }
        break;
    case 27:
        switch (chrcode) {
        case 4:
            printesc(1032);
            break;
        case 0:
            printesc(1033);
            break;
        case 1:
            printesc(1034);
            break;
        case 2:
            printesc(1035);
            break;
        default:
            printesc(1036);
        }
        break;
    case 28:
        printesc(336);
        break;
    case 29:
        printesc(340);
        break;
    case 30:
        printesc(342);
        break;
    case 21:
        if (chrcode == 1) {
            printesc(1054);
        } else {
            printesc(1055);
        }
        break;
    case 22:
        if (chrcode == 1) {
            printesc(1056);
        } else {
            printesc(1057);
        }
        break;
    case 20:
        switch (chrcode) {
        case 0:
            printesc(409);
            break;
        case 1:
            printesc(1058);
            break;
        case 2:
            printesc(1059);
            break;
        case 3:
            printesc(965);
            break;
        case 4:
            printesc(1060);
            break;
        case 5:
            printesc(967);
            break;
        default:
            printesc(1061);
        }
        break;
    case 31:
        if (chrcode == 100) {
            printesc(1063);
        } else {
            if (chrcode == 101) {
                printesc(1064);
            } else {
                if (chrcode == 102) {
                    printesc(1065);
                } else {
                    printesc(1062);
                }
            }
        }
        break;
    case 43:
        if (chrcode == 0) {
            printesc(1081);
        } else {
            printesc(1080);
        }
        break;
    case 25:
        if (chrcode == 10) {
            printesc(1092);
        } else {
            if (chrcode == 11) {
                printesc(1091);
            } else {
                printesc(1090);
            }
        }
        break;
    case 23:
        if (chrcode == 1) {
            printesc(1094);
        } else {
            printesc(1093);
        }
        break;
    case 24:
        if (chrcode == 1) {
            printesc(1096);
        } else {
            printesc(1095);
        }
        break;
    case 47:
        if (chrcode == 1) {
            printesc(45);
        } else {
            printesc(349);
        }
        break;
    case 48:
        if (chrcode == 1) {
            printesc(1128);
        } else {
            printesc(1127);
        }
        break;
    case 50:
        switch (chrcode) {
        case 16:
            printesc(866);
            break;
        case 17:
            printesc(867);
            break;
        case 18:
            printesc(868);
            break;
        case 19:
            printesc(869);
            break;
        case 20:
            printesc(870);
            break;
        case 21:
            printesc(871);
            break;
        case 22:
            printesc(872);
            break;
        case 23:
            printesc(873);
            break;
        case 26:
            printesc(875);
            break;
        default:
            printesc(874);
        }
        break;
    case 51:
        if (chrcode == 1) {
            printesc(878);
        } else {
            if (chrcode == 2) {
                printesc(879);
            } else {
                printesc(1129);
            }
        }
        break;
    case 53:
        printstyle(chrcode);
        break;
    case 52:
        switch (chrcode) {
        case 1:
            printesc(1148);
            break;
        case 2:
            printesc(1149);
            break;
        case 3:
            printesc(1150);
            break;
        case 4:
            printesc(1151);
            break;
        case 5:
            printesc(1152);
            break;
        default:
            printesc(1147);
        }
        break;
    case 49:
        if (chrcode == 30) {
            printesc(876);
        } else {
            printesc(877);
        }
        break;
    case 93:
        if (chrcode == 1) {
            printesc(1171);
        } else {
            if (chrcode == 2) {
                printesc(1172);
            } else {
                printesc(1173);
            }
        }
        break;
    case 97:
        if (chrcode == 0) {
            printesc(1174);
        } else {
            if (chrcode == 1) {
                printesc(1175);
            } else {
                if (chrcode == 2) {
                    printesc(1176);
                } else {
                    printesc(1177);
                }
            }
        }
        break;
    case 94:
        if (chrcode != 0) {
            printesc(1192);
        } else {
            printesc(1191);
        }
        break;
    case 95:
        switch (chrcode) {
        case 0:
            printesc(1193);
            break;
        case 1:
            printesc(1194);
            break;
        case 2:
            printesc(1195);
            break;
        case 3:
            printesc(1196);
            break;
        case 4:
            printesc(1197);
            break;
        case 5:
            printesc(1198);
            break;
        default:
            printesc(1199);
        }
        break;
    case 68:
        {
            printesc(513);
            printhex(chrcode);
        }
        break;
    case 69:
        {
            printesc(524);
            printhex(chrcode);
        }
        break;
    case 85:
        if (chrcode == 3983) {
            printesc(415);
        } else {
            if (chrcode == 5007) {
                printesc(419);
            } else {
                if (chrcode == 4239) {
                    printesc(416);
                } else {
                    if (chrcode == 4495) {
                        printesc(417);
                    } else {
                        if (chrcode == 4751) {
                            printesc(418);
                        } else {
                            printesc(477);
                        }
                    }
                }
            }
        }
        break;
    case 86:
        printsize((chrcode - 3935));
        break;
    case 99:
        if (chrcode == 1) {
            printesc(953);
        } else {
            printesc(941);
        }
        break;
    case 78:
        if (chrcode == 0) {
            printesc(1217);
        } else {
            printesc(1218);
        }
        break;
    case 87:
        {
            print(1226);
            slowprint(fontname[chrcode]);
            if (fontsize[chrcode] != fontdsize[chrcode]) {
                print(741);
                printscaled(fontsize[chrcode]);
                print(397);
            }
        }
        break;
    case 100:
        switch (chrcode) {
        case 0:
            printesc(274);
            break;
        case 1:
            printesc(275);
            break;
        case 2:
            printesc(276);
            break;
        default:
            printesc(1227);
        }
        break;
    case 60:
        if (chrcode == 0) {
            printesc(1229);
        } else {
            printesc(1228);
        }
        break;
    case 58:
        if (chrcode == 0) {
            printesc(1230);
        } else {
            printesc(1231);
        }
        break;
    case 57:
        if (chrcode == 4239) {
            printesc(1237);
        } else {
            printesc(1238);
        }
        break;
    case 19:
        switch (chrcode) {
        case 1:
            printesc(1240);
            break;
        case 2:
            printesc(1241);
            break;
        case 3:
            printesc(1242);
            break;
        default:
            printesc(1239);
        }
        break;
    case 101:
        print(1249);
        break;
    case 111:
        print(1250);
        break;
    case 112:
        printesc(1251);
        break;
    case 113:
        printesc(1252);
        break;
    case 114:
        {
            printesc(1171);
            printesc(1252);
        }
        break;
    case 115:
        printesc(1253);
        break;
    case 59:
        switch (chrcode) {
        case 0:
            printesc(1285);
            break;
        case 1:
            printesc(594);
            break;
        case 2:
            printesc(1286);
            break;
        case 3:
            printesc(1287);
            break;
        case 4:
            printesc(1288);
            break;
        case 5:
            printesc(1289);
            break;
        default:
            print(1290);
        }
        break;
    default:
        print(567);
    }
}
/// §259 — idlookup  (TeX.p:1200)
int idlookup(int j, int l)
{
    int h;
    int d;
    int p;
    int k;
    h = buffer[j];
    for (k = j + 1; k <= j + l - 1; k++) {
        h = h + h + buffer[k];
        while (h >= hashPrime) {
            h -= hashPrime;
        }
    }
    p = h + hashBase;
    while (true) {
        if (hash[p].rh > 0) {
            if (strstart[hash[p].rh + 1] - strstart[hash[p].rh] == l) {
                if (streqbuf(hash[p].rh, j)) {
                    goto done;
                }
            }
        }
        if (hash[p].lh == 0) {
            if (nonewcontrolsequence) {
                p = undefinedControlSequence;
            } else {
                if (hash[p].rh > 0) {
                    do {
                        if (hashused == hashBase) {
                            overflow(503, hashSize);
                        }
                        hashused--;
                    } while (!(hash[hashused].rh == 0));
                    hash[p].lh = cast(ushort)(hashused);
                    p = hashused;
                }
                {
                    if (poolptr + l > poolsize) {
                        overflow(257, (poolsize - initpoolptr));
                    }
                }
                d = poolptr - strstart[strptr];
                while (poolptr > strstart[strptr]) {
                    poolptr--;
                    strpool[poolptr + l] = strpool[poolptr];
                }
                for (k = j; k <= j + l - 1; k++) {
                    strpool[poolptr] = buffer[k];
                    poolptr++;
                }
                hash[p].rh = cast(ushort)(makestring);
                poolptr += d;
            }
            goto done;
        }
        p = hash[p].lh;
    }
    done:
    return p;
}
/// §264 — primitive  (TeX.p:1217)
void primitive(int s, int c, int o)
{
    int k;
    int j;
    int l;
    if (s < 256) {
        curval = s + 257;
    } else {
        k = strstart[s];
        l = strstart[s + 1] - k;
        for (j = 0; j <= l - 1; j++) {
            buffer[j] = strpool[k + j];
        }
        curval = idlookup(0, l);
        {
            strptr--;
            poolptr = strstart[strptr];
        }
        hash[curval].rh = cast(ushort)(s);
    }
    eqtb[curval].hh.b1 = cast(ubyte)(1);
    eqtb[curval].hh.b0 = cast(ubyte)(c);
    eqtb[curval].hh.rh = cast(ushort)(o);
}
/// §274 — newsavelevel  (TeX.p:1224)
void newsavelevel(int c)
{
    if (saveptr > maxsavestack) {
        maxsavestack = saveptr;
        if (maxsavestack > savesize - 6) {
            overflow(541, savesize);
        }
    }
    savestack[saveptr].hh.b0 = cast(ubyte)(3);
    savestack[saveptr].hh.b1 = cast(ubyte)(curgroup);
    savestack[saveptr].hh.rh = cast(ushort)(curboundary);
    if (curlevel == 255) {
        overflow(542, 255);
    }
    curboundary = saveptr;
    curlevel++;
    saveptr++;
    curgroup = c;
}
/// §275 — eqdestroy  (TeX.p:1231)
void eqdestroy(memoryword w)
{
    int q;
    switch (w.hh.b0) {
    case 111:
        deletetokenref(w.hh.rh);
        break;
    case 112:
        deletetokenref(w.hh.rh);
        break;
    case 113:
        deletetokenref(w.hh.rh);
        break;
    case 114:
        deletetokenref(w.hh.rh);
        break;
    case 117:
        deleteglueref(w.hh.rh);
        break;
    case 118:
        {
            q = w.hh.rh;
            if (q != 0) {
                freenode(q, ((mem[q].hh.lh + mem[q].hh.lh) + 1));
            }
        }
        break;
    case 119:
        flushnodelist(w.hh.rh);
        break;
    default:
        {}
    }
}
/// §276 — eqsave  (TeX.p:1236)
void eqsave(int p, int l)
{
    if (saveptr > maxsavestack) {
        maxsavestack = saveptr;
        if (maxsavestack > savesize - 6) {
            overflow(541, savesize);
        }
    }
    if (l == 0) {
        savestack[saveptr].hh.b0 = cast(ubyte)(1);
    } else {
        savestack[saveptr] = eqtb[p];
        saveptr++;
        savestack[saveptr].hh.b0 = cast(ubyte)(0);
    }
    savestack[saveptr].hh.b1 = cast(ubyte)(l);
    savestack[saveptr].hh.rh = cast(ushort)(p);
    saveptr++;
}
/// §277 — eqdefine  (TeX.p:1242)
void eqdefine(int p, int t, int e)
{
    if (eqtb[p].hh.b1 == curlevel) {
        eqdestroy(eqtb[p]);
    } else {
        if (curlevel > 1) {
            eqsave(p, eqtb[p].hh.b1);
        }
    }
    eqtb[p].hh.b1 = cast(ubyte)(curlevel);
    eqtb[p].hh.b0 = cast(ubyte)(t);
    eqtb[p].hh.rh = cast(ushort)(e);
}
/// §278 — eqworddefine  (TeX.p:1246)
void eqworddefine(int p, int w)
{
    if (xeqlevel[p] != curlevel) {
        eqsave(p, xeqlevel[p]);
        xeqlevel[p] = curlevel;
    }
    eqtb[p].ival = w;
}
/// §279 — geqdefine  (TeX.p:1250)
void geqdefine(int p, int t, int e)
{
    eqdestroy(eqtb[p]);
    eqtb[p].hh.b1 = cast(ubyte)(1);
    eqtb[p].hh.b0 = cast(ubyte)(t);
    eqtb[p].hh.rh = cast(ushort)(e);
}
/// §279 — geqworddefine  (TeX.p:1252)
void geqworddefine(int p, int w)
{
    eqtb[p].ival = w;
    xeqlevel[p] = 1;
}
/// §280 — saveforafter  (TeX.p:1254)
void saveforafter(int t)
{
    if (curlevel > 1) {
        if (saveptr > maxsavestack) {
            maxsavestack = saveptr;
            if (maxsavestack > savesize - 6) {
                overflow(541, savesize);
            }
        }
        savestack[saveptr].hh.b0 = cast(ubyte)(2);
        savestack[saveptr].hh.b1 = cast(ubyte)(0);
        savestack[saveptr].hh.rh = cast(ushort)(t);
        saveptr++;
    }
}
/// §284 — unsave  (TeX.p:1263)
void unsave()
{
    int p;
    int l;
    int t;
    if (curlevel > 1) {
        curlevel--;
        while (true) {
            saveptr--;
            if (savestack[saveptr].hh.b0 == 3) {
                goto loopDone;
            }
            p = savestack[saveptr].hh.rh;
            if (savestack[saveptr].hh.b0 == 2) {
                t = curtok;
                curtok = p;
                backinput();
                curtok = t;
            } else {
                if (savestack[saveptr].hh.b0 == 0) {
                    l = savestack[saveptr].hh.b1;
                    saveptr--;
                } else {
                    savestack[saveptr] = eqtb[undefinedControlSequence];
                }
                if (p < 5263) {
                    if (eqtb[p].hh.b1 == 1) {
                        eqdestroy(savestack[saveptr]);
                    } else {
                        eqdestroy(eqtb[p]);
                        eqtb[p] = savestack[saveptr];
                    }
                } else {
                    if (xeqlevel[p] != 1) {
                        eqtb[p] = savestack[saveptr];
                        xeqlevel[p] = l;
                    } else {
                    }
                }
            }
        }
        loopDone:
        curgroup = savestack[saveptr].hh.b1;
        curboundary = savestack[saveptr].hh.rh;
    } else {
        confusion(543);
    }
}
/// §288 — preparemag  (TeX.p:1281)
void preparemag()
{
    if (magset > 0 && eqtb[magCode].ival != magset) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(547);
        }
        printint(eqtb[magCode].ival);
        print(548);
        printnl(549);
        {
            helpptr = 2;
            helpline[1] = 550;
            helpline[0] = 551;
        }
        interror(magset);
        geqworddefine(5280, magset);
    }
    if (eqtb[magCode].ival <= 0 || eqtb[magCode].ival > 32768) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(552);
        }
        {
            helpptr = 1;
            helpline[0] = 553;
        }
        interror(eqtb[magCode].ival);
        geqworddefine(5280, 1000);
    }
    magset = eqtb[magCode].ival;
}
/// §295 — tokenshow  (TeX.p:1290)
void tokenshow(int p)
{
    if (p != 0) {
        showtokenlist(mem[p].hh.rh, 0, 10000000);
    }
}
/// §296 — printmeaning  (TeX.p:1292)
void printmeaning()
{
    printcmdchr(curcmd, curchr);
    if (curcmd >= 111) {
        printchar(58);
        println();
        tokenshow(curchr);
    } else {
        if (curcmd == 110) {
            printchar(58);
            println();
            tokenshow(curmark[curchr]);
        }
    }
}
/// §299 — showcurcmdchr  (TeX.p:1295)
void showcurcmdchr()
{
    begindiagnostic();
    printnl(123);
    if (curlist.modefield != shownmode) {
        printmode(curlist.modefield);
        print(568);
        shownmode = curlist.modefield;
    }
    printcmdchr(curcmd, curchr);
    printchar(125);
    enddiagnostic(false);
}
/// §78 — showcontext  (TeX.p:370)
void showcontext()
{
    int oldsetting;
    int nn;
    bool bottomline;
    int i;
    int j;
    int l;
    int m;
    int n;
    int p;
    int q;
    baseptr = inputptr;
    inputstack[baseptr] = curinput;
    nn = -1;
    bottomline = false;
    while (true) {
        curinput = inputstack[baseptr];
        if (curinput.statefield != 0) {
            if (curinput.namefield > 17 || baseptr == 0) {
                bottomline = true;
            }
        }
        if (baseptr == inputptr || bottomline || nn < eqtb[errorcontextlinesCode].ival) {
            if (baseptr == inputptr || curinput.statefield != 0 || curinput.indexfield != 3 || curinput.locfield != 0) {
                tally = 0;
                oldsetting = selector;
                if (curinput.statefield != 0) {
                    if (curinput.namefield <= 17) {
                        if (curinput.namefield == 0) {
                            if (baseptr == 0) {
                                printnl(574);
                            } else {
                                printnl(575);
                            }
                        } else {
                            printnl(576);
                            if (curinput.namefield == 17) {
                                printchar(42);
                            } else {
                                printint((curinput.namefield - 1));
                            }
                            printchar(62);
                        }
                    } else {
                        printnl(577);
                        printint(line);
                    }
                    printchar(32);
                    {
                        l = tally;
                        tally = 0;
                        selector = 20;
                        trickcount = 1000000;
                    }
                    if (buffer[curinput.limitfield] == eqtb[endlinecharCode].ival) {
                        j = curinput.limitfield;
                    } else {
                        j = curinput.limitfield + 1;
                    }
                    if (j > 0) {
                        for (i = curinput.startfield; i <= j - 1; i++) {
                            if (i == curinput.locfield) {
                                firstcount = tally;
                                trickcount = tally + 1 + errorline - halferrorline;
                                if (trickcount < errorline) {
                                    trickcount = errorline;
                                }
                            }
                            print(buffer[i]);
                        }
                    }
                } else {
                    switch (curinput.indexfield) {
                    case 0:
                        printnl(578);
                        break;
                    case 1:
                        printnl(579);
                        break;
                    case 2:
                        printnl(579);
                        break;
                    case 3:
                        if (curinput.locfield == 0) {
                            printnl(580);
                        } else {
                            printnl(581);
                        }
                        break;
                    case 4:
                        printnl(582);
                        break;
                    case 5:
                        {
                            println();
                            printcs(curinput.namefield);
                        }
                        break;
                    case 6:
                        printnl(583);
                        break;
                    case 7:
                        printnl(584);
                        break;
                    case 8:
                        printnl(585);
                        break;
                    case 9:
                        printnl(586);
                        break;
                    case 10:
                        printnl(587);
                        break;
                    case 11:
                        printnl(588);
                        break;
                    case 12:
                        printnl(589);
                        break;
                    case 13:
                        printnl(590);
                        break;
                    case 14:
                        printnl(591);
                        break;
                    case 15:
                        printnl(592);
                        break;
                    default:
                        printnl(63);
                    }
                    {
                        l = tally;
                        tally = 0;
                        selector = 20;
                        trickcount = 1000000;
                    }
                    if (curinput.indexfield < 5) {
                        showtokenlist(curinput.startfield, curinput.locfield, 100000);
                    } else {
                        showtokenlist(mem[curinput.startfield].hh.rh, curinput.locfield, 100000);
                    }
                }
                selector = oldsetting;
                if (trickcount == 1000000) {
                    firstcount = tally;
                    trickcount = tally + 1 + errorline - halferrorline;
                    if (trickcount < errorline) {
                        trickcount = errorline;
                    }
                }
                if (tally < trickcount) {
                    m = tally - firstcount;
                } else {
                    m = trickcount - firstcount;
                }
                if (l + firstcount <= halferrorline) {
                    p = 0;
                    n = l + firstcount;
                } else {
                    print(277);
                    p = l + firstcount - halferrorline + 3;
                    n = halferrorline;
                }
                for (q = p; q <= firstcount - 1; q++) {
                    printchar(trickbuf[(q % errorline)]);
                }
                println();
                for (q = 1; q <= n; q++) {
                    printchar(32);
                }
                if (m + n <= errorline) {
                    p = firstcount + m;
                } else {
                    p = firstcount + (errorline - n - 3);
                }
                for (q = firstcount; q <= p - 1; q++) {
                    printchar(trickbuf[(q % errorline)]);
                }
                if (m + n > errorline) {
                    print(277);
                }
                nn++;
            }
        } else {
            if (nn == eqtb[errorcontextlinesCode].ival) {
                printnl(277);
                nn++;
            }
        }
        if (bottomline) {
            goto loopDone;
        }
        baseptr--;
    }
    loopDone:
    curinput = inputstack[inputptr];
}
/// §323 — begintokenlist  (TeX.p:1350)
void begintokenlist(int p, int t)
{
    {
        if (inputptr > maxinstack) {
            maxinstack = inputptr;
            if (inputptr == stacksize) {
                overflow(593, stacksize);
            }
        }
        inputstack[inputptr] = curinput;
        inputptr++;
    }
    curinput.statefield = 0;
    curinput.startfield = p;
    curinput.indexfield = t;
    if (t >= 5) {
        mem[p].hh.lh = cast(ushort)(mem[p].hh.lh + 1);
        if (t == 5) {
            curinput.limitfield = paramptr;
        } else {
            curinput.locfield = mem[p].hh.rh;
            if (eqtb[tracingmacrosCode].ival > 1) {
                begindiagnostic();
                printnl(338);
                switch (t) {
                case 14:
                    printesc(351);
                    break;
                case 15:
                    printesc(594);
                    break;
                default:
                    printcmdchr(72, (t + 3407));
                }
                print(556);
                tokenshow(p);
                enddiagnostic(false);
            }
        }
    } else {
        curinput.locfield = p;
    }
}
/// §324 — endtokenlist  (TeX.p:1361)
void endtokenlist()
{
    if (curinput.indexfield >= 3) {
        if (curinput.indexfield <= 4) {
            flushlist(curinput.startfield);
        } else {
            deletetokenref(curinput.startfield);
            if (curinput.indexfield == 5) {
                while (paramptr > curinput.limitfield) {
                    paramptr--;
                    flushlist(paramstack[paramptr]);
                }
            }
        }
    } else {
        if (curinput.indexfield == 1) {
            if (alignstate > 500000) {
                alignstate = 0;
            } else {
                fatalerror(595);
            }
        }
    }
    {
        inputptr--;
        curinput = inputstack[inputptr];
    }
    {
        if (interrupt != 0) {
            pauseforinstructions();
        }
    }
}
/// §284 — backinput  (TeX.p:1262)
void backinput()
{
    int p;
    while (curinput.statefield == 0 && curinput.locfield == 0 && curinput.indexfield != 2) {
        endtokenlist();
    }
    p = getavail;
    mem[p].hh.lh = cast(ushort)(curtok);
    if (curtok < 768) {
        if (curtok < 512) {
            alignstate--;
        } else {
            alignstate++;
        }
    }
    {
        if (inputptr > maxinstack) {
            maxinstack = inputptr;
            if (inputptr == stacksize) {
                overflow(593, stacksize);
            }
        }
        inputstack[inputptr] = curinput;
        inputptr++;
    }
    curinput.statefield = 0;
    curinput.startfield = p;
    curinput.indexfield = 3;
    curinput.locfield = p;
}
/// §327 — backerror  (TeX.p:1380)
void backerror()
{
    OKtointerrupt = false;
    backinput();
    OKtointerrupt = true;
    error();
}
/// §327 — inserror  (TeX.p:1382)
void inserror()
{
    OKtointerrupt = false;
    backinput();
    curinput.indexfield = 4;
    OKtointerrupt = true;
    error();
}
/// §78 — beginfilereading  (TeX.p:371)
void beginfilereading()
{
    if (inopen == maxinopen) {
        overflow(596, maxinopen);
    }
    if (first == bufsize) {
        overflow(256, bufsize);
    }
    inopen++;
    {
        if (inputptr > maxinstack) {
            maxinstack = inputptr;
            if (inputptr == stacksize) {
                overflow(593, stacksize);
            }
        }
        inputstack[inputptr] = curinput;
        inputptr++;
    }
    curinput.indexfield = inopen;
    linestack[curinput.indexfield] = line;
    curinput.startfield = first;
    curinput.statefield = 1;
    curinput.namefield = 0;
}
/// §329 — endfilereading  (TeX.p:1392)
void endfilereading()
{
    first = curinput.startfield;
    line = linestack[curinput.indexfield];
    if (curinput.namefield > 17) {
        aclose(inputfile[curinput.indexfield]);
    }
    {
        inputptr--;
        curinput = inputstack[inputptr];
    }
    inopen--;
}
/// §78 — clearforerrorprompt  (TeX.p:372)
void clearforerrorprompt()
{
    while (curinput.statefield != 0 && curinput.namefield == 0 && inputptr > 0 && curinput.locfield > curinput.limitfield) {
        endfilereading();
    }
    println();
    breakin(termin, true);
}
/// §336 — checkoutervalidity  (TeX.p:1399)
void checkoutervalidity()
{
    int p;
    int q;
    if (scannerstatus != 0) {
        deletionsallowed = false;
        if (curcs != 0) {
            if (curinput.statefield == 0 || curinput.namefield < 1 || curinput.namefield > 17) {
                p = getavail;
                mem[p].hh.lh = cast(ushort)(4095 + curcs);
                begintokenlist(p, 3);
            }
            curcmd = 10;
            curchr = 32;
        }
        if (scannerstatus > 1) {
            runaway();
            if (curcs == 0) {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(604);
            } else {
                curcs = 0;
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(605);
                }
            }
            print(606);
            p = getavail;
            switch (scannerstatus) {
            case 2:
                {
                    print(570);
                    mem[p].hh.lh = cast(ushort)(637);
                }
                break;
            case 3:
                {
                    print(612);
                    mem[p].hh.lh = cast(ushort)(partoken);
                    longstate = 113;
                }
                break;
            case 4:
                {
                    print(572);
                    mem[p].hh.lh = cast(ushort)(637);
                    q = p;
                    p = getavail;
                    mem[p].hh.rh = cast(ushort)(q);
                    mem[p].hh.lh = cast(ushort)(6710);
                    alignstate = -1000000;
                }
                break;
            case 5:
                {
                    print(573);
                    mem[p].hh.lh = cast(ushort)(637);
                }
                break;
            default:
                break;
            }
            begintokenlist(p, 4);
            print(607);
            sprintcs(warningindex);
            {
                helpptr = 4;
                helpline[3] = 608;
                helpline[2] = 609;
                helpline[1] = 610;
                helpline[0] = 611;
            }
            error();
        } else {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(598);
            }
            printcmdchr(105, curif);
            print(599);
            printint(skipline);
            {
                helpptr = 3;
                helpline[2] = 600;
                helpline[1] = 601;
                helpline[0] = 602;
            }
            if (curcs != 0) {
                curcs = 0;
            } else {
                helpline[2] = 603;
            }
            curtok = 6713;
            inserror();
        }
        deletionsallowed = true;
    }
}
/// §341 — getnext  (TeX.p:1421)
void getnext()
{
    int k;
    int t;
    int cat;
    int c;
    int cc;
    int d;
    retry:
    curcs = 0;
    if (curinput.statefield != 0) {
        retry2:
        if (curinput.locfield <= curinput.limitfield) {
            curchr = buffer[curinput.locfield];
            curinput.locfield++;
            retry3:
            curcmd = eqtb[catCodeBase + curchr].hh.rh;
            switch (curinput.statefield + curcmd) {
            case 10:
                goto retry2;
                break;
            case 26:
                goto retry2;
                break;
            case 42:
                goto retry2;
                break;
            case 27:
                goto retry2;
                break;
            case 43:
                goto retry2;
                break;
            case 1:
                {
                    if (curinput.locfield > curinput.limitfield) {
                        curcs = 513;
                    } else {
                        retry4:
                        k = curinput.locfield;
                        curchr = buffer[k];
                        cat = eqtb[catCodeBase + curchr].hh.rh;
                        k++;
                        if (cat == 11) {
                            curinput.statefield = 17;
                        } else {
                            if (cat == 10) {
                                curinput.statefield = 17;
                            } else {
                                curinput.statefield = 1;
                            }
                        }
                        if (cat == 11 && k <= curinput.limitfield) {
                            do {
                                curchr = buffer[k];
                                cat = eqtb[catCodeBase + curchr].hh.rh;
                                k++;
                            } while (!(cat != 11 || k > curinput.limitfield));
                            {
                                if (buffer[k] == curchr) {
                                    if (cat == 7) {
                                        if (k < curinput.limitfield) {
                                            c = buffer[k + 1];
                                            if (c < 128) {
                                                d = 2;
                                                if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                                    if (k + 2 <= curinput.limitfield) {
                                                        cc = buffer[k + 2];
                                                        if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                                            d++;
                                                        }
                                                    }
                                                }
                                                if (d > 2) {
                                                    if (c <= 57) {
                                                        curchr = c - 48;
                                                    } else {
                                                        curchr = c - 87;
                                                    }
                                                    if (cc <= 57) {
                                                        curchr = 16 * curchr + cc - 48;
                                                    } else {
                                                        curchr = 16 * curchr + cc - 87;
                                                    }
                                                    buffer[k - 1] = curchr;
                                                } else {
                                                    if (c < 64) {
                                                        buffer[k - 1] = c + 64;
                                                    } else {
                                                        buffer[k - 1] = c - 64;
                                                    }
                                                }
                                                curinput.limitfield -= d;
                                                first -= d;
                                                while (k <= curinput.limitfield) {
                                                    buffer[k] = buffer[k + d];
                                                    k++;
                                                }
                                                goto retry4;
                                            }
                                        }
                                    }
                                }
                            }
                            if (cat != 11) {
                                k--;
                            }
                            if (k > curinput.locfield + 1) {
                                curcs = idlookup(curinput.locfield, k - curinput.locfield);
                                curinput.locfield = k;
                                goto done;
                            }
                        } else {
                            if (buffer[k] == curchr) {
                                if (cat == 7) {
                                    if (k < curinput.limitfield) {
                                        c = buffer[k + 1];
                                        if (c < 128) {
                                            d = 2;
                                            if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                                if (k + 2 <= curinput.limitfield) {
                                                    cc = buffer[k + 2];
                                                    if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                                        d++;
                                                    }
                                                }
                                            }
                                            if (d > 2) {
                                                if (c <= 57) {
                                                    curchr = c - 48;
                                                } else {
                                                    curchr = c - 87;
                                                }
                                                if (cc <= 57) {
                                                    curchr = 16 * curchr + cc - 48;
                                                } else {
                                                    curchr = 16 * curchr + cc - 87;
                                                }
                                                buffer[k - 1] = curchr;
                                            } else {
                                                if (c < 64) {
                                                    buffer[k - 1] = c + 64;
                                                } else {
                                                    buffer[k - 1] = c - 64;
                                                }
                                            }
                                            curinput.limitfield -= d;
                                            first -= d;
                                            while (k <= curinput.limitfield) {
                                                buffer[k] = buffer[k + d];
                                                k++;
                                            }
                                            goto retry4;
                                        }
                                    }
                                }
                            }
                        }
                        curcs = 257 + buffer[curinput.locfield];
                        curinput.locfield++;
                    }
                    done:
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 17:
                {
                    if (curinput.locfield > curinput.limitfield) {
                        curcs = 513;
                    } else {
                        retry5:
                        k = curinput.locfield;
                        curchr = buffer[k];
                        cat = eqtb[catCodeBase + curchr].hh.rh;
                        k++;
                        if (cat == 11) {
                            curinput.statefield = 17;
                        } else {
                            if (cat == 10) {
                                curinput.statefield = 17;
                            } else {
                                curinput.statefield = 1;
                            }
                        }
                        if (cat == 11 && k <= curinput.limitfield) {
                            do {
                                curchr = buffer[k];
                                cat = eqtb[catCodeBase + curchr].hh.rh;
                                k++;
                            } while (!(cat != 11 || k > curinput.limitfield));
                            {
                                if (buffer[k] == curchr) {
                                    if (cat == 7) {
                                        if (k < curinput.limitfield) {
                                            c = buffer[k + 1];
                                            if (c < 128) {
                                                d = 2;
                                                if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                                    if (k + 2 <= curinput.limitfield) {
                                                        cc = buffer[k + 2];
                                                        if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                                            d++;
                                                        }
                                                    }
                                                }
                                                if (d > 2) {
                                                    if (c <= 57) {
                                                        curchr = c - 48;
                                                    } else {
                                                        curchr = c - 87;
                                                    }
                                                    if (cc <= 57) {
                                                        curchr = 16 * curchr + cc - 48;
                                                    } else {
                                                        curchr = 16 * curchr + cc - 87;
                                                    }
                                                    buffer[k - 1] = curchr;
                                                } else {
                                                    if (c < 64) {
                                                        buffer[k - 1] = c + 64;
                                                    } else {
                                                        buffer[k - 1] = c - 64;
                                                    }
                                                }
                                                curinput.limitfield -= d;
                                                first -= d;
                                                while (k <= curinput.limitfield) {
                                                    buffer[k] = buffer[k + d];
                                                    k++;
                                                }
                                                goto retry5;
                                            }
                                        }
                                    }
                                }
                            }
                            if (cat != 11) {
                                k--;
                            }
                            if (k > curinput.locfield + 1) {
                                curcs = idlookup(curinput.locfield, k - curinput.locfield);
                                curinput.locfield = k;
                                goto done2;
                            }
                        } else {
                            if (buffer[k] == curchr) {
                                if (cat == 7) {
                                    if (k < curinput.limitfield) {
                                        c = buffer[k + 1];
                                        if (c < 128) {
                                            d = 2;
                                            if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                                if (k + 2 <= curinput.limitfield) {
                                                    cc = buffer[k + 2];
                                                    if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                                        d++;
                                                    }
                                                }
                                            }
                                            if (d > 2) {
                                                if (c <= 57) {
                                                    curchr = c - 48;
                                                } else {
                                                    curchr = c - 87;
                                                }
                                                if (cc <= 57) {
                                                    curchr = 16 * curchr + cc - 48;
                                                } else {
                                                    curchr = 16 * curchr + cc - 87;
                                                }
                                                buffer[k - 1] = curchr;
                                            } else {
                                                if (c < 64) {
                                                    buffer[k - 1] = c + 64;
                                                } else {
                                                    buffer[k - 1] = c - 64;
                                                }
                                            }
                                            curinput.limitfield -= d;
                                            first -= d;
                                            while (k <= curinput.limitfield) {
                                                buffer[k] = buffer[k + d];
                                                k++;
                                            }
                                            goto retry5;
                                        }
                                    }
                                }
                            }
                        }
                        curcs = 257 + buffer[curinput.locfield];
                        curinput.locfield++;
                    }
                    done2:
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 33:
                {
                    if (curinput.locfield > curinput.limitfield) {
                        curcs = 513;
                    } else {
                        retry6:
                        k = curinput.locfield;
                        curchr = buffer[k];
                        cat = eqtb[catCodeBase + curchr].hh.rh;
                        k++;
                        if (cat == 11) {
                            curinput.statefield = 17;
                        } else {
                            if (cat == 10) {
                                curinput.statefield = 17;
                            } else {
                                curinput.statefield = 1;
                            }
                        }
                        if (cat == 11 && k <= curinput.limitfield) {
                            do {
                                curchr = buffer[k];
                                cat = eqtb[catCodeBase + curchr].hh.rh;
                                k++;
                            } while (!(cat != 11 || k > curinput.limitfield));
                            {
                                if (buffer[k] == curchr) {
                                    if (cat == 7) {
                                        if (k < curinput.limitfield) {
                                            c = buffer[k + 1];
                                            if (c < 128) {
                                                d = 2;
                                                if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                                    if (k + 2 <= curinput.limitfield) {
                                                        cc = buffer[k + 2];
                                                        if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                                            d++;
                                                        }
                                                    }
                                                }
                                                if (d > 2) {
                                                    if (c <= 57) {
                                                        curchr = c - 48;
                                                    } else {
                                                        curchr = c - 87;
                                                    }
                                                    if (cc <= 57) {
                                                        curchr = 16 * curchr + cc - 48;
                                                    } else {
                                                        curchr = 16 * curchr + cc - 87;
                                                    }
                                                    buffer[k - 1] = curchr;
                                                } else {
                                                    if (c < 64) {
                                                        buffer[k - 1] = c + 64;
                                                    } else {
                                                        buffer[k - 1] = c - 64;
                                                    }
                                                }
                                                curinput.limitfield -= d;
                                                first -= d;
                                                while (k <= curinput.limitfield) {
                                                    buffer[k] = buffer[k + d];
                                                    k++;
                                                }
                                                goto retry6;
                                            }
                                        }
                                    }
                                }
                            }
                            if (cat != 11) {
                                k--;
                            }
                            if (k > curinput.locfield + 1) {
                                curcs = idlookup(curinput.locfield, k - curinput.locfield);
                                curinput.locfield = k;
                                goto done3;
                            }
                        } else {
                            if (buffer[k] == curchr) {
                                if (cat == 7) {
                                    if (k < curinput.limitfield) {
                                        c = buffer[k + 1];
                                        if (c < 128) {
                                            d = 2;
                                            if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                                if (k + 2 <= curinput.limitfield) {
                                                    cc = buffer[k + 2];
                                                    if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                                        d++;
                                                    }
                                                }
                                            }
                                            if (d > 2) {
                                                if (c <= 57) {
                                                    curchr = c - 48;
                                                } else {
                                                    curchr = c - 87;
                                                }
                                                if (cc <= 57) {
                                                    curchr = 16 * curchr + cc - 48;
                                                } else {
                                                    curchr = 16 * curchr + cc - 87;
                                                }
                                                buffer[k - 1] = curchr;
                                            } else {
                                                if (c < 64) {
                                                    buffer[k - 1] = c + 64;
                                                } else {
                                                    buffer[k - 1] = c - 64;
                                                }
                                            }
                                            curinput.limitfield -= d;
                                            first -= d;
                                            while (k <= curinput.limitfield) {
                                                buffer[k] = buffer[k + d];
                                                k++;
                                            }
                                            goto retry6;
                                        }
                                    }
                                }
                            }
                        }
                        curcs = 257 + buffer[curinput.locfield];
                        curinput.locfield++;
                    }
                    done3:
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 14:
                {
                    curcs = curchr + 1;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    curinput.statefield = 1;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 30:
                {
                    curcs = curchr + 1;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    curinput.statefield = 1;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 46:
                {
                    curcs = curchr + 1;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    curinput.statefield = 1;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 8:
                {
                    if (curchr == buffer[curinput.locfield]) {
                        if (curinput.locfield < curinput.limitfield) {
                            c = buffer[curinput.locfield + 1];
                            if (c < 128) {
                                curinput.locfield += 2;
                                if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                    if (curinput.locfield <= curinput.limitfield) {
                                        cc = buffer[curinput.locfield];
                                        if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                            curinput.locfield++;
                                            if (c <= 57) {
                                                curchr = c - 48;
                                            } else {
                                                curchr = c - 87;
                                            }
                                            if (cc <= 57) {
                                                curchr = 16 * curchr + cc - 48;
                                            } else {
                                                curchr = 16 * curchr + cc - 87;
                                            }
                                            goto retry3;
                                        }
                                    }
                                }
                                if (c < 64) {
                                    curchr = c + 64;
                                } else {
                                    curchr = c - 64;
                                }
                                goto retry3;
                            }
                        }
                    }
                    curinput.statefield = 1;
                }
                break;
            case 24:
                {
                    if (curchr == buffer[curinput.locfield]) {
                        if (curinput.locfield < curinput.limitfield) {
                            c = buffer[curinput.locfield + 1];
                            if (c < 128) {
                                curinput.locfield += 2;
                                if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                    if (curinput.locfield <= curinput.limitfield) {
                                        cc = buffer[curinput.locfield];
                                        if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                            curinput.locfield++;
                                            if (c <= 57) {
                                                curchr = c - 48;
                                            } else {
                                                curchr = c - 87;
                                            }
                                            if (cc <= 57) {
                                                curchr = 16 * curchr + cc - 48;
                                            } else {
                                                curchr = 16 * curchr + cc - 87;
                                            }
                                            goto retry3;
                                        }
                                    }
                                }
                                if (c < 64) {
                                    curchr = c + 64;
                                } else {
                                    curchr = c - 64;
                                }
                                goto retry3;
                            }
                        }
                    }
                    curinput.statefield = 1;
                }
                break;
            case 40:
                {
                    if (curchr == buffer[curinput.locfield]) {
                        if (curinput.locfield < curinput.limitfield) {
                            c = buffer[curinput.locfield + 1];
                            if (c < 128) {
                                curinput.locfield += 2;
                                if (c >= 48 && c <= 57 || c >= 97 && c <= 102) {
                                    if (curinput.locfield <= curinput.limitfield) {
                                        cc = buffer[curinput.locfield];
                                        if (cc >= 48 && cc <= 57 || cc >= 97 && cc <= 102) {
                                            curinput.locfield++;
                                            if (c <= 57) {
                                                curchr = c - 48;
                                            } else {
                                                curchr = c - 87;
                                            }
                                            if (cc <= 57) {
                                                curchr = 16 * curchr + cc - 48;
                                            } else {
                                                curchr = 16 * curchr + cc - 87;
                                            }
                                            goto retry3;
                                        }
                                    }
                                }
                                if (c < 64) {
                                    curchr = c + 64;
                                } else {
                                    curchr = c - 64;
                                }
                                goto retry3;
                            }
                        }
                    }
                    curinput.statefield = 1;
                }
                break;
            case 16:
                {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(613);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 614;
                        helpline[0] = 615;
                    }
                    deletionsallowed = false;
                    error();
                    deletionsallowed = true;
                    goto retry;
                }
                break;
            case 32:
                {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(613);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 614;
                        helpline[0] = 615;
                    }
                    deletionsallowed = false;
                    error();
                    deletionsallowed = true;
                    goto retry;
                }
                break;
            case 48:
                {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(613);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 614;
                        helpline[0] = 615;
                    }
                    deletionsallowed = false;
                    error();
                    deletionsallowed = true;
                    goto retry;
                }
                break;
            case 11:
                {
                    curinput.statefield = 17;
                    curchr = 32;
                }
                break;
            case 6:
                {
                    curinput.locfield = curinput.limitfield + 1;
                    curcmd = 10;
                    curchr = 32;
                }
                break;
            case 22:
                {
                    curinput.locfield = curinput.limitfield + 1;
                    goto retry2;
                }
                break;
            case 15:
                {
                    curinput.locfield = curinput.limitfield + 1;
                    goto retry2;
                }
                break;
            case 31:
                {
                    curinput.locfield = curinput.limitfield + 1;
                    goto retry2;
                }
                break;
            case 47:
                {
                    curinput.locfield = curinput.limitfield + 1;
                    goto retry2;
                }
                break;
            case 38:
                {
                    curinput.locfield = curinput.limitfield + 1;
                    curcs = parloc;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    if (curcmd >= 113) {
                        checkoutervalidity();
                    }
                }
                break;
            case 2:
                alignstate++;
                break;
            case 18:
                {
                    curinput.statefield = 1;
                    alignstate++;
                }
                break;
            case 34:
                {
                    curinput.statefield = 1;
                    alignstate++;
                }
                break;
            case 3:
                alignstate--;
                break;
            case 19:
                {
                    curinput.statefield = 1;
                    alignstate--;
                }
                break;
            case 35:
                {
                    curinput.statefield = 1;
                    alignstate--;
                }
                break;
            case 20:
                curinput.statefield = 1;
                break;
            case 21:
                curinput.statefield = 1;
                break;
            case 23:
                curinput.statefield = 1;
                break;
            case 25:
                curinput.statefield = 1;
                break;
            case 28:
                curinput.statefield = 1;
                break;
            case 29:
                curinput.statefield = 1;
                break;
            case 36:
                curinput.statefield = 1;
                break;
            case 37:
                curinput.statefield = 1;
                break;
            case 39:
                curinput.statefield = 1;
                break;
            case 41:
                curinput.statefield = 1;
                break;
            case 44:
                curinput.statefield = 1;
                break;
            case 45:
                curinput.statefield = 1;
                break;
            default:
                {}
            }
        } else {
            curinput.statefield = 33;
            if (curinput.namefield > 17) {
                line++;
                first = curinput.startfield;
                if (!forceeof) {
                    if (inputln(inputfile[curinput.indexfield], true)) {
                        firmuptheline();
                    } else {
                        forceeof = true;
                    }
                }
                if (forceeof) {
                    printchar(41);
                    openparens--;
                    break_(termout);
                    forceeof = false;
                    endfilereading();
                    checkoutervalidity();
                    goto retry;
                }
                if (eqtb[endlinecharCode].ival < 0 || eqtb[endlinecharCode].ival > 255) {
                    curinput.limitfield--;
                } else {
                    buffer[curinput.limitfield] = eqtb[endlinecharCode].ival;
                }
                first = curinput.limitfield + 1;
                curinput.locfield = curinput.startfield;
            } else {
                if (!(curinput.namefield == 0)) {
                    curcmd = 0;
                    curchr = 0;
                    return;
                }
                if (inputptr > 0) {
                    endfilereading();
                    goto retry;
                }
                if (selector < 18) {
                    openlogfile();
                }
                if (interaction > 1) {
                    if (eqtb[endlinecharCode].ival < 0 || eqtb[endlinecharCode].ival > 255) {
                        curinput.limitfield++;
                    }
                    if (curinput.limitfield == curinput.startfield) {
                        printnl(616);
                    }
                    println();
                    first = curinput.startfield;
                    {
                        print(42);
                        terminput();
                    }
                    curinput.limitfield = last;
                    if (eqtb[endlinecharCode].ival < 0 || eqtb[endlinecharCode].ival > 255) {
                        curinput.limitfield--;
                    } else {
                        buffer[curinput.limitfield] = eqtb[endlinecharCode].ival;
                    }
                    first = curinput.limitfield + 1;
                    curinput.locfield = curinput.startfield;
                } else {
                    fatalerror(617);
                }
            }
            {
                if (interrupt != 0) {
                    pauseforinstructions();
                }
            }
            goto retry2;
        }
    } else {
        if (curinput.locfield != 0) {
            t = mem[curinput.locfield].hh.lh;
            curinput.locfield = mem[curinput.locfield].hh.rh;
            if (t >= 4095) {
                curcs = t - 4095;
                curcmd = eqtb[curcs].hh.b0;
                curchr = eqtb[curcs].hh.rh;
                if (curcmd >= 113) {
                    if (curcmd == 116) {
                        curcs = mem[curinput.locfield].hh.lh - 4095;
                        curinput.locfield = 0;
                        curcmd = eqtb[curcs].hh.b0;
                        curchr = eqtb[curcs].hh.rh;
                        if (curcmd > 100) {
                            curcmd = 0;
                            curchr = 257;
                        }
                    } else {
                        checkoutervalidity();
                    }
                }
            } else {
                curcmd = t / 256;
                curchr = t % 256;
                switch (curcmd) {
                case 1:
                    alignstate++;
                    break;
                case 2:
                    alignstate--;
                    break;
                case 5:
                    {
                        begintokenlist(paramstack[((curinput.limitfield + curchr) - 1)], 0);
                        goto retry;
                    }
                    break;
                default:
                    {}
                }
            }
        } else {
            endtokenlist();
            goto retry;
        }
    }
    if (curcmd <= 5) {
        if (curcmd >= 4) {
            if (alignstate == 0) {
                if (scannerstatus == 4 || curalign == 0) {
                    fatalerror(595);
                }
                curcmd = mem[curalign + 5].hh.lh;
                mem[curalign + 5].hh.lh = cast(ushort)(curchr);
                if (curcmd == 63) {
                    begintokenlist(29990, 2);
                } else {
                    begintokenlist(mem[(curalign + 2)].ival, 2);
                }
                alignstate = 1000000;
                goto retry;
            }
        }
    }
}
/// §340 — firmuptheline  (TeX.p:1420)
void firmuptheline()
{
    int k;
    curinput.limitfield = last;
    if (eqtb[pausingCode].ival > 0) {
        if (interaction > 1) {
            println();
            if (curinput.startfield < curinput.limitfield) {
                for (k = curinput.startfield; k <= curinput.limitfield - 1; k++) {
                    print(buffer[k]);
                }
            }
            first = curinput.limitfield;
            {
                print(618);
                terminput();
            }
            if (last > first) {
                for (k = first; k <= last - 1; k++) {
                    buffer[k + curinput.startfield - first] = buffer[k];
                }
                curinput.limitfield = curinput.startfield + last - first;
            }
        }
    }
}
/// §78 — gettoken  (TeX.p:369)
void gettoken()
{
    nonewcontrolsequence = false;
    getnext();
    nonewcontrolsequence = true;
    if (curcs == 0) {
        curtok = curcmd * 256 + curchr;
    } else {
        curtok = 4095 + curcs;
    }
}
/// §389 — macrocall  (TeX.p:1549)
void macrocall()
{
    int r;
    int p;
    int q;
    int s;
    int t;
    int u;
    int v;
    int rbraceptr;
    int n;
    int unbalance;
    int m;
    int refcount;
    int savescannerstatus;
    int savewarningindex;
    int matchchr;
    savescannerstatus = scannerstatus;
    savewarningindex = warningindex;
    warningindex = curcs;
    refcount = curchr;
    r = mem[refcount].hh.rh;
    n = 0;
    if (eqtb[tracingmacrosCode].ival > 0) {
        begindiagnostic();
        println();
        printcs(warningindex);
        tokenshow(refcount);
        enddiagnostic(false);
    }
    if (mem[r].hh.lh != 3584) {
        scannerstatus = 3;
        unbalance = 0;
        longstate = eqtb[curcs].hh.b0;
        if (longstate >= 113) {
            longstate -= 2;
        }
        do {
            mem[tempHead].hh.rh = cast(ushort)(0);
            if (mem[r].hh.lh > 3583 || mem[r].hh.lh < 3328) {
                s = 0;
            } else {
                matchchr = mem[r].hh.lh - 3328;
                s = mem[r].hh.rh;
                r = s;
                p = tempHead;
                m = 0;
            }
            retry:
            gettoken();
            if (curtok == mem[r].hh.lh) {
                r = mem[r].hh.rh;
                if (mem[r].hh.lh >= 3328 && mem[r].hh.lh <= 3584) {
                    if (curtok < 512) {
                        alignstate--;
                    }
                    goto done;
                } else {
                    goto retry;
                }
            }
            if (s != r) {
                if (s == 0) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(650);
                    }
                    sprintcs(warningindex);
                    print(651);
                    {
                        helpptr = 4;
                        helpline[3] = 652;
                        helpline[2] = 653;
                        helpline[1] = 654;
                        helpline[0] = 655;
                    }
                    error();
                    goto done2;
                } else {
                    t = s;
                    do {
                        {
                            q = getavail;
                            mem[p].hh.rh = cast(ushort)(q);
                            mem[q].hh.lh = cast(ushort)(mem[t].hh.lh);
                            p = q;
                        }
                        m++;
                        u = mem[t].hh.rh;
                        v = s;
                        while (true) {
                            if (u == r) {
                                if (curtok != mem[v].hh.lh) {
                                    goto loopDone;
                                } else {
                                    r = mem[v].hh.rh;
                                    goto retry;
                                }
                            }
                            if (mem[u].hh.lh != mem[v].hh.lh) {
                                goto loopDone;
                            }
                            u = mem[u].hh.rh;
                            v = mem[v].hh.rh;
                        }
                        loopDone:
                        t = mem[t].hh.rh;
                    } while (!(t == r));
                    r = s;
                }
            }
            if (curtok == partoken) {
                if (longstate != 112) {
                    if (longstate == 111) {
                        runaway();
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(645);
                        }
                        sprintcs(warningindex);
                        print(646);
                        {
                            helpptr = 3;
                            helpline[2] = 647;
                            helpline[1] = 648;
                            helpline[0] = 649;
                        }
                        backerror();
                    }
                    pstack[n] = mem[tempHead].hh.rh;
                    alignstate -= unbalance;
                    for (m = 0; m <= n; m++) {
                        flushlist(pstack[m]);
                    }
                    goto done2;
                }
            }
            if (curtok < 768) {
                if (curtok < 512) {
                    unbalance = 1;
                    while (true) {
                        {
                            {
                                q = avail;
                                if (q == 0) {
                                    q = getavail;
                                } else {
                                    avail = mem[q].hh.rh;
                                    mem[q].hh.rh = cast(ushort)(0);
                                }
                            }
                            mem[p].hh.rh = cast(ushort)(q);
                            mem[q].hh.lh = cast(ushort)(curtok);
                            p = q;
                        }
                        gettoken();
                        if (curtok == partoken) {
                            if (longstate != 112) {
                                if (longstate == 111) {
                                    runaway();
                                    {
                                        if (interaction == 3) {
                                            {}
                                        }
                                        printnl(262);
                                        print(645);
                                    }
                                    sprintcs(warningindex);
                                    print(646);
                                    {
                                        helpptr = 3;
                                        helpline[2] = 647;
                                        helpline[1] = 648;
                                        helpline[0] = 649;
                                    }
                                    backerror();
                                }
                                pstack[n] = mem[tempHead].hh.rh;
                                alignstate -= unbalance;
                                for (m = 0; m <= n; m++) {
                                    flushlist(pstack[m]);
                                }
                                goto done2;
                            }
                        }
                        if (curtok < 768) {
                            if (curtok < 512) {
                                unbalance++;
                            } else {
                                unbalance--;
                                if (unbalance == 0) {
                                    goto loopDone2;
                                }
                            }
                        }
                    }
                    loopDone2:
                    rbraceptr = p;
                    {
                        q = getavail;
                        mem[p].hh.rh = cast(ushort)(q);
                        mem[q].hh.lh = cast(ushort)(curtok);
                        p = q;
                    }
                } else {
                    backinput();
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(637);
                    }
                    sprintcs(warningindex);
                    print(638);
                    {
                        helpptr = 6;
                        helpline[5] = 639;
                        helpline[4] = 640;
                        helpline[3] = 641;
                        helpline[2] = 642;
                        helpline[1] = 643;
                        helpline[0] = 644;
                    }
                    alignstate++;
                    longstate = 111;
                    curtok = partoken;
                    inserror();
                    goto retry;
                }
            } else {
                if (curtok == 2592) {
                    if (mem[r].hh.lh <= 3584) {
                        if (mem[r].hh.lh >= 3328) {
                            goto retry;
                        }
                    }
                }
                {
                    q = getavail;
                    mem[p].hh.rh = cast(ushort)(q);
                    mem[q].hh.lh = cast(ushort)(curtok);
                    p = q;
                }
            }
            m++;
            if (mem[r].hh.lh > 3584) {
                goto retry;
            }
            if (mem[r].hh.lh < 3328) {
                goto retry;
            }
            done:
            if (s != 0) {
                if (m == 1 && mem[p].hh.lh < 768) {
                    mem[rbraceptr].hh.rh = cast(ushort)(0);
                    {
                        mem[p].hh.rh = cast(ushort)(avail);
                        avail = p;
                    }
                    p = mem[tempHead].hh.rh;
                    pstack[n] = mem[p].hh.rh;
                    {
                        mem[p].hh.rh = cast(ushort)(avail);
                        avail = p;
                    }
                } else {
                    pstack[n] = mem[tempHead].hh.rh;
                }
                n++;
                if (eqtb[tracingmacrosCode].ival > 0) {
                    begindiagnostic();
                    printnl(matchchr);
                    printint(n);
                    print(656);
                    showtokenlist(pstack[(n - 1)], 0, 1000);
                    enddiagnostic(false);
                }
            }
        } while (!(mem[r].hh.lh == 3584));
    }
    while (curinput.statefield == 0 && curinput.locfield == 0 && curinput.indexfield != 2) {
        endtokenlist();
    }
    begintokenlist(refcount, 5);
    curinput.namefield = warningindex;
    curinput.locfield = mem[r].hh.rh;
    if (n > 0) {
        if (paramptr + n > maxparamstack) {
            maxparamstack = paramptr + n;
            if (maxparamstack > paramsize) {
                overflow(636, paramsize);
            }
        }
        for (m = 0; m <= n - 1; m++) {
            paramstack[paramptr + m] = pstack[m];
        }
        paramptr += n;
    }
    done2:
    scannerstatus = savescannerstatus;
    warningindex = savewarningindex;
}
/// §379 — insertrelax  (TeX.p:1624)
void insertrelax()
{
    curtok = 4095 + curcs;
    backinput();
    curtok = 6716;
    backinput();
    curinput.indexfield = 4;
}
/// §379 — expand  (TeX.p:1629)
void expand()
{
    int t;
    int p;
    int q;
    int r;
    int j;
    int cvbackup;
    int cvlbackup;
    int radixbackup;
    int cobackup;
    int backupbackup;
    int savescannerstatus;
    cvbackup = curval;
    cvlbackup = curvallevel;
    radixbackup = radix;
    cobackup = curorder;
    backupbackup = mem[29987].hh.rh;
    if (curcmd < 111) {
        if (eqtb[tracingcommandsCode].ival > 1) {
            showcurcmdchr();
        }
        switch (curcmd) {
        case 110:
            {
                if (curmark[curchr] != 0) {
                    begintokenlist(curmark[curchr], 14);
                }
            }
            break;
        case 102:
            {
                gettoken();
                t = curtok;
                gettoken();
                if (curcmd > 100) {
                    expand();
                } else {
                    backinput();
                }
                curtok = t;
                backinput();
            }
            break;
        case 103:
            {
                savescannerstatus = scannerstatus;
                scannerstatus = 0;
                gettoken();
                scannerstatus = savescannerstatus;
                t = curtok;
                backinput();
                if (t >= 4095) {
                    p = getavail;
                    mem[p].hh.lh = cast(ushort)(6718);
                    mem[p].hh.rh = cast(ushort)(curinput.locfield);
                    curinput.startfield = p;
                    curinput.locfield = p;
                }
            }
            break;
        case 107:
            {
                r = getavail;
                p = r;
                do {
                    getxtoken();
                    if (curcs == 0) {
                        q = getavail;
                        mem[p].hh.rh = cast(ushort)(q);
                        mem[q].hh.lh = cast(ushort)(curtok);
                        p = q;
                    }
                } while (!(curcs != 0));
                if (curcmd != 67) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(625);
                    }
                    printesc(505);
                    print(626);
                    {
                        helpptr = 2;
                        helpline[1] = 627;
                        helpline[0] = 628;
                    }
                    backerror();
                }
                j = first;
                p = mem[r].hh.rh;
                while (p != 0) {
                    if (j >= maxbufstack) {
                        maxbufstack = j + 1;
                        if (maxbufstack == bufsize) {
                            overflow(256, bufsize);
                        }
                    }
                    buffer[j] = mem[p].hh.lh % 256;
                    j++;
                    p = mem[p].hh.rh;
                }
                if (j > first + 1) {
                    nonewcontrolsequence = false;
                    curcs = idlookup(first, j - first);
                    nonewcontrolsequence = true;
                } else {
                    if (j == first) {
                        curcs = 513;
                    } else {
                        curcs = 257 + buffer[first];
                    }
                }
                flushlist(r);
                if (eqtb[curcs].hh.b0 == 101) {
                    eqdefine(curcs, 0, 256);
                }
                curtok = curcs + 4095;
                backinput();
            }
            break;
        case 108:
            convtoks();
            break;
        case 109:
            insthetoks();
            break;
        case 105:
            conditional();
            break;
        case 106:
            if (curchr > iflimit) {
                if (iflimit == 1) {
                    insertrelax();
                } else {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(777);
                    }
                    printcmdchr(106, curchr);
                    {
                        helpptr = 1;
                        helpline[0] = 778;
                    }
                    error();
                }
            } else {
                while (curchr != 2) {
                    passtext();
                }
                {
                    p = condptr;
                    ifline = mem[p + 1].ival;
                    curif = mem[p].hh.b1;
                    iflimit = mem[p].hh.b0;
                    condptr = mem[p].hh.rh;
                    freenode(p, 2);
                }
            }
            break;
        case 104:
            if (curchr > 0) {
                forceeof = true;
            } else {
                if (nameinprogress) {
                    insertrelax();
                } else {
                    startinput();
                }
            }
            break;
        default:
            {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(619);
                }
                {
                    helpptr = 5;
                    helpline[4] = 620;
                    helpline[3] = 621;
                    helpline[2] = 622;
                    helpline[1] = 623;
                    helpline[0] = 624;
                }
                error();
            }
        }
    } else {
        if (curcmd < 115) {
            macrocall();
        } else {
            curtok = 6715;
            backinput();
        }
    }
    curval = cvbackup;
    curvallevel = cvlbackup;
    radix = radixbackup;
    curorder = cobackup;
    mem[29987].hh.rh = cast(ushort)(backupbackup);
}
/// §379 — getxtoken  (TeX.p:1628)
void getxtoken()
{
    resume:
    getnext();
    if (curcmd <= 100) {
        goto done;
    }
    if (curcmd >= 111) {
        if (curcmd < 115) {
            macrocall();
        } else {
            curcs = 2620;
            curcmd = 9;
            goto done;
        }
    } else {
        expand();
    }
    goto resume;
    done:
    if (curcs == 0) {
        curtok = curcmd * 256 + curchr;
    } else {
        curtok = 4095 + curcs;
    }
}
/// §381 — xtoken  (TeX.p:1678)
void xtoken()
{
    while (curcmd > 100) {
        expand();
        getnext();
    }
    if (curcs == 0) {
        curtok = curcmd * 256 + curchr;
    } else {
        curtok = 4095 + curcs;
    }
}
/// §404 — scanleftbrace  (TeX.p:1681)
void scanleftbrace()
{
    do {
        getxtoken();
    } while (!(curcmd != 10 && curcmd != 0));
    if (curcmd != 1) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(657);
        }
        {
            helpptr = 4;
            helpline[3] = 658;
            helpline[2] = 659;
            helpline[1] = 660;
            helpline[0] = 661;
        }
        backerror();
        curtok = 379;
        curcmd = 1;
        curchr = 123;
        alignstate++;
    }
}
/// §406 — scanoptionalequals  (TeX.p:1687)
void scanoptionalequals()
{
    do {
        getxtoken();
    } while (!(curcmd != 10));
    if (curtok != 3133) {
        backinput();
    }
}
/// §407 — scankeyword  (TeX.p:1689)
bool scankeyword(int s)
{
    bool found;
    int p;
    int q;
    int k;
    p = 29987;
    mem[p].hh.rh = cast(ushort)(0);
    k = strstart[s];
    while (k < strstart[s + 1]) {
        getxtoken();
        if (curcs == 0 && (curchr == strpool[k] || curchr == strpool[k] - 32)) {
            {
                q = getavail;
                mem[p].hh.rh = cast(ushort)(q);
                mem[q].hh.lh = cast(ushort)(curtok);
                p = q;
            }
            k++;
        } else {
            if (curcmd != 10 || p != 29987) {
                backinput();
                if (p != 29987) {
                    begintokenlist(mem[29987].hh.rh, 3);
                }
                found = false;
                goto done;
            }
        }
    }
    flushlist(mem[29987].hh.rh);
    found = true;
    done:
    {}
    return found;
}
/// §408 — muerror  (TeX.p:1697)
void muerror()
{
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(662);
    }
    {
        helpptr = 1;
        helpline[0] = 663;
    }
    error();
}
/// §433 — scaneightbitint  (TeX.p:1700)
void scaneightbitint()
{
    scanint();
    if (curval < 0 || curval > 255) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(687);
        }
        {
            helpptr = 2;
            helpline[1] = 688;
            helpline[0] = 689;
        }
        interror(curval);
        curval = 0;
    }
}
/// §434 — scancharnum  (TeX.p:1704)
void scancharnum()
{
    scanint();
    if (curval < 0 || curval > 255) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(690);
        }
        {
            helpptr = 2;
            helpline[1] = 691;
            helpline[0] = 689;
        }
        interror(curval);
        curval = 0;
    }
}
/// §435 — scanfourbitint  (TeX.p:1708)
void scanfourbitint()
{
    scanint();
    if (curval < 0 || curval > 15) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(692);
        }
        {
            helpptr = 2;
            helpline[1] = 693;
            helpline[0] = 689;
        }
        interror(curval);
        curval = 0;
    }
}
/// §436 — scanfifteenbitint  (TeX.p:1712)
void scanfifteenbitint()
{
    scanint();
    if (curval < 0 || curval > 32767) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(694);
        }
        {
            helpptr = 2;
            helpline[1] = 695;
            helpline[0] = 689;
        }
        interror(curval);
        curval = 0;
    }
}
/// §437 — scantwentysevenbitint  (TeX.p:1716)
void scantwentysevenbitint()
{
    scanint();
    if (curval < 0 || curval > 134217727) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(696);
        }
        {
            helpptr = 2;
            helpline[1] = 697;
            helpline[0] = 689;
        }
        interror(curval);
        curval = 0;
    }
}
/// §577 — scanfontident  (TeX.p:1720)
void scanfontident()
{
    int f;
    int m;
    do {
        getxtoken();
    } while (!(curcmd != 10));
    if (curcmd == 88) {
        f = eqtb[curFontLoc].hh.rh;
    } else {
        if (curcmd == 87) {
            f = curchr;
        } else {
            if (curcmd == 86) {
                m = curchr;
                scanfourbitint();
                f = eqtb[m + curval].hh.rh;
            } else {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(817);
                }
                {
                    helpptr = 2;
                    helpline[1] = 818;
                    helpline[0] = 819;
                }
                backerror();
                f = 0;
            }
        }
    }
    curval = f;
}
/// §578 — findfontdimen  (TeX.p:1727)
void findfontdimen(bool writing)
{
    int f;
    int n;
    scanint();
    n = curval;
    scanfontident();
    f = curval;
    if (n <= 0) {
        curval = fmemptr;
    } else {
        if (writing && n <= 4 && n >= 2 && fontglue[f] != 0) {
            deleteglueref(fontglue[f]);
            fontglue[f] = 0;
        }
        if (n > fontparams[f]) {
            if (f < fontptr) {
                curval = fmemptr;
            } else {
                do {
                    if (fmemptr == fontmemsize) {
                        overflow(824, fontmemsize);
                    }
                    fontinfo[fmemptr].ival = 0;
                    fmemptr++;
                    fontparams[f]++;
                } while (!(n == fontparams[f]));
                curval = fmemptr - 1;
            }
        } else {
            curval = n + parambase[f];
        }
    }
    if (curval == fmemptr) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(802);
        }
        printesc(hash[(fontNameBase + f)].rh);
        print(820);
        printint(fontparams[f]);
        print(821);
        {
            helpptr = 2;
            helpline[1] = 822;
            helpline[0] = 823;
        }
        error();
    }
}
/// §413 — scansomethinginternal  (TeX.p:1742)
void scansomethinginternal(int level, bool negative)
{
    int m;
    int p;
    m = curchr;
    switch (curcmd) {
    case 85:
        {
            scancharnum();
            if (m == 5007) {
                curval = eqtb[mathCodeBase + curval].hh.rh - 0;
                curvallevel = 0;
            } else {
                if (m < 5007) {
                    curval = eqtb[m + curval].hh.rh;
                    curvallevel = 0;
                } else {
                    curval = eqtb[m + curval].ival;
                    curvallevel = 0;
                }
            }
        }
        break;
    case 71:
        if (level != 5) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(664);
            }
            {
                helpptr = 3;
                helpline[2] = 665;
                helpline[1] = 666;
                helpline[0] = 667;
            }
            backerror();
            {
                curval = 0;
                curvallevel = 1;
            }
        } else {
            if (curcmd <= 72) {
                if (curcmd < 72) {
                    scaneightbitint();
                    m = 3422 + curval;
                }
                {
                    curval = eqtb[m].hh.rh;
                    curvallevel = 5;
                }
            } else {
                backinput();
                scanfontident();
                {
                    curval = 2624 + curval;
                    curvallevel = 4;
                }
            }
        }
        break;
    case 72:
        if (level != 5) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(664);
            }
            {
                helpptr = 3;
                helpline[2] = 665;
                helpline[1] = 666;
                helpline[0] = 667;
            }
            backerror();
            {
                curval = 0;
                curvallevel = 1;
            }
        } else {
            if (curcmd <= 72) {
                if (curcmd < 72) {
                    scaneightbitint();
                    m = 3422 + curval;
                }
                {
                    curval = eqtb[m].hh.rh;
                    curvallevel = 5;
                }
            } else {
                backinput();
                scanfontident();
                {
                    curval = 2624 + curval;
                    curvallevel = 4;
                }
            }
        }
        break;
    case 86:
        if (level != 5) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(664);
            }
            {
                helpptr = 3;
                helpline[2] = 665;
                helpline[1] = 666;
                helpline[0] = 667;
            }
            backerror();
            {
                curval = 0;
                curvallevel = 1;
            }
        } else {
            if (curcmd <= 72) {
                if (curcmd < 72) {
                    scaneightbitint();
                    m = 3422 + curval;
                }
                {
                    curval = eqtb[m].hh.rh;
                    curvallevel = 5;
                }
            } else {
                backinput();
                scanfontident();
                {
                    curval = 2624 + curval;
                    curvallevel = 4;
                }
            }
        }
        break;
    case 87:
        if (level != 5) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(664);
            }
            {
                helpptr = 3;
                helpline[2] = 665;
                helpline[1] = 666;
                helpline[0] = 667;
            }
            backerror();
            {
                curval = 0;
                curvallevel = 1;
            }
        } else {
            if (curcmd <= 72) {
                if (curcmd < 72) {
                    scaneightbitint();
                    m = 3422 + curval;
                }
                {
                    curval = eqtb[m].hh.rh;
                    curvallevel = 5;
                }
            } else {
                backinput();
                scanfontident();
                {
                    curval = 2624 + curval;
                    curvallevel = 4;
                }
            }
        }
        break;
    case 88:
        if (level != 5) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(664);
            }
            {
                helpptr = 3;
                helpline[2] = 665;
                helpline[1] = 666;
                helpline[0] = 667;
            }
            backerror();
            {
                curval = 0;
                curvallevel = 1;
            }
        } else {
            if (curcmd <= 72) {
                if (curcmd < 72) {
                    scaneightbitint();
                    m = 3422 + curval;
                }
                {
                    curval = eqtb[m].hh.rh;
                    curvallevel = 5;
                }
            } else {
                backinput();
                scanfontident();
                {
                    curval = 2624 + curval;
                    curvallevel = 4;
                }
            }
        }
        break;
    case 73:
        {
            curval = eqtb[m].ival;
            curvallevel = 0;
        }
        break;
    case 74:
        {
            curval = eqtb[m].ival;
            curvallevel = 1;
        }
        break;
    case 75:
        {
            curval = eqtb[m].hh.rh;
            curvallevel = 2;
        }
        break;
    case 76:
        {
            curval = eqtb[m].hh.rh;
            curvallevel = 3;
        }
        break;
    case 79:
        if (abs(curlist.modefield) != m) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(680);
            }
            printcmdchr(79, m);
            {
                helpptr = 4;
                helpline[3] = 681;
                helpline[2] = 682;
                helpline[1] = 683;
                helpline[0] = 684;
            }
            error();
            if (level != 5) {
                curval = 0;
                curvallevel = 1;
            } else {
                curval = 0;
                curvallevel = 0;
            }
        } else {
            if (m == 1) {
                curval = curlist.auxfield.ival;
                curvallevel = 1;
            } else {
                curval = curlist.auxfield.hh.lh;
                curvallevel = 0;
            }
        }
        break;
    case 80:
        if (curlist.modefield == 0) {
            curval = 0;
            curvallevel = 0;
        } else {
            nest[nestptr] = curlist;
            p = nestptr;
            while (abs(nest[p].modefield) != 1) {
                p--;
            }
            {
                curval = nest[p].pgfield;
                curvallevel = 0;
            }
        }
        break;
    case 82:
        {
            if (m == 0) {
                curval = deadcycles;
            } else {
                curval = insertpenalties;
            }
            curvallevel = 0;
        }
        break;
    case 81:
        {
            if (pagecontents == 0 && !outputactive) {
                if (m == 0) {
                    curval = 1073741823;
                } else {
                    curval = 0;
                }
            } else {
                curval = pagesofar[m];
            }
            curvallevel = 1;
        }
        break;
    case 84:
        {
            if (eqtb[parShapeLoc].hh.rh == 0) {
                curval = 0;
            } else {
                curval = mem[eqtb[parShapeLoc].hh.rh].hh.lh;
            }
            curvallevel = 0;
        }
        break;
    case 83:
        {
            scaneightbitint();
            if (eqtb[boxBase + curval].hh.rh == 0) {
                curval = 0;
            } else {
                curval = mem[eqtb[boxBase + curval].hh.rh + m].ival;
            }
            curvallevel = 1;
        }
        break;
    case 68:
        {
            curval = curchr;
            curvallevel = 0;
        }
        break;
    case 69:
        {
            curval = curchr;
            curvallevel = 0;
        }
        break;
    case 77:
        {
            findfontdimen(false);
            fontinfo[fmemptr].ival = 0;
            {
                curval = fontinfo[curval].ival;
                curvallevel = 1;
            }
        }
        break;
    case 78:
        {
            scanfontident();
            if (m == 0) {
                curval = hyphenchar[curval];
                curvallevel = 0;
            } else {
                curval = skewchar[curval];
                curvallevel = 0;
            }
        }
        break;
    case 89:
        {
            scaneightbitint();
            switch (m) {
            case 0:
                curval = eqtb[countBase + curval].ival;
                break;
            case 1:
                curval = eqtb[dimenBase + curval].ival;
                break;
            case 2:
                curval = eqtb[skipBase + curval].hh.rh;
                break;
            case 3:
                curval = eqtb[muSkipBase + curval].hh.rh;
                break;
            default:
                break;
            }
            curvallevel = m;
        }
        break;
    case 70:
        if (curchr > 2) {
            if (curchr == 3) {
                curval = line;
            } else {
                curval = lastbadness;
            }
            curvallevel = 0;
        } else {
            if (curchr == 2) {
                curval = 0;
            } else {
                curval = 0;
            }
            curvallevel = curchr;
            if (!(curlist.tailfield >= himemmin) && curlist.modefield != 0) {
                switch (curchr) {
                case 0:
                    if (mem[curlist.tailfield].hh.b0 == 12) {
                        curval = mem[curlist.tailfield + 1].ival;
                    }
                    break;
                case 1:
                    if (mem[curlist.tailfield].hh.b0 == 11) {
                        curval = mem[curlist.tailfield + 1].ival;
                    }
                    break;
                case 2:
                    if (mem[curlist.tailfield].hh.b0 == 10) {
                        curval = mem[curlist.tailfield + 1].hh.lh;
                        if (mem[curlist.tailfield].hh.b1 == 99) {
                            curvallevel = 3;
                        }
                    }
                    break;
                default:
                    break;
                }
            } else {
                if (curlist.modefield == 1 && curlist.tailfield == curlist.headfield) {
                    switch (curchr) {
                    case 0:
                        curval = lastpenalty;
                        break;
                    case 1:
                        curval = lastkern;
                        break;
                    case 2:
                        if (lastglue != 65535) {
                            curval = lastglue;
                        }
                        break;
                    default:
                        break;
                    }
                }
            }
        }
        break;
    default:
        {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(685);
            }
            printcmdchr(curcmd, curchr);
            print(686);
            printesc(537);
            {
                helpptr = 1;
                helpline[0] = 684;
            }
            error();
            if (level != 5) {
                curval = 0;
                curvallevel = 1;
            } else {
                curval = 0;
                curvallevel = 0;
            }
        }
    }
    while (curvallevel > level) {
        if (curvallevel == 2) {
            curval = mem[curval + 1].ival;
        } else {
            if (curvallevel == 3) {
                muerror();
            }
        }
        curvallevel--;
    }
    if (negative) {
        if (curvallevel >= 2) {
            curval = newspec(curval);
            {
                mem[curval + 1].ival = -mem[curval + 1].ival;
                mem[curval + 2].ival = -mem[curval + 2].ival;
                mem[curval + 3].ival = -mem[curval + 3].ival;
            }
        } else {
            curval = -curval;
        }
    } else {
        if (curvallevel >= 2 && curvallevel <= 3) {
            mem[curval].hh.rh = cast(ushort)(mem[curval].hh.rh + 1);
        }
    }
}
/// §409 — scanint  (TeX.p:1699)
void scanint()
{
    bool negative;
    int m;
    int d;
    bool vacuous;
    bool OKsofar;
    radix = 0;
    OKsofar = true;
    negative = false;
    do {
        do {
            getxtoken();
        } while (!(curcmd != 10));
        if (curtok == 3117) {
            negative = !negative;
            curtok = 3115;
        }
    } while (!(curtok != 3115));
    if (curtok == 3168) {
        gettoken();
        if (curtok < 4095) {
            curval = curchr;
            if (curcmd <= 2) {
                if (curcmd == 2) {
                    alignstate++;
                } else {
                    alignstate--;
                }
            }
        } else {
            if (curtok < 4352) {
                curval = curtok - 4096;
            } else {
                curval = curtok - 4352;
            }
        }
        if (curval > 255) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(698);
            }
            {
                helpptr = 2;
                helpline[1] = 699;
                helpline[0] = 700;
            }
            curval = 48;
            backerror();
        } else {
            getxtoken();
            if (curcmd != 10) {
                backinput();
            }
        }
    } else {
        if (curcmd >= 68 && curcmd <= 89) {
            scansomethinginternal(0, false);
        } else {
            radix = 10;
            m = 214748364;
            if (curtok == 3111) {
                radix = 8;
                m = 268435456;
                getxtoken();
            } else {
                if (curtok == 3106) {
                    radix = 16;
                    m = 134217728;
                    getxtoken();
                }
            }
            vacuous = true;
            curval = 0;
            while (true) {
                if (curtok < 3120 + radix && curtok >= digitToken0 && curtok <= digitToken9) {
                    d = curtok - digitToken0;
                } else {
                    if (radix == 16) {
                        if (curtok <= letterTokenF && curtok >= letterTokenA) {
                            d = curtok - 2871;
                        } else {
                            if (curtok <= 3142 && curtok >= 3137) {
                                d = curtok - 3127;
                            } else {
                                goto loopDone;
                            }
                        }
                    } else {
                        goto loopDone;
                    }
                }
                vacuous = false;
                if (curval >= m && (curval > m || d > 7 || radix != 10)) {
                    if (OKsofar) {
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(701);
                        }
                        {
                            helpptr = 2;
                            helpline[1] = 702;
                            helpline[0] = 703;
                        }
                        error();
                        curval = 2147483647;
                        OKsofar = false;
                    }
                } else {
                    curval = curval * radix + d;
                }
                getxtoken();
            }
            loopDone:
            {}
            if (vacuous) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(664);
                }
                {
                    helpptr = 3;
                    helpline[2] = 665;
                    helpline[1] = 666;
                    helpline[0] = 667;
                }
                backerror();
            } else {
                if (curcmd != 10) {
                    backinput();
                }
            }
        }
    }
    if (negative) {
        curval = -curval;
    }
}
/// §448 — scandimen  (TeX.p:1854)
void scandimen(bool mu, bool inf, bool shortcut)
{
    bool negative;
    int f;
    int num;
    int denom;
    int k;
    int kk;
    int p;
    int q;
    int v;
    int savecurval;
    f = 0;
    aritherror = false;
    curorder = 0;
    negative = false;
    if (!shortcut) {
        negative = false;
        do {
            do {
                getxtoken();
            } while (!(curcmd != 10));
            if (curtok == 3117) {
                negative = !negative;
                curtok = 3115;
            }
        } while (!(curtok != 3115));
        if (curcmd >= 68 && curcmd <= 89) {
            if (mu) {
                scansomethinginternal(3, false);
                if (curvallevel >= 2) {
                    v = mem[curval + 1].ival;
                    deleteglueref(curval);
                    curval = v;
                }
                if (curvallevel == 3) {
                    goto done6;
                }
                if (curvallevel != 0) {
                    muerror();
                }
            } else {
                scansomethinginternal(1, false);
                if (curvallevel == 1) {
                    goto done6;
                }
            }
        } else {
            backinput();
            if (curtok == 3116) {
                curtok = 3118;
            }
            if (curtok != 3118) {
                scanint();
            } else {
                radix = 10;
                curval = 0;
            }
            if (curtok == 3116) {
                curtok = 3118;
            }
            if (radix == 10 && curtok == 3118) {
                k = 0;
                p = 0;
                gettoken();
                while (true) {
                    getxtoken();
                    if (curtok > 3129 || curtok < 3120) {
                        goto loopDone;
                    }
                    if (k < 17) {
                        q = getavail;
                        mem[q].hh.rh = cast(ushort)(p);
                        mem[q].hh.lh = cast(ushort)(curtok - digitToken0);
                        p = q;
                        k++;
                    }
                }
                loopDone:
                for (kk = k; kk >= 1; kk--) {
                    dig[kk - 1] = mem[p].hh.lh;
                    q = p;
                    p = mem[p].hh.rh;
                    {
                        mem[q].hh.rh = cast(ushort)(avail);
                        avail = q;
                    }
                }
                f = rounddecimals(k);
                if (curcmd != 10) {
                    backinput();
                }
            }
        }
    }
    if (curval < 0) {
        negative = !negative;
        curval = -curval;
    }
    if (inf) {
        if (scankeyword(311)) {
            curorder = 1;
            while (scankeyword(108)) {
                if (curorder == 3) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(705);
                    }
                    print(706);
                    {
                        helpptr = 1;
                        helpline[0] = 707;
                    }
                    error();
                } else {
                    curorder++;
                }
            }
            goto done4;
        }
    }
    savecurval = curval;
    do {
        getxtoken();
    } while (!(curcmd != 10));
    if (curcmd < 68 || curcmd > 89) {
        backinput();
    } else {
        if (mu) {
            scansomethinginternal(3, false);
            if (curvallevel >= 2) {
                v = mem[curval + 1].ival;
                deleteglueref(curval);
                curval = v;
            }
            if (curvallevel != 3) {
                muerror();
            }
        } else {
            scansomethinginternal(1, false);
        }
        v = curval;
        goto done;
    }
    if (mu) {
        goto done2;
    }
    if (scankeyword(708)) {
        v = fontinfo[6 + parambase[eqtb[curFontLoc].hh.rh]].ival;
    } else {
        if (scankeyword(709)) {
            v = fontinfo[5 + parambase[eqtb[curFontLoc].hh.rh]].ival;
        } else {
            goto done2;
        }
    }
    {
        getxtoken();
        if (curcmd != 10) {
            backinput();
        }
    }
    done:
    curval = multandadd(savecurval, v, xnoverd(v, f, 65536), 1073741823);
    goto done6;
    done2:
    {}
    if (mu) {
        if (scankeyword(337)) {
            goto done4;
        } else {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(705);
            }
            print(710);
            {
                helpptr = 4;
                helpline[3] = 711;
                helpline[2] = 712;
                helpline[1] = 713;
                helpline[0] = 714;
            }
            error();
            goto done4;
        }
    }
    if (scankeyword(704)) {
        preparemag();
        if (eqtb[magCode].ival != 1000) {
            curval = xnoverd(curval, 1000, eqtb[magCode].ival);
            f = (1000 * f + 65536 * remainder) / eqtb[magCode].ival;
            curval += f / 65536;
            f = f % 65536;
        }
    }
    if (scankeyword(397)) {
        goto done4;
    }
    if (scankeyword(715)) {
        num = 7227;
        denom = 100;
    } else {
        if (scankeyword(716)) {
            num = 12;
            denom = 1;
        } else {
            if (scankeyword(717)) {
                num = 7227;
                denom = 254;
            } else {
                if (scankeyword(718)) {
                    num = 7227;
                    denom = 2540;
                } else {
                    if (scankeyword(719)) {
                        num = 7227;
                        denom = 7200;
                    } else {
                        if (scankeyword(720)) {
                            num = 1238;
                            denom = 1157;
                        } else {
                            if (scankeyword(721)) {
                                num = 14856;
                                denom = 1157;
                            } else {
                                if (scankeyword(722)) {
                                    goto done5;
                                } else {
                                    {
                                        if (interaction == 3) {
                                            {}
                                        }
                                        printnl(262);
                                        print(705);
                                    }
                                    print(723);
                                    {
                                        helpptr = 6;
                                        helpline[5] = 724;
                                        helpline[4] = 725;
                                        helpline[3] = 726;
                                        helpline[2] = 712;
                                        helpline[1] = 713;
                                        helpline[0] = 714;
                                    }
                                    error();
                                    goto done3;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    curval = xnoverd(curval, num, denom);
    f = (num * f + 65536 * remainder) / denom;
    curval += f / 65536;
    f = f % 65536;
    done3:
    {}
    done4:
    if (curval >= 16384) {
        aritherror = true;
    } else {
        curval = curval * 65536 + f;
    }
    done5:
    {}
    {
        getxtoken();
        if (curcmd != 10) {
            backinput();
        }
    }
    done6:
    if (aritherror || abs(curval) >= 1073741824) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(727);
        }
        {
            helpptr = 2;
            helpline[1] = 728;
            helpline[0] = 729;
        }
        error();
        curval = 1073741823;
        aritherror = false;
    }
    if (negative) {
        curval = -curval;
    }
}
/// §461 — scanglue  (TeX.p:1928)
void scanglue(int level)
{
    bool negative;
    int q;
    bool mu;
    mu = level == 3;
    negative = false;
    do {
        do {
            getxtoken();
        } while (!(curcmd != 10));
        if (curtok == 3117) {
            negative = !negative;
            curtok = 3115;
        }
    } while (!(curtok != 3115));
    if (curcmd >= 68 && curcmd <= 89) {
        scansomethinginternal(level, negative);
        if (curvallevel >= 2) {
            if (curvallevel != level) {
                muerror();
            }
            return;
        }
        if (curvallevel == 0) {
            scandimen(mu, false, true);
        } else {
            if (level == 3) {
                muerror();
            }
        }
    } else {
        backinput();
        scandimen(mu, false, false);
        if (negative) {
            curval = -curval;
        }
    }
    q = newspec(0);
    mem[q + 1].ival = curval;
    if (scankeyword(730)) {
        scandimen(mu, true, false);
        mem[q + 2].ival = curval;
        mem[q].hh.b0 = cast(ubyte)(curorder);
    }
    if (scankeyword(731)) {
        scandimen(mu, true, false);
        mem[q + 3].ival = curval;
        mem[q].hh.b1 = cast(ubyte)(curorder);
    }
    curval = q;
}
/// §463 — scanrulespec  (TeX.p:1944)
int scanrulespec()
{
    int q;
    q = newrule;
    if (curcmd == 35) {
        mem[q + 1].ival = 26214;
    } else {
        mem[q + 3].ival = 26214;
        mem[q + 2].ival = 0;
    }
    resume:
    if (scankeyword(732)) {
        scandimen(false, false, false);
        mem[q + 1].ival = curval;
        goto resume;
    }
    if (scankeyword(733)) {
        scandimen(false, false, false);
        mem[q + 3].ival = curval;
        goto resume;
    }
    if (scankeyword(734)) {
        scandimen(false, false, false);
        mem[q + 2].ival = curval;
        goto resume;
    }
    return q;
}
/// §464 — strtoks  (TeX.p:1954)
int strtoks(int b)
{
    int p;
    int q;
    int t;
    int k;
    {
        if (poolptr + 1 > poolsize) {
            overflow(257, (poolsize - initpoolptr));
        }
    }
    p = tempHead;
    mem[p].hh.rh = cast(ushort)(0);
    k = b;
    while (k < poolptr) {
        t = strpool[k];
        if (t == 32) {
            t = 2592;
        } else {
            t = 3072 + t;
        }
        {
            {
                q = avail;
                if (q == 0) {
                    q = getavail;
                } else {
                    avail = mem[q].hh.rh;
                    mem[q].hh.rh = cast(ushort)(0);
                }
            }
            mem[p].hh.rh = cast(ushort)(q);
            mem[q].hh.lh = cast(ushort)(t);
            p = q;
        }
        k++;
    }
    poolptr = b;
    return p;
}
/// §465 — thetoks  (TeX.p:1963)
int thetoks()
{
    int list;
    int oldsetting;
    int p;
    int q;
    int r;
    int b;
    getxtoken();
    scansomethinginternal(5, false);
    if (curvallevel >= 4) {
        p = tempHead;
        mem[p].hh.rh = cast(ushort)(0);
        if (curvallevel == 4) {
            q = getavail;
            mem[p].hh.rh = cast(ushort)(q);
            mem[q].hh.lh = cast(ushort)(4095 + curval);
            p = q;
        } else {
            if (curval != 0) {
                r = mem[curval].hh.rh;
                while (r != 0) {
                    {
                        {
                            q = avail;
                            if (q == 0) {
                                q = getavail;
                            } else {
                                avail = mem[q].hh.rh;
                                mem[q].hh.rh = cast(ushort)(0);
                            }
                        }
                        mem[p].hh.rh = cast(ushort)(q);
                        mem[q].hh.lh = cast(ushort)(mem[r].hh.lh);
                        p = q;
                    }
                    r = mem[r].hh.rh;
                }
            }
        }
        list = p;
    } else {
        oldsetting = selector;
        selector = 21;
        b = poolptr;
        switch (curvallevel) {
        case 0:
            printint(curval);
            break;
        case 1:
            {
                printscaled(curval);
                print(397);
            }
            break;
        case 2:
            {
                printspec(curval, 397);
                deleteglueref(curval);
            }
            break;
        case 3:
            {
                printspec(curval, 337);
                deleteglueref(curval);
            }
            break;
        default:
            break;
        }
        selector = oldsetting;
        list = strtoks(b);
    }
    return list;
}
/// §379 — insthetoks  (TeX.p:1629)
void insthetoks()
{
    mem[29988].hh.rh = cast(ushort)(thetoks);
    begintokenlist(mem[tempHead].hh.rh, 4);
}
/// §379 — convtoks  (TeX.p:1628)
void convtoks()
{
    int oldsetting;
    int c;
    int savescannerstatus;
    int b;
    c = curchr;
    switch (c) {
    case 0:
        scanint();
        break;
    case 1:
        scanint();
        break;
    case 2:
        {
            savescannerstatus = scannerstatus;
            scannerstatus = 0;
            gettoken();
            scannerstatus = savescannerstatus;
        }
        break;
    case 3:
        {
            savescannerstatus = scannerstatus;
            scannerstatus = 0;
            gettoken();
            scannerstatus = savescannerstatus;
        }
        break;
    case 4:
        scanfontident();
        break;
    case 5:
        if (jobname == 0) {
            openlogfile();
        }
        break;
    default:
        break;
    }
    oldsetting = selector;
    selector = 21;
    b = poolptr;
    switch (c) {
    case 0:
        printint(curval);
        break;
    case 1:
        printromanint(curval);
        break;
    case 2:
        if (curcs != 0) {
            sprintcs(curcs);
        } else {
            printchar(curchr);
        }
        break;
    case 3:
        printmeaning();
        break;
    case 4:
        {
            print(fontname[curval]);
            if (fontsize[curval] != fontdsize[curval]) {
                print(741);
                printscaled(fontsize[curval]);
                print(397);
            }
        }
        break;
    case 5:
        print(jobname);
        break;
    default:
        break;
    }
    selector = oldsetting;
    mem[29988].hh.rh = cast(ushort)(strtoks(b));
    begintokenlist(mem[tempHead].hh.rh, 4);
}
/// §473 — scantoks  (TeX.p:1994)
int scantoks(bool macrodef, bool xpand)
{
    int t;
    int s;
    int p;
    int q;
    int unbalance;
    int hashbrace;
    if (macrodef) {
        scannerstatus = 2;
    } else {
        scannerstatus = 5;
    }
    warningindex = curcs;
    defref = getavail;
    mem[defref].hh.lh = cast(ushort)(0);
    p = defref;
    hashbrace = 0;
    t = 3120;
    if (macrodef) {
        while (true) {
            resume:
            gettoken();
            if (curtok < 768) {
                goto loopDone;
            }
            if (curcmd == 6) {
                s = 3328 + curchr;
                gettoken();
                if (curtok < 512) {
                    hashbrace = curtok;
                    {
                        q = getavail;
                        mem[p].hh.rh = cast(ushort)(q);
                        mem[q].hh.lh = cast(ushort)(curtok);
                        p = q;
                    }
                    {
                        q = getavail;
                        mem[p].hh.rh = cast(ushort)(q);
                        mem[q].hh.lh = cast(ushort)(3584);
                        p = q;
                    }
                    goto done;
                }
                if (t == 3129) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(744);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 745;
                        helpline[0] = 746;
                    }
                    error();
                    goto resume;
                } else {
                    t++;
                    if (curtok != t) {
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(747);
                        }
                        {
                            helpptr = 2;
                            helpline[1] = 748;
                            helpline[0] = 749;
                        }
                        backerror();
                    }
                    curtok = s;
                }
            }
            {
                q = getavail;
                mem[p].hh.rh = cast(ushort)(q);
                mem[q].hh.lh = cast(ushort)(curtok);
                p = q;
            }
        }
        loopDone:
        {
            q = getavail;
            mem[p].hh.rh = cast(ushort)(q);
            mem[q].hh.lh = cast(ushort)(3584);
            p = q;
        }
        if (curcmd == 2) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(657);
            }
            alignstate++;
            {
                helpptr = 2;
                helpline[1] = 742;
                helpline[0] = 743;
            }
            error();
            goto loopDone3;
        }
        done:
        {}
    } else {
        scanleftbrace();
    }
    unbalance = 1;
    while (true) {
        if (xpand) {
            while (true) {
                getnext();
                if (curcmd <= 100) {
                    goto loopDone2;
                }
                if (curcmd != 109) {
                    expand();
                } else {
                    q = thetoks;
                    if (mem[tempHead].hh.rh != 0) {
                        mem[p].hh.rh = cast(ushort)(mem[tempHead].hh.rh);
                        p = q;
                    }
                }
            }
            loopDone2:
            xtoken();
        } else {
            gettoken();
        }
        if (curtok < 768) {
            if (curcmd < 2) {
                unbalance++;
            } else {
                unbalance--;
                if (unbalance == 0) {
                    goto loopDone3;
                }
            }
        } else {
            if (curcmd == 6) {
                if (macrodef) {
                    s = curtok;
                    if (xpand) {
                        getxtoken();
                    } else {
                        gettoken();
                    }
                    if (curcmd != 6) {
                        if (curtok <= 3120 || curtok > t) {
                            {
                                if (interaction == 3) {
                                    {}
                                }
                                printnl(262);
                                print(750);
                            }
                            sprintcs(warningindex);
                            {
                                helpptr = 3;
                                helpline[2] = 751;
                                helpline[1] = 752;
                                helpline[0] = 753;
                            }
                            backerror();
                            curtok = s;
                        } else {
                            curtok = 1232 + curchr;
                        }
                    }
                }
            }
        }
        {
            q = getavail;
            mem[p].hh.rh = cast(ushort)(q);
            mem[q].hh.lh = cast(ushort)(curtok);
            p = q;
        }
    }
    loopDone3:
    scannerstatus = 0;
    if (hashbrace != 0) {
        q = getavail;
        mem[p].hh.rh = cast(ushort)(q);
        mem[q].hh.lh = cast(ushort)(hashbrace);
        p = q;
    }
    return p;
}
/// §482 — readtoks  (TeX.p:2033)
void readtoks(int n, int r)
{
    int p;
    int q;
    int s;
    int m;
    scannerstatus = 2;
    warningindex = r;
    defref = getavail;
    mem[defref].hh.lh = cast(ushort)(0);
    p = defref;
    {
        q = getavail;
        mem[p].hh.rh = cast(ushort)(q);
        mem[q].hh.lh = cast(ushort)(3584);
        p = q;
    }
    if (n < 0 || n > 15) {
        m = 16;
    } else {
        m = n;
    }
    s = alignstate;
    alignstate = 1000000;
    do {
        beginfilereading();
        curinput.namefield = m + 1;
        if (readopen[m] == 2) {
            if (interaction > 1) {
                if (n < 0) {
                    print(338);
                    terminput();
                } else {
                    println();
                    sprintcs(r);
                    {
                        print(61);
                        terminput();
                    }
                    n = -1;
                }
            } else {
                fatalerror(754);
            }
        } else {
            if (readopen[m] == 1) {
                if (inputln(readfile[m], false)) {
                    readopen[m] = 0;
                } else {
                    aclose(readfile[m]);
                    readopen[m] = 2;
                }
            } else {
                if (!inputln(readfile[m], true)) {
                    aclose(readfile[m]);
                    readopen[m] = 2;
                    if (alignstate != 1000000) {
                        runaway();
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(755);
                        }
                        printesc(534);
                        {
                            helpptr = 1;
                            helpline[0] = 756;
                        }
                        alignstate = 1000000;
                        curinput.limitfield = 0;
                        error();
                    }
                }
            }
        }
        curinput.limitfield = last;
        if (eqtb[endlinecharCode].ival < 0 || eqtb[endlinecharCode].ival > 255) {
            curinput.limitfield--;
        } else {
            buffer[curinput.limitfield] = eqtb[endlinecharCode].ival;
        }
        first = curinput.limitfield + 1;
        curinput.locfield = curinput.startfield;
        curinput.statefield = 33;
        while (true) {
            gettoken();
            if (curtok == 0) {
                goto loopDone;
            }
            if (alignstate < 1000000) {
                do {
                    gettoken();
                } while (!(curtok == 0));
                alignstate = 1000000;
                goto loopDone;
            }
            {
                q = getavail;
                mem[p].hh.rh = cast(ushort)(q);
                mem[q].hh.lh = cast(ushort)(curtok);
                p = q;
            }
        }
        loopDone:
        endfilereading();
    } while (!(alignstate == 1000000));
    curval = defref;
    scannerstatus = 0;
    alignstate = s;
}
/// §379 — passtext  (TeX.p:1626)
void passtext()
{
    int l;
    int savescannerstatus;
    savescannerstatus = scannerstatus;
    scannerstatus = 1;
    l = 0;
    skipline = line;
    while (true) {
        getnext();
        if (curcmd == 106) {
            if (l == 0) {
                goto loopDone;
            }
            if (curchr == 2) {
                l--;
            }
        } else {
            if (curcmd == 105) {
                l++;
            }
        }
    }
    loopDone:
    scannerstatus = savescannerstatus;
}
/// §497 — changeiflimit  (TeX.p:2067)
void changeiflimit(int l, int p)
{
    int q;
    if (p == condptr) {
        iflimit = l;
    } else {
        q = condptr;
        while (true) {
            if (q == 0) {
                confusion(757);
            }
            if (mem[q].hh.rh == p) {
                mem[q].hh.b0 = cast(ubyte)(l);
                return;
            }
            q = mem[q].hh.rh;
        }
    }
}
/// §379 — conditional  (TeX.p:1627)
void conditional()
{
    bool b;
    int r;
    int m;
    int n;
    int p;
    int q;
    int savescannerstatus;
    int savecondptr;
    int thisif;
    {
        p = getnode(2);
        mem[p].hh.rh = cast(ushort)(condptr);
        mem[p].hh.b0 = cast(ubyte)(iflimit);
        mem[p].hh.b1 = cast(ubyte)(curif);
        mem[p + 1].ival = ifline;
        condptr = p;
        curif = curchr;
        iflimit = 1;
        ifline = line;
    }
    savecondptr = condptr;
    thisif = curchr;
    switch (thisif) {
    case 0:
        {
            {
                getxtoken();
                if (curcmd == 0) {
                    if (curchr == 257) {
                        curcmd = 13;
                        curchr = curtok - 4096;
                    }
                }
            }
            if (curcmd > 13 || curchr > 255) {
                m = 0;
                n = 256;
            } else {
                m = curcmd;
                n = curchr;
            }
            {
                getxtoken();
                if (curcmd == 0) {
                    if (curchr == 257) {
                        curcmd = 13;
                        curchr = curtok - 4096;
                    }
                }
            }
            if (curcmd > 13 || curchr > 255) {
                curcmd = 0;
                curchr = 256;
            }
            if (thisif == 0) {
                b = n == curchr;
            } else {
                b = m == curcmd;
            }
        }
        break;
    case 1:
        {
            {
                getxtoken();
                if (curcmd == 0) {
                    if (curchr == 257) {
                        curcmd = 13;
                        curchr = curtok - 4096;
                    }
                }
            }
            if (curcmd > 13 || curchr > 255) {
                m = 0;
                n = 256;
            } else {
                m = curcmd;
                n = curchr;
            }
            {
                getxtoken();
                if (curcmd == 0) {
                    if (curchr == 257) {
                        curcmd = 13;
                        curchr = curtok - 4096;
                    }
                }
            }
            if (curcmd > 13 || curchr > 255) {
                curcmd = 0;
                curchr = 256;
            }
            if (thisif == 0) {
                b = n == curchr;
            } else {
                b = m == curcmd;
            }
        }
        break;
    case 2:
        {
            if (thisif == 2) {
                scanint();
            } else {
                scandimen(false, false, false);
            }
            n = curval;
            do {
                getxtoken();
            } while (!(curcmd != 10));
            if (curtok >= 3132 && curtok <= 3134) {
                r = curtok - 3072;
            } else {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(781);
                }
                printcmdchr(105, thisif);
                {
                    helpptr = 1;
                    helpline[0] = 782;
                }
                backerror();
                r = 61;
            }
            if (thisif == 2) {
                scanint();
            } else {
                scandimen(false, false, false);
            }
            switch (r) {
            case 60:
                b = n < curval;
                break;
            case 61:
                b = n == curval;
                break;
            case 62:
                b = n > curval;
                break;
            default:
                break;
            }
        }
        break;
    case 3:
        {
            if (thisif == 2) {
                scanint();
            } else {
                scandimen(false, false, false);
            }
            n = curval;
            do {
                getxtoken();
            } while (!(curcmd != 10));
            if (curtok >= 3132 && curtok <= 3134) {
                r = curtok - 3072;
            } else {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(781);
                }
                printcmdchr(105, thisif);
                {
                    helpptr = 1;
                    helpline[0] = 782;
                }
                backerror();
                r = 61;
            }
            if (thisif == 2) {
                scanint();
            } else {
                scandimen(false, false, false);
            }
            switch (r) {
            case 60:
                b = n < curval;
                break;
            case 61:
                b = n == curval;
                break;
            case 62:
                b = n > curval;
                break;
            default:
                break;
            }
        }
        break;
    case 4:
        {
            scanint();
            b = (curval & 1) != 0;
        }
        break;
    case 5:
        b = abs(curlist.modefield) == 1;
        break;
    case 6:
        b = abs(curlist.modefield) == 102;
        break;
    case 7:
        b = abs(curlist.modefield) == 203;
        break;
    case 8:
        b = curlist.modefield < 0;
        break;
    case 9:
        {
            scaneightbitint();
            p = eqtb[boxBase + curval].hh.rh;
            if (thisif == 9) {
                b = p == 0;
            } else {
                if (p == 0) {
                    b = false;
                } else {
                    if (thisif == 10) {
                        b = mem[p].hh.b0 == 0;
                    } else {
                        b = mem[p].hh.b0 == 1;
                    }
                }
            }
        }
        break;
    case 10:
        {
            scaneightbitint();
            p = eqtb[boxBase + curval].hh.rh;
            if (thisif == 9) {
                b = p == 0;
            } else {
                if (p == 0) {
                    b = false;
                } else {
                    if (thisif == 10) {
                        b = mem[p].hh.b0 == 0;
                    } else {
                        b = mem[p].hh.b0 == 1;
                    }
                }
            }
        }
        break;
    case 11:
        {
            scaneightbitint();
            p = eqtb[boxBase + curval].hh.rh;
            if (thisif == 9) {
                b = p == 0;
            } else {
                if (p == 0) {
                    b = false;
                } else {
                    if (thisif == 10) {
                        b = mem[p].hh.b0 == 0;
                    } else {
                        b = mem[p].hh.b0 == 1;
                    }
                }
            }
        }
        break;
    case 12:
        {
            savescannerstatus = scannerstatus;
            scannerstatus = 0;
            getnext();
            n = curcs;
            p = curcmd;
            q = curchr;
            getnext();
            if (curcmd != p) {
                b = false;
            } else {
                if (curcmd < 111) {
                    b = curchr == q;
                } else {
                    p = mem[curchr].hh.rh;
                    q = mem[eqtb[n].hh.rh].hh.rh;
                    if (p == q) {
                        b = true;
                    } else {
                        while (p != 0 && q != 0) {
                            if (mem[p].hh.lh != mem[q].hh.lh) {
                                p = 0;
                            } else {
                                p = mem[p].hh.rh;
                                q = mem[q].hh.rh;
                            }
                        }
                        b = p == 0 && q == 0;
                    }
                }
            }
            scannerstatus = savescannerstatus;
        }
        break;
    case 13:
        {
            scanfourbitint();
            b = readopen[curval] == 2;
        }
        break;
    case 14:
        b = true;
        break;
    case 15:
        b = false;
        break;
    case 16:
        {
            scanint();
            n = curval;
            if (eqtb[tracingcommandsCode].ival > 1) {
                begindiagnostic();
                print(783);
                printint(n);
                printchar(125);
                enddiagnostic(false);
            }
            while (n != 0) {
                passtext();
                if (condptr == savecondptr) {
                    if (curchr == 4) {
                        n--;
                    } else {
                        goto loopDone;
                    }
                } else {
                    if (curchr == 2) {
                        p = condptr;
                        ifline = mem[p + 1].ival;
                        curif = mem[p].hh.b1;
                        iflimit = mem[p].hh.b0;
                        condptr = mem[p].hh.rh;
                        freenode(p, 2);
                    }
                }
            }
            changeiflimit(4, savecondptr);
            return;
        }
        break;
    default:
        break;
    }
    if (eqtb[tracingcommandsCode].ival > 1) {
        begindiagnostic();
        if (b) {
            print(779);
        } else {
            print(780);
        }
        enddiagnostic(false);
    }
    if (b) {
        changeiflimit(3, savecondptr);
        return;
    }
    while (true) {
        passtext();
        if (condptr == savecondptr) {
            if (curchr != 4) {
                goto loopDone;
            }
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(777);
            }
            printesc(775);
            {
                helpptr = 1;
                helpline[0] = 778;
            }
            error();
        } else {
            if (curchr == 2) {
                p = condptr;
                ifline = mem[p + 1].ival;
                curif = mem[p].hh.b1;
                iflimit = mem[p].hh.b0;
                condptr = mem[p].hh.rh;
                freenode(p, 2);
            }
        }
    }
    loopDone:
    if (curchr == 2) {
        p = condptr;
        ifline = mem[p + 1].ival;
        curif = mem[p].hh.b1;
        iflimit = mem[p].hh.b0;
        condptr = mem[p].hh.rh;
        freenode(p, 2);
    } else {
        iflimit = 2;
    }
}
/// §515 — beginname  (TeX.p:2127)
void beginname()
{
    areadelimiter = 0;
    extdelimiter = 0;
}
/// §516 — morename  (TeX.p:2128)
bool morename(int c)
{
    bool found;
    if (c == 32) {
        found = false;
    } else {
        {
            if (poolptr + 1 > poolsize) {
                overflow(257, (poolsize - initpoolptr));
            }
        }
        {
            strpool[poolptr] = c;
            poolptr++;
        }
        if (c == 62 || c == 58) {
            areadelimiter = poolptr - strstart[strptr];
            extdelimiter = 0;
        } else {
            if (c == 46 && extdelimiter == 0) {
                extdelimiter = poolptr - strstart[strptr];
            }
        }
        found = true;
    }
    return found;
}
/// §517 — endname  (TeX.p:2135)
void endname()
{
    if (strptr + 3 > maxstrings) {
        overflow(258, (maxstrings - initstrptr));
    }
    if (areadelimiter == 0) {
        curarea = 338;
    } else {
        curarea = strptr;
        strstart[strptr + 1] = strstart[strptr] + areadelimiter;
        strptr++;
    }
    if (extdelimiter == 0) {
        curext = 338;
        curname = makestring;
    } else {
        curname = strptr;
        strstart[strptr + 1] = strstart[strptr] + extdelimiter - areadelimiter - 1;
        strptr++;
        curext = makestring;
    }
}
/// §519 — packfilename  (TeX.p:2143)
void packfilename(int n, int a, int e)
{
    int k;
    int c;
    int j;
    k = 0;
    for (j = strstart[a]; j <= strstart[a + 1] - 1; j++) {
        c = strpool[j];
        k++;
        if (k <= filenamesize) {
            nameoffile[k] = xchr[c];
        }
    }
    for (j = strstart[n]; j <= strstart[n + 1] - 1; j++) {
        c = strpool[j];
        k++;
        if (k <= filenamesize) {
            nameoffile[k] = xchr[c];
        }
    }
    for (j = strstart[e]; j <= strstart[e + 1] - 1; j++) {
        c = strpool[j];
        k++;
        if (k <= filenamesize) {
            nameoffile[k] = xchr[c];
        }
    }
    if (k <= filenamesize) {
        namelength = k;
    } else {
        namelength = filenamesize;
    }
    for (k = namelength + 1; k <= filenamesize; k++) {
        nameoffile[k] = ' ';
    }
}
/// §523 — packbufferedname  (TeX.p:2153)
void packbufferedname(int n, int a, int b)
{
    int k;
    int c;
    int j;
    if (n + b - a + 5 > filenamesize) {
        b = a + filenamesize - n - 5;
    }
    k = 0;
    for (j = 1; j <= n; j++) {
        c = xord[TEXformatdefault[j]];
        k++;
        if (k <= filenamesize) {
            nameoffile[k] = xchr[c];
        }
    }
    for (j = a; j <= b; j++) {
        c = buffer[j];
        k++;
        if (k <= filenamesize) {
            nameoffile[k] = xchr[c];
        }
    }
    for (j = 17; j <= 20; j++) {
        c = xord[TEXformatdefault[j]];
        k++;
        if (k <= filenamesize) {
            nameoffile[k] = xchr[c];
        }
    }
    if (k <= filenamesize) {
        namelength = k;
    } else {
        namelength = filenamesize;
    }
    for (k = namelength + 1; k <= filenamesize; k++) {
        nameoffile[k] = ' ';
    }
}
/// §525 — makenamestring  (TeX.p:2164)
int makenamestring()
{
    int str;
    int k;
    if (poolptr + namelength > poolsize || strptr == maxstrings || poolptr - strstart[strptr] > 0) {
        str = 63;
    } else {
        for (k = 1; k <= namelength; k++) {
            strpool[poolptr] = xord[nameoffile[k]];
            poolptr++;
        }
        str = makestring;
    }
    return str;
}
/// §525 — amakenamestring  (TeX.p:2169)
int amakenamestring(ref TextFile f)
{
    return makenamestring;
}
/// §525 — bmakenamestring  (TeX.p:2171)
int bmakenamestring(ref ByteFile f)
{
    return makenamestring;
}
/// §525 — wmakenamestring  (TeX.p:2173)
int wmakenamestring(ref WordFile f)
{
    return makenamestring;
}
/// §526 — scanfilename  (TeX.p:2175)
void scanfilename()
{
    nameinprogress = true;
    beginname();
    do {
        getxtoken();
    } while (!(curcmd != 10));
    while (true) {
        if (curcmd > 12 || curchr > 255) {
            backinput();
            goto loopDone;
        }
        if (!morename(curchr)) {
            goto loopDone;
        }
        getxtoken();
    }
    loopDone:
    endname();
    nameinprogress = false;
}
/// §529 — packjobname  (TeX.p:2180)
void packjobname(int s)
{
    curarea = 338;
    curext = s;
    curname = jobname;
    packfilename(curname, curarea, curext);
}
/// §530 — promptfilename  (TeX.p:2182)
void promptfilename(int s, int e)
{
    int k;
    if (interaction == 2) {
        {}
    }
    if (s == 787) {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(788);
    } else {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(789);
    }
    printfilename(curname, curarea, curext);
    print(790);
    if (e == 791) {
        showcontext();
    }
    printnl(792);
    print(s);
    if (interaction < 2) {
        fatalerror(793);
    }
    breakin(termin, true);
    {
        print(568);
        terminput();
    }
    {
        beginname();
        k = first;
        while (buffer[k] == 32 && k < last) {
            k++;
        }
        while (true) {
            if (k == last) {
                goto loopDone;
            }
            if (!morename(buffer[k])) {
                goto loopDone;
            }
            k++;
        }
        loopDone:
        endname();
    }
    if (curext == 338) {
        curext = e;
    }
    packfilename(curname, curarea, curext);
}
/// §78 — openlogfile  (TeX.p:371)
void openlogfile()
{
    int oldsetting;
    int k;
    int l;
    oldsetting = selector;
    if (jobname == 0) {
        jobname = 796;
    }
    packjobname(797);
    while (!aopenout(logfile)) {
        selector = 17;
        promptfilename(799, 797);
    }
    logname = amakenamestring(logfile);
    selector = 18;
    logopened = true;
    {
        write_(logfile, "This is TeX, Version 3.141592653");
        slowprint(formatident);
        print(800);
        printint(sysday);
        printchar(32);
                for (k = 3 * sysmonth - 2; k <= 3 * sysmonth; k++) {
            write_(logfile, cast(char)months[k]);
        }
        printchar(32);
        printint(sysyear);
        printchar(32);
        printtwo((systime / 60));
        printchar(58);
        printtwo((systime % 60));
    }
    inputstack[inputptr] = curinput;
    printnl(798);
    l = inputstack[0].limitfield;
    if (buffer[l] == eqtb[endlinecharCode].ival) {
        l--;
    }
    for (k = 1; k <= l; k++) {
        print(buffer[k]);
    }
    println();
    selector = oldsetting + 2;
}
/// §379 — startinput  (TeX.p:1627)
void startinput()
{
    scanfilename();
    if (curext == 338) {
        curext = 791;
    }
    packfilename(curname, curarea, curext);
    while (true) {
        beginfilereading();
        if (aopenin(inputfile[curinput.indexfield])) {
            goto loopDone;
        }
        if (curarea == 338) {
            packfilename(curname, 784, curext);
            if (aopenin(inputfile[curinput.indexfield])) {
                goto loopDone;
            }
        }
        endfilereading();
        promptfilename(787, 791);
    }
    loopDone:
    curinput.namefield = amakenamestring(inputfile[curinput.indexfield]);
    if (jobname == 0) {
        jobname = curname;
        openlogfile();
    }
    if (termoffset + (strstart[curinput.namefield + 1] - strstart[curinput.namefield]) > maxprintline - 2) {
        println();
    } else {
        if (termoffset > 0 || fileoffset > 0) {
            printchar(32);
        }
    }
    printchar(40);
    openparens++;
    slowprint(curinput.namefield);
    break_(termout);
    curinput.statefield = 33;
    if (curinput.namefield == strptr - 1) {
        {
            strptr--;
            poolptr = strstart[strptr];
        }
        curinput.namefield = curname;
    }
    {
        line = 1;
        if (inputln(inputfile[curinput.indexfield], false)) {
            {}
        }
        firmuptheline();
        if (eqtb[endlinecharCode].ival < 0 || eqtb[endlinecharCode].ival > 255) {
            curinput.limitfield--;
        } else {
            buffer[curinput.limitfield] = eqtb[endlinecharCode].ival;
        }
        first = curinput.limitfield + 1;
        curinput.locfield = curinput.startfield;
    }
}
/// §560 — readfontinfo  (TeX.p:2229)
int readfontinfo(int u, int nom, int aire, int s)
{
    int k;
    bool fileopened;
    int lf;
    int lh;
    int bc;
    int ec;
    int nw;
    int nh;
    int nd;
    int ni;
    int nl;
    int nk;
    int ne;
    int np;
    int f;
    int g;
    int a;
    int b;
    int c;
    int d;
    fourquarters qw;
    int sw;
    int bchlabel;
    int bchar;
    int z;
    int alpha;
    int beta;
    g = 0;
    fileopened = false;
    if (aire == 338) {
        packfilename(nom, 785, 811);
    } else {
        packfilename(nom, aire, 811);
    }
    if (!bopenin(tfmfile)) {
        goto done2;
    }
    fileopened = true;
    {
        {
            lf = tfmfile.current;
            if (lf > 127) {
                goto done2;
            }
            get_(tfmfile);
            lf = lf * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            lh = tfmfile.current;
            if (lh > 127) {
                goto done2;
            }
            get_(tfmfile);
            lh = lh * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            bc = tfmfile.current;
            if (bc > 127) {
                goto done2;
            }
            get_(tfmfile);
            bc = bc * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            ec = tfmfile.current;
            if (ec > 127) {
                goto done2;
            }
            get_(tfmfile);
            ec = ec * 256 + tfmfile.current;
        }
        if (bc > ec + 1 || ec > 255) {
            goto done2;
        }
        if (bc > 255) {
            bc = 1;
            ec = 0;
        }
        get_(tfmfile);
        {
            nw = tfmfile.current;
            if (nw > 127) {
                goto done2;
            }
            get_(tfmfile);
            nw = nw * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            nh = tfmfile.current;
            if (nh > 127) {
                goto done2;
            }
            get_(tfmfile);
            nh = nh * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            nd = tfmfile.current;
            if (nd > 127) {
                goto done2;
            }
            get_(tfmfile);
            nd = nd * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            ni = tfmfile.current;
            if (ni > 127) {
                goto done2;
            }
            get_(tfmfile);
            ni = ni * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            nl = tfmfile.current;
            if (nl > 127) {
                goto done2;
            }
            get_(tfmfile);
            nl = nl * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            nk = tfmfile.current;
            if (nk > 127) {
                goto done2;
            }
            get_(tfmfile);
            nk = nk * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            ne = tfmfile.current;
            if (ne > 127) {
                goto done2;
            }
            get_(tfmfile);
            ne = ne * 256 + tfmfile.current;
        }
        get_(tfmfile);
        {
            np = tfmfile.current;
            if (np > 127) {
                goto done2;
            }
            get_(tfmfile);
            np = np * 256 + tfmfile.current;
        }
        if ((lf != ((((((((((6 + lh) + ((ec - bc) + 1)) + nw) + nh) + nd) + ni) + nl) + nk) + ne) + np))) {
            goto done2;
        }
        if (nw == 0 || nh == 0 || nd == 0 || ni == 0) {
            goto done2;
        }
    }
    lf = lf - 6 - lh;
    if (np < 7) {
        lf = lf + 7 - np;
    }
    if (fontptr == fontmax || fmemptr + lf > fontmemsize) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(802);
        }
        sprintcs(u);
        printchar(61);
        printfilename(nom, aire, 338);
        if (s >= 0) {
            print(741);
            printscaled(s);
            print(397);
        } else {
            if (s != -1000) {
                print(803);
                printint((-s));
            }
        }
        print(812);
        {
            helpptr = 4;
            helpline[3] = 813;
            helpline[2] = 814;
            helpline[1] = 815;
            helpline[0] = 816;
        }
        error();
        goto done3;
    }
    f = fontptr + 1;
    charbase[f] = fmemptr - bc;
    widthbase[f] = charbase[f] + ec + 1;
    heightbase[f] = widthbase[f] + nw;
    depthbase[f] = heightbase[f] + nh;
    italicbase[f] = depthbase[f] + nd;
    ligkernbase[f] = italicbase[f] + ni;
    kernbase[f] = ligkernbase[f] + nl - 256 * 128;
    extenbase[f] = kernbase[f] + 256 * 128 + nk;
    parambase[f] = extenbase[f] + ne;
    {
        if (lh < 2) {
            goto done2;
        }
        {
            get_(tfmfile);
            a = tfmfile.current;
            qw.b0 = cast(ubyte)(a + 0);
            get_(tfmfile);
            b = tfmfile.current;
            qw.b1 = cast(ubyte)(b + 0);
            get_(tfmfile);
            c = tfmfile.current;
            qw.b2 = cast(ubyte)(c + 0);
            get_(tfmfile);
            d = tfmfile.current;
            qw.b3 = cast(ubyte)(d + 0);
            fontcheck[f] = qw;
        }
        get_(tfmfile);
        {
            z = tfmfile.current;
            if (z > 127) {
                goto done2;
            }
            get_(tfmfile);
            z = z * 256 + tfmfile.current;
        }
        get_(tfmfile);
        z = z * 256 + tfmfile.current;
        get_(tfmfile);
        z = z * 16 + tfmfile.current / 16;
        if (z < 65536) {
            goto done2;
        }
        while (lh > 2) {
            get_(tfmfile);
            get_(tfmfile);
            get_(tfmfile);
            get_(tfmfile);
            lh--;
        }
        fontdsize[f] = z;
        if (s != -1000) {
            if (s >= 0) {
                z = s;
            } else {
                z = xnoverd(z, -s, 1000);
            }
        }
        fontsize[f] = z;
    }
    for (k = fmemptr; k <= widthbase[f] - 1; k++) {
        {
            get_(tfmfile);
            a = tfmfile.current;
            qw.b0 = cast(ubyte)(a + 0);
            get_(tfmfile);
            b = tfmfile.current;
            qw.b1 = cast(ubyte)(b + 0);
            get_(tfmfile);
            c = tfmfile.current;
            qw.b2 = cast(ubyte)(c + 0);
            get_(tfmfile);
            d = tfmfile.current;
            qw.b3 = cast(ubyte)(d + 0);
            fontinfo[k].qqqq = qw;
        }
        if (a >= nw || b / 16 >= nh || b % 16 >= nd || c / 4 >= ni) {
            goto done2;
        }
        switch (c % 4) {
        case 1:
            if (d >= nl) {
                goto done2;
            }
            break;
        case 3:
            if (d >= ne) {
                goto done2;
            }
            break;
        case 2:
            {
                {
                    if (d < bc || d > ec) {
                        goto done2;
                    }
                }
                while (d < k + bc - fmemptr) {
                    qw = fontinfo[charbase[f] + d].qqqq;
                    if ((qw.b2 - 0) % 4 != 2) {
                        goto done;
                    }
                    d = qw.b3 - 0;
                }
                if (d == k + bc - fmemptr) {
                    goto done2;
                }
                done:
                {}
            }
            break;
        default:
            {}
        }
    }
    {
        {
            alpha = 16;
            while (z >= 8388608) {
                z = z / 2;
                alpha += alpha;
            }
            beta = 256 / alpha;
            alpha = alpha * z;
        }
        for (k = widthbase[f]; k <= ligkernbase[f] - 1; k++) {
            get_(tfmfile);
            a = tfmfile.current;
            get_(tfmfile);
            b = tfmfile.current;
            get_(tfmfile);
            c = tfmfile.current;
            get_(tfmfile);
            d = tfmfile.current;
            sw = ((d * z / 256 + c * z) / 256 + b * z) / beta;
            if (a == 0) {
                fontinfo[k].ival = sw;
            } else {
                if (a == 255) {
                    fontinfo[k].ival = sw - alpha;
                } else {
                    goto done2;
                }
            }
        }
        if (fontinfo[widthbase[f]].ival != 0) {
            goto done2;
        }
        if (fontinfo[heightbase[f]].ival != 0) {
            goto done2;
        }
        if (fontinfo[depthbase[f]].ival != 0) {
            goto done2;
        }
        if (fontinfo[italicbase[f]].ival != 0) {
            goto done2;
        }
    }
    bchlabel = 32767;
    bchar = 256;
    if (nl > 0) {
        for (k = ligkernbase[f]; k <= kernbase[f] + 256 * 128 - 1; k++) {
            {
                get_(tfmfile);
                a = tfmfile.current;
                qw.b0 = cast(ubyte)(a + 0);
                get_(tfmfile);
                b = tfmfile.current;
                qw.b1 = cast(ubyte)(b + 0);
                get_(tfmfile);
                c = tfmfile.current;
                qw.b2 = cast(ubyte)(c + 0);
                get_(tfmfile);
                d = tfmfile.current;
                qw.b3 = cast(ubyte)(d + 0);
                fontinfo[k].qqqq = qw;
            }
            if (a > 128) {
                if (256 * c + d >= nl) {
                    goto done2;
                }
                if (a == 255) {
                    if (k == ligkernbase[f]) {
                        bchar = b;
                    }
                }
            } else {
                if (b != bchar) {
                    {
                        if (b < bc || b > ec) {
                            goto done2;
                        }
                    }
                    qw = fontinfo[charbase[f] + b].qqqq;
                    if (!(qw.b0 > 0)) {
                        goto done2;
                    }
                }
                if (c < 128) {
                    {
                        if (d < bc || d > ec) {
                            goto done2;
                        }
                    }
                    qw = fontinfo[charbase[f] + d].qqqq;
                    if (!(qw.b0 > 0)) {
                        goto done2;
                    }
                } else {
                    if (256 * (c - 128) + d >= nk) {
                        goto done2;
                    }
                }
                if (a < 128) {
                    if (k - ligkernbase[f] + a + 1 >= nl) {
                        goto done2;
                    }
                }
            }
        }
        if (a == 255) {
            bchlabel = 256 * c + d;
        }
    }
    for (k = kernbase[f] + 256 * 128; k <= extenbase[f] - 1; k++) {
        get_(tfmfile);
        a = tfmfile.current;
        get_(tfmfile);
        b = tfmfile.current;
        get_(tfmfile);
        c = tfmfile.current;
        get_(tfmfile);
        d = tfmfile.current;
        sw = ((d * z / 256 + c * z) / 256 + b * z) / beta;
        if (a == 0) {
            fontinfo[k].ival = sw;
        } else {
            if (a == 255) {
                fontinfo[k].ival = sw - alpha;
            } else {
                goto done2;
            }
        }
    }
    for (k = extenbase[f]; k <= parambase[f] - 1; k++) {
        {
            get_(tfmfile);
            a = tfmfile.current;
            qw.b0 = cast(ubyte)(a + 0);
            get_(tfmfile);
            b = tfmfile.current;
            qw.b1 = cast(ubyte)(b + 0);
            get_(tfmfile);
            c = tfmfile.current;
            qw.b2 = cast(ubyte)(c + 0);
            get_(tfmfile);
            d = tfmfile.current;
            qw.b3 = cast(ubyte)(d + 0);
            fontinfo[k].qqqq = qw;
        }
        if (a != 0) {
            {
                if (a < bc || a > ec) {
                    goto done2;
                }
            }
            qw = fontinfo[charbase[f] + a].qqqq;
            if (!(qw.b0 > 0)) {
                goto done2;
            }
        }
        if (b != 0) {
            {
                if (b < bc || b > ec) {
                    goto done2;
                }
            }
            qw = fontinfo[charbase[f] + b].qqqq;
            if (!(qw.b0 > 0)) {
                goto done2;
            }
        }
        if (c != 0) {
            {
                if (c < bc || c > ec) {
                    goto done2;
                }
            }
            qw = fontinfo[charbase[f] + c].qqqq;
            if (!(qw.b0 > 0)) {
                goto done2;
            }
        }
        {
            {
                if (d < bc || d > ec) {
                    goto done2;
                }
            }
            qw = fontinfo[charbase[f] + d].qqqq;
            if (!(qw.b0 > 0)) {
                goto done2;
            }
        }
    }
    {
        for (k = 1; k <= np; k++) {
            if (k == 1) {
                get_(tfmfile);
                sw = tfmfile.current;
                if (sw > 127) {
                    sw -= 256;
                }
                get_(tfmfile);
                sw = sw * 256 + tfmfile.current;
                get_(tfmfile);
                sw = sw * 256 + tfmfile.current;
                get_(tfmfile);
                fontinfo[parambase[f]].ival = sw * 16 + tfmfile.current / 16;
            } else {
                get_(tfmfile);
                a = tfmfile.current;
                get_(tfmfile);
                b = tfmfile.current;
                get_(tfmfile);
                c = tfmfile.current;
                get_(tfmfile);
                d = tfmfile.current;
                sw = ((d * z / 256 + c * z) / 256 + b * z) / beta;
                if (a == 0) {
                    fontinfo[parambase[f] + k - 1].ival = sw;
                } else {
                    if (a == 255) {
                        fontinfo[parambase[f] + k - 1].ival = sw - alpha;
                    } else {
                        goto done2;
                    }
                }
            }
        }
        if (eof_(tfmfile)) {
            goto done2;
        }
        for (k = np + 1; k <= 7; k++) {
            fontinfo[parambase[f] + k - 1].ival = 0;
        }
    }
    if (np >= 7) {
        fontparams[f] = np;
    } else {
        fontparams[f] = 7;
    }
    hyphenchar[f] = eqtb[defaulthyphencharCode].ival;
    skewchar[f] = eqtb[defaultskewcharCode].ival;
    if (bchlabel < nl) {
        bcharlabel[f] = bchlabel + ligkernbase[f];
    } else {
        bcharlabel[f] = 0;
    }
    fontbchar[f] = bchar + 0;
    fontfalsebchar[f] = bchar + 0;
    if (bchar <= ec) {
        if (bchar >= bc) {
            qw = fontinfo[charbase[f] + bchar].qqqq;
            if (qw.b0 > 0) {
                fontfalsebchar[f] = 256;
            }
        }
    }
    fontname[f] = nom;
    fontarea[f] = aire;
    fontbc[f] = bc;
    fontec[f] = ec;
    fontglue[f] = 0;
    charbase[f] -= 0;
    widthbase[f] -= 0;
    ligkernbase[f] -= 0;
    kernbase[f] -= 0;
    extenbase[f] -= 0;
    parambase[f]--;
    fmemptr += lf;
    fontptr = f;
    g = f;
    goto done3;
    done2:
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(802);
    }
    sprintcs(u);
    printchar(61);
    printfilename(nom, aire, 338);
    if (s >= 0) {
        print(741);
        printscaled(s);
        print(397);
    } else {
        if (s != -1000) {
            print(803);
            printint((-s));
        }
    }
    if (fileopened) {
        print(804);
    } else {
        print(805);
    }
    {
        helpptr = 5;
        helpline[4] = 806;
        helpline[3] = 807;
        helpline[2] = 808;
        helpline[1] = 809;
        helpline[0] = 810;
    }
    error();
    done3:
    if (fileopened) {
        bclose(tfmfile);
    }
    return g;
}
/// §581 — charwarning  (TeX.p:2365)
void charwarning(int f, int c)
{
    if (eqtb[tracinglostcharsCode].ival > 0) {
        begindiagnostic();
        printnl(825);
        print(c);
        print(826);
        slowprint(fontname[f]);
        printchar(33);
        enddiagnostic(false);
    }
}
/// §582 — newcharacter  (TeX.p:2369)
int newcharacter(int f, int c)
{
    int spot;
    int p;
    if (fontbc[f] <= c) {
        if (fontec[f] >= c) {
            if (fontinfo[charbase[f] + c + 0].qqqq.b0 > 0) {
                p = getavail;
                mem[p].hh.b0 = cast(ubyte)(f);
                mem[p].hh.b1 = cast(ubyte)(c + 0);
                spot = p;
                goto done;
            }
        }
    }
    charwarning(f, c);
    spot = 0;
    done:
    {}
    return spot;
}
/// §597 — writedvi  (TeX.p:2374)
void writedvi(int a, int b)
{
    int k;
    for (k = a; k <= b; k++) {
        write_(dvifile, dvibuf[k]);
    }
}
/// §598 — dviswap  (TeX.p:2376)
void dviswap()
{
    if (dvilimit == dvibufsize) {
        writedvi(0, (halfbuf - 1));
        dvilimit = halfbuf;
        dvioffset += dvibufsize;
        dviptr = 0;
    } else {
        writedvi(halfbuf, (dvibufsize - 1));
        dvilimit = dvibufsize;
    }
    dvigone += halfbuf;
}
/// §600 — dvifour  (TeX.p:2380)
void dvifour(int x)
{
    if (x >= 0) {
        dvibuf[dviptr] = x / 16777216;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    } else {
        x += 1073741824;
        x += 1073741824;
        {
            dvibuf[dviptr] = x / 16777216 + 128;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
    }
    x = x % 16777216;
    {
        dvibuf[dviptr] = x / 65536;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    x = x % 65536;
    {
        dvibuf[dviptr] = x / 256;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = x % 256;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
}
/// §601 — dvipop  (TeX.p:2391)
void dvipop(int l)
{
    if (l == dvioffset + dviptr && dviptr > 0) {
        dviptr--;
    } else {
        dvibuf[dviptr] = 142;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
}
/// §602 — dvifontdef  (TeX.p:2395)
void dvifontdef(int f)
{
    int k;
    {
        dvibuf[dviptr] = 243;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = f - 1;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = fontcheck[f].b0 - 0;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = fontcheck[f].b1 - 0;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = fontcheck[f].b2 - 0;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = fontcheck[f].b3 - 0;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    dvifour(fontsize[f]);
    dvifour(fontdsize[f]);
    {
        dvibuf[dviptr] = strstart[fontarea[f] + 1] - strstart[fontarea[f]];
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    {
        dvibuf[dviptr] = strstart[fontname[f] + 1] - strstart[fontname[f]];
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    for (k = strstart[fontarea[f]]; k <= strstart[fontarea[f] + 1] - 1; k++) {
        dvibuf[dviptr] = strpool[k];
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    for (k = strstart[fontname[f]]; k <= strstart[fontname[f] + 1] - 1; k++) {
        dvibuf[dviptr] = strpool[k];
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
}
/// §607 — movement  (TeX.p:2417)
void movement(int w, int o)
{
    int mstate;
    int p;
    int q;
    int k;
    q = getnode(3);
    mem[q + 1].ival = w;
    mem[q + 2].ival = dvioffset + dviptr;
    if (o == 157) {
        mem[q].hh.rh = cast(ushort)(downptr);
        downptr = q;
    } else {
        mem[q].hh.rh = cast(ushort)(rightptr);
        rightptr = q;
    }
    p = mem[q].hh.rh;
    mstate = 0;
    while (p != 0) {
        if (mem[p + 1].ival == w) {
            switch (mstate + mem[p].hh.lh) {
            case 3:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 5;
                    mem[p].hh.lh = cast(ushort)(1);
                    goto done3;
                }
                break;
            case 4:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 5;
                    mem[p].hh.lh = cast(ushort)(1);
                    goto done3;
                }
                break;
            case 15:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 5;
                    mem[p].hh.lh = cast(ushort)(1);
                    goto done3;
                }
                break;
            case 16:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 5;
                    mem[p].hh.lh = cast(ushort)(1);
                    goto done3;
                }
                break;
            case 5:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 10;
                    mem[p].hh.lh = cast(ushort)(2);
                    goto done3;
                }
                break;
            case 9:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 10;
                    mem[p].hh.lh = cast(ushort)(2);
                    goto done3;
                }
                break;
            case 11:
                if (mem[p + 2].ival < dvigone) {
                    goto loopDone;
                } else {
                    k = mem[p + 2].ival - dvioffset;
                    if (k < 0) {
                        k += dvibufsize;
                    }
                    dvibuf[k] += 10;
                    mem[p].hh.lh = cast(ushort)(2);
                    goto done3;
                }
                break;
            case 1:
                goto done3;
                break;
            case 2:
                goto done3;
                break;
            case 8:
                goto done3;
                break;
            case 13:
                goto done3;
                break;
            default:
                {}
            }
        } else {
            switch (mstate + mem[p].hh.lh) {
            case 1:
                mstate = 6;
                break;
            case 2:
                mstate = 12;
                break;
            case 8:
                goto loopDone;
                break;
            case 13:
                goto loopDone;
                break;
            default:
                {}
            }
        }
        p = mem[p].hh.rh;
    }
    loopDone:
    {}
    mem[q].hh.lh = cast(ushort)(3);
    if (abs(w) >= 8388608) {
        {
            dvibuf[dviptr] = o + 3;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        dvifour(w);
        return;
    }
    if (abs(w) >= 32768) {
        {
            dvibuf[dviptr] = o + 2;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        if (w < 0) {
            w += 16777216;
        }
        {
            dvibuf[dviptr] = w / 65536;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        w = w % 65536;
        goto done;
    }
    if (abs(w) >= 128) {
        {
            dvibuf[dviptr] = o + 1;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        if (w < 0) {
            w += 65536;
        }
        goto done;
    }
    {
        dvibuf[dviptr] = o;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    if (w < 0) {
        w += 256;
    }
    goto done2;
    done:
    {
        dvibuf[dviptr] = w / 256;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    done2:
    {
        dvibuf[dviptr] = w % 256;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    return;
    done3:
    mem[q].hh.lh = cast(ushort)(mem[p].hh.lh);
    if (mem[q].hh.lh == 1) {
        {
            dvibuf[dviptr] = o + 4;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        while (mem[q].hh.rh != p) {
            q = mem[q].hh.rh;
            switch (mem[q].hh.lh) {
            case 3:
                mem[q].hh.lh = cast(ushort)(5);
                break;
            case 4:
                mem[q].hh.lh = cast(ushort)(6);
                break;
            default:
                {}
            }
        }
    } else {
        {
            dvibuf[dviptr] = o + 9;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        while (mem[q].hh.rh != p) {
            q = mem[q].hh.rh;
            switch (mem[q].hh.lh) {
            case 3:
                mem[q].hh.lh = cast(ushort)(4);
                break;
            case 5:
                mem[q].hh.lh = cast(ushort)(6);
                break;
            default:
                {}
            }
        }
    }
}
/// §615 — prunemovements  (TeX.p:2456)
void prunemovements(int l)
{
    int p;
    while (downptr != 0) {
        if (mem[downptr + 2].ival < l) {
            goto loopDone;
        }
        p = downptr;
        downptr = mem[p].hh.rh;
        freenode(p, 3);
    }
    loopDone:
    while (rightptr != 0) {
        if (mem[rightptr + 2].ival < l) {
            return;
        }
        p = rightptr;
        rightptr = mem[p].hh.rh;
        freenode(p, 3);
    }
}
/// §1368 — specialout  (TeX.p:2463)
void specialout(int p)
{
    int oldsetting;
    int k;
    if (curh != dvih) {
        movement((curh - dvih), 143);
        dvih = curh;
    }
    if (curv != dviv) {
        movement((curv - dviv), 157);
        dviv = curv;
    }
    oldsetting = selector;
    selector = 21;
    showtokenlist(mem[mem[(p + 1)].hh.rh].hh.rh, 0, (poolsize - poolptr));
    selector = oldsetting;
    {
        if (poolptr + 1 > poolsize) {
            overflow(257, (poolsize - initpoolptr));
        }
    }
    if (poolptr - strstart[strptr] < 256) {
        {
            dvibuf[dviptr] = 239;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        {
            dvibuf[dviptr] = poolptr - strstart[strptr];
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
    } else {
        {
            dvibuf[dviptr] = 242;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        dvifour((poolptr - strstart[strptr]));
    }
    for (k = strstart[strptr]; k <= poolptr - 1; k++) {
        dvibuf[dviptr] = strpool[k];
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    poolptr = strstart[strptr];
}
/// §1370 — writeout  (TeX.p:2481)
void writeout(int p)
{
    int oldsetting;
    int oldmode;
    int j;
    int q;
    int r;
    q = getavail;
    mem[q].hh.lh = cast(ushort)(637);
    r = getavail;
    mem[q].hh.rh = cast(ushort)(r);
    mem[r].hh.lh = cast(ushort)(6717);
    begintokenlist(q, 4);
    begintokenlist(mem[(p + 1)].hh.rh, 15);
    q = getavail;
    mem[q].hh.lh = cast(ushort)(379);
    begintokenlist(q, 4);
    oldmode = curlist.modefield;
    curlist.modefield = 0;
    curcs = writeloc;
    q = scantoks(false, true);
    gettoken();
    if (curtok != 6717) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1297);
        }
        {
            helpptr = 2;
            helpline[1] = 1298;
            helpline[0] = 1012;
        }
        error();
        do {
            gettoken();
        } while (!(curtok == 6717));
    }
    curlist.modefield = oldmode;
    endtokenlist();
    oldsetting = selector;
    j = mem[p + 1].hh.lh;
    if (writeopen[j]) {
        selector = j;
    } else {
        if (j == 17 && selector == 19) {
            selector = 18;
        }
        printnl(338);
    }
    tokenshow(defref);
    println();
    flushlist(defref);
    selector = oldsetting;
}
/// §1373 — outwhat  (TeX.p:2495)
void outwhat(int p)
{
    int j;
    switch (mem[p].hh.b1) {
    case 0:
        if (!doingleaders) {
            j = mem[p + 1].hh.lh;
            if (mem[p].hh.b1 == 1) {
                writeout(p);
            } else {
                if (writeopen[j]) {
                    aclose(writefile[j]);
                }
                if (mem[p].hh.b1 == 2) {
                    writeopen[j] = false;
                } else {
                    if (j < 16) {
                        curname = mem[p + 1].hh.rh;
                        curarea = mem[p + 2].hh.lh;
                        curext = mem[p + 2].hh.rh;
                        if (curext == 338) {
                            curext = 791;
                        }
                        packfilename(curname, curarea, curext);
                        while (!aopenout(writefile[j])) {
                            promptfilename(1300, 791);
                        }
                        writeopen[j] = true;
                    }
                }
            }
        }
        break;
    case 1:
        if (!doingleaders) {
            j = mem[p + 1].hh.lh;
            if (mem[p].hh.b1 == 1) {
                writeout(p);
            } else {
                if (writeopen[j]) {
                    aclose(writefile[j]);
                }
                if (mem[p].hh.b1 == 2) {
                    writeopen[j] = false;
                } else {
                    if (j < 16) {
                        curname = mem[p + 1].hh.rh;
                        curarea = mem[p + 2].hh.lh;
                        curext = mem[p + 2].hh.rh;
                        if (curext == 338) {
                            curext = 791;
                        }
                        packfilename(curname, curarea, curext);
                        while (!aopenout(writefile[j])) {
                            promptfilename(1300, 791);
                        }
                        writeopen[j] = true;
                    }
                }
            }
        }
        break;
    case 2:
        if (!doingleaders) {
            j = mem[p + 1].hh.lh;
            if (mem[p].hh.b1 == 1) {
                writeout(p);
            } else {
                if (writeopen[j]) {
                    aclose(writefile[j]);
                }
                if (mem[p].hh.b1 == 2) {
                    writeopen[j] = false;
                } else {
                    if (j < 16) {
                        curname = mem[p + 1].hh.rh;
                        curarea = mem[p + 2].hh.lh;
                        curext = mem[p + 2].hh.rh;
                        if (curext == 338) {
                            curext = 791;
                        }
                        packfilename(curname, curarea, curext);
                        while (!aopenout(writefile[j])) {
                            promptfilename(1300, 791);
                        }
                        writeopen[j] = true;
                    }
                }
            }
        }
        break;
    case 3:
        specialout(p);
        break;
    case 4:
        {}
        break;
    default:
        confusion(1299);
    }
}
/// §1374 — hlistout  (TeX.p:2505)
void hlistout()
{
    int baseline;
    int leftedge;
    int saveh;
    int savev;
    int thisbox;
    int gorder;
    int gsign;
    int p;
    int saveloc;
    int leaderbox;
    int leaderwd;
    int lx;
    bool outerdoingleaders;
    int edge;
    double gluetemp;
    double curglue;
    int curg;
    curg = 0;
    curglue = 0;
    thisbox = tempptr;
    gorder = mem[thisbox + 5].hh.b1;
    gsign = mem[thisbox + 5].hh.b0;
    p = mem[thisbox + 5].hh.rh;
    curs++;
    if (curs > 0) {
        dvibuf[dviptr] = 141;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    if (curs > maxpush) {
        maxpush = curs;
    }
    saveloc = dvioffset + dviptr;
    baseline = curv;
    leftedge = curh;
    while (p != 0) {
        retry:
        if (p >= himemmin) {
            if (curh != dvih) {
                movement((curh - dvih), 143);
                dvih = curh;
            }
            if (curv != dviv) {
                movement((curv - dviv), 157);
                dviv = curv;
            }
            do {
                f = mem[p].hh.b0;
                c = mem[p].hh.b1;
                if (f != dvif) {
                    if (!fontused[f]) {
                        dvifontdef(f);
                        fontused[f] = true;
                    }
                    if (f <= 64) {
                        dvibuf[dviptr] = f + 170;
                        dviptr++;
                        if (dviptr == dvilimit) {
                            dviswap();
                        }
                    } else {
                        {
                            dvibuf[dviptr] = 235;
                            dviptr++;
                            if (dviptr == dvilimit) {
                                dviswap();
                            }
                        }
                        {
                            dvibuf[dviptr] = f - 1;
                            dviptr++;
                            if (dviptr == dvilimit) {
                                dviswap();
                            }
                        }
                    }
                    dvif = f;
                }
                if (c >= 128) {
                    dvibuf[dviptr] = 128;
                    dviptr++;
                    if (dviptr == dvilimit) {
                        dviswap();
                    }
                }
                {
                    dvibuf[dviptr] = c - 0;
                    dviptr++;
                    if (dviptr == dvilimit) {
                        dviswap();
                    }
                }
                curh += fontinfo[widthbase[f] + fontinfo[charbase[f] + c].qqqq.b0].ival;
                p = mem[p].hh.rh;
            } while (!(!(p >= himemmin)));
            dvih = curh;
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                if (mem[p + 5].hh.rh == 0) {
                    curh += mem[p + 1].ival;
                } else {
                    saveh = dvih;
                    savev = dviv;
                    curv = baseline + mem[p + 4].ival;
                    tempptr = p;
                    edge = curh;
                    if (mem[p].hh.b0 == 1) {
                        vlistout();
                    } else {
                        hlistout();
                    }
                    dvih = saveh;
                    dviv = savev;
                    curh = edge + mem[p + 1].ival;
                    curv = baseline;
                }
                break;
            case 1:
                if (mem[p + 5].hh.rh == 0) {
                    curh += mem[p + 1].ival;
                } else {
                    saveh = dvih;
                    savev = dviv;
                    curv = baseline + mem[p + 4].ival;
                    tempptr = p;
                    edge = curh;
                    if (mem[p].hh.b0 == 1) {
                        vlistout();
                    } else {
                        hlistout();
                    }
                    dvih = saveh;
                    dviv = savev;
                    curh = edge + mem[p + 1].ival;
                    curv = baseline;
                }
                break;
            case 2:
                {
                    ruleht = mem[p + 3].ival;
                    ruledp = mem[p + 2].ival;
                    rulewd = mem[p + 1].ival;
                    goto done;
                }
                break;
            case 8:
                outwhat(p);
                break;
            case 10:
                {
                    g = mem[p + 1].hh.lh;
                    rulewd = mem[g + 1].ival - curg;
                    if (gsign != 0) {
                        if (gsign == 1) {
                            if (mem[g].hh.b0 == gorder) {
                                curglue += mem[g + 2].ival;
                                gluetemp = mem[thisbox + 6].gr * curglue;
                                if (gluetemp > 1000000000) {
                                    gluetemp = 1000000000;
                                } else {
                                    if (gluetemp < -1000000000) {
                                        gluetemp = -1000000000;
                                    }
                                }
                                curg = cast(int)(round(gluetemp));
                            }
                        } else {
                            if (mem[g].hh.b1 == gorder) {
                                curglue -= mem[g + 3].ival;
                                gluetemp = mem[thisbox + 6].gr * curglue;
                                if (gluetemp > 1000000000) {
                                    gluetemp = 1000000000;
                                } else {
                                    if (gluetemp < -1000000000) {
                                        gluetemp = -1000000000;
                                    }
                                }
                                curg = cast(int)(round(gluetemp));
                            }
                        }
                    }
                    rulewd += curg;
                    if (mem[p].hh.b1 >= 100) {
                        leaderbox = mem[p + 1].hh.rh;
                        if (mem[leaderbox].hh.b0 == 2) {
                            ruleht = mem[leaderbox + 3].ival;
                            ruledp = mem[leaderbox + 2].ival;
                            goto done;
                        }
                        leaderwd = mem[leaderbox + 1].ival;
                        if (leaderwd > 0 && rulewd > 0) {
                            rulewd += 10;
                            edge = curh + rulewd;
                            lx = 0;
                            if (mem[p].hh.b1 == 100) {
                                saveh = curh;
                                curh = leftedge + leaderwd * ((curh - leftedge) / leaderwd);
                                if (curh < saveh) {
                                    curh += leaderwd;
                                }
                            } else {
                                lq = rulewd / leaderwd;
                                lr = rulewd % leaderwd;
                                if (mem[p].hh.b1 == 101) {
                                    curh += lr / 2;
                                } else {
                                    lx = lr / (lq + 1);
                                    curh += (lr - (lq - 1) * lx) / 2;
                                }
                            }
                            while (curh + leaderwd <= edge) {
                                curv = baseline + mem[leaderbox + 4].ival;
                                if (curv != dviv) {
                                    movement((curv - dviv), 157);
                                    dviv = curv;
                                }
                                savev = dviv;
                                if (curh != dvih) {
                                    movement((curh - dvih), 143);
                                    dvih = curh;
                                }
                                saveh = dvih;
                                tempptr = leaderbox;
                                outerdoingleaders = doingleaders;
                                doingleaders = true;
                                if (mem[leaderbox].hh.b0 == 1) {
                                    vlistout();
                                } else {
                                    hlistout();
                                }
                                doingleaders = outerdoingleaders;
                                dviv = savev;
                                dvih = saveh;
                                curv = baseline;
                                curh = saveh + leaderwd + lx;
                            }
                            curh = edge - 10;
                            goto done3;
                        }
                    }
                    goto done2;
                }
                break;
            case 11:
                curh += mem[p + 1].ival;
                break;
            case 9:
                curh += mem[p + 1].ival;
                break;
            case 6:
                {
                    mem[29988] = mem[p + 1];
                    mem[29988].hh.rh = cast(ushort)(mem[p].hh.rh);
                    p = 29988;
                    goto retry;
                }
                break;
            default:
                {}
            }
            goto done3;
            done:
            if (ruleht == -1073741824) {
                ruleht = mem[thisbox + 3].ival;
            }
            if (ruledp == -1073741824) {
                ruledp = mem[thisbox + 2].ival;
            }
            ruleht += ruledp;
            if (ruleht > 0 && rulewd > 0) {
                if (curh != dvih) {
                    movement((curh - dvih), 143);
                    dvih = curh;
                }
                curv = baseline + ruledp;
                if (curv != dviv) {
                    movement((curv - dviv), 157);
                    dviv = curv;
                }
                {
                    dvibuf[dviptr] = 132;
                    dviptr++;
                    if (dviptr == dvilimit) {
                        dviswap();
                    }
                }
                dvifour(ruleht);
                dvifour(rulewd);
                curv = baseline;
                dvih += rulewd;
            }
            done2:
            curh += rulewd;
            done3:
            p = mem[p].hh.rh;
        }
    }
    prunemovements(saveloc);
    if (curs > 0) {
        dvipop(saveloc);
    }
    curs--;
}
/// §618 — vlistout  (TeX.p:2462)
void vlistout()
{
    int leftedge;
    int topedge;
    int saveh;
    int savev;
    int thisbox;
    int gorder;
    int gsign;
    int p;
    int saveloc;
    int leaderbox;
    int leaderht;
    int lx;
    bool outerdoingleaders;
    int edge;
    double gluetemp;
    double curglue;
    int curg;
    curg = 0;
    curglue = 0;
    thisbox = tempptr;
    gorder = mem[thisbox + 5].hh.b1;
    gsign = mem[thisbox + 5].hh.b0;
    p = mem[thisbox + 5].hh.rh;
    curs++;
    if (curs > 0) {
        dvibuf[dviptr] = 141;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    if (curs > maxpush) {
        maxpush = curs;
    }
    saveloc = dvioffset + dviptr;
    leftedge = curh;
    curv -= mem[thisbox + 3].ival;
    topedge = curv;
    while (p != 0) {
        if (p >= himemmin) {
            confusion(828);
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                if (mem[p + 5].hh.rh == 0) {
                    curv = curv + mem[p + 3].ival + mem[p + 2].ival;
                } else {
                    curv += mem[p + 3].ival;
                    if (curv != dviv) {
                        movement((curv - dviv), 157);
                        dviv = curv;
                    }
                    saveh = dvih;
                    savev = dviv;
                    curh = leftedge + mem[p + 4].ival;
                    tempptr = p;
                    if (mem[p].hh.b0 == 1) {
                        vlistout();
                    } else {
                        hlistout();
                    }
                    dvih = saveh;
                    dviv = savev;
                    curv = savev + mem[p + 2].ival;
                    curh = leftedge;
                }
                break;
            case 1:
                if (mem[p + 5].hh.rh == 0) {
                    curv = curv + mem[p + 3].ival + mem[p + 2].ival;
                } else {
                    curv += mem[p + 3].ival;
                    if (curv != dviv) {
                        movement((curv - dviv), 157);
                        dviv = curv;
                    }
                    saveh = dvih;
                    savev = dviv;
                    curh = leftedge + mem[p + 4].ival;
                    tempptr = p;
                    if (mem[p].hh.b0 == 1) {
                        vlistout();
                    } else {
                        hlistout();
                    }
                    dvih = saveh;
                    dviv = savev;
                    curv = savev + mem[p + 2].ival;
                    curh = leftedge;
                }
                break;
            case 2:
                {
                    ruleht = mem[p + 3].ival;
                    ruledp = mem[p + 2].ival;
                    rulewd = mem[p + 1].ival;
                    goto done;
                }
                break;
            case 8:
                outwhat(p);
                break;
            case 10:
                {
                    g = mem[p + 1].hh.lh;
                    ruleht = mem[g + 1].ival - curg;
                    if (gsign != 0) {
                        if (gsign == 1) {
                            if (mem[g].hh.b0 == gorder) {
                                curglue += mem[g + 2].ival;
                                gluetemp = mem[thisbox + 6].gr * curglue;
                                if (gluetemp > 1000000000) {
                                    gluetemp = 1000000000;
                                } else {
                                    if (gluetemp < -1000000000) {
                                        gluetemp = -1000000000;
                                    }
                                }
                                curg = cast(int)(round(gluetemp));
                            }
                        } else {
                            if (mem[g].hh.b1 == gorder) {
                                curglue -= mem[g + 3].ival;
                                gluetemp = mem[thisbox + 6].gr * curglue;
                                if (gluetemp > 1000000000) {
                                    gluetemp = 1000000000;
                                } else {
                                    if (gluetemp < -1000000000) {
                                        gluetemp = -1000000000;
                                    }
                                }
                                curg = cast(int)(round(gluetemp));
                            }
                        }
                    }
                    ruleht += curg;
                    if (mem[p].hh.b1 >= 100) {
                        leaderbox = mem[p + 1].hh.rh;
                        if (mem[leaderbox].hh.b0 == 2) {
                            rulewd = mem[leaderbox + 1].ival;
                            ruledp = 0;
                            goto done;
                        }
                        leaderht = mem[leaderbox + 3].ival + mem[leaderbox + 2].ival;
                        if (leaderht > 0 && ruleht > 0) {
                            ruleht += 10;
                            edge = curv + ruleht;
                            lx = 0;
                            if (mem[p].hh.b1 == 100) {
                                savev = curv;
                                curv = topedge + leaderht * ((curv - topedge) / leaderht);
                                if (curv < savev) {
                                    curv += leaderht;
                                }
                            } else {
                                lq = ruleht / leaderht;
                                lr = ruleht % leaderht;
                                if (mem[p].hh.b1 == 101) {
                                    curv += lr / 2;
                                } else {
                                    lx = lr / (lq + 1);
                                    curv += (lr - (lq - 1) * lx) / 2;
                                }
                            }
                            while (curv + leaderht <= edge) {
                                curh = leftedge + mem[leaderbox + 4].ival;
                                if (curh != dvih) {
                                    movement((curh - dvih), 143);
                                    dvih = curh;
                                }
                                saveh = dvih;
                                curv += mem[leaderbox + 3].ival;
                                if (curv != dviv) {
                                    movement((curv - dviv), 157);
                                    dviv = curv;
                                }
                                savev = dviv;
                                tempptr = leaderbox;
                                outerdoingleaders = doingleaders;
                                doingleaders = true;
                                if (mem[leaderbox].hh.b0 == 1) {
                                    vlistout();
                                } else {
                                    hlistout();
                                }
                                doingleaders = outerdoingleaders;
                                dviv = savev;
                                dvih = saveh;
                                curh = leftedge;
                                curv = savev - mem[leaderbox + 3].ival + leaderht + lx;
                            }
                            curv = edge - 10;
                            goto done3;
                        }
                    }
                    goto done2;
                }
                break;
            case 11:
                curv += mem[p + 1].ival;
                break;
            default:
                {}
            }
            goto done3;
            done:
            if (rulewd == -1073741824) {
                rulewd = mem[thisbox + 1].ival;
            }
            ruleht += ruledp;
            curv += ruleht;
            if (ruleht > 0 && rulewd > 0) {
                if (curh != dvih) {
                    movement((curh - dvih), 143);
                    dvih = curh;
                }
                if (curv != dviv) {
                    movement((curv - dviv), 157);
                    dviv = curv;
                }
                {
                    dvibuf[dviptr] = 137;
                    dviptr++;
                    if (dviptr == dvilimit) {
                        dviswap();
                    }
                }
                dvifour(ruleht);
                dvifour(rulewd);
            }
            goto done3;
            done2:
            curv += ruleht;
        }
        done3:
        p = mem[p].hh.rh;
    }
    prunemovements(saveloc);
    if (curs > 0) {
        dvipop(saveloc);
    }
    curs--;
}
/// §638 — shipout  (TeX.p:2643)
void shipout(int p)
{
    int pageloc;
    int j;
    int k;
    int s;
    int oldsetting;
    if (eqtb[tracingoutputCode].ival > 0) {
        printnl(338);
        println();
        print(829);
    }
    if (termoffset > maxprintline - 9) {
        println();
    } else {
        if (termoffset > 0 || fileoffset > 0) {
            printchar(32);
        }
    }
    printchar(91);
    j = 9;
    while (eqtb[countBase + j].ival == 0 && j > 0) {
        j--;
    }
    for (k = 0; k <= j; k++) {
        printint(eqtb[(countBase + k)].ival);
        if (k < j) {
            printchar(46);
        }
    }
    break_(termout);
    if (eqtb[tracingoutputCode].ival > 0) {
        printchar(93);
        begindiagnostic();
        showbox(p);
        enddiagnostic(true);
    }
    if (mem[p + 3].ival > 1073741823 || mem[p + 2].ival > 1073741823 || mem[p + 3].ival + mem[p + 2].ival + eqtb[voffsetCode].ival > 1073741823 || mem[p + 1].ival + eqtb[hoffsetCode].ival > 1073741823) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(833);
        }
        {
            helpptr = 2;
            helpline[1] = 834;
            helpline[0] = 835;
        }
        error();
        if (eqtb[tracingoutputCode].ival <= 0) {
            begindiagnostic();
            printnl(836);
            showbox(p);
            enddiagnostic(true);
        }
        goto done;
    }
    if (mem[p + 3].ival + mem[p + 2].ival + eqtb[voffsetCode].ival > maxv) {
        maxv = mem[p + 3].ival + mem[p + 2].ival + eqtb[voffsetCode].ival;
    }
    if (mem[p + 1].ival + eqtb[hoffsetCode].ival > maxh) {
        maxh = mem[p + 1].ival + eqtb[hoffsetCode].ival;
    }
    dvih = 0;
    dviv = 0;
    curh = eqtb[hoffsetCode].ival;
    dvif = 0;
    if (outputfilename == 0) {
        if (jobname == 0) {
            openlogfile();
        }
        packjobname(794);
        while (!bopenout(dvifile)) {
            promptfilename(795, 794);
        }
        outputfilename = bmakenamestring(dvifile);
    }
    if (totalpages == 0) {
        {
            dvibuf[dviptr] = 247;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        {
            dvibuf[dviptr] = 2;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        dvifour(25400000);
        dvifour(473628672);
        preparemag();
        dvifour(eqtb[magCode].ival);
        oldsetting = selector;
        selector = 21;
        print(827);
        printint(eqtb[yearCode].ival);
        printchar(46);
        printtwo(eqtb[monthCode].ival);
        printchar(46);
        printtwo(eqtb[dayCode].ival);
        printchar(58);
        printtwo((eqtb[timeCode].ival / 60));
        printtwo((eqtb[timeCode].ival % 60));
        selector = oldsetting;
        {
            dvibuf[dviptr] = poolptr - strstart[strptr];
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        for (s = strstart[strptr]; s <= poolptr - 1; s++) {
            dvibuf[dviptr] = strpool[s];
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        poolptr = strstart[strptr];
    }
    pageloc = dvioffset + dviptr;
    {
        dvibuf[dviptr] = 139;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    for (k = 0; k <= 9; k++) {
        dvifour(eqtb[(countBase + k)].ival);
    }
    dvifour(lastbop);
    lastbop = pageloc;
    curv = mem[p + 3].ival + eqtb[voffsetCode].ival;
    tempptr = p;
    if (mem[p].hh.b0 == 1) {
        vlistout();
    } else {
        hlistout();
    }
    {
        dvibuf[dviptr] = 140;
        dviptr++;
        if (dviptr == dvilimit) {
            dviswap();
        }
    }
    totalpages++;
    curs = -1;
    done:
    {}
    if (eqtb[tracingoutputCode].ival <= 0) {
        printchar(93);
    }
    deadcycles = 0;
    break_(termout);
    flushnodelist(p);
}
/// §645 — scanspec  (TeX.p:2693)
void scanspec(int c, bool threecodes)
{
    int s;
    int speccode;
    if (threecodes) {
        s = savestack[saveptr + 0].ival;
    }
    if (scankeyword(842)) {
        speccode = 0;
    } else {
        if (scankeyword(843)) {
            speccode = 1;
        } else {
            speccode = 1;
            curval = 0;
            goto done;
        }
    }
    scandimen(false, false, false);
    done:
    if (threecodes) {
        savestack[saveptr + 0].ival = s;
        saveptr++;
    }
    savestack[saveptr + 0].ival = speccode;
    savestack[saveptr + 1].ival = curval;
    saveptr += 2;
    newsavelevel(c);
    scanleftbrace();
}
/// §649 — hpack  (TeX.p:2702)
int hpack(int p, int w, int m)
{
    int r;
    int q;
    int h;
    int d;
    int x;
    int s;
    int g;
    int o;
    int f;
    fourquarters i;
    int hd;
    lastbadness = 0;
    r = getnode(7);
    mem[r].hh.b0 = cast(ubyte)(0);
    mem[r].hh.b1 = cast(ubyte)(0);
    mem[r + 4].ival = 0;
    q = r + 5;
    mem[q].hh.rh = cast(ushort)(p);
    h = 0;
    d = 0;
    x = 0;
    totalstretch[0] = 0;
    totalshrink[0] = 0;
    totalstretch[1] = 0;
    totalshrink[1] = 0;
    totalstretch[2] = 0;
    totalshrink[2] = 0;
    totalstretch[3] = 0;
    totalshrink[3] = 0;
    while (p != 0) {
        retry:
        while (p >= himemmin) {
            f = mem[p].hh.b0;
            i = fontinfo[charbase[f] + mem[p].hh.b1].qqqq;
            hd = i.b1 - 0;
            x += fontinfo[widthbase[f] + i.b0].ival;
            s = fontinfo[heightbase[f] + hd / 16].ival;
            if (s > h) {
                h = s;
            }
            s = fontinfo[depthbase[f] + hd % 16].ival;
            if (s > d) {
                d = s;
            }
            p = mem[p].hh.rh;
        }
        if (p != 0) {
            switch (mem[p].hh.b0) {
            case 0:
                {
                    x += mem[p + 1].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 3].ival - s > h) {
                        h = mem[p + 3].ival - s;
                    }
                    if (mem[p + 2].ival + s > d) {
                        d = mem[p + 2].ival + s;
                    }
                }
                break;
            case 1:
                {
                    x += mem[p + 1].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 3].ival - s > h) {
                        h = mem[p + 3].ival - s;
                    }
                    if (mem[p + 2].ival + s > d) {
                        d = mem[p + 2].ival + s;
                    }
                }
                break;
            case 2:
                {
                    x += mem[p + 1].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 3].ival - s > h) {
                        h = mem[p + 3].ival - s;
                    }
                    if (mem[p + 2].ival + s > d) {
                        d = mem[p + 2].ival + s;
                    }
                }
                break;
            case 13:
                {
                    x += mem[p + 1].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 3].ival - s > h) {
                        h = mem[p + 3].ival - s;
                    }
                    if (mem[p + 2].ival + s > d) {
                        d = mem[p + 2].ival + s;
                    }
                }
                break;
            case 3:
                if (adjusttail != 0) {
                    while (mem[q].hh.rh != p) {
                        q = mem[q].hh.rh;
                    }
                    if (mem[p].hh.b0 == 5) {
                        mem[adjusttail].hh.rh = cast(ushort)(mem[p + 1].ival);
                        while (mem[adjusttail].hh.rh != 0) {
                            adjusttail = mem[adjusttail].hh.rh;
                        }
                        p = mem[p].hh.rh;
                        freenode(mem[q].hh.rh, 2);
                    } else {
                        mem[adjusttail].hh.rh = cast(ushort)(p);
                        adjusttail = p;
                        p = mem[p].hh.rh;
                    }
                    mem[q].hh.rh = cast(ushort)(p);
                    p = q;
                }
                break;
            case 4:
                if (adjusttail != 0) {
                    while (mem[q].hh.rh != p) {
                        q = mem[q].hh.rh;
                    }
                    if (mem[p].hh.b0 == 5) {
                        mem[adjusttail].hh.rh = cast(ushort)(mem[p + 1].ival);
                        while (mem[adjusttail].hh.rh != 0) {
                            adjusttail = mem[adjusttail].hh.rh;
                        }
                        p = mem[p].hh.rh;
                        freenode(mem[q].hh.rh, 2);
                    } else {
                        mem[adjusttail].hh.rh = cast(ushort)(p);
                        adjusttail = p;
                        p = mem[p].hh.rh;
                    }
                    mem[q].hh.rh = cast(ushort)(p);
                    p = q;
                }
                break;
            case 5:
                if (adjusttail != 0) {
                    while (mem[q].hh.rh != p) {
                        q = mem[q].hh.rh;
                    }
                    if (mem[p].hh.b0 == 5) {
                        mem[adjusttail].hh.rh = cast(ushort)(mem[p + 1].ival);
                        while (mem[adjusttail].hh.rh != 0) {
                            adjusttail = mem[adjusttail].hh.rh;
                        }
                        p = mem[p].hh.rh;
                        freenode(mem[q].hh.rh, 2);
                    } else {
                        mem[adjusttail].hh.rh = cast(ushort)(p);
                        adjusttail = p;
                        p = mem[p].hh.rh;
                    }
                    mem[q].hh.rh = cast(ushort)(p);
                    p = q;
                }
                break;
            case 8:
                {}
                break;
            case 10:
                {
                    g = mem[p + 1].hh.lh;
                    x += mem[g + 1].ival;
                    o = mem[g].hh.b0;
                    totalstretch[o] += mem[g + 2].ival;
                    o = mem[g].hh.b1;
                    totalshrink[o] += mem[g + 3].ival;
                    if (mem[p].hh.b1 >= 100) {
                        g = mem[p + 1].hh.rh;
                        if (mem[g + 3].ival > h) {
                            h = mem[g + 3].ival;
                        }
                        if (mem[g + 2].ival > d) {
                            d = mem[g + 2].ival;
                        }
                    }
                }
                break;
            case 11:
                x += mem[p + 1].ival;
                break;
            case 9:
                x += mem[p + 1].ival;
                break;
            case 6:
                {
                    mem[29988] = mem[p + 1];
                    mem[29988].hh.rh = cast(ushort)(mem[p].hh.rh);
                    p = 29988;
                    goto retry;
                }
                break;
            default:
                {}
            }
            p = mem[p].hh.rh;
        }
    }
    if (adjusttail != 0) {
        mem[adjusttail].hh.rh = cast(ushort)(0);
    }
    mem[r + 3].ival = h;
    mem[r + 2].ival = d;
    if (m == 1) {
        w = x + w;
    }
    mem[r + 1].ival = w;
    x = w - x;
    if (x == 0) {
        mem[r + 5].hh.b0 = cast(ubyte)(0);
        mem[r + 5].hh.b1 = cast(ubyte)(0);
        mem[r + 6].gr = 0;
        goto done2;
    } else {
        if (x > 0) {
            if (totalstretch[3] != 0) {
                o = 3;
            } else {
                if (totalstretch[2] != 0) {
                    o = 2;
                } else {
                    if (totalstretch[1] != 0) {
                        o = 1;
                    } else {
                        o = 0;
                    }
                }
            }
            mem[r + 5].hh.b1 = cast(ubyte)(o);
            mem[r + 5].hh.b0 = cast(ubyte)(1);
            if (totalstretch[o] != 0) {
                mem[r + 6].gr = cast(double)(x) / cast(double)(totalstretch[o]);
            } else {
                mem[r + 5].hh.b0 = cast(ubyte)(0);
                mem[r + 6].gr = 0;
            }
            if (o == 0) {
                if (mem[r + 5].hh.rh != 0) {
                    lastbadness = badness(x, totalstretch[0]);
                    if (lastbadness > eqtb[hbadnessCode].ival) {
                        println();
                        if (lastbadness > 100) {
                            printnl(844);
                        } else {
                            printnl(845);
                        }
                        print(846);
                        printint(lastbadness);
                        goto done;
                    }
                }
            }
            goto done2;
        } else {
            if (totalshrink[3] != 0) {
                o = 3;
            } else {
                if (totalshrink[2] != 0) {
                    o = 2;
                } else {
                    if (totalshrink[1] != 0) {
                        o = 1;
                    } else {
                        o = 0;
                    }
                }
            }
            mem[r + 5].hh.b1 = cast(ubyte)(o);
            mem[r + 5].hh.b0 = cast(ubyte)(2);
            if (totalshrink[o] != 0) {
                mem[r + 6].gr = cast(double)(-x) / cast(double)(totalshrink[o]);
            } else {
                mem[r + 5].hh.b0 = cast(ubyte)(0);
                mem[r + 6].gr = 0;
            }
            if (totalshrink[o] < -x && o == 0 && mem[r + 5].hh.rh != 0) {
                lastbadness = 1000000;
                mem[r + 6].gr = 1;
                if (-x - totalshrink[0] > eqtb[hfuzzCode].ival || eqtb[hbadnessCode].ival < 100) {
                    if (eqtb[overfullruleCode].ival > 0 && -x - totalshrink[0] > eqtb[hfuzzCode].ival) {
                        while (mem[q].hh.rh != 0) {
                            q = mem[q].hh.rh;
                        }
                        mem[q].hh.rh = cast(ushort)(newrule);
                        mem[mem[q].hh.rh + 1].ival = eqtb[overfullruleCode].ival;
                    }
                    println();
                    printnl(852);
                    printscaled(((-x) - totalshrink[0]));
                    print(853);
                    goto done;
                }
            } else {
                if (o == 0) {
                    if (mem[r + 5].hh.rh != 0) {
                        lastbadness = badness(-x, totalshrink[0]);
                        if (lastbadness > eqtb[hbadnessCode].ival) {
                            println();
                            printnl(854);
                            printint(lastbadness);
                            goto done;
                        }
                    }
                }
            }
            goto done2;
        }
    }
    done:
    if (outputactive) {
        print(847);
    } else {
        if (packbeginline != 0) {
            if (packbeginline > 0) {
                print(848);
            } else {
                print(849);
            }
            printint(abs(packbeginline));
            print(850);
        } else {
            print(851);
        }
        printint(line);
    }
    println();
    fontinshortdisplay = 0;
    shortdisplay(mem[(r + 5)].hh.rh);
    println();
    begindiagnostic();
    showbox(r);
    enddiagnostic(true);
    done2:
    return r;
}
/// §668 — vpackage  (TeX.p:2771)
int vpackage(int p, int h, int m, int l)
{
    int r;
    int w;
    int d;
    int x;
    int s;
    int g;
    int o;
    lastbadness = 0;
    r = getnode(7);
    mem[r].hh.b0 = cast(ubyte)(1);
    mem[r].hh.b1 = cast(ubyte)(0);
    mem[r + 4].ival = 0;
    mem[r + 5].hh.rh = cast(ushort)(p);
    w = 0;
    d = 0;
    x = 0;
    totalstretch[0] = 0;
    totalshrink[0] = 0;
    totalstretch[1] = 0;
    totalshrink[1] = 0;
    totalstretch[2] = 0;
    totalshrink[2] = 0;
    totalstretch[3] = 0;
    totalshrink[3] = 0;
    while (p != 0) {
        if (p >= himemmin) {
            confusion(855);
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                {
                    x = x + d + mem[p + 3].ival;
                    d = mem[p + 2].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 1].ival + s > w) {
                        w = mem[p + 1].ival + s;
                    }
                }
                break;
            case 1:
                {
                    x = x + d + mem[p + 3].ival;
                    d = mem[p + 2].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 1].ival + s > w) {
                        w = mem[p + 1].ival + s;
                    }
                }
                break;
            case 2:
                {
                    x = x + d + mem[p + 3].ival;
                    d = mem[p + 2].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 1].ival + s > w) {
                        w = mem[p + 1].ival + s;
                    }
                }
                break;
            case 13:
                {
                    x = x + d + mem[p + 3].ival;
                    d = mem[p + 2].ival;
                    if (mem[p].hh.b0 >= 2) {
                        s = 0;
                    } else {
                        s = mem[p + 4].ival;
                    }
                    if (mem[p + 1].ival + s > w) {
                        w = mem[p + 1].ival + s;
                    }
                }
                break;
            case 8:
                {}
                break;
            case 10:
                {
                    x += d;
                    d = 0;
                    g = mem[p + 1].hh.lh;
                    x += mem[g + 1].ival;
                    o = mem[g].hh.b0;
                    totalstretch[o] += mem[g + 2].ival;
                    o = mem[g].hh.b1;
                    totalshrink[o] += mem[g + 3].ival;
                    if (mem[p].hh.b1 >= 100) {
                        g = mem[p + 1].hh.rh;
                        if (mem[g + 1].ival > w) {
                            w = mem[g + 1].ival;
                        }
                    }
                }
                break;
            case 11:
                {
                    x = x + d + mem[p + 1].ival;
                    d = 0;
                }
                break;
            default:
                {}
            }
        }
        p = mem[p].hh.rh;
    }
    mem[r + 1].ival = w;
    if (d > l) {
        x = x + d - l;
        mem[r + 2].ival = l;
    } else {
        mem[r + 2].ival = d;
    }
    if (m == 1) {
        h = x + h;
    }
    mem[r + 3].ival = h;
    x = h - x;
    if (x == 0) {
        mem[r + 5].hh.b0 = cast(ubyte)(0);
        mem[r + 5].hh.b1 = cast(ubyte)(0);
        mem[r + 6].gr = 0;
        goto done2;
    } else {
        if (x > 0) {
            if (totalstretch[3] != 0) {
                o = 3;
            } else {
                if (totalstretch[2] != 0) {
                    o = 2;
                } else {
                    if (totalstretch[1] != 0) {
                        o = 1;
                    } else {
                        o = 0;
                    }
                }
            }
            mem[r + 5].hh.b1 = cast(ubyte)(o);
            mem[r + 5].hh.b0 = cast(ubyte)(1);
            if (totalstretch[o] != 0) {
                mem[r + 6].gr = cast(double)(x) / cast(double)(totalstretch[o]);
            } else {
                mem[r + 5].hh.b0 = cast(ubyte)(0);
                mem[r + 6].gr = 0;
            }
            if (o == 0) {
                if (mem[r + 5].hh.rh != 0) {
                    lastbadness = badness(x, totalstretch[0]);
                    if (lastbadness > eqtb[vbadnessCode].ival) {
                        println();
                        if (lastbadness > 100) {
                            printnl(844);
                        } else {
                            printnl(845);
                        }
                        print(856);
                        printint(lastbadness);
                        goto done;
                    }
                }
            }
            goto done2;
        } else {
            if (totalshrink[3] != 0) {
                o = 3;
            } else {
                if (totalshrink[2] != 0) {
                    o = 2;
                } else {
                    if (totalshrink[1] != 0) {
                        o = 1;
                    } else {
                        o = 0;
                    }
                }
            }
            mem[r + 5].hh.b1 = cast(ubyte)(o);
            mem[r + 5].hh.b0 = cast(ubyte)(2);
            if (totalshrink[o] != 0) {
                mem[r + 6].gr = cast(double)(-x) / cast(double)(totalshrink[o]);
            } else {
                mem[r + 5].hh.b0 = cast(ubyte)(0);
                mem[r + 6].gr = 0;
            }
            if (totalshrink[o] < -x && o == 0 && mem[r + 5].hh.rh != 0) {
                lastbadness = 1000000;
                mem[r + 6].gr = 1;
                if (-x - totalshrink[0] > eqtb[vfuzzCode].ival || eqtb[vbadnessCode].ival < 100) {
                    println();
                    printnl(857);
                    printscaled(((-x) - totalshrink[0]));
                    print(858);
                    goto done;
                }
            } else {
                if (o == 0) {
                    if (mem[r + 5].hh.rh != 0) {
                        lastbadness = badness(-x, totalshrink[0]);
                        if (lastbadness > eqtb[vbadnessCode].ival) {
                            println();
                            printnl(859);
                            printint(lastbadness);
                            goto done;
                        }
                    }
                }
            }
            goto done2;
        }
    }
    done:
    if (outputactive) {
        print(847);
    } else {
        if (packbeginline != 0) {
            print(849);
            printint(abs(packbeginline));
            print(850);
        } else {
            print(851);
        }
        printint(line);
        println();
    }
    begindiagnostic();
    showbox(r);
    enddiagnostic(true);
    done2:
    return r;
}
/// §679 — appendtovlist  (TeX.p:2819)
void appendtovlist(int b)
{
    int d;
    int p;
    if (curlist.auxfield.ival > -65536000) {
        d = mem[eqtb[baselineskipCode].hh.rh + 1].ival - curlist.auxfield.ival - mem[b + 3].ival;
        if (d < eqtb[lineskiplimitCode].ival) {
            p = newparamglue(0);
        } else {
            p = newskipparam(1);
            mem[tempptr + 1].ival = d;
        }
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        curlist.tailfield = p;
    }
    mem[curlist.tailfield].hh.rh = cast(ushort)(b);
    curlist.tailfield = b;
    curlist.auxfield.ival = mem[b + 2].ival;
}
/// §686 — newnoad  (TeX.p:2826)
int newnoad()
{
    int p;
    p = getnode(4);
    mem[p].hh.b0 = cast(ubyte)(16);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].hh = emptyfield;
    mem[p + 3].hh = emptyfield;
    mem[p + 2].hh = emptyfield;
    return p;
}
/// §688 — newstyle  (TeX.p:2829)
int newstyle(int s)
{
    int p;
    p = getnode(3);
    mem[p].hh.b0 = cast(ubyte)(14);
    mem[p].hh.b1 = cast(ubyte)(s);
    mem[p + 1].ival = 0;
    mem[p + 2].ival = 0;
    return p;
}
/// §689 — newchoice  (TeX.p:2832)
int newchoice()
{
    int p;
    p = getnode(3);
    mem[p].hh.b0 = cast(ubyte)(15);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].hh.lh = cast(ushort)(0);
    mem[p + 1].hh.rh = cast(ushort)(0);
    mem[p + 2].hh.lh = cast(ushort)(0);
    mem[p + 2].hh.rh = cast(ushort)(0);
    return p;
}
/// §692 — showinfo  (TeX.p:778)
void showinfo()
{
    shownodelist(mem[tempptr].hh.lh);
}
/// §704 — fractionrule  (TeX.p:2836)
int fractionrule(int t)
{
    int p;
    p = newrule;
    mem[p + 3].ival = t;
    mem[p + 2].ival = 0;
    return p;
}
/// §705 — overbar  (TeX.p:2838)
int overbar(int b, int k, int t)
{
    int p;
    int q;
    p = newkern(k);
    mem[p].hh.rh = cast(ushort)(b);
    q = fractionrule(t);
    mem[q].hh.rh = cast(ushort)(p);
    p = newkern(t);
    mem[p].hh.rh = cast(ushort)(q);
    return vpackage(p, 0, 1, 1073741823);
}
/// §709 — charbox  (TeX.p:2842)
int charbox(int f, int c)
{
    fourquarters q;
    int hd;
    int b;
    int p;
    q = fontinfo[charbase[f] + c].qqqq;
    hd = q.b1 - 0;
    b = newnullbox;
    mem[b + 1].ival = fontinfo[widthbase[f] + q.b0].ival + fontinfo[italicbase[f] + (q.b2 - 0) / 4].ival;
    mem[b + 3].ival = fontinfo[heightbase[f] + hd / 16].ival;
    mem[b + 2].ival = fontinfo[depthbase[f] + hd % 16].ival;
    p = getavail;
    mem[p].hh.b1 = cast(ubyte)(c);
    mem[p].hh.b0 = cast(ubyte)(f);
    mem[b + 5].hh.rh = cast(ushort)(p);
    return b;
}
/// §711 — stackintobox  (TeX.p:2849)
void stackintobox(int b, int f, int c)
{
    int p;
    p = charbox(f, c);
    mem[p].hh.rh = cast(ushort)(mem[b + 5].hh.rh);
    mem[b + 5].hh.rh = cast(ushort)(p);
    mem[b + 3].ival = mem[p + 3].ival;
}
/// §712 — heightplusdepth  (TeX.p:2853)
int heightplusdepth(int f, int c)
{
    fourquarters q;
    int hd;
    q = fontinfo[charbase[f] + c].qqqq;
    hd = q.b1 - 0;
    return fontinfo[heightbase[f] + hd / 16].ival + fontinfo[depthbase[f] + hd % 16].ival;
}
/// §712 — vardelimiter  (TeX.p:2857)
int vardelimiter(int d, int s, int v)
{
    int b;
    int f;
    int g;
    int c;
    int x;
    int y;
    int m;
    int n;
    int u;
    int w;
    fourquarters q;
    int hd;
    fourquarters r;
    int z;
    bool largeattempt;
    f = 0;
    w = 0;
    largeattempt = false;
    z = mem[d].qqqq.b0;
    x = mem[d].qqqq.b1;
    while (true) {
        if (z != 0 || x != 0) {
            z = z + s + 16;
            do {
                z -= 16;
                g = eqtb[mathFontBase + z].hh.rh;
                if (g != 0) {
                    y = x;
                    if (y - 0 >= fontbc[g] && y - 0 <= fontec[g]) {
                        resume:
                        q = fontinfo[charbase[g] + y].qqqq;
                        if (q.b0 > 0) {
                            if ((q.b2 - 0) % 4 == 3) {
                                f = g;
                                c = y;
                                goto loopDone;
                            }
                            hd = q.b1 - 0;
                            u = fontinfo[heightbase[g] + hd / 16].ival + fontinfo[depthbase[g] + hd % 16].ival;
                            if (u > w) {
                                f = g;
                                c = y;
                                w = u;
                                if (u >= v) {
                                    goto loopDone;
                                }
                            }
                            if ((q.b2 - 0) % 4 == 2) {
                                y = q.b3;
                                goto resume;
                            }
                        }
                    }
                }
            } while (!(z < 16));
        }
        if (largeattempt) {
            goto loopDone;
        }
        largeattempt = true;
        z = mem[d].qqqq.b2;
        x = mem[d].qqqq.b3;
    }
    loopDone:
    if (f != 0) {
        if ((q.b2 - 0) % 4 == 3) {
            b = newnullbox;
            mem[b].hh.b0 = cast(ubyte)(1);
            r = fontinfo[extenbase[f] + q.b3].qqqq;
            c = r.b3;
            u = heightplusdepth(f, c);
            w = 0;
            q = fontinfo[charbase[f] + c].qqqq;
            mem[b + 1].ival = fontinfo[widthbase[f] + q.b0].ival + fontinfo[italicbase[f] + (q.b2 - 0) / 4].ival;
            c = r.b2;
            if (c != 0) {
                w += heightplusdepth(f, c);
            }
            c = r.b1;
            if (c != 0) {
                w += heightplusdepth(f, c);
            }
            c = r.b0;
            if (c != 0) {
                w += heightplusdepth(f, c);
            }
            n = 0;
            if (u > 0) {
                while (w < v) {
                    w += u;
                    n++;
                    if (r.b1 != 0) {
                        w += u;
                    }
                }
            }
            c = r.b2;
            if (c != 0) {
                stackintobox(b, f, c);
            }
            c = r.b3;
            for (m = 1; m <= n; m++) {
                stackintobox(b, f, c);
            }
            c = r.b1;
            if (c != 0) {
                stackintobox(b, f, c);
                c = r.b3;
                for (m = 1; m <= n; m++) {
                    stackintobox(b, f, c);
                }
            }
            c = r.b0;
            if (c != 0) {
                stackintobox(b, f, c);
            }
            mem[b + 2].ival = w - mem[b + 3].ival;
        } else {
            b = charbox(f, c);
        }
    } else {
        b = newnullbox;
        mem[b + 1].ival = eqtb[nulldelimiterspaceCode].ival;
    }
    mem[b + 4].ival = half(mem[b + 3].ival - mem[b + 2].ival) - fontinfo[22 + parambase[eqtb[mathSymbolFontLoc + s].hh.rh]].ival;
    return b;
}
/// §715 — rebox  (TeX.p:2890)
int rebox(int b, int w)
{
    int box;
    int p;
    int f;
    int v;
    if (mem[b + 1].ival != w && mem[b + 5].hh.rh != 0) {
        if (mem[b].hh.b0 == 1) {
            b = hpack(b, 0, 1);
        }
        p = mem[b + 5].hh.rh;
        if (p >= himemmin && mem[p].hh.rh == 0) {
            f = mem[p].hh.b0;
            v = fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[p].hh.b1].qqqq.b0].ival;
            if (v != mem[b + 1].ival) {
                mem[p].hh.rh = cast(ushort)(newkern(mem[b + 1].ival - v));
            }
        }
        freenode(b, 7);
        b = newglue(12);
        mem[b].hh.rh = cast(ushort)(p);
        while (mem[p].hh.rh != 0) {
            p = mem[p].hh.rh;
        }
        mem[p].hh.rh = cast(ushort)(newglue(12));
        box = hpack(b, w, 0);
    } else {
        mem[b + 1].ival = w;
        box = b;
    }
    return box;
}
/// §716 — mathglue  (TeX.p:2900)
int mathglue(int g, int m)
{
    int p;
    int n;
    int f;
    n = xovern(m, 65536);
    f = remainder;
    if (f < 0) {
        n--;
        f += 65536;
    }
    p = getnode(4);
    mem[p + 1].ival = multandadd(n, mem[g + 1].ival, xnoverd(mem[g + 1].ival, f, 65536), 1073741823);
    mem[p].hh.b0 = cast(ubyte)(mem[g].hh.b0);
    if (mem[p].hh.b0 == 0) {
        mem[p + 2].ival = multandadd(n, mem[g + 2].ival, xnoverd(mem[g + 2].ival, f, 65536), 1073741823);
    } else {
        mem[p + 2].ival = mem[g + 2].ival;
    }
    mem[p].hh.b1 = cast(ubyte)(mem[g].hh.b1);
    if (mem[p].hh.b1 == 0) {
        mem[p + 3].ival = multandadd(n, mem[g + 3].ival, xnoverd(mem[g + 3].ival, f, 65536), 1073741823);
    } else {
        mem[p + 3].ival = mem[g + 3].ival;
    }
    return p;
}
/// §717 — mathkern  (TeX.p:2910)
void mathkern(int p, int m)
{
    int n;
    int f;
    if (mem[p].hh.b1 == 99) {
        n = xovern(m, 65536);
        f = remainder;
        if (f < 0) {
            n--;
            f += 65536;
        }
        mem[p + 1].ival = multandadd(n, mem[p + 1].ival, xnoverd(mem[p + 1].ival, f, 65536), 1073741823);
        mem[p].hh.b1 = cast(ubyte)(1);
    }
}
/// §718 — flushmath  (TeX.p:2915)
void flushmath()
{
    flushnodelist(mem[curlist.headfield].hh.rh);
    flushnodelist(curlist.auxfield.ival);
    mem[curlist.headfield].hh.rh = cast(ushort)(0);
    curlist.tailfield = curlist.headfield;
    curlist.auxfield.ival = 0;
}
/// §720 — cleanbox  (TeX.p:2919)
int cleanbox(int p, int s)
{
    int q;
    int savestyle;
    int x;
    int r;
    switch (mem[p].hh.rh) {
    case 1:
        {
            curmlist = newnoad;
            mem[curmlist + 1] = mem[p];
        }
        break;
    case 2:
        {
            q = mem[p].hh.lh;
            goto done;
        }
        break;
    case 3:
        curmlist = mem[p].hh.lh;
        break;
    default:
        {
            q = newnullbox;
            goto done;
        }
    }
    savestyle = curstyle;
    curstyle = s;
    mlistpenalties = false;
    mlisttohlist();
    q = mem[tempHead].hh.rh;
    curstyle = savestyle;
    {
        if (curstyle < 4) {
            cursize = 0;
        } else {
            cursize = 16 * ((curstyle - 2) / 2);
        }
        curmu = xovern(fontinfo[6 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival, 18);
    }
    done:
    if (q >= himemmin || q == 0) {
        x = hpack(q, 0, 1);
    } else {
        if (mem[q].hh.rh == 0 && mem[q].hh.b0 <= 1 && mem[q + 4].ival == 0) {
            x = q;
        } else {
            x = hpack(q, 0, 1);
        }
    }
    q = mem[x + 5].hh.rh;
    if (q >= himemmin) {
        r = mem[q].hh.rh;
        if (r != 0) {
            if (mem[r].hh.rh == 0) {
                if (!(r >= himemmin)) {
                    if (mem[r].hh.b0 == 11) {
                        freenode(r, 2);
                        mem[q].hh.rh = cast(ushort)(0);
                    }
                }
            }
        }
    }
    return x;
}
/// §722 — fetch  (TeX.p:2936)
void fetch(int a)
{
    curc = mem[a].hh.b1;
    curf = eqtb[mathFontBase + mem[a].hh.b0 + cursize].hh.rh;
    if (curf == 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(338);
        }
        printsize(cursize);
        printchar(32);
        printint(mem[a].hh.b0);
        print(884);
        print((curc - 0));
        printchar(41);
        {
            helpptr = 4;
            helpline[3] = 885;
            helpline[2] = 886;
            helpline[1] = 887;
            helpline[0] = 888;
        }
        error();
        curi = nullcharacter;
        mem[a].hh.rh = cast(ushort)(0);
    } else {
        if (curc - 0 >= fontbc[curf] && curc - 0 <= fontec[curf]) {
            curi = fontinfo[charbase[curf] + curc].qqqq;
        } else {
            curi = nullcharacter;
        }
        if (!(curi.b0 > 0)) {
            charwarning(curf, (curc - 0));
            mem[a].hh.rh = cast(ushort)(0);
            curi = nullcharacter;
        }
    }
}
/// §734 — makeover  (TeX.p:2947)
void makeover(int q)
{
    mem[q + 1].hh.lh = cast(ushort)(overbar(cleanbox(q + 1, 2 * (curstyle / 2) + 1), 3 * fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival, fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival));
    mem[q + 1].hh.rh = cast(ushort)(2);
}
/// §735 — makeunder  (TeX.p:2951)
void makeunder(int q)
{
    int p;
    int x;
    int y;
    int delta;
    x = cleanbox(q + 1, curstyle);
    p = newkern(3 * fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival);
    mem[x].hh.rh = cast(ushort)(p);
    mem[p].hh.rh = cast(ushort)(fractionrule(fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival));
    y = vpackage(x, 0, 1, 1073741823);
    delta = mem[y + 3].ival + mem[y + 2].ival + fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
    mem[y + 3].ival = mem[x + 3].ival;
    mem[y + 2].ival = delta - mem[y + 3].ival;
    mem[q + 1].hh.lh = cast(ushort)(y);
    mem[q + 1].hh.rh = cast(ushort)(2);
}
/// §736 — makevcenter  (TeX.p:2960)
void makevcenter(int q)
{
    int v;
    int delta;
    v = mem[q + 1].hh.lh;
    if (mem[v].hh.b0 != 1) {
        confusion(539);
    }
    delta = mem[v + 3].ival + mem[v + 2].ival;
    mem[v + 3].ival = fontinfo[22 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival + half(delta);
    mem[v + 2].ival = delta - mem[v + 3].ival;
}
/// §737 — makeradical  (TeX.p:2965)
void makeradical(int q)
{
    int x;
    int y;
    int delta;
    int clr;
    x = cleanbox(q + 1, 2 * (curstyle / 2) + 1);
    if (curstyle < 2) {
        clr = fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival + abs(fontinfo[5 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival) / 4;
    } else {
        clr = fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
        clr += abs(clr) / 4;
    }
    y = vardelimiter(q + 4, cursize, mem[x + 3].ival + mem[x + 2].ival + clr + fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival);
    delta = (mem[(y + 2)].ival - ((mem[(x + 3)].ival + mem[(x + 2)].ival) + clr));
    if (delta > 0) {
        clr += half(delta);
    }
    mem[y + 4].ival = -(mem[x + 3].ival + clr);
    mem[y].hh.rh = cast(ushort)(overbar(x, clr, mem[y + 3].ival));
    mem[q + 1].hh.lh = cast(ushort)(hpack(y, 0, 1));
    mem[q + 1].hh.rh = cast(ushort)(2);
}
/// §738 — makemathaccent  (TeX.p:2976)
void makemathaccent(int q)
{
    int p;
    int x;
    int y;
    int a;
    int c;
    int f;
    fourquarters i;
    int s;
    int h;
    int delta;
    int w;
    fetch((q + 4));
    if (curi.b0 > 0) {
        i = curi;
        c = curc;
        f = curf;
        s = 0;
        if (mem[q + 1].hh.rh == 1) {
            fetch((q + 1));
            if ((curi.b2 - 0) % 4 == 1) {
                a = ligkernbase[curf] + curi.b3;
                curi = fontinfo[a].qqqq;
                if (curi.b0 > 128) {
                    a = ligkernbase[curf] + 256 * curi.b2 + curi.b3 + 32768 - 256 * 128;
                    curi = fontinfo[a].qqqq;
                }
                while (true) {
                    if (curi.b1 - 0 == skewchar[curf]) {
                        if (curi.b2 >= 128) {
                            if (curi.b0 <= 128) {
                                s = fontinfo[kernbase[curf] + 256 * curi.b2 + curi.b3].ival;
                            }
                        }
                        goto done;
                    }
                    if (curi.b0 >= 128) {
                        goto done;
                    }
                    a = a + curi.b0 + 1;
                    curi = fontinfo[a].qqqq;
                }
            }
        }
        done:
        {}
        x = cleanbox(q + 1, 2 * (curstyle / 2) + 1);
        w = mem[x + 1].ival;
        h = mem[x + 3].ival;
        while (true) {
            if ((i.b2 - 0) % 4 != 2) {
                goto loopDone;
            }
            y = i.b3;
            i = fontinfo[charbase[f] + y].qqqq;
            if (!(i.b0 > 0)) {
                goto loopDone;
            }
            if (fontinfo[widthbase[f] + i.b0].ival > w) {
                goto loopDone;
            }
            c = y;
        }
        loopDone:
        {}
        if (h < fontinfo[5 + parambase[f]].ival) {
            delta = h;
        } else {
            delta = fontinfo[5 + parambase[f]].ival;
        }
        if (mem[q + 2].hh.rh != 0 || mem[q + 3].hh.rh != 0) {
            if (mem[q + 1].hh.rh == 1) {
                flushnodelist(x);
                x = newnoad;
                mem[x + 1] = mem[q + 1];
                mem[x + 2] = mem[q + 2];
                mem[x + 3] = mem[q + 3];
                mem[q + 2].hh = emptyfield;
                mem[q + 3].hh = emptyfield;
                mem[q + 1].hh.rh = cast(ushort)(3);
                mem[q + 1].hh.lh = cast(ushort)(x);
                x = cleanbox(q + 1, curstyle);
                delta = delta + mem[x + 3].ival - h;
                h = mem[x + 3].ival;
            }
        }
        y = charbox(f, c);
        mem[y + 4].ival = s + half(w - mem[y + 1].ival);
        mem[y + 1].ival = 0;
        p = newkern(-delta);
        mem[p].hh.rh = cast(ushort)(x);
        mem[y].hh.rh = cast(ushort)(p);
        y = vpackage(y, 0, 1, 1073741823);
        mem[y + 1].ival = mem[x + 1].ival;
        if (mem[y + 3].ival < h) {
            p = newkern(h - mem[y + 3].ival);
            mem[p].hh.rh = cast(ushort)(mem[y + 5].hh.rh);
            mem[y + 5].hh.rh = cast(ushort)(p);
            mem[y + 3].ival = h;
        }
        mem[q + 1].hh.lh = cast(ushort)(y);
        mem[q + 1].hh.rh = cast(ushort)(2);
    }
}
/// §743 — makefraction  (TeX.p:3006)
void makefraction(int q)
{
    int p;
    int v;
    int x;
    int y;
    int z;
    int delta;
    int delta1;
    int delta2;
    int shiftup;
    int shiftdown;
    int clr;
    if (mem[q + 1].ival == 1073741824) {
        mem[q + 1].ival = fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
    }
    x = cleanbox(q + 2, curstyle + 2 - 2 * (curstyle / 6));
    z = cleanbox(q + 3, 2 * (curstyle / 2) + 3 - 2 * (curstyle / 6));
    if (mem[x + 1].ival < mem[z + 1].ival) {
        x = rebox(x, mem[z + 1].ival);
    } else {
        z = rebox(z, mem[x + 1].ival);
    }
    if (curstyle < 2) {
        shiftup = fontinfo[8 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
        shiftdown = fontinfo[11 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
    } else {
        shiftdown = fontinfo[12 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
        if (mem[q + 1].ival != 0) {
            shiftup = fontinfo[9 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
        } else {
            shiftup = fontinfo[10 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
        }
    }
    if (mem[q + 1].ival == 0) {
        if (curstyle < 2) {
            clr = 7 * fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
        } else {
            clr = 3 * fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
        }
        delta = half(clr - (shiftup - mem[x + 2].ival - (mem[z + 3].ival - shiftdown)));
        if (delta > 0) {
            shiftup += delta;
            shiftdown += delta;
        }
    } else {
        if (curstyle < 2) {
            clr = 3 * mem[q + 1].ival;
        } else {
            clr = mem[q + 1].ival;
        }
        delta = half(mem[q + 1].ival);
        delta1 = (clr - ((shiftup - mem[(x + 2)].ival) - (fontinfo[(22 + parambase[eqtb[(mathSymbolFontLoc + cursize)].hh.rh])].ival + delta)));
        delta2 = clr - (fontinfo[22 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival - delta - (mem[z + 3].ival - shiftdown));
        if (delta1 > 0) {
            shiftup += delta1;
        }
        if (delta2 > 0) {
            shiftdown += delta2;
        }
    }
    v = newnullbox;
    mem[v].hh.b0 = cast(ubyte)(1);
    mem[v + 3].ival = shiftup + mem[x + 3].ival;
    mem[v + 2].ival = mem[z + 2].ival + shiftdown;
    mem[v + 1].ival = mem[x + 1].ival;
    if (mem[q + 1].ival == 0) {
        p = newkern(shiftup - mem[x + 2].ival - (mem[z + 3].ival - shiftdown));
        mem[p].hh.rh = cast(ushort)(z);
    } else {
        y = fractionrule(mem[q + 1].ival);
        p = newkern(fontinfo[22 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival - delta - (mem[z + 3].ival - shiftdown));
        mem[y].hh.rh = cast(ushort)(p);
        mem[p].hh.rh = cast(ushort)(z);
        p = newkern(((shiftup - mem[(x + 2)].ival) - (fontinfo[(22 + parambase[eqtb[(mathSymbolFontLoc + cursize)].hh.rh])].ival + delta)));
        mem[p].hh.rh = cast(ushort)(y);
    }
    mem[x].hh.rh = cast(ushort)(p);
    mem[v + 5].hh.rh = cast(ushort)(x);
    if (curstyle < 2) {
        delta = fontinfo[20 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
    } else {
        delta = fontinfo[21 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
    }
    x = vardelimiter(q + 4, cursize, delta);
    mem[x].hh.rh = cast(ushort)(v);
    z = vardelimiter(q + 5, cursize, delta);
    mem[v].hh.rh = cast(ushort)(z);
    mem[q + 1].ival = hpack(x, 0, 1);
}
/// §749 — makeop  (TeX.p:3050)
int makeop(int q)
{
    int delta;
    int p;
    int v;
    int x;
    int y;
    int z;
    int c;
    fourquarters i;
    int shiftup;
    int shiftdown;
    if (mem[q].hh.b1 == 0 && curstyle < 2) {
        mem[q].hh.b1 = cast(ubyte)(1);
    }
    if (mem[q + 1].hh.rh == 1) {
        fetch((q + 1));
        if (curstyle < 2 && (curi.b2 - 0) % 4 == 2) {
            c = curi.b3;
            i = fontinfo[charbase[curf] + c].qqqq;
            if (i.b0 > 0) {
                curc = c;
                curi = i;
                mem[q + 1].hh.b1 = cast(ubyte)(c);
            }
        }
        delta = fontinfo[italicbase[curf] + (curi.b2 - 0) / 4].ival;
        x = cleanbox(q + 1, curstyle);
        if (mem[q + 3].hh.rh != 0 && mem[q].hh.b1 != 1) {
            mem[x + 1].ival -= delta;
        }
        mem[x + 4].ival = half(mem[x + 3].ival - mem[x + 2].ival) - fontinfo[22 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
        mem[q + 1].hh.rh = cast(ushort)(2);
        mem[q + 1].hh.lh = cast(ushort)(x);
    } else {
        delta = 0;
    }
    if (mem[q].hh.b1 == 1) {
        x = cleanbox(q + 2, 2 * (curstyle / 4) + 4 + curstyle % 2);
        y = cleanbox(q + 1, curstyle);
        z = cleanbox(q + 3, 2 * (curstyle / 4) + 5);
        v = newnullbox;
        mem[v].hh.b0 = cast(ubyte)(1);
        mem[v + 1].ival = mem[y + 1].ival;
        if (mem[x + 1].ival > mem[v + 1].ival) {
            mem[v + 1].ival = mem[x + 1].ival;
        }
        if (mem[z + 1].ival > mem[v + 1].ival) {
            mem[v + 1].ival = mem[z + 1].ival;
        }
        x = rebox(x, mem[v + 1].ival);
        y = rebox(y, mem[v + 1].ival);
        z = rebox(z, mem[v + 1].ival);
        mem[x + 4].ival = half(delta);
        mem[z + 4].ival = -mem[x + 4].ival;
        mem[v + 3].ival = mem[y + 3].ival;
        mem[v + 2].ival = mem[y + 2].ival;
        if (mem[q + 2].hh.rh == 0) {
            freenode(x, 7);
            mem[v + 5].hh.rh = cast(ushort)(y);
        } else {
            shiftup = fontinfo[11 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival - mem[x + 2].ival;
            if (shiftup < fontinfo[9 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival) {
                shiftup = fontinfo[9 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
            }
            p = newkern(shiftup);
            mem[p].hh.rh = cast(ushort)(y);
            mem[x].hh.rh = cast(ushort)(p);
            p = newkern(fontinfo[13 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival);
            mem[p].hh.rh = cast(ushort)(x);
            mem[v + 5].hh.rh = cast(ushort)(p);
            mem[v + 3].ival = mem[v + 3].ival + fontinfo[13 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival + mem[x + 3].ival + mem[x + 2].ival + shiftup;
        }
        if (mem[q + 3].hh.rh == 0) {
            freenode(z, 7);
        } else {
            shiftdown = fontinfo[12 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival - mem[z + 3].ival;
            if (shiftdown < fontinfo[10 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival) {
                shiftdown = fontinfo[10 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival;
            }
            p = newkern(shiftdown);
            mem[y].hh.rh = cast(ushort)(p);
            mem[p].hh.rh = cast(ushort)(z);
            p = newkern(fontinfo[13 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival);
            mem[z].hh.rh = cast(ushort)(p);
            mem[v + 2].ival = mem[v + 2].ival + fontinfo[13 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival + mem[z + 3].ival + mem[z + 2].ival + shiftdown;
        }
        mem[q + 1].ival = v;
    }
    return delta;
}
/// §752 — makeord  (TeX.p:3094)
void makeord(int q)
{
    int a;
    int p;
    int r;
    retry:
    if (mem[q + 3].hh.rh == 0) {
        if (mem[q + 2].hh.rh == 0) {
            if (mem[q + 1].hh.rh == 1) {
                p = mem[q].hh.rh;
                if (p != 0) {
                    if (mem[p].hh.b0 >= 16 && mem[p].hh.b0 <= 22) {
                        if (mem[p + 1].hh.rh == 1) {
                            if (mem[p + 1].hh.b0 == mem[q + 1].hh.b0) {
                                mem[q + 1].hh.rh = cast(ushort)(4);
                                fetch((q + 1));
                                if ((curi.b2 - 0) % 4 == 1) {
                                    a = ligkernbase[curf] + curi.b3;
                                    curc = mem[p + 1].hh.b1;
                                    curi = fontinfo[a].qqqq;
                                    if (curi.b0 > 128) {
                                        a = ligkernbase[curf] + 256 * curi.b2 + curi.b3 + 32768 - 256 * 128;
                                        curi = fontinfo[a].qqqq;
                                    }
                                    while (true) {
                                        if (curi.b1 == curc) {
                                            if (curi.b0 <= 128) {
                                                if (curi.b2 >= 128) {
                                                    p = newkern(fontinfo[kernbase[curf] + 256 * curi.b2 + curi.b3].ival);
                                                    mem[p].hh.rh = cast(ushort)(mem[q].hh.rh);
                                                    mem[q].hh.rh = cast(ushort)(p);
                                                    return;
                                                } else {
                                                    {
                                                        if (interrupt != 0) {
                                                            pauseforinstructions();
                                                        }
                                                    }
                                                    switch (curi.b2) {
                                                    case 1:
                                                        mem[q + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                        break;
                                                    case 5:
                                                        mem[q + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                        break;
                                                    case 2:
                                                        mem[p + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                        break;
                                                    case 6:
                                                        mem[p + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                        break;
                                                    case 3:
                                                        {
                                                            r = newnoad;
                                                            mem[r + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                            mem[r + 1].hh.b0 = cast(ubyte)(mem[q + 1].hh.b0);
                                                            mem[q].hh.rh = cast(ushort)(r);
                                                            mem[r].hh.rh = cast(ushort)(p);
                                                            if (curi.b2 < 11) {
                                                                mem[r + 1].hh.rh = cast(ushort)(1);
                                                            } else {
                                                                mem[r + 1].hh.rh = cast(ushort)(4);
                                                            }
                                                        }
                                                        break;
                                                    case 7:
                                                        {
                                                            r = newnoad;
                                                            mem[r + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                            mem[r + 1].hh.b0 = cast(ubyte)(mem[q + 1].hh.b0);
                                                            mem[q].hh.rh = cast(ushort)(r);
                                                            mem[r].hh.rh = cast(ushort)(p);
                                                            if (curi.b2 < 11) {
                                                                mem[r + 1].hh.rh = cast(ushort)(1);
                                                            } else {
                                                                mem[r + 1].hh.rh = cast(ushort)(4);
                                                            }
                                                        }
                                                        break;
                                                    case 11:
                                                        {
                                                            r = newnoad;
                                                            mem[r + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                            mem[r + 1].hh.b0 = cast(ubyte)(mem[q + 1].hh.b0);
                                                            mem[q].hh.rh = cast(ushort)(r);
                                                            mem[r].hh.rh = cast(ushort)(p);
                                                            if (curi.b2 < 11) {
                                                                mem[r + 1].hh.rh = cast(ushort)(1);
                                                            } else {
                                                                mem[r + 1].hh.rh = cast(ushort)(4);
                                                            }
                                                        }
                                                        break;
                                                    default:
                                                        {
                                                            mem[q].hh.rh = cast(ushort)(mem[p].hh.rh);
                                                            mem[q + 1].hh.b1 = cast(ubyte)(curi.b3);
                                                            mem[q + 3] = mem[p + 3];
                                                            mem[q + 2] = mem[p + 2];
                                                            freenode(p, 4);
                                                        }
                                                    }
                                                    if (curi.b2 > 3) {
                                                        return;
                                                    }
                                                    mem[q + 1].hh.rh = cast(ushort)(1);
                                                    goto retry;
                                                }
                                            }
                                        }
                                        if (curi.b0 >= 128) {
                                            return;
                                        }
                                        a = a + curi.b0 + 1;
                                        curi = fontinfo[a].qqqq;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
/// §756 — makescripts  (TeX.p:3117)
void makescripts(int q, int delta)
{
    int p;
    int x;
    int y;
    int z;
    int shiftup;
    int shiftdown;
    int clr;
    int t;
    p = mem[q + 1].ival;
    if (p >= himemmin) {
        shiftup = 0;
        shiftdown = 0;
    } else {
        z = hpack(p, 0, 1);
        if (curstyle < 4) {
            t = 16;
        } else {
            t = 32;
        }
        shiftup = mem[z + 3].ival - fontinfo[18 + parambase[eqtb[mathSymbolFontLoc + t].hh.rh]].ival;
        shiftdown = mem[z + 2].ival + fontinfo[19 + parambase[eqtb[mathSymbolFontLoc + t].hh.rh]].ival;
        freenode(z, 7);
    }
    if (mem[q + 2].hh.rh == 0) {
        x = cleanbox(q + 3, 2 * (curstyle / 4) + 5);
        mem[x + 1].ival += eqtb[scriptspaceCode].ival;
        if (shiftdown < fontinfo[16 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival) {
            shiftdown = fontinfo[16 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
        }
        clr = mem[x + 3].ival - abs(fontinfo[5 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival * 4) / 5;
        if (shiftdown < clr) {
            shiftdown = clr;
        }
        mem[x + 4].ival = shiftdown;
    } else {
        {
            x = cleanbox(q + 2, 2 * (curstyle / 4) + 4 + curstyle % 2);
            mem[x + 1].ival += eqtb[scriptspaceCode].ival;
            if ((curstyle & 1) != 0) {
                clr = fontinfo[15 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
            } else {
                if (curstyle < 2) {
                    clr = fontinfo[13 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
                } else {
                    clr = fontinfo[14 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
                }
            }
            if (shiftup < clr) {
                shiftup = clr;
            }
            clr = mem[x + 2].ival + abs(fontinfo[5 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival) / 4;
            if (shiftup < clr) {
                shiftup = clr;
            }
        }
        if (mem[q + 3].hh.rh == 0) {
            mem[x + 4].ival = -shiftup;
        } else {
            y = cleanbox(q + 3, 2 * (curstyle / 4) + 5);
            mem[y + 1].ival += eqtb[scriptspaceCode].ival;
            if (shiftdown < fontinfo[17 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival) {
                shiftdown = fontinfo[17 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
            }
            clr = 4 * fontinfo[8 + parambase[eqtb[mathExtensionFontLoc + cursize].hh.rh]].ival - (shiftup - mem[x + 2].ival - (mem[y + 3].ival - shiftdown));
            if (clr > 0) {
                shiftdown += clr;
                clr = abs(fontinfo[5 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival * 4) / 5 - (shiftup - mem[x + 2].ival);
                if (clr > 0) {
                    shiftup += clr;
                    shiftdown -= clr;
                }
            }
            mem[x + 4].ival = delta;
            p = newkern(shiftup - mem[x + 2].ival - (mem[y + 3].ival - shiftdown));
            mem[x].hh.rh = cast(ushort)(p);
            mem[p].hh.rh = cast(ushort)(y);
            x = vpackage(x, 0, 1, 1073741823);
            mem[x + 4].ival = shiftdown;
        }
    }
    if (mem[q + 1].ival == 0) {
        mem[q + 1].ival = x;
    } else {
        p = mem[q + 1].ival;
        while (mem[p].hh.rh != 0) {
            p = mem[p].hh.rh;
        }
        mem[p].hh.rh = cast(ushort)(x);
    }
}
/// §762 — makeleftright  (TeX.p:3156)
int makeleftright(int q, int style, int maxd, int maxh)
{
    int delta;
    int delta1;
    int delta2;
    if (style < 4) {
        cursize = 0;
    } else {
        cursize = 16 * ((style - 2) / 2);
    }
    delta2 = maxd + fontinfo[22 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival;
    delta1 = maxh + maxd - delta2;
    if (delta2 > delta1) {
        delta1 = delta2;
    }
    delta = delta1 / 500 * eqtb[delimiterfactorCode].ival;
    delta2 = delta1 + delta1 - eqtb[delimitershortfallCode].ival;
    if (delta < delta2) {
        delta = delta2;
    }
    mem[q + 1].ival = vardelimiter(q + 1, cursize, delta);
    return mem[q].hh.b0 - 10;
}
/// §720 — mlisttohlist  (TeX.p:2919)
void mlisttohlist()
{
    int mlist;
    bool penalties;
    int style;
    int savestyle;
    int q;
    int r;
    int rtype;
    int t;
    int p;
    int x;
    int y;
    int z;
    int pen;
    int s;
    int maxh;
    int maxd;
    int delta;
    mlist = curmlist;
    penalties = mlistpenalties;
    style = curstyle;
    q = mlist;
    r = 0;
    rtype = 17;
    maxh = 0;
    maxd = 0;
    {
        if (curstyle < 4) {
            cursize = 0;
        } else {
            cursize = 16 * ((curstyle - 2) / 2);
        }
        curmu = xovern(fontinfo[6 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival, 18);
    }
    while (q != 0) {
        resume:
        delta = 0;
        switch (mem[q].hh.b0) {
        case 18:
            switch (rtype) {
            case 18:
                {
                    mem[q].hh.b0 = cast(ubyte)(16);
                    goto resume;
                }
                break;
            case 17:
                {
                    mem[q].hh.b0 = cast(ubyte)(16);
                    goto resume;
                }
                break;
            case 19:
                {
                    mem[q].hh.b0 = cast(ubyte)(16);
                    goto resume;
                }
                break;
            case 20:
                {
                    mem[q].hh.b0 = cast(ubyte)(16);
                    goto resume;
                }
                break;
            case 22:
                {
                    mem[q].hh.b0 = cast(ubyte)(16);
                    goto resume;
                }
                break;
            case 30:
                {
                    mem[q].hh.b0 = cast(ubyte)(16);
                    goto resume;
                }
                break;
            default:
                {}
            }
            break;
        case 19:
            {
                if (rtype == 18) {
                    mem[r].hh.b0 = cast(ubyte)(16);
                }
                if (mem[q].hh.b0 == 31) {
                    goto done2;
                }
            }
            break;
        case 21:
            {
                if (rtype == 18) {
                    mem[r].hh.b0 = cast(ubyte)(16);
                }
                if (mem[q].hh.b0 == 31) {
                    goto done2;
                }
            }
            break;
        case 22:
            {
                if (rtype == 18) {
                    mem[r].hh.b0 = cast(ubyte)(16);
                }
                if (mem[q].hh.b0 == 31) {
                    goto done2;
                }
            }
            break;
        case 31:
            {
                if (rtype == 18) {
                    mem[r].hh.b0 = cast(ubyte)(16);
                }
                if (mem[q].hh.b0 == 31) {
                    goto done2;
                }
            }
            break;
        case 30:
            goto done2;
            break;
        case 25:
            {
                makefraction(q);
                goto done;
            }
            break;
        case 17:
            {
                delta = makeop(q);
                if (mem[q].hh.b1 == 1) {
                    goto done;
                }
            }
            break;
        case 16:
            makeord(q);
            break;
        case 20:
            {}
            break;
        case 23:
            {}
            break;
        case 24:
            makeradical(q);
            break;
        case 27:
            makeover(q);
            break;
        case 26:
            makeunder(q);
            break;
        case 28:
            makemathaccent(q);
            break;
        case 29:
            makevcenter(q);
            break;
        case 14:
            {
                curstyle = mem[q].hh.b1;
                {
                    if (curstyle < 4) {
                        cursize = 0;
                    } else {
                        cursize = 16 * ((curstyle - 2) / 2);
                    }
                    curmu = xovern(fontinfo[6 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival, 18);
                }
                goto done3;
            }
            break;
        case 15:
            {
                switch (curstyle / 2) {
                case 0:
                    {
                        p = mem[q + 1].hh.lh;
                        mem[q + 1].hh.lh = cast(ushort)(0);
                    }
                    break;
                case 1:
                    {
                        p = mem[q + 1].hh.rh;
                        mem[q + 1].hh.rh = cast(ushort)(0);
                    }
                    break;
                case 2:
                    {
                        p = mem[q + 2].hh.lh;
                        mem[q + 2].hh.lh = cast(ushort)(0);
                    }
                    break;
                case 3:
                    {
                        p = mem[q + 2].hh.rh;
                        mem[q + 2].hh.rh = cast(ushort)(0);
                    }
                    break;
                default:
                    break;
                }
                flushnodelist(mem[(q + 1)].hh.lh);
                flushnodelist(mem[(q + 1)].hh.rh);
                flushnodelist(mem[(q + 2)].hh.lh);
                flushnodelist(mem[(q + 2)].hh.rh);
                mem[q].hh.b0 = cast(ubyte)(14);
                mem[q].hh.b1 = cast(ubyte)(curstyle);
                mem[q + 1].ival = 0;
                mem[q + 2].ival = 0;
                if (p != 0) {
                    z = mem[q].hh.rh;
                    mem[q].hh.rh = cast(ushort)(p);
                    while (mem[p].hh.rh != 0) {
                        p = mem[p].hh.rh;
                    }
                    mem[p].hh.rh = cast(ushort)(z);
                }
                goto done3;
            }
            break;
        case 3:
            goto done3;
            break;
        case 4:
            goto done3;
            break;
        case 5:
            goto done3;
            break;
        case 8:
            goto done3;
            break;
        case 12:
            goto done3;
            break;
        case 7:
            goto done3;
            break;
        case 2:
            {
                if (mem[q + 3].ival > maxh) {
                    maxh = mem[q + 3].ival;
                }
                if (mem[q + 2].ival > maxd) {
                    maxd = mem[q + 2].ival;
                }
                goto done3;
            }
            break;
        case 10:
            {
                if (mem[q].hh.b1 == 99) {
                    x = mem[q + 1].hh.lh;
                    y = mathglue(x, curmu);
                    deleteglueref(x);
                    mem[q + 1].hh.lh = cast(ushort)(y);
                    mem[q].hh.b1 = cast(ubyte)(0);
                } else {
                    if (cursize != 0 && mem[q].hh.b1 == 98) {
                        p = mem[q].hh.rh;
                        if (p != 0) {
                            if (mem[p].hh.b0 == 10 || mem[p].hh.b0 == 11) {
                                mem[q].hh.rh = cast(ushort)(mem[p].hh.rh);
                                mem[p].hh.rh = cast(ushort)(0);
                                flushnodelist(p);
                            }
                        }
                    }
                }
                goto done3;
            }
            break;
        case 11:
            {
                mathkern(q, curmu);
                goto done3;
            }
            break;
        default:
            confusion(889);
        }
        switch (mem[q + 1].hh.rh) {
        case 1:
            {
                fetch((q + 1));
                if (curi.b0 > 0) {
                    delta = fontinfo[italicbase[curf] + (curi.b2 - 0) / 4].ival;
                    p = newcharacter(curf, curc - 0);
                    if (mem[q + 1].hh.rh == 4 && fontinfo[2 + parambase[curf]].ival != 0) {
                        delta = 0;
                    }
                    if (mem[q + 3].hh.rh == 0 && delta != 0) {
                        mem[p].hh.rh = cast(ushort)(newkern(delta));
                        delta = 0;
                    }
                } else {
                    p = 0;
                }
            }
            break;
        case 4:
            {
                fetch((q + 1));
                if (curi.b0 > 0) {
                    delta = fontinfo[italicbase[curf] + (curi.b2 - 0) / 4].ival;
                    p = newcharacter(curf, curc - 0);
                    if (mem[q + 1].hh.rh == 4 && fontinfo[2 + parambase[curf]].ival != 0) {
                        delta = 0;
                    }
                    if (mem[q + 3].hh.rh == 0 && delta != 0) {
                        mem[p].hh.rh = cast(ushort)(newkern(delta));
                        delta = 0;
                    }
                } else {
                    p = 0;
                }
            }
            break;
        case 0:
            p = 0;
            break;
        case 2:
            p = mem[q + 1].hh.lh;
            break;
        case 3:
            {
                curmlist = mem[q + 1].hh.lh;
                savestyle = curstyle;
                mlistpenalties = false;
                mlisttohlist();
                curstyle = savestyle;
                {
                    if (curstyle < 4) {
                        cursize = 0;
                    } else {
                        cursize = 16 * ((curstyle - 2) / 2);
                    }
                    curmu = xovern(fontinfo[6 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival, 18);
                }
                p = hpack(mem[tempHead].hh.rh, 0, 1);
            }
            break;
        default:
            confusion(890);
        }
        mem[q + 1].ival = p;
        if (mem[q + 3].hh.rh == 0 && mem[q + 2].hh.rh == 0) {
            goto done;
        }
        makescripts(q, delta);
        done:
        z = hpack(mem[q + 1].ival, 0, 1);
        if (mem[z + 3].ival > maxh) {
            maxh = mem[z + 3].ival;
        }
        if (mem[z + 2].ival > maxd) {
            maxd = mem[z + 2].ival;
        }
        freenode(z, 7);
        done2:
        r = q;
        rtype = mem[r].hh.b0;
        done3:
        q = mem[q].hh.rh;
    }
    if (rtype == 18) {
        mem[r].hh.b0 = cast(ubyte)(16);
    }
    p = tempHead;
    mem[p].hh.rh = cast(ushort)(0);
    q = mlist;
    rtype = 0;
    curstyle = style;
    {
        if (curstyle < 4) {
            cursize = 0;
        } else {
            cursize = 16 * ((curstyle - 2) / 2);
        }
        curmu = xovern(fontinfo[6 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival, 18);
    }
    while (q != 0) {
        t = 16;
        s = 4;
        pen = 10000;
        switch (mem[q].hh.b0) {
        case 17:
            t = mem[q].hh.b0;
            break;
        case 20:
            t = mem[q].hh.b0;
            break;
        case 21:
            t = mem[q].hh.b0;
            break;
        case 22:
            t = mem[q].hh.b0;
            break;
        case 23:
            t = mem[q].hh.b0;
            break;
        case 18:
            {
                t = 18;
                pen = eqtb[binoppenaltyCode].ival;
            }
            break;
        case 19:
            {
                t = 19;
                pen = eqtb[relpenaltyCode].ival;
            }
            break;
        case 16:
            {}
            break;
        case 29:
            {}
            break;
        case 27:
            {}
            break;
        case 26:
            {}
            break;
        case 24:
            s = 5;
            break;
        case 28:
            s = 5;
            break;
        case 25:
            s = 6;
            break;
        case 30:
            t = makeleftright(q, style, maxd, maxh);
            break;
        case 31:
            t = makeleftright(q, style, maxd, maxh);
            break;
        case 14:
            {
                curstyle = mem[q].hh.b1;
                s = 3;
                {
                    if (curstyle < 4) {
                        cursize = 0;
                    } else {
                        cursize = 16 * ((curstyle - 2) / 2);
                    }
                    curmu = xovern(fontinfo[6 + parambase[eqtb[mathSymbolFontLoc + cursize].hh.rh]].ival, 18);
                }
                goto done4;
            }
            break;
        case 8:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 12:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 2:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 7:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 5:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 3:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 4:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 10:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        case 11:
            {
                mem[p].hh.rh = cast(ushort)(q);
                p = q;
                q = mem[q].hh.rh;
                mem[p].hh.rh = cast(ushort)(0);
                goto done5;
            }
            break;
        default:
            confusion(891);
        }
        if (rtype > 0) {
            switch (strpool[rtype * 8 + t + magicoffset]) {
            case 48:
                x = 0;
                break;
            case 49:
                if (curstyle < 4) {
                    x = 15;
                } else {
                    x = 0;
                }
                break;
            case 50:
                x = 15;
                break;
            case 51:
                if (curstyle < 4) {
                    x = 16;
                } else {
                    x = 0;
                }
                break;
            case 52:
                if (curstyle < 4) {
                    x = 17;
                } else {
                    x = 0;
                }
                break;
            default:
                confusion(893);
            }
            if (x != 0) {
                y = mathglue(eqtb[glueParamBase + x].hh.rh, curmu);
                z = newglue(y);
                mem[y].hh.rh = cast(ushort)(0);
                mem[p].hh.rh = cast(ushort)(z);
                p = z;
                mem[z].hh.b1 = cast(ubyte)(x + 1);
            }
        }
        if (mem[q + 1].ival != 0) {
            mem[p].hh.rh = cast(ushort)(mem[q + 1].ival);
            do {
                p = mem[p].hh.rh;
            } while (!(mem[p].hh.rh == 0));
        }
        if (penalties) {
            if (mem[q].hh.rh != 0) {
                if (pen < 10000) {
                    rtype = mem[mem[q].hh.rh].hh.b0;
                    if (rtype != 12) {
                        if (rtype != 19) {
                            z = newpenalty(pen);
                            mem[p].hh.rh = cast(ushort)(z);
                            p = z;
                        }
                    }
                }
            }
        }
        rtype = t;
        done4:
        r = q;
        q = mem[q].hh.rh;
        freenode(r, s);
        done5:
        {}
    }
}
/// §772 — pushalignment  (TeX.p:3253)
void pushalignment()
{
    int p;
    p = getnode(5);
    mem[p].hh.rh = cast(ushort)(alignptr);
    mem[p].hh.lh = cast(ushort)(curalign);
    mem[p + 1].hh.lh = cast(ushort)(mem[29992].hh.rh);
    mem[p + 1].hh.rh = cast(ushort)(curspan);
    mem[p + 2].ival = curloop;
    mem[p + 3].ival = alignstate;
    mem[p + 4].hh.lh = cast(ushort)(curhead);
    mem[p + 4].hh.rh = cast(ushort)(curtail);
    alignptr = p;
    curhead = getavail;
}
/// §772 — popalignment  (TeX.p:3258)
void popalignment()
{
    int p;
    {
        mem[curhead].hh.rh = cast(ushort)(avail);
        avail = curhead;
    }
    p = alignptr;
    curtail = mem[p + 4].hh.rh;
    curhead = mem[p + 4].hh.lh;
    alignstate = mem[p + 3].ival;
    curloop = mem[p + 2].ival;
    curspan = mem[p + 1].hh.rh;
    mem[29992].hh.rh = cast(ushort)(mem[p + 1].hh.lh);
    curalign = mem[p].hh.lh;
    alignptr = mem[p].hh.rh;
    freenode(p, 5);
}
/// §782 — getpreambletoken  (TeX.p:3264)
void getpreambletoken()
{
    retry:
    gettoken();
    while (curchr == 256 && curcmd == 4) {
        gettoken();
        if (curcmd > 100) {
            expand();
            gettoken();
        }
    }
    if (curcmd == 9) {
        fatalerror(595);
    }
    if (curcmd == 75 && curchr == 2893) {
        scanoptionalequals();
        scanglue(2);
        if (eqtb[globaldefsCode].ival > 0) {
            geqdefine(2893, 117, curval);
        } else {
            eqdefine(2893, 117, curval);
        }
        goto retry;
    }
}
/// §782 — initalign  (TeX.p:3271)
void initalign()
{
    int savecsptr;
    int p;
    savecsptr = curcs;
    pushalignment();
    alignstate = -1000000;
    if (curlist.modefield == 203 && (curlist.tailfield != curlist.headfield || curlist.auxfield.ival != 0)) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(680);
        }
        printesc(520);
        print(894);
        {
            helpptr = 3;
            helpline[2] = 895;
            helpline[1] = 896;
            helpline[0] = 897;
        }
        error();
        flushmath();
    }
    pushnest();
    if (curlist.modefield == 203) {
        curlist.modefield = -1;
        curlist.auxfield.ival = nest[nestptr - 2].auxfield.ival;
    } else {
        if (curlist.modefield > 0) {
            curlist.modefield = -curlist.modefield;
        }
    }
    scanspec(6, false);
    mem[29992].hh.rh = cast(ushort)(0);
    curalign = 29992;
    curloop = 0;
    scannerstatus = 4;
    warningindex = savecsptr;
    alignstate = -1000000;
    while (true) {
        mem[curalign].hh.rh = cast(ushort)(newparamglue(11));
        curalign = mem[curalign].hh.rh;
        if (curcmd == 5) {
            goto loopDone3;
        }
        p = holdHead;
        mem[p].hh.rh = cast(ushort)(0);
        while (true) {
            getpreambletoken();
            if (curcmd == 6) {
                goto loopDone;
            }
            if (curcmd <= 5 && curcmd >= 4 && alignstate == -1000000) {
                if (p == holdHead && curloop == 0 && curcmd == 4) {
                    curloop = curalign;
                } else {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(903);
                    }
                    {
                        helpptr = 3;
                        helpline[2] = 904;
                        helpline[1] = 905;
                        helpline[0] = 906;
                    }
                    backerror();
                    goto loopDone;
                }
            } else {
                if (curcmd != 10 || p != holdHead) {
                    mem[p].hh.rh = cast(ushort)(getavail);
                    p = mem[p].hh.rh;
                    mem[p].hh.lh = cast(ushort)(curtok);
                }
            }
        }
        loopDone:
        {}
        mem[curalign].hh.rh = cast(ushort)(newnullbox);
        curalign = mem[curalign].hh.rh;
        mem[curalign].hh.lh = cast(ushort)(29991);
        mem[curalign + 1].ival = -1073741824;
        mem[curalign + 3].ival = mem[holdHead].hh.rh;
        p = holdHead;
        mem[p].hh.rh = cast(ushort)(0);
        while (true) {
            resume:
            getpreambletoken();
            if (curcmd <= 5 && curcmd >= 4 && alignstate == -1000000) {
                goto loopDone2;
            }
            if (curcmd == 6) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(907);
                }
                {
                    helpptr = 3;
                    helpline[2] = 904;
                    helpline[1] = 905;
                    helpline[0] = 908;
                }
                error();
                goto resume;
            }
            mem[p].hh.rh = cast(ushort)(getavail);
            p = mem[p].hh.rh;
            mem[p].hh.lh = cast(ushort)(curtok);
        }
        loopDone2:
        mem[p].hh.rh = cast(ushort)(getavail);
        p = mem[p].hh.rh;
        mem[p].hh.lh = cast(ushort)(6714);
        mem[curalign + 2].ival = mem[holdHead].hh.rh;
    }
    loopDone3:
    scannerstatus = 0;
    newsavelevel(6);
    if (eqtb[everycrCode].hh.rh != 0) {
        begintokenlist(eqtb[everycrCode].hh.rh, 13);
    }
    alignpeek();
}
/// §787 — initspan  (TeX.p:3309)
void initspan(int p)
{
    pushnest();
    if (curlist.modefield == -102) {
        curlist.auxfield.hh.lh = cast(ushort)(1000);
    } else {
        curlist.auxfield.ival = -65536000;
        normalparagraph();
    }
    curspan = p;
}
/// §787 — initrow  (TeX.p:3313)
void initrow()
{
    pushnest();
    curlist.modefield = -103 - curlist.modefield;
    if (curlist.modefield == -102) {
        curlist.auxfield.hh.lh = cast(ushort)(0);
    } else {
        curlist.auxfield.ival = 0;
    }
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newglue(mem[mem[29992].hh.rh + 1].hh.lh));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    mem[curlist.tailfield].hh.b1 = cast(ubyte)(12);
    curalign = mem[mem[29992].hh.rh].hh.rh;
    curtail = curhead;
    initspan(curalign);
}
/// §788 — initcol  (TeX.p:3320)
void initcol()
{
    mem[curalign + 5].hh.lh = cast(ushort)(curcmd);
    if (curcmd == 63) {
        alignstate = 0;
    } else {
        backinput();
        begintokenlist(mem[(curalign + 3)].ival, 1);
    }
}
/// §791 — fincol  (TeX.p:3324)
bool fincol()
{
    bool done;
    int p;
    int q;
    int r;
    int s;
    int u;
    int w;
    int o;
    int n;
    if (curalign == 0) {
        confusion(909);
    }
    q = mem[curalign].hh.rh;
    if (q == 0) {
        confusion(909);
    }
    if (alignstate < 500000) {
        fatalerror(595);
    }
    p = mem[q].hh.rh;
    if (p == 0 && mem[curalign + 5].hh.lh < 257) {
        if (curloop != 0) {
            mem[q].hh.rh = cast(ushort)(newnullbox);
            p = mem[q].hh.rh;
            mem[p].hh.lh = cast(ushort)(29991);
            mem[p + 1].ival = -1073741824;
            curloop = mem[curloop].hh.rh;
            q = holdHead;
            r = mem[curloop + 3].ival;
            while (r != 0) {
                mem[q].hh.rh = cast(ushort)(getavail);
                q = mem[q].hh.rh;
                mem[q].hh.lh = cast(ushort)(mem[r].hh.lh);
                r = mem[r].hh.rh;
            }
            mem[q].hh.rh = cast(ushort)(0);
            mem[p + 3].ival = mem[holdHead].hh.rh;
            q = holdHead;
            r = mem[curloop + 2].ival;
            while (r != 0) {
                mem[q].hh.rh = cast(ushort)(getavail);
                q = mem[q].hh.rh;
                mem[q].hh.lh = cast(ushort)(mem[r].hh.lh);
                r = mem[r].hh.rh;
            }
            mem[q].hh.rh = cast(ushort)(0);
            mem[p + 2].ival = mem[holdHead].hh.rh;
            curloop = mem[curloop].hh.rh;
            mem[p].hh.rh = cast(ushort)(newglue(mem[curloop + 1].hh.lh));
            mem[mem[p].hh.rh].hh.b1 = cast(ubyte)(12);
        } else {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(910);
            }
            printesc(899);
            {
                helpptr = 3;
                helpline[2] = 911;
                helpline[1] = 912;
                helpline[0] = 913;
            }
            mem[curalign + 5].hh.lh = cast(ushort)(257);
            error();
        }
    }
    if (mem[curalign + 5].hh.lh != 256) {
        unsave();
        newsavelevel(6);
        {
            if (curlist.modefield == -102) {
                adjusttail = curtail;
                u = hpack(mem[curlist.headfield].hh.rh, 0, 1);
                w = mem[u + 1].ival;
                curtail = adjusttail;
                adjusttail = 0;
            } else {
                u = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 0);
                w = mem[u + 3].ival;
            }
            n = 0;
            if (curspan != curalign) {
                q = curspan;
                do {
                    n++;
                    q = mem[mem[q].hh.rh].hh.rh;
                } while (!(q == curalign));
                if (n > 255) {
                    confusion(914);
                }
                q = curspan;
                while (mem[mem[q].hh.lh].hh.rh < n) {
                    q = mem[q].hh.lh;
                }
                if (mem[mem[q].hh.lh].hh.rh > n) {
                    s = getnode(2);
                    mem[s].hh.lh = cast(ushort)(mem[q].hh.lh);
                    mem[s].hh.rh = cast(ushort)(n);
                    mem[q].hh.lh = cast(ushort)(s);
                    mem[s + 1].ival = w;
                } else {
                    if (mem[mem[q].hh.lh + 1].ival < w) {
                        mem[mem[q].hh.lh + 1].ival = w;
                    }
                }
            } else {
                if (w > mem[curalign + 1].ival) {
                    mem[curalign + 1].ival = w;
                }
            }
            mem[u].hh.b0 = cast(ubyte)(13);
            mem[u].hh.b1 = cast(ubyte)(n);
            if (totalstretch[3] != 0) {
                o = 3;
            } else {
                if (totalstretch[2] != 0) {
                    o = 2;
                } else {
                    if (totalstretch[1] != 0) {
                        o = 1;
                    } else {
                        o = 0;
                    }
                }
            }
            mem[u + 5].hh.b1 = cast(ubyte)(o);
            mem[u + 6].ival = totalstretch[o];
            if (totalshrink[3] != 0) {
                o = 3;
            } else {
                if (totalshrink[2] != 0) {
                    o = 2;
                } else {
                    if (totalshrink[1] != 0) {
                        o = 1;
                    } else {
                        o = 0;
                    }
                }
            }
            mem[u + 5].hh.b0 = cast(ubyte)(o);
            mem[u + 4].ival = totalshrink[o];
            popnest();
            mem[curlist.tailfield].hh.rh = cast(ushort)(u);
            curlist.tailfield = u;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newglue(mem[mem[curalign].hh.rh + 1].hh.lh));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        mem[curlist.tailfield].hh.b1 = cast(ubyte)(12);
        if (mem[curalign + 5].hh.lh >= 257) {
            done = true;
            goto doneLabel;
        }
        initspan(p);
    }
    alignstate = 1000000;
    do {
        getxtoken();
    } while (!(curcmd != 10));
    curalign = p;
    initcol();
    done = false;
    doneLabel:
    {}
    return done;
}
/// §799 — finrow  (TeX.p:3372)
void finrow()
{
    int p;
    if (curlist.modefield == -102) {
        p = hpack(mem[curlist.headfield].hh.rh, 0, 1);
        popnest();
        appendtovlist(p);
        if (curhead != curtail) {
            mem[curlist.tailfield].hh.rh = cast(ushort)(mem[curhead].hh.rh);
            curlist.tailfield = curtail;
        }
    } else {
        p = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823);
        popnest();
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        curlist.tailfield = p;
        curlist.auxfield.hh.lh = cast(ushort)(1000);
    }
    mem[p].hh.b0 = cast(ubyte)(13);
    mem[p + 6].ival = 0;
    if (eqtb[everycrCode].hh.rh != 0) {
        begintokenlist(eqtb[everycrCode].hh.rh, 13);
    }
    alignpeek();
}
/// §800 — finalign  (TeX.p:3383)
void finalign()
{
    int p;
    int q;
    int r;
    int s;
    int u;
    int v;
    int t;
    int w;
    int o;
    int n;
    int rulesave;
    memoryword auxsave;
    if (curgroup != 6) {
        confusion(915);
    }
    unsave();
    if (curgroup != 6) {
        confusion(916);
    }
    unsave();
    if (nest[nestptr - 1].modefield == 203) {
        o = eqtb[displayindentCode].ival;
    } else {
        o = 0;
    }
    q = mem[mem[29992].hh.rh].hh.rh;
    do {
        flushlist(mem[(q + 3)].ival);
        flushlist(mem[(q + 2)].ival);
        p = mem[mem[q].hh.rh].hh.rh;
        if (mem[q + 1].ival == -1073741824) {
            mem[q + 1].ival = 0;
            r = mem[q].hh.rh;
            s = mem[r + 1].hh.lh;
            if (s != 0) {
                mem[0].hh.rh = cast(ushort)(mem[0].hh.rh + 1);
                deleteglueref(s);
                mem[r + 1].hh.lh = cast(ushort)(0);
            }
        }
        if (mem[q].hh.lh != 29991) {
            t = mem[q + 1].ival + mem[mem[mem[q].hh.rh + 1].hh.lh + 1].ival;
            r = mem[q].hh.lh;
            s = 29991;
            mem[s].hh.lh = cast(ushort)(p);
            n = 1;
            do {
                mem[r + 1].ival -= t;
                u = mem[r].hh.lh;
                while (mem[r].hh.rh > n) {
                    s = mem[s].hh.lh;
                    n = mem[mem[s].hh.lh].hh.rh + 1;
                }
                if (mem[r].hh.rh < n) {
                    mem[r].hh.lh = cast(ushort)(mem[s].hh.lh);
                    mem[s].hh.lh = cast(ushort)(r);
                    mem[r].hh.rh = cast(ushort)(mem[r].hh.rh - 1);
                    s = r;
                } else {
                    if (mem[r + 1].ival > mem[mem[s].hh.lh + 1].ival) {
                        mem[mem[s].hh.lh + 1].ival = mem[r + 1].ival;
                    }
                    freenode(r, 2);
                }
                r = u;
            } while (!(r == 29991));
        }
        mem[q].hh.b0 = cast(ubyte)(13);
        mem[q].hh.b1 = cast(ubyte)(0);
        mem[q + 3].ival = 0;
        mem[q + 2].ival = 0;
        mem[q + 5].hh.b1 = cast(ubyte)(0);
        mem[q + 5].hh.b0 = cast(ubyte)(0);
        mem[q + 6].ival = 0;
        mem[q + 4].ival = 0;
        q = p;
    } while (!(q == 0));
    saveptr -= 2;
    packbeginline = -curlist.mlfield;
    if (curlist.modefield == -1) {
        rulesave = eqtb[overfullruleCode].ival;
        eqtb[overfullruleCode].ival = 0;
        p = hpack(mem[29992].hh.rh, savestack[saveptr + 1].ival, savestack[saveptr + 0].ival);
        eqtb[overfullruleCode].ival = rulesave;
    } else {
        q = mem[mem[29992].hh.rh].hh.rh;
        do {
            mem[q + 3].ival = mem[q + 1].ival;
            mem[q + 1].ival = 0;
            q = mem[mem[q].hh.rh].hh.rh;
        } while (!(q == 0));
        p = vpackage(mem[29992].hh.rh, savestack[saveptr + 1].ival, savestack[saveptr + 0].ival, 1073741823);
        q = mem[mem[29992].hh.rh].hh.rh;
        do {
            mem[q + 1].ival = mem[q + 3].ival;
            mem[q + 3].ival = 0;
            q = mem[mem[q].hh.rh].hh.rh;
        } while (!(q == 0));
    }
    packbeginline = 0;
    q = mem[curlist.headfield].hh.rh;
    s = curlist.headfield;
    while (q != 0) {
        if (!(q >= himemmin)) {
            if (mem[q].hh.b0 == 13) {
                if (curlist.modefield == -1) {
                    mem[q].hh.b0 = cast(ubyte)(0);
                    mem[q + 1].ival = mem[p + 1].ival;
                } else {
                    mem[q].hh.b0 = cast(ubyte)(1);
                    mem[q + 3].ival = mem[p + 3].ival;
                }
                mem[q + 5].hh.b1 = cast(ubyte)(mem[p + 5].hh.b1);
                mem[q + 5].hh.b0 = cast(ubyte)(mem[p + 5].hh.b0);
                mem[q + 6].gr = mem[p + 6].gr;
                mem[q + 4].ival = o;
                r = mem[mem[q + 5].hh.rh].hh.rh;
                s = mem[mem[p + 5].hh.rh].hh.rh;
                do {
                    n = mem[r].hh.b1;
                    t = mem[s + 1].ival;
                    w = t;
                    u = holdHead;
                    while (n > 0) {
                        n--;
                        s = mem[s].hh.rh;
                        v = mem[s + 1].hh.lh;
                        mem[u].hh.rh = cast(ushort)(newglue(v));
                        u = mem[u].hh.rh;
                        mem[u].hh.b1 = cast(ubyte)(12);
                        t += mem[v + 1].ival;
                        if (mem[p + 5].hh.b0 == 1) {
                            if (mem[v].hh.b0 == mem[p + 5].hh.b1) {
                                t += cast(int)(round(mem[p + 6].gr * mem[v + 2].ival));
                            }
                        } else {
                            if (mem[p + 5].hh.b0 == 2) {
                                if (mem[v].hh.b1 == mem[p + 5].hh.b1) {
                                    t -= cast(int)(round(mem[p + 6].gr * mem[v + 3].ival));
                                }
                            }
                        }
                        s = mem[s].hh.rh;
                        mem[u].hh.rh = cast(ushort)(newnullbox);
                        u = mem[u].hh.rh;
                        t += mem[s + 1].ival;
                        if (curlist.modefield == -1) {
                            mem[u + 1].ival = mem[s + 1].ival;
                        } else {
                            mem[u].hh.b0 = cast(ubyte)(1);
                            mem[u + 3].ival = mem[s + 1].ival;
                        }
                    }
                    if (curlist.modefield == -1) {
                        mem[r + 3].ival = mem[q + 3].ival;
                        mem[r + 2].ival = mem[q + 2].ival;
                        if (t == mem[r + 1].ival) {
                            mem[r + 5].hh.b0 = cast(ubyte)(0);
                            mem[r + 5].hh.b1 = cast(ubyte)(0);
                            mem[r + 6].gr = 0;
                        } else {
                            if (t > mem[r + 1].ival) {
                                mem[r + 5].hh.b0 = cast(ubyte)(1);
                                if (mem[r + 6].ival == 0) {
                                    mem[r + 6].gr = 0;
                                } else {
                                    mem[r + 6].gr = cast(double)(t - mem[r + 1].ival) / cast(double)(mem[r + 6].ival);
                                }
                            } else {
                                mem[r + 5].hh.b1 = cast(ubyte)(mem[r + 5].hh.b0);
                                mem[r + 5].hh.b0 = cast(ubyte)(2);
                                if (mem[r + 4].ival == 0) {
                                    mem[r + 6].gr = 0;
                                } else {
                                    if (mem[r + 5].hh.b1 == 0 && mem[r + 1].ival - t > mem[r + 4].ival) {
                                        mem[r + 6].gr = 1;
                                    } else {
                                        mem[r + 6].gr = cast(double)(mem[r + 1].ival - t) / cast(double)(mem[r + 4].ival);
                                    }
                                }
                            }
                        }
                        mem[r + 1].ival = w;
                        mem[r].hh.b0 = cast(ubyte)(0);
                    } else {
                        mem[r + 1].ival = mem[q + 1].ival;
                        if (t == mem[r + 3].ival) {
                            mem[r + 5].hh.b0 = cast(ubyte)(0);
                            mem[r + 5].hh.b1 = cast(ubyte)(0);
                            mem[r + 6].gr = 0;
                        } else {
                            if (t > mem[r + 3].ival) {
                                mem[r + 5].hh.b0 = cast(ubyte)(1);
                                if (mem[r + 6].ival == 0) {
                                    mem[r + 6].gr = 0;
                                } else {
                                    mem[r + 6].gr = cast(double)(t - mem[r + 3].ival) / cast(double)(mem[r + 6].ival);
                                }
                            } else {
                                mem[r + 5].hh.b1 = cast(ubyte)(mem[r + 5].hh.b0);
                                mem[r + 5].hh.b0 = cast(ubyte)(2);
                                if (mem[r + 4].ival == 0) {
                                    mem[r + 6].gr = 0;
                                } else {
                                    if (mem[r + 5].hh.b1 == 0 && mem[r + 3].ival - t > mem[r + 4].ival) {
                                        mem[r + 6].gr = 1;
                                    } else {
                                        mem[r + 6].gr = cast(double)(mem[r + 3].ival - t) / cast(double)(mem[r + 4].ival);
                                    }
                                }
                            }
                        }
                        mem[r + 3].ival = w;
                        mem[r].hh.b0 = cast(ubyte)(1);
                    }
                    mem[r + 4].ival = 0;
                    if (u != holdHead) {
                        mem[u].hh.rh = cast(ushort)(mem[r].hh.rh);
                        mem[r].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
                        r = u;
                    }
                    r = mem[mem[r].hh.rh].hh.rh;
                    s = mem[mem[s].hh.rh].hh.rh;
                } while (!(r == 0));
            } else {
                if (mem[q].hh.b0 == 2) {
                    if (mem[q + 1].ival == -1073741824) {
                        mem[q + 1].ival = mem[p + 1].ival;
                    }
                    if (mem[q + 3].ival == -1073741824) {
                        mem[q + 3].ival = mem[p + 3].ival;
                    }
                    if (mem[q + 2].ival == -1073741824) {
                        mem[q + 2].ival = mem[p + 2].ival;
                    }
                    if (o != 0) {
                        r = mem[q].hh.rh;
                        mem[q].hh.rh = cast(ushort)(0);
                        q = hpack(q, 0, 1);
                        mem[q + 4].ival = o;
                        mem[q].hh.rh = cast(ushort)(r);
                        mem[s].hh.rh = cast(ushort)(q);
                    }
                }
            }
        }
        s = q;
        q = mem[q].hh.rh;
    }
    flushnodelist(p);
    popalignment();
    auxsave = curlist.auxfield;
    p = mem[curlist.headfield].hh.rh;
    q = curlist.tailfield;
    popnest();
    if (curlist.modefield == 203) {
        doassignments();
        if (curcmd != 3) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1170);
            }
            {
                helpptr = 2;
                helpline[1] = 895;
                helpline[0] = 896;
            }
            backerror();
        } else {
            getxtoken();
            if (curcmd != 3) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1166);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1167;
                    helpline[0] = 1168;
                }
                backerror();
            }
        }
        popnest();
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(eqtb[predisplaypenaltyCode].ival));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newparamglue(3));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        if (p != 0) {
            curlist.tailfield = q;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(eqtb[postdisplaypenaltyCode].ival));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newparamglue(4));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        curlist.auxfield.ival = auxsave.ival;
        resumeafterdisplay();
    } else {
        curlist.auxfield = auxsave;
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        if (p != 0) {
            curlist.tailfield = q;
        }
        if (curlist.modefield == 1) {
            buildpage();
        }
    }
}
/// §782 — alignpeek  (TeX.p:3270)
void alignpeek()
{
    retry:
    alignstate = 1000000;
    do {
        getxtoken();
    } while (!(curcmd != 10));
    if (curcmd == 34) {
        scanleftbrace();
        newsavelevel(7);
        if (curlist.modefield == -1) {
            normalparagraph();
        }
    } else {
        if (curcmd == 2) {
            finalign();
        } else {
            if (curcmd == 5 && curchr == 258) {
                goto retry;
            } else {
                initrow();
                initcol();
            }
        }
    }
}
/// §826 — finiteshrink  (TeX.p:3495)
int finiteshrink(int p)
{
    int q;
    if (noshrinkerroryet) {
        noshrinkerroryet = false;
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(917);
        }
        {
            helpptr = 5;
            helpline[4] = 918;
            helpline[3] = 919;
            helpline[2] = 920;
            helpline[1] = 921;
            helpline[0] = 922;
        }
        error();
    }
    q = newspec(p);
    mem[q].hh.b1 = cast(ubyte)(0);
    deleteglueref(p);
    return q;
}
/// §829 — trybreak  (TeX.p:3504)
void trybreak(int pi, int breaktype)
{
    int r;
    int prevr;
    int oldl;
    bool nobreakyet;
    int prevprevr;
    int s;
    int q;
    int v;
    int t;
    int f;
    int l;
    bool noderstaysactive;
    int linewidth;
    int fitclass;
    int b;
    int d;
    bool artificialdemerits;
    int savelink;
    int shortfall;
    if (abs(pi) >= 10000) {
        if (pi > 0) {
            return;
        } else {
            pi = -10000;
        }
    }
    nobreakyet = true;
    prevr = 29993;
    oldl = 0;
    curactivewidth[1] = activewidth[1];
    curactivewidth[2] = activewidth[2];
    curactivewidth[3] = activewidth[3];
    curactivewidth[4] = activewidth[4];
    curactivewidth[5] = activewidth[5];
    curactivewidth[6] = activewidth[6];
    while (true) {
        retry:
        r = mem[prevr].hh.rh;
        if (mem[r].hh.b0 == 2) {
            curactivewidth[1] += mem[r + 1].ival;
            curactivewidth[2] += mem[r + 2].ival;
            curactivewidth[3] += mem[r + 3].ival;
            curactivewidth[4] += mem[r + 4].ival;
            curactivewidth[5] += mem[r + 5].ival;
            curactivewidth[6] += mem[r + 6].ival;
            prevprevr = prevr;
            prevr = r;
            goto retry;
        }
        {
            l = mem[r + 1].hh.lh;
            if (l > oldl) {
                if (minimumdemerits < 1073741823 && (oldl != easyline || r == 29993)) {
                    if (nobreakyet) {
                        nobreakyet = false;
                        breakwidth[1] = background[1];
                        breakwidth[2] = background[2];
                        breakwidth[3] = background[3];
                        breakwidth[4] = background[4];
                        breakwidth[5] = background[5];
                        breakwidth[6] = background[6];
                        s = curp;
                        if (breaktype > 0) {
                            if (curp != 0) {
                                t = mem[curp].hh.b1;
                                v = curp;
                                s = mem[curp + 1].hh.rh;
                                while (t > 0) {
                                    t--;
                                    v = mem[v].hh.rh;
                                    if (v >= himemmin) {
                                        f = mem[v].hh.b0;
                                        breakwidth[1] -= fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[v].hh.b1].qqqq.b0].ival;
                                    } else {
                                        switch (mem[v].hh.b0) {
                                        case 6:
                                            {
                                                f = mem[v + 1].hh.b0;
                                                breakwidth[1] -= fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[v + 1].hh.b1].qqqq.b0].ival;
                                            }
                                            break;
                                        case 0:
                                            breakwidth[1] -= mem[v + 1].ival;
                                            break;
                                        case 1:
                                            breakwidth[1] -= mem[v + 1].ival;
                                            break;
                                        case 2:
                                            breakwidth[1] -= mem[v + 1].ival;
                                            break;
                                        case 11:
                                            breakwidth[1] -= mem[v + 1].ival;
                                            break;
                                        default:
                                            confusion(923);
                                        }
                                    }
                                }
                                while (s != 0) {
                                    if (s >= himemmin) {
                                        f = mem[s].hh.b0;
                                        breakwidth[1] += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[s].hh.b1].qqqq.b0].ival;
                                    } else {
                                        switch (mem[s].hh.b0) {
                                        case 6:
                                            {
                                                f = mem[s + 1].hh.b0;
                                                breakwidth[1] += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[s + 1].hh.b1].qqqq.b0].ival;
                                            }
                                            break;
                                        case 0:
                                            breakwidth[1] += mem[s + 1].ival;
                                            break;
                                        case 1:
                                            breakwidth[1] += mem[s + 1].ival;
                                            break;
                                        case 2:
                                            breakwidth[1] += mem[s + 1].ival;
                                            break;
                                        case 11:
                                            breakwidth[1] += mem[s + 1].ival;
                                            break;
                                        default:
                                            confusion(924);
                                        }
                                    }
                                    s = mem[s].hh.rh;
                                }
                                breakwidth[1] += discwidth;
                                if (mem[curp + 1].hh.rh == 0) {
                                    s = mem[v].hh.rh;
                                }
                            }
                        }
                        while (s != 0) {
                            if (s >= himemmin) {
                                goto loopDone;
                            }
                            switch (mem[s].hh.b0) {
                            case 10:
                                {
                                    v = mem[s + 1].hh.lh;
                                    breakwidth[1] -= mem[v + 1].ival;
                                    breakwidth[2 + mem[v].hh.b0] -= mem[v + 2].ival;
                                    breakwidth[6] -= mem[v + 3].ival;
                                }
                                break;
                            case 12:
                                {}
                                break;
                            case 9:
                                breakwidth[1] -= mem[s + 1].ival;
                                break;
                            case 11:
                                if (mem[s].hh.b1 != 1) {
                                    goto loopDone;
                                } else {
                                    breakwidth[1] -= mem[s + 1].ival;
                                }
                                break;
                            default:
                                goto loopDone;
                            }
                            s = mem[s].hh.rh;
                        }
                        loopDone:
                        {}
                    }
                    if (mem[prevr].hh.b0 == 2) {
                        mem[prevr + 1].ival = mem[prevr + 1].ival - curactivewidth[1] + breakwidth[1];
                        mem[prevr + 2].ival = mem[prevr + 2].ival - curactivewidth[2] + breakwidth[2];
                        mem[prevr + 3].ival = mem[prevr + 3].ival - curactivewidth[3] + breakwidth[3];
                        mem[prevr + 4].ival = mem[prevr + 4].ival - curactivewidth[4] + breakwidth[4];
                        mem[prevr + 5].ival = mem[prevr + 5].ival - curactivewidth[5] + breakwidth[5];
                        mem[prevr + 6].ival = mem[prevr + 6].ival - curactivewidth[6] + breakwidth[6];
                    } else {
                        if (prevr == 29993) {
                            activewidth[1] = breakwidth[1];
                            activewidth[2] = breakwidth[2];
                            activewidth[3] = breakwidth[3];
                            activewidth[4] = breakwidth[4];
                            activewidth[5] = breakwidth[5];
                            activewidth[6] = breakwidth[6];
                        } else {
                            q = getnode(7);
                            mem[q].hh.rh = cast(ushort)(r);
                            mem[q].hh.b0 = cast(ubyte)(2);
                            mem[q].hh.b1 = cast(ubyte)(0);
                            mem[q + 1].ival = breakwidth[1] - curactivewidth[1];
                            mem[q + 2].ival = breakwidth[2] - curactivewidth[2];
                            mem[q + 3].ival = breakwidth[3] - curactivewidth[3];
                            mem[q + 4].ival = breakwidth[4] - curactivewidth[4];
                            mem[q + 5].ival = breakwidth[5] - curactivewidth[5];
                            mem[q + 6].ival = breakwidth[6] - curactivewidth[6];
                            mem[prevr].hh.rh = cast(ushort)(q);
                            prevprevr = prevr;
                            prevr = q;
                        }
                    }
                    if (abs(eqtb[adjdemeritsCode].ival) >= 1073741823 - minimumdemerits) {
                        minimumdemerits = 1073741822;
                    } else {
                        minimumdemerits += abs(eqtb[adjdemeritsCode].ival);
                    }
                    for (fitclass = 0; fitclass <= 3; fitclass++) {
                        if (minimaldemerits[fitclass] <= minimumdemerits) {
                            q = getnode(2);
                            mem[q].hh.rh = cast(ushort)(passive);
                            passive = q;
                            mem[q + 1].hh.rh = cast(ushort)(curp);
                            mem[q + 1].hh.lh = cast(ushort)(bestplace[fitclass]);
                            q = getnode(3);
                            mem[q + 1].hh.rh = cast(ushort)(passive);
                            mem[q + 1].hh.lh = cast(ushort)(bestplline[fitclass] + 1);
                            mem[q].hh.b1 = cast(ubyte)(fitclass);
                            mem[q].hh.b0 = cast(ubyte)(breaktype);
                            mem[q + 2].ival = minimaldemerits[fitclass];
                            mem[q].hh.rh = cast(ushort)(r);
                            mem[prevr].hh.rh = cast(ushort)(q);
                            prevr = q;
                        }
                        minimaldemerits[fitclass] = 1073741823;
                    }
                    minimumdemerits = 1073741823;
                    if (r != 29993) {
                        q = getnode(7);
                        mem[q].hh.rh = cast(ushort)(r);
                        mem[q].hh.b0 = cast(ubyte)(2);
                        mem[q].hh.b1 = cast(ubyte)(0);
                        mem[q + 1].ival = curactivewidth[1] - breakwidth[1];
                        mem[q + 2].ival = curactivewidth[2] - breakwidth[2];
                        mem[q + 3].ival = curactivewidth[3] - breakwidth[3];
                        mem[q + 4].ival = curactivewidth[4] - breakwidth[4];
                        mem[q + 5].ival = curactivewidth[5] - breakwidth[5];
                        mem[q + 6].ival = curactivewidth[6] - breakwidth[6];
                        mem[prevr].hh.rh = cast(ushort)(q);
                        prevprevr = prevr;
                        prevr = q;
                    }
                }
                if (r == 29993) {
                    return;
                }
                if (l > easyline) {
                    linewidth = secondwidth;
                    oldl = 65534;
                } else {
                    oldl = l;
                    if (l > lastspecialline) {
                        linewidth = secondwidth;
                    } else {
                        if (eqtb[parShapeLoc].hh.rh == 0) {
                            linewidth = firstwidth;
                        } else {
                            linewidth = mem[eqtb[parShapeLoc].hh.rh + 2 * l].ival;
                        }
                    }
                }
            }
        }
        {
            artificialdemerits = false;
            shortfall = linewidth - curactivewidth[1];
            if (shortfall > 0) {
                if (curactivewidth[3] != 0 || curactivewidth[4] != 0 || curactivewidth[5] != 0) {
                    b = 0;
                    fitclass = 2;
                } else {
                    if (shortfall > 7230584) {
                        if (curactivewidth[2] < 1663497) {
                            b = 10000;
                            fitclass = 0;
                            goto done;
                        }
                    }
                    b = badness(shortfall, curactivewidth[2]);
                    if (b > 12) {
                        if (b > 99) {
                            fitclass = 0;
                        } else {
                            fitclass = 1;
                        }
                    } else {
                        fitclass = 2;
                    }
                    done:
                    {}
                }
            } else {
                if (-shortfall > curactivewidth[6]) {
                    b = 10001;
                } else {
                    b = badness(-shortfall, curactivewidth[6]);
                }
                if (b > 12) {
                    fitclass = 3;
                } else {
                    fitclass = 2;
                }
            }
            if (b > 10000 || pi == -10000) {
                if (finalpass && minimumdemerits == 1073741823 && mem[r].hh.rh == 29993 && prevr == 29993) {
                    artificialdemerits = true;
                } else {
                    if (b > threshold) {
                        goto done2;
                    }
                }
                noderstaysactive = false;
            } else {
                prevr = r;
                if (b > threshold) {
                    goto retry;
                }
                noderstaysactive = true;
            }
            if (artificialdemerits) {
                d = 0;
            } else {
                d = eqtb[linepenaltyCode].ival + b;
                if (abs(d) >= 10000) {
                    d = 100000000;
                } else {
                    d = d * d;
                }
                if (pi != 0) {
                    if (pi > 0) {
                        d += pi * pi;
                    } else {
                        if (pi > -10000) {
                            d -= pi * pi;
                        }
                    }
                }
                if (breaktype == 1 && mem[r].hh.b0 == 1) {
                    if (curp != 0) {
                        d += eqtb[doublehyphendemeritsCode].ival;
                    } else {
                        d += eqtb[finalhyphendemeritsCode].ival;
                    }
                }
                if (abs(fitclass - mem[r].hh.b1) > 1) {
                    d += eqtb[adjdemeritsCode].ival;
                }
            }
            d += mem[r + 2].ival;
            if (d <= minimaldemerits[fitclass]) {
                minimaldemerits[fitclass] = d;
                bestplace[fitclass] = mem[r + 1].hh.rh;
                bestplline[fitclass] = l;
                if (d < minimumdemerits) {
                    minimumdemerits = d;
                }
            }
            if (noderstaysactive) {
                goto retry;
            }
            done2:
            mem[prevr].hh.rh = cast(ushort)(mem[r].hh.rh);
            freenode(r, 3);
            if (prevr == 29993) {
                r = mem[29993].hh.rh;
                if (mem[r].hh.b0 == 2) {
                    activewidth[1] += mem[r + 1].ival;
                    activewidth[2] += mem[r + 2].ival;
                    activewidth[3] += mem[r + 3].ival;
                    activewidth[4] += mem[r + 4].ival;
                    activewidth[5] += mem[r + 5].ival;
                    activewidth[6] += mem[r + 6].ival;
                    curactivewidth[1] = activewidth[1];
                    curactivewidth[2] = activewidth[2];
                    curactivewidth[3] = activewidth[3];
                    curactivewidth[4] = activewidth[4];
                    curactivewidth[5] = activewidth[5];
                    curactivewidth[6] = activewidth[6];
                    mem[29993].hh.rh = cast(ushort)(mem[r].hh.rh);
                    freenode(r, 7);
                }
            } else {
                if (mem[prevr].hh.b0 == 2) {
                    r = mem[prevr].hh.rh;
                    if (r == 29993) {
                        curactivewidth[1] -= mem[prevr + 1].ival;
                        curactivewidth[2] -= mem[prevr + 2].ival;
                        curactivewidth[3] -= mem[prevr + 3].ival;
                        curactivewidth[4] -= mem[prevr + 4].ival;
                        curactivewidth[5] -= mem[prevr + 5].ival;
                        curactivewidth[6] -= mem[prevr + 6].ival;
                        mem[prevprevr].hh.rh = cast(ushort)(29993);
                        freenode(prevr, 7);
                        prevr = prevprevr;
                    } else {
                        if (mem[r].hh.b0 == 2) {
                            curactivewidth[1] += mem[r + 1].ival;
                            curactivewidth[2] += mem[r + 2].ival;
                            curactivewidth[3] += mem[r + 3].ival;
                            curactivewidth[4] += mem[r + 4].ival;
                            curactivewidth[5] += mem[r + 5].ival;
                            curactivewidth[6] += mem[r + 6].ival;
                            mem[prevr + 1].ival += mem[r + 1].ival;
                            mem[prevr + 2].ival += mem[r + 2].ival;
                            mem[prevr + 3].ival += mem[r + 3].ival;
                            mem[prevr + 4].ival += mem[r + 4].ival;
                            mem[prevr + 5].ival += mem[r + 5].ival;
                            mem[prevr + 6].ival += mem[r + 6].ival;
                            mem[prevr].hh.rh = cast(ushort)(mem[r].hh.rh);
                            freenode(r, 7);
                        }
                    }
                }
            }
        }
    }
}
/// §877 — postlinebreak  (TeX.p:3683)
void postlinebreak(int finalwidowpenalty)
{
    int q;
    int r;
    int s;
    bool discbreak;
    bool postdiscbreak;
    int curwidth;
    int curindent;
    int t;
    int pen;
    int curline;
    q = mem[bestbet + 1].hh.rh;
    curp = 0;
    do {
        r = q;
        q = mem[q + 1].hh.lh;
        mem[r + 1].hh.lh = cast(ushort)(curp);
        curp = r;
    } while (!(q == 0));
    curline = curlist.pgfield + 1;
    do {
        q = mem[curp + 1].hh.rh;
        discbreak = false;
        postdiscbreak = false;
        if (q != 0) {
            if (mem[q].hh.b0 == 10) {
                deleteglueref(mem[(q + 1)].hh.lh);
                mem[q + 1].hh.lh = cast(ushort)(eqtb[rightskipCode].hh.rh);
                mem[q].hh.b1 = cast(ubyte)(9);
                mem[eqtb[rightskipCode].hh.rh].hh.rh = cast(ushort)(mem[eqtb[rightskipCode].hh.rh].hh.rh + 1);
                goto done;
            } else {
                if (mem[q].hh.b0 == 7) {
                    t = mem[q].hh.b1;
                    if (t == 0) {
                        r = mem[q].hh.rh;
                    } else {
                        r = q;
                        while (t > 1) {
                            r = mem[r].hh.rh;
                            t--;
                        }
                        s = mem[r].hh.rh;
                        r = mem[s].hh.rh;
                        mem[s].hh.rh = cast(ushort)(0);
                        flushnodelist(mem[q].hh.rh);
                        mem[q].hh.b1 = cast(ubyte)(0);
                    }
                    if (mem[q + 1].hh.rh != 0) {
                        s = mem[q + 1].hh.rh;
                        while (mem[s].hh.rh != 0) {
                            s = mem[s].hh.rh;
                        }
                        mem[s].hh.rh = cast(ushort)(r);
                        r = mem[q + 1].hh.rh;
                        mem[q + 1].hh.rh = cast(ushort)(0);
                        postdiscbreak = true;
                    }
                    if (mem[q + 1].hh.lh != 0) {
                        s = mem[q + 1].hh.lh;
                        mem[q].hh.rh = cast(ushort)(s);
                        while (mem[s].hh.rh != 0) {
                            s = mem[s].hh.rh;
                        }
                        mem[q + 1].hh.lh = cast(ushort)(0);
                        q = s;
                    }
                    mem[q].hh.rh = cast(ushort)(r);
                    discbreak = true;
                } else {
                    if (mem[q].hh.b0 == 9 || mem[q].hh.b0 == 11) {
                        mem[q + 1].ival = 0;
                    }
                }
            }
        } else {
            q = tempHead;
            while (mem[q].hh.rh != 0) {
                q = mem[q].hh.rh;
            }
        }
        r = newparamglue(8);
        mem[r].hh.rh = cast(ushort)(mem[q].hh.rh);
        mem[q].hh.rh = cast(ushort)(r);
        q = r;
        done:
        {}
        r = mem[q].hh.rh;
        mem[q].hh.rh = cast(ushort)(0);
        q = mem[tempHead].hh.rh;
        mem[tempHead].hh.rh = cast(ushort)(r);
        if (eqtb[leftskipCode].hh.rh != 0) {
            r = newparamglue(7);
            mem[r].hh.rh = cast(ushort)(q);
            q = r;
        }
        if (curline > lastspecialline) {
            curwidth = secondwidth;
            curindent = secondindent;
        } else {
            if (eqtb[parShapeLoc].hh.rh == 0) {
                curwidth = firstwidth;
                curindent = firstindent;
            } else {
                curwidth = mem[eqtb[parShapeLoc].hh.rh + 2 * curline].ival;
                curindent = mem[eqtb[parShapeLoc].hh.rh + 2 * curline - 1].ival;
            }
        }
        adjusttail = adjustHead;
        justbox = hpack(q, curwidth, 0);
        mem[justbox + 4].ival = curindent;
        appendtovlist(justbox);
        if (adjustHead != adjusttail) {
            mem[curlist.tailfield].hh.rh = cast(ushort)(mem[adjustHead].hh.rh);
            curlist.tailfield = adjusttail;
        }
        adjusttail = 0;
        if (curline + 1 != bestline) {
            pen = eqtb[interlinepenaltyCode].ival;
            if (curline == curlist.pgfield + 1) {
                pen += eqtb[clubpenaltyCode].ival;
            }
            if (curline + 2 == bestline) {
                pen += finalwidowpenalty;
            }
            if (discbreak) {
                pen += eqtb[brokenpenaltyCode].ival;
            }
            if (pen != 0) {
                r = newpenalty(pen);
                mem[curlist.tailfield].hh.rh = cast(ushort)(r);
                curlist.tailfield = r;
            }
        }
        curline++;
        curp = mem[curp + 1].hh.lh;
        if (curp != 0) {
            if (!postdiscbreak) {
                r = tempHead;
                while (true) {
                    q = mem[r].hh.rh;
                    if (q == mem[curp + 1].hh.rh) {
                        goto loopDone;
                    }
                    if (q >= himemmin) {
                        goto loopDone;
                    }
                    if (mem[q].hh.b0 < 9) {
                        goto loopDone;
                    }
                    if (mem[q].hh.b0 == 11) {
                        if (mem[q].hh.b1 != 1) {
                            goto loopDone;
                        }
                    }
                    r = q;
                }
                loopDone:
                if (r != tempHead) {
                    mem[r].hh.rh = cast(ushort)(0);
                    flushnodelist(mem[tempHead].hh.rh);
                    mem[tempHead].hh.rh = cast(ushort)(q);
                }
            }
        }
    } while (!(curp == 0));
    if (curline != bestline || mem[tempHead].hh.rh != 0) {
        confusion(939);
    }
    curlist.pgfield = bestline - 1;
}
/// §906 — reconstitute  (TeX.p:3737)
int reconstitute(int j, int n, int bchar, int hchar)
{
    int p;
    int t;
    fourquarters q;
    int currh;
    int testchar;
    int w;
    int k;
    hyphenpassed = 0;
    t = holdHead;
    w = 0;
    mem[holdHead].hh.rh = cast(ushort)(0);
    curl = hu[j] + 0;
    curq = t;
    if (j == 0) {
        ligaturepresent = initlig;
        p = initlist;
        if (ligaturepresent) {
            lfthit = initlft;
        }
        while (p > 0) {
            {
                mem[t].hh.rh = cast(ushort)(getavail);
                t = mem[t].hh.rh;
                mem[t].hh.b0 = cast(ubyte)(hf);
                mem[t].hh.b1 = cast(ubyte)(mem[p].hh.b1);
            }
            p = mem[p].hh.rh;
        }
    } else {
        if (curl < 256) {
            mem[t].hh.rh = cast(ushort)(getavail);
            t = mem[t].hh.rh;
            mem[t].hh.b0 = cast(ubyte)(hf);
            mem[t].hh.b1 = cast(ubyte)(curl);
        }
    }
    ligstack = 0;
    {
        if (j < n) {
            curr = hu[j + 1] + 0;
        } else {
            curr = bchar;
        }
        if ((hyf[j] & 1) != 0) {
            currh = hchar;
        } else {
            currh = 256;
        }
    }
    retry:
    if (curl == 256) {
        k = bcharlabel[hf];
        if (k == 0) {
            goto loopDone;
        } else {
            q = fontinfo[k].qqqq;
        }
    } else {
        q = fontinfo[charbase[hf] + curl].qqqq;
        if ((q.b2 - 0) % 4 != 1) {
            goto loopDone;
        }
        k = ligkernbase[hf] + q.b3;
        q = fontinfo[k].qqqq;
        if (q.b0 > 128) {
            k = ligkernbase[hf] + 256 * q.b2 + q.b3 + 32768 - 256 * 128;
            q = fontinfo[k].qqqq;
        }
    }
    if (currh < 256) {
        testchar = currh;
    } else {
        testchar = curr;
    }
    while (true) {
        if (q.b1 == testchar) {
            if (q.b0 <= 128) {
                if (currh < 256) {
                    hyphenpassed = j;
                    hchar = 256;
                    currh = 256;
                    goto retry;
                } else {
                    if (hchar < 256) {
                        if ((hyf[j] & 1) != 0) {
                            hyphenpassed = j;
                            hchar = 256;
                        }
                    }
                    if (q.b2 < 128) {
                        if (curl == 256) {
                            lfthit = true;
                        }
                        if (j == n) {
                            if (ligstack == 0) {
                                rthit = true;
                            }
                        }
                        {
                            if (interrupt != 0) {
                                pauseforinstructions();
                            }
                        }
                        switch (q.b2) {
                        case 1:
                            {
                                curl = q.b3;
                                ligaturepresent = true;
                            }
                            break;
                        case 5:
                            {
                                curl = q.b3;
                                ligaturepresent = true;
                            }
                            break;
                        case 2:
                            {
                                curr = q.b3;
                                if (ligstack > 0) {
                                    mem[ligstack].hh.b1 = cast(ubyte)(curr);
                                } else {
                                    ligstack = newligitem(curr);
                                    if (j == n) {
                                        bchar = 256;
                                    } else {
                                        p = getavail;
                                        mem[ligstack + 1].hh.rh = cast(ushort)(p);
                                        mem[p].hh.b1 = cast(ubyte)(hu[j + 1] + 0);
                                        mem[p].hh.b0 = cast(ubyte)(hf);
                                    }
                                }
                            }
                            break;
                        case 6:
                            {
                                curr = q.b3;
                                if (ligstack > 0) {
                                    mem[ligstack].hh.b1 = cast(ubyte)(curr);
                                } else {
                                    ligstack = newligitem(curr);
                                    if (j == n) {
                                        bchar = 256;
                                    } else {
                                        p = getavail;
                                        mem[ligstack + 1].hh.rh = cast(ushort)(p);
                                        mem[p].hh.b1 = cast(ubyte)(hu[j + 1] + 0);
                                        mem[p].hh.b0 = cast(ubyte)(hf);
                                    }
                                }
                            }
                            break;
                        case 3:
                            {
                                curr = q.b3;
                                p = ligstack;
                                ligstack = newligitem(curr);
                                mem[ligstack].hh.rh = cast(ushort)(p);
                            }
                            break;
                        case 7:
                            {
                                if (ligaturepresent) {
                                    p = newligature(hf, curl, mem[curq].hh.rh);
                                    if (lfthit) {
                                        mem[p].hh.b1 = cast(ubyte)(2);
                                        lfthit = false;
                                    }
                                    if (false) {
                                        if (ligstack == 0) {
                                            mem[p].hh.b1 = cast(ubyte)(mem[p].hh.b1 + 1);
                                            rthit = false;
                                        }
                                    }
                                    mem[curq].hh.rh = cast(ushort)(p);
                                    t = p;
                                    ligaturepresent = false;
                                }
                                curq = t;
                                curl = q.b3;
                                ligaturepresent = true;
                            }
                            break;
                        case 11:
                            {
                                if (ligaturepresent) {
                                    p = newligature(hf, curl, mem[curq].hh.rh);
                                    if (lfthit) {
                                        mem[p].hh.b1 = cast(ubyte)(2);
                                        lfthit = false;
                                    }
                                    if (false) {
                                        if (ligstack == 0) {
                                            mem[p].hh.b1 = cast(ubyte)(mem[p].hh.b1 + 1);
                                            rthit = false;
                                        }
                                    }
                                    mem[curq].hh.rh = cast(ushort)(p);
                                    t = p;
                                    ligaturepresent = false;
                                }
                                curq = t;
                                curl = q.b3;
                                ligaturepresent = true;
                            }
                            break;
                        default:
                            {
                                curl = q.b3;
                                ligaturepresent = true;
                                if (ligstack > 0) {
                                    if (mem[ligstack + 1].hh.rh > 0) {
                                        mem[t].hh.rh = cast(ushort)(mem[ligstack + 1].hh.rh);
                                        t = mem[t].hh.rh;
                                        j++;
                                    }
                                    p = ligstack;
                                    ligstack = mem[p].hh.rh;
                                    freenode(p, 2);
                                    if (ligstack == 0) {
                                        if (j < n) {
                                            curr = hu[j + 1] + 0;
                                        } else {
                                            curr = bchar;
                                        }
                                        if ((hyf[j] & 1) != 0) {
                                            currh = hchar;
                                        } else {
                                            currh = 256;
                                        }
                                    } else {
                                        curr = mem[ligstack].hh.b1;
                                    }
                                } else {
                                    if (j == n) {
                                        goto loopDone;
                                    } else {
                                        {
                                            mem[t].hh.rh = cast(ushort)(getavail);
                                            t = mem[t].hh.rh;
                                            mem[t].hh.b0 = cast(ubyte)(hf);
                                            mem[t].hh.b1 = cast(ubyte)(curr);
                                        }
                                        j++;
                                        {
                                            if (j < n) {
                                                curr = hu[j + 1] + 0;
                                            } else {
                                                curr = bchar;
                                            }
                                            if ((hyf[j] & 1) != 0) {
                                                currh = hchar;
                                            } else {
                                                currh = 256;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        if (q.b2 > 4) {
                            if (q.b2 != 7) {
                                goto loopDone;
                            }
                        }
                        goto retry;
                    }
                    w = fontinfo[kernbase[hf] + 256 * q.b2 + q.b3].ival;
                    goto loopDone;
                }
            }
        }
        if (q.b0 >= 128) {
            if (currh == 256) {
                goto loopDone;
            } else {
                currh = 256;
                goto retry;
            }
        }
        k = k + q.b0 + 1;
        q = fontinfo[k].qqqq;
    }
    loopDone:
    {}
    if (ligaturepresent) {
        p = newligature(hf, curl, mem[curq].hh.rh);
        if (lfthit) {
            mem[p].hh.b1 = cast(ubyte)(2);
            lfthit = false;
        }
        if (rthit) {
            if (ligstack == 0) {
                mem[p].hh.b1 = cast(ubyte)(mem[p].hh.b1 + 1);
                rthit = false;
            }
        }
        mem[curq].hh.rh = cast(ushort)(p);
        t = p;
        ligaturepresent = false;
    }
    if (w != 0) {
        mem[t].hh.rh = cast(ushort)(newkern(w));
        t = mem[t].hh.rh;
        w = 0;
    }
    if (ligstack > 0) {
        curq = t;
        curl = mem[ligstack].hh.b1;
        ligaturepresent = true;
        {
            if (mem[ligstack + 1].hh.rh > 0) {
                mem[t].hh.rh = cast(ushort)(mem[ligstack + 1].hh.rh);
                t = mem[t].hh.rh;
                j++;
            }
            p = ligstack;
            ligstack = mem[p].hh.rh;
            freenode(p, 2);
            if (ligstack == 0) {
                if (j < n) {
                    curr = hu[j + 1] + 0;
                } else {
                    curr = bchar;
                }
                if ((hyf[j] & 1) != 0) {
                    currh = hchar;
                } else {
                    currh = 256;
                }
            } else {
                curr = mem[ligstack].hh.b1;
            }
        }
        goto retry;
    }
    return j;
}
/// §910 — hyphenate  (TeX.p:3804)
void hyphenate()
{
    int i;
    int j;
    int l;
    int q;
    int r;
    int s;
    int bchar;
    int majortail;
    int minortail;
    int c;
    int cloc;
    int rcount;
    int hyfnode;
    int z;
    int v;
    int h;
    int k;
    int u;
    for (j = 0; j <= hn; j++) {
        hyf[j] = 0;
    }
    h = hc[1];
    hn++;
    hc[hn] = curlang;
    for (j = 2; j <= hn; j++) {
        h = (h + h + hc[j]) % 307;
    }
    while (true) {
        k = hyphword[h];
        if (k == 0) {
            goto loopDone;
        }
        if (strstart[k + 1] - strstart[k] < hn) {
            goto loopDone;
        }
        if (strstart[k + 1] - strstart[k] == hn) {
            j = 1;
            u = strstart[k];
            do {
                if (strpool[u] < hc[j]) {
                    goto loopDone;
                }
                if (strpool[u] > hc[j]) {
                    goto done;
                }
                j++;
                u++;
            } while (!(j > hn));
            s = hyphlist[h];
            while (s != 0) {
                hyf[mem[s].hh.lh] = 1;
                s = mem[s].hh.rh;
            }
            hn--;
            goto loopDone2;
        }
        done:
        {}
        if (h > 0) {
            h--;
        } else {
            h = 307;
        }
    }
    loopDone:
    hn--;
    if (trie[curlang + 1].b1 != curlang + 0) {
        return;
    }
    hc[0] = 0;
    hc[hn + 1] = 0;
    hc[hn + 2] = 256;
    for (j = 0; j <= hn - rhyf + 1; j++) {
        z = trie[curlang + 1].rh + hc[j];
        l = j;
        while (hc[l] == trie[z].b1 - 0) {
            if (trie[z].b0 != 0) {
                v = trie[z].b0;
                do {
                    v += opstart[curlang];
                    i = l - hyfdistance[v];
                    if (hyfnum[v] > hyf[i]) {
                        hyf[i] = hyfnum[v];
                    }
                    v = hyfnext[v];
                } while (!(v == 0));
            }
            l++;
            z = trie[z].rh + hc[l];
        }
    }
    loopDone2:
    for (j = 0; j <= lhyf - 1; j++) {
        hyf[j] = 0;
    }
    for (j = 0; j <= rhyf - 1; j++) {
        hyf[hn - j] = 0;
    }
    for (j = lhyf; j <= hn - rhyf; j++) {
        if ((hyf[j] & 1) != 0) {
            goto done2;
        }
    }
    return;
    done2:
    {}
    q = mem[hb].hh.rh;
    mem[hb].hh.rh = cast(ushort)(0);
    r = mem[ha].hh.rh;
    mem[ha].hh.rh = cast(ushort)(0);
    bchar = hyfbchar;
    if (ha >= himemmin) {
        if (mem[ha].hh.b0 != hf) {
            goto done3;
        } else {
            initlist = ha;
            initlig = false;
            hu[0] = mem[ha].hh.b1 - 0;
        }
    } else {
        if (mem[ha].hh.b0 == 6) {
            if (mem[ha + 1].hh.b0 != hf) {
                goto done3;
            } else {
                initlist = mem[ha + 1].hh.rh;
                initlig = true;
                initlft = mem[ha].hh.b1 > 1;
                hu[0] = mem[ha + 1].hh.b1 - 0;
                if (initlist == 0) {
                    if (initlft) {
                        hu[0] = 256;
                        initlig = false;
                    }
                }
                freenode(ha, 2);
            }
        } else {
            if (!(r >= himemmin)) {
                if (mem[r].hh.b0 == 6) {
                    if (mem[r].hh.b1 > 1) {
                        goto done3;
                    }
                }
            }
            j = 1;
            s = ha;
            initlist = 0;
            goto done4;
        }
    }
    s = curp;
    while (mem[s].hh.rh != ha) {
        s = mem[s].hh.rh;
    }
    j = 0;
    goto done4;
    done3:
    s = ha;
    j = 0;
    hu[0] = 256;
    initlig = false;
    initlist = 0;
    done4:
    flushnodelist(r);
    do {
        l = j;
        j = reconstitute(j, hn, bchar, hyfchar + 0) + 1;
        if (hyphenpassed == 0) {
            mem[s].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
            while (mem[s].hh.rh > 0) {
                s = mem[s].hh.rh;
            }
            if ((hyf[j - 1] & 1) != 0) {
                l = j;
                hyphenpassed = j - 1;
                mem[holdHead].hh.rh = cast(ushort)(0);
            }
        }
        if (hyphenpassed > 0) {
            do {
                r = getnode(2);
                mem[r].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
                mem[r].hh.b0 = cast(ubyte)(7);
                majortail = r;
                rcount = 0;
                while (mem[majortail].hh.rh > 0) {
                    majortail = mem[majortail].hh.rh;
                    rcount++;
                }
                i = hyphenpassed;
                hyf[i] = 0;
                minortail = 0;
                mem[r + 1].hh.lh = cast(ushort)(0);
                hyfnode = newcharacter(hf, hyfchar);
                if (hyfnode != 0) {
                    i++;
                    c = hu[i];
                    hu[i] = hyfchar;
                    {
                        mem[hyfnode].hh.rh = cast(ushort)(avail);
                        avail = hyfnode;
                    }
                }
                while (l <= i) {
                    l = reconstitute(l, i, fontbchar[hf], 256) + 1;
                    if (mem[holdHead].hh.rh > 0) {
                        if (minortail == 0) {
                            mem[r + 1].hh.lh = cast(ushort)(mem[holdHead].hh.rh);
                        } else {
                            mem[minortail].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
                        }
                        minortail = mem[holdHead].hh.rh;
                        while (mem[minortail].hh.rh > 0) {
                            minortail = mem[minortail].hh.rh;
                        }
                    }
                }
                if (hyfnode != 0) {
                    hu[i] = c;
                    l = i;
                    i--;
                }
                minortail = 0;
                mem[r + 1].hh.rh = cast(ushort)(0);
                cloc = 0;
                if (bcharlabel[hf] != 0) {
                    l--;
                    c = hu[l];
                    cloc = l;
                    hu[l] = 256;
                }
                while (l < j) {
                    do {
                        l = reconstitute(l, hn, bchar, 256) + 1;
                        if (cloc > 0) {
                            hu[cloc] = c;
                            cloc = 0;
                        }
                        if (mem[holdHead].hh.rh > 0) {
                            if (minortail == 0) {
                                mem[r + 1].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
                            } else {
                                mem[minortail].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
                            }
                            minortail = mem[holdHead].hh.rh;
                            while (mem[minortail].hh.rh > 0) {
                                minortail = mem[minortail].hh.rh;
                            }
                        }
                    } while (!(l >= j));
                    while (l > j) {
                        j = reconstitute(j, hn, bchar, 256) + 1;
                        mem[majortail].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
                        while (mem[majortail].hh.rh > 0) {
                            majortail = mem[majortail].hh.rh;
                            rcount++;
                        }
                    }
                }
                if (rcount > 127) {
                    mem[s].hh.rh = cast(ushort)(mem[r].hh.rh);
                    mem[r].hh.rh = cast(ushort)(0);
                    flushnodelist(r);
                } else {
                    mem[s].hh.rh = cast(ushort)(r);
                    mem[r].hh.b1 = cast(ubyte)(rcount);
                }
                s = majortail;
                hyphenpassed = j - 1;
                mem[holdHead].hh.rh = cast(ushort)(0);
            } while (!(!((hyf[j - 1] & 1) != 0)));
        }
    } while (!(j > hn));
    mem[s].hh.rh = cast(ushort)(q);
    flushlist(initlist);
}
/// §944 — newtrieop  (TeX.p:3875)
int newtrieop(int d, int n, int v)
{
    int op;
    int h;
    int u;
    int l;
    h = abs(n + 313 * d + 361 * v + 1009 * curlang) % (trieopsize + trieopsize) - trieopsize;
    while (true) {
        l = trieophash[h + trieopsize];
        if (l == 0) {
            if (trieopptr == trieopsize) {
                overflow(949, trieopsize);
            }
            u = trieused[curlang];
            if (u == 255) {
                overflow(950, 255);
            }
            trieopptr++;
            u++;
            trieused[curlang] = u;
            hyfdistance[trieopptr] = d;
            hyfnum[trieopptr] = n;
            hyfnext[trieopptr] = v;
            trieoplang[trieopptr] = curlang;
            trieophash[h + trieopsize] = trieopptr;
            trieopval[trieopptr] = u;
            op = u;
            goto loopDone;
        }
        if (hyfdistance[l] == d && hyfnum[l] == n && hyfnext[l] == v && trieoplang[l] == curlang) {
            op = trieopval[l];
            goto loopDone;
        }
        if (h > -trieopsize) {
            h--;
        } else {
            h = trieopsize;
        }
    }
    loopDone:
    {}
    return op;
}
/// §948 — trienode  (TeX.p:3889)
int trienode(int p)
{
    int node;
    int h;
    int q;
    h = abs(triec[p] + 1009 * trieo[p] + 2718 * triel[p] + 3142 * trier[p]) % triesize;
    while (true) {
        q = triehash[h];
        if (q == 0) {
            triehash[h] = p;
            node = p;
            goto loopDone;
        }
        if (triec[q] == triec[p] && trieo[q] == trieo[p] && triel[q] == triel[p] && trier[q] == trier[p]) {
            node = q;
            goto loopDone;
        }
        if (h > 0) {
            h--;
        } else {
            h = triesize;
        }
    }
    loopDone:
    {}
    return node;
}
/// §949 — compresstrie  (TeX.p:3897)
int compresstrie(int p)
{
    int root;
    if (p == 0) {
        root = 0;
    } else {
        triel[p] = compresstrie(triel[p]);
        trier[p] = compresstrie(trier[p]);
        root = trienode(p);
    }
    return root;
}
/// §953 — firstfit  (TeX.p:3900)
void firstfit(int p)
{
    int h;
    int z;
    int q;
    int c;
    int l;
    int r;
    int ll;
    c = triec[p];
    z = triemin[c];
    while (true) {
        h = z - c;
        if (triemax < h + 256) {
            if (triesize <= h + 256) {
                overflow(951, triesize);
            }
            do {
                triemax++;
                trietaken[triemax] = false;
                trie[triemax].rh = cast(ushort)(triemax + 1);
                trie[triemax].lh = cast(ushort)(triemax - 1);
            } while (!(triemax == h + 256));
        }
        if (trietaken[h]) {
            goto done;
        }
        q = trier[p];
        while (q > 0) {
            if (trie[h + triec[q]].rh == 0) {
                goto done;
            }
            q = trier[q];
        }
        goto loopDone;
        done:
        z = trie[z].rh;
    }
    loopDone:
    trietaken[h] = true;
    triehash[p] = h;
    q = p;
    do {
        z = h + triec[q];
        l = trie[z].lh;
        r = trie[z].rh;
        trie[r].lh = cast(ushort)(l);
        trie[l].rh = cast(ushort)(r);
        trie[z].rh = cast(ushort)(0);
        if (l < 256) {
            if (z < 256) {
                ll = z;
            } else {
                ll = 256;
            }
            do {
                triemin[l] = r;
                l++;
            } while (!(l == ll));
        }
        q = trier[q];
    } while (!(q == 0));
}
/// §957 — triepack  (TeX.p:3915)
void triepack(int p)
{
    int q;
    do {
        q = triel[p];
        if (q > 0 && triehash[q] == 0) {
            firstfit(q);
            triepack(q);
        }
        p = trier[p];
    } while (!(p == 0));
}
/// §959 — triefix  (TeX.p:3918)
void triefix(int p)
{
    int q;
    int c;
    int z;
    z = triehash[p];
    do {
        q = triel[p];
        c = triec[p];
        trie[z + c].rh = cast(ushort)(triehash[q]);
        trie[z + c].b1 = cast(ubyte)(c + 0);
        trie[z + c].b0 = cast(ubyte)(trieo[p]);
        if (q > 0) {
            triefix(q);
        }
        p = trier[p];
    } while (!(p == 0));
}
/// §960 — newpatterns  (TeX.p:3922)
void newpatterns()
{
    int k;
    int l;
    bool digitsensed;
    int v;
    int p;
    int q;
    bool firstchild;
    int c;
    if (trienotready) {
        if (eqtb[languageCode].ival <= 0) {
            curlang = 0;
        } else {
            if (eqtb[languageCode].ival > 255) {
                curlang = 0;
            } else {
                curlang = eqtb[languageCode].ival;
            }
        }
        scanleftbrace();
        k = 0;
        hyf[0] = 0;
        digitsensed = false;
        while (true) {
            getxtoken();
            switch (curcmd) {
            case 11:
                if (digitsensed || curchr < 48 || curchr > 57) {
                    if (curchr == 46) {
                        curchr = 0;
                    } else {
                        curchr = eqtb[lcCodeBase + curchr].hh.rh;
                        if (curchr == 0) {
                            {
                                if (interaction == 3) {
                                    {}
                                }
                                printnl(262);
                                print(957);
                            }
                            {
                                helpptr = 1;
                                helpline[0] = 956;
                            }
                            error();
                        }
                    }
                    if (k < 63) {
                        k++;
                        hc[k] = curchr;
                        hyf[k] = 0;
                        digitsensed = false;
                    }
                } else {
                    if (k < 63) {
                        hyf[k] = curchr - 48;
                        digitsensed = true;
                    }
                }
                break;
            case 12:
                if (digitsensed || curchr < 48 || curchr > 57) {
                    if (curchr == 46) {
                        curchr = 0;
                    } else {
                        curchr = eqtb[lcCodeBase + curchr].hh.rh;
                        if (curchr == 0) {
                            {
                                if (interaction == 3) {
                                    {}
                                }
                                printnl(262);
                                print(957);
                            }
                            {
                                helpptr = 1;
                                helpline[0] = 956;
                            }
                            error();
                        }
                    }
                    if (k < 63) {
                        k++;
                        hc[k] = curchr;
                        hyf[k] = 0;
                        digitsensed = false;
                    }
                } else {
                    if (k < 63) {
                        hyf[k] = curchr - 48;
                        digitsensed = true;
                    }
                }
                break;
            case 10:
                {
                    if (k > 0) {
                        if (hc[1] == 0) {
                            hyf[0] = 0;
                        }
                        if (hc[k] == 0) {
                            hyf[k] = 0;
                        }
                        l = k;
                        v = 0;
                        while (true) {
                            if (hyf[l] != 0) {
                                v = newtrieop(k - l, hyf[l], v);
                            }
                            if (l > 0) {
                                l--;
                            } else {
                                goto loopDone;
                            }
                        }
                        loopDone:
                        {}
                        q = 0;
                        hc[0] = curlang;
                        while (l <= k) {
                            c = hc[l];
                            l++;
                            p = triel[q];
                            firstchild = true;
                            while (p > 0 && c > triec[p]) {
                                q = p;
                                p = trier[q];
                                firstchild = false;
                            }
                            if (p == 0 || c < triec[p]) {
                                if (trieptr == triesize) {
                                    overflow(951, triesize);
                                }
                                trieptr++;
                                trier[trieptr] = p;
                                p = trieptr;
                                triel[p] = 0;
                                if (firstchild) {
                                    triel[q] = p;
                                } else {
                                    trier[q] = p;
                                }
                                triec[p] = c;
                                trieo[p] = 0;
                            }
                            q = p;
                        }
                        if (trieo[q] != 0) {
                            {
                                if (interaction == 3) {
                                    {}
                                }
                                printnl(262);
                                print(958);
                            }
                            {
                                helpptr = 1;
                                helpline[0] = 956;
                            }
                            error();
                        }
                        trieo[q] = v;
                    }
                    if (curcmd == 2) {
                        goto loopDone3;
                    }
                    k = 0;
                    hyf[0] = 0;
                    digitsensed = false;
                }
                break;
            case 2:
                {
                    if (k > 0) {
                        if (hc[1] == 0) {
                            hyf[0] = 0;
                        }
                        if (hc[k] == 0) {
                            hyf[k] = 0;
                        }
                        l = k;
                        v = 0;
                        while (true) {
                            if (hyf[l] != 0) {
                                v = newtrieop(k - l, hyf[l], v);
                            }
                            if (l > 0) {
                                l--;
                            } else {
                                goto loopDone2;
                            }
                        }
                        loopDone2:
                        {}
                        q = 0;
                        hc[0] = curlang;
                        while (l <= k) {
                            c = hc[l];
                            l++;
                            p = triel[q];
                            firstchild = true;
                            while (p > 0 && c > triec[p]) {
                                q = p;
                                p = trier[q];
                                firstchild = false;
                            }
                            if (p == 0 || c < triec[p]) {
                                if (trieptr == triesize) {
                                    overflow(951, triesize);
                                }
                                trieptr++;
                                trier[trieptr] = p;
                                p = trieptr;
                                triel[p] = 0;
                                if (firstchild) {
                                    triel[q] = p;
                                } else {
                                    trier[q] = p;
                                }
                                triec[p] = c;
                                trieo[p] = 0;
                            }
                            q = p;
                        }
                        if (trieo[q] != 0) {
                            {
                                if (interaction == 3) {
                                    {}
                                }
                                printnl(262);
                                print(958);
                            }
                            {
                                helpptr = 1;
                                helpline[0] = 956;
                            }
                            error();
                        }
                        trieo[q] = v;
                    }
                    if (curcmd == 2) {
                        goto loopDone3;
                    }
                    k = 0;
                    hyf[0] = 0;
                    digitsensed = false;
                }
                break;
            default:
                {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(955);
                    }
                    printesc(953);
                    {
                        helpptr = 1;
                        helpline[0] = 956;
                    }
                    error();
                }
            }
        }
        loopDone3:
        {}
    } else {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(952);
        }
        printesc(953);
        {
            helpptr = 1;
            helpline[0] = 954;
        }
        error();
        mem[29988].hh.rh = cast(ushort)(scantoks(false, false));
        flushlist(defref);
    }
}
/// §966 — inittrie  (TeX.p:3956)
void inittrie()
{
    int p;
    int j;
    int k;
    int t;
    int r;
    int s;
    twohalves h;
    opstart[0] = 0;
    for (j = 1; j <= 255; j++) {
        opstart[j] = opstart[j - 1] + trieused[j - 1] - 0;
    }
    for (j = 1; j <= trieopptr; j++) {
        trieophash[j + trieopsize] = opstart[trieoplang[j]] + trieopval[j];
    }
    for (j = 1; j <= trieopptr; j++) {
        while (trieophash[j + trieopsize] > j) {
            k = trieophash[j + trieopsize];
            t = hyfdistance[k];
            hyfdistance[k] = hyfdistance[j];
            hyfdistance[j] = t;
            t = hyfnum[k];
            hyfnum[k] = hyfnum[j];
            hyfnum[j] = t;
            t = hyfnext[k];
            hyfnext[k] = hyfnext[j];
            hyfnext[j] = t;
            trieophash[j + trieopsize] = trieophash[k + trieopsize];
            trieophash[k + trieopsize] = k;
        }
    }
    for (p = 0; p <= triesize; p++) {
        triehash[p] = 0;
    }
    triel[0] = compresstrie(triel[0]);
    for (p = 0; p <= trieptr; p++) {
        triehash[p] = 0;
    }
    for (p = 0; p <= 255; p++) {
        triemin[p] = p + 1;
    }
    trie[0].rh = cast(ushort)(1);
    triemax = 0;
    if (triel[0] != 0) {
        firstfit(triel[0]);
        triepack(triel[0]);
    }
    h.rh = cast(ushort)(0);
    h.b0 = cast(ubyte)(0);
    h.b1 = cast(ubyte)(0);
    if (triel[0] == 0) {
        for (r = 0; r <= 256; r++) {
            trie[r] = h;
        }
        triemax = 256;
    } else {
        triefix(triel[0]);
        r = 0;
        do {
            s = trie[r].rh;
            trie[r] = h;
            r = s;
        } while (!(r > triemax));
    }
    trie[0].b1 = cast(ubyte)(63);
    trienotready = false;
}
/// §958 — linebreak  (TeX.p:3973)
void linebreak(int finalwidowpenalty)
{
    bool autobreaking;
    int prevp;
    int q;
    int r;
    int s;
    int prevs;
    int f;
    int j;
    int c;
    packbeginline = curlist.mlfield;
    mem[tempHead].hh.rh = cast(ushort)(mem[curlist.headfield].hh.rh);
    if (curlist.tailfield >= himemmin) {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(10000));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    } else {
        if (mem[curlist.tailfield].hh.b0 != 10) {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(10000));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        } else {
            mem[curlist.tailfield].hh.b0 = cast(ubyte)(12);
            deleteglueref(mem[(curlist.tailfield + 1)].hh.lh);
            flushnodelist(mem[(curlist.tailfield + 1)].hh.rh);
            mem[curlist.tailfield + 1].ival = 10000;
        }
    }
    mem[curlist.tailfield].hh.rh = cast(ushort)(newparamglue(14));
    initcurlang = curlist.pgfield % 65536;
    initlhyf = curlist.pgfield / 4194304;
    initrhyf = curlist.pgfield / 65536 % 64;
    popnest();
    noshrinkerroryet = true;
    if (mem[eqtb[leftskipCode].hh.rh].hh.b1 != 0 && mem[eqtb[leftskipCode].hh.rh + 3].ival != 0) {
        eqtb[leftskipCode].hh.rh = cast(ushort)(finiteshrink(eqtb[leftskipCode].hh.rh));
    }
    if (mem[eqtb[rightskipCode].hh.rh].hh.b1 != 0 && mem[eqtb[rightskipCode].hh.rh + 3].ival != 0) {
        eqtb[rightskipCode].hh.rh = cast(ushort)(finiteshrink(eqtb[rightskipCode].hh.rh));
    }
    q = eqtb[leftskipCode].hh.rh;
    r = eqtb[rightskipCode].hh.rh;
    background[1] = mem[q + 1].ival + mem[r + 1].ival;
    background[2] = 0;
    background[3] = 0;
    background[4] = 0;
    background[5] = 0;
    background[2 + mem[q].hh.b0] = mem[q + 2].ival;
    background[2 + mem[r].hh.b0] += mem[r + 2].ival;
    background[6] = mem[q + 3].ival + mem[r + 3].ival;
    minimumdemerits = 1073741823;
    minimaldemerits[3] = 1073741823;
    minimaldemerits[2] = 1073741823;
    minimaldemerits[1] = 1073741823;
    minimaldemerits[0] = 1073741823;
    if (eqtb[parShapeLoc].hh.rh == 0) {
        if (eqtb[hangindentCode].ival == 0) {
            lastspecialline = 0;
            secondwidth = eqtb[hsizeCode].ival;
            secondindent = 0;
        } else {
            lastspecialline = abs(eqtb[hangafterCode].ival);
            if (eqtb[hangafterCode].ival < 0) {
                firstwidth = eqtb[hsizeCode].ival - abs(eqtb[hangindentCode].ival);
                if (eqtb[hangindentCode].ival >= 0) {
                    firstindent = eqtb[hangindentCode].ival;
                } else {
                    firstindent = 0;
                }
                secondwidth = eqtb[hsizeCode].ival;
                secondindent = 0;
            } else {
                firstwidth = eqtb[hsizeCode].ival;
                firstindent = 0;
                secondwidth = eqtb[hsizeCode].ival - abs(eqtb[hangindentCode].ival);
                if (eqtb[hangindentCode].ival >= 0) {
                    secondindent = eqtb[hangindentCode].ival;
                } else {
                    secondindent = 0;
                }
            }
        }
    } else {
        lastspecialline = mem[eqtb[parShapeLoc].hh.rh].hh.lh - 1;
        secondwidth = mem[eqtb[parShapeLoc].hh.rh + 2 * (lastspecialline + 1)].ival;
        secondindent = mem[eqtb[parShapeLoc].hh.rh + 2 * lastspecialline + 1].ival;
    }
    if (eqtb[loosenessCode].ival == 0) {
        easyline = lastspecialline;
    } else {
        easyline = 65535;
    }
    threshold = eqtb[pretoleranceCode].ival;
    if (threshold >= 0) {
        secondpass = false;
        finalpass = false;
    } else {
        threshold = eqtb[toleranceCode].ival;
        secondpass = true;
        finalpass = eqtb[emergencystretchCode].ival <= 0;
    }
    while (true) {
        if (threshold > 10000) {
            threshold = 10000;
        }
        if (secondpass) {
            if (trienotready) {
                inittrie();
            }
            curlang = initcurlang;
            lhyf = initlhyf;
            rhyf = initrhyf;
        }
        q = getnode(3);
        mem[q].hh.b0 = cast(ubyte)(0);
        mem[q].hh.b1 = cast(ubyte)(2);
        mem[q].hh.rh = cast(ushort)(29993);
        mem[q + 1].hh.rh = cast(ushort)(0);
        mem[q + 1].hh.lh = cast(ushort)(curlist.pgfield + 1);
        mem[q + 2].ival = 0;
        mem[29993].hh.rh = cast(ushort)(q);
        activewidth[1] = background[1];
        activewidth[2] = background[2];
        activewidth[3] = background[3];
        activewidth[4] = background[4];
        activewidth[5] = background[5];
        activewidth[6] = background[6];
        passive = 0;
        printednode = tempHead;
        passnumber = 0;
        fontinshortdisplay = 0;
        curp = mem[tempHead].hh.rh;
        autobreaking = true;
        prevp = curp;
        while (curp != 0 && mem[29993].hh.rh != 29993) {
            if (curp >= himemmin) {
                prevp = curp;
                do {
                    f = mem[curp].hh.b0;
                    activewidth[1] += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[curp].hh.b1].qqqq.b0].ival;
                    curp = mem[curp].hh.rh;
                } while (!(!(curp >= himemmin)));
            }
            switch (mem[curp].hh.b0) {
            case 0:
                activewidth[1] += mem[curp + 1].ival;
                break;
            case 1:
                activewidth[1] += mem[curp + 1].ival;
                break;
            case 2:
                activewidth[1] += mem[curp + 1].ival;
                break;
            case 8:
                if (mem[curp].hh.b1 == 4) {
                    curlang = mem[curp + 1].hh.rh;
                    lhyf = mem[curp + 1].hh.b0;
                    rhyf = mem[curp + 1].hh.b1;
                }
                break;
            case 10:
                {
                    if (autobreaking) {
                        if (prevp >= himemmin) {
                            trybreak(0, 0);
                        } else {
                            if (mem[prevp].hh.b0 < 9) {
                                trybreak(0, 0);
                            } else {
                                if (mem[prevp].hh.b0 == 11 && mem[prevp].hh.b1 != 1) {
                                    trybreak(0, 0);
                                }
                            }
                        }
                    }
                    if (mem[mem[curp + 1].hh.lh].hh.b1 != 0 && mem[mem[curp + 1].hh.lh + 3].ival != 0) {
                        mem[curp + 1].hh.lh = cast(ushort)(finiteshrink(mem[curp + 1].hh.lh));
                    }
                    q = mem[curp + 1].hh.lh;
                    activewidth[1] += mem[q + 1].ival;
                    activewidth[2 + mem[q].hh.b0] += mem[q + 2].ival;
                    activewidth[6] += mem[q + 3].ival;
                    if (secondpass && autobreaking) {
                        prevs = curp;
                        s = mem[prevs].hh.rh;
                        if (s != 0) {
                            while (true) {
                                if (s >= himemmin) {
                                    c = mem[s].hh.b1 - 0;
                                    hf = mem[s].hh.b0;
                                } else {
                                    if (mem[s].hh.b0 == 6) {
                                        if (mem[s + 1].hh.rh == 0) {
                                            goto done;
                                        } else {
                                            q = mem[s + 1].hh.rh;
                                            c = mem[q].hh.b1 - 0;
                                            hf = mem[q].hh.b0;
                                        }
                                    } else {
                                        if (mem[s].hh.b0 == 11 && mem[s].hh.b1 == 0) {
                                            goto done;
                                        } else {
                                            if (mem[s].hh.b0 == 8) {
                                                if (mem[s].hh.b1 == 4) {
                                                    curlang = mem[s + 1].hh.rh;
                                                    lhyf = mem[s + 1].hh.b0;
                                                    rhyf = mem[s + 1].hh.b1;
                                                }
                                                goto done;
                                            } else {
                                                goto done2;
                                            }
                                        }
                                    }
                                }
                                if (eqtb[lcCodeBase + c].hh.rh != 0) {
                                    if (eqtb[lcCodeBase + c].hh.rh == c || eqtb[uchyphCode].ival > 0) {
                                        goto loopDone;
                                    } else {
                                        goto done2;
                                    }
                                }
                                done:
                                prevs = s;
                                s = mem[prevs].hh.rh;
                            }
                            loopDone:
                            hyfchar = hyphenchar[hf];
                            if (hyfchar < 0) {
                                goto done2;
                            }
                            if (hyfchar > 255) {
                                goto done2;
                            }
                            ha = prevs;
                            if (lhyf + rhyf > 63) {
                                goto done2;
                            }
                            hn = 0;
                            while (true) {
                                if (s >= himemmin) {
                                    if (mem[s].hh.b0 != hf) {
                                        goto loopDone2;
                                    }
                                    hyfbchar = mem[s].hh.b1;
                                    c = hyfbchar - 0;
                                    if (eqtb[lcCodeBase + c].hh.rh == 0) {
                                        goto loopDone2;
                                    }
                                    if (hn == 63) {
                                        goto loopDone2;
                                    }
                                    hb = s;
                                    hn++;
                                    hu[hn] = c;
                                    hc[hn] = eqtb[lcCodeBase + c].hh.rh;
                                    hyfbchar = 256;
                                } else {
                                    if (mem[s].hh.b0 == 6) {
                                        if (mem[s + 1].hh.b0 != hf) {
                                            goto loopDone2;
                                        }
                                        j = hn;
                                        q = mem[s + 1].hh.rh;
                                        if (q > 0) {
                                            hyfbchar = mem[q].hh.b1;
                                        }
                                        while (q > 0) {
                                            c = mem[q].hh.b1 - 0;
                                            if (eqtb[lcCodeBase + c].hh.rh == 0) {
                                                goto loopDone2;
                                            }
                                            if (j == 63) {
                                                goto loopDone2;
                                            }
                                            j++;
                                            hu[j] = c;
                                            hc[j] = eqtb[lcCodeBase + c].hh.rh;
                                            q = mem[q].hh.rh;
                                        }
                                        hb = s;
                                        hn = j;
                                        if ((mem[s].hh.b1 & 1) != 0) {
                                            hyfbchar = fontbchar[hf];
                                        } else {
                                            hyfbchar = 256;
                                        }
                                    } else {
                                        if (mem[s].hh.b0 == 11 && mem[s].hh.b1 == 0) {
                                            hb = s;
                                            hyfbchar = fontbchar[hf];
                                        } else {
                                            goto loopDone2;
                                        }
                                    }
                                }
                                s = mem[s].hh.rh;
                            }
                            loopDone2:
                            {}
                            if (hn < lhyf + rhyf) {
                                goto done2;
                            }
                            while (true) {
                                if (!(s >= himemmin)) {
                                    switch (mem[s].hh.b0) {
                                    case 6:
                                        {}
                                        break;
                                    case 11:
                                        if (mem[s].hh.b1 != 0) {
                                            goto loopDone3;
                                        }
                                        break;
                                    case 8:
                                        goto loopDone3;
                                        break;
                                    case 10:
                                        goto loopDone3;
                                        break;
                                    case 12:
                                        goto loopDone3;
                                        break;
                                    case 3:
                                        goto loopDone3;
                                        break;
                                    case 5:
                                        goto loopDone3;
                                        break;
                                    case 4:
                                        goto loopDone3;
                                        break;
                                    default:
                                        goto done2;
                                    }
                                }
                                s = mem[s].hh.rh;
                            }
                            loopDone3:
                            {}
                            hyphenate();
                        }
                        done2:
                        {}
                    }
                }
                break;
            case 11:
                if (mem[curp].hh.b1 == 1) {
                    if (!(mem[curp].hh.rh >= himemmin) && autobreaking) {
                        if (mem[mem[curp].hh.rh].hh.b0 == 10) {
                            trybreak(0, 0);
                        }
                    }
                    activewidth[1] += mem[curp + 1].ival;
                } else {
                    activewidth[1] += mem[curp + 1].ival;
                }
                break;
            case 6:
                {
                    f = mem[curp + 1].hh.b0;
                    activewidth[1] += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[curp + 1].hh.b1].qqqq.b0].ival;
                }
                break;
            case 7:
                {
                    s = mem[curp + 1].hh.lh;
                    discwidth = 0;
                    if (s == 0) {
                        trybreak(eqtb[exhyphenpenaltyCode].ival, 1);
                    } else {
                        do {
                            if (s >= himemmin) {
                                f = mem[s].hh.b0;
                                discwidth += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[s].hh.b1].qqqq.b0].ival;
                            } else {
                                switch (mem[s].hh.b0) {
                                case 6:
                                    {
                                        f = mem[s + 1].hh.b0;
                                        discwidth += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[s + 1].hh.b1].qqqq.b0].ival;
                                    }
                                    break;
                                case 0:
                                    discwidth += mem[s + 1].ival;
                                    break;
                                case 1:
                                    discwidth += mem[s + 1].ival;
                                    break;
                                case 2:
                                    discwidth += mem[s + 1].ival;
                                    break;
                                case 11:
                                    discwidth += mem[s + 1].ival;
                                    break;
                                default:
                                    confusion(937);
                                }
                            }
                            s = mem[s].hh.rh;
                        } while (!(s == 0));
                        activewidth[1] += discwidth;
                        trybreak(eqtb[hyphenpenaltyCode].ival, 1);
                        activewidth[1] -= discwidth;
                    }
                    r = mem[curp].hh.b1;
                    s = mem[curp].hh.rh;
                    while (r > 0) {
                        if (s >= himemmin) {
                            f = mem[s].hh.b0;
                            activewidth[1] += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[s].hh.b1].qqqq.b0].ival;
                        } else {
                            switch (mem[s].hh.b0) {
                            case 6:
                                {
                                    f = mem[s + 1].hh.b0;
                                    activewidth[1] += fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[s + 1].hh.b1].qqqq.b0].ival;
                                }
                                break;
                            case 0:
                                activewidth[1] += mem[s + 1].ival;
                                break;
                            case 1:
                                activewidth[1] += mem[s + 1].ival;
                                break;
                            case 2:
                                activewidth[1] += mem[s + 1].ival;
                                break;
                            case 11:
                                activewidth[1] += mem[s + 1].ival;
                                break;
                            default:
                                confusion(938);
                            }
                        }
                        r--;
                        s = mem[s].hh.rh;
                    }
                    prevp = curp;
                    curp = s;
                    goto done3;
                }
                break;
            case 9:
                {
                    autobreaking = mem[curp].hh.b1 == 1;
                    {
                        if (!(mem[curp].hh.rh >= himemmin) && autobreaking) {
                            if (mem[mem[curp].hh.rh].hh.b0 == 10) {
                                trybreak(0, 0);
                            }
                        }
                        activewidth[1] += mem[curp + 1].ival;
                    }
                }
                break;
            case 12:
                trybreak(mem[(curp + 1)].ival, 0);
                break;
            case 4:
                {}
                break;
            case 3:
                {}
                break;
            case 5:
                {}
                break;
            default:
                confusion(936);
            }
            prevp = curp;
            curp = mem[curp].hh.rh;
            done3:
            {}
        }
        if (curp == 0) {
            trybreak((-10000), 1);
            if (mem[29993].hh.rh != 29993) {
                r = mem[29993].hh.rh;
                fewestdemerits = 1073741823;
                do {
                    if (mem[r].hh.b0 != 2) {
                        if (mem[r + 2].ival < fewestdemerits) {
                            fewestdemerits = mem[r + 2].ival;
                            bestbet = r;
                        }
                    }
                    r = mem[r].hh.rh;
                } while (!(r == 29993));
                bestline = mem[bestbet + 1].hh.lh;
                if (eqtb[loosenessCode].ival == 0) {
                    goto loopDone4;
                }
                {
                    r = mem[29993].hh.rh;
                    actuallooseness = 0;
                    do {
                        if (mem[r].hh.b0 != 2) {
                            linediff = mem[r + 1].hh.lh - bestline;
                            if (linediff < actuallooseness && eqtb[loosenessCode].ival <= linediff || linediff > actuallooseness && eqtb[loosenessCode].ival >= linediff) {
                                bestbet = r;
                                actuallooseness = linediff;
                                fewestdemerits = mem[r + 2].ival;
                            } else {
                                if (linediff == actuallooseness && mem[r + 2].ival < fewestdemerits) {
                                    bestbet = r;
                                    fewestdemerits = mem[r + 2].ival;
                                }
                            }
                        }
                        r = mem[r].hh.rh;
                    } while (!(r == 29993));
                    bestline = mem[bestbet + 1].hh.lh;
                }
                if (actuallooseness == eqtb[loosenessCode].ival || finalpass) {
                    goto loopDone4;
                }
            }
        }
        q = mem[29993].hh.rh;
        while (q != 29993) {
            curp = mem[q].hh.rh;
            if (mem[q].hh.b0 == 2) {
                freenode(q, 7);
            } else {
                freenode(q, 3);
            }
            q = curp;
        }
        q = passive;
        while (q != 0) {
            curp = mem[q].hh.rh;
            freenode(q, 2);
            q = curp;
        }
        if (!secondpass) {
            threshold = eqtb[toleranceCode].ival;
            secondpass = true;
            finalpass = eqtb[emergencystretchCode].ival <= 0;
        } else {
            background[2] += eqtb[emergencystretchCode].ival;
            finalpass = true;
        }
    }
    loopDone4:
    {}
    postlinebreak(finalwidowpenalty);
    q = mem[29993].hh.rh;
    while (q != 29993) {
        curp = mem[q].hh.rh;
        if (mem[q].hh.b0 == 2) {
            freenode(q, 7);
        } else {
            freenode(q, 3);
        }
        q = curp;
    }
    q = passive;
    while (q != 0) {
        curp = mem[q].hh.rh;
        freenode(q, 2);
        q = curp;
    }
    packbeginline = 0;
}
/// §934 — newhyphexceptions  (TeX.p:4151)
void newhyphexceptions()
{
    int n;
    int j;
    int h;
    int k;
    int p;
    int q;
    int s;
    int t;
    int u;
    int v;
    scanleftbrace();
    if (eqtb[languageCode].ival <= 0) {
        curlang = 0;
    } else {
        if (eqtb[languageCode].ival > 255) {
            curlang = 0;
        } else {
            curlang = eqtb[languageCode].ival;
        }
    }
    n = 0;
    p = 0;
    while (true) {
        getxtoken();
        resume:
        switch (curcmd) {
        case 11:
            if (curchr == 45) {
                if (n < 63) {
                    q = getavail;
                    mem[q].hh.rh = cast(ushort)(p);
                    mem[q].hh.lh = cast(ushort)(n);
                    p = q;
                }
            } else {
                if (eqtb[lcCodeBase + curchr].hh.rh == 0) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(945);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 946;
                        helpline[0] = 947;
                    }
                    error();
                } else {
                    if (n < 63) {
                        n++;
                        hc[n] = eqtb[lcCodeBase + curchr].hh.rh;
                    }
                }
            }
            break;
        case 12:
            if (curchr == 45) {
                if (n < 63) {
                    q = getavail;
                    mem[q].hh.rh = cast(ushort)(p);
                    mem[q].hh.lh = cast(ushort)(n);
                    p = q;
                }
            } else {
                if (eqtb[lcCodeBase + curchr].hh.rh == 0) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(945);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 946;
                        helpline[0] = 947;
                    }
                    error();
                } else {
                    if (n < 63) {
                        n++;
                        hc[n] = eqtb[lcCodeBase + curchr].hh.rh;
                    }
                }
            }
            break;
        case 68:
            if (curchr == 45) {
                if (n < 63) {
                    q = getavail;
                    mem[q].hh.rh = cast(ushort)(p);
                    mem[q].hh.lh = cast(ushort)(n);
                    p = q;
                }
            } else {
                if (eqtb[lcCodeBase + curchr].hh.rh == 0) {
                    {
                        if (interaction == 3) {
                            {}
                        }
                        printnl(262);
                        print(945);
                    }
                    {
                        helpptr = 2;
                        helpline[1] = 946;
                        helpline[0] = 947;
                    }
                    error();
                } else {
                    if (n < 63) {
                        n++;
                        hc[n] = eqtb[lcCodeBase + curchr].hh.rh;
                    }
                }
            }
            break;
        case 16:
            {
                scancharnum();
                curchr = curval;
                curcmd = 68;
                goto resume;
            }
            break;
        case 10:
            {
                if (n > 1) {
                    n++;
                    hc[n] = curlang;
                    {
                        if (poolptr + n > poolsize) {
                            overflow(257, (poolsize - initpoolptr));
                        }
                    }
                    h = 0;
                    for (j = 1; j <= n; j++) {
                        h = (h + h + hc[j]) % 307;
                        {
                            strpool[poolptr] = hc[j];
                            poolptr++;
                        }
                    }
                    s = makestring;
                    if (hyphcount == 307) {
                        overflow(948, 307);
                    }
                    hyphcount++;
                    while (hyphword[h] != 0) {
                        k = hyphword[h];
                        if (strstart[k + 1] - strstart[k] < strstart[s + 1] - strstart[s]) {
                            goto done;
                        }
                        if (strstart[k + 1] - strstart[k] > strstart[s + 1] - strstart[s]) {
                            goto done2;
                        }
                        u = strstart[k];
                        v = strstart[s];
                        do {
                            if (strpool[u] < strpool[v]) {
                                goto done;
                            }
                            if (strpool[u] > strpool[v]) {
                                goto done2;
                            }
                            u++;
                            v++;
                        } while (!(u == strstart[k + 1]));
                        done:
                        q = hyphlist[h];
                        hyphlist[h] = p;
                        p = q;
                        t = hyphword[h];
                        hyphword[h] = s;
                        s = t;
                        done2:
                        {}
                        if (h > 0) {
                            h--;
                        } else {
                            h = 307;
                        }
                    }
                    hyphword[h] = s;
                    hyphlist[h] = p;
                }
                if (curcmd == 2) {
                    return;
                }
                n = 0;
                p = 0;
            }
            break;
        case 2:
            {
                if (n > 1) {
                    n++;
                    hc[n] = curlang;
                    {
                        if (poolptr + n > poolsize) {
                            overflow(257, (poolsize - initpoolptr));
                        }
                    }
                    h = 0;
                    for (j = 1; j <= n; j++) {
                        h = (h + h + hc[j]) % 307;
                        {
                            strpool[poolptr] = hc[j];
                            poolptr++;
                        }
                    }
                    s = makestring;
                    if (hyphcount == 307) {
                        overflow(948, 307);
                    }
                    hyphcount++;
                    while (hyphword[h] != 0) {
                        k = hyphword[h];
                        if (strstart[k + 1] - strstart[k] < strstart[s + 1] - strstart[s]) {
                            goto done3;
                        }
                        if (strstart[k + 1] - strstart[k] > strstart[s + 1] - strstart[s]) {
                            goto done4;
                        }
                        u = strstart[k];
                        v = strstart[s];
                        do {
                            if (strpool[u] < strpool[v]) {
                                goto done3;
                            }
                            if (strpool[u] > strpool[v]) {
                                goto done4;
                            }
                            u++;
                            v++;
                        } while (!(u == strstart[k + 1]));
                        done3:
                        q = hyphlist[h];
                        hyphlist[h] = p;
                        p = q;
                        t = hyphword[h];
                        hyphword[h] = s;
                        s = t;
                        done4:
                        {}
                        if (h > 0) {
                            h--;
                        } else {
                            h = 307;
                        }
                    }
                    hyphword[h] = s;
                    hyphlist[h] = p;
                }
                if (curcmd == 2) {
                    return;
                }
                n = 0;
                p = 0;
            }
            break;
        default:
            {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(680);
                }
                printesc(941);
                print(942);
                {
                    helpptr = 2;
                    helpline[1] = 943;
                    helpline[0] = 944;
                }
                error();
            }
        }
    }
}
/// §968 — prunepagetop  (TeX.p:4182)
int prunepagetop(int p)
{
    int prevp;
    int q;
    prevp = tempHead;
    mem[tempHead].hh.rh = cast(ushort)(p);
    while (p != 0) {
        switch (mem[p].hh.b0) {
        case 0:
            {
                q = newskipparam(10);
                mem[prevp].hh.rh = cast(ushort)(q);
                mem[q].hh.rh = cast(ushort)(p);
                if (mem[tempptr + 1].ival > mem[p + 3].ival) {
                    mem[tempptr + 1].ival -= mem[p + 3].ival;
                } else {
                    mem[tempptr + 1].ival = 0;
                }
                p = 0;
            }
            break;
        case 1:
            {
                q = newskipparam(10);
                mem[prevp].hh.rh = cast(ushort)(q);
                mem[q].hh.rh = cast(ushort)(p);
                if (mem[tempptr + 1].ival > mem[p + 3].ival) {
                    mem[tempptr + 1].ival -= mem[p + 3].ival;
                } else {
                    mem[tempptr + 1].ival = 0;
                }
                p = 0;
            }
            break;
        case 2:
            {
                q = newskipparam(10);
                mem[prevp].hh.rh = cast(ushort)(q);
                mem[q].hh.rh = cast(ushort)(p);
                if (mem[tempptr + 1].ival > mem[p + 3].ival) {
                    mem[tempptr + 1].ival -= mem[p + 3].ival;
                } else {
                    mem[tempptr + 1].ival = 0;
                }
                p = 0;
            }
            break;
        case 8:
            {
                prevp = p;
                p = mem[prevp].hh.rh;
            }
            break;
        case 4:
            {
                prevp = p;
                p = mem[prevp].hh.rh;
            }
            break;
        case 3:
            {
                prevp = p;
                p = mem[prevp].hh.rh;
            }
            break;
        case 10:
            {
                q = p;
                p = mem[q].hh.rh;
                mem[q].hh.rh = cast(ushort)(0);
                mem[prevp].hh.rh = cast(ushort)(p);
                flushnodelist(q);
            }
            break;
        case 11:
            {
                q = p;
                p = mem[q].hh.rh;
                mem[q].hh.rh = cast(ushort)(0);
                mem[prevp].hh.rh = cast(ushort)(p);
                flushnodelist(q);
            }
            break;
        case 12:
            {
                q = p;
                p = mem[q].hh.rh;
                mem[q].hh.rh = cast(ushort)(0);
                mem[prevp].hh.rh = cast(ushort)(p);
                flushnodelist(q);
            }
            break;
        default:
            confusion(959);
        }
    }
    return mem[tempHead].hh.rh;
}
/// §970 — vertbreak  (TeX.p:4191)
int vertbreak(int p, int h, int d)
{
    int prevp;
    int q;
    int r;
    int pi;
    int b;
    int leastcost;
    int bestplace;
    int prevdp;
    int t;
    prevp = p;
    leastcost = 1073741823;
    activewidth[1] = 0;
    activewidth[2] = 0;
    activewidth[3] = 0;
    activewidth[4] = 0;
    activewidth[5] = 0;
    activewidth[6] = 0;
    prevdp = 0;
    while (true) {
        if (p == 0) {
            pi = -10000;
        } else {
            switch (mem[p].hh.b0) {
            case 0:
                {
                    activewidth[1] = activewidth[1] + prevdp + mem[p + 3].ival;
                    prevdp = mem[p + 2].ival;
                    goto done2;
                }
                break;
            case 1:
                {
                    activewidth[1] = activewidth[1] + prevdp + mem[p + 3].ival;
                    prevdp = mem[p + 2].ival;
                    goto done2;
                }
                break;
            case 2:
                {
                    activewidth[1] = activewidth[1] + prevdp + mem[p + 3].ival;
                    prevdp = mem[p + 2].ival;
                    goto done2;
                }
                break;
            case 8:
                goto done2;
                break;
            case 10:
                if (mem[prevp].hh.b0 < 9) {
                    pi = 0;
                } else {
                    goto done;
                }
                break;
            case 11:
                {
                    if (mem[p].hh.rh == 0) {
                        t = 12;
                    } else {
                        t = mem[mem[p].hh.rh].hh.b0;
                    }
                    if (t == 10) {
                        pi = 0;
                    } else {
                        goto done;
                    }
                }
                break;
            case 12:
                pi = mem[p + 1].ival;
                break;
            case 4:
                goto done2;
                break;
            case 3:
                goto done2;
                break;
            default:
                confusion(960);
            }
        }
        if (pi < 10000) {
            if (activewidth[1] < h) {
                if (activewidth[3] != 0 || activewidth[4] != 0 || activewidth[5] != 0) {
                    b = 0;
                } else {
                    b = badness(h - activewidth[1], activewidth[2]);
                }
            } else {
                if (activewidth[1] - h > activewidth[6]) {
                    b = 1073741823;
                } else {
                    b = badness(activewidth[1] - h, activewidth[6]);
                }
            }
            if (b < 1073741823) {
                if (pi <= -10000) {
                    b = pi;
                } else {
                    if (b < 10000) {
                        b += pi;
                    } else {
                        b = 100000;
                    }
                }
            }
            if (b <= leastcost) {
                bestplace = p;
                leastcost = b;
                bestheightplusdepth = activewidth[1] + prevdp;
            }
            if (b == 1073741823 || pi <= -10000) {
                goto done3;
            }
        }
        if (mem[p].hh.b0 < 10 || mem[p].hh.b0 > 11) {
            goto done2;
        }
        done:
        if (mem[p].hh.b0 == 11) {
            q = p;
        } else {
            q = mem[p + 1].hh.lh;
            activewidth[2 + mem[q].hh.b0] += mem[q + 2].ival;
            activewidth[6] += mem[q + 3].ival;
            if (mem[q].hh.b1 != 0 && mem[q + 3].ival != 0) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(961);
                }
                {
                    helpptr = 4;
                    helpline[3] = 962;
                    helpline[2] = 963;
                    helpline[1] = 964;
                    helpline[0] = 922;
                }
                error();
                r = newspec(q);
                mem[r].hh.b1 = cast(ubyte)(0);
                deleteglueref(q);
                mem[p + 1].hh.lh = cast(ushort)(r);
                q = r;
            }
        }
        activewidth[1] = activewidth[1] + prevdp + mem[q + 1].ival;
        prevdp = 0;
        done2:
        if (prevdp > d) {
            activewidth[1] = activewidth[1] + prevdp - d;
            prevdp = d;
        }
        prevp = p;
        p = mem[prevp].hh.rh;
    }
    done3:
    return bestplace;
}
/// §977 — vsplit  (TeX.p:4225)
int vsplit(int n, int h)
{
    int box;
    int v;
    int p;
    int q;
    v = eqtb[boxBase + n].hh.rh;
    if (curmark[3] != 0) {
        deletetokenref(curmark[3]);
        curmark[3] = 0;
        deletetokenref(curmark[4]);
        curmark[4] = 0;
    }
    if (v == 0) {
        box = 0;
        goto done2;
    }
    if (mem[v].hh.b0 != 1) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(338);
        }
        printesc(965);
        print(966);
        printesc(967);
        {
            helpptr = 2;
            helpline[1] = 968;
            helpline[0] = 969;
        }
        error();
        box = 0;
        goto done2;
    }
    q = vertbreak(mem[v + 5].hh.rh, h, eqtb[splitmaxdepthCode].ival);
    p = mem[v + 5].hh.rh;
    if (p == q) {
        mem[v + 5].hh.rh = cast(ushort)(0);
    } else {
        while (true) {
            if (mem[p].hh.b0 == 4) {
                if (curmark[3] == 0) {
                    curmark[3] = mem[p + 1].ival;
                    curmark[4] = curmark[3];
                    mem[curmark[3]].hh.lh = cast(ushort)(mem[curmark[3]].hh.lh + 2);
                } else {
                    deletetokenref(curmark[4]);
                    curmark[4] = mem[p + 1].ival;
                    mem[curmark[4]].hh.lh = cast(ushort)(mem[curmark[4]].hh.lh + 1);
                }
            }
            if (mem[p].hh.rh == q) {
                mem[p].hh.rh = cast(ushort)(0);
                goto done;
            }
            p = mem[p].hh.rh;
        }
    }
    done:
    {}
    q = prunepagetop(q);
    p = mem[v + 5].hh.rh;
    freenode(v, 7);
    if (q == 0) {
        eqtb[boxBase + n].hh.rh = cast(ushort)(0);
    } else {
        eqtb[boxBase + n].hh.rh = cast(ushort)(vpackage(q, 0, 1, 1073741823));
    }
    box = vpackage(p, h, 0, eqtb[splitmaxdepthCode].ival);
    done2:
    {}
    return box;
}
/// §218 — printtotals  (TeX.p:978)
void printtotals()
{
    printscaled(pagesofar[1]);
    if (pagesofar[2] != 0) {
        print(312);
        printscaled(pagesofar[2]);
        print(338);
    }
    if (pagesofar[3] != 0) {
        print(312);
        printscaled(pagesofar[3]);
        print(311);
    }
    if (pagesofar[4] != 0) {
        print(312);
        printscaled(pagesofar[4]);
        print(978);
    }
    if (pagesofar[5] != 0) {
        print(312);
        printscaled(pagesofar[5]);
        print(979);
    }
    if (pagesofar[6] != 0) {
        print(313);
        printscaled(pagesofar[6]);
    }
}
/// §987 — freezepagespecs  (TeX.p:4253)
void freezepagespecs(int s)
{
    pagecontents = s;
    pagesofar[0] = eqtb[vsizeCode].ival;
    pagemaxdepth = eqtb[maxdepthCode].ival;
    pagesofar[7] = 0;
    pagesofar[1] = 0;
    pagesofar[2] = 0;
    pagesofar[3] = 0;
    pagesofar[4] = 0;
    pagesofar[5] = 0;
    pagesofar[6] = 0;
    leastpagecost = 1073741823;
}
/// §992 — boxerror  (TeX.p:4261)
void boxerror(int n)
{
    error();
    begindiagnostic();
    printnl(836);
    showbox(eqtb[(boxBase + n)].hh.rh);
    enddiagnostic(true);
    flushnodelist(eqtb[(boxBase + n)].hh.rh);
    eqtb[boxBase + n].hh.rh = cast(ushort)(0);
}
/// §993 — ensurevbox  (TeX.p:4264)
void ensurevbox(int n)
{
    int p;
    p = eqtb[boxBase + n].hh.rh;
    if (p != 0) {
        if (mem[p].hh.b0 == 0) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(989);
            }
            {
                helpptr = 3;
                helpline[2] = 990;
                helpline[1] = 991;
                helpline[0] = 992;
            }
            boxerror(n);
        }
    }
}
/// §1012 — fireup  (TeX.p:4269)
void fireup(int c)
{
    int p;
    int q;
    int r;
    int s;
    int prevp;
    int n;
    bool wait;
    int savevbadness;
    int savevfuzz;
    int savesplittopskip;
    if (mem[bestpagebreak].hh.b0 == 12) {
        geqworddefine(5302, mem[(bestpagebreak + 1)].ival);
        mem[bestpagebreak + 1].ival = 10000;
    } else {
        geqworddefine(5302, 10000);
    }
    if (curmark[2] != 0) {
        if (curmark[0] != 0) {
            deletetokenref(curmark[0]);
        }
        curmark[0] = curmark[2];
        mem[curmark[0]].hh.lh = cast(ushort)(mem[curmark[0]].hh.lh + 1);
        deletetokenref(curmark[1]);
        curmark[1] = 0;
    }
    if (c == bestpagebreak) {
        bestpagebreak = 0;
    }
    if (eqtb[outputBoxLoc].hh.rh != 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(338);
        }
        printesc(409);
        print(1003);
        {
            helpptr = 2;
            helpline[1] = 1004;
            helpline[0] = 992;
        }
        boxerror(255);
    }
    insertpenalties = 0;
    savesplittopskip = eqtb[splittopskipCode].hh.rh;
    if (eqtb[holdinginsertsCode].ival <= 0) {
        r = mem[memTop].hh.rh;
        while (r != memTop) {
            if (mem[r + 2].hh.lh != 0) {
                n = mem[r].hh.b1 - 0;
                ensurevbox(n);
                if (eqtb[boxBase + n].hh.rh == 0) {
                    eqtb[boxBase + n].hh.rh = cast(ushort)(newnullbox);
                }
                p = eqtb[boxBase + n].hh.rh + 5;
                while (mem[p].hh.rh != 0) {
                    p = mem[p].hh.rh;
                }
                mem[r + 2].hh.rh = cast(ushort)(p);
            }
            r = mem[r].hh.rh;
        }
    }
    q = holdHead;
    mem[q].hh.rh = cast(ushort)(0);
    prevp = pageHead;
    p = mem[prevp].hh.rh;
    while (p != bestpagebreak) {
        if (mem[p].hh.b0 == 3) {
            if (eqtb[holdinginsertsCode].ival <= 0) {
                r = mem[memTop].hh.rh;
                while (mem[r].hh.b1 != mem[p].hh.b1) {
                    r = mem[r].hh.rh;
                }
                if (mem[r + 2].hh.lh == 0) {
                    wait = true;
                } else {
                    wait = false;
                    s = mem[r + 2].hh.rh;
                    mem[s].hh.rh = cast(ushort)(mem[p + 4].hh.lh);
                    if (mem[r + 2].hh.lh == p) {
                        if (mem[r].hh.b0 == 1) {
                            if (mem[r + 1].hh.lh == p && mem[r + 1].hh.rh != 0) {
                                while (mem[s].hh.rh != mem[r + 1].hh.rh) {
                                    s = mem[s].hh.rh;
                                }
                                mem[s].hh.rh = cast(ushort)(0);
                                eqtb[splittopskipCode].hh.rh = cast(ushort)(mem[p + 4].hh.rh);
                                mem[p + 4].hh.lh = cast(ushort)(prunepagetop(mem[r + 1].hh.rh));
                                if (mem[p + 4].hh.lh != 0) {
                                    tempptr = vpackage(mem[p + 4].hh.lh, 0, 1, 1073741823);
                                    mem[p + 3].ival = mem[tempptr + 3].ival + mem[tempptr + 2].ival;
                                    freenode(tempptr, 7);
                                    wait = true;
                                }
                            }
                        }
                        mem[r + 2].hh.lh = cast(ushort)(0);
                        n = mem[r].hh.b1 - 0;
                        tempptr = mem[eqtb[boxBase + n].hh.rh + 5].hh.rh;
                        freenode(eqtb[(boxBase + n)].hh.rh, 7);
                        eqtb[boxBase + n].hh.rh = cast(ushort)(vpackage(tempptr, 0, 1, 1073741823));
                    } else {
                        while (mem[s].hh.rh != 0) {
                            s = mem[s].hh.rh;
                        }
                        mem[r + 2].hh.rh = cast(ushort)(s);
                    }
                }
                mem[prevp].hh.rh = cast(ushort)(mem[p].hh.rh);
                mem[p].hh.rh = cast(ushort)(0);
                if (wait) {
                    mem[q].hh.rh = cast(ushort)(p);
                    q = p;
                    insertpenalties++;
                } else {
                    deleteglueref(mem[(p + 4)].hh.rh);
                    freenode(p, 5);
                }
                p = prevp;
            }
        } else {
            if (mem[p].hh.b0 == 4) {
                if (curmark[1] == 0) {
                    curmark[1] = mem[p + 1].ival;
                    mem[curmark[1]].hh.lh = cast(ushort)(mem[curmark[1]].hh.lh + 1);
                }
                if (curmark[2] != 0) {
                    deletetokenref(curmark[2]);
                }
                curmark[2] = mem[p + 1].ival;
                mem[curmark[2]].hh.lh = cast(ushort)(mem[curmark[2]].hh.lh + 1);
            }
        }
        prevp = p;
        p = mem[prevp].hh.rh;
    }
    eqtb[splittopskipCode].hh.rh = cast(ushort)(savesplittopskip);
    if (p != 0) {
        if (mem[contributionHead].hh.rh == 0) {
            if (nestptr == 0) {
                curlist.tailfield = pagetail;
            } else {
                nest[0].tailfield = pagetail;
            }
        }
        mem[pagetail].hh.rh = cast(ushort)(mem[contributionHead].hh.rh);
        mem[contributionHead].hh.rh = cast(ushort)(p);
        mem[prevp].hh.rh = cast(ushort)(0);
    }
    savevbadness = eqtb[vbadnessCode].ival;
    eqtb[vbadnessCode].ival = 10000;
    savevfuzz = eqtb[vfuzzCode].ival;
    eqtb[vfuzzCode].ival = 1073741823;
    eqtb[outputBoxLoc].hh.rh = cast(ushort)(vpackage(mem[pageHead].hh.rh, bestsize, 0, pagemaxdepth));
    eqtb[vbadnessCode].ival = savevbadness;
    eqtb[vfuzzCode].ival = savevfuzz;
    if (lastglue != 65535) {
        deleteglueref(lastglue);
    }
    pagecontents = 0;
    pagetail = pageHead;
    mem[pageHead].hh.rh = cast(ushort)(0);
    lastglue = 65535;
    lastpenalty = 0;
    lastkern = 0;
    pagesofar[7] = 0;
    pagemaxdepth = 0;
    if (q != holdHead) {
        mem[pageHead].hh.rh = cast(ushort)(mem[holdHead].hh.rh);
        pagetail = q;
    }
    r = mem[memTop].hh.rh;
    while (r != memTop) {
        q = mem[r].hh.rh;
        freenode(r, 4);
        r = q;
    }
    mem[memTop].hh.rh = cast(ushort)(memTop);
    if (curmark[0] != 0 && curmark[1] == 0) {
        curmark[1] = curmark[0];
        mem[curmark[0]].hh.lh = cast(ushort)(mem[curmark[0]].hh.lh + 1);
    }
    if (eqtb[outputCode].hh.rh != 0) {
        if (deadcycles >= eqtb[maxdeadcyclesCode].ival) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1005);
            }
            printint(deadcycles);
            print(1006);
            {
                helpptr = 3;
                helpline[2] = 1007;
                helpline[1] = 1008;
                helpline[0] = 1009;
            }
            error();
        } else {
            outputactive = true;
            deadcycles++;
            pushnest();
            curlist.modefield = -1;
            curlist.auxfield.ival = -65536000;
            curlist.mlfield = -line;
            begintokenlist(eqtb[outputCode].hh.rh, 6);
            newsavelevel(8);
            normalparagraph();
            scanleftbrace();
            return;
        }
    }
    {
        if (mem[pageHead].hh.rh != 0) {
            if (mem[contributionHead].hh.rh == 0) {
                if (nestptr == 0) {
                    curlist.tailfield = pagetail;
                } else {
                    nest[0].tailfield = pagetail;
                }
            } else {
                mem[pagetail].hh.rh = cast(ushort)(mem[contributionHead].hh.rh);
            }
            mem[contributionHead].hh.rh = cast(ushort)(mem[pageHead].hh.rh);
            mem[pageHead].hh.rh = cast(ushort)(0);
            pagetail = pageHead;
        }
        shipout(eqtb[outputBoxLoc].hh.rh);
        eqtb[outputBoxLoc].hh.rh = cast(ushort)(0);
    }
}
/// §800 — buildpage  (TeX.p:3382)
void buildpage()
{
    int p;
    int q;
    int r;
    int b;
    int c;
    int pi;
    int n;
    int delta;
    int h;
    int w;
    if (mem[contributionHead].hh.rh == 0 || outputactive) {
        return;
    }
    do {
        resume:
        p = mem[contributionHead].hh.rh;
        if (lastglue != 65535) {
            deleteglueref(lastglue);
        }
        lastpenalty = 0;
        lastkern = 0;
        if (mem[p].hh.b0 == 10) {
            lastglue = mem[p + 1].hh.lh;
            mem[lastglue].hh.rh = cast(ushort)(mem[lastglue].hh.rh + 1);
        } else {
            lastglue = 65535;
            if (mem[p].hh.b0 == 12) {
                lastpenalty = mem[p + 1].ival;
            } else {
                if (mem[p].hh.b0 == 11) {
                    lastkern = mem[p + 1].ival;
                }
            }
        }
        switch (mem[p].hh.b0) {
        case 0:
            if (pagecontents < 2) {
                if (pagecontents == 0) {
                    freezepagespecs(2);
                } else {
                    pagecontents = 2;
                }
                q = newskipparam(9);
                if (mem[tempptr + 1].ival > mem[p + 3].ival) {
                    mem[tempptr + 1].ival -= mem[p + 3].ival;
                } else {
                    mem[tempptr + 1].ival = 0;
                }
                mem[q].hh.rh = cast(ushort)(p);
                mem[contributionHead].hh.rh = cast(ushort)(q);
                goto resume;
            } else {
                pagesofar[1] = pagesofar[1] + pagesofar[7] + mem[p + 3].ival;
                pagesofar[7] = mem[p + 2].ival;
                goto done2;
            }
            break;
        case 1:
            if (pagecontents < 2) {
                if (pagecontents == 0) {
                    freezepagespecs(2);
                } else {
                    pagecontents = 2;
                }
                q = newskipparam(9);
                if (mem[tempptr + 1].ival > mem[p + 3].ival) {
                    mem[tempptr + 1].ival -= mem[p + 3].ival;
                } else {
                    mem[tempptr + 1].ival = 0;
                }
                mem[q].hh.rh = cast(ushort)(p);
                mem[contributionHead].hh.rh = cast(ushort)(q);
                goto resume;
            } else {
                pagesofar[1] = pagesofar[1] + pagesofar[7] + mem[p + 3].ival;
                pagesofar[7] = mem[p + 2].ival;
                goto done2;
            }
            break;
        case 2:
            if (pagecontents < 2) {
                if (pagecontents == 0) {
                    freezepagespecs(2);
                } else {
                    pagecontents = 2;
                }
                q = newskipparam(9);
                if (mem[tempptr + 1].ival > mem[p + 3].ival) {
                    mem[tempptr + 1].ival -= mem[p + 3].ival;
                } else {
                    mem[tempptr + 1].ival = 0;
                }
                mem[q].hh.rh = cast(ushort)(p);
                mem[contributionHead].hh.rh = cast(ushort)(q);
                goto resume;
            } else {
                pagesofar[1] = pagesofar[1] + pagesofar[7] + mem[p + 3].ival;
                pagesofar[7] = mem[p + 2].ival;
                goto done2;
            }
            break;
        case 8:
            goto done2;
            break;
        case 10:
            if (pagecontents < 2) {
                goto done3;
            } else {
                if (mem[pagetail].hh.b0 < 9) {
                    pi = 0;
                } else {
                    goto done;
                }
            }
            break;
        case 11:
            if (pagecontents < 2) {
                goto done3;
            } else {
                if (mem[p].hh.rh == 0) {
                    return;
                } else {
                    if (mem[mem[p].hh.rh].hh.b0 == 10) {
                        pi = 0;
                    } else {
                        goto done;
                    }
                }
            }
            break;
        case 12:
            if (pagecontents < 2) {
                goto done3;
            } else {
                pi = mem[p + 1].ival;
            }
            break;
        case 4:
            goto done2;
            break;
        case 3:
            {
                if (pagecontents == 0) {
                    freezepagespecs(1);
                }
                n = mem[p].hh.b1;
                r = memTop;
                while (n >= mem[mem[r].hh.rh].hh.b1) {
                    r = mem[r].hh.rh;
                }
                n -= 0;
                if (mem[r].hh.b1 != n + 0) {
                    q = getnode(4);
                    mem[q].hh.rh = cast(ushort)(mem[r].hh.rh);
                    mem[r].hh.rh = cast(ushort)(q);
                    r = q;
                    mem[r].hh.b1 = cast(ubyte)(n + 0);
                    mem[r].hh.b0 = cast(ubyte)(0);
                    ensurevbox(n);
                    if (eqtb[boxBase + n].hh.rh == 0) {
                        mem[r + 3].ival = 0;
                    } else {
                        mem[r + 3].ival = mem[eqtb[boxBase + n].hh.rh + 3].ival + mem[eqtb[boxBase + n].hh.rh + 2].ival;
                    }
                    mem[r + 2].hh.lh = cast(ushort)(0);
                    q = eqtb[skipBase + n].hh.rh;
                    if (eqtb[countBase + n].ival == 1000) {
                        h = mem[r + 3].ival;
                    } else {
                        h = xovern(mem[r + 3].ival, 1000) * eqtb[countBase + n].ival;
                    }
                    pagesofar[0] = pagesofar[0] - h - mem[q + 1].ival;
                    pagesofar[2 + mem[q].hh.b0] += mem[q + 2].ival;
                    pagesofar[6] += mem[q + 3].ival;
                    if (mem[q].hh.b1 != 0 && mem[q + 3].ival != 0) {
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(998);
                        }
                        printesc(395);
                        printint(n);
                        {
                            helpptr = 3;
                            helpline[2] = 999;
                            helpline[1] = 1000;
                            helpline[0] = 922;
                        }
                        error();
                    }
                }
                if (mem[r].hh.b0 == 1) {
                    insertpenalties += mem[p + 1].ival;
                } else {
                    mem[r + 2].hh.rh = cast(ushort)(p);
                    delta = pagesofar[0] - pagesofar[1] - pagesofar[7] + pagesofar[6];
                    if (eqtb[countBase + n].ival == 1000) {
                        h = mem[p + 3].ival;
                    } else {
                        h = xovern(mem[p + 3].ival, 1000) * eqtb[countBase + n].ival;
                    }
                    if ((h <= 0 || h <= delta) && mem[p + 3].ival + mem[r + 3].ival <= eqtb[dimenBase + n].ival) {
                        pagesofar[0] -= h;
                        mem[r + 3].ival += mem[p + 3].ival;
                    } else {
                        if (eqtb[countBase + n].ival <= 0) {
                            w = 1073741823;
                        } else {
                            w = pagesofar[0] - pagesofar[1] - pagesofar[7];
                            if (eqtb[countBase + n].ival != 1000) {
                                w = xovern(w, eqtb[countBase + n].ival) * 1000;
                            }
                        }
                        if (w > eqtb[dimenBase + n].ival - mem[r + 3].ival) {
                            w = eqtb[dimenBase + n].ival - mem[r + 3].ival;
                        }
                        q = vertbreak(mem[p + 4].hh.lh, w, mem[p + 2].ival);
                        mem[r + 3].ival += bestheightplusdepth;
                        if (eqtb[countBase + n].ival != 1000) {
                            bestheightplusdepth = xovern(bestheightplusdepth, 1000) * eqtb[countBase + n].ival;
                        }
                        pagesofar[0] -= bestheightplusdepth;
                        mem[r].hh.b0 = cast(ubyte)(1);
                        mem[r + 1].hh.rh = cast(ushort)(q);
                        mem[r + 1].hh.lh = cast(ushort)(p);
                        if (q == 0) {
                            insertpenalties -= 10000;
                        } else {
                            if (mem[q].hh.b0 == 12) {
                                insertpenalties += mem[q + 1].ival;
                            }
                        }
                    }
                }
                goto done2;
            }
            break;
        default:
            confusion(993);
        }
        if (pi < 10000) {
            if (pagesofar[1] < pagesofar[0]) {
                if (pagesofar[3] != 0 || pagesofar[4] != 0 || pagesofar[5] != 0) {
                    b = 0;
                } else {
                    b = badness(pagesofar[0] - pagesofar[1], pagesofar[2]);
                }
            } else {
                if (pagesofar[1] - pagesofar[0] > pagesofar[6]) {
                    b = 1073741823;
                } else {
                    b = badness(pagesofar[1] - pagesofar[0], pagesofar[6]);
                }
            }
            if (b < 1073741823) {
                if (pi <= -10000) {
                    c = pi;
                } else {
                    if (b < 10000) {
                        c = b + pi + insertpenalties;
                    } else {
                        c = 100000;
                    }
                }
            } else {
                c = b;
            }
            if (insertpenalties >= 10000) {
                c = 1073741823;
            }
            if (c <= leastpagecost) {
                bestpagebreak = p;
                bestsize = pagesofar[0];
                leastpagecost = c;
                r = mem[memTop].hh.rh;
                while (r != memTop) {
                    mem[r + 2].hh.lh = cast(ushort)(mem[r + 2].hh.rh);
                    r = mem[r].hh.rh;
                }
            }
            if (c == 1073741823 || pi <= -10000) {
                fireup(p);
                if (outputactive) {
                    return;
                }
                goto done4;
            }
        }
        if (mem[p].hh.b0 < 10 || mem[p].hh.b0 > 11) {
            goto done2;
        }
        done:
        if (mem[p].hh.b0 == 11) {
            q = p;
        } else {
            q = mem[p + 1].hh.lh;
            pagesofar[2 + mem[q].hh.b0] += mem[q + 2].ival;
            pagesofar[6] += mem[q + 3].ival;
            if (mem[q].hh.b1 != 0 && mem[q + 3].ival != 0) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(994);
                }
                {
                    helpptr = 4;
                    helpline[3] = 995;
                    helpline[2] = 963;
                    helpline[1] = 964;
                    helpline[0] = 922;
                }
                error();
                r = newspec(q);
                mem[r].hh.b1 = cast(ubyte)(0);
                deleteglueref(q);
                mem[p + 1].hh.lh = cast(ushort)(r);
                q = r;
            }
        }
        pagesofar[1] = pagesofar[1] + pagesofar[7] + mem[q + 1].ival;
        pagesofar[7] = 0;
        done2:
        if (pagesofar[7] > pagemaxdepth) {
            pagesofar[1] = pagesofar[1] + pagesofar[7] - pagemaxdepth;
            pagesofar[7] = pagemaxdepth;
        }
        mem[pagetail].hh.rh = cast(ushort)(p);
        pagetail = p;
        mem[contributionHead].hh.rh = cast(ushort)(mem[p].hh.rh);
        mem[p].hh.rh = cast(ushort)(0);
        goto done4;
        done3:
        mem[contributionHead].hh.rh = cast(ushort)(mem[p].hh.rh);
        mem[p].hh.rh = cast(ushort)(0);
        flushnodelist(p);
        done4:
        {}
    } while (!(mem[contributionHead].hh.rh == 0));
    if (nestptr == 0) {
        curlist.tailfield = contributionHead;
    } else {
        nest[0].tailfield = contributionHead;
    }
}
/// §1043 — appspace  (TeX.p:4451)
void appspace()
{
    int q;
    if (curlist.auxfield.hh.lh >= 2000 && eqtb[xspaceskipCode].hh.rh != 0) {
        q = newparamglue(13);
    } else {
        if (eqtb[spaceskipCode].hh.rh != 0) {
            mainp = eqtb[spaceskipCode].hh.rh;
        } else {
            mainp = fontglue[eqtb[curFontLoc].hh.rh];
            if (mainp == 0) {
                mainp = newspec(0);
                maink = parambase[eqtb[curFontLoc].hh.rh] + 2;
                mem[mainp + 1].ival = fontinfo[maink].ival;
                mem[mainp + 2].ival = fontinfo[maink + 1].ival;
                mem[mainp + 3].ival = fontinfo[maink + 2].ival;
                fontglue[eqtb[curFontLoc].hh.rh] = mainp;
            }
        }
        mainp = newspec(mainp);
        if (curlist.auxfield.hh.lh >= 2000) {
            mem[mainp + 1].ival += fontinfo[7 + parambase[eqtb[curFontLoc].hh.rh]].ival;
        }
        mem[mainp + 2].ival = xnoverd(mem[mainp + 2].ival, curlist.auxfield.hh.lh, 1000);
        mem[mainp + 3].ival = xnoverd(mem[mainp + 3].ival, 1000, curlist.auxfield.hh.lh);
        q = newglue(mainp);
        mem[mainp].hh.rh = cast(ushort)(0);
    }
    mem[curlist.tailfield].hh.rh = cast(ushort)(q);
    curlist.tailfield = q;
}
/// §1047 — insertdollarsign  (TeX.p:4468)
void insertdollarsign()
{
    backinput();
    curtok = 804;
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(1017);
    }
    {
        helpptr = 2;
        helpline[1] = 1018;
        helpline[0] = 1019;
    }
    inserror();
}
/// §1049 — youcant  (TeX.p:4471)
void youcant()
{
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(685);
    }
    printcmdchr(curcmd, curchr);
    print(1020);
    printmode(curlist.modefield);
}
/// §1050 — reportillegalcase  (TeX.p:4474)
void reportillegalcase()
{
    youcant();
    {
        helpptr = 4;
        helpline[3] = 1021;
        helpline[2] = 1022;
        helpline[1] = 1023;
        helpline[0] = 1024;
    }
    error();
}
/// §1051 — privileged  (TeX.p:4477)
bool privileged()
{
    bool done;
    if (curlist.modefield > 0) {
        done = true;
    } else {
        reportillegalcase();
        done = false;
    }
    return done;
}
/// §1054 — itsallover  (TeX.p:4480)
bool itsallover()
{
    bool done;
    if (privileged) {
        if (pageHead == pagetail && curlist.headfield == curlist.tailfield && deadcycles == 0) {
            done = true;
            goto doneLabel;
        }
        backinput();
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newnullbox);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        mem[curlist.tailfield + 1].ival = eqtb[hsizeCode].ival;
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newglue(8));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(-1073741824));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        buildpage();
    }
    done = false;
    doneLabel:
    {}
    return done;
}
/// §1060 — appendglue  (TeX.p:4490)
void appendglue()
{
    int s;
    s = curchr;
    switch (s) {
    case 0:
        curval = 4;
        break;
    case 1:
        curval = 8;
        break;
    case 2:
        curval = 12;
        break;
    case 3:
        curval = 16;
        break;
    case 4:
        scanglue(2);
        break;
    case 5:
        scanglue(3);
        break;
    default:
        break;
    }
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newglue(curval));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    if (s >= 4) {
        mem[curval].hh.rh = cast(ushort)(mem[curval].hh.rh - 1);
        if (s > 4) {
            mem[curlist.tailfield].hh.b1 = cast(ubyte)(99);
        }
    }
}
/// §1061 — appendkern  (TeX.p:4497)
void appendkern()
{
    int s;
    s = curchr;
    scandimen((s == 99), false, false);
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newkern(curval));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    mem[curlist.tailfield].hh.b1 = cast(ubyte)(s);
}
/// §1064 — offsave  (TeX.p:4501)
void offsave()
{
    int p;
    if (curgroup == 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(777);
        }
        printcmdchr(curcmd, curchr);
        {
            helpptr = 1;
            helpline[0] = 1043;
        }
        error();
    } else {
        backinput();
        p = getavail;
        mem[tempHead].hh.rh = cast(ushort)(p);
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(625);
        }
        switch (curgroup) {
        case 14:
            {
                mem[p].hh.lh = cast(ushort)(6711);
                printesc(516);
            }
            break;
        case 15:
            {
                mem[p].hh.lh = cast(ushort)(804);
                printchar(36);
            }
            break;
        case 16:
            {
                mem[p].hh.lh = cast(ushort)(6712);
                mem[p].hh.rh = cast(ushort)(getavail);
                p = mem[p].hh.rh;
                mem[p].hh.lh = cast(ushort)(3118);
                printesc(1042);
            }
            break;
        default:
            {
                mem[p].hh.lh = cast(ushort)(637);
                printchar(125);
            }
        }
        print(626);
        begintokenlist(mem[tempHead].hh.rh, 4);
        {
            helpptr = 5;
            helpline[4] = 1037;
            helpline[3] = 1038;
            helpline[2] = 1039;
            helpline[1] = 1040;
            helpline[0] = 1041;
        }
        error();
    }
}
/// §1069 — extrarightbrace  (TeX.p:4514)
void extrarightbrace()
{
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(1048);
    }
    switch (curgroup) {
    case 14:
        printesc(516);
        break;
    case 15:
        printchar(36);
        break;
    case 16:
        printesc(877);
        break;
    default:
        break;
    }
    {
        helpptr = 5;
        helpline[4] = 1049;
        helpline[3] = 1050;
        helpline[2] = 1051;
        helpline[1] = 1052;
        helpline[0] = 1053;
    }
    error();
    alignstate++;
}
/// §782 — normalparagraph  (TeX.p:3271)
void normalparagraph()
{
    if (eqtb[loosenessCode].ival != 0) {
        eqworddefine(5282, 0);
    }
    if (eqtb[hangindentCode].ival != 0) {
        eqworddefine(5847, 0);
    }
    if (eqtb[hangafterCode].ival != 1) {
        eqworddefine(5304, 1);
    }
    if (eqtb[parShapeLoc].hh.rh != 0) {
        eqdefine(3412, 118, 0);
    }
}
/// §1075 — boxend  (TeX.p:4524)
void boxend(int boxcontext)
{
    int p;
    if (boxcontext < 1073741824) {
        if (curbox != 0) {
            mem[curbox + 4].ival = boxcontext;
            if (abs(curlist.modefield) == 1) {
                appendtovlist(curbox);
                if (adjusttail != 0) {
                    if (adjustHead != adjusttail) {
                        mem[curlist.tailfield].hh.rh = cast(ushort)(mem[adjustHead].hh.rh);
                        curlist.tailfield = adjusttail;
                    }
                    adjusttail = 0;
                }
                if (curlist.modefield > 0) {
                    buildpage();
                }
            } else {
                if (abs(curlist.modefield) == 102) {
                    curlist.auxfield.hh.lh = cast(ushort)(1000);
                } else {
                    p = newnoad;
                    mem[p + 1].hh.rh = cast(ushort)(2);
                    mem[p + 1].hh.lh = cast(ushort)(curbox);
                    curbox = p;
                }
                mem[curlist.tailfield].hh.rh = cast(ushort)(curbox);
                curlist.tailfield = curbox;
            }
        }
    } else {
        if (boxcontext < 1073742336) {
            if (boxcontext < 1073742080) {
                eqdefine(((-1073738146) + boxcontext), 119, curbox);
            } else {
                geqdefine(((-1073738402) + boxcontext), 119, curbox);
            }
        } else {
            if (curbox != 0) {
                if (boxcontext > 1073742336) {
                    do {
                        getxtoken();
                    } while (!(curcmd != 10 && curcmd != 0));
                    if (curcmd == 26 && abs(curlist.modefield) != 1 || curcmd == 27 && abs(curlist.modefield) == 1) {
                        appendglue();
                        mem[curlist.tailfield].hh.b1 = cast(ubyte)(boxcontext - 1073742237);
                        mem[curlist.tailfield + 1].hh.rh = cast(ushort)(curbox);
                    } else {
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(1066);
                        }
                        {
                            helpptr = 3;
                            helpline[2] = 1067;
                            helpline[1] = 1068;
                            helpline[0] = 1069;
                        }
                        backerror();
                        flushnodelist(curbox);
                    }
                } else {
                    shipout(curbox);
                }
            }
        }
    }
}
/// §1079 — beginbox  (TeX.p:4547)
void beginbox(int boxcontext)
{
    int p;
    int q;
    int m;
    int k;
    int n;
    switch (curchr) {
    case 0:
        {
            scaneightbitint();
            curbox = eqtb[boxBase + curval].hh.rh;
            eqtb[boxBase + curval].hh.rh = cast(ushort)(0);
        }
        break;
    case 1:
        {
            scaneightbitint();
            curbox = copynodelist(eqtb[boxBase + curval].hh.rh);
        }
        break;
    case 2:
        {
            curbox = 0;
            if (abs(curlist.modefield) == 203) {
                youcant();
                {
                    helpptr = 1;
                    helpline[0] = 1070;
                }
                error();
            } else {
                if (curlist.modefield == 1 && curlist.headfield == curlist.tailfield) {
                    youcant();
                    {
                        helpptr = 2;
                        helpline[1] = 1071;
                        helpline[0] = 1072;
                    }
                    error();
                } else {
                    if (!(curlist.tailfield >= himemmin)) {
                        if (mem[curlist.tailfield].hh.b0 == 0 || mem[curlist.tailfield].hh.b0 == 1) {
                            q = curlist.headfield;
                            do {
                                p = q;
                                if (!(q >= himemmin)) {
                                    if (mem[q].hh.b0 == 7) {
                                        for (m = 1; m <= mem[q].hh.b1; m++) {
                                            p = mem[p].hh.rh;
                                        }
                                        if (p == curlist.tailfield) {
                                            goto done;
                                        }
                                    }
                                }
                                q = mem[p].hh.rh;
                            } while (!(q == curlist.tailfield));
                            curbox = curlist.tailfield;
                            mem[curbox + 4].ival = 0;
                            curlist.tailfield = p;
                            mem[p].hh.rh = cast(ushort)(0);
                            done:
                            {}
                        }
                    }
                }
            }
        }
        break;
    case 3:
        {
            scaneightbitint();
            n = curval;
            if (!scankeyword(842)) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1073);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1074;
                    helpline[0] = 1075;
                }
                error();
            }
            scandimen(false, false, false);
            curbox = vsplit(n, curval);
        }
        break;
    default:
        {
            k = curchr - 4;
            savestack[saveptr + 0].ival = boxcontext;
            if (k == 102) {
                if (boxcontext < 1073741824 && abs(curlist.modefield) == 1) {
                    scanspec(3, true);
                } else {
                    scanspec(2, true);
                }
            } else {
                if (k == 1) {
                    scanspec(4, true);
                } else {
                    scanspec(5, true);
                    k = 1;
                }
                normalparagraph();
            }
            pushnest();
            curlist.modefield = -k;
            if (k == 1) {
                curlist.auxfield.ival = -65536000;
                if (eqtb[everyvboxCode].hh.rh != 0) {
                    begintokenlist(eqtb[everyvboxCode].hh.rh, 11);
                }
            } else {
                curlist.auxfield.hh.lh = cast(ushort)(1000);
                if (eqtb[everyhboxCode].hh.rh != 0) {
                    begintokenlist(eqtb[everyhboxCode].hh.rh, 10);
                }
            }
            return;
        }
    }
    boxend(boxcontext);
}
/// §1084 — scanbox  (TeX.p:4579)
void scanbox(int boxcontext)
{
    do {
        getxtoken();
    } while (!(curcmd != 10 && curcmd != 0));
    if (curcmd == 20) {
        beginbox(boxcontext);
    } else {
        if (boxcontext >= 1073742337 && (curcmd == 36 || curcmd == 35)) {
            curbox = scanrulespec;
            boxend(boxcontext);
        } else {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1076);
            }
            {
                helpptr = 3;
                helpline[2] = 1077;
                helpline[1] = 1078;
                helpline[0] = 1079;
            }
            backerror();
        }
    }
}
/// §1086 — package_  (TeX.p:4586)
void package_(int c)
{
    int h;
    int p;
    int d;
    d = eqtb[boxmaxdepthCode].ival;
    unsave();
    saveptr -= 3;
    if (curlist.modefield == -102) {
        curbox = hpack(mem[curlist.headfield].hh.rh, savestack[saveptr + 2].ival, savestack[saveptr + 1].ival);
    } else {
        curbox = vpackage(mem[curlist.headfield].hh.rh, savestack[saveptr + 2].ival, savestack[saveptr + 1].ival, d);
        if (c == 4) {
            h = 0;
            p = mem[curbox + 5].hh.rh;
            if (p != 0) {
                if (mem[p].hh.b0 <= 2) {
                    h = mem[p + 3].ival;
                }
            }
            mem[curbox + 2].ival = mem[curbox + 2].ival - h + mem[curbox + 3].ival;
            mem[curbox + 3].ival = h;
        }
    }
    popnest();
    boxend(savestack[(saveptr + 0)].ival);
}
/// §1091 — normmin  (TeX.p:4596)
int normmin(int h)
{
    int value;
    if (h <= 0) {
        value = 1;
    } else {
        if (h >= 63) {
            value = 63;
        } else {
            value = h;
        }
    }
    return value;
}
/// §1091 — newgraf  (TeX.p:4598)
void newgraf(bool indented)
{
    curlist.pgfield = 0;
    if (curlist.modefield == 1 || curlist.headfield != curlist.tailfield) {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newparamglue(2));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    pushnest();
    curlist.modefield = 102;
    curlist.auxfield.hh.lh = cast(ushort)(1000);
    if (eqtb[languageCode].ival <= 0) {
        curlang = 0;
    } else {
        if (eqtb[languageCode].ival > 255) {
            curlang = 0;
        } else {
            curlang = eqtb[languageCode].ival;
        }
    }
    curlist.auxfield.hh.rh = cast(ushort)(curlang);
    curlist.pgfield = (normmin(eqtb[lefthyphenminCode].ival) * 64 + normmin(eqtb[righthyphenminCode].ival)) * 65536 + curlang;
    if (indented) {
        curlist.tailfield = newnullbox;
        mem[curlist.headfield].hh.rh = cast(ushort)(curlist.tailfield);
        mem[curlist.tailfield + 1].ival = eqtb[parindentCode].ival;
    }
    if (eqtb[everyparCode].hh.rh != 0) {
        begintokenlist(eqtb[everyparCode].hh.rh, 7);
    }
    if (nestptr == 1) {
        buildpage();
    }
}
/// §1093 — indentinhmode  (TeX.p:4611)
void indentinhmode()
{
    int p;
    int q;
    if (curchr > 0) {
        p = newnullbox;
        mem[p + 1].ival = eqtb[parindentCode].ival;
        if (abs(curlist.modefield) == 102) {
            curlist.auxfield.hh.lh = cast(ushort)(1000);
        } else {
            q = newnoad;
            mem[q + 1].hh.rh = cast(ushort)(2);
            mem[q + 1].hh.lh = cast(ushort)(p);
            p = q;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(p);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
    }
}
/// §1095 — headforvmode  (TeX.p:4618)
void headforvmode()
{
    if (curlist.modefield < 0) {
        if (curcmd != 36) {
            offsave();
        } else {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(685);
            }
            printesc(521);
            print(1082);
            {
                helpptr = 2;
                helpline[1] = 1083;
                helpline[0] = 1084;
            }
            error();
        }
    } else {
        backinput();
        curtok = partoken;
        backinput();
        curinput.indexfield = 4;
    }
}
/// §1096 — endgraf  (TeX.p:4623)
void endgraf()
{
    if (curlist.modefield == 102) {
        if (curlist.headfield == curlist.tailfield) {
            popnest();
        } else {
            linebreak(eqtb[widowpenaltyCode].ival);
        }
        normalparagraph();
        errorcount = 0;
    }
}
/// §1099 — begininsertoradjust  (TeX.p:4626)
void begininsertoradjust()
{
    if (curcmd == 38) {
        curval = 255;
    } else {
        scaneightbitint();
        if (curval == 255) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1085);
            }
            printesc(330);
            printint(255);
            {
                helpptr = 1;
                helpline[0] = 1086;
            }
            error();
            curval = 0;
        }
    }
    savestack[saveptr + 0].ival = curval;
    saveptr++;
    newsavelevel(11);
    scanleftbrace();
    normalparagraph();
    pushnest();
    curlist.modefield = -1;
    curlist.auxfield.ival = -65536000;
}
/// §1101 — makemark  (TeX.p:4633)
void makemark()
{
    int p;
    p = scantoks(false, true);
    p = getnode(2);
    mem[p].hh.b0 = cast(ubyte)(4);
    mem[p].hh.b1 = cast(ubyte)(0);
    mem[p + 1].ival = defref;
    mem[curlist.tailfield].hh.rh = cast(ushort)(p);
    curlist.tailfield = p;
}
/// §1103 — appendpenalty  (TeX.p:4637)
void appendpenalty()
{
    scanint();
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(curval));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    if (curlist.modefield == 1) {
        buildpage();
    }
}
/// §1105 — deletelast  (TeX.p:4641)
void deletelast()
{
    int p;
    int q;
    int m;
    if (curlist.modefield == 1 && curlist.tailfield == curlist.headfield) {
        if (curchr != 10 || lastglue != 65535) {
            youcant();
            {
                helpptr = 2;
                helpline[1] = 1071;
                helpline[0] = 1087;
            }
            if (curchr == 11) {
                helpline[0] = 1088;
            } else {
                if (curchr != 10) {
                    helpline[0] = 1089;
                }
            }
            error();
        }
    } else {
        if (!(curlist.tailfield >= himemmin)) {
            if (mem[curlist.tailfield].hh.b0 == curchr) {
                q = curlist.headfield;
                do {
                    p = q;
                    if (!(q >= himemmin)) {
                        if (mem[q].hh.b0 == 7) {
                            for (m = 1; m <= mem[q].hh.b1; m++) {
                                p = mem[p].hh.rh;
                            }
                            if (p == curlist.tailfield) {
                                return;
                            }
                        }
                    }
                    q = mem[p].hh.rh;
                } while (!(q == curlist.tailfield));
                mem[p].hh.rh = cast(ushort)(0);
                flushnodelist(curlist.tailfield);
                curlist.tailfield = p;
            }
        }
    }
}
/// §1110 — unpackage  (TeX.p:4655)
void unpackage()
{
    int p;
    int c;
    c = curchr;
    scaneightbitint();
    p = eqtb[boxBase + curval].hh.rh;
    if (p == 0) {
        return;
    }
    if (abs(curlist.modefield) == 203 || abs(curlist.modefield) == 1 && mem[p].hh.b0 != 1 || abs(curlist.modefield) == 102 && mem[p].hh.b0 != 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1097);
        }
        {
            helpptr = 3;
            helpline[2] = 1098;
            helpline[1] = 1099;
            helpline[0] = 1100;
        }
        error();
        return;
    }
    if (c == 1) {
        mem[curlist.tailfield].hh.rh = cast(ushort)(copynodelist(mem[p + 5].hh.rh));
    } else {
        mem[curlist.tailfield].hh.rh = cast(ushort)(mem[p + 5].hh.rh);
        eqtb[boxBase + curval].hh.rh = cast(ushort)(0);
        freenode(p, 7);
    }
    while (mem[curlist.tailfield].hh.rh != 0) {
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
}
/// §1113 — appenditaliccorrection  (TeX.p:4667)
void appenditaliccorrection()
{
    int p;
    int f;
    if (curlist.tailfield != curlist.headfield) {
        if (curlist.tailfield >= himemmin) {
            p = curlist.tailfield;
        } else {
            if (mem[curlist.tailfield].hh.b0 == 6) {
                p = curlist.tailfield + 1;
            } else {
                return;
            }
        }
        f = mem[p].hh.b0;
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newkern(fontinfo[italicbase[f] + (fontinfo[charbase[f] + mem[p].hh.b1].qqqq.b2 - 0) / 4].ival));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        mem[curlist.tailfield].hh.b1 = cast(ubyte)(1);
    }
}
/// §1117 — appenddiscretionary  (TeX.p:4677)
void appenddiscretionary()
{
    int c;
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newdisc);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    if (curchr == 1) {
        c = hyphenchar[eqtb[curFontLoc].hh.rh];
        if (c >= 0) {
            if (c < 256) {
                mem[curlist.tailfield + 1].hh.lh = cast(ushort)(newcharacter(eqtb[curFontLoc].hh.rh, c));
            }
        }
    } else {
        saveptr++;
        savestack[saveptr - 1].ival = 0;
        newsavelevel(10);
        scanleftbrace();
        pushnest();
        curlist.modefield = -102;
        curlist.auxfield.hh.lh = cast(ushort)(1000);
    }
}
/// §1119 — builddiscretionary  (TeX.p:4685)
void builddiscretionary()
{
    int p;
    int q;
    int n;
    unsave();
    q = curlist.headfield;
    p = mem[q].hh.rh;
    n = 0;
    while (p != 0) {
        if (!(p >= himemmin)) {
            if (mem[p].hh.b0 > 2) {
                if (mem[p].hh.b0 != 11) {
                    if (mem[p].hh.b0 != 6) {
                        {
                            if (interaction == 3) {
                                {}
                            }
                            printnl(262);
                            print(1107);
                        }
                        {
                            helpptr = 1;
                            helpline[0] = 1108;
                        }
                        error();
                        begindiagnostic();
                        printnl(1109);
                        showbox(p);
                        enddiagnostic(true);
                        flushnodelist(p);
                        mem[q].hh.rh = cast(ushort)(0);
                        goto loopDone;
                    }
                }
            }
        }
        q = p;
        p = mem[q].hh.rh;
        n++;
    }
    loopDone:
    {}
    p = mem[curlist.headfield].hh.rh;
    popnest();
    switch (savestack[saveptr - 1].ival) {
    case 0:
        mem[curlist.tailfield + 1].hh.lh = cast(ushort)(p);
        break;
    case 1:
        mem[curlist.tailfield + 1].hh.rh = cast(ushort)(p);
        break;
    case 2:
        {
            if (n > 0 && abs(curlist.modefield) == 203) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1101);
                }
                printesc(349);
                {
                    helpptr = 2;
                    helpline[1] = 1102;
                    helpline[0] = 1103;
                }
                flushnodelist(p);
                n = 0;
                error();
            } else {
                mem[curlist.tailfield].hh.rh = cast(ushort)(p);
            }
            if (n <= 255) {
                mem[curlist.tailfield].hh.b1 = cast(ubyte)(n);
            } else {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1104);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1105;
                    helpline[0] = 1106;
                }
                error();
            }
            if (n > 0) {
                curlist.tailfield = q;
            }
            saveptr--;
            return;
        }
        break;
    default:
        break;
    }
    savestack[saveptr - 1].ival++;
    newsavelevel(10);
    scanleftbrace();
    pushnest();
    curlist.modefield = -102;
    curlist.auxfield.hh.lh = cast(ushort)(1000);
}
/// §1123 — makeaccent  (TeX.p:4705)
void makeaccent()
{
    double s;
    double t;
    int p;
    int q;
    int r;
    int f;
    int a;
    int h;
    int x;
    int w;
    int delta;
    fourquarters i;
    scancharnum();
    f = eqtb[curFontLoc].hh.rh;
    p = newcharacter(f, curval);
    if (p != 0) {
        x = fontinfo[5 + parambase[f]].ival;
        s = fontinfo[1 + parambase[f]].ival / 65536;
        a = fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[p].hh.b1].qqqq.b0].ival;
        doassignments();
        q = 0;
        f = eqtb[curFontLoc].hh.rh;
        if (curcmd == 11 || curcmd == 12 || curcmd == 68) {
            q = newcharacter(f, curchr);
        } else {
            if (curcmd == 16) {
                scancharnum();
                q = newcharacter(f, curval);
            } else {
                backinput();
            }
        }
        if (q != 0) {
            t = fontinfo[1 + parambase[f]].ival / 65536;
            i = fontinfo[charbase[f] + mem[q].hh.b1].qqqq;
            w = fontinfo[widthbase[f] + i.b0].ival;
            h = fontinfo[heightbase[f] + (i.b1 - 0) / 16].ival;
            if (h != x) {
                p = hpack(p, 0, 1);
                mem[p + 4].ival = x - h;
            }
            delta = cast(int)(round((w - a) / 2 + h * t - x * s));
            r = newkern(delta);
            mem[r].hh.b1 = cast(ubyte)(2);
            mem[curlist.tailfield].hh.rh = cast(ushort)(r);
            mem[r].hh.rh = cast(ushort)(p);
            curlist.tailfield = newkern(-a - delta);
            mem[curlist.tailfield].hh.b1 = cast(ubyte)(2);
            mem[p].hh.rh = cast(ushort)(curlist.tailfield);
            p = q;
        }
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        curlist.tailfield = p;
        curlist.auxfield.hh.lh = cast(ushort)(1000);
    }
}
/// §1127 — alignerror  (TeX.p:4726)
void alignerror()
{
    if (abs(alignstate) > 2) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1114);
        }
        printcmdchr(curcmd, curchr);
        if (curtok == 1062) {
            helpptr = 6;
            helpline[5] = 1115;
            helpline[4] = 1116;
            helpline[3] = 1117;
            helpline[2] = 1118;
            helpline[1] = 1119;
            helpline[0] = 1120;
        } else {
            helpptr = 5;
            helpline[4] = 1115;
            helpline[3] = 1121;
            helpline[2] = 1118;
            helpline[1] = 1119;
            helpline[0] = 1120;
        }
        error();
    } else {
        backinput();
        if (alignstate < 0) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(657);
            }
            alignstate++;
            curtok = 379;
        } else {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1110);
            }
            alignstate--;
            curtok = 637;
        }
        {
            helpptr = 3;
            helpline[2] = 1111;
            helpline[1] = 1112;
            helpline[0] = 1113;
        }
        inserror();
    }
}
/// §1129 — noalignerror  (TeX.p:4739)
void noalignerror()
{
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(1114);
    }
    printesc(527);
    {
        helpptr = 2;
        helpline[1] = 1122;
        helpline[0] = 1123;
    }
    error();
}
/// §1129 — omiterror  (TeX.p:4742)
void omiterror()
{
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(1114);
    }
    printesc(530);
    {
        helpptr = 2;
        helpline[1] = 1124;
        helpline[0] = 1123;
    }
    error();
}
/// §1131 — doendv  (TeX.p:4745)
void doendv()
{
    baseptr = inputptr;
    inputstack[baseptr] = curinput;
    while (inputstack[baseptr].indexfield != 2 && inputstack[baseptr].locfield == 0 && inputstack[baseptr].statefield == 0) {
        baseptr--;
    }
    if (inputstack[baseptr].indexfield != 2 || inputstack[baseptr].locfield != 0 || inputstack[baseptr].statefield != 0) {
        fatalerror(595);
    }
    if (curgroup == 6) {
        endgraf();
        if (fincol) {
            finrow();
        }
    } else {
        offsave();
    }
}
/// §1135 — cserror  (TeX.p:4752)
void cserror()
{
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(777);
    }
    printesc(505);
    {
        helpptr = 1;
        helpline[0] = 1126;
    }
    error();
}
/// §1136 — pushmath  (TeX.p:4755)
void pushmath(int c)
{
    pushnest();
    curlist.modefield = -203;
    curlist.auxfield.ival = 0;
    newsavelevel(c);
}
/// §1138 — initmath  (TeX.p:4757)
void initmath()
{
    int w;
    int l;
    int s;
    int p;
    int q;
    int f;
    int n;
    int v;
    int d;
    gettoken();
    if (curcmd == 3 && curlist.modefield > 0) {
        if (curlist.headfield == curlist.tailfield) {
            popnest();
            w = -1073741823;
        } else {
            linebreak(eqtb[displaywidowpenaltyCode].ival);
            v = mem[justbox + 4].ival + 2 * fontinfo[6 + parambase[eqtb[curFontLoc].hh.rh]].ival;
            w = -1073741823;
            p = mem[justbox + 5].hh.rh;
            while (p != 0) {
                resume:
                if (p >= himemmin) {
                    f = mem[p].hh.b0;
                    d = fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[p].hh.b1].qqqq.b0].ival;
                    goto done;
                }
                switch (mem[p].hh.b0) {
                case 0:
                    {
                        d = mem[p + 1].ival;
                        goto done;
                    }
                    break;
                case 1:
                    {
                        d = mem[p + 1].ival;
                        goto done;
                    }
                    break;
                case 2:
                    {
                        d = mem[p + 1].ival;
                        goto done;
                    }
                    break;
                case 6:
                    {
                        mem[29988] = mem[p + 1];
                        mem[29988].hh.rh = cast(ushort)(mem[p].hh.rh);
                        p = 29988;
                        goto resume;
                    }
                    break;
                case 11:
                    d = mem[p + 1].ival;
                    break;
                case 9:
                    d = mem[p + 1].ival;
                    break;
                case 10:
                    {
                        q = mem[p + 1].hh.lh;
                        d = mem[q + 1].ival;
                        if (mem[justbox + 5].hh.b0 == 1) {
                            if (mem[justbox + 5].hh.b1 == mem[q].hh.b0 && mem[q + 2].ival != 0) {
                                v = 1073741823;
                            }
                        } else {
                            if (mem[justbox + 5].hh.b0 == 2) {
                                if (mem[justbox + 5].hh.b1 == mem[q].hh.b1 && mem[q + 3].ival != 0) {
                                    v = 1073741823;
                                }
                            }
                        }
                        if (mem[p].hh.b1 >= 100) {
                            goto done;
                        }
                    }
                    break;
                case 8:
                    d = 0;
                    break;
                default:
                    d = 0;
                }
                if (v < 1073741823) {
                    v += d;
                }
                goto done2;
                done:
                if (v < 1073741823) {
                    v += d;
                    w = v;
                } else {
                    w = 1073741823;
                    goto loopDone;
                }
                done2:
                p = mem[p].hh.rh;
            }
            loopDone:
            {}
        }
        if (eqtb[parShapeLoc].hh.rh == 0) {
            if (eqtb[hangindentCode].ival != 0 && (eqtb[hangafterCode].ival >= 0 && curlist.pgfield + 2 > eqtb[hangafterCode].ival || curlist.pgfield + 1 < -eqtb[hangafterCode].ival)) {
                l = eqtb[hsizeCode].ival - abs(eqtb[hangindentCode].ival);
                if (eqtb[hangindentCode].ival > 0) {
                    s = eqtb[hangindentCode].ival;
                } else {
                    s = 0;
                }
            } else {
                l = eqtb[hsizeCode].ival;
                s = 0;
            }
        } else {
            n = mem[eqtb[parShapeLoc].hh.rh].hh.lh;
            if (curlist.pgfield + 2 >= n) {
                p = eqtb[parShapeLoc].hh.rh + 2 * n;
            } else {
                p = eqtb[parShapeLoc].hh.rh + 2 * (curlist.pgfield + 2);
            }
            s = mem[p - 1].ival;
            l = mem[p].ival;
        }
        pushmath(15);
        curlist.modefield = 203;
        eqworddefine(5307, (-1));
        eqworddefine(5843, w);
        eqworddefine(5844, l);
        eqworddefine(5845, s);
        if (eqtb[everydisplayCode].hh.rh != 0) {
            begintokenlist(eqtb[everydisplayCode].hh.rh, 9);
        }
        if (nestptr == 1) {
            buildpage();
        }
    } else {
        backinput();
        {
            pushmath(15);
            eqworddefine(5307, (-1));
            if (eqtb[everymathCode].hh.rh != 0) {
                begintokenlist(eqtb[everymathCode].hh.rh, 8);
            }
        }
    }
}
/// §1142 — starteqno  (TeX.p:4793)
void starteqno()
{
    savestack[saveptr + 0].ival = curchr;
    saveptr++;
    {
        pushmath(15);
        eqworddefine(5307, (-1));
        if (eqtb[everymathCode].hh.rh != 0) {
            begintokenlist(eqtb[everymathCode].hh.rh, 8);
        }
    }
}
/// §1151 — scanmath  (TeX.p:4797)
void scanmath(int p)
{
    int c;
    retry:
    do {
        getxtoken();
    } while (!(curcmd != 10 && curcmd != 0));
    resume:
    switch (curcmd) {
    case 11:
        {
            c = eqtb[mathCodeBase + curchr].hh.rh - 0;
            if (c == 32768) {
                {
                    curcs = curchr + 1;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    xtoken();
                    backinput();
                }
                goto retry;
            }
        }
        break;
    case 12:
        {
            c = eqtb[mathCodeBase + curchr].hh.rh - 0;
            if (c == 32768) {
                {
                    curcs = curchr + 1;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    xtoken();
                    backinput();
                }
                goto retry;
            }
        }
        break;
    case 68:
        {
            c = eqtb[mathCodeBase + curchr].hh.rh - 0;
            if (c == 32768) {
                {
                    curcs = curchr + 1;
                    curcmd = eqtb[curcs].hh.b0;
                    curchr = eqtb[curcs].hh.rh;
                    xtoken();
                    backinput();
                }
                goto retry;
            }
        }
        break;
    case 16:
        {
            scancharnum();
            curchr = curval;
            curcmd = 68;
            goto resume;
        }
        break;
    case 17:
        {
            scanfifteenbitint();
            c = curval;
        }
        break;
    case 69:
        c = curchr;
        break;
    case 15:
        {
            scantwentysevenbitint();
            c = curval / 4096;
        }
        break;
    default:
        {
            backinput();
            scanleftbrace();
            savestack[saveptr + 0].ival = p;
            saveptr++;
            pushmath(9);
            return;
        }
    }
    mem[p].hh.rh = cast(ushort)(1);
    mem[p].hh.b1 = cast(ubyte)(c % 256 + 0);
    if (c >= 28672 && eqtb[famCode].ival >= 0 && eqtb[famCode].ival < 16) {
        mem[p].hh.b0 = cast(ubyte)(eqtb[famCode].ival);
    } else {
        mem[p].hh.b0 = cast(ubyte)(c / 256 % 16);
    }
}
/// §1155 — setmathchar  (TeX.p:4811)
void setmathchar(int c)
{
    int p;
    if (c >= 32768) {
        curcs = curchr + 1;
        curcmd = eqtb[curcs].hh.b0;
        curchr = eqtb[curcs].hh.rh;
        xtoken();
        backinput();
    } else {
        p = newnoad;
        mem[p + 1].hh.rh = cast(ushort)(1);
        mem[p + 1].hh.b1 = cast(ubyte)(c % 256 + 0);
        mem[p + 1].hh.b0 = cast(ubyte)(c / 256 % 16);
        if (c >= 28672) {
            if (eqtb[famCode].ival >= 0 && eqtb[famCode].ival < 16) {
                mem[p + 1].hh.b0 = cast(ubyte)(eqtb[famCode].ival);
            }
            mem[p].hh.b0 = cast(ubyte)(16);
        } else {
            mem[p].hh.b0 = cast(ubyte)(16 + c / 4096);
        }
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        curlist.tailfield = p;
    }
}
/// §1159 — mathlimitswitch  (TeX.p:4819)
void mathlimitswitch()
{
    if (curlist.headfield != curlist.tailfield) {
        if (mem[curlist.tailfield].hh.b0 == 17) {
            mem[curlist.tailfield].hh.b1 = cast(ubyte)(curchr);
            return;
        }
    }
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(1130);
    }
    {
        helpptr = 1;
        helpline[0] = 1131;
    }
    error();
}
/// §1160 — scandelimiter  (TeX.p:4825)
void scandelimiter(int p, bool r)
{
    if (r) {
        scantwentysevenbitint();
    } else {
        do {
            getxtoken();
        } while (!(curcmd != 10 && curcmd != 0));
        switch (curcmd) {
        case 11:
            curval = eqtb[delCodeBase + curchr].ival;
            break;
        case 12:
            curval = eqtb[delCodeBase + curchr].ival;
            break;
        case 15:
            scantwentysevenbitint();
            break;
        default:
            curval = -1;
        }
    }
    if (curval < 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1132);
        }
        {
            helpptr = 6;
            helpline[5] = 1133;
            helpline[4] = 1134;
            helpline[3] = 1135;
            helpline[2] = 1136;
            helpline[1] = 1137;
            helpline[0] = 1138;
        }
        backerror();
        curval = 0;
    }
    mem[p].qqqq.b0 = cast(ubyte)(curval / 1048576 % 16);
    mem[p].qqqq.b1 = cast(ubyte)(curval / 4096 % 256 + 0);
    mem[p].qqqq.b2 = cast(ubyte)(curval / 256 % 16);
    mem[p].qqqq.b3 = cast(ubyte)(curval % 256 + 0);
}
/// §1163 — mathradical  (TeX.p:4837)
void mathradical()
{
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(getnode(5));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    mem[curlist.tailfield].hh.b0 = cast(ubyte)(24);
    mem[curlist.tailfield].hh.b1 = cast(ubyte)(0);
    mem[curlist.tailfield + 1].hh = emptyfield;
    mem[curlist.tailfield + 3].hh = emptyfield;
    mem[curlist.tailfield + 2].hh = emptyfield;
    scandelimiter((curlist.tailfield + 4), true);
    scanmath((curlist.tailfield + 1));
}
/// §1165 — mathac  (TeX.p:4845)
void mathac()
{
    if (curcmd == 45) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1139);
        }
        printesc(523);
        print(1140);
        {
            helpptr = 2;
            helpline[1] = 1141;
            helpline[0] = 1142;
        }
        error();
    }
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(getnode(5));
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    mem[curlist.tailfield].hh.b0 = cast(ubyte)(28);
    mem[curlist.tailfield].hh.b1 = cast(ubyte)(0);
    mem[curlist.tailfield + 1].hh = emptyfield;
    mem[curlist.tailfield + 3].hh = emptyfield;
    mem[curlist.tailfield + 2].hh = emptyfield;
    mem[curlist.tailfield + 4].hh.rh = cast(ushort)(1);
    scanfifteenbitint();
    mem[curlist.tailfield + 4].hh.b1 = cast(ubyte)(curval % 256 + 0);
    if (curval >= 28672 && eqtb[famCode].ival >= 0 && eqtb[famCode].ival < 16) {
        mem[curlist.tailfield + 4].hh.b0 = cast(ubyte)(eqtb[famCode].ival);
    } else {
        mem[curlist.tailfield + 4].hh.b0 = cast(ubyte)(curval / 256 % 16);
    }
    scanmath((curlist.tailfield + 1));
}
/// §1172 — appendchoices  (TeX.p:4860)
void appendchoices()
{
    {
        mem[curlist.tailfield].hh.rh = cast(ushort)(newchoice);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    saveptr++;
    savestack[saveptr - 1].ival = 0;
    pushmath(13);
    scanleftbrace();
}
/// §1184 — finmlist  (TeX.p:4864)
int finmlist(int p)
{
    int q;
    if (curlist.auxfield.ival != 0) {
        mem[curlist.auxfield.ival + 3].hh.rh = cast(ushort)(3);
        mem[curlist.auxfield.ival + 3].hh.lh = cast(ushort)(mem[curlist.headfield].hh.rh);
        if (p == 0) {
            q = curlist.auxfield.ival;
        } else {
            q = mem[curlist.auxfield.ival + 2].hh.lh;
            if (mem[q].hh.b0 != 30) {
                confusion(877);
            }
            mem[curlist.auxfield.ival + 2].hh.lh = cast(ushort)(mem[q].hh.rh);
            mem[q].hh.rh = cast(ushort)(curlist.auxfield.ival);
            mem[curlist.auxfield.ival].hh.rh = cast(ushort)(p);
        }
    } else {
        mem[curlist.tailfield].hh.rh = cast(ushort)(p);
        q = mem[curlist.headfield].hh.rh;
    }
    popnest();
    return q;
}
/// §1185 — buildchoices  (TeX.p:4875)
void buildchoices()
{
    int p;
    unsave();
    p = finmlist(0);
    switch (savestack[saveptr - 1].ival) {
    case 0:
        mem[curlist.tailfield + 1].hh.lh = cast(ushort)(p);
        break;
    case 1:
        mem[curlist.tailfield + 1].hh.rh = cast(ushort)(p);
        break;
    case 2:
        mem[curlist.tailfield + 2].hh.lh = cast(ushort)(p);
        break;
    case 3:
        {
            mem[curlist.tailfield + 2].hh.rh = cast(ushort)(p);
            saveptr--;
            return;
        }
        break;
    default:
        break;
    }
    savestack[saveptr - 1].ival++;
    pushmath(13);
    scanleftbrace();
}
/// §1176 — subsup  (TeX.p:4881)
void subsup()
{
    int t;
    int p;
    t = 0;
    p = 0;
    if (curlist.tailfield != curlist.headfield) {
        if (mem[curlist.tailfield].hh.b0 >= 16 && mem[curlist.tailfield].hh.b0 < 30) {
            p = curlist.tailfield + 2 + curcmd - 7;
            t = mem[p].hh.rh;
        }
    }
    if (p == 0 || t != 0) {
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newnoad);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        p = curlist.tailfield + 2 + curcmd - 7;
        if (t != 0) {
            if (curcmd == 7) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1143);
                }
                {
                    helpptr = 1;
                    helpline[0] = 1144;
                }
            } else {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1145);
                }
                {
                    helpptr = 1;
                    helpline[0] = 1146;
                }
            }
            error();
        }
    }
    scanmath(p);
}
/// §1181 — mathfraction  (TeX.p:4893)
void mathfraction()
{
    int c;
    c = curchr;
    if (curlist.auxfield.ival != 0) {
        if (c >= 3) {
            scandelimiter(29988, false);
            scandelimiter(29988, false);
        }
        if (c % 3 == 0) {
            scandimen(false, false, false);
        }
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1153);
        }
        {
            helpptr = 3;
            helpline[2] = 1154;
            helpline[1] = 1155;
            helpline[0] = 1156;
        }
        error();
    } else {
        curlist.auxfield.ival = getnode(6);
        mem[curlist.auxfield.ival].hh.b0 = cast(ubyte)(25);
        mem[curlist.auxfield.ival].hh.b1 = cast(ubyte)(0);
        mem[curlist.auxfield.ival + 2].hh.rh = cast(ushort)(3);
        mem[curlist.auxfield.ival + 2].hh.lh = cast(ushort)(mem[curlist.headfield].hh.rh);
        mem[curlist.auxfield.ival + 3].hh = emptyfield;
        mem[curlist.auxfield.ival + 4].qqqq = nulldelimiter;
        mem[curlist.auxfield.ival + 5].qqqq = nulldelimiter;
        mem[curlist.headfield].hh.rh = cast(ushort)(0);
        curlist.tailfield = curlist.headfield;
        if (c >= 3) {
            scandelimiter((curlist.auxfield.ival + 4), false);
            scandelimiter((curlist.auxfield.ival + 5), false);
        }
        switch (c % 3) {
        case 0:
            {
                scandimen(false, false, false);
                mem[curlist.auxfield.ival + 1].ival = curval;
            }
            break;
        case 1:
            mem[curlist.auxfield.ival + 1].ival = 1073741824;
            break;
        case 2:
            mem[curlist.auxfield.ival + 1].ival = 0;
            break;
        default:
            break;
        }
    }
}
/// §1191 — mathleftright  (TeX.p:4914)
void mathleftright()
{
    int t;
    int p;
    t = curchr;
    if (t == 31 && curgroup != 16) {
        if (curgroup == 15) {
            scandelimiter(29988, false);
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(777);
            }
            printesc(877);
            {
                helpptr = 1;
                helpline[0] = 1157;
            }
            error();
        } else {
            offsave();
        }
    } else {
        p = newnoad;
        mem[p].hh.b0 = cast(ubyte)(t);
        scandelimiter((p + 1), false);
        if (t == 30) {
            pushmath(16);
            mem[curlist.headfield].hh.rh = cast(ushort)(p);
            curlist.tailfield = p;
        } else {
            p = finmlist(p);
            unsave();
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newnoad);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            mem[curlist.tailfield].hh.b0 = cast(ubyte)(23);
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(3);
            mem[curlist.tailfield + 1].hh.lh = cast(ushort)(p);
        }
    }
}
/// §1194 — aftermath  (TeX.p:4927)
void aftermath()
{
    bool l;
    bool danger;
    int m;
    int p;
    int a;
    int b;
    int w;
    int z;
    int e;
    int q;
    int d;
    int s;
    int g1;
    int g2;
    int r;
    int t;
    danger = false;
    if (fontparams[eqtb[mathSymbolFontLoc].hh.rh] < 22 || fontparams[eqtb[scriptFontBase + symbolFamily].hh.rh] < 22 || fontparams[eqtb[scriptScriptFontBase + symbolFamily].hh.rh] < 22) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1158);
        }
        {
            helpptr = 3;
            helpline[2] = 1159;
            helpline[1] = 1160;
            helpline[0] = 1161;
        }
        error();
        flushmath();
        danger = true;
    } else {
        if (fontparams[eqtb[mathExtensionFontLoc].hh.rh] < 13 || fontparams[eqtb[scriptFontBase + extensionFamily].hh.rh] < 13 || fontparams[eqtb[scriptScriptFontBase + extensionFamily].hh.rh] < 13) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1162);
            }
            {
                helpptr = 3;
                helpline[2] = 1163;
                helpline[1] = 1164;
                helpline[0] = 1165;
            }
            error();
            flushmath();
            danger = true;
        }
    }
    m = curlist.modefield;
    l = false;
    p = finmlist(0);
    if (curlist.modefield == -m) {
        {
            getxtoken();
            if (curcmd != 3) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1166);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1167;
                    helpline[0] = 1168;
                }
                backerror();
            }
        }
        curmlist = p;
        curstyle = 2;
        mlistpenalties = false;
        mlisttohlist();
        a = hpack(mem[tempHead].hh.rh, 0, 1);
        unsave();
        saveptr--;
        if (savestack[saveptr + 0].ival == 1) {
            l = true;
        }
        danger = false;
        if (fontparams[eqtb[mathSymbolFontLoc].hh.rh] < 22 || fontparams[eqtb[scriptFontBase + symbolFamily].hh.rh] < 22 || fontparams[eqtb[scriptScriptFontBase + symbolFamily].hh.rh] < 22) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1158);
            }
            {
                helpptr = 3;
                helpline[2] = 1159;
                helpline[1] = 1160;
                helpline[0] = 1161;
            }
            error();
            flushmath();
            danger = true;
        } else {
            if (fontparams[eqtb[mathExtensionFontLoc].hh.rh] < 13 || fontparams[eqtb[scriptFontBase + extensionFamily].hh.rh] < 13 || fontparams[eqtb[scriptScriptFontBase + extensionFamily].hh.rh] < 13) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1162);
                }
                {
                    helpptr = 3;
                    helpline[2] = 1163;
                    helpline[1] = 1164;
                    helpline[0] = 1165;
                }
                error();
                flushmath();
                danger = true;
            }
        }
        m = curlist.modefield;
        p = finmlist(0);
    } else {
        a = 0;
    }
    if (m < 0) {
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newmath(eqtb[mathsurroundCode].ival, 0));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        curmlist = p;
        curstyle = 2;
        mlistpenalties = curlist.modefield > 0;
        mlisttohlist();
        mem[curlist.tailfield].hh.rh = cast(ushort)(mem[tempHead].hh.rh);
        while (mem[curlist.tailfield].hh.rh != 0) {
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newmath(eqtb[mathsurroundCode].ival, 1));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        curlist.auxfield.hh.lh = cast(ushort)(1000);
        unsave();
    } else {
        if (a == 0) {
            getxtoken();
            if (curcmd != 3) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1166);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1167;
                    helpline[0] = 1168;
                }
                backerror();
            }
        }
        curmlist = p;
        curstyle = 0;
        mlistpenalties = false;
        mlisttohlist();
        p = mem[tempHead].hh.rh;
        adjusttail = adjustHead;
        b = hpack(p, 0, 1);
        p = mem[b + 5].hh.rh;
        t = adjusttail;
        adjusttail = 0;
        w = mem[b + 1].ival;
        z = eqtb[displaywidthCode].ival;
        s = eqtb[displayindentCode].ival;
        if (a == 0 || danger) {
            e = 0;
            q = 0;
        } else {
            e = mem[a + 1].ival;
            q = e + fontinfo[6 + parambase[eqtb[mathSymbolFontLoc].hh.rh]].ival;
        }
        if (w + q > z) {
            if (e != 0 && (w - totalshrink[0] + q <= z || totalshrink[1] != 0 || totalshrink[2] != 0 || totalshrink[3] != 0)) {
                freenode(b, 7);
                b = hpack(p, z - q, 0);
            } else {
                e = 0;
                if (w > z) {
                    freenode(b, 7);
                    b = hpack(p, z, 0);
                }
            }
            w = mem[b + 1].ival;
        }
        d = half(z - w);
        if (e > 0 && d < 2 * e) {
            d = half(z - w - e);
            if (p != 0) {
                if (!(p >= himemmin)) {
                    if (mem[p].hh.b0 == 10) {
                        d = 0;
                    }
                }
            }
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(eqtb[predisplaypenaltyCode].ival));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        if (d + s <= eqtb[predisplaysizeCode].ival || l) {
            g1 = 3;
            g2 = 4;
        } else {
            g1 = 5;
            g2 = 6;
        }
        if (l && e == 0) {
            mem[a + 4].ival = s;
            appendtovlist(a);
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(10000));
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
        } else {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newparamglue(g1));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        if (e != 0) {
            r = newkern(z - w - e - d);
            if (l) {
                mem[a].hh.rh = cast(ushort)(r);
                mem[r].hh.rh = cast(ushort)(b);
                b = a;
                d = 0;
            } else {
                mem[b].hh.rh = cast(ushort)(r);
                mem[r].hh.rh = cast(ushort)(a);
            }
            b = hpack(b, 0, 1);
        }
        mem[b + 4].ival = s + d;
        appendtovlist(b);
        if (a != 0 && e == 0 && !l) {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(10000));
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            mem[a + 4].ival = s + z - mem[a + 1].ival;
            appendtovlist(a);
            g2 = 0;
        }
        if (t != adjustHead) {
            mem[curlist.tailfield].hh.rh = cast(ushort)(mem[adjustHead].hh.rh);
            curlist.tailfield = t;
        }
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newpenalty(eqtb[postdisplaypenaltyCode].ival));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        if (g2 > 0) {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newparamglue(g2));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        resumeafterdisplay();
    }
}
/// §800 — resumeafterdisplay  (TeX.p:3382)
void resumeafterdisplay()
{
    if (curgroup != 15) {
        confusion(1169);
    }
    unsave();
    curlist.pgfield += 3;
    pushnest();
    curlist.modefield = 102;
    curlist.auxfield.hh.lh = cast(ushort)(1000);
    if (eqtb[languageCode].ival <= 0) {
        curlang = 0;
    } else {
        if (eqtb[languageCode].ival > 255) {
            curlang = 0;
        } else {
            curlang = eqtb[languageCode].ival;
        }
    }
    curlist.auxfield.hh.rh = cast(ushort)(curlang);
    curlist.pgfield = (normmin(eqtb[lefthyphenminCode].ival) * 64 + normmin(eqtb[righthyphenminCode].ival)) * 65536 + curlang;
    {
        getxtoken();
        if (curcmd != 10) {
            backinput();
        }
    }
    if (nestptr == 1) {
        buildpage();
    }
}
/// §1215 — getrtoken  (TeX.p:5015)
void getrtoken()
{
    retry:
    do {
        gettoken();
    } while (!(curtok != 2592));
    if (curcs == 0 || curcs > frozenBase) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1184);
        }
        {
            helpptr = 5;
            helpline[4] = 1185;
            helpline[3] = 1186;
            helpline[2] = 1187;
            helpline[1] = 1188;
            helpline[0] = 1189;
        }
        if (curcs == 0) {
            backinput();
        }
        curtok = 6709;
        inserror();
        goto retry;
    }
}
/// §1229 — trapzeroglue  (TeX.p:5021)
void trapzeroglue()
{
    if (mem[curval + 1].ival == 0 && mem[curval + 2].ival == 0 && mem[curval + 3].ival == 0) {
        mem[0].hh.rh = cast(ushort)(mem[0].hh.rh + 1);
        deleteglueref(curval);
        curval = 0;
    }
}
/// §1236 — doregistercommand  (TeX.p:5025)
void doregistercommand(int a)
{
    int l;
    int q;
    int r;
    int s;
    int p;
    q = curcmd;
    {
        if (q != 89) {
            getxtoken();
            if (curcmd >= 73 && curcmd <= 76) {
                l = curchr;
                p = curcmd - 73;
                goto done;
            }
            if (curcmd != 89) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(685);
                }
                printcmdchr(curcmd, curchr);
                print(686);
                printcmdchr(q, 0);
                {
                    helpptr = 1;
                    helpline[0] = 1210;
                }
                error();
                return;
            }
        }
        p = curchr;
        scaneightbitint();
        switch (p) {
        case 0:
            l = curval + 5318;
            break;
        case 1:
            l = curval + 5851;
            break;
        case 2:
            l = curval + 2900;
            break;
        case 3:
            l = curval + 3156;
            break;
        default:
            break;
        }
    }
    done:
    {}
    if (q == 89) {
        scanoptionalequals();
    } else {
        if (scankeyword(1206)) {
            {}
        }
    }
    aritherror = false;
    if (q < 91) {
        if (p < 2) {
            if (p == 0) {
                scanint();
            } else {
                scandimen(false, false, false);
            }
            if (q == 90) {
                curval += eqtb[l].ival;
            }
        } else {
            scanglue(p);
            if (q == 90) {
                q = newspec(curval);
                r = eqtb[l].hh.rh;
                deleteglueref(curval);
                mem[q + 1].ival += mem[r + 1].ival;
                if (mem[q + 2].ival == 0) {
                    mem[q].hh.b0 = cast(ubyte)(0);
                }
                if (mem[q].hh.b0 == mem[r].hh.b0) {
                    mem[q + 2].ival += mem[r + 2].ival;
                } else {
                    if (mem[q].hh.b0 < mem[r].hh.b0 && mem[r + 2].ival != 0) {
                        mem[q + 2].ival = mem[r + 2].ival;
                        mem[q].hh.b0 = cast(ubyte)(mem[r].hh.b0);
                    }
                }
                if (mem[q + 3].ival == 0) {
                    mem[q].hh.b1 = cast(ubyte)(0);
                }
                if (mem[q].hh.b1 == mem[r].hh.b1) {
                    mem[q + 3].ival += mem[r + 3].ival;
                } else {
                    if (mem[q].hh.b1 < mem[r].hh.b1 && mem[r + 3].ival != 0) {
                        mem[q + 3].ival = mem[r + 3].ival;
                        mem[q].hh.b1 = cast(ubyte)(mem[r].hh.b1);
                    }
                }
                curval = q;
            }
        }
    } else {
        scanint();
        if (p < 2) {
            if (q == 91) {
                if (p == 0) {
                    curval = multandadd(eqtb[l].ival, curval, 0, 2147483647);
                } else {
                    curval = multandadd(eqtb[l].ival, curval, 0, 1073741823);
                }
            } else {
                curval = xovern(eqtb[l].ival, curval);
            }
        } else {
            s = eqtb[l].hh.rh;
            r = newspec(s);
            if (q == 91) {
                mem[r + 1].ival = multandadd(mem[s + 1].ival, curval, 0, 1073741823);
                mem[r + 2].ival = multandadd(mem[s + 2].ival, curval, 0, 1073741823);
                mem[r + 3].ival = multandadd(mem[s + 3].ival, curval, 0, 1073741823);
            } else {
                mem[r + 1].ival = xovern(mem[s + 1].ival, curval);
                mem[r + 2].ival = xovern(mem[s + 2].ival, curval);
                mem[r + 3].ival = xovern(mem[s + 3].ival, curval);
            }
            curval = r;
        }
    }
    if (aritherror) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1207);
        }
        {
            helpptr = 2;
            helpline[1] = 1208;
            helpline[0] = 1209;
        }
        if (p >= 2) {
            deleteglueref(curval);
        }
        error();
        return;
    }
    if (p < 2) {
        if (a >= 4) {
            geqworddefine(l, curval);
        } else {
            eqworddefine(l, curval);
        }
    } else {
        trapzeroglue();
        if (a >= 4) {
            geqdefine(l, 117, curval);
        } else {
            eqdefine(l, 117, curval);
        }
    }
}
/// §1243 — alteraux  (TeX.p:5066)
void alteraux()
{
    int c;
    if (curchr != abs(curlist.modefield)) {
        reportillegalcase();
    } else {
        c = curchr;
        scanoptionalequals();
        if (c == 1) {
            scandimen(false, false, false);
            curlist.auxfield.ival = curval;
        } else {
            scanint();
            if (curval <= 0 || curval > 32767) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1213);
                }
                {
                    helpptr = 1;
                    helpline[0] = 1214;
                }
                interror(curval);
            } else {
                curlist.auxfield.hh.lh = cast(ushort)(curval);
            }
        }
    }
}
/// §1244 — alterprevgraf  (TeX.p:5074)
void alterprevgraf()
{
    int p;
    nest[nestptr] = curlist;
    p = nestptr;
    while (abs(nest[p].modefield) != 1) {
        p--;
    }
    scanoptionalequals();
    scanint();
    if (curval < 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(955);
        }
        printesc(532);
        {
            helpptr = 1;
            helpline[0] = 1215;
        }
        interror(curval);
    } else {
        nest[p].pgfield = curval;
        curlist = nest[nestptr];
    }
}
/// §1245 — alterpagesofar  (TeX.p:5080)
void alterpagesofar()
{
    int c;
    c = curchr;
    scanoptionalequals();
    scandimen(false, false, false);
    pagesofar[c] = curval;
}
/// §1246 — alterinteger  (TeX.p:5083)
void alterinteger()
{
    int c;
    c = curchr;
    scanoptionalequals();
    scanint();
    if (c == 0) {
        deadcycles = curval;
    } else {
        insertpenalties = curval;
    }
}
/// §1247 — alterboxdimen  (TeX.p:5086)
void alterboxdimen()
{
    int c;
    int b;
    c = curchr;
    scaneightbitint();
    b = curval;
    scanoptionalequals();
    scandimen(false, false, false);
    if (eqtb[boxBase + b].hh.rh != 0) {
        mem[eqtb[boxBase + b].hh.rh + c].ival = curval;
    }
}
/// §1257 — newfont  (TeX.p:5090)
void newfont(int a)
{
    int u;
    int s;
    int f;
    int t;
    int oldsetting;
    int flushablestring;
    if (jobname == 0) {
        openlogfile();
    }
    getrtoken();
    u = curcs;
    if (u >= 514) {
        t = hash[u].rh;
    } else {
        if (u >= 257) {
            if (u == 513) {
                t = 1219;
            } else {
                t = u - 257;
            }
        } else {
            oldsetting = selector;
            selector = 21;
            print(1219);
            print((u - 1));
            selector = oldsetting;
            {
                if (poolptr + 1 > poolsize) {
                    overflow(257, (poolsize - initpoolptr));
                }
            }
            t = makestring;
        }
    }
    if (a >= 4) {
        geqdefine(u, 87, 0);
    } else {
        eqdefine(u, 87, 0);
    }
    scanoptionalequals();
    scanfilename();
    nameinprogress = true;
    if (scankeyword(1220)) {
        scandimen(false, false, false);
        s = curval;
        if (s <= 0 || s >= 134217728) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1222);
            }
            printscaled(s);
            print(1223);
            {
                helpptr = 2;
                helpline[1] = 1224;
                helpline[0] = 1225;
            }
            error();
            s = 10 * 65536;
        }
    } else {
        if (scankeyword(1221)) {
            scanint();
            s = -curval;
            if (curval <= 0 || curval > 32768) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(552);
                }
                {
                    helpptr = 1;
                    helpline[0] = 553;
                }
                interror(curval);
                s = -1000;
            }
        } else {
            s = -1000;
        }
    }
    nameinprogress = false;
    flushablestring = strptr - 1;
    for (f = 1; f <= fontptr; f++) {
        if (streqstr(fontname[f], curname) && streqstr(fontarea[f], curarea)) {
            if (curname == flushablestring) {
                {
                    strptr--;
                    poolptr = strstart[strptr];
                }
                curname = fontname[f];
            }
            if (s > 0) {
                if (s == fontsize[f]) {
                    goto done;
                }
            } else {
                if (fontsize[f] == xnoverd(fontdsize[f], -s, 1000)) {
                    goto done;
                }
            }
        }
    }
    f = readfontinfo(u, curname, curarea, s);
    done:
    eqtb[u].hh.rh = cast(ushort)(f);
    eqtb[fontNameBase + f] = eqtb[u];
    hash[fontNameBase + f].rh = cast(ushort)(t);
}
/// §1265 — newinteraction  (TeX.p:5118)
void newinteraction()
{
    println();
    interaction = curchr;
    if (interaction == 0) {
        selector = 16;
    } else {
        selector = 17;
    }
    if (logopened) {
        selector += 2;
    }
}
/// §75 — prefixedcommand  (TeX.p:5122)
void prefixedcommand()
{
    int a;
    int f;
    int j;
    int k;
    int p;
    int q;
    int n;
    bool e;
    a = 0;
    while (curcmd == 93) {
        if (!((a / curchr & 1) != 0)) {
            a += curchr;
        }
        do {
            getxtoken();
        } while (!(curcmd != 10 && curcmd != 0));
        if (curcmd <= 70) {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1179);
            }
            printcmdchr(curcmd, curchr);
            printchar(39);
            {
                helpptr = 1;
                helpline[0] = 1180;
            }
            backerror();
            return;
        }
    }
    if (curcmd != 97 && a % 4 != 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(685);
        }
        printesc(1171);
        print(1181);
        printesc(1172);
        print(1182);
        printcmdchr(curcmd, curchr);
        printchar(39);
        {
            helpptr = 1;
            helpline[0] = 1183;
        }
        error();
    }
    if (eqtb[globaldefsCode].ival != 0) {
        if (eqtb[globaldefsCode].ival < 0) {
            if (a >= 4) {
                a -= 4;
            }
        } else {
            if (!(a >= 4)) {
                a += 4;
            }
        }
    }
    switch (curcmd) {
    case 87:
        if (a >= 4) {
            geqdefine(3934, 120, curchr);
        } else {
            eqdefine(3934, 120, curchr);
        }
        break;
    case 97:
        {
            if ((curchr & 1) != 0 && !(a >= 4) && eqtb[globaldefsCode].ival >= 0) {
                a += 4;
            }
            e = curchr >= 2;
            getrtoken();
            p = curcs;
            q = scantoks(true, e);
            if (a >= 4) {
                geqdefine(p, (111 + (a % 4)), defref);
            } else {
                eqdefine(p, (111 + (a % 4)), defref);
            }
        }
        break;
    case 94:
        {
            n = curchr;
            getrtoken();
            p = curcs;
            if (n == 0) {
                do {
                    gettoken();
                } while (!(curcmd != 10));
                if (curtok == 3133) {
                    gettoken();
                    if (curcmd == 10) {
                        gettoken();
                    }
                }
            } else {
                gettoken();
                q = curtok;
                gettoken();
                backinput();
                curtok = q;
                backinput();
            }
            if (curcmd >= 111) {
                mem[curchr].hh.lh = cast(ushort)(mem[curchr].hh.lh + 1);
            }
            if (a >= 4) {
                geqdefine(p, curcmd, curchr);
            } else {
                eqdefine(p, curcmd, curchr);
            }
        }
        break;
    case 95:
        {
            n = curchr;
            getrtoken();
            p = curcs;
            if (a >= 4) {
                geqdefine(p, 0, 256);
            } else {
                eqdefine(p, 0, 256);
            }
            scanoptionalequals();
            switch (n) {
            case 0:
                {
                    scancharnum();
                    if (a >= 4) {
                        geqdefine(p, 68, curval);
                    } else {
                        eqdefine(p, 68, curval);
                    }
                }
                break;
            case 1:
                {
                    scanfifteenbitint();
                    if (a >= 4) {
                        geqdefine(p, 69, curval);
                    } else {
                        eqdefine(p, 69, curval);
                    }
                }
                break;
            default:
                {
                    scaneightbitint();
                    switch (n) {
                    case 2:
                        if (a >= 4) {
                            geqdefine(p, 73, (5318 + curval));
                        } else {
                            eqdefine(p, 73, (5318 + curval));
                        }
                        break;
                    case 3:
                        if (a >= 4) {
                            geqdefine(p, 74, (5851 + curval));
                        } else {
                            eqdefine(p, 74, (5851 + curval));
                        }
                        break;
                    case 4:
                        if (a >= 4) {
                            geqdefine(p, 75, (2900 + curval));
                        } else {
                            eqdefine(p, 75, (2900 + curval));
                        }
                        break;
                    case 5:
                        if (a >= 4) {
                            geqdefine(p, 76, (3156 + curval));
                        } else {
                            eqdefine(p, 76, (3156 + curval));
                        }
                        break;
                    case 6:
                        if (a >= 4) {
                            geqdefine(p, 72, (3422 + curval));
                        } else {
                            eqdefine(p, 72, (3422 + curval));
                        }
                        break;
                    default:
                        break;
                    }
                }
            }
        }
        break;
    case 96:
        {
            scanint();
            n = curval;
            if (!scankeyword(842)) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1073);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1200;
                    helpline[0] = 1201;
                }
                error();
            }
            getrtoken();
            p = curcs;
            readtoks(n, p);
            if (a >= 4) {
                geqdefine(p, 111, curval);
            } else {
                eqdefine(p, 111, curval);
            }
        }
        break;
    case 71:
        {
            q = curcs;
            if (curcmd == 71) {
                scaneightbitint();
                p = 3422 + curval;
            } else {
                p = curchr;
            }
            scanoptionalequals();
            do {
                getxtoken();
            } while (!(curcmd != 10 && curcmd != 0));
            if (curcmd != 1) {
                if (curcmd == 71) {
                    scaneightbitint();
                    curcmd = 72;
                    curchr = 3422 + curval;
                }
                if (curcmd == 72) {
                    q = eqtb[curchr].hh.rh;
                    if (q == 0) {
                        if (a >= 4) {
                            geqdefine(p, 101, 0);
                        } else {
                            eqdefine(p, 101, 0);
                        }
                    } else {
                        mem[q].hh.lh = cast(ushort)(mem[q].hh.lh + 1);
                        if (a >= 4) {
                            geqdefine(p, 111, q);
                        } else {
                            eqdefine(p, 111, q);
                        }
                    }
                    goto switchDone;
                }
            }
            backinput();
            curcs = q;
            q = scantoks(false, false);
            if (mem[defref].hh.rh == 0) {
                if (a >= 4) {
                    geqdefine(p, 101, 0);
                } else {
                    eqdefine(p, 101, 0);
                }
                {
                    mem[defref].hh.rh = cast(ushort)(avail);
                    avail = defref;
                }
            } else {
                if (p == 3413) {
                    mem[q].hh.rh = cast(ushort)(getavail);
                    q = mem[q].hh.rh;
                    mem[q].hh.lh = cast(ushort)(637);
                    q = getavail;
                    mem[q].hh.lh = cast(ushort)(379);
                    mem[q].hh.rh = cast(ushort)(mem[defref].hh.rh);
                    mem[defref].hh.rh = cast(ushort)(q);
                }
                if (a >= 4) {
                    geqdefine(p, 111, defref);
                } else {
                    eqdefine(p, 111, defref);
                }
            }
        }
        break;
    case 72:
        {
            q = curcs;
            if (curcmd == 71) {
                scaneightbitint();
                p = 3422 + curval;
            } else {
                p = curchr;
            }
            scanoptionalequals();
            do {
                getxtoken();
            } while (!(curcmd != 10 && curcmd != 0));
            if (curcmd != 1) {
                if (curcmd == 71) {
                    scaneightbitint();
                    curcmd = 72;
                    curchr = 3422 + curval;
                }
                if (curcmd == 72) {
                    q = eqtb[curchr].hh.rh;
                    if (q == 0) {
                        if (a >= 4) {
                            geqdefine(p, 101, 0);
                        } else {
                            eqdefine(p, 101, 0);
                        }
                    } else {
                        mem[q].hh.lh = cast(ushort)(mem[q].hh.lh + 1);
                        if (a >= 4) {
                            geqdefine(p, 111, q);
                        } else {
                            eqdefine(p, 111, q);
                        }
                    }
                    goto switchDone;
                }
            }
            backinput();
            curcs = q;
            q = scantoks(false, false);
            if (mem[defref].hh.rh == 0) {
                if (a >= 4) {
                    geqdefine(p, 101, 0);
                } else {
                    eqdefine(p, 101, 0);
                }
                {
                    mem[defref].hh.rh = cast(ushort)(avail);
                    avail = defref;
                }
            } else {
                if (p == 3413) {
                    mem[q].hh.rh = cast(ushort)(getavail);
                    q = mem[q].hh.rh;
                    mem[q].hh.lh = cast(ushort)(637);
                    q = getavail;
                    mem[q].hh.lh = cast(ushort)(379);
                    mem[q].hh.rh = cast(ushort)(mem[defref].hh.rh);
                    mem[defref].hh.rh = cast(ushort)(q);
                }
                if (a >= 4) {
                    geqdefine(p, 111, defref);
                } else {
                    eqdefine(p, 111, defref);
                }
            }
        }
        break;
    case 73:
        {
            p = curchr;
            scanoptionalequals();
            scanint();
            if (a >= 4) {
                geqworddefine(p, curval);
            } else {
                eqworddefine(p, curval);
            }
        }
        break;
    case 74:
        {
            p = curchr;
            scanoptionalequals();
            scandimen(false, false, false);
            if (a >= 4) {
                geqworddefine(p, curval);
            } else {
                eqworddefine(p, curval);
            }
        }
        break;
    case 75:
        {
            p = curchr;
            n = curcmd;
            scanoptionalequals();
            if (n == 76) {
                scanglue(3);
            } else {
                scanglue(2);
            }
            trapzeroglue();
            if (a >= 4) {
                geqdefine(p, 117, curval);
            } else {
                eqdefine(p, 117, curval);
            }
        }
        break;
    case 76:
        {
            p = curchr;
            n = curcmd;
            scanoptionalequals();
            if (n == 76) {
                scanglue(3);
            } else {
                scanglue(2);
            }
            trapzeroglue();
            if (a >= 4) {
                geqdefine(p, 117, curval);
            } else {
                eqdefine(p, 117, curval);
            }
        }
        break;
    case 85:
        {
            if (curchr == 3983) {
                n = 15;
            } else {
                if (curchr == 5007) {
                    n = 32768;
                } else {
                    if (curchr == 4751) {
                        n = 32767;
                    } else {
                        if (curchr == 5574) {
                            n = 16777215;
                        } else {
                            n = 255;
                        }
                    }
                }
            }
            p = curchr;
            scancharnum();
            p += curval;
            scanoptionalequals();
            scanint();
            if (curval < 0 && p < 5574 || curval > n) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1202);
                }
                printint(curval);
                if (p < 5574) {
                    print(1203);
                } else {
                    print(1204);
                }
                printint(n);
                {
                    helpptr = 1;
                    helpline[0] = 1205;
                }
                error();
                curval = 0;
            }
            if (p < 5007) {
                if (a >= 4) {
                    geqdefine(p, 120, curval);
                } else {
                    eqdefine(p, 120, curval);
                }
            } else {
                if (p < 5574) {
                    if (a >= 4) {
                        geqdefine(p, 120, (curval + 0));
                    } else {
                        eqdefine(p, 120, (curval + 0));
                    }
                } else {
                    if (a >= 4) {
                        geqworddefine(p, curval);
                    } else {
                        eqworddefine(p, curval);
                    }
                }
            }
        }
        break;
    case 86:
        {
            p = curchr;
            scanfourbitint();
            p += curval;
            scanoptionalequals();
            scanfontident();
            if (a >= 4) {
                geqdefine(p, 120, curval);
            } else {
                eqdefine(p, 120, curval);
            }
        }
        break;
    case 89:
        doregistercommand(a);
        break;
    case 90:
        doregistercommand(a);
        break;
    case 91:
        doregistercommand(a);
        break;
    case 92:
        doregistercommand(a);
        break;
    case 98:
        {
            scaneightbitint();
            if (a >= 4) {
                n = 256 + curval;
            } else {
                n = curval;
            }
            scanoptionalequals();
            if (setboxallowed) {
                scanbox((1073741824 + n));
            } else {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(680);
                }
                printesc(536);
                {
                    helpptr = 2;
                    helpline[1] = 1211;
                    helpline[0] = 1212;
                }
                error();
            }
        }
        break;
    case 79:
        alteraux();
        break;
    case 80:
        alterprevgraf();
        break;
    case 81:
        alterpagesofar();
        break;
    case 82:
        alterinteger();
        break;
    case 83:
        alterboxdimen();
        break;
    case 84:
        {
            scanoptionalequals();
            scanint();
            n = curval;
            if (n <= 0) {
                p = 0;
            } else {
                p = getnode(2 * n + 1);
                mem[p].hh.lh = cast(ushort)(n);
                for (j = 1; j <= n; j++) {
                    scandimen(false, false, false);
                    mem[((p + (2 * j)) - 1)].ival = curval;
                    scandimen(false, false, false);
                    mem[(p + (2 * j))].ival = curval;
                }
            }
            if (a >= 4) {
                geqdefine(3412, 118, p);
            } else {
                eqdefine(3412, 118, p);
            }
        }
        break;
    case 99:
        if (curchr == 1) {
            newpatterns();
            goto switchDone;
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1216);
            }
            helpptr = 0;
            error();
            do {
                gettoken();
            } while (!(curcmd == 2));
            return;
        } else {
            newhyphexceptions();
            goto switchDone;
        }
        break;
    case 77:
        {
            findfontdimen(true);
            k = curval;
            scanoptionalequals();
            scandimen(false, false, false);
            fontinfo[k].ival = curval;
        }
        break;
    case 78:
        {
            n = curchr;
            scanfontident();
            f = curval;
            scanoptionalequals();
            scanint();
            if (n == 0) {
                hyphenchar[f] = curval;
            } else {
                skewchar[f] = curval;
            }
        }
        break;
    case 88:
        newfont(a);
        break;
    case 100:
        newinteraction();
        break;
    default:
        confusion(1178);
    }
    switchDone:
    if (aftertoken != 0) {
        curtok = aftertoken;
        backinput();
        aftertoken = 0;
    }
}
/// §800 — doassignments  (TeX.p:3381)
void doassignments()
{
    while (true) {
        do {
            getxtoken();
        } while (!(curcmd != 10 && curcmd != 0));
        if (curcmd <= 70) {
            return;
        }
        setboxallowed = false;
        prefixedcommand();
        setboxallowed = true;
    }
}
/// §1275 — openorclosein  (TeX.p:5237)
void openorclosein()
{
    int c;
    int n;
    c = curchr;
    scanfourbitint();
    n = curval;
    if (readopen[n] != 2) {
        aclose(readfile[n]);
        readopen[n] = 2;
    }
    if (c != 0) {
        scanoptionalequals();
        scanfilename();
        if (curext == 338) {
            curext = 791;
        }
        packfilename(curname, curarea, curext);
        if (aopenin(readfile[n])) {
            readopen[n] = 1;
        }
    }
}
/// §1279 — issuemessage  (TeX.p:5243)
void issuemessage()
{
    int oldsetting;
    int c;
    int s;
    c = curchr;
    mem[29988].hh.rh = cast(ushort)(scantoks(false, true));
    oldsetting = selector;
    selector = 21;
    tokenshow(defref);
    selector = oldsetting;
    flushlist(defref);
    {
        if (poolptr + 1 > poolsize) {
            overflow(257, (poolsize - initpoolptr));
        }
    }
    s = makestring;
    if (c == 0) {
        if (termoffset + (strstart[s + 1] - strstart[s]) > maxprintline - 2) {
            println();
        } else {
            if (termoffset > 0 || fileoffset > 0) {
                printchar(32);
            }
        }
        slowprint(s);
        break_(termout);
    } else {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(338);
        }
        slowprint(s);
        if (eqtb[errhelpCode].hh.rh != 0) {
            useerrhelp = true;
        } else {
            if (longhelpseen) {
                helpptr = 1;
                helpline[0] = 1232;
            } else {
                if (interaction < 3) {
                    longhelpseen = true;
                }
                {
                    helpptr = 4;
                    helpline[3] = 1233;
                    helpline[2] = 1234;
                    helpline[1] = 1235;
                    helpline[0] = 1236;
                }
            }
        }
        error();
        useerrhelp = false;
    }
    {
        strptr--;
        poolptr = strstart[strptr];
    }
}
/// §1288 — shiftcase  (TeX.p:5260)
void shiftcase()
{
    int b;
    int p;
    int t;
    int c;
    b = curchr;
    p = scantoks(false, false);
    p = mem[defref].hh.rh;
    while (p != 0) {
        t = mem[p].hh.lh;
        if (t < 4352) {
            c = t % 256;
            if (eqtb[b + c].hh.rh != 0) {
                mem[p].hh.lh = cast(ushort)(t - c + eqtb[b + c].hh.rh);
            }
        }
        p = mem[p].hh.rh;
    }
    begintokenlist(mem[defref].hh.rh, 3);
    {
        mem[defref].hh.rh = cast(ushort)(avail);
        avail = defref;
    }
}
/// §1293 — showwhatever  (TeX.p:5267)
void showwhatever()
{
    int p;
    switch (curchr) {
    case 3:
        {
            begindiagnostic();
            showactivities();
        }
        break;
    case 1:
        {
            scaneightbitint();
            begindiagnostic();
            printnl(1254);
            printint(curval);
            printchar(61);
            if (eqtb[boxBase + curval].hh.rh == 0) {
                print(410);
            } else {
                showbox(eqtb[(boxBase + curval)].hh.rh);
            }
        }
        break;
    case 0:
        {
            gettoken();
            if (interaction == 3) {
                {}
            }
            printnl(1248);
            if (curcs != 0) {
                sprintcs(curcs);
                printchar(61);
            }
            printmeaning();
            goto done;
        }
        break;
    default:
        {
            p = thetoks;
            if (interaction == 3) {
                {}
            }
            printnl(1248);
            tokenshow(tempHead);
            flushlist(mem[tempHead].hh.rh);
            goto done;
        }
    }
    enddiagnostic(true);
    {
        if (interaction == 3) {
            {}
        }
        printnl(262);
        print(1255);
    }
    if (selector == 19) {
        if (eqtb[tracingonlineCode].ival <= 0) {
            selector = 17;
            print(1256);
            selector = 19;
        }
    }
    done:
    if (interaction < 3) {
        helpptr = 0;
        errorcount--;
    } else {
        if (eqtb[tracingonlineCode].ival > 0) {
            helpptr = 3;
            helpline[2] = 1243;
            helpline[1] = 1244;
            helpline[0] = 1245;
        } else {
            helpptr = 5;
            helpline[4] = 1243;
            helpline[3] = 1244;
            helpline[2] = 1245;
            helpline[1] = 1246;
            helpline[0] = 1247;
        }
    }
    error();
}
/// §1302 — storefmtfile  (TeX.p:5286)
void storefmtfile()
{
    int j;
    int k;
    int l;
    int p;
    int q;
    int x;
    fourquarters w;
    if (saveptr != 0) {
        {
            if (interaction == 3) {
                {}
            }
            printnl(262);
            print(1258);
        }
        {
            helpptr = 1;
            helpline[0] = 1259;
        }
        {
            if (interaction == 3) {
                interaction = 2;
            }
            if (logopened) {
                error();
            }
            history = 3;
            jumpout();
        }
    }
    selector = 21;
    print(1272);
    print(jobname);
    printchar(32);
    printint(eqtb[yearCode].ival);
    printchar(46);
    printint(eqtb[monthCode].ival);
    printchar(46);
    printint(eqtb[dayCode].ival);
    printchar(41);
    if (interaction == 0) {
        selector = 18;
    } else {
        selector = 19;
    }
    {
        if (poolptr + 1 > poolsize) {
            overflow(257, (poolsize - initpoolptr));
        }
    }
    formatident = makestring;
    packjobname(786);
    while (!wopenout(fmtfile)) {
        promptfilename(1273, 786);
    }
    printnl(1274);
    slowprint(wmakenamestring(fmtfile));
    {
        strptr--;
        poolptr = strstart[strptr];
    }
    printnl(338);
    slowprint(formatident);
    {
        fmtfile.current.ival = 504454778;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = 0;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = memTop;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = 6106;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = hashPrime;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = 307;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = poolptr;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = strptr;
        fmtfile.putWord();
    }
    for (k = 0; k <= strptr; k++) {
        fmtfile.current.ival = strstart[k];
        fmtfile.putWord();
    }
    k = 0;
    while (k + 4 < poolptr) {
        w.b0 = cast(ubyte)(strpool[k] + 0);
        w.b1 = cast(ubyte)(strpool[k + 1] + 0);
        w.b2 = cast(ubyte)(strpool[k + 2] + 0);
        w.b3 = cast(ubyte)(strpool[k + 3] + 0);
        {
            fmtfile.current.qqqq = w;
            fmtfile.putWord();
        }
        k += 4;
    }
    k = poolptr - 4;
    w.b0 = cast(ubyte)(strpool[k] + 0);
    w.b1 = cast(ubyte)(strpool[k + 1] + 0);
    w.b2 = cast(ubyte)(strpool[k + 2] + 0);
    w.b3 = cast(ubyte)(strpool[k + 3] + 0);
    {
        fmtfile.current.qqqq = w;
        fmtfile.putWord();
    }
    println();
    printint(strptr);
    print(1260);
    printint(poolptr);
    sortavail();
    varused = 0;
    {
        fmtfile.current.ival = lomemmax;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = rover;
        fmtfile.putWord();
    }
    p = 0;
    q = rover;
    x = 0;
    do {
        for (k = p; k <= q + 1; k++) {
            fmtfile.current = mem[k];
            fmtfile.putWord();
        }
        x = x + q + 2 - p;
        varused = varused + q - p;
        p = q + mem[q].hh.lh;
        q = mem[q + 1].hh.rh;
    } while (!(q == rover));
    varused = varused + lomemmax - p;
    dynused = memend + 1 - himemmin;
    for (k = p; k <= lomemmax; k++) {
        fmtfile.current = mem[k];
        fmtfile.putWord();
    }
    x = x + lomemmax + 1 - p;
    {
        fmtfile.current.ival = himemmin;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = avail;
        fmtfile.putWord();
    }
    for (k = himemmin; k <= memend; k++) {
        fmtfile.current = mem[k];
        fmtfile.putWord();
    }
    x = x + memend + 1 - himemmin;
    p = avail;
    while (p != 0) {
        dynused--;
        p = mem[p].hh.rh;
    }
    {
        fmtfile.current.ival = varused;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = dynused;
        fmtfile.putWord();
    }
    println();
    printint(x);
    print(1261);
    printint(varused);
    printchar(38);
    printint(dynused);
    k = 1;
    do {
        j = k;
        while (j < 5262) {
            if (eqtb[j].hh.rh == eqtb[j + 1].hh.rh && eqtb[j].hh.b0 == eqtb[j + 1].hh.b0 && eqtb[j].hh.b1 == eqtb[j + 1].hh.b1) {
                goto done;
            }
            j++;
        }
        l = 5263;
        goto loopDone;
        done:
        j++;
        l = j;
        while (j < 5262) {
            if (eqtb[j].hh.rh != eqtb[j + 1].hh.rh || eqtb[j].hh.b0 != eqtb[j + 1].hh.b0 || eqtb[j].hh.b1 != eqtb[j + 1].hh.b1) {
                goto loopDone;
            }
            j++;
        }
        loopDone:
        {
            fmtfile.current.ival = l - k;
            fmtfile.putWord();
        }
        while (k < l) {
            {
                fmtfile.current = eqtb[k];
                fmtfile.putWord();
            }
            k++;
        }
        k = j + 1;
        {
            fmtfile.current.ival = k - l;
            fmtfile.putWord();
        }
    } while (!(k == 5263));
    do {
        j = k;
        while (j < 6106) {
            if (eqtb[j].ival == eqtb[j + 1].ival) {
                goto done2;
            }
            j++;
        }
        l = 6107;
        goto loopDone2;
        done2:
        j++;
        l = j;
        while (j < 6106) {
            if (eqtb[j].ival != eqtb[j + 1].ival) {
                goto loopDone2;
            }
            j++;
        }
        loopDone2:
        {
            fmtfile.current.ival = l - k;
            fmtfile.putWord();
        }
        while (k < l) {
            {
                fmtfile.current = eqtb[k];
                fmtfile.putWord();
            }
            k++;
        }
        k = j + 1;
        {
            fmtfile.current.ival = k - l;
            fmtfile.putWord();
        }
    } while (!(k > 6106));
    {
        fmtfile.current.ival = parloc;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = writeloc;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = hashused;
        fmtfile.putWord();
    }
    cscount = 2613 - hashused;
    for (p = 514; p <= hashused; p++) {
        if (hash[p].rh != 0) {
            {
                fmtfile.current.ival = p;
                fmtfile.putWord();
            }
            {
                fmtfile.current.hh = hash[p];
                fmtfile.putWord();
            }
            cscount++;
        }
    }
    for (p = hashused + 1; p <= 2880; p++) {
        fmtfile.current.hh = hash[p];
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = cscount;
        fmtfile.putWord();
    }
    println();
    printint(cscount);
    print(1262);
    {
        fmtfile.current.ival = fmemptr;
        fmtfile.putWord();
    }
    for (k = 0; k <= fmemptr - 1; k++) {
        fmtfile.current = fontinfo[k];
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = fontptr;
        fmtfile.putWord();
    }
    for (k = 0; k <= fontptr; k++) {
        {
            fmtfile.current.qqqq = fontcheck[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontsize[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontdsize[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontparams[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = hyphenchar[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = skewchar[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontname[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontarea[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontbc[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontec[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = charbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = widthbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = heightbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = depthbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = italicbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = ligkernbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = kernbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = extenbase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = parambase[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontglue[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = bcharlabel[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontbchar[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = fontfalsebchar[k];
            fmtfile.putWord();
        }
        printnl(1265);
        printesc(hash[(fontNameBase + k)].rh);
        printchar(61);
        printfilename(fontname[k], fontarea[k], 338);
        if (fontsize[k] != fontdsize[k]) {
            print(741);
            printscaled(fontsize[k]);
            print(397);
        }
    }
    println();
    printint((fmemptr - 7));
    print(1263);
    printint((fontptr - 0));
    print(1264);
    if (fontptr != 1) {
        printchar(115);
    }
    {
        fmtfile.current.ival = hyphcount;
        fmtfile.putWord();
    }
    for (k = 0; k <= 307; k++) {
        if (hyphword[k] != 0) {
            {
                fmtfile.current.ival = k;
                fmtfile.putWord();
            }
            {
                fmtfile.current.ival = hyphword[k];
                fmtfile.putWord();
            }
            {
                fmtfile.current.ival = hyphlist[k];
                fmtfile.putWord();
            }
        }
    }
    println();
    printint(hyphcount);
    print(1266);
    if (hyphcount != 1) {
        printchar(115);
    }
    if (trienotready) {
        inittrie();
    }
    {
        fmtfile.current.ival = triemax;
        fmtfile.putWord();
    }
    for (k = 0; k <= triemax; k++) {
        fmtfile.current.hh = trie[k];
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = trieopptr;
        fmtfile.putWord();
    }
    for (k = 1; k <= trieopptr; k++) {
        {
            fmtfile.current.ival = hyfdistance[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = hyfnum[k];
            fmtfile.putWord();
        }
        {
            fmtfile.current.ival = hyfnext[k];
            fmtfile.putWord();
        }
    }
    printnl(1267);
    printint(triemax);
    print(1268);
    printint(trieopptr);
    print(1269);
    if (trieopptr != 1) {
        printchar(115);
    }
    print(1270);
    printint(trieopsize);
    for (k = 255; k >= 0; k--) {
        if (trieused[k] > 0) {
            printnl(800);
            printint((trieused[k] - 0));
            print(1271);
            printint(k);
            {
                fmtfile.current.ival = k;
                fmtfile.putWord();
            }
            {
                fmtfile.current.ival = trieused[k] - 0;
                fmtfile.putWord();
            }
        }
    }
    {
        fmtfile.current.ival = interaction;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = formatident;
        fmtfile.putWord();
    }
    {
        fmtfile.current.ival = 69069;
        fmtfile.putWord();
    }
    eqtb[tracingstatsCode].ival = 0;
    wclose(fmtfile);
}
/// §1349 — newwhatsit  (TeX.p:5406)
void newwhatsit(int s, int w)
{
    int p;
    p = getnode(w);
    mem[p].hh.b0 = cast(ubyte)(8);
    mem[p].hh.b1 = cast(ubyte)(s);
    mem[curlist.tailfield].hh.rh = cast(ushort)(p);
    curlist.tailfield = p;
}
/// §1350 — newwritewhatsit  (TeX.p:5409)
void newwritewhatsit(int w)
{
    newwhatsit(curchr, w);
    if (w != 2) {
        scanfourbitint();
    } else {
        scanint();
        if (curval < 0) {
            curval = 17;
        } else {
            if (curval > 15) {
                curval = 16;
            }
        }
    }
    mem[curlist.tailfield + 1].hh.lh = cast(ushort)(curval);
}
/// §1350 — doextension  (TeX.p:5413)
void doextension()
{
    int i;
    int j;
    int k;
    int p;
    int q;
    int r;
    switch (curchr) {
    case 0:
        {
            newwritewhatsit(3);
            scanoptionalequals();
            scanfilename();
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(curname);
            mem[curlist.tailfield + 2].hh.lh = cast(ushort)(curarea);
            mem[curlist.tailfield + 2].hh.rh = cast(ushort)(curext);
        }
        break;
    case 1:
        {
            k = curcs;
            newwritewhatsit(2);
            curcs = k;
            p = scantoks(false, false);
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(defref);
        }
        break;
    case 2:
        {
            newwritewhatsit(2);
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(0);
        }
        break;
    case 3:
        {
            newwhatsit(3, 2);
            mem[curlist.tailfield + 1].hh.lh = cast(ushort)(0);
            p = scantoks(false, true);
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(defref);
        }
        break;
    case 4:
        {
            getxtoken();
            if (curcmd == 59 && curchr <= 2) {
                p = curlist.tailfield;
                doextension();
                outwhat(curlist.tailfield);
                flushnodelist(curlist.tailfield);
                curlist.tailfield = p;
                mem[p].hh.rh = cast(ushort)(0);
            } else {
                backinput();
            }
        }
        break;
    case 5:
        if (abs(curlist.modefield) != 102) {
            reportillegalcase();
        } else {
            newwhatsit(4, 2);
            scanint();
            if (curval <= 0) {
                curlist.auxfield.hh.rh = cast(ushort)(0);
            } else {
                if (curval > 255) {
                    curlist.auxfield.hh.rh = cast(ushort)(0);
                } else {
                    curlist.auxfield.hh.rh = cast(ushort)(curval);
                }
            }
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(curlist.auxfield.hh.rh);
            mem[curlist.tailfield + 1].hh.b0 = cast(ubyte)(normmin(eqtb[lefthyphenminCode].ival));
            mem[curlist.tailfield + 1].hh.b1 = cast(ubyte)(normmin(eqtb[righthyphenminCode].ival));
        }
        break;
    default:
        confusion(1291);
    }
}
/// §1376 — fixlanguage  (TeX.p:5436)
void fixlanguage()
{
    int l;
    if (eqtb[languageCode].ival <= 0) {
        l = 0;
    } else {
        if (eqtb[languageCode].ival > 255) {
            l = 0;
        } else {
            l = eqtb[languageCode].ival;
        }
    }
    if (l != curlist.auxfield.hh.rh) {
        newwhatsit(4, 2);
        mem[curlist.tailfield + 1].hh.rh = cast(ushort)(l);
        curlist.auxfield.hh.rh = cast(ushort)(l);
        mem[curlist.tailfield + 1].hh.b0 = cast(ubyte)(normmin(eqtb[lefthyphenminCode].ival));
        mem[curlist.tailfield + 1].hh.b1 = cast(ubyte)(normmin(eqtb[righthyphenminCode].ival));
    }
}
/// §1068 — handlerightbrace  (TeX.p:5444)
void handlerightbrace()
{
    int p;
    int q;
    int d;
    int f;
    switch (curgroup) {
    case 1:
        unsave();
        break;
    case 0:
        {
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(1044);
            }
            {
                helpptr = 2;
                helpline[1] = 1045;
                helpline[0] = 1046;
            }
            error();
        }
        break;
    case 14:
        extrarightbrace();
        break;
    case 15:
        extrarightbrace();
        break;
    case 16:
        extrarightbrace();
        break;
    case 2:
        package_(0);
        break;
    case 3:
        {
            adjusttail = adjustHead;
            package_(0);
        }
        break;
    case 4:
        {
            endgraf();
            package_(0);
        }
        break;
    case 5:
        {
            endgraf();
            package_(4);
        }
        break;
    case 11:
        {
            endgraf();
            q = eqtb[splittopskipCode].hh.rh;
            mem[q].hh.rh = cast(ushort)(mem[q].hh.rh + 1);
            d = eqtb[splitmaxdepthCode].ival;
            f = eqtb[floatingpenaltyCode].ival;
            unsave();
            saveptr--;
            p = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823);
            popnest();
            if (savestack[saveptr + 0].ival < 255) {
                {
                    mem[curlist.tailfield].hh.rh = cast(ushort)(getnode(5));
                    curlist.tailfield = mem[curlist.tailfield].hh.rh;
                }
                mem[curlist.tailfield].hh.b0 = cast(ubyte)(3);
                mem[curlist.tailfield].hh.b1 = cast(ubyte)(savestack[saveptr + 0].ival + 0);
                mem[curlist.tailfield + 3].ival = mem[p + 3].ival + mem[p + 2].ival;
                mem[curlist.tailfield + 4].hh.lh = cast(ushort)(mem[p + 5].hh.rh);
                mem[curlist.tailfield + 4].hh.rh = cast(ushort)(q);
                mem[curlist.tailfield + 2].ival = d;
                mem[curlist.tailfield + 1].ival = f;
            } else {
                {
                    mem[curlist.tailfield].hh.rh = cast(ushort)(getnode(2));
                    curlist.tailfield = mem[curlist.tailfield].hh.rh;
                }
                mem[curlist.tailfield].hh.b0 = cast(ubyte)(5);
                mem[curlist.tailfield].hh.b1 = cast(ubyte)(0);
                mem[curlist.tailfield + 1].ival = mem[p + 5].hh.rh;
                deleteglueref(q);
            }
            freenode(p, 7);
            if (nestptr == 0) {
                buildpage();
            }
        }
        break;
    case 8:
        {
            if (curinput.locfield != 0 || curinput.indexfield != 6 && curinput.indexfield != 3) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1010);
                }
                {
                    helpptr = 2;
                    helpline[1] = 1011;
                    helpline[0] = 1012;
                }
                error();
                do {
                    gettoken();
                } while (!(curinput.locfield == 0));
            }
            endtokenlist();
            endgraf();
            unsave();
            outputactive = false;
            insertpenalties = 0;
            if (eqtb[outputBoxLoc].hh.rh != 0) {
                {
                    if (interaction == 3) {
                        {}
                    }
                    printnl(262);
                    print(1013);
                }
                printesc(409);
                printint(255);
                {
                    helpptr = 3;
                    helpline[2] = 1014;
                    helpline[1] = 1015;
                    helpline[0] = 1016;
                }
                boxerror(255);
            }
            if (curlist.tailfield != curlist.headfield) {
                mem[pagetail].hh.rh = cast(ushort)(mem[curlist.headfield].hh.rh);
                pagetail = curlist.tailfield;
            }
            if (mem[pageHead].hh.rh != 0) {
                if (mem[contributionHead].hh.rh == 0) {
                    nest[0].tailfield = pagetail;
                }
                mem[pagetail].hh.rh = cast(ushort)(mem[contributionHead].hh.rh);
                mem[contributionHead].hh.rh = cast(ushort)(mem[pageHead].hh.rh);
                mem[pageHead].hh.rh = cast(ushort)(0);
                pagetail = pageHead;
            }
            popnest();
            buildpage();
        }
        break;
    case 10:
        builddiscretionary();
        break;
    case 6:
        {
            backinput();
            curtok = 6710;
            {
                if (interaction == 3) {
                    {}
                }
                printnl(262);
                print(625);
            }
            printesc(899);
            print(626);
            {
                helpptr = 1;
                helpline[0] = 1125;
            }
            inserror();
        }
        break;
    case 7:
        {
            endgraf();
            unsave();
            alignpeek();
        }
        break;
    case 12:
        {
            endgraf();
            unsave();
            saveptr -= 2;
            p = vpackage(mem[curlist.headfield].hh.rh, savestack[saveptr + 1].ival, savestack[saveptr + 0].ival, 1073741823);
            popnest();
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newnoad);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            mem[curlist.tailfield].hh.b0 = cast(ubyte)(29);
            mem[curlist.tailfield + 1].hh.rh = cast(ushort)(2);
            mem[curlist.tailfield + 1].hh.lh = cast(ushort)(p);
        }
        break;
    case 13:
        buildchoices();
        break;
    case 9:
        {
            unsave();
            saveptr--;
            mem[savestack[saveptr + 0].ival].hh.rh = cast(ushort)(3);
            p = finmlist(0);
            mem[savestack[saveptr + 0].ival].hh.lh = cast(ushort)(p);
            if (p != 0) {
                if (mem[p].hh.rh == 0) {
                    if (mem[p].hh.b0 == 16) {
                        if (mem[p + 3].hh.rh == 0) {
                            if (mem[p + 2].hh.rh == 0) {
                                mem[savestack[saveptr + 0].ival].hh = mem[p + 1].hh;
                                freenode(p, 4);
                            }
                        }
                    } else {
                        if (mem[p].hh.b0 == 28) {
                            if (savestack[saveptr + 0].ival == curlist.tailfield + 1) {
                                if (mem[curlist.tailfield].hh.b0 == 16) {
                                    q = curlist.headfield;
                                    while (mem[q].hh.rh != curlist.tailfield) {
                                        q = mem[q].hh.rh;
                                    }
                                    mem[q].hh.rh = cast(ushort)(p);
                                    freenode(curlist.tailfield, 4);
                                    curlist.tailfield = p;
                                }
                            }
                        }
                    }
                }
            }
        }
        break;
    default:
        confusion(1047);
    }
}
/// §1187 — maincontrol  (TeX.p:5506)
void maincontrol()
{
    int t;
    if (eqtb[everyjobCode].hh.rh != 0) {
        begintokenlist(eqtb[everyjobCode].hh.rh, 12);
    }
    nextToken:
    getxtoken();
    dispatch:
    if (interrupt != 0) {
        if (OKtointerrupt) {
            backinput();
            {
                if (interrupt != 0) {
                    pauseforinstructions();
                }
            }
            goto nextToken;
        }
    }
    if (eqtb[tracingcommandsCode].ival > 0) {
        showcurcmdchr();
    }
    switch (abs(curlist.modefield) + curcmd) {
    case 113:
        goto appendCharacter;
        break;
    case 114:
        goto appendCharacter;
        break;
    case 170:
        goto appendCharacter;
        break;
    case 118:
        {
            scancharnum();
            curchr = curval;
            goto appendCharacter;
        }
        break;
    case 167:
        {
            getxtoken();
            if (curcmd == 11 || curcmd == 12 || curcmd == 68 || curcmd == 16) {
                cancelboundary = true;
            }
            goto dispatch;
        }
        break;
    case 112:
        if (curlist.auxfield.hh.lh == 1000) {
            goto appendSpace;
        } else {
            appspace();
        }
        break;
    case 166:
        goto appendSpace;
        break;
    case 267:
        goto appendSpace;
        break;
    case 1:
        {}
        break;
    case 102:
        {}
        break;
    case 203:
        {}
        break;
    case 11:
        {}
        break;
    case 213:
        {}
        break;
    case 268:
        {}
        break;
    case 40:
        {
            do {
                getxtoken();
            } while (!(curcmd != 10));
            goto dispatch;
        }
        break;
    case 141:
        {
            do {
                getxtoken();
            } while (!(curcmd != 10));
            goto dispatch;
        }
        break;
    case 242:
        {
            do {
                getxtoken();
            } while (!(curcmd != 10));
            goto dispatch;
        }
        break;
    case 15:
        if (itsallover) {
            return;
        }
        break;
    case 23:
        reportillegalcase();
        break;
    case 123:
        reportillegalcase();
        break;
    case 224:
        reportillegalcase();
        break;
    case 71:
        reportillegalcase();
        break;
    case 172:
        reportillegalcase();
        break;
    case 273:
        reportillegalcase();
        break;
    case 39:
        reportillegalcase();
        break;
    case 45:
        reportillegalcase();
        break;
    case 49:
        reportillegalcase();
        break;
    case 150:
        reportillegalcase();
        break;
    case 7:
        reportillegalcase();
        break;
    case 108:
        reportillegalcase();
        break;
    case 209:
        reportillegalcase();
        break;
    case 8:
        insertdollarsign();
        break;
    case 109:
        insertdollarsign();
        break;
    case 9:
        insertdollarsign();
        break;
    case 110:
        insertdollarsign();
        break;
    case 18:
        insertdollarsign();
        break;
    case 119:
        insertdollarsign();
        break;
    case 70:
        insertdollarsign();
        break;
    case 171:
        insertdollarsign();
        break;
    case 51:
        insertdollarsign();
        break;
    case 152:
        insertdollarsign();
        break;
    case 16:
        insertdollarsign();
        break;
    case 117:
        insertdollarsign();
        break;
    case 50:
        insertdollarsign();
        break;
    case 151:
        insertdollarsign();
        break;
    case 53:
        insertdollarsign();
        break;
    case 154:
        insertdollarsign();
        break;
    case 67:
        insertdollarsign();
        break;
    case 168:
        insertdollarsign();
        break;
    case 54:
        insertdollarsign();
        break;
    case 155:
        insertdollarsign();
        break;
    case 55:
        insertdollarsign();
        break;
    case 156:
        insertdollarsign();
        break;
    case 57:
        insertdollarsign();
        break;
    case 158:
        insertdollarsign();
        break;
    case 56:
        insertdollarsign();
        break;
    case 157:
        insertdollarsign();
        break;
    case 31:
        insertdollarsign();
        break;
    case 132:
        insertdollarsign();
        break;
    case 52:
        insertdollarsign();
        break;
    case 153:
        insertdollarsign();
        break;
    case 29:
        insertdollarsign();
        break;
    case 130:
        insertdollarsign();
        break;
    case 47:
        insertdollarsign();
        break;
    case 148:
        insertdollarsign();
        break;
    case 212:
        insertdollarsign();
        break;
    case 216:
        insertdollarsign();
        break;
    case 217:
        insertdollarsign();
        break;
    case 230:
        insertdollarsign();
        break;
    case 227:
        insertdollarsign();
        break;
    case 236:
        insertdollarsign();
        break;
    case 239:
        insertdollarsign();
        break;
    case 37:
        {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(scanrulespec);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            if (abs(curlist.modefield) == 1) {
                curlist.auxfield.ival = -65536000;
            } else {
                if (abs(curlist.modefield) == 102) {
                    curlist.auxfield.hh.lh = cast(ushort)(1000);
                }
            }
        }
        break;
    case 137:
        {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(scanrulespec);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            if (abs(curlist.modefield) == 1) {
                curlist.auxfield.ival = -65536000;
            } else {
                if (abs(curlist.modefield) == 102) {
                    curlist.auxfield.hh.lh = cast(ushort)(1000);
                }
            }
        }
        break;
    case 238:
        {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(scanrulespec);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            if (abs(curlist.modefield) == 1) {
                curlist.auxfield.ival = -65536000;
            } else {
                if (abs(curlist.modefield) == 102) {
                    curlist.auxfield.hh.lh = cast(ushort)(1000);
                }
            }
        }
        break;
    case 28:
        appendglue();
        break;
    case 128:
        appendglue();
        break;
    case 229:
        appendglue();
        break;
    case 231:
        appendglue();
        break;
    case 30:
        appendkern();
        break;
    case 131:
        appendkern();
        break;
    case 232:
        appendkern();
        break;
    case 233:
        appendkern();
        break;
    case 2:
        newsavelevel(1);
        break;
    case 103:
        newsavelevel(1);
        break;
    case 62:
        newsavelevel(14);
        break;
    case 163:
        newsavelevel(14);
        break;
    case 264:
        newsavelevel(14);
        break;
    case 63:
        if (curgroup == 14) {
            unsave();
        } else {
            offsave();
        }
        break;
    case 164:
        if (curgroup == 14) {
            unsave();
        } else {
            offsave();
        }
        break;
    case 265:
        if (curgroup == 14) {
            unsave();
        } else {
            offsave();
        }
        break;
    case 3:
        handlerightbrace();
        break;
    case 104:
        handlerightbrace();
        break;
    case 205:
        handlerightbrace();
        break;
    case 22:
        {
            t = curchr;
            scandimen(false, false, false);
            if (t == 0) {
                scanbox(curval);
            } else {
                scanbox((-curval));
            }
        }
        break;
    case 124:
        {
            t = curchr;
            scandimen(false, false, false);
            if (t == 0) {
                scanbox(curval);
            } else {
                scanbox((-curval));
            }
        }
        break;
    case 225:
        {
            t = curchr;
            scandimen(false, false, false);
            if (t == 0) {
                scanbox(curval);
            } else {
                scanbox((-curval));
            }
        }
        break;
    case 32:
        scanbox((1073742237 + curchr));
        break;
    case 133:
        scanbox((1073742237 + curchr));
        break;
    case 234:
        scanbox((1073742237 + curchr));
        break;
    case 21:
        beginbox(0);
        break;
    case 122:
        beginbox(0);
        break;
    case 223:
        beginbox(0);
        break;
    case 44:
        newgraf((curchr > 0));
        break;
    case 12:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 13:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 17:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 69:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 4:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 24:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 36:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 46:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 48:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 27:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 34:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 65:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 66:
        {
            backinput();
            newgraf(true);
        }
        break;
    case 145:
        indentinhmode();
        break;
    case 246:
        indentinhmode();
        break;
    case 14:
        {
            normalparagraph();
            if (curlist.modefield > 0) {
                buildpage();
            }
        }
        break;
    case 115:
        {
            if (alignstate < 0) {
                offsave();
            }
            endgraf();
            if (curlist.modefield == 1) {
                buildpage();
            }
        }
        break;
    case 116:
        headforvmode();
        break;
    case 129:
        headforvmode();
        break;
    case 138:
        headforvmode();
        break;
    case 126:
        headforvmode();
        break;
    case 134:
        headforvmode();
        break;
    case 38:
        begininsertoradjust();
        break;
    case 139:
        begininsertoradjust();
        break;
    case 240:
        begininsertoradjust();
        break;
    case 140:
        begininsertoradjust();
        break;
    case 241:
        begininsertoradjust();
        break;
    case 19:
        makemark();
        break;
    case 120:
        makemark();
        break;
    case 221:
        makemark();
        break;
    case 43:
        appendpenalty();
        break;
    case 144:
        appendpenalty();
        break;
    case 245:
        appendpenalty();
        break;
    case 26:
        deletelast();
        break;
    case 127:
        deletelast();
        break;
    case 228:
        deletelast();
        break;
    case 25:
        unpackage();
        break;
    case 125:
        unpackage();
        break;
    case 226:
        unpackage();
        break;
    case 146:
        appenditaliccorrection();
        break;
    case 247:
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newkern(0));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        break;
    case 149:
        appenddiscretionary();
        break;
    case 250:
        appenddiscretionary();
        break;
    case 147:
        makeaccent();
        break;
    case 6:
        alignerror();
        break;
    case 107:
        alignerror();
        break;
    case 208:
        alignerror();
        break;
    case 5:
        alignerror();
        break;
    case 106:
        alignerror();
        break;
    case 207:
        alignerror();
        break;
    case 35:
        noalignerror();
        break;
    case 136:
        noalignerror();
        break;
    case 237:
        noalignerror();
        break;
    case 64:
        omiterror();
        break;
    case 165:
        omiterror();
        break;
    case 266:
        omiterror();
        break;
    case 33:
        initalign();
        break;
    case 135:
        initalign();
        break;
    case 235:
        if (privileged) {
            if (curgroup == 15) {
                initalign();
            } else {
                offsave();
            }
        }
        break;
    case 10:
        doendv();
        break;
    case 111:
        doendv();
        break;
    case 68:
        cserror();
        break;
    case 169:
        cserror();
        break;
    case 270:
        cserror();
        break;
    case 105:
        initmath();
        break;
    case 251:
        if (privileged) {
            if (curgroup == 15) {
                starteqno();
            } else {
                offsave();
            }
        }
        break;
    case 204:
        {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newnoad);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            backinput();
            scanmath((curlist.tailfield + 1));
        }
        break;
    case 214:
        setmathchar((eqtb[(mathCodeBase + curchr)].hh.rh - 0));
        break;
    case 215:
        setmathchar((eqtb[(mathCodeBase + curchr)].hh.rh - 0));
        break;
    case 271:
        setmathchar((eqtb[(mathCodeBase + curchr)].hh.rh - 0));
        break;
    case 219:
        {
            scancharnum();
            curchr = curval;
            setmathchar((eqtb[(mathCodeBase + curchr)].hh.rh - 0));
        }
        break;
    case 220:
        {
            scanfifteenbitint();
            setmathchar(curval);
        }
        break;
    case 272:
        setmathchar(curchr);
        break;
    case 218:
        {
            scantwentysevenbitint();
            setmathchar((curval / 4096));
        }
        break;
    case 253:
        {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newnoad);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            mem[curlist.tailfield].hh.b0 = cast(ubyte)(curchr);
            scanmath((curlist.tailfield + 1));
        }
        break;
    case 254:
        mathlimitswitch();
        break;
    case 269:
        mathradical();
        break;
    case 248:
        mathac();
        break;
    case 249:
        mathac();
        break;
    case 259:
        {
            scanspec(12, false);
            normalparagraph();
            pushnest();
            curlist.modefield = -1;
            curlist.auxfield.ival = -65536000;
            if (eqtb[everyvboxCode].hh.rh != 0) {
                begintokenlist(eqtb[everyvboxCode].hh.rh, 11);
            }
        }
        break;
    case 256:
        {
            mem[curlist.tailfield].hh.rh = cast(ushort)(newstyle(curchr));
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        break;
    case 258:
        {
            {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newglue(0));
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
            mem[curlist.tailfield].hh.b1 = cast(ubyte)(98);
        }
        break;
    case 257:
        appendchoices();
        break;
    case 211:
        subsup();
        break;
    case 210:
        subsup();
        break;
    case 255:
        mathfraction();
        break;
    case 252:
        mathleftright();
        break;
    case 206:
        if (curgroup == 15) {
            aftermath();
        } else {
            offsave();
        }
        break;
    case 72:
        prefixedcommand();
        break;
    case 173:
        prefixedcommand();
        break;
    case 274:
        prefixedcommand();
        break;
    case 73:
        prefixedcommand();
        break;
    case 174:
        prefixedcommand();
        break;
    case 275:
        prefixedcommand();
        break;
    case 74:
        prefixedcommand();
        break;
    case 175:
        prefixedcommand();
        break;
    case 276:
        prefixedcommand();
        break;
    case 75:
        prefixedcommand();
        break;
    case 176:
        prefixedcommand();
        break;
    case 277:
        prefixedcommand();
        break;
    case 76:
        prefixedcommand();
        break;
    case 177:
        prefixedcommand();
        break;
    case 278:
        prefixedcommand();
        break;
    case 77:
        prefixedcommand();
        break;
    case 178:
        prefixedcommand();
        break;
    case 279:
        prefixedcommand();
        break;
    case 78:
        prefixedcommand();
        break;
    case 179:
        prefixedcommand();
        break;
    case 280:
        prefixedcommand();
        break;
    case 79:
        prefixedcommand();
        break;
    case 180:
        prefixedcommand();
        break;
    case 281:
        prefixedcommand();
        break;
    case 80:
        prefixedcommand();
        break;
    case 181:
        prefixedcommand();
        break;
    case 282:
        prefixedcommand();
        break;
    case 81:
        prefixedcommand();
        break;
    case 182:
        prefixedcommand();
        break;
    case 283:
        prefixedcommand();
        break;
    case 82:
        prefixedcommand();
        break;
    case 183:
        prefixedcommand();
        break;
    case 284:
        prefixedcommand();
        break;
    case 83:
        prefixedcommand();
        break;
    case 184:
        prefixedcommand();
        break;
    case 285:
        prefixedcommand();
        break;
    case 84:
        prefixedcommand();
        break;
    case 185:
        prefixedcommand();
        break;
    case 286:
        prefixedcommand();
        break;
    case 85:
        prefixedcommand();
        break;
    case 186:
        prefixedcommand();
        break;
    case 287:
        prefixedcommand();
        break;
    case 86:
        prefixedcommand();
        break;
    case 187:
        prefixedcommand();
        break;
    case 288:
        prefixedcommand();
        break;
    case 87:
        prefixedcommand();
        break;
    case 188:
        prefixedcommand();
        break;
    case 289:
        prefixedcommand();
        break;
    case 88:
        prefixedcommand();
        break;
    case 189:
        prefixedcommand();
        break;
    case 290:
        prefixedcommand();
        break;
    case 89:
        prefixedcommand();
        break;
    case 190:
        prefixedcommand();
        break;
    case 291:
        prefixedcommand();
        break;
    case 90:
        prefixedcommand();
        break;
    case 191:
        prefixedcommand();
        break;
    case 292:
        prefixedcommand();
        break;
    case 91:
        prefixedcommand();
        break;
    case 192:
        prefixedcommand();
        break;
    case 293:
        prefixedcommand();
        break;
    case 92:
        prefixedcommand();
        break;
    case 193:
        prefixedcommand();
        break;
    case 294:
        prefixedcommand();
        break;
    case 93:
        prefixedcommand();
        break;
    case 194:
        prefixedcommand();
        break;
    case 295:
        prefixedcommand();
        break;
    case 94:
        prefixedcommand();
        break;
    case 195:
        prefixedcommand();
        break;
    case 296:
        prefixedcommand();
        break;
    case 95:
        prefixedcommand();
        break;
    case 196:
        prefixedcommand();
        break;
    case 297:
        prefixedcommand();
        break;
    case 96:
        prefixedcommand();
        break;
    case 197:
        prefixedcommand();
        break;
    case 298:
        prefixedcommand();
        break;
    case 97:
        prefixedcommand();
        break;
    case 198:
        prefixedcommand();
        break;
    case 299:
        prefixedcommand();
        break;
    case 98:
        prefixedcommand();
        break;
    case 199:
        prefixedcommand();
        break;
    case 300:
        prefixedcommand();
        break;
    case 99:
        prefixedcommand();
        break;
    case 200:
        prefixedcommand();
        break;
    case 301:
        prefixedcommand();
        break;
    case 100:
        prefixedcommand();
        break;
    case 201:
        prefixedcommand();
        break;
    case 302:
        prefixedcommand();
        break;
    case 101:
        prefixedcommand();
        break;
    case 202:
        prefixedcommand();
        break;
    case 303:
        prefixedcommand();
        break;
    case 41:
        {
            gettoken();
            aftertoken = curtok;
        }
        break;
    case 142:
        {
            gettoken();
            aftertoken = curtok;
        }
        break;
    case 243:
        {
            gettoken();
            aftertoken = curtok;
        }
        break;
    case 42:
        {
            gettoken();
            saveforafter(curtok);
        }
        break;
    case 143:
        {
            gettoken();
            saveforafter(curtok);
        }
        break;
    case 244:
        {
            gettoken();
            saveforafter(curtok);
        }
        break;
    case 61:
        openorclosein();
        break;
    case 162:
        openorclosein();
        break;
    case 263:
        openorclosein();
        break;
    case 59:
        issuemessage();
        break;
    case 160:
        issuemessage();
        break;
    case 261:
        issuemessage();
        break;
    case 58:
        shiftcase();
        break;
    case 159:
        shiftcase();
        break;
    case 260:
        shiftcase();
        break;
    case 20:
        showwhatever();
        break;
    case 121:
        showwhatever();
        break;
    case 222:
        showwhatever();
        break;
    case 60:
        doextension();
        break;
    case 161:
        doextension();
        break;
    case 262:
        doextension();
        break;
    default:
        break;
    }
    goto nextToken;
    appendCharacter:
    mains = eqtb[sfCodeBase + curchr].hh.rh;
    if (mains == 1000) {
        curlist.auxfield.hh.lh = cast(ushort)(1000);
    } else {
        if (mains < 1000) {
            if (mains > 0) {
                curlist.auxfield.hh.lh = cast(ushort)(mains);
            }
        } else {
            if (curlist.auxfield.hh.lh < 1000) {
                curlist.auxfield.hh.lh = cast(ushort)(1000);
            } else {
                curlist.auxfield.hh.lh = cast(ushort)(mains);
            }
        }
    }
    mainf = eqtb[curFontLoc].hh.rh;
    bchar = fontbchar[mainf];
    falsebchar = fontfalsebchar[mainf];
    if (curlist.modefield > 0) {
        if (eqtb[languageCode].ival != curlist.auxfield.hh.rh) {
            fixlanguage();
        }
    }
    {
        ligstack = avail;
        if (ligstack == 0) {
            ligstack = getavail;
        } else {
            avail = mem[ligstack].hh.rh;
            mem[ligstack].hh.rh = cast(ushort)(0);
        }
    }
    mem[ligstack].hh.b0 = cast(ubyte)(mainf);
    curl = curchr + 0;
    mem[ligstack].hh.b1 = cast(ubyte)(curl);
    curq = curlist.tailfield;
    if (cancelboundary) {
        cancelboundary = false;
        maink = 0;
    } else {
        maink = bcharlabel[mainf];
    }
    if (maink == 0) {
        goto charCheck;
    }
    curr = curl;
    curl = 256;
    goto kernAdvance;
    ligatureCheck:
    if (curl < 256) {
        if (mem[curq].hh.rh > 0) {
            if (mem[curlist.tailfield].hh.b1 == hyphenchar[mainf] + 0) {
                insdisc = true;
            }
        }
        if (ligaturepresent) {
            mainp = newligature(mainf, curl, mem[curq].hh.rh);
            if (lfthit) {
                mem[mainp].hh.b1 = cast(ubyte)(2);
                lfthit = false;
            }
            if (rthit) {
                if (ligstack == 0) {
                    mem[mainp].hh.b1 = cast(ubyte)(mem[mainp].hh.b1 + 1);
                    rthit = false;
                }
            }
            mem[curq].hh.rh = cast(ushort)(mainp);
            curlist.tailfield = mainp;
            ligaturepresent = false;
        }
        if (insdisc) {
            insdisc = false;
            if (curlist.modefield > 0) {
                mem[curlist.tailfield].hh.rh = cast(ushort)(newdisc);
                curlist.tailfield = mem[curlist.tailfield].hh.rh;
            }
        }
    }
    ligatureRestart:
    if (ligstack == 0) {
        goto dispatch;
    }
    curq = curlist.tailfield;
    curl = mem[ligstack].hh.b1;
    ligatureStack:
    if (!(ligstack >= himemmin)) {
        goto installLigature;
    }
    charCheck:
    if (curchr < fontbc[mainf] || curchr > fontec[mainf]) {
        charwarning(mainf, curchr);
        {
            mem[ligstack].hh.rh = cast(ushort)(avail);
            avail = ligstack;
        }
        goto nextToken;
    }
    maini = fontinfo[charbase[mainf] + curl].qqqq;
    if (!(maini.b0 > 0)) {
        charwarning(mainf, curchr);
        {
            mem[ligstack].hh.rh = cast(ushort)(avail);
            avail = ligstack;
        }
        goto nextToken;
    }
    mem[curlist.tailfield].hh.rh = cast(ushort)(ligstack);
    curlist.tailfield = ligstack;
    spaceFactor:
    getnext();
    if (curcmd == 11) {
        goto setSpaceFactor;
    }
    if (curcmd == 12) {
        goto setSpaceFactor;
    }
    if (curcmd == 68) {
        goto setSpaceFactor;
    }
    xtoken();
    if (curcmd == 11) {
        goto setSpaceFactor;
    }
    if (curcmd == 12) {
        goto setSpaceFactor;
    }
    if (curcmd == 68) {
        goto setSpaceFactor;
    }
    if (curcmd == 16) {
        scancharnum();
        curchr = curval;
        goto setSpaceFactor;
    }
    if (curcmd == 65) {
        bchar = 256;
    }
    curr = bchar;
    ligstack = 0;
    goto italicCorrection;
    setSpaceFactor:
    mains = eqtb[sfCodeBase + curchr].hh.rh;
    if (mains == 1000) {
        curlist.auxfield.hh.lh = cast(ushort)(1000);
    } else {
        if (mains < 1000) {
            if (mains > 0) {
                curlist.auxfield.hh.lh = cast(ushort)(mains);
            }
        } else {
            if (curlist.auxfield.hh.lh < 1000) {
                curlist.auxfield.hh.lh = cast(ushort)(1000);
            } else {
                curlist.auxfield.hh.lh = cast(ushort)(mains);
            }
        }
    }
    {
        ligstack = avail;
        if (ligstack == 0) {
            ligstack = getavail;
        } else {
            avail = mem[ligstack].hh.rh;
            mem[ligstack].hh.rh = cast(ushort)(0);
        }
    }
    mem[ligstack].hh.b0 = cast(ubyte)(mainf);
    curr = curchr + 0;
    mem[ligstack].hh.b1 = cast(ubyte)(curr);
    if (curr == falsebchar) {
        curr = 256;
    }
    italicCorrection:
    if ((maini.b2 - 0) % 4 != 1) {
        goto ligatureCheck;
    }
    if (curr == 256) {
        goto ligatureCheck;
    }
    maink = ligkernbase[mainf] + maini.b3;
    mainj = fontinfo[maink].qqqq;
    if (mainj.b0 <= 128) {
        goto kernCheck;
    }
    maink = ligkernbase[mainf] + 256 * mainj.b2 + mainj.b3 + 32768 - 256 * 128;
    kernAdvance:
    mainj = fontinfo[maink].qqqq;
    kernCheck:
    if (mainj.b1 == curr) {
        if (mainj.b0 <= 128) {
            if (mainj.b2 >= 128) {
                if (curl < 256) {
                    if (mem[curq].hh.rh > 0) {
                        if (mem[curlist.tailfield].hh.b1 == hyphenchar[mainf] + 0) {
                            insdisc = true;
                        }
                    }
                    if (ligaturepresent) {
                        mainp = newligature(mainf, curl, mem[curq].hh.rh);
                        if (lfthit) {
                            mem[mainp].hh.b1 = cast(ubyte)(2);
                            lfthit = false;
                        }
                        if (rthit) {
                            if (ligstack == 0) {
                                mem[mainp].hh.b1 = cast(ubyte)(mem[mainp].hh.b1 + 1);
                                rthit = false;
                            }
                        }
                        mem[curq].hh.rh = cast(ushort)(mainp);
                        curlist.tailfield = mainp;
                        ligaturepresent = false;
                    }
                    if (insdisc) {
                        insdisc = false;
                        if (curlist.modefield > 0) {
                            mem[curlist.tailfield].hh.rh = cast(ushort)(newdisc);
                            curlist.tailfield = mem[curlist.tailfield].hh.rh;
                        }
                    }
                }
                {
                    mem[curlist.tailfield].hh.rh = cast(ushort)(newkern(fontinfo[kernbase[mainf] + 256 * mainj.b2 + mainj.b3].ival));
                    curlist.tailfield = mem[curlist.tailfield].hh.rh;
                }
                goto ligatureRestart;
            }
            if (curl == 256) {
                lfthit = true;
            } else {
                if (ligstack == 0) {
                    rthit = true;
                }
            }
            {
                if (interrupt != 0) {
                    pauseforinstructions();
                }
            }
            switch (mainj.b2) {
            case 1:
                {
                    curl = mainj.b3;
                    maini = fontinfo[charbase[mainf] + curl].qqqq;
                    ligaturepresent = true;
                }
                break;
            case 5:
                {
                    curl = mainj.b3;
                    maini = fontinfo[charbase[mainf] + curl].qqqq;
                    ligaturepresent = true;
                }
                break;
            case 2:
                {
                    curr = mainj.b3;
                    if (ligstack == 0) {
                        ligstack = newligitem(curr);
                        bchar = 256;
                    } else {
                        if (ligstack >= himemmin) {
                            mainp = ligstack;
                            ligstack = newligitem(curr);
                            mem[ligstack + 1].hh.rh = cast(ushort)(mainp);
                        } else {
                            mem[ligstack].hh.b1 = cast(ubyte)(curr);
                        }
                    }
                }
                break;
            case 6:
                {
                    curr = mainj.b3;
                    if (ligstack == 0) {
                        ligstack = newligitem(curr);
                        bchar = 256;
                    } else {
                        if (ligstack >= himemmin) {
                            mainp = ligstack;
                            ligstack = newligitem(curr);
                            mem[ligstack + 1].hh.rh = cast(ushort)(mainp);
                        } else {
                            mem[ligstack].hh.b1 = cast(ubyte)(curr);
                        }
                    }
                }
                break;
            case 3:
                {
                    curr = mainj.b3;
                    mainp = ligstack;
                    ligstack = newligitem(curr);
                    mem[ligstack].hh.rh = cast(ushort)(mainp);
                }
                break;
            case 7:
                {
                    if (curl < 256) {
                        if (mem[curq].hh.rh > 0) {
                            if (mem[curlist.tailfield].hh.b1 == hyphenchar[mainf] + 0) {
                                insdisc = true;
                            }
                        }
                        if (ligaturepresent) {
                            mainp = newligature(mainf, curl, mem[curq].hh.rh);
                            if (lfthit) {
                                mem[mainp].hh.b1 = cast(ubyte)(2);
                                lfthit = false;
                            }
                            if (false) {
                                if (ligstack == 0) {
                                    mem[mainp].hh.b1 = cast(ubyte)(mem[mainp].hh.b1 + 1);
                                    rthit = false;
                                }
                            }
                            mem[curq].hh.rh = cast(ushort)(mainp);
                            curlist.tailfield = mainp;
                            ligaturepresent = false;
                        }
                        if (insdisc) {
                            insdisc = false;
                            if (curlist.modefield > 0) {
                                mem[curlist.tailfield].hh.rh = cast(ushort)(newdisc);
                                curlist.tailfield = mem[curlist.tailfield].hh.rh;
                            }
                        }
                    }
                    curq = curlist.tailfield;
                    curl = mainj.b3;
                    maini = fontinfo[charbase[mainf] + curl].qqqq;
                    ligaturepresent = true;
                }
                break;
            case 11:
                {
                    if (curl < 256) {
                        if (mem[curq].hh.rh > 0) {
                            if (mem[curlist.tailfield].hh.b1 == hyphenchar[mainf] + 0) {
                                insdisc = true;
                            }
                        }
                        if (ligaturepresent) {
                            mainp = newligature(mainf, curl, mem[curq].hh.rh);
                            if (lfthit) {
                                mem[mainp].hh.b1 = cast(ubyte)(2);
                                lfthit = false;
                            }
                            if (false) {
                                if (ligstack == 0) {
                                    mem[mainp].hh.b1 = cast(ubyte)(mem[mainp].hh.b1 + 1);
                                    rthit = false;
                                }
                            }
                            mem[curq].hh.rh = cast(ushort)(mainp);
                            curlist.tailfield = mainp;
                            ligaturepresent = false;
                        }
                        if (insdisc) {
                            insdisc = false;
                            if (curlist.modefield > 0) {
                                mem[curlist.tailfield].hh.rh = cast(ushort)(newdisc);
                                curlist.tailfield = mem[curlist.tailfield].hh.rh;
                            }
                        }
                    }
                    curq = curlist.tailfield;
                    curl = mainj.b3;
                    maini = fontinfo[charbase[mainf] + curl].qqqq;
                    ligaturepresent = true;
                }
                break;
            default:
                {
                    curl = mainj.b3;
                    ligaturepresent = true;
                    if (ligstack == 0) {
                        goto ligatureCheck;
                    } else {
                        goto ligatureStack;
                    }
                }
            }
            if (mainj.b2 > 4) {
                if (mainj.b2 != 7) {
                    goto ligatureCheck;
                }
            }
            if (curl < 256) {
                goto italicCorrection;
            }
            maink = bcharlabel[mainf];
            goto kernAdvance;
        }
    }
    if (mainj.b0 == 0) {
        maink++;
    } else {
        if (mainj.b0 >= 128) {
            goto ligatureCheck;
        }
        maink = maink + mainj.b0 + 1;
    }
    goto kernAdvance;
    installLigature:
    mainp = mem[ligstack + 1].hh.rh;
    if (mainp > 0) {
        mem[curlist.tailfield].hh.rh = cast(ushort)(mainp);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
    tempptr = ligstack;
    ligstack = mem[tempptr].hh.rh;
    freenode(tempptr, 2);
    maini = fontinfo[charbase[mainf] + curl].qqqq;
    ligaturepresent = true;
    if (ligstack == 0) {
        if (mainp > 0) {
            goto spaceFactor;
        } else {
            curr = bchar;
        }
    } else {
        curr = mem[ligstack].hh.b1;
    }
    goto italicCorrection;
    appendSpace:
    if (eqtb[spaceskipCode].hh.rh == 0) {
        {
            mainp = fontglue[eqtb[curFontLoc].hh.rh];
            if (mainp == 0) {
                mainp = newspec(0);
                maink = parambase[eqtb[curFontLoc].hh.rh] + 2;
                mem[mainp + 1].ival = fontinfo[maink].ival;
                mem[mainp + 2].ival = fontinfo[maink + 1].ival;
                mem[mainp + 3].ival = fontinfo[maink + 2].ival;
                fontglue[eqtb[curFontLoc].hh.rh] = mainp;
            }
        }
        tempptr = newglue(mainp);
    } else {
        tempptr = newparamglue(12);
    }
    mem[curlist.tailfield].hh.rh = cast(ushort)(tempptr);
    curlist.tailfield = tempptr;
    goto nextToken;
}
/// §78 — giveerrhelp  (TeX.p:373)
void giveerrhelp()
{
    tokenshow(eqtb[errhelpCode].hh.rh);
}
/// §524 — openfmtfile  (TeX.p:5707)
bool openfmtfile()
{
    bool ok;
    int j;
    j = curinput.locfield;
    if (buffer[curinput.locfield] == 38) {
        curinput.locfield++;
        j = curinput.locfield;
        buffer[last] = 32;
        while (buffer[j] != 32) {
            j++;
        }
        packbufferedname(0, curinput.locfield, (j - 1));
        if (wopenin(fmtfile)) {
            goto done;
        }
        packbufferedname(11, curinput.locfield, (j - 1));
        if (wopenin(fmtfile)) {
            goto done;
        }
        writeln_(termout, "Sorry, I can't find that format;", " will try PLAIN.");
        break_(termout);
    }
    packbufferedname(16, 1, 0);
    if (!wopenin(fmtfile)) {
        writeln_(termout, "I can't find the PLAIN format file!");
        ok = false;
        goto done2;
    }
    done:
    curinput.locfield = j;
    ok = true;
    done2:
    {}
    return ok;
}
/// §524 — loadfmtfile  (TeX.p:5720)
bool loadfmtfile()
{
    bool ok;
    int j;
    int k;
    int p;
    int q;
    int x;
    fourquarters w;
    x = fmtfile.current.ival;
    if (x != 504454778) {
        goto done;
    }
    {
        get_(fmtfile);
        x = fmtfile.current.ival;
    }
    if (x != 0) {
        goto done;
    }
    {
        get_(fmtfile);
        x = fmtfile.current.ival;
    }
    if (x != memTop) {
        goto done;
    }
    {
        get_(fmtfile);
        x = fmtfile.current.ival;
    }
    if (x != 6106) {
        goto done;
    }
    {
        get_(fmtfile);
        x = fmtfile.current.ival;
    }
    if (x != hashPrime) {
        goto done;
    }
    {
        get_(fmtfile);
        x = fmtfile.current.ival;
    }
    if (x != 307) {
        goto done;
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0) {
            goto done;
        }
        if (x > poolsize) {
            writeln_(termout, "---! Must increase the ", "string pool size");
            goto done;
        } else {
            poolptr = x;
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0) {
            goto done;
        }
        if (x > maxstrings) {
            writeln_(termout, "---! Must increase the ", "max strings");
            goto done;
        } else {
            strptr = x;
        }
    }
    for (k = 0; k <= strptr; k++) {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0 || x > poolptr) {
            goto done;
        } else {
            strstart[k] = x;
        }
    }
    k = 0;
    while (k + 4 < poolptr) {
        {
            get_(fmtfile);
            w = fmtfile.current.qqqq;
        }
        strpool[k] = w.b0 - 0;
        strpool[k + 1] = w.b1 - 0;
        strpool[k + 2] = w.b2 - 0;
        strpool[k + 3] = w.b3 - 0;
        k += 4;
    }
    k = poolptr - 4;
    {
        get_(fmtfile);
        w = fmtfile.current.qqqq;
    }
    strpool[k] = w.b0 - 0;
    strpool[k + 1] = w.b1 - 0;
    strpool[k + 2] = w.b2 - 0;
    strpool[k + 3] = w.b3 - 0;
    initstrptr = strptr;
    initpoolptr = poolptr;
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 1019 || x > 29986) {
            goto done;
        } else {
            lomemmax = x;
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 20 || x > lomemmax) {
            goto done;
        } else {
            rover = x;
        }
    }
    p = 0;
    q = rover;
    do {
        for (k = p; k <= q + 1; k++) {
            get_(fmtfile);
            mem[k] = fmtfile.current;
        }
        p = q + mem[q].hh.lh;
        if (p > lomemmax || q >= mem[q + 1].hh.rh && mem[q + 1].hh.rh != rover) {
            goto done;
        }
        q = mem[q + 1].hh.rh;
    } while (!(q == rover));
    for (k = p; k <= lomemmax; k++) {
        get_(fmtfile);
        mem[k] = fmtfile.current;
    }
    if (memmin < -2) {
        p = mem[rover + 1].hh.lh;
        q = memmin + 1;
        mem[memmin].hh.rh = cast(ushort)(0);
        mem[memmin].hh.lh = cast(ushort)(0);
        mem[p + 1].hh.rh = cast(ushort)(q);
        mem[rover + 1].hh.lh = cast(ushort)(q);
        mem[q + 1].hh.rh = cast(ushort)(rover);
        mem[q + 1].hh.lh = cast(ushort)(p);
        mem[q].hh.rh = cast(ushort)(65535);
        mem[q].hh.lh = cast(ushort)(0 - q);
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < lomemmax + 1 || x > 29987) {
            goto done;
        } else {
            himemmin = x;
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0 || x > memTop) {
            goto done;
        } else {
            avail = x;
        }
    }
    memend = memTop;
    for (k = himemmin; k <= memend; k++) {
        get_(fmtfile);
        mem[k] = fmtfile.current;
    }
    {
        get_(fmtfile);
        varused = fmtfile.current.ival;
    }
    {
        get_(fmtfile);
        dynused = fmtfile.current.ival;
    }
    k = 1;
    do {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 1 || k + x > 6107) {
            goto done;
        }
        for (j = k; j <= k + x - 1; j++) {
            get_(fmtfile);
            eqtb[j] = fmtfile.current;
        }
        k += x;
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0 || k + x > 6107) {
            goto done;
        }
        for (j = k; j <= k + x - 1; j++) {
            eqtb[j] = eqtb[k - 1];
        }
        k += x;
    } while (!(k > 6106));
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < hashBase || x > frozenBase) {
            goto done;
        } else {
            parloc = x;
        }
    }
    partoken = 4095 + parloc;
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < hashBase || x > frozenBase) {
            goto done;
        } else {
            writeloc = x;
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < hashBase || x > frozenBase) {
            goto done;
        } else {
            hashused = x;
        }
    }
    p = 513;
    do {
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < p + 1 || x > hashused) {
                goto done;
            } else {
                p = x;
            }
        }
        {
            get_(fmtfile);
            hash[p] = fmtfile.current.hh;
        }
    } while (!(p == hashused));
    for (p = hashused + 1; p <= 2880; p++) {
        get_(fmtfile);
        hash[p] = fmtfile.current.hh;
    }
    {
        get_(fmtfile);
        cscount = fmtfile.current.ival;
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 7) {
            goto done;
        }
        if (x > fontmemsize) {
            writeln_(termout, "---! Must increase the ", "font mem size");
            goto done;
        } else {
            fmemptr = x;
        }
    }
    for (k = 0; k <= fmemptr - 1; k++) {
        get_(fmtfile);
        fontinfo[k] = fmtfile.current;
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0) {
            goto done;
        }
        if (x > fontmax) {
            writeln_(termout, "---! Must increase the ", "font max");
            goto done;
        } else {
            fontptr = x;
        }
    }
    for (k = 0; k <= fontptr; k++) {
        {
            get_(fmtfile);
            fontcheck[k] = fmtfile.current.qqqq;
        }
        {
            get_(fmtfile);
            fontsize[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            fontdsize[k] = fmtfile.current.ival;
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 65535) {
                goto done;
            } else {
                fontparams[k] = x;
            }
        }
        {
            get_(fmtfile);
            hyphenchar[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            skewchar[k] = fmtfile.current.ival;
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > strptr) {
                goto done;
            } else {
                fontname[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > strptr) {
                goto done;
            } else {
                fontarea[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 255) {
                goto done;
            } else {
                fontbc[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 255) {
                goto done;
            } else {
                fontec[k] = x;
            }
        }
        {
            get_(fmtfile);
            charbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            widthbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            heightbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            depthbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            italicbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            ligkernbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            kernbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            extenbase[k] = fmtfile.current.ival;
        }
        {
            get_(fmtfile);
            parambase[k] = fmtfile.current.ival;
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > lomemmax) {
                goto done;
            } else {
                fontglue[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > fmemptr - 1) {
                goto done;
            } else {
                bcharlabel[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 256) {
                goto done;
            } else {
                fontbchar[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 256) {
                goto done;
            } else {
                fontfalsebchar[k] = x;
            }
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0 || x > 307) {
            goto done;
        } else {
            hyphcount = x;
        }
    }
    for (k = 1; k <= hyphcount; k++) {
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 307) {
                goto done;
            } else {
                j = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > strptr) {
                goto done;
            } else {
                hyphword[j] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 65535) {
                goto done;
            } else {
                hyphlist[j] = x;
            }
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0) {
            goto done;
        }
        if (x > triesize) {
            writeln_(termout, "---! Must increase the ", "trie size");
            goto done;
        } else {
            j = x;
        }
    }
    triemax = j;
    for (k = 0; k <= j; k++) {
        get_(fmtfile);
        trie[k] = fmtfile.current.hh;
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0) {
            goto done;
        }
        if (x > trieopsize) {
            writeln_(termout, "---! Must increase the ", "trie op size");
            goto done;
        } else {
            j = x;
        }
    }
    trieopptr = j;
    for (k = 1; k <= j; k++) {
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 63) {
                goto done;
            } else {
                hyfdistance[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 63) {
                goto done;
            } else {
                hyfnum[k] = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > 255) {
                goto done;
            } else {
                hyfnext[k] = x;
            }
        }
    }
    for (k = 0; k <= 255; k++) {
        trieused[k] = 0;
    }
    k = 256;
    while (j > 0) {
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 0 || x > k - 1) {
                goto done;
            } else {
                k = x;
            }
        }
        {
            {
                get_(fmtfile);
                x = fmtfile.current.ival;
            }
            if (x < 1 || x > j) {
                goto done;
            } else {
                x = x;
            }
        }
        trieused[k] = x + 0;
        j -= x;
        opstart[k] = j - 0;
    }
    trienotready = false;
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0 || x > 3) {
            goto done;
        } else {
            interaction = x;
        }
    }
    {
        {
            get_(fmtfile);
            x = fmtfile.current.ival;
        }
        if (x < 0 || x > strptr) {
            goto done;
        } else {
            formatident = x;
        }
    }
    {
        get_(fmtfile);
        x = fmtfile.current.ival;
    }
    if (x != 69069 || eof_(fmtfile)) {
        goto done;
    }
    ok = true;
    goto done2;
    done:
    {}
    writeln_(termout, "(Fatal format file error; I'm stymied)");
    ok = false;
    done2:
    {}
    return ok;
}
/// §78 — closefilesandterminate  (TeX.p:372)
void closefilesandterminate()
{
    int k;
    for (k = 0; k <= 15; k++) {
        if (writeopen[k]) {
            aclose(writefile[k]);
        }
    }
    eqtb[newlinecharCode].ival = -1;
    while (curs > -1) {
        if (curs > 0) {
            dvibuf[dviptr] = 142;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        } else {
            {
                dvibuf[dviptr] = 140;
                dviptr++;
                if (dviptr == dvilimit) {
                    dviswap();
                }
            }
            totalpages++;
        }
        curs--;
    }
    if (totalpages == 0) {
        printnl(837);
    } else {
        {
            dvibuf[dviptr] = 248;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        dvifour(lastbop);
        lastbop = dvioffset + dviptr - 5;
        dvifour(25400000);
        dvifour(473628672);
        preparemag();
        dvifour(eqtb[magCode].ival);
        dvifour(maxv);
        dvifour(maxh);
        {
            dvibuf[dviptr] = maxpush / 256;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        {
            dvibuf[dviptr] = maxpush % 256;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        {
            dvibuf[dviptr] = totalpages / 256 % 256;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        {
            dvibuf[dviptr] = totalpages % 256;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        while (fontptr > 0) {
            if (fontused[fontptr]) {
                dvifontdef(fontptr);
            }
            fontptr--;
        }
        {
            dvibuf[dviptr] = 249;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        dvifour(lastbop);
        {
            dvibuf[dviptr] = 2;
            dviptr++;
            if (dviptr == dvilimit) {
                dviswap();
            }
        }
        k = 4 + (dvibufsize - dviptr) % 4;
        while (k > 0) {
            {
                dvibuf[dviptr] = 223;
                dviptr++;
                if (dviptr == dvilimit) {
                    dviswap();
                }
            }
            k--;
        }
        if (dvilimit == halfbuf) {
            writedvi(halfbuf, (dvibufsize - 1));
        }
        if (dviptr > 0) {
            writedvi(0, (dviptr - 1));
        }
        printnl(838);
        slowprint(outputfilename);
        print(286);
        printint(totalpages);
        print(839);
        if (totalpages != 1) {
            printchar(115);
        }
        print(840);
        printint((dvioffset + dviptr));
        print(841);
        bclose(dvifile);
    }
    if (logopened) {
        writeln_(logfile);
        aclose(logfile);
        selector -= 2;
        if (selector == 17) {
            printnl(1275);
            slowprint(logname);
            printchar(46);
        }
    }
}
/// §1335 — finalcleanup  (TeX.p:5910)
void finalcleanup()
{
    int c;
    c = curchr;
    if (c != 1) {
        eqtb[newlinecharCode].ival = -1;
    }
    if (jobname == 0) {
        openlogfile();
    }
    while (inputptr > 0) {
        if (curinput.statefield == 0) {
            endtokenlist();
        } else {
            endfilereading();
        }
    }
    while (openparens > 0) {
        print(1276);
        openparens--;
    }
    if (curlevel > 1) {
        printnl(40);
        printesc(1277);
        print(1278);
        printint((curlevel - 1));
        printchar(41);
    }
    while (condptr != 0) {
        printnl(40);
        printesc(1277);
        print(1279);
        printcmdchr(105, curif);
        if (ifline != 0) {
            print(1280);
            printint(ifline);
        }
        print(1281);
        ifline = mem[condptr + 1].ival;
        curif = mem[condptr].hh.b1;
        tempptr = condptr;
        condptr = mem[condptr].hh.rh;
        freenode(tempptr, 2);
    }
    if (history != 0) {
        if (history == 1 || interaction < 3) {
            if (selector == 19) {
                selector = 17;
                printnl(1282);
                selector = 19;
            }
        }
    }
    if (c == 1) {
        for (c = 0; c <= 4; c++) {
            if (curmark[c] != 0) {
                deletetokenref(curmark[c]);
            }
        }
        if (lastglue != 65535) {
            deleteglueref(lastglue);
        }
        storefmtfile();
        return;
        printnl(1283);
        return;
    }
}
/// §1336 — initprim  (TeX.p:5927)
void initprim()
{
    nonewcontrolsequence = false;
    primitive(376, 75, 2882);
    primitive(377, 75, 2883);
    primitive(378, 75, 2884);
    primitive(379, 75, 2885);
    primitive(380, 75, 2886);
    primitive(381, 75, 2887);
    primitive(382, 75, 2888);
    primitive(383, 75, 2889);
    primitive(384, 75, 2890);
    primitive(385, 75, 2891);
    primitive(386, 75, 2892);
    primitive(387, 75, 2893);
    primitive(388, 75, 2894);
    primitive(389, 75, 2895);
    primitive(390, 75, 2896);
    primitive(391, 76, 2897);
    primitive(392, 76, 2898);
    primitive(393, 76, 2899);
    primitive(398, 72, 3413);
    primitive(399, 72, 3414);
    primitive(400, 72, 3415);
    primitive(401, 72, 3416);
    primitive(402, 72, 3417);
    primitive(403, 72, 3418);
    primitive(404, 72, 3419);
    primitive(405, 72, 3420);
    primitive(406, 72, 3421);
    primitive(420, 73, 5263);
    primitive(421, 73, 5264);
    primitive(422, 73, 5265);
    primitive(423, 73, 5266);
    primitive(424, 73, 5267);
    primitive(425, 73, 5268);
    primitive(426, 73, 5269);
    primitive(427, 73, 5270);
    primitive(428, 73, 5271);
    primitive(429, 73, 5272);
    primitive(430, 73, 5273);
    primitive(431, 73, 5274);
    primitive(432, 73, 5275);
    primitive(433, 73, 5276);
    primitive(434, 73, 5277);
    primitive(435, 73, 5278);
    primitive(436, 73, 5279);
    primitive(437, 73, 5280);
    primitive(438, 73, 5281);
    primitive(439, 73, 5282);
    primitive(440, 73, 5283);
    primitive(441, 73, 5284);
    primitive(442, 73, 5285);
    primitive(443, 73, 5286);
    primitive(444, 73, 5287);
    primitive(445, 73, 5288);
    primitive(446, 73, 5289);
    primitive(447, 73, 5290);
    primitive(448, 73, 5291);
    primitive(449, 73, 5292);
    primitive(450, 73, 5293);
    primitive(451, 73, 5294);
    primitive(452, 73, 5295);
    primitive(453, 73, 5296);
    primitive(454, 73, 5297);
    primitive(455, 73, 5298);
    primitive(456, 73, 5299);
    primitive(457, 73, 5300);
    primitive(458, 73, 5301);
    primitive(459, 73, 5302);
    primitive(460, 73, 5303);
    primitive(461, 73, 5304);
    primitive(462, 73, 5305);
    primitive(463, 73, 5306);
    primitive(464, 73, 5307);
    primitive(465, 73, 5308);
    primitive(466, 73, 5309);
    primitive(467, 73, 5310);
    primitive(468, 73, 5311);
    primitive(469, 73, 5312);
    primitive(470, 73, 5313);
    primitive(471, 73, 5314);
    primitive(472, 73, 5315);
    primitive(473, 73, 5316);
    primitive(474, 73, 5317);
    primitive(478, 74, 5830);
    primitive(479, 74, 5831);
    primitive(480, 74, 5832);
    primitive(481, 74, 5833);
    primitive(482, 74, 5834);
    primitive(483, 74, 5835);
    primitive(484, 74, 5836);
    primitive(485, 74, 5837);
    primitive(486, 74, 5838);
    primitive(487, 74, 5839);
    primitive(488, 74, 5840);
    primitive(489, 74, 5841);
    primitive(490, 74, 5842);
    primitive(491, 74, 5843);
    primitive(492, 74, 5844);
    primitive(493, 74, 5845);
    primitive(494, 74, 5846);
    primitive(495, 74, 5847);
    primitive(496, 74, 5848);
    primitive(497, 74, 5849);
    primitive(498, 74, 5850);
    primitive(32, 64, 0);
    primitive(47, 44, 0);
    primitive(508, 45, 0);
    primitive(509, 90, 0);
    primitive(510, 40, 0);
    primitive(511, 41, 0);
    primitive(512, 61, 0);
    primitive(513, 16, 0);
    primitive(504, 107, 0);
    primitive(514, 15, 0);
    primitive(515, 92, 0);
    primitive(505, 67, 0);
    primitive(516, 62, 0);
    hash[2616].rh = cast(ushort)(516);
    eqtb[frozenEndGroup] = eqtb[curval];
    primitive(517, 102, 0);
    primitive(518, 88, 0);
    primitive(519, 77, 0);
    primitive(520, 32, 0);
    primitive(521, 36, 0);
    primitive(522, 39, 0);
    primitive(330, 37, 0);
    primitive(351, 18, 0);
    primitive(523, 46, 0);
    primitive(524, 17, 0);
    primitive(525, 54, 0);
    primitive(526, 91, 0);
    primitive(527, 34, 0);
    primitive(528, 65, 0);
    primitive(529, 103, 0);
    primitive(335, 55, 0);
    primitive(530, 63, 0);
    primitive(408, 84, 0);
    primitive(531, 42, 0);
    primitive(532, 80, 0);
    primitive(533, 66, 0);
    primitive(534, 96, 0);
    primitive(535, 0, 256);
    hash[2621].rh = cast(ushort)(535);
    eqtb[frozenRelax] = eqtb[curval];
    primitive(536, 98, 0);
    primitive(537, 109, 0);
    primitive(407, 71, 0);
    primitive(352, 38, 0);
    primitive(538, 33, 0);
    primitive(539, 56, 0);
    primitive(540, 35, 0);
    primitive(597, 13, 256);
    parloc = curval;
    partoken = 4095 + parloc;
    primitive(629, 104, 0);
    primitive(630, 104, 1);
    primitive(631, 110, 0);
    primitive(632, 110, 1);
    primitive(633, 110, 2);
    primitive(634, 110, 3);
    primitive(635, 110, 4);
    primitive(476, 89, 0);
    primitive(500, 89, 1);
    primitive(395, 89, 2);
    primitive(396, 89, 3);
    primitive(668, 79, 102);
    primitive(669, 79, 1);
    primitive(670, 82, 0);
    primitive(671, 82, 1);
    primitive(672, 83, 1);
    primitive(673, 83, 3);
    primitive(674, 83, 2);
    primitive(675, 70, 0);
    primitive(676, 70, 1);
    primitive(677, 70, 2);
    primitive(678, 70, 3);
    primitive(679, 70, 4);
    primitive(735, 108, 0);
    primitive(736, 108, 1);
    primitive(737, 108, 2);
    primitive(738, 108, 3);
    primitive(739, 108, 4);
    primitive(740, 108, 5);
    primitive(757, 105, 0);
    primitive(758, 105, 1);
    primitive(759, 105, 2);
    primitive(760, 105, 3);
    primitive(761, 105, 4);
    primitive(762, 105, 5);
    primitive(763, 105, 6);
    primitive(764, 105, 7);
    primitive(765, 105, 8);
    primitive(766, 105, 9);
    primitive(767, 105, 10);
    primitive(768, 105, 11);
    primitive(769, 105, 12);
    primitive(770, 105, 13);
    primitive(771, 105, 14);
    primitive(772, 105, 15);
    primitive(773, 105, 16);
    primitive(774, 106, 2);
    hash[2618].rh = cast(ushort)(774);
    eqtb[frozenFi] = eqtb[curval];
    primitive(775, 106, 4);
    primitive(776, 106, 3);
    primitive(801, 87, 0);
    hash[2624].rh = cast(ushort)(801);
    eqtb[fontNameBase] = eqtb[curval];
    primitive(898, 4, 256);
    primitive(899, 5, 257);
    hash[2615].rh = cast(ushort)(899);
    eqtb[frozenCr] = eqtb[curval];
    primitive(900, 5, 258);
    hash[2619].rh = cast(ushort)(901);
    hash[2620].rh = cast(ushort)(901);
    eqtb[frozenEndv].hh.b0 = cast(ubyte)(9);
    eqtb[frozenEndv].hh.rh = cast(ushort)(29989);
    eqtb[frozenEndv].hh.b1 = cast(ubyte)(1);
    eqtb[frozenEndTemplate] = eqtb[frozenEndv];
    eqtb[frozenEndTemplate].hh.b0 = cast(ubyte)(115);
    primitive(970, 81, 0);
    primitive(971, 81, 1);
    primitive(972, 81, 2);
    primitive(973, 81, 3);
    primitive(974, 81, 4);
    primitive(975, 81, 5);
    primitive(976, 81, 6);
    primitive(977, 81, 7);
    primitive(1025, 14, 0);
    primitive(1026, 14, 1);
    primitive(1027, 26, 4);
    primitive(1028, 26, 0);
    primitive(1029, 26, 1);
    primitive(1030, 26, 2);
    primitive(1031, 26, 3);
    primitive(1032, 27, 4);
    primitive(1033, 27, 0);
    primitive(1034, 27, 1);
    primitive(1035, 27, 2);
    primitive(1036, 27, 3);
    primitive(336, 28, 5);
    primitive(340, 29, 1);
    primitive(342, 30, 99);
    primitive(1054, 21, 1);
    primitive(1055, 21, 0);
    primitive(1056, 22, 1);
    primitive(1057, 22, 0);
    primitive(409, 20, 0);
    primitive(1058, 20, 1);
    primitive(1059, 20, 2);
    primitive(965, 20, 3);
    primitive(1060, 20, 4);
    primitive(967, 20, 5);
    primitive(1061, 20, 106);
    primitive(1062, 31, 99);
    primitive(1063, 31, 100);
    primitive(1064, 31, 101);
    primitive(1065, 31, 102);
    primitive(1080, 43, 1);
    primitive(1081, 43, 0);
    primitive(1090, 25, 12);
    primitive(1091, 25, 11);
    primitive(1092, 25, 10);
    primitive(1093, 23, 0);
    primitive(1094, 23, 1);
    primitive(1095, 24, 0);
    primitive(1096, 24, 1);
    primitive(45, 47, 1);
    primitive(349, 47, 0);
    primitive(1127, 48, 0);
    primitive(1128, 48, 1);
    primitive(866, 50, 16);
    primitive(867, 50, 17);
    primitive(868, 50, 18);
    primitive(869, 50, 19);
    primitive(870, 50, 20);
    primitive(871, 50, 21);
    primitive(872, 50, 22);
    primitive(873, 50, 23);
    primitive(875, 50, 26);
    primitive(874, 50, 27);
    primitive(1129, 51, 0);
    primitive(878, 51, 1);
    primitive(879, 51, 2);
    primitive(861, 53, 0);
    primitive(862, 53, 2);
    primitive(863, 53, 4);
    primitive(864, 53, 6);
    primitive(1147, 52, 0);
    primitive(1148, 52, 1);
    primitive(1149, 52, 2);
    primitive(1150, 52, 3);
    primitive(1151, 52, 4);
    primitive(1152, 52, 5);
    primitive(876, 49, 30);
    primitive(877, 49, 31);
    hash[2617].rh = cast(ushort)(877);
    eqtb[frozenRight] = eqtb[curval];
    primitive(1171, 93, 1);
    primitive(1172, 93, 2);
    primitive(1173, 93, 4);
    primitive(1174, 97, 0);
    primitive(1175, 97, 1);
    primitive(1176, 97, 2);
    primitive(1177, 97, 3);
    primitive(1191, 94, 0);
    primitive(1192, 94, 1);
    primitive(1193, 95, 0);
    primitive(1194, 95, 1);
    primitive(1195, 95, 2);
    primitive(1196, 95, 3);
    primitive(1197, 95, 4);
    primitive(1198, 95, 5);
    primitive(1199, 95, 6);
    primitive(415, 85, 3983);
    primitive(419, 85, 5007);
    primitive(416, 85, 4239);
    primitive(417, 85, 4495);
    primitive(418, 85, 4751);
    primitive(477, 85, 5574);
    primitive(412, 86, 3935);
    primitive(413, 86, 3951);
    primitive(414, 86, 3967);
    primitive(941, 99, 0);
    primitive(953, 99, 1);
    primitive(1217, 78, 0);
    primitive(1218, 78, 1);
    primitive(274, 100, 0);
    primitive(275, 100, 1);
    primitive(276, 100, 2);
    primitive(1227, 100, 3);
    primitive(1228, 60, 1);
    primitive(1229, 60, 0);
    primitive(1230, 58, 0);
    primitive(1231, 58, 1);
    primitive(1237, 57, 4239);
    primitive(1238, 57, 4495);
    primitive(1239, 19, 0);
    primitive(1240, 19, 1);
    primitive(1241, 19, 2);
    primitive(1242, 19, 3);
    primitive(1285, 59, 0);
    primitive(594, 59, 1);
    writeloc = curval;
    primitive(1286, 59, 2);
    primitive(1287, 59, 3);
    primitive(1288, 59, 4);
    primitive(1289, 59, 5);
    nonewcontrolsequence = true;
}


// ───────────────────────────────────────────────────────────────────────────
// 7. Hand-written replacements for the parts of TeX.p that talk to the
//    outside world: file handling, terminal input, and the main program.
// ───────────────────────────────────────────────────────────────────────────

/// Stores a blank-padded Pascal file name.  TeX's name buffers are declared
/// `array[1..filenamesize]`, so the characters are written from index 1.
void copyFileName(char[] dst, const(char)[] src)
{
    size_t n = src.length;
    if (n > dst.length - 1) n = dst.length - 1;
    foreach (i; 0 .. n) dst[i + 1] = src[i];
    foreach (i; n + 1 .. dst.length) dst[i] = ' ';
}

/// §31 — inputln  (TeX.p:446): read one line of text into `buffer`.
bool inputln(ref TextFile f, bool bypasseoln)
{
    if (bypasseoln)
    {
        if (!eof_(f)) get_(f);
    }
    last = first;
    if (eof_(f)) return false;

    int lastnonblank = first;
    while (!eoln_(f))
    {
        if (last >= maxbufstack)
        {
            maxbufstack = last + 1;
            if (maxbufstack == bufsize)
            {
                if (formatident == 0)
                {
                    writeln_(termout, "Buffer size exceeded!");
                    throw new JumpOut(9999);
                }
                else
                {
                    curinput.locfield = first;
                    curinput.limitfield = last - 1;
                    overflow(256, bufsize);
                }
            }
        }
        buffer[last] = xord[f.current];
        get_(f);
        last = last + 1;
        if (buffer[last - 1] != 32) lastnonblank = last;
    }
    last = lastnonblank;
    return true;
}

/// §37 — initterminal  (TeX.p:458): prompt for the first input line.
bool initterminal()
{
    reset_(termin, "TTY:", "/O/I");
    while (true)
    {
        write_(termout, "**");
        break_(termout);
        if (!inputln(termin, true))
        {
            writeln_(termout);
            write_(termout, "! End of file on the terminal... why?");
            return false;
        }
        curinput.locfield = first;
        while (curinput.locfield < last && buffer[curinput.locfield] == 32)
            curinput.locfield = curinput.locfield + 1;
        if (curinput.locfield < last) return true;
        writeln_(termout, "Please type the name of your input file.");
    }
}

// §27 — the open/close primitives (TeX.p:433).  Each of them uses the file
// name most recently built in `nameoffile` and reports success or failure.

bool aopenin(ref TextFile f) { reset_(f, nameoffile[1 .. $], "/O"); return erstat(f) == 0; }
bool aopenout(ref TextFile f) { rewrite_(f, nameoffile[1 .. $], "/O"); return erstat(f) == 0; }
bool bopenin(ref ByteFile f) { reset_(f, nameoffile[1 .. $], "/O"); return erstat(f) == 0; }
bool bopenout(ref ByteFile f) { rewrite_(f, nameoffile[1 .. $], "/O"); return erstat(f) == 0; }
bool wopenin(ref WordFile f) { reset_(f, nameoffile[1 .. $], "/O"); return erstat(f) == 0; }
bool wopenout(ref WordFile f) { rewrite_(f, nameoffile[1 .. $], "/O"); return erstat(f) == 0; }
void aclose(ref TextFile f) { close_(f); }
void bclose(ref ByteFile f) { close_(f); }
void wclose(ref WordFile f) { close_(f); }

/// §1332 — the main program  (TeX.p:6076): INITEX start-up and the
/// `9998`/`9999` exits of the Pascal original.
int main(string[] args)
{
    // A small web2c-style command line: TeX82 itself is INITEX, and the
    // interaction mode is only reachable through this switch.
    int interactionOption = -1;
    string[] positional;
    foreach (argument; args[1 .. $])
    {
        if (argument == "-ini" || argument == "--ini") continue;
        if (argument.startsWith("-interaction="))
        {
            switch (argument[13 .. $])
            {
            case "batchmode", "batch": interactionOption = 0; break;
            case "nonstopmode", "nonstop": interactionOption = 1; break;
            case "scrollmode", "scroll": interactionOption = 2; break;
            case "errorstopmode", "errorstop": interactionOption = 3; break;
            default: break;
            }
            continue;
        }
        positional ~= argument;
    }
    commandArguments = args[0 .. 1] ~ positional;
    history = 3;
    rewrite_(termout, "TTY:", "/O");

    try
    {
        if (readyalready != 314159)
        {
            // TeX checks its own constants against the assumptions they must
            // satisfy (§14).  All of these tests are false for the constants
            // above; they are kept so that a port cannot silently break them.
            bad = 0;
            if (halferrorline < 30 || halferrorline > errorline - 15) bad = 1;
            if (maxprintline < 60) bad = 2;
            if (dvibufsize % 8 != 0) bad = 3;
            if (1100 > 30000) bad = 4;
            if (1777 > 2100) bad = 5;
            if (maxinopen >= 128) bad = 6;
            if (30000 < 267) bad = 7;
            if (memmin != 0 || memmax != 30000) bad = 10;
            if (memmin > 0 || memmax < 30000) bad = 10;
            if (0 > 0 || 255 < 127) bad = 11;
            if (0 > 0 || 65535 < 32767) bad = 12;
            if (0 < 0 || 255 > 65535) bad = 13;
            if (memmin < 0 || memmax >= 65535 || -0 - memmin > 65536) bad = 14;
            if (0 < 0 || fontmax > 255) bad = 15;
            if (fontmax > 256) bad = 16;
            if (savesize > 65535 || maxstrings > 65535) bad = 17;
            if (bufsize > 65535) bad = 18;
            if (255 < 255) bad = 19;
            if (6976 > 65535) bad = 21;
            if (20 > filenamesize) bad = 31;
            if (2 * 65535 < 30000 - memmin) bad = 41;
            if (bad > 0)
            {
                writeln_(termout, "Ouch---my internal constants have been clobbered!",
                         "---case ", bad);
                readyalready = 0;
                return 1;
            }
            initialize();
            if (interactionOption >= 0) interaction = interactionOption;
            if (!getstringsstarted()) return 1;
            initprim();
            initstrptr = strptr;
            initpoolptr = poolptr;
            fixdateandtime();
            readyalready = 314159;
        }
        selector = 17;
        tally = 0;
        termoffset = 0;
        fileoffset = 0;
        write_(termout, "This is TeX, Version 3.141592653");
        if (formatident == 0)
            writeln_(termout, " (no format preloaded)");
        else
        {
            slowprint(formatident);
            println();
        }
        break_(termout);
        jobname = 0;
        nameinprogress = false;
        logopened = false;
        outputfilename = 0;

        inputptr = 0;
        maxinstack = 0;
        inopen = 0;
        openparens = 0;
        maxbufstack = 0;
        paramptr = 0;
        maxparamstack = 0;
        first = bufsize;
        do
        {
            buffer[first] = 0;
            first = first - 1;
        } while (first != 0);
        scannerstatus = 0;
        warningindex = 0;
        first = 1;
        curinput.statefield = 33;
        curinput.startfield = 1;
        curinput.indexfield = 0;
        line = 0;
        curinput.namefield = 0;
        forceeof = false;
        alignstate = 1000000;
        if (!initterminal())
        {
            readyalready = 0;
            return 1;
        }
        curinput.limitfield = last;
        first = last + 1;

        if (formatident == 0 || buffer[curinput.locfield] == 38)
        {
            if (formatident != 0) initialize();
            if (!openfmtfile())
            {
                readyalready = 0;
                return 1;
            }
            if (!loadfmtfile())
            {
                wclose(fmtfile);
                readyalready = 0;
                return 1;
            }
            wclose(fmtfile);
            while (curinput.locfield < curinput.limitfield
                   && buffer[curinput.locfield] == 32)
                curinput.locfield = curinput.locfield + 1;
        }
        if (eqtb[endlinecharCode].ival < 0 || eqtb[endlinecharCode].ival > 255)
            curinput.limitfield = curinput.limitfield - 1;
        else
            buffer[curinput.limitfield] = eqtb[endlinecharCode].ival;
        fixdateandtime();
        magicoffset = strstart[892] - 9 * 16;
        if (interaction == 0) selector = 16;
        else selector = 17;
        if (curinput.locfield < curinput.limitfield
            && eqtb[catCodeBase + buffer[curinput.locfield]].hh.rh != 0)
            startinput();

        history = 0;
        maincontrol();
        finalcleanup();
    }
    catch (JumpOut jump)
    {
        if (jump.target == 9999)
        {
            readyalready = 0;
            return 1;
        }
    }

    closefilesandterminate();
    readyalready = 0;
    // TeX82 has no exit status of its own; like web2c, report an error when
    // anything was printed as an error during the run.
    return history == 0 ? 0 : 1;
}

// ─────────────────────────────────────────────────────────────────────────
// 8. The embedded string pool (TeXSource/TeX.pool).
// ─────────────────────────────────────────────────────────────────────────
/// The string pool TeX82 was tangled with (§51).
immutable string embeddedPoolData =
    "11buffer size\n" ~
    "09pool size\n" ~
    "17number of strings\n" ~
    "03???\n" ~
    "13m2d5c2l5x2v5i\n" ~
    "28End of file on the terminal!\n" ~
    "02! \n" ~
    "42(That makes 100 errors; please try again.)\n" ~
    "02? \n" ~
    "22You want to edit file \n" ~
    "09 at line \n" ~
    "60Type <return> to proceed, S to scroll future error messages,\n" ~
    "44R to run without stopping, Q to run quietly,\n" ~
    "23I to insert something, \n" ~
    "20E to edit your file,\n" ~
    "561 or ... or 9 to ignore the next 1 to 9 tokens of input,\n" ~
    "22H for help, X to quit.\n" ~
    "13OK, entering \n" ~
    "09batchmode\n" ~
    "11nonstopmode\n" ~
    "10scrollmode\n" ~
    "03...\n" ~
    "07insert>\n" ~
    "44I have just deleted some text, as you asked.\n" ~
    "48You can now delete more, or insert, or whatever.\n" ~
    "50Sorry, I don't know how to help in this situation.\n" ~
    "36Maybe you should try asking a human?\n" ~
    "42Sorry, I already gave what help I could...\n" ~
    "59An error might have occurred before I noticed any problems.\n" ~
    "45``If all else fails, read the instructions.''\n" ~
    "02 (\n" ~
    "14Emergency stop\n" ~
    "30TeX capacity exceeded, sorry [\n" ~
    "44If you really absolutely need more capacity,\n" ~
    "35you can ask a wizard to enlarge me.\n" ~
    "19This can't happen (\n" ~
    "59I'm broken. Please show this to someone who can fix can fix\n" ~
    "35I can't go on meeting you like this\n" ~
    "55One of your faux pas seems to have wounded me deeply...\n" ~
    "59in fact, I'm barely conscious. Please fix it and try again.\n" ~
    "12Interruption\n" ~
    "09You rang?\n" ~
    "58Try to insert an instruction for me (e.g., `I\\showlists'),\n" ~
    "43unless you just want to quit by typing `X'.\n" ~
    "16main memory size\n" ~
    "24AVAIL list clobbered at \n" ~
    "31Double-AVAIL list clobbered at \n" ~
    "24Doubly free location at \n" ~
    "12Bad flag at \n" ~
    "14New busy locs:\n" ~
    "05LINK(\n" ~
    "05INFO(\n" ~
    "02[]\n" ~
    "10CLOBBERED.\n" ~
    "04foul\n" ~
    "03fil\n" ~
    "06 plus \n" ~
    "07 minus \n" ~
    "03 []\n" ~
    "26Bad link, display aborted.\n" ~
    "04etc.\n" ~
    "18Unknown node type!\n" ~
    "05unset\n" ~
    "04box(\n" ~
    "02)x\n" ~
    "10, shifted \n" ~
    "09 columns)\n" ~
    "10, stretch \n" ~
    "09, shrink \n" ~
    "11, glue set \n" ~
    "02- \n" ~
    "03?.?\n" ~
    "03< -\n" ~
    "05rule(\n" ~
    "06insert\n" ~
    "15, natural size \n" ~
    "08; split(\n" ~
    "14); float cost \n" ~
    "04glue\n" ~
    "09nonscript\n" ~
    "05mskip\n" ~
    "02mu\n" ~
    "00\n" ~
    "08leaders \n" ~
    "04kern\n" ~
    "13 (for accent)\n" ~
    "05mkern\n" ~
    "04math\n" ~
    "02on\n" ~
    "03off\n" ~
    "13, surrounded \n" ~
    "11 (ligature \n" ~
    "08penalty \n" ~
    "13discretionary\n" ~
    "11 replacing \n" ~
    "04mark\n" ~
    "07vadjust\n" ~
    "08flushing\n" ~
    "07copying\n" ~
    "08vertical\n" ~
    "10horizontal\n" ~
    "12display math\n" ~
    "02no\n" ~
    "17internal vertical\n" ~
    "21restricted horizontal\n" ~
    "05 mode\n" ~
    "18semantic nest size\n" ~
    "04### \n" ~
    "17 entered at line \n" ~
    "10 (language\n" ~
    "10:hyphenmin\n" ~
    "18 (\\output routine)\n" ~
    "25### recent contributions:\n" ~
    "10prevdepth \n" ~
    "07ignored\n" ~
    "11, prevgraf \n" ~
    "05 line\n" ~
    "12spacefactor \n" ~
    "19, current language \n" ~
    "31this will begin denominator of:\n" ~
    "08lineskip\n" ~
    "12baselineskip\n" ~
    "07parskip\n" ~
    "16abovedisplayskip\n" ~
    "16belowdisplayskip\n" ~
    "21abovedisplayshortskip\n" ~
    "21belowdisplayshortskip\n" ~
    "08leftskip\n" ~
    "09rightskip\n" ~
    "07topskip\n" ~
    "12splittopskip\n" ~
    "07tabskip\n" ~
    "09spaceskip\n" ~
    "10xspaceskip\n" ~
    "11parfillskip\n" ~
    "10thinmuskip\n" ~
    "09medmuskip\n" ~
    "11thickmuskip\n" ~
    "25[unknown glue parameter!]\n" ~
    "04skip\n" ~
    "06muskip\n" ~
    "02pt\n" ~
    "06output\n" ~
    "08everypar\n" ~
    "09everymath\n" ~
    "12everydisplay\n" ~
    "09everyhbox\n" ~
    "09everyvbox\n" ~
    "08everyjob\n" ~
    "07everycr\n" ~
    "07errhelp\n" ~
    "04toks\n" ~
    "08parshape\n" ~
    "03box\n" ~
    "04void\n" ~
    "12current font\n" ~
    "08textfont\n" ~
    "10scriptfont\n" ~
    "16scriptscriptfont\n" ~
    "07catcode\n" ~
    "06lccode\n" ~
    "06uccode\n" ~
    "06sfcode\n" ~
    "08mathcode\n" ~
    "12pretolerance\n" ~
    "09tolerance\n" ~
    "11linepenalty\n" ~
    "13hyphenpenalty\n" ~
    "15exhyphenpenalty\n" ~
    "11clubpenalty\n" ~
    "12widowpenalty\n" ~
    "19displaywidowpenalty\n" ~
    "13brokenpenalty\n" ~
    "12binoppenalty\n" ~
    "10relpenalty\n" ~
    "17predisplaypenalty\n" ~
    "18postdisplaypenalty\n" ~
    "16interlinepenalty\n" ~
    "20doublehyphendemerits\n" ~
    "19finalhyphendemerits\n" ~
    "11adjdemerits\n" ~
    "03mag\n" ~
    "15delimiterfactor\n" ~
    "09looseness\n" ~
    "04time\n" ~
    "03day\n" ~
    "05month\n" ~
    "04year\n" ~
    "14showboxbreadth\n" ~
    "12showboxdepth\n" ~
    "08hbadness\n" ~
    "08vbadness\n" ~
    "07pausing\n" ~
    "13tracingonline\n" ~
    "13tracingmacros\n" ~
    "12tracingstats\n" ~
    "17tracingparagraphs\n" ~
    "12tracingpages\n" ~
    "13tracingoutput\n" ~
    "16tracinglostchars\n" ~
    "15tracingcommands\n" ~
    "15tracingrestores\n" ~
    "06uchyph\n" ~
    "13outputpenalty\n" ~
    "13maxdeadcycles\n" ~
    "09hangafter\n" ~
    "15floatingpenalty\n" ~
    "10globaldefs\n" ~
    "03fam\n" ~
    "10escapechar\n" ~
    "17defaulthyphenchar\n" ~
    "15defaultskewchar\n" ~
    "11endlinechar\n" ~
    "11newlinechar\n" ~
    "08language\n" ~
    "13lefthyphenmin\n" ~
    "14righthyphenmin\n" ~
    "14holdinginserts\n" ~
    "17errorcontextlines\n" ~
    "28[unknown integer parameter!]\n" ~
    "05count\n" ~
    "07delcode\n" ~
    "09parindent\n" ~
    "12mathsurround\n" ~
    "13lineskiplimit\n" ~
    "05hsize\n" ~
    "05vsize\n" ~
    "08maxdepth\n" ~
    "13splitmaxdepth\n" ~
    "11boxmaxdepth\n" ~
    "05hfuzz\n" ~
    "05vfuzz\n" ~
    "18delimitershortfall\n" ~
    "18nulldelimiterspace\n" ~
    "11scriptspace\n" ~
    "14predisplaysize\n" ~
    "12displaywidth\n" ~
    "13displayindent\n" ~
    "12overfullrule\n" ~
    "10hangindent\n" ~
    "07hoffset\n" ~
    "07voffset\n" ~
    "16emergencystretch\n" ~
    "26[unknown dimen parameter!]\n" ~
    "05dimen\n" ~
    "06EQUIV(\n" ~
    "12notexpanded:\n" ~
    "09hash size\n" ~
    "06csname\n" ~
    "09endcsname\n" ~
    "11IMPOSSIBLE.\n" ~
    "12NONEXISTENT.\n" ~
    "06accent\n" ~
    "07advance\n" ~
    "15afterassignment\n" ~
    "10aftergroup\n" ~
    "10begingroup\n" ~
    "04char\n" ~
    "09delimiter\n" ~
    "06divide\n" ~
    "08endgroup\n" ~
    "11expandafter\n" ~
    "04font\n" ~
    "09fontdimen\n" ~
    "06halign\n" ~
    "05hrule\n" ~
    "12ignorespaces\n" ~
    "10mathaccent\n" ~
    "08mathchar\n" ~
    "10mathchoice\n" ~
    "08multiply\n" ~
    "07noalign\n" ~
    "10noboundary\n" ~
    "08noexpand\n" ~
    "04omit\n" ~
    "07penalty\n" ~
    "08prevgraf\n" ~
    "07radical\n" ~
    "04read\n" ~
    "05relax\n" ~
    "06setbox\n" ~
    "03the\n" ~
    "06valign\n" ~
    "07vcenter\n" ~
    "05vrule\n" ~
    "09save size\n" ~
    "15grouping levels\n" ~
    "08curlevel\n" ~
    "09retaining\n" ~
    "09restoring\n" ~
    "05SAVE(\n" ~
    "28Incompatible magnification (\n" ~
    "02);\n" ~
    "36 the previous value will be retained\n" ~
    "58I can handle only one magnification ratio per job. So I've\n" ~
    "59reverted to the magnification you used earlier on this run.\n" ~
    "46Illegal magnification has been changed to 1000\n" ~
    "52The magnification ratio must be between 1 and 32768.\n" ~
    "04ETC.\n" ~
    "04BAD.\n" ~
    "02->\n" ~
    "22begin-group character \n" ~
    "20end-group character \n" ~
    "21math shift character \n" ~
    "26macro parameter character \n" ~
    "22superscript character \n" ~
    "20subscript character \n" ~
    "25end of alignment template\n" ~
    "12blank space \n" ~
    "11the letter \n" ~
    "14the character \n" ~
    "23[unknown command code!]\n" ~
    "02: \n" ~
    "08Runaway \n" ~
    "10definition\n" ~
    "08argument\n" ~
    "08preamble\n" ~
    "04text\n" ~
    "03<*>\n" ~
    "09<insert> \n" ~
    "06<read \n" ~
    "02l.\n" ~
    "11<argument> \n" ~
    "11<template> \n" ~
    "16<recently read> \n" ~
    "19<to be read again> \n" ~
    "16<inserted text> \n" ~
    "09<output> \n" ~
    "11<everypar> \n" ~
    "12<everymath> \n" ~
    "15<everydisplay> \n" ~
    "12<everyhbox> \n" ~
    "12<everyvbox> \n" ~
    "11<everyjob> \n" ~
    "10<everycr> \n" ~
    "07<mark> \n" ~
    "08<write> \n" ~
    "16input stack size\n" ~
    "05write\n" ~
    "48(interwoven alignment preambles are not allowed)\n" ~
    "17text input levels\n" ~
    "03par\n" ~
    "11Incomplete \n" ~
    "34; all text was ignored after line \n" ~
    "54A forbidden control sequence occurred in skipped text.\n" ~
    "59This kind of error happens when you say `\\if...' and forget\n" ~
    "59the matching `\\fi'. I've inserted a `\\fi'; this might work.\n" ~
    "53The file ended while I was skipping conditional text.\n" ~
    "10File ended\n" ~
    "32Forbidden control sequence found\n" ~
    "16 while scanning \n" ~
    "04 of \n" ~
    "46I suspect you have forgotten a `}', causing me\n" ~
    "41to read past where you wanted me to stop.\n" ~
    "49I'll try to recover; but if the error is serious,\n" ~
    "51you'd better type `E' or `X' now and fix your file.\n" ~
    "03use\n" ~
    "39Text line contains an invalid character\n" ~
    "53A funny symbol that I can't read has just been input.\n" ~
    "48Continue, and I'll forget that it ever happened.\n" ~
    "37(Please type a command or say `\\end')\n" ~
    "38*** (job aborted, no legal \\end found)\n" ~
    "02=>\n" ~
    "26Undefined control sequence\n" ~
    "47The control sequence at the end of the top line\n" ~
    "52of your error message was never \\def'ed. If you have\n" ~
    "55misspelled it (e.g., `\\hobx'), type `I' and the correct\n" ~
    "51spelling (e.g., `I\\hbox'). Otherwise just continue,\n" ~
    "45and I'll forget about whatever was undefined.\n" ~
    "08Missing \n" ~
    "09 inserted\n" ~
    "53The control sequence marked <to be read again> should\n" ~
    "42not appear between \\csname and \\endcsname.\n" ~
    "05input\n" ~
    "08endinput\n" ~
    "07topmark\n" ~
    "09firstmark\n" ~
    "07botmark\n" ~
    "14splitfirstmark\n" ~
    "12splitbotmark\n" ~
    "20parameter stack size\n" ~
    "12Argument of \n" ~
    "15 has an extra }\n" ~
    "58I've run across a `}' that doesn't seem to match anything.\n" ~
    "52For example, `\\def\\a#1{...}' and `\\a}' would produce\n" ~
    "54this error. If you simply proceed now, the `\\par' that\n" ~
    "52I've just inserted will cause me to report a runaway\n" ~
    "54argument that might be the root of the problem. But if\n" ~
    "57your `}' was spurious, just type `2' and it will go away.\n" ~
    "23Paragraph ended before \n" ~
    "13 was complete\n" ~
    "58I suspect you've forgotten a `}', causing me to apply this\n" ~
    "54control sequence to too much text. How can we recover?\n" ~
    "59My plan is to forget the whole thing and hope for the best.\n" ~
    "07Use of \n" ~
    "29 doesn't match its definition\n" ~
    "54If you say, e.g., `\\def\\a1{...}', then you must always\n" ~
    "52put `1' after `\\a', since control sequence names are\n" ~
    "52made up of letters only. The macro here has not been\n" ~
    "51followed by the required stuff, so I'm ignoring it.\n" ~
    "02<-\n" ~
    "18Missing { inserted\n" ~
    "52A left brace was mandatory here, so I've put one in.\n" ~
    "55You might want to delete and/or insert some corrections\n" ~
    "48so that I will find a matching right brace soon.\n" ~
    "54(If you're confused by all this, try typing `I}' now.)\n" ~
    "23Incompatible glue units\n" ~
    "52I'm going to assume that 1mu=1pt when they're mixed.\n" ~
    "31Missing number, treated as zero\n" ~
    "47A number should have been here; I inserted `0'.\n" ~
    "54(If you can't figure out why I needed to see a number,\n" ~
    "51look up `weird error' in the index to The TeXbook.)\n" ~
    "11spacefactor\n" ~
    "09prevdepth\n" ~
    "10deadcycles\n" ~
    "15insertpenalties\n" ~
    "02wd\n" ~
    "02ht\n" ~
    "02dp\n" ~
    "11lastpenalty\n" ~
    "08lastkern\n" ~
    "08lastskip\n" ~
    "11inputlineno\n" ~
    "07badness\n" ~
    "09Improper \n" ~
    "54You can refer to \\spacefactor only in horizontal mode;\n" ~
    "54you can refer to \\prevdepth only in vertical mode; and\n" ~
    "48neither of these is meaningful inside \\write. So\n" ~
    "52I'm forgetting what you said and using zero instead.\n" ~
    "15You can't use `\n" ~
    "08' after \n" ~
    "17Bad register code\n" ~
    "44A register number must be between 0 and 255.\n" ~
    "27I changed this one to zero.\n" ~
    "18Bad character code\n" ~
    "45A character number must be between 0 and 255.\n" ~
    "10Bad number\n" ~
    "51Since I expected to read a number between 0 and 15,\n" ~
    "12Bad mathchar\n" ~
    "46A mathchar number must be between 0 and 32767.\n" ~
    "18Bad delimiter code\n" ~
    "56A numeric delimiter code must be between 0 and 2^{27}-1.\n" ~
    "28Improper alphabetic constant\n" ~
    "56A one-character control sequence belongs after a ` mark.\n" ~
    "37So I'm essentially inserting \\0 here.\n" ~
    "14Number too big\n" ~
    "54I can only go up to 2147483647='17777777777=\"7FFFFFFF,\n" ~
    "42so I'm using that number instead of yours.\n" ~
    "04true\n" ~
    "25Illegal unit of measure (\n" ~
    "18replaced by filll)\n" ~
    "35I dddon't go any higher than filll.\n" ~
    "02em\n" ~
    "02ex\n" ~
    "12mu inserted)\n" ~
    "48The unit of measurement in math glue must be mu.\n" ~
    "51To recover gracefully from this error, it's best to\n" ~
    "52delete the erroneous units; e.g., type `2' to delete\n" ~
    "45two letters. (See Chapter 27 of The TeXbook.)\n" ~
    "02in\n" ~
    "02pc\n" ~
    "02cm\n" ~
    "02mm\n" ~
    "02bp\n" ~
    "02dd\n" ~
    "02cc\n" ~
    "02sp\n" ~
    "12pt inserted)\n" ~
    "49Dimensions can be in units of em, ex, in, pt, pc,\n" ~
    "50cm, mm, dd, cc, bp, or sp; but yours is a new one!\n" ~
    "59I'll assume that you meant to say pt, for printer's points.\n" ~
    "19Dimension too large\n" ~
    "50I can't work with sizes bigger than about 19 feet.\n" ~
    "46Continue and I'll use the largest value I can.\n" ~
    "04plus\n" ~
    "05minus\n" ~
    "05width\n" ~
    "06height\n" ~
    "05depth\n" ~
    "06number\n" ~
    "12romannumeral\n" ~
    "06string\n" ~
    "07meaning\n" ~
    "08fontname\n" ~
    "07jobname\n" ~
    "04 at \n" ~
    "60Where was the left brace? You said something like `\\def\\a}',\n" ~
    "43which I'm going to interpret as `\\def\\a{}'.\n" ~
    "32You already have nine parameters\n" ~
    "45I'm going to ignore the # sign you just used,\n" ~
    "38as well as the token that followed it.\n" ~
    "41Parameters must be numbered consecutively\n" ~
    "57I've inserted the digit you should have used after the #.\n" ~
    "36Type `1' to delete what you did use.\n" ~
    "42Illegal parameter number in definition of \n" ~
    "41You meant to type ## instead of #, right?\n" ~
    "56Or maybe a } was forgotten somewhere earlier, and things\n" ~
    "58are all screwed up? I'm going to assume that you meant ##.\n" ~
    "49*** (cannot \\read from terminal in nonstop modes)\n" ~
    "18File ended within \n" ~
    "33This \\read has unbalanced braces.\n" ~
    "02if\n" ~
    "05ifcat\n" ~
    "05ifnum\n" ~
    "05ifdim\n" ~
    "05ifodd\n" ~
    "07ifvmode\n" ~
    "07ifhmode\n" ~
    "07ifmmode\n" ~
    "07ifinner\n" ~
    "06ifvoid\n" ~
    "06ifhbox\n" ~
    "06ifvbox\n" ~
    "03ifx\n" ~
    "05ifeof\n" ~
    "06iftrue\n" ~
    "07iffalse\n" ~
    "06ifcase\n" ~
    "02fi\n" ~
    "02or\n" ~
    "04else\n" ~
    "06Extra \n" ~
    "44I'm ignoring this; it doesn't match any \\if.\n" ~
    "06{true}\n" ~
    "07{false}\n" ~
    "23Missing = inserted for \n" ~
    "48I was expecting to see `<', `=', or `>'. Didn't.\n" ~
    "06{case \n" ~
    "10TeXinputs:\n" ~
    "09TeXfonts:\n" ~
    "04.fmt\n" ~
    "15input file name\n" ~
    "19I can't find file `\n" ~
    "23I can't write on file `\n" ~
    "02'.\n" ~
    "04.tex\n" ~
    "20Please type another \n" ~
    "45*** (job aborted, file error in nonstop mode)\n" ~
    "04.dvi\n" ~
    "20file name for output\n" ~
    "06texput\n" ~
    "04.log\n" ~
    "02**\n" ~
    "20transcript file name\n" ~
    "02  \n" ~
    "08nullfont\n" ~
    "05Font \n" ~
    "08 scaled \n" ~
    "36 not loadable: Bad metric (TFM) file\n" ~
    "42 not loadable: Metric (TFM) file not found\n" ~
    "50I wasn't able to read the size data for this font,\n" ~
    "40so I will ignore the font specification.\n" ~
    "48[Wizards can fix TFM files using TFtoPL/PLtoTF.]\n" ~
    "46You might try inserting a different font spec;\n" ~
    "57e.g., type `I\\font<same font id>=<substitute font name>'.\n" ~
    "04.tfm\n" ~
    "33 not loaded: Not enough room left\n" ~
    "52I'm afraid I won't be able to make use of this font,\n" ~
    "55because my memory for character-size data is too small.\n" ~
    "51If you're really stuck, ask a wizard to enlarge me.\n" ~
    "58Or maybe try `I\\font<same font id>=<name of loaded font>'.\n" ~
    "23Missing font identifier\n" ~
    "42I was looking for a control sequence whose\n" ~
    "42current meaning has been defined by \\font.\n" ~
    "10 has only \n" ~
    "21 fontdimen parameters\n" ~
    "51To increase the number of font parameters, you must\n" ~
    "53use \\fontdimen immediately after the \\font is loaded.\n" ~
    "11font memory\n" ~
    "31Missing character: There is no \n" ~
    "09 in font \n" ~
    "12 TeX output \n" ~
    "08vlistout\n" ~
    "31Completed box being shipped out\n" ~
    "21Memory usage before: \n" ~
    "08 after: \n" ~
    "19; still untouched: \n" ~
    "31Huge page cannot be shipped out\n" ~
    "50The page just created is more than 18 feet tall or\n" ~
    "58more than 18 feet wide, so I suspect something went wrong.\n" ~
    "35The following box has been deleted:\n" ~
    "19No pages of output.\n" ~
    "18Output written on \n" ~
    "05 page\n" ~
    "02, \n" ~
    "08 bytes).\n" ~
    "02to\n" ~
    "06spread\n" ~
    "09Underfull\n" ~
    "05Loose\n" ~
    "16 \\hbox (badness \n" ~
    "38) has occurred while \\output is active\n" ~
    "24) in paragraph at lines \n" ~
    "24) in alignment at lines \n" ~
    "02--\n" ~
    "19) detected at line \n" ~
    "16Overfull \\hbox (\n" ~
    "11pt too wide\n" ~
    "21Tight \\hbox (badness \n" ~
    "05vpack\n" ~
    "16 \\vbox (badness \n" ~
    "16Overfull \\vbox (\n" ~
    "11pt too high\n" ~
    "21Tight \\vbox (badness \n" ~
    "02{}\n" ~
    "12displaystyle\n" ~
    "09textstyle\n" ~
    "11scriptstyle\n" ~
    "17scriptscriptstyle\n" ~
    "14Unknown style!\n" ~
    "07mathord\n" ~
    "06mathop\n" ~
    "07mathbin\n" ~
    "07mathrel\n" ~
    "08mathopen\n" ~
    "09mathclose\n" ~
    "09mathpunct\n" ~
    "09mathinner\n" ~
    "08overline\n" ~
    "09underline\n" ~
    "04left\n" ~
    "05right\n" ~
    "06limits\n" ~
    "08nolimits\n" ~
    "20fraction, thickness \n" ~
    "09= default\n" ~
    "17, left-delimiter \n" ~
    "18, right-delimiter \n" ~
    "25 is undefined (character \n" ~
    "54Somewhere in the math formula just ended, you used the\n" ~
    "60stated character from an undefined font family. For example,\n" ~
    "58plain TeX doesn't allow \\it or \\sl in subscripts. Proceed,\n" ~
    "52and I'll try to forget that I needed that character.\n" ~
    "06mlist1\n" ~
    "06mlist2\n" ~
    "06mlist3\n" ~
    "640234000122*4000133**3**344*0400400*000000234000111*1111112341011\n" ~
    "06mlist4\n" ~
    "12 inside $$'s\n" ~
    "53Displays can use special alignments (like \\eqalignno)\n" ~
    "57only if nothing but the alignment itself is between $$'s.\n" ~
    "58So I've deleted the formulas that preceded this alignment.\n" ~
    "04span\n" ~
    "02cr\n" ~
    "04crcr\n" ~
    "11endtemplate\n" ~
    "24alignment tab character \n" ~
    "40Missing # inserted in alignment preamble\n" ~
    "50There should be exactly one # between &'s, when an\n" ~
    "56\\halign or \\valign is being set up. In this case you had\n" ~
    "47none, so I've put one in; maybe that will work.\n" ~
    "29Only one # is allowed per tab\n" ~
    "49more than one, so I'm ignoring all but the first.\n" ~
    "04endv\n" ~
    "40Extra alignment tab has been changed to \n" ~
    "52You have given more \\span or & marks than there were\n" ~
    "58in the preamble to the \\halign or \\valign now in progress.\n" ~
    "50So I'll assume that you meant to type \\cr instead.\n" ~
    "09256 spans\n" ~
    "06align1\n" ~
    "06align0\n" ~
    "44Infinite glue shrinkage found in a paragraph\n" ~
    "52The paragraph just ended includes some glue that has\n" ~
    "54infinite shrinkability, e.g., `\\hskip 0pt minus 1fil'.\n" ~
    "54Such glue doesn't belong there---it allows a paragraph\n" ~
    "59of any length to fit on one line. But it's safe to proceed,\n" ~
    "55since the offensive shrinkability has been made finite.\n" ~
    "05disc1\n" ~
    "05disc2\n" ~
    "02@@\n" ~
    "07: line \n" ~
    "03 t=\n" ~
    "06 -> @@\n" ~
    "07 via @@\n" ~
    "03 b=\n" ~
    "03 p=\n" ~
    "03 d=\n" ~
    "10@firstpass\n" ~
    "11@secondpass\n" ~
    "14@emergencypass\n" ~
    "09paragraph\n" ~
    "05disc3\n" ~
    "05disc4\n" ~
    "13line breaking\n" ~
    "05HYPH(\n" ~
    "11hyphenation\n" ~
    "16 will be flushed\n" ~
    "48Hyphenation exceptions must contain only letters\n" ~
    "51and hyphens. But continue; I'll forgive and forget.\n" ~
    "12Not a letter\n" ~
    "50Letters in \\hyphenation words must have \\lccode>0.\n" ~
    "47Proceed; I'll ignore the character I just read.\n" ~
    "20exception dictionary\n" ~
    "18pattern memory ops\n" ~
    "31pattern memory ops per language\n" ~
    "14pattern memory\n" ~
    "13Too late for \n" ~
    "08patterns\n" ~
    "53All patterns must be given before typesetting begins.\n" ~
    "04Bad \n" ~
    "17(See Appendix H.)\n" ~
    "09Nonletter\n" ~
    "17Duplicate pattern\n" ~
    "07pruning\n" ~
    "09vertbreak\n" ~
    "48Infinite glue shrinkage found in box being split\n" ~
    "52The box you are \\vsplitting contains some infinitely\n" ~
    "57shrinkable glue, e.g., `\\vss' or `\\vskip 0pt minus 1fil'.\n" ~
    "59Such glue doesn't belong there; but you can safely proceed,\n" ~
    "06vsplit\n" ~
    "09 needs a \n" ~
    "04vbox\n" ~
    "44The box you are trying to split is an \\hbox.\n" ~
    "49I can't split such a box, so I'll leave it alone.\n" ~
    "08pagegoal\n" ~
    "09pagetotal\n" ~
    "11pagestretch\n" ~
    "14pagefilstretch\n" ~
    "15pagefillstretch\n" ~
    "16pagefilllstretch\n" ~
    "10pageshrink\n" ~
    "09pagedepth\n" ~
    "04fill\n" ~
    "05filll\n" ~
    "17### current page:\n" ~
    "28 (held over for next output)\n" ~
    "13total height \n" ~
    "13 goal height \n" ~
    "06 adds \n" ~
    "03, #\n" ~
    "12 might split\n" ~
    "15%% goal height=\n" ~
    "12, max depth=\n" ~
    "38Insertions can only be added to a vbox\n" ~
    "40Tut tut: You're trying to \\insert into a\n" ~
    "41\\box register that now contains an \\hbox.\n" ~
    "47Proceed, and I'll discard its present contents.\n" ~
    "04page\n" ~
    "45Infinite glue shrinkage found on current page\n" ~
    "52The page about to be output contains some infinitely\n" ~
    "03 g=\n" ~
    "03 c=\n" ~
    "38Infinite glue shrinkage inserted from \n" ~
    "53The correction glue for page breaking with insertions\n" ~
    "52must have finite shrinkability. But you may proceed,\n" ~
    "07% split\n" ~
    "04 to \n" ~
    "15255 is not void\n" ~
    "53You shouldn't use \\box255 except in \\output routines.\n" ~
    "14Output loop---\n" ~
    "24 consecutive dead cycles\n" ~
    "57I've concluded that your \\output is awry; it never does a\n" ~
    "55\\shipout, so I'm shipping \\box255 out myself. Next time\n" ~
    "58increase \\maxdeadcycles if you want me to be more patient!\n" ~
    "25Unbalanced output routine\n" ~
    "58Your sneaky output routine has problematic {'s and/or }'s.\n" ~
    "41I can't handle that very well; good luck.\n" ~
    "33Output routine didn't use all of \n" ~
    "43Your \\output commands should empty \\box255,\n" ~
    "34e.g., by saying `\\shipout\\box255'.\n" ~
    "43Proceed; I'll discard its present contents.\n" ~
    "18Missing $ inserted\n" ~
    "56I've inserted a begin-math/end-math symbol since I think\n" ~
    "48you left one out. Proceed, with fingers crossed.\n" ~
    "05' in \n" ~
    "50Sorry, but I'm not programmed to handle this case;\n" ~
    "45I'll just pretend that you didn't ask for it.\n" ~
    "49If you're in the wrong mode, you might be able to\n" ~
    "58return to the right one by typing `I}' or `I$' or `I\\par'.\n" ~
    "03end\n" ~
    "04dump\n" ~
    "05hskip\n" ~
    "04hfil\n" ~
    "05hfill\n" ~
    "03hss\n" ~
    "07hfilneg\n" ~
    "05vskip\n" ~
    "04vfil\n" ~
    "05vfill\n" ~
    "03vss\n" ~
    "07vfilneg\n" ~
    "52I've inserted something that you may have forgotten.\n" ~
    "32(See the <inserted text> above.)\n" ~
    "48With luck, this will get me unwedged. But if you\n" ~
    "55really didn't forget anything, try typing `2' now; then\n" ~
    "56my insertion and my current dilemma will both disappear.\n" ~
    "06right.\n" ~
    "58Things are pretty mixed up, but I think the worst is over.\n" ~
    "12Too many }'s\n" ~
    "42You've closed more groups than you opened.\n" ~
    "51Such booboos are generally harmless, so keep going.\n" ~
    "10rightbrace\n" ~
    "22Extra }, or forgotten \n" ~
    "58I've deleted a group-closing symbol because it seems to be\n" ~
    "59spurious, as in `$x}$'. But perhaps the } is legitimate and\n" ~
    "59you forgot something else, as in `\\hbox{$x}'. In such cases\n" ~
    "58the way to recover is to insert both the forgotten and the\n" ~
    "40deleted material, e.g., by typing `I$}'.\n" ~
    "08moveleft\n" ~
    "09moveright\n" ~
    "05raise\n" ~
    "05lower\n" ~
    "04copy\n" ~
    "07lastbox\n" ~
    "04vtop\n" ~
    "04hbox\n" ~
    "07shipout\n" ~
    "07leaders\n" ~
    "08cleaders\n" ~
    "08xleaders\n" ~
    "35Leaders not followed by proper glue\n" ~
    "56You should say `\\leaders <box or rule><hskip or vskip>'.\n" ~
    "50I found the <box or rule>, but there's no suitable\n" ~
    "48<hskip or vskip>, so I'm ignoring these leaders.\n" ~
    "34Sorry; this \\lastbox will be void.\n" ~
    "58Sorry...I usually can't take things from the current page.\n" ~
    "37This \\lastbox will therefore be void.\n" ~
    "21Missing `to' inserted\n" ~
    "48I'm working on `\\vsplit<box number> to <dimen>';\n" ~
    "31will look for the <dimen> next.\n" ~
    "31A <box> was supposed to be here\n" ~
    "57I was expecting to see \\hbox or \\vbox or \\copy or \\box or\n" ~
    "59something like that. So you might find something missing in\n" ~
    "53your output. But keep trying; you can fix this later.\n" ~
    "06indent\n" ~
    "08noindent\n" ~
    "26' here except with leaders\n" ~
    "52To put a horizontal rule in an hbox or an alignment,\n" ~
    "56you should use \\leaders or \\hrulefill (see The TeXbook).\n" ~
    "10You can't \n" ~
    "45I'm changing to \\insert0; box 255 is special.\n" ~
    "32Try `I\\vskip-\\lastskip' instead.\n" ~
    "31Try `I\\kern-\\lastkern' instead.\n" ~
    "46Perhaps you can make the output routine do it.\n" ~
    "09unpenalty\n" ~
    "06unkern\n" ~
    "06unskip\n" ~
    "06unhbox\n" ~
    "07unhcopy\n" ~
    "06unvbox\n" ~
    "07unvcopy\n" ~
    "34Incompatible list can't be unboxed\n" ~
    "35Sorry, Pandora. (You sneaky devil.)\n" ~
    "58I refuse to unbox an \\hbox in vertical mode or vice versa.\n" ~
    "40And I can't open any boxes in math mode.\n" ~
    "13Illegal math \n" ~
    "54Sorry: The third part of a discretionary break must be\n" ~
    "57empty, in math formulas. I had to delete your third part.\n" ~
    "30Discretionary list is too long\n" ~
    "50Wow---I never thought anybody would tweak me here.\n" ~
    "56You can't seriously need such a huge discretionary list?\n" ~
    "27Improper discretionary list\n" ~
    "54Discretionary lists must contain only boxes and kerns.\n" ~
    "53The following discretionary sublist has been deleted:\n" ~
    "18Missing } inserted\n" ~
    "45I've put in what seems to be necessary to fix\n" ~
    "44the current column of the current alignment.\n" ~
    "43Try to go on, since this might almost work.\n" ~
    "10Misplaced \n" ~
    "55I can't figure out why you would want to use a tab mark\n" ~
    "50here. If you just want an ampersand, the remedy is\n" ~
    "52simple: Just type `I\\&' now. But if some right brace\n" ~
    "52up above has ended a previous alignment prematurely,\n" ~
    "52you're probably due for more error messages, and you\n" ~
    "57might try typing `S' now just to see what is salvageable.\n" ~
    "57or \\cr or \\span just now. If something like a right brace\n" ~
    "46I expect to see \\noalign only after the \\cr of\n" ~
    "49an alignment. Proceed, and I'll ignore this case.\n" ~
    "56I expect to see \\omit only after tab marks or the \\cr of\n" ~
    "53I'm guessing that you meant to end an alignment here.\n" ~
    "50I'm ignoring this, since I wasn't doing a \\csname.\n" ~
    "04eqno\n" ~
    "05leqno\n" ~
    "13displaylimits\n" ~
    "42Limit controls must follow a math operator\n" ~
    "57I'm ignoring this misplaced \\limits or \\nolimits command.\n" ~
    "30Missing delimiter (. inserted)\n" ~
    "52I was expecting to see something like `(' or `\\{' or\n" ~
    "55`\\}' here. If you typed, e.g., `{' instead of `\\{', you\n" ~
    "57should probably delete the `{' by typing `1' now, so that\n" ~
    "52braces don't get unbalanced. Otherwise just proceed.\n" ~
    "54Acceptable delimiters are characters whose \\delcode is\n" ~
    "58nonnegative, or you can use `\\delimiter <delimiter code>'.\n" ~
    "11Please use \n" ~
    "25 for accents in math mode\n" ~
    "55I'm changing \\accent to \\mathaccent here; wish me luck.\n" ~
    "59(Accents are not the same in formulas as they are in text.)\n" ~
    "18Double superscript\n" ~
    "43I treat `x^1^2' essentially like `x^1{}^2'.\n" ~
    "16Double subscript\n" ~
    "43I treat `x_1_2' essentially like `x_1{}_2'.\n" ~
    "05above\n" ~
    "04over\n" ~
    "04atop\n" ~
    "15abovewithdelims\n" ~
    "14overwithdelims\n" ~
    "14atopwithdelims\n" ~
    "35Ambiguous; you need another { and }\n" ~
    "55I'm ignoring this fraction specification, since I don't\n" ~
    "52know whether a construction like `x \\over y \\over z'\n" ~
    "53means `{x \\over y} \\over z' or `x \\over {y \\over z}'.\n" ~
    "49I'm ignoring a \\right that had no matching \\left.\n" ~
    "47Math formula deleted: Insufficient symbol fonts\n" ~
    "50Sorry, but I can't typeset math unless \\textfont 2\n" ~
    "50and \\scriptfont 2 and \\scriptscriptfont 2 have all\n" ~
    "50the \\fontdimen values needed in math symbol fonts.\n" ~
    "50Math formula deleted: Insufficient extension fonts\n" ~
    "50Sorry, but I can't typeset math unless \\textfont 3\n" ~
    "50and \\scriptfont 3 and \\scriptscriptfont 3 have all\n" ~
    "53the \\fontdimen values needed in math extension fonts.\n" ~
    "31Display math should end with $$\n" ~
    "59The `$' that I just saw supposedly matches a previous `$$'.\n" ~
    "49So I shall assume that you typed `$$' both times.\n" ~
    "07display\n" ~
    "19Missing $$ inserted\n" ~
    "04long\n" ~
    "05outer\n" ~
    "06global\n" ~
    "03def\n" ~
    "04gdef\n" ~
    "04edef\n" ~
    "04xdef\n" ~
    "06prefix\n" ~
    "29You can't use a prefix with `\n" ~
    "55I'll pretend you didn't say \\long or \\outer or \\global.\n" ~
    "06' or `\n" ~
    "08' with `\n" ~
    "49I'll pretend you didn't say \\long or \\outer here.\n" ~
    "33Missing control sequence inserted\n" ~
    "52Please don't say `\\def cs{...}', say `\\def\\cs{...}'.\n" ~
    "59I've inserted an inaccessible control sequence so that your\n" ~
    "60definition will be completed without mixing me up too badly.\n" ~
    "53You can recover graciously from this error, if you're\n" ~
    "42careful; see exercise 27.2 in The TeXbook.\n" ~
    "12inaccessible\n" ~
    "03let\n" ~
    "09futurelet\n" ~
    "07chardef\n" ~
    "11mathchardef\n" ~
    "08countdef\n" ~
    "08dimendef\n" ~
    "07skipdef\n" ~
    "09muskipdef\n" ~
    "07toksdef\n" ~
    "44You should have said `\\read<number> to \\cs'.\n" ~
    "34I'm going to look for the \\cs now.\n" ~
    "14Invalid code (\n" ~
    "29), should be in the range 0..\n" ~
    "21), should be at most \n" ~
    "54I'm going to use 0 instead of that illegal code value.\n" ~
    "02by\n" ~
    "19Arithmetic overflow\n" ~
    "50I can't carry out that multiplication or division,\n" ~
    "33since the result is out of range.\n" ~
    "55I'm forgetting what you said and not changing anything.\n" ~
    "57Sorry, \\setbox is not allowed after \\halign in a display,\n" ~
    "45or between \\accent and an accented character.\n" ~
    "16Bad space factor\n" ~
    "47I allow only values in the range 1..32767 here.\n" ~
    "37I allow only nonnegative values here.\n" ~
    "37Patterns can be loaded only by INITEX\n" ~
    "10hyphenchar\n" ~
    "08skewchar\n" ~
    "04FONT\n" ~
    "02at\n" ~
    "06scaled\n" ~
    "20Improper `at' size (\n" ~
    "21pt), replaced by 10pt\n" ~
    "50I can only handle fonts at positive sizes that are\n" ~
    "56less than 2048pt, so I've changed what you said to 10pt.\n" ~
    "12select font \n" ~
    "13errorstopmode\n" ~
    "06openin\n" ~
    "07closein\n" ~
    "07message\n" ~
    "10errmessage\n" ~
    "31(That was another \\errmessage.)\n" ~
    "50This error message was generated by an \\errmessage\n" ~
    "43command, so I can't give any explicit help.\n" ~
    "54Pretend that you're Hercule Poirot: Examine all clues,\n" ~
    "41and deduce the truth by order and method.\n" ~
    "09lowercase\n" ~
    "09uppercase\n" ~
    "04show\n" ~
    "07showbox\n" ~
    "07showthe\n" ~
    "09showlists\n" ~
    "57This isn't an error message; I'm just \\showing something.\n" ~
    "46Type `I\\show...' to show more (e.g., \\show\\cs,\n" ~
    "43\\showthe\\count10, \\showbox255, \\showlists).\n" ~
    "54And type `I\\tracingonline=1\\show...' to show boxes and\n" ~
    "57lists on your terminal as well as in the transcript file.\n" ~
    "02> \n" ~
    "09undefined\n" ~
    "05macro\n" ~
    "10long macro\n" ~
    "11outer macro\n" ~
    "17outer endtemplate\n" ~
    "06> \\box\n" ~
    "02OK\n" ~
    "26 (see the transcript file)\n" ~
    "09 (INITEX)\n" ~
    "29You can't dump inside a group\n" ~
    "24`{...\\dump}' is a no-no.\n" ~
    "25 strings of total length \n" ~
    "43 memory locations dumped; current usage is \n" ~
    "30 multiletter control sequences\n" ~
    "24 words of font info for \n" ~
    "15 preloaded font\n" ~
    "05\\font\n" ~
    "22 hyphenation exception\n" ~
    "27Hyphenation trie of length \n" ~
    "05 has \n" ~
    "03 op\n" ~
    "08 out of \n" ~
    "14 for language \n" ~
    "19 (preloaded format=\n" ~
    "16format file name\n" ~
    "26Beginning to dump on file \n" ~
    "22Transcript written on \n" ~
    "02 )\n" ~
    "13end occurred \n" ~
    "24inside a group at level \n" ~
    "05when \n" ~
    "09 on line \n" ~
    "16 was incomplete)\n" ~
    "52(see the transcript file for additional information)\n" ~
    "35(\\dump is performed only by INITEX)\n" ~
    "21debug # (-1 to exit):\n" ~
    "07openout\n" ~
    "08closeout\n" ~
    "07special\n" ~
    "09immediate\n" ~
    "11setlanguage\n" ~
    "20[unknown extension!]\n" ~
    "04ext1\n" ~
    "12 (hyphenmin \n" ~
    "08whatsit?\n" ~
    "04ext2\n" ~
    "04ext3\n" ~
    "08endwrite\n" ~
    "24Unbalanced write command\n" ~
    "59On this page there's a \\write with fewer real {'s than }'s.\n" ~
    "04ext4\n" ~
    "16output file name\n" ~
    "*504454778\n";
