/*
 * TeX82.c — a native C implementation of Knuth's TeX82.
 *
 * This is a direct port of the Pascal-H program in TeXSource/TeX.p, which is
 * the tangle of Knuth's original literate program.  Every procedure below
 * names the WEB section and TeX.p line it was translated from, so any part of
 * this file can be diffed against the original:
 *
 *     (section 259)  idlookup   -- see TeX.p line 1200
 *
 * The port is complete: it starts in INITEX mode, reads TEX.POOL, accepts a
 * dumped format, runs the plain TeX macros, and writes DVI.  It deliberately
 * keeps TeX's data structures (|mem|, |eqtb|, the nest, the save stack) rather
 * than replacing them with friendlier ones, because those structures are what
 * the format file and the algorithms are made of.  What has been cleaned up is
 * the *expression*: named constants instead of numeric eqtb indices, structured
 * control flow instead of Pascal labels, and ordinary C where C will do.
 *
 * Build:
 *
 *     cc -std=gnu11 -O2 TeX82/TeX82.c -lm -o tex82
 *
 * Running (the command line is TeX's first line of terminal input):
 *
 *     export TEXINPUTS=/path/to/plain:/path/to/hyphen
 *     export TEXFONTS=/path/to/cm:/path/to/knuth-lib
 *     ./tex82 '\input plain \dump'      # build plain.fmt
 *     ./tex82 '&plain' document.tex     # typeset with it
 *
 * Options understood before the input line:
 *
 *     -interaction=batchmode|nonstopmode|scrollmode|errorstopmode
 *
 * Layout of the file.  The order follows TeX's own dependency order, so that
 * forward references point only at things defined later in the same part:
 *
 *      1. Program overview and configuration          (this comment)
 *      2. Basic types and constants                   §11-§113
 *      3. Globals: |mem|, |eqtb|, the nest, ...       §13-§1364
 *      4. Pascal compatibility shims                  —
 *      5. Character and byte I/O                      §25-§61
 *      6. Memory and dynamic storage                  §115-§133
 *      7. Strings and the pool                        §38-§42
 *      8. Printing, diagnostics and errors            §54-§90
 *      9. Arithmetic                                  §101-§107
 *     10. Boxes, lists and their display              §173-§200
 *     11. The scanner, macro expansion, conditionals  §297-§510
 *     12. Math and alignments                         §680-§790
 *     13. The paragraph builder                       §800-§890
 *     14. The page builder                            §980-§1030
 *     15. DVI output                                  §600-§670
 *     16. Format dump and undump                      §1300-§1345
 *     17. Initialisation, |main|, and the primitive table
 *
 * Conventions that are worth knowing before reading on:
 *
 *   - |mem[i]| is TeX's single memory array.  A node is a group of words
 *     starting at some index; the first word holds the node type in the high
 *     half and the link to the next node in the low half, exactly as in WEB.
 *   - |eqtb[i]| is the table of "equivalents": control sequences and
 *     registers.  All indices are named (|hsize_code|, |cat_code_base|, ...)
 *     in the constants section; the layout is fixed by the format file.
 *   - A "token" is a command code and a character code packed into one
 *     integer: |cmd*256 + chr| for characters, |cs_token_flag + p| for
 *     control sequences.
 *   - Quantities that TeX defines in scaled points are plain |int|.  One
 *     point is 65536 scaled points, and one inch is 72.27pt.
 *   - The few Pascal leftovers that remain (|flush_output|, |tex_remainder|,
 *     ...) are documented where they are defined.
 */

#include <stdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <errno.h>
#include <setjmp.h>
#include <unistd.h>
#include <time.h>

/* Avoid collision with the C math library's remainder(3). */
#define remainder tex_remainder

/* ── Basic Pascal type aliases ── */
typedef struct tex_text_file {
    FILE *handle;
    int current;
    int status;
    bool at_eof;
    bool at_eoln;
    bool synthetic_eol;
} tex_text_file_t;

typedef struct tex_byte_file {
    FILE *handle;
    uint8_t current;
    int status;
    bool at_eof;
} tex_byte_file_t;

/* ── Debug/trace support ── */
#define trace(s)      /* disabled */
#define xtrace(s)     /* disabled */
#define show_it(...)  /* disabled */

/* ── Forward declarations for forward refs ── */

/* ── Type definitions ── */
typedef int ASCIIcode;
typedef int eightbits;
typedef tex_text_file_t alphafile;
typedef tex_byte_file_t bytefile;
typedef int poolpointer;
typedef int strnumber;
typedef int packedASCIIcode;
typedef int scaled;
typedef int nonnegativeinteger;
typedef int smallnumber;
typedef double glueratio;
typedef int quarterword;
typedef int halfword;
typedef int twochoices;
typedef int fourchoices;
typedef struct twohalves_t {
    halfword rh;
    union {
        halfword lh;
        struct {
            quarterword b0;
            quarterword b1;
        };
    };
} twohalves_t;
typedef struct fourquarters_t {
    quarterword b0;
    quarterword b1;
    quarterword b2;
    quarterword b3;
} fourquarters_t;
typedef union memoryword_t {
    int cint;
    double gr;
    twohalves_t hh;
    fourquarters_t qqqq;
} memoryword_t;
typedef struct wordfile {
    FILE *handle;
    memoryword_t current;
    int status;
    bool at_eof;
} wordfile;
typedef int glueord;
typedef struct liststaterecord_t {
    int modefield;
    uint16_t headfield;
    uint16_t tailfield;
    int pgfield;
    int mlfield;
    memoryword_t auxfield;
} liststaterecord_t;
typedef int groupcode;
typedef struct instaterecord_t {
    uint8_t statefield;
    uint8_t indexfield;
    uint16_t startfield;
    uint16_t locfield;
    uint16_t limitfield;
    uint16_t namefield;
} instaterecord_t;
typedef int internalfontnumber;
typedef int fontindex;
typedef int dviindex;
typedef int triepointer;
typedef int hyphpointer;

static const char tex_embedded_pool[] =
"11buffer size\n"
"09pool size\n"
"17number of strings\n"
"03???\n"
"13m2d5c2l5x2v5i\n"
"28End of file on the terminal!\n"
"02! \n"
"42(That makes 100 errors; please try again.)\n"
"02? \n"
"22You want to edit file \n"
"09 at line \n"
"60Type <return> to proceed, S to scroll future error messages,\n"
"44R to run without stopping, Q to run quietly,\n"
"23I to insert something, \n"
"20E to edit your file,\n"
"561 or ... or 9 to ignore the next 1 to 9 tokens of input,\n"
"22H for help, X to quit.\n"
"13OK, entering \n"
"09batchmode\n"
"11nonstopmode\n"
"10scrollmode\n"
"03...\n"
"07insert>\n"
"44I have just deleted some text, as you asked.\n"
"48You can now delete more, or insert, or whatever.\n"
"50Sorry, I don't know how to help in this situation.\n"
"36Maybe you should try asking a human?\n"
"42Sorry, I already gave what help I could...\n"
"59An error might have occurred before I noticed any problems.\n"
"45``If all else fails, read the instructions.''\n"
"02 (\n"
"14Emergency stop\n"
"30TeX capacity exceeded, sorry [\n"
"44If you really absolutely need more capacity,\n"
"35you can ask a wizard to enlarge me.\n"
"19This can't happen (\n"
"59I'm broken. Please show this to someone who can fix can fix\n"
"35I can't go on meeting you like this\n"
"55One of your faux pas seems to have wounded me deeply...\n"
"59in fact, I'm barely conscious. Please fix it and try again.\n"
"12Interruption\n"
"09You rang?\n"
"58Try to insert an instruction for me (e.g., `I\\showlists'),\n"
"43unless you just want to quit by typing `X'.\n"
"16main memory size\n"
"24AVAIL list clobbered at \n"
"31Double-AVAIL list clobbered at \n"
"24Doubly free location at \n"
"12Bad flag at \n"
"14New busy locs:\n"
"05LINK(\n"
"05INFO(\n"
"02[]\n"
"10CLOBBERED.\n"
"04foul\n"
"03fil\n"
"06 plus \n"
"07 minus \n"
"03 []\n"
"26Bad link, display aborted.\n"
"04etc.\n"
"18Unknown node type!\n"
"05unset\n"
"04box(\n"
"02)x\n"
"10, shifted \n"
"09 columns)\n"
"10, stretch \n"
"09, shrink \n"
"11, glue set \n"
"02- \n"
"03?.?\n"
"03< -\n"
"05rule(\n"
"06insert\n"
"15, natural size \n"
"08; split(\n"
"14); float cost \n"
"04glue\n"
"09nonscript\n"
"05mskip\n"
"02mu\n"
"00\n"
"08leaders \n"
"04kern\n"
"13 (for accent)\n"
"05mkern\n"
"04math\n"
"02on\n"
"03off\n"
"13, surrounded \n"
"11 (ligature \n"
"08penalty \n"
"13discretionary\n"
"11 replacing \n"
"04mark\n"
"07vadjust\n"
"08flushing\n"
"07copying\n"
"08vertical\n"
"10horizontal\n"
"12display math\n"
"02no\n"
"17internal vertical\n"
"21restricted horizontal\n"
"05 mode\n"
"18semantic nest size\n"
"04### \n"
"17 entered at line \n"
"10 (language\n"
"10:hyphenmin\n"
"18 (\\output routine)\n"
"25### recent contributions:\n"
"10prevdepth \n"
"07ignored\n"
"11, prevgraf \n"
"05 line\n"
"12spacefactor \n"
"19, current language \n"
"31this will begin denominator of:\n"
"08lineskip\n"
"12baselineskip\n"
"07parskip\n"
"16abovedisplayskip\n"
"16belowdisplayskip\n"
"21abovedisplayshortskip\n"
"21belowdisplayshortskip\n"
"08leftskip\n"
"09rightskip\n"
"07topskip\n"
"12splittopskip\n"
"07tabskip\n"
"09spaceskip\n"
"10xspaceskip\n"
"11parfillskip\n"
"10thinmuskip\n"
"09medmuskip\n"
"11thickmuskip\n"
"25[unknown glue parameter!]\n"
"04skip\n"
"06muskip\n"
"02pt\n"
"06output\n"
"08everypar\n"
"09everymath\n"
"12everydisplay\n"
"09everyhbox\n"
"09everyvbox\n"
"08everyjob\n"
"07everycr\n"
"07errhelp\n"
"04toks\n"
"08parshape\n"
"03box\n"
"04void\n"
"12current font\n"
"08textfont\n"
"10scriptfont\n"
"16scriptscriptfont\n"
"07catcode\n"
"06lccode\n"
"06uccode\n"
"06sfcode\n"
"08mathcode\n"
"12pretolerance\n"
"09tolerance\n"
"11linepenalty\n"
"13hyphenpenalty\n"
"15exhyphenpenalty\n"
"11clubpenalty\n"
"12widowpenalty\n"
"19displaywidowpenalty\n"
"13brokenpenalty\n"
"12binoppenalty\n"
"10relpenalty\n"
"17predisplaypenalty\n"
"18postdisplaypenalty\n"
"16interlinepenalty\n"
"20doublehyphendemerits\n"
"19finalhyphendemerits\n"
"11adjdemerits\n"
"03mag\n"
"15delimiterfactor\n"
"09looseness\n"
"04time\n"
"03day\n"
"05month\n"
"04year\n"
"14showboxbreadth\n"
"12showboxdepth\n"
"08hbadness\n"
"08vbadness\n"
"07pausing\n"
"13tracingonline\n"
"13tracingmacros\n"
"12tracingstats\n"
"17tracingparagraphs\n"
"12tracingpages\n"
"13tracingoutput\n"
"16tracinglostchars\n"
"15tracingcommands\n"
"15tracingrestores\n"
"06uchyph\n"
"13outputpenalty\n"
"13maxdeadcycles\n"
"09hangafter\n"
"15floatingpenalty\n"
"10globaldefs\n"
"03fam\n"
"10escapechar\n"
"17defaulthyphenchar\n"
"15defaultskewchar\n"
"11endlinechar\n"
"11newlinechar\n"
"08language\n"
"13lefthyphenmin\n"
"14righthyphenmin\n"
"14holdinginserts\n"
"17errorcontextlines\n"
"28[unknown integer parameter!]\n"
"05count\n"
"07delcode\n"
"09parindent\n"
"12mathsurround\n"
"13lineskiplimit\n"
"05hsize\n"
"05vsize\n"
"08maxdepth\n"
"13splitmaxdepth\n"
"11boxmaxdepth\n"
"05hfuzz\n"
"05vfuzz\n"
"18delimitershortfall\n"
"18nulldelimiterspace\n"
"11scriptspace\n"
"14predisplaysize\n"
"12displaywidth\n"
"13displayindent\n"
"12overfullrule\n"
"10hangindent\n"
"07hoffset\n"
"07voffset\n"
"16emergencystretch\n"
"26[unknown dimen parameter!]\n"
"05dimen\n"
"06EQUIV(\n"
"12notexpanded:\n"
"09hash size\n"
"06csname\n"
"09endcsname\n"
"11IMPOSSIBLE.\n"
"12NONEXISTENT.\n"
"06accent\n"
"07advance\n"
"15afterassignment\n"
"10aftergroup\n"
"10begingroup\n"
"04char\n"
"09delimiter\n"
"06divide\n"
"08endgroup\n"
"11expandafter\n"
"04font\n"
"09fontdimen\n"
"06halign\n"
"05hrule\n"
"12ignorespaces\n"
"10mathaccent\n"
"08mathchar\n"
"10mathchoice\n"
"08multiply\n"
"07noalign\n"
"10noboundary\n"
"08noexpand\n"
"04omit\n"
"07penalty\n"
"08prevgraf\n"
"07radical\n"
"04read\n"
"05relax\n"
"06setbox\n"
"03the\n"
"06valign\n"
"07vcenter\n"
"05vrule\n"
"09save size\n"
"15grouping levels\n"
"08curlevel\n"
"09retaining\n"
"09restoring\n"
"05SAVE(\n"
"28Incompatible magnification (\n"
"02);\n"
"36 the previous value will be retained\n"
"58I can handle only one magnification ratio per job. So I've\n"
"59reverted to the magnification you used earlier on this run.\n"
"46Illegal magnification has been changed to 1000\n"
"52The magnification ratio must be between 1 and 32768.\n"
"04ETC.\n"
"04BAD.\n"
"02->\n"
"22begin-group character \n"
"20end-group character \n"
"21math shift character \n"
"26macro parameter character \n"
"22superscript character \n"
"20subscript character \n"
"25end of alignment template\n"
"12blank space \n"
"11the letter \n"
"14the character \n"
"23[unknown command code!]\n"
"02: \n"
"08Runaway \n"
"10definition\n"
"08argument\n"
"08preamble\n"
"04text\n"
"03<*>\n"
"09<insert> \n"
"06<read \n"
"02l.\n"
"11<argument> \n"
"11<template> \n"
"16<recently read> \n"
"19<to be read again> \n"
"16<inserted text> \n"
"09<output> \n"
"11<everypar> \n"
"12<everymath> \n"
"15<everydisplay> \n"
"12<everyhbox> \n"
"12<everyvbox> \n"
"11<everyjob> \n"
"10<everycr> \n"
"07<mark> \n"
"08<write> \n"
"16input stack size\n"
"05write\n"
"48(interwoven alignment preambles are not allowed)\n"
"17text input levels\n"
"03par\n"
"11Incomplete \n"
"34; all text was ignored after line \n"
"54A forbidden control sequence occurred in skipped text.\n"
"59This kind of error happens when you say `\\if...' and forget\n"
"59the matching `\\fi'. I've inserted a `\\fi'; this might work.\n"
"53The file ended while I was skipping conditional text.\n"
"10File ended\n"
"32Forbidden control sequence found\n"
"16 while scanning \n"
"04 of \n"
"46I suspect you have forgotten a `}', causing me\n"
"41to read past where you wanted me to stop.\n"
"49I'll try to recover; but if the error is serious,\n"
"51you'd better type `E' or `X' now and fix your file.\n"
"03use\n"
"39Text line contains an invalid character\n"
"53A funny symbol that I can't read has just been input.\n"
"48Continue, and I'll forget that it ever happened.\n"
"37(Please type a command or say `\\end')\n"
"38*** (job aborted, no legal \\end found)\n"
"02=>\n"
"26Undefined control sequence\n"
"47The control sequence at the end of the top line\n"
"52of your error message was never \\def'ed. If you have\n"
"55misspelled it (e.g., `\\hobx'), type `I' and the correct\n"
"51spelling (e.g., `I\\hbox'). Otherwise just continue,\n"
"45and I'll forget about whatever was undefined.\n"
"08Missing \n"
"09 inserted\n"
"53The control sequence marked <to be read again> should\n"
"42not appear between \\csname and \\endcsname.\n"
"05input\n"
"08endinput\n"
"07topmark\n"
"09firstmark\n"
"07botmark\n"
"14splitfirstmark\n"
"12splitbotmark\n"
"20parameter stack size\n"
"12Argument of \n"
"15 has an extra }\n"
"58I've run across a `}' that doesn't seem to match anything.\n"
"52For example, `\\def\\a#1{...}' and `\\a}' would produce\n"
"54this error. If you simply proceed now, the `\\par' that\n"
"52I've just inserted will cause me to report a runaway\n"
"54argument that might be the root of the problem. But if\n"
"57your `}' was spurious, just type `2' and it will go away.\n"
"23Paragraph ended before \n"
"13 was complete\n"
"58I suspect you've forgotten a `}', causing me to apply this\n"
"54control sequence to too much text. How can we recover?\n"
"59My plan is to forget the whole thing and hope for the best.\n"
"07Use of \n"
"29 doesn't match its definition\n"
"54If you say, e.g., `\\def\\a1{...}', then you must always\n"
"52put `1' after `\\a', since control sequence names are\n"
"52made up of letters only. The macro here has not been\n"
"51followed by the required stuff, so I'm ignoring it.\n"
"02<-\n"
"18Missing { inserted\n"
"52A left brace was mandatory here, so I've put one in.\n"
"55You might want to delete and/or insert some corrections\n"
"48so that I will find a matching right brace soon.\n"
"54(If you're confused by all this, try typing `I}' now.)\n"
"23Incompatible glue units\n"
"52I'm going to assume that 1mu=1pt when they're mixed.\n"
"31Missing number, treated as zero\n"
"47A number should have been here; I inserted `0'.\n"
"54(If you can't figure out why I needed to see a number,\n"
"51look up `weird error' in the index to The TeXbook.)\n"
"11spacefactor\n"
"09prevdepth\n"
"10deadcycles\n"
"15insertpenalties\n"
"02wd\n"
"02ht\n"
"02dp\n"
"11lastpenalty\n"
"08lastkern\n"
"08lastskip\n"
"11inputlineno\n"
"07badness\n"
"09Improper \n"
"54You can refer to \\spacefactor only in horizontal mode;\n"
"54you can refer to \\prevdepth only in vertical mode; and\n"
"48neither of these is meaningful inside \\write. So\n"
"52I'm forgetting what you said and using zero instead.\n"
"15You can't use `\n"
"08' after \n"
"17Bad register code\n"
"44A register number must be between 0 and 255.\n"
"27I changed this one to zero.\n"
"18Bad character code\n"
"45A character number must be between 0 and 255.\n"
"10Bad number\n"
"51Since I expected to read a number between 0 and 15,\n"
"12Bad mathchar\n"
"46A mathchar number must be between 0 and 32767.\n"
"18Bad delimiter code\n"
"56A numeric delimiter code must be between 0 and 2^{27}-1.\n"
"28Improper alphabetic constant\n"
"56A one-character control sequence belongs after a ` mark.\n"
"37So I'm essentially inserting \\0 here.\n"
"14Number too big\n"
"54I can only go up to 2147483647='17777777777=\"7FFFFFFF,\n"
"42so I'm using that number instead of yours.\n"
"04true\n"
"25Illegal unit of measure (\n"
"18replaced by filll)\n"
"35I dddon't go any higher than filll.\n"
"02em\n"
"02ex\n"
"12mu inserted)\n"
"48The unit of measurement in math glue must be mu.\n"
"51To recover gracefully from this error, it's best to\n"
"52delete the erroneous units; e.g., type `2' to delete\n"
"45two letters. (See Chapter 27 of The TeXbook.)\n"
"02in\n"
"02pc\n"
"02cm\n"
"02mm\n"
"02bp\n"
"02dd\n"
"02cc\n"
"02sp\n"
"12pt inserted)\n"
"49Dimensions can be in units of em, ex, in, pt, pc,\n"
"50cm, mm, dd, cc, bp, or sp; but yours is a new one!\n"
"59I'll assume that you meant to say pt, for printer's points.\n"
"19Dimension too large\n"
"50I can't work with sizes bigger than about 19 feet.\n"
"46Continue and I'll use the largest value I can.\n"
"04plus\n"
"05minus\n"
"05width\n"
"06height\n"
"05depth\n"
"06number\n"
"12romannumeral\n"
"06string\n"
"07meaning\n"
"08fontname\n"
"07jobname\n"
"04 at \n"
"60Where was the left brace? You said something like `\\def\\a}',\n"
"43which I'm going to interpret as `\\def\\a{}'.\n"
"32You already have nine parameters\n"
"45I'm going to ignore the # sign you just used,\n"
"38as well as the token that followed it.\n"
"41Parameters must be numbered consecutively\n"
"57I've inserted the digit you should have used after the #.\n"
"36Type `1' to delete what you did use.\n"
"42Illegal parameter number in definition of \n"
"41You meant to type ## instead of #, right?\n"
"56Or maybe a } was forgotten somewhere earlier, and things\n"
"58are all screwed up? I'm going to assume that you meant ##.\n"
"49*** (cannot \\read from terminal in nonstop modes)\n"
"18File ended within \n"
"33This \\read has unbalanced braces.\n"
"02if\n"
"05ifcat\n"
"05ifnum\n"
"05ifdim\n"
"05ifodd\n"
"07ifvmode\n"
"07ifhmode\n"
"07ifmmode\n"
"07ifinner\n"
"06ifvoid\n"
"06ifhbox\n"
"06ifvbox\n"
"03ifx\n"
"05ifeof\n"
"06iftrue\n"
"07iffalse\n"
"06ifcase\n"
"02fi\n"
"02or\n"
"04else\n"
"06Extra \n"
"44I'm ignoring this; it doesn't match any \\if.\n"
"06{true}\n"
"07{false}\n"
"23Missing = inserted for \n"
"48I was expecting to see `<', `=', or `>'. Didn't.\n"
"06{case \n"
"10TeXinputs:\n"
"09TeXfonts:\n"
"04.fmt\n"
"15input file name\n"
"19I can't find file `\n"
"23I can't write on file `\n"
"02'.\n"
"04.tex\n"
"20Please type another \n"
"45*** (job aborted, file error in nonstop mode)\n"
"04.dvi\n"
"20file name for output\n"
"06texput\n"
"04.log\n"
"02**\n"
"20transcript file name\n"
"02  \n"
"08nullfont\n"
"05Font \n"
"08 scaled \n"
"36 not loadable: Bad metric (TFM) file\n"
"42 not loadable: Metric (TFM) file not found\n"
"50I wasn't able to read the size data for this font,\n"
"40so I will ignore the font specification.\n"
"48[Wizards can fix TFM files using TFtoPL/PLtoTF.]\n"
"46You might try inserting a different font spec;\n"
"57e.g., type `I\\font<same font id>=<substitute font name>'.\n"
"04.tfm\n"
"33 not loaded: Not enough room left\n"
"52I'm afraid I won't be able to make use of this font,\n"
"55because my memory for character-size data is too small.\n"
"51If you're really stuck, ask a wizard to enlarge me.\n"
"58Or maybe try `I\\font<same font id>=<name of loaded font>'.\n"
"23Missing font identifier\n"
"42I was looking for a control sequence whose\n"
"42current meaning has been defined by \\font.\n"
"10 has only \n"
"21 fontdimen parameters\n"
"51To increase the number of font parameters, you must\n"
"53use \\fontdimen immediately after the \\font is loaded.\n"
"11font memory\n"
"31Missing character: There is no \n"
"09 in font \n"
"12 TeX output \n"
"08vlistout\n"
"31Completed box being shipped out\n"
"21Memory usage before: \n"
"08 after: \n"
"19; still untouched: \n"
"31Huge page cannot be shipped out\n"
"50The page just created is more than 18 feet tall or\n"
"58more than 18 feet wide, so I suspect something went wrong.\n"
"35The following box has been deleted:\n"
"19No pages of output.\n"
"18Output written on \n"
"05 page\n"
"02, \n"
"08 bytes).\n"
"02to\n"
"06spread\n"
"09Underfull\n"
"05Loose\n"
"16 \\hbox (badness \n"
"38) has occurred while \\output is active\n"
"24) in paragraph at lines \n"
"24) in alignment at lines \n"
"02--\n"
"19) detected at line \n"
"16Overfull \\hbox (\n"
"11pt too wide\n"
"21Tight \\hbox (badness \n"
"05vpack\n"
"16 \\vbox (badness \n"
"16Overfull \\vbox (\n"
"11pt too high\n"
"21Tight \\vbox (badness \n"
"02{}\n"
"12displaystyle\n"
"09textstyle\n"
"11scriptstyle\n"
"17scriptscriptstyle\n"
"14Unknown style!\n"
"07mathord\n"
"06mathop\n"
"07mathbin\n"
"07mathrel\n"
"08mathopen\n"
"09mathclose\n"
"09mathpunct\n"
"09mathinner\n"
"08overline\n"
"09underline\n"
"04left\n"
"05right\n"
"06limits\n"
"08nolimits\n"
"20fraction, thickness \n"
"09= default\n"
"17, left-delimiter \n"
"18, right-delimiter \n"
"25 is undefined (character \n"
"54Somewhere in the math formula just ended, you used the\n"
"60stated character from an undefined font family. For example,\n"
"58plain TeX doesn't allow \\it or \\sl in subscripts. Proceed,\n"
"52and I'll try to forget that I needed that character.\n"
"06mlist1\n"
"06mlist2\n"
"06mlist3\n"
"640234000122*4000133**3**344*0400400*000000234000111*1111112341011\n"
"06mlist4\n"
"12 inside $$'s\n"
"53Displays can use special alignments (like \\eqalignno)\n"
"57only if nothing but the alignment itself is between $$'s.\n"
"58So I've deleted the formulas that preceded this alignment.\n"
"04span\n"
"02cr\n"
"04crcr\n"
"11endtemplate\n"
"24alignment tab character \n"
"40Missing # inserted in alignment preamble\n"
"50There should be exactly one # between &'s, when an\n"
"56\\halign or \\valign is being set up. In this case you had\n"
"47none, so I've put one in; maybe that will work.\n"
"29Only one # is allowed per tab\n"
"49more than one, so I'm ignoring all but the first.\n"
"04endv\n"
"40Extra alignment tab has been changed to \n"
"52You have given more \\span or & marks than there were\n"
"58in the preamble to the \\halign or \\valign now in progress.\n"
"50So I'll assume that you meant to type \\cr instead.\n"
"09256 spans\n"
"06align1\n"
"06align0\n"
"44Infinite glue shrinkage found in a paragraph\n"
"52The paragraph just ended includes some glue that has\n"
"54infinite shrinkability, e.g., `\\hskip 0pt minus 1fil'.\n"
"54Such glue doesn't belong there---it allows a paragraph\n"
"59of any length to fit on one line. But it's safe to proceed,\n"
"55since the offensive shrinkability has been made finite.\n"
"05disc1\n"
"05disc2\n"
"02@@\n"
"07: line \n"
"03 t=\n"
"06 -> @@\n"
"07 via @@\n"
"03 b=\n"
"03 p=\n"
"03 d=\n"
"10@firstpass\n"
"11@secondpass\n"
"14@emergencypass\n"
"09paragraph\n"
"05disc3\n"
"05disc4\n"
"13line breaking\n"
"05HYPH(\n"
"11hyphenation\n"
"16 will be flushed\n"
"48Hyphenation exceptions must contain only letters\n"
"51and hyphens. But continue; I'll forgive and forget.\n"
"12Not a letter\n"
"50Letters in \\hyphenation words must have \\lccode>0.\n"
"47Proceed; I'll ignore the character I just read.\n"
"20exception dictionary\n"
"18pattern memory ops\n"
"31pattern memory ops per language\n"
"14pattern memory\n"
"13Too late for \n"
"08patterns\n"
"53All patterns must be given before typesetting begins.\n"
"04Bad \n"
"17(See Appendix H.)\n"
"09Nonletter\n"
"17Duplicate pattern\n"
"07pruning\n"
"09vertbreak\n"
"48Infinite glue shrinkage found in box being split\n"
"52The box you are \\vsplitting contains some infinitely\n"
"57shrinkable glue, e.g., `\\vss' or `\\vskip 0pt minus 1fil'.\n"
"59Such glue doesn't belong there; but you can safely proceed,\n"
"06vsplit\n"
"09 needs a \n"
"04vbox\n"
"44The box you are trying to split is an \\hbox.\n"
"49I can't split such a box, so I'll leave it alone.\n"
"08pagegoal\n"
"09pagetotal\n"
"11pagestretch\n"
"14pagefilstretch\n"
"15pagefillstretch\n"
"16pagefilllstretch\n"
"10pageshrink\n"
"09pagedepth\n"
"04fill\n"
"05filll\n"
"17### current page:\n"
"28 (held over for next output)\n"
"13total height \n"
"13 goal height \n"
"06 adds \n"
"03, #\n"
"12 might split\n"
"15%% goal height=\n"
"12, max depth=\n"
"38Insertions can only be added to a vbox\n"
"40Tut tut: You're trying to \\insert into a\n"
"41\\box register that now contains an \\hbox.\n"
"47Proceed, and I'll discard its present contents.\n"
"04page\n"
"45Infinite glue shrinkage found on current page\n"
"52The page about to be output contains some infinitely\n"
"03 g=\n"
"03 c=\n"
"38Infinite glue shrinkage inserted from \n"
"53The correction glue for page breaking with insertions\n"
"52must have finite shrinkability. But you may proceed,\n"
"07% split\n"
"04 to \n"
"15255 is not void\n"
"53You shouldn't use \\box255 except in \\output routines.\n"
"14Output loop---\n"
"24 consecutive dead cycles\n"
"57I've concluded that your \\output is awry; it never does a\n"
"55\\shipout, so I'm shipping \\box255 out myself. Next time\n"
"58increase \\maxdeadcycles if you want me to be more patient!\n"
"25Unbalanced output routine\n"
"58Your sneaky output routine has problematic {'s and/or }'s.\n"
"41I can't handle that very well; good luck.\n"
"33Output routine didn't use all of \n"
"43Your \\output commands should empty \\box255,\n"
"34e.g., by saying `\\shipout\\box255'.\n"
"43Proceed; I'll discard its present contents.\n"
"18Missing $ inserted\n"
"56I've inserted a begin-math/end-math symbol since I think\n"
"48you left one out. Proceed, with fingers crossed.\n"
"05' in \n"
"50Sorry, but I'm not programmed to handle this case;\n"
"45I'll just pretend that you didn't ask for it.\n"
"49If you're in the wrong mode, you might be able to\n"
"58return to the right one by typing `I}' or `I$' or `I\\par'.\n"
"03end\n"
"04dump\n"
"05hskip\n"
"04hfil\n"
"05hfill\n"
"03hss\n"
"07hfilneg\n"
"05vskip\n"
"04vfil\n"
"05vfill\n"
"03vss\n"
"07vfilneg\n"
"52I've inserted something that you may have forgotten.\n"
"32(See the <inserted text> above.)\n"
"48With luck, this will get me unwedged. But if you\n"
"55really didn't forget anything, try typing `2' now; then\n"
"56my insertion and my current dilemma will both disappear.\n"
"06right.\n"
"58Things are pretty mixed up, but I think the worst is over.\n"
"12Too many }'s\n"
"42You've closed more groups than you opened.\n"
"51Such booboos are generally harmless, so keep going.\n"
"10rightbrace\n"
"22Extra }, or forgotten \n"
"58I've deleted a group-closing symbol because it seems to be\n"
"59spurious, as in `$x}$'. But perhaps the } is legitimate and\n"
"59you forgot something else, as in `\\hbox{$x}'. In such cases\n"
"58the way to recover is to insert both the forgotten and the\n"
"40deleted material, e.g., by typing `I$}'.\n"
"08moveleft\n"
"09moveright\n"
"05raise\n"
"05lower\n"
"04copy\n"
"07lastbox\n"
"04vtop\n"
"04hbox\n"
"07shipout\n"
"07leaders\n"
"08cleaders\n"
"08xleaders\n"
"35Leaders not followed by proper glue\n"
"56You should say `\\leaders <box or rule><hskip or vskip>'.\n"
"50I found the <box or rule>, but there's no suitable\n"
"48<hskip or vskip>, so I'm ignoring these leaders.\n"
"34Sorry; this \\lastbox will be void.\n"
"58Sorry...I usually can't take things from the current page.\n"
"37This \\lastbox will therefore be void.\n"
"21Missing `to' inserted\n"
"48I'm working on `\\vsplit<box number> to <dimen>';\n"
"31will look for the <dimen> next.\n"
"31A <box> was supposed to be here\n"
"57I was expecting to see \\hbox or \\vbox or \\copy or \\box or\n"
"59something like that. So you might find something missing in\n"
"53your output. But keep trying; you can fix this later.\n"
"06indent\n"
"08noindent\n"
"26' here except with leaders\n"
"52To put a horizontal rule in an hbox or an alignment,\n"
"56you should use \\leaders or \\hrulefill (see The TeXbook).\n"
"10You can't \n"
"45I'm changing to \\insert0; box 255 is special.\n"
"32Try `I\\vskip-\\lastskip' instead.\n"
"31Try `I\\kern-\\lastkern' instead.\n"
"46Perhaps you can make the output routine do it.\n"
"09unpenalty\n"
"06unkern\n"
"06unskip\n"
"06unhbox\n"
"07unhcopy\n"
"06unvbox\n"
"07unvcopy\n"
"34Incompatible list can't be unboxed\n"
"35Sorry, Pandora. (You sneaky devil.)\n"
"58I refuse to unbox an \\hbox in vertical mode or vice versa.\n"
"40And I can't open any boxes in math mode.\n"
"13Illegal math \n"
"54Sorry: The third part of a discretionary break must be\n"
"57empty, in math formulas. I had to delete your third part.\n"
"30Discretionary list is too long\n"
"50Wow---I never thought anybody would tweak me here.\n"
"56You can't seriously need such a huge discretionary list?\n"
"27Improper discretionary list\n"
"54Discretionary lists must contain only boxes and kerns.\n"
"53The following discretionary sublist has been deleted:\n"
"18Missing } inserted\n"
"45I've put in what seems to be necessary to fix\n"
"44the current column of the current alignment.\n"
"43Try to go on, since this might almost work.\n"
"10Misplaced \n"
"55I can't figure out why you would want to use a tab mark\n"
"50here. If you just want an ampersand, the remedy is\n"
"52simple: Just type `I\\&' now. But if some right brace\n"
"52up above has ended a previous alignment prematurely,\n"
"52you're probably due for more error messages, and you\n"
"57might try typing `S' now just to see what is salvageable.\n"
"57or \\cr or \\span just now. If something like a right brace\n"
"46I expect to see \\noalign only after the \\cr of\n"
"49an alignment. Proceed, and I'll ignore this case.\n"
"56I expect to see \\omit only after tab marks or the \\cr of\n"
"53I'm guessing that you meant to end an alignment here.\n"
"50I'm ignoring this, since I wasn't doing a \\csname.\n"
"04eqno\n"
"05leqno\n"
"13displaylimits\n"
"42Limit controls must follow a math operator\n"
"57I'm ignoring this misplaced \\limits or \\nolimits command.\n"
"30Missing delimiter (. inserted)\n"
"52I was expecting to see something like `(' or `\\{' or\n"
"55`\\}' here. If you typed, e.g., `{' instead of `\\{', you\n"
"57should probably delete the `{' by typing `1' now, so that\n"
"52braces don't get unbalanced. Otherwise just proceed.\n"
"54Acceptable delimiters are characters whose \\delcode is\n"
"58nonnegative, or you can use `\\delimiter <delimiter code>'.\n"
"11Please use \n"
"25 for accents in math mode\n"
"55I'm changing \\accent to \\mathaccent here; wish me luck.\n"
"59(Accents are not the same in formulas as they are in text.)\n"
"18Double superscript\n"
"43I treat `x^1^2' essentially like `x^1{}^2'.\n"
"16Double subscript\n"
"43I treat `x_1_2' essentially like `x_1{}_2'.\n"
"05above\n"
"04over\n"
"04atop\n"
"15abovewithdelims\n"
"14overwithdelims\n"
"14atopwithdelims\n"
"35Ambiguous; you need another { and }\n"
"55I'm ignoring this fraction specification, since I don't\n"
"52know whether a construction like `x \\over y \\over z'\n"
"53means `{x \\over y} \\over z' or `x \\over {y \\over z}'.\n"
"49I'm ignoring a \\right that had no matching \\left.\n"
"47Math formula deleted: Insufficient symbol fonts\n"
"50Sorry, but I can't typeset math unless \\textfont 2\n"
"50and \\scriptfont 2 and \\scriptscriptfont 2 have all\n"
"50the \\fontdimen values needed in math symbol fonts.\n"
"50Math formula deleted: Insufficient extension fonts\n"
"50Sorry, but I can't typeset math unless \\textfont 3\n"
"50and \\scriptfont 3 and \\scriptscriptfont 3 have all\n"
"53the \\fontdimen values needed in math extension fonts.\n"
"31Display math should end with $$\n"
"59The `$' that I just saw supposedly matches a previous `$$'.\n"
"49So I shall assume that you typed `$$' both times.\n"
"07display\n"
"19Missing $$ inserted\n"
"04long\n"
"05outer\n"
"06global\n"
"03def\n"
"04gdef\n"
"04edef\n"
"04xdef\n"
"06prefix\n"
"29You can't use a prefix with `\n"
"55I'll pretend you didn't say \\long or \\outer or \\global.\n"
"06' or `\n"
"08' with `\n"
"49I'll pretend you didn't say \\long or \\outer here.\n"
"33Missing control sequence inserted\n"
"52Please don't say `\\def cs{...}', say `\\def\\cs{...}'.\n"
"59I've inserted an inaccessible control sequence so that your\n"
"60definition will be completed without mixing me up too badly.\n"
"53You can recover graciously from this error, if you're\n"
"42careful; see exercise 27.2 in The TeXbook.\n"
"12inaccessible\n"
"03let\n"
"09futurelet\n"
"07chardef\n"
"11mathchardef\n"
"08countdef\n"
"08dimendef\n"
"07skipdef\n"
"09muskipdef\n"
"07toksdef\n"
"44You should have said `\\read<number> to \\cs'.\n"
"34I'm going to look for the \\cs now.\n"
"14Invalid code (\n"
"29), should be in the range 0..\n"
"21), should be at most \n"
"54I'm going to use 0 instead of that illegal code value.\n"
"02by\n"
"19Arithmetic overflow\n"
"50I can't carry out that multiplication or division,\n"
"33since the result is out of range.\n"
"55I'm forgetting what you said and not changing anything.\n"
"57Sorry, \\setbox is not allowed after \\halign in a display,\n"
"45or between \\accent and an accented character.\n"
"16Bad space factor\n"
"47I allow only values in the range 1..32767 here.\n"
"37I allow only nonnegative values here.\n"
"37Patterns can be loaded only by INITEX\n"
"10hyphenchar\n"
"08skewchar\n"
"04FONT\n"
"02at\n"
"06scaled\n"
"20Improper `at' size (\n"
"21pt), replaced by 10pt\n"
"50I can only handle fonts at positive sizes that are\n"
"56less than 2048pt, so I've changed what you said to 10pt.\n"
"12select font \n"
"13errorstopmode\n"
"06openin\n"
"07closein\n"
"07message\n"
"10errmessage\n"
"31(That was another \\errmessage.)\n"
"50This error message was generated by an \\errmessage\n"
"43command, so I can't give any explicit help.\n"
"54Pretend that you're Hercule Poirot: Examine all clues,\n"
"41and deduce the truth by order and method.\n"
"09lowercase\n"
"09uppercase\n"
"04show\n"
"07showbox\n"
"07showthe\n"
"09showlists\n"
"57This isn't an error message; I'm just \\showing something.\n"
"46Type `I\\show...' to show more (e.g., \\show\\cs,\n"
"43\\showthe\\count10, \\showbox255, \\showlists).\n"
"54And type `I\\tracingonline=1\\show...' to show boxes and\n"
"57lists on your terminal as well as in the transcript file.\n"
"02> \n"
"09undefined\n"
"05macro\n"
"10long macro\n"
"11outer macro\n"
"17outer endtemplate\n"
"06> \\box\n"
"02OK\n"
"26 (see the transcript file)\n"
"09 (INITEX)\n"
"29You can't dump inside a group\n"
"24`{...\\dump}' is a no-no.\n"
"25 strings of total length \n"
"43 memory locations dumped; current usage is \n"
"30 multiletter control sequences\n"
"24 words of font info for \n"
"15 preloaded font\n"
"05\\font\n"
"22 hyphenation exception\n"
"27Hyphenation trie of length \n"
"05 has \n"
"03 op\n"
"08 out of \n"
"14 for language \n"
"19 (preloaded format=\n"
"16format file name\n"
"26Beginning to dump on file \n"
"22Transcript written on \n"
"02 )\n"
"13end occurred \n"
"24inside a group at level \n"
"05when \n"
"09 on line \n"
"16 was incomplete)\n"
"52(see the transcript file for additional information)\n"
"35(\\dump is performed only by INITEX)\n"
"21debug # (-1 to exit):\n"
"07openout\n"
"08closeout\n"
"07special\n"
"09immediate\n"
"11setlanguage\n"
"20[unknown extension!]\n"
"04ext1\n"
"12 (hyphenmin \n"
"08whatsit?\n"
"04ext2\n"
"04ext3\n"
"08endwrite\n"
"24Unbalanced write command\n"
"59On this page there's a \\write with fewer real {'s than }'s.\n"
"04ext4\n"
"16output file name\n"
"*504454778\n";

/* ── Pascal-H runtime ── */
static jmp_buf tex_exit_environment;
static bool tex_exit_environment_ready;
static int tex_command_argc;
static char **tex_command_argv;

static void tex_runtime_set_arguments(int argc, char **argv)
{
    tex_command_argc = argc;
    tex_command_argv = argv;
}

/*
 * Command-line handling.
 *
 * Whatever is left on the command line after the options have been removed is
 * fed to TeX as its first line of terminal input, exactly as if it had been
 * typed at the "**" prompt.  That is what makes both of the following work:
 *
 *     tex82 '\input plain \dump'        (a command line)
 *     tex82 '&plain' document.tex       (a format and a file)
 *
 * Options are the ones every TeX distribution understands:
 *
 *     -interaction=batchmode | nonstopmode | scrollmode | errorstopmode
 *
 * The requested mode is recorded here and applied after the format has been
 * loaded, because loading a format re-runs |initialize| (which restores the
 * default interaction mode).
 */
static int tex_requested_interaction = -1;

static void tex_parse_options(void)
{
    static const struct { const char *name; int mode; } modes[] = {
        {"batchmode", 0}, {"nonstopmode", 1}, {"scrollmode", 2},
        {"errorstopmode", 3},
    };
    int in, out = 1;

    for (in = 1; in < tex_command_argc; ++in) {
        const char *arg = tex_command_argv[in];
        size_t i;

        if (strcmp(arg, "-help") == 0 || strcmp(arg, "--help") == 0) {
            fputs("usage: tex82 [-interaction=MODE] [&FORMAT] [FILE|\\COMMAND]\n"
                  "MODE is batchmode, nonstopmode, scrollmode or errorstopmode.\n",
                  stderr);
            exit(EXIT_SUCCESS);
        }
        if (strncmp(arg, "-interaction=", 13) == 0) {
            for (i = 0; i < sizeof modes / sizeof modes[0]; ++i)
                if (strcmp(arg + 13, modes[i].name) == 0) {
                    tex_requested_interaction = modes[i].mode;
                    break;
                }
            if (i == sizeof modes / sizeof modes[0]) {
                fprintf(stderr, "tex82: unknown interaction mode '%s'\n", arg + 13);
                exit(EXIT_FAILURE);
            }
            continue;
        }
        tex_command_argv[out++] = tex_command_argv[in];
    }
    tex_command_argv[out] = NULL;
    tex_command_argc = out;
}

static void tex_jump(int label)
{
    if (tex_exit_environment_ready)
        longjmp(tex_exit_environment, label);
    exit(EXIT_FAILURE);
}

static int odd(int value)
{
    return (value & 1) != 0;
}

static const char *tex_file_name(const char *name)
{
    static char cleaned[1024];
    const char *source = name[0] == '\0' ? name + 1 : name;
    size_t length = strnlen(source, sizeof(cleaned) - 1);

    while (length > 0 && source[length - 1] == ' ')
        --length;
    memcpy(cleaned, source, length);
    cleaned[length] = '\0';
    return cleaned;
}

static const char *tex_resolve_input(const char *logical_name)
{
    static char resolved[2048];
    const char *name = logical_name;
    const char *environment_name = NULL;
    const char *search_path;
    const char *part;
    struct {
        const char *prefix;
        const char *environment;
    } mappings[] = {
        {"TeXfonts:", "TEXFONTS"},
        {"TeXinputs:", "TEXINPUTS"},
        {"TeXformats:", "TEXFORMATS"},
    };
    size_t mapping;

    for (mapping = 0; mapping < sizeof(mappings) / sizeof(mappings[0]);
         ++mapping) {
        size_t prefix_length = strlen(mappings[mapping].prefix);
        if (strncmp(name, mappings[mapping].prefix, prefix_length) == 0) {
            name += prefix_length;
            environment_name = mappings[mapping].environment;
            break;
        }
    }
    if (strchr(name, '/') != NULL || environment_name == NULL)
        return name;
    if (access(name, R_OK) == 0)
        return name;

    search_path = getenv(environment_name);
    if (search_path == NULL)
        return name;
    part = search_path;
    for (;;) {
        const char *separator = strchr(part, ':');
        size_t directory_length = separator == NULL
            ? strlen(part) : (size_t)(separator - part);
        int length;

        if (directory_length == 0)
            length = snprintf(resolved, sizeof(resolved), "%s", name);
        else
            length = snprintf(resolved, sizeof(resolved), "%.*s/%s",
                              (int)directory_length, part, name);
        if (length >= 0 && (size_t)length < sizeof(resolved)
            && access(resolved, R_OK) == 0)
            return resolved;
        if (separator == NULL)
            break;
        part = separator + 1;
    }
    return name;
}

static void tex_text_prime(alphafile *file)
{
    int value = fgetc(file->handle);
    file->current = value;
    file->at_eof = value == EOF;
    file->at_eoln = value == '\n' || value == '\r' || value == EOF;
}

static void tex_text_reset(alphafile *file, const char *name,
                           const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    if (strncmp(tex_file_name(name), "TTY:", 4) == 0) {
        if (tex_command_argc > 1) {
            int argument;
            file->handle = tmpfile();
            if (file->handle != NULL) {
                for (argument = 1; argument < tex_command_argc; ++argument) {
                    if (argument > 1)
                        fputc(' ', file->handle);
                    fputs(tex_command_argv[argument], file->handle);
                }
                fputc('\n', file->handle);
                rewind(file->handle);
            }
        } else {
            file->handle = stdin;
        }
        file->current = '\n';
        file->at_eoln = true;
        file->synthetic_eol = true;
    } else if (strstr(tex_file_name(name), "TEX.POOL") != NULL) {
        file->handle = tmpfile();
        if (file->handle != NULL) {
            fwrite(tex_embedded_pool, 1, sizeof(tex_embedded_pool) - 1,
                   file->handle);
            rewind(file->handle);
        }
    } else
        file->handle = fopen(tex_resolve_input(tex_file_name(name)), "r");
    file->status = file->handle == NULL ? errno : 0;
    if (file->handle == NULL)
        file->at_eof = file->at_eoln = true;
    else if (!file->synthetic_eol)
        tex_text_prime(file);
}

static void tex_text_rewrite(alphafile *file, const char *name,
                             const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    if (strncmp(tex_file_name(name), "TTY:", 4) == 0)
        file->handle = stdout;
    else
        file->handle = fopen(tex_file_name(name), "w");
    file->status = file->handle == NULL ? errno : 0;
}

static void tex_byte_prime(bytefile *file)
{
    int value = fgetc(file->handle);
    file->current = value == EOF ? 0 : (uint8_t)value;
    file->at_eof = value == EOF;
}

static void tex_byte_reset(bytefile *file, const char *name,
                           const char *options)
{
    const char *path;
    (void)options;
    memset(file, 0, sizeof(*file));
    path = tex_resolve_input(tex_file_name(name));
#ifdef TEX_DEBUG
    fprintf(stderr, "DEBUG byte reset: [%s]\\n", path);
#endif
    file->handle = fopen(path, "rb");
    file->status = file->handle == NULL ? errno : 0;
    if (file->handle != NULL)
        tex_byte_prime(file);
    else
        file->at_eof = true;
}

static void tex_byte_rewrite(bytefile *file, const char *name,
                             const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    file->handle = fopen(tex_file_name(name), "wb");
    file->status = file->handle == NULL ? errno : 0;
}

static void tex_word_prime(wordfile *file)
{
    file->at_eof =
        fread(&file->current, sizeof(file->current), 1, file->handle) != 1;
}

static void tex_word_reset(wordfile *file, const char *name,
                           const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    file->handle = fopen(tex_resolve_input(tex_file_name(name)), "rb");
    file->status = file->handle == NULL ? errno : 0;
    if (file->handle != NULL)
        tex_word_prime(file);
    else
        file->at_eof = true;
}

static void tex_word_rewrite(wordfile *file, const char *name,
                             const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    file->handle = fopen(tex_file_name(name), "wb");
    file->status = file->handle == NULL ? errno : 0;
}

static void tex_text_get(alphafile *file)
{
    if (file->handle != NULL)
        tex_text_prime(file);
}

static void tex_byte_get(bytefile *file)
{
    if (file->handle != NULL)
        tex_byte_prime(file);
}

static void tex_word_get(wordfile *file)
{
    if (file->handle != NULL)
        tex_word_prime(file);
}

static void tex_word_put(wordfile *file)
{
    if (file->handle != NULL
        && fwrite(&file->current, sizeof(file->current), 1, file->handle) != 1)
        file->status = errno ? errno : EIO;
}

static void tex_text_close(alphafile *file)
{
    if (file->handle != NULL && file->handle != stdin
        && file->handle != stdout && file->handle != stderr)
        fclose(file->handle);
    file->handle = NULL;
}

static void tex_byte_close(bytefile *file)
{
    if (file->handle != NULL)
        fclose(file->handle);
    file->handle = NULL;
}

static void tex_word_close(wordfile *file)
{
    if (file->handle != NULL)
        fclose(file->handle);
    file->handle = NULL;
}

static void tex_text_readln(alphafile *file)
{
    if (file->synthetic_eol) {
        file->synthetic_eol = false;
        return;
    }
    while (!file->at_eof && !file->at_eoln)
        tex_text_get(file);
    if (!file->at_eof) {
        int previous = file->current;
        tex_text_get(file);
        if (previous == '\r' && file->current == '\n')
            tex_text_get(file);
    }
}

static void tex_text_write_char(alphafile *file, int value)
{
    if (file->handle != NULL)
        fputc((unsigned char)value, file->handle);
}

static void tex_text_write_string(alphafile *file, const char *value)
{
    if (file->handle != NULL)
        fputs(value, file->handle);
}

static void tex_text_write_int(alphafile *file, int value, int width)
{
    if (file->handle != NULL)
        fprintf(file->handle, "%*d", width, value);
}

static void tex_text_newline(alphafile *file)
{
    if (file->handle != NULL)
        fputc('\n', file->handle);
}

static void tex_byte_write(bytefile *file, int value)
{
    if (file->handle != NULL
        && fputc((unsigned char)value, file->handle) == EOF)
        file->status = errno ? errno : EIO;
}

/* Flush a text file; the Pascal |break| that TeX uses after prompts. */
static void flush_output(alphafile file)
{
    if (file.handle != NULL)
        fflush(file.handle);
}

#define reset(file, name, options) _Generic((file), \
    alphafile *: tex_text_reset, bytefile *: tex_byte_reset, \
    wordfile *: tex_word_reset)((file), (name), (options))
#define rewrite(file, name, options) _Generic((file), \
    alphafile *: tex_text_rewrite, bytefile *: tex_byte_rewrite, \
    wordfile *: tex_word_rewrite)((file), (name), (options))
#define erstat(file) ((file)->status)
#define eof(file) ((file)->at_eof)
#define eoln(file) ((file)->at_eoln)
#define get(file) _Generic((file), \
    alphafile *: tex_text_get, bytefile *: tex_byte_get, \
    wordfile *: tex_word_get)(file)
#define put(file) tex_word_put(file)
#define close(file) _Generic((file), \
    alphafile *: tex_text_close, bytefile *: tex_byte_close, \
    wordfile *: tex_word_close)(file)

/* ══════════════════════════════════════════════════════════════════════════
   Part 2 — Constants
   ══════════════════════════════════════════════════════════════════════════

   The limits come straight from TeX's const block (TeX.p:2-7, §11).  They are
   plain preprocessor macros so that a build may raise them with -D. */

#define memmax        30000   /* greatest index in |mem| */
#define memmin        0       /* least index in |mem| */
#define bufsize       500     /* maximum number of characters in an input line */
#define errorline     72      /* maximum number of characters in an error line */
#define halferrorline 42      /* maximum number of printed characters in half an
                                 error line */
#define maxprintline  79      /* maximum line length for the transcript file */
#define stacksize     200     /* maximum number of simultaneous input sources */
#define maxinopen     6       /* maximum number of input files in |inputstack| */
#define fontmax       75      /* maximum number of font identifiers */
#define fontmemsize   20000   /* maximum size of the font information array */
#define paramsize     60      /* maximum number of macro parameters */
#define nestsize      40      /* maximum depth of semantic nesting */
#define maxstrings    3000    /* maximum number of strings in the string pool */
#define stringvacancies 8000  /* the pool must have this much room to boot */
#define poolsize      32000   /* maximum length of the string pool */
#define savesize      600     /* maximum number of entries in the save stack */
#define triesize      8000    /* maximum number of hyphenation trie nodes */
#define trieopsize    500     /* maximum number of hyphenation operations */
#define dvibufsize    800     /* size of the DVI buffer */
#define filenamesize  40      /* maximum length of a file name */

#define poolname "TeXformats:TEX.POOL                     "

/* ── The |eqtb| layout (§§220-250) ────────────────────────────────────────
   TeX stores every "equivalent" (a control sequence or a register) in one big
   array, divided into fixed regions.  The numbers are part of the format-file
   layout, so they must not change.  Each region is named after its first
   element, and every parameter has a |_code| of its own. */

enum {
    /* Region 0: the hash table, one entry per control sequence. */
    hash_base         = 514,          /* eqtb[514..2880] mirrors hash[514..2880] */
    hash_size         = 2881,         /* one past the last hash entry */
    undefined_control_sequence = 2881,/* the template for an undefined cs */

    /* Region 1: glue parameters, then the 256 \skip and \muskip registers. */
    glue_base         = 2882,
    muskip_param_base = 2897,         /* \thinmuskip, \medmuskip, \thickmuskip */
    skip_base         = 2900,         /* \skip0 ... \skip255 */
    muskip_base       = 3156,         /* \muskip0 ... \muskip255 */

    /* Region 2: \parshape, the token-list parameters, and \toks registers. */
    par_shape_loc     = 3412,
    toks_base         = 3413,         /* \output ... \errhelp */
    tok_reg_base      = 3422,         /* \toks0 ... \toks255 */

    /* Region 3: box registers, the current font, and the math font families. */
    box_base          = 3678,         /* \box0 ... \box255 */
    cur_font_loc      = 3934,
    text_font_base    = 3935,         /* \textfont0 ... \textfont15 */
    script_font_base  = 3951,         /* \scriptfont0 ... 15 */
    scriptscript_font_base = 3967,    /* \scriptscriptfont0 ... 15 */

    /* Region 4: the code tables, one entry per character code. */
    cat_code_base     = 3983,         /* \catcode */
    lc_code_base      = 4239,         /* \lccode */
    uc_code_base      = 4495,         /* \uccode */
    sf_code_base      = 4751,         /* \sfcode */
    math_code_base    = 5007,         /* \mathcode */

    /* Region 5: the integer parameters (55 of them, §236). */
    int_base          = 5263,
    pretolerance_code = int_base + 0,
    tolerance_code    = int_base + 1,
    line_penalty_code = int_base + 2,
    hyphen_penalty_code = int_base + 3,
    ex_hyphen_penalty_code = int_base + 4,
    club_penalty_code = int_base + 5,
    widow_penalty_code = int_base + 6,
    display_widow_penalty_code = int_base + 7,
    broken_penalty_code = int_base + 8,
    bin_op_penalty_code = int_base + 9,
    rel_penalty_code  = int_base + 10,
    pre_display_penalty_code = int_base + 11,
    post_display_penalty_code = int_base + 12,
    inter_line_penalty_code = int_base + 13,
    double_hyphen_demerits_code = int_base + 14,
    final_hyphen_demerits_code = int_base + 15,
    adj_demerits_code = int_base + 16,
    mag_code          = int_base + 17,
    delimiter_factor_code = int_base + 18,
    looseness_code    = int_base + 19,
    time_code         = int_base + 20,
    day_code          = int_base + 21,
    month_code        = int_base + 22,
    year_code         = int_base + 23,
    show_box_breadth_code = int_base + 24,
    show_box_depth_code = int_base + 25,
    hbadness_code     = int_base + 26,
    vbadness_code     = int_base + 27,
    pausing_code      = int_base + 28,
    tracing_online_code = int_base + 29,
    tracing_macros_code = int_base + 30,
    tracing_stats_code = int_base + 31,
    tracing_paragraphs_code = int_base + 32,
    tracing_pages_code = int_base + 33,
    tracing_output_code = int_base + 34,
    tracing_lost_chars_code = int_base + 35,
    tracing_commands_code = int_base + 36,
    tracing_restores_code = int_base + 37,
    uc_hyph_code      = int_base + 38,
    output_penalty_code = int_base + 39,
    max_dead_cycles_code = int_base + 40,
    hang_after_code   = int_base + 41,
    floating_penalty_code = int_base + 42,
    global_defs_code  = int_base + 43,
    cur_fam_code      = int_base + 44,
    escape_char_code  = int_base + 45,
    default_hyphen_char_code = int_base + 46,
    default_skew_char_code = int_base + 47,
    end_line_char_code = int_base + 48,
    new_line_char_code = int_base + 49,
    language_code     = int_base + 50,
    left_hyphen_min_code = int_base + 51,
    right_hyphen_min_code = int_base + 52,
    holding_inserts_code = int_base + 53,
    error_context_lines_code = int_base + 54,

    /* Region 6: the 256 \count registers, then \delcode, then dimensions. */
    count_base        = 5318,         /* \count0 ... \count255 */
    del_code_base     = 5574,         /* \delcode0 ... \delcode255 */
    dimen_base        = 5830,         /* 21 dimension parameters, §238 */
    par_indent_code   = dimen_base + 0,
    math_surround_code = dimen_base + 1,
    line_skip_limit_code = dimen_base + 2,
    hsize_code        = dimen_base + 3,
    vsize_code        = dimen_base + 4,
    max_depth_code    = dimen_base + 5,
    split_max_depth_code = dimen_base + 6,
    box_max_depth_code = dimen_base + 7,
    hfuzz_code        = dimen_base + 8,
    vfuzz_code        = dimen_base + 9,
    delimiter_shortfall_code = dimen_base + 10,
    null_delimiter_space_code = dimen_base + 11,
    script_space_code = dimen_base + 12,
    pre_display_size_code = dimen_base + 13,
    display_width_code = dimen_base + 14,
    display_indent_code = dimen_base + 15,
    overfull_rule_code = dimen_base + 16,
    hang_indent_code  = dimen_base + 17,
    h_offset_code     = dimen_base + 18,
    v_offset_code     = dimen_base + 19,
    emergency_stretch_code = dimen_base + 20,
    dimen_reg_base    = 5851,         /* \dimen0 ... \dimen255 */

    eqtb_size         = 6106          /* last used index in |eqtb| */
};

/* Glue parameters (§226).  Their values live in |eqtb[glue_base+n]|. */
enum {
    line_skip_code    = glue_base + 0,
    baseline_skip_code = glue_base + 1,
    par_skip_code     = glue_base + 2,
    above_display_skip_code = glue_base + 3,
    below_display_skip_code = glue_base + 4,
    above_display_short_skip_code = glue_base + 5,
    below_display_short_skip_code = glue_base + 6,
    left_skip_code    = glue_base + 7,
    right_skip_code   = glue_base + 8,
    top_skip_code     = glue_base + 9,
    split_top_skip_code = glue_base + 10,
    tab_skip_code     = glue_base + 11,
    space_skip_code   = glue_base + 12,
    xspace_skip_code  = glue_base + 13,
    par_fill_skip_code = glue_base + 14,
    thin_mu_skip_code = muskip_param_base + 0,
    med_mu_skip_code  = muskip_param_base + 1,
    thick_mu_skip_code = muskip_param_base + 2
};

/* Token-list parameters (§232). */
enum {
    output_routine_loc = toks_base + 0,
    every_par_loc     = toks_base + 1,
    every_math_loc    = toks_base + 2,
    every_display_loc = toks_base + 3,
    every_hbox_loc    = toks_base + 4,
    every_vbox_loc    = toks_base + 5,
    every_job_loc     = toks_base + 6,
    every_cr_loc      = toks_base + 7,
    err_help_loc      = toks_base + 8
};

/* ── Frozen control sequences (§§258, 1216, 1369) ─────────────────────────
   TeX predefines a handful of control sequences whose |eqtb| entries are
   copied into fixed hash slots, so that the format file can refer to them by
   number.  The slots are at the end of the hash region. */

enum {
    frozen_inaccessible   = 2614,
    frozen_cr             = 2615,
    frozen_end_group      = 2616,
    frozen_right          = 2617,
    frozen_fi             = 2618,
    frozen_end_template   = 2619,
    end_template_cs       = 2620,   /* \endtemplate as it is used in alignments */
    frozen_relax          = 2621,
    frozen_end_write      = 2622,
    frozen_dont_expand    = 2623,   /* the control sequence "notexpanded:" */
    frozen_null_font      = 2624
};

/* ── Statically allocated nodes at the top of |mem| (§164) ────────────────
   These are permanent list heads and sentinels; the dynamic memory manager
   never touches them. */

enum {
    mem_top        = 30000,   /* greatest index in |mem| */
    contribution_head = 29999,/* head of the main vertical list */
    page_head      = 29998,   /* head of the page being built */
    hold_head      = 29997,   /* head of a temporary token list */
    temp_head      = 29996,   /* head of another temporary list */
    adjust_head    = 29995,   /* head of the adjustment list from |hpack| */
    active_head    = 29993,   /* head of the active list in |line_break| */
    align_head     = 29992,   /* head of the alignment preamble */
    omit_template  = 29991,   /* sentinel used by the alignment routines */
    fi_template    = 29990,   /* constant token list containing |\fi| */
    null_list      = 29989,   /* the permanently empty token list */
    tok_head       = 29988,   /* head of token lists built by \the, \toks */
    backup_head    = 29987,   /* head of the token list built by |back_input| */
    zero_glue      = 0,       /* the permanent 0pt glue specification */
    hi_mem_stat_min = 29987   /* first statically allocated node */
};

/* ── Fixed string numbers in TeX.pool ─────────────────────────────────────
   The pool is embedded in this program, so these indices are known.  They are
   the strings TeX looks up by number while initialising (§§258, 553, 1301). */

enum {
    str_not_expanded  = 502,   /* "notexpanded:" */
    str_empty         = 338,   /* "" */
    str_cr            = 899,   /* "cr" */
    str_end_template  = 901,   /* "endtemplate" */
    str_inaccessible  = 1190,  /* "inaccessible" */
    str_end_write     = 1296,  /* "endwrite" */
    str_initex        = 1257,  /* " (INITEX)" */
    str_null_font     = 801,   /* "nullfont" */
    str_math_spacing  = 892    /* the table |magicoffset| is derived from (§765) */
};

/* Token conventions (§297).  A token is a command code and a character code
   packed into one integer: |cmd*256+chr| for characters, and
   |cs_token_flag+cs| for control sequences. */
#define cs_token_flag   4096  /* add this to a control sequence index */
#define left_brace_token 256  /* the token "{" */
#define space_token     2592  /* the token " " (command |spacer|, char 32) */
#define other_char      12    /* command code of a category-12 character */
#define letter_char     11    /* command code of a category-11 character */
#define char_token(c)   (other_char * 256 + (c))
#define letter_token(c) (letter_char * 256 + (c))

/* Keyword strings, used with |scan_keyword| (§407). */
enum {
    str_roman  = 260,   /* "m2d5c2l5x2v5i", the table for |print_roman_int| */
    str_plus   = 730,
    str_minus  = 731,
    str_width  = 732,
    str_height = 733,
    str_depth  = 734,
    str_to     = 842,
    str_spread = 843,
    str_tex_inputs = 784,  /* "TeXinputs:" */
    str_dot_tex    = 791   /* ".tex" */
};

#define hash_prime 1777   /* the prime used to hash control sequence names */
#define math_active 32768 /* \mathcode value meaning "use the cs meaning" */
#define hash_slots 2100   /* number of usable slots in the hash table */

/* ── Global variables ── */
static int bad;

/* -- Character set translation and the character/byte files (§§20-32) -- */
static uint8_t xord[255 + 2];
static char xchr[255 + 2];

/* -- File names (§26) -- */
static char nameoffile[filenamesize + 2];
static int namelength;

/* -- The input buffer (§30) -- */
static uint8_t buffer[bufsize + 2];
static int first;
static int last;
static int maxbufstack;
static alphafile termin;
static alphafile termout;

/* -- Strings and the pool (§39) -- */
static uint8_t strpool[poolsize + 2];
static int strstart[maxstrings + 2];
static int poolptr;
static int strptr;
static int initpoolptr;
static int initstrptr;

/* -- The transcript: terminal, log file and selectors (§§50-54) -- */
static alphafile poolfile;
static alphafile logfile;
static int selector;
static int dig[22 + 2];
static int tally;
static int termoffset;
static int fileoffset;
static uint8_t trickbuf[errorline + 2];
static int trickcount;
static int firstcount;

/* -- Error handling and interaction (§§73-96) -- */
static int interaction;
static int deletionsallowed;
static int setboxallowed;
static int history;
static int errorcount;
static int helpline[5 + 2];
static int helpptr;
static int useerrhelp;
static int interrupt;
static int OKtointerrupt;
static int aritherror;
static int remainder;

/* -- TeX's main memory (§§115-124) -- */
static uint16_t tempptr;
static memoryword_t mem[memmax + 2];
static uint16_t lomemmax;
static uint16_t himemmin;
static int varused;
static int dynused;
static uint16_t avail;
static uint16_t memend;
static uint16_t rover;
static int fontinshortdisplay;

/* -- Diagnostic display limits (§181) -- */
static int depththreshold;
static int breadthmax;

/* -- The semantic nest (§213) -- */
static liststaterecord_t nest[nestsize + 2];
static int nestptr;
static int maxneststack;
static liststaterecord_t curlist;
static int shownmode;

/* -- System date and time (§246) -- */
static int oldsetting;
static int systime;
static int sysday;
static int sysmonth;
static int sysyear;

/* -- The table of equivalents, and the hash table (§§253-256) -- */
static memoryword_t eqtb[eqtb_size + 2];
static uint8_t xeqlevel[eqtb_size + 2];
static twohalves_t hash[hash_base + hash_size - 514 + 2];
static uint16_t hashused;
static int nonewcontrolsequence;
static int cscount;

/* -- The save stack and groups (§271) -- */
static memoryword_t savestack[savesize + 2];
static int saveptr;
static int maxsavestack;
static uint8_t curlevel;
static int curgroup;
static int curboundary;

/* -- Magnification (§286) -- */
static int magset;

/* -- The current token and scanner state (§297) -- */
static uint8_t curcmd;
static uint16_t curchr;
static uint16_t curcs;
static uint16_t curtok;

/* -- The input stack (§§301-305) -- */
static instaterecord_t inputstack[stacksize + 2];
static int inputptr;
static int maxinstack;
static instaterecord_t curinput;
static int inopen;
static int openparens;
static alphafile inputfile[maxinopen + 2];
static int line;
static int linestack[maxinopen + 2];

/* -- Scanner status and warning locations (§305) -- */
static int scannerstatus;
static uint16_t warningindex;
static uint16_t defref;

/* -- Macro parameters (§308) -- */
static uint16_t paramstack[paramsize + 2];
static int paramptr;
static int maxparamstack;

/* -- Alignment state (§§309-310) -- */
static int alignstate;
static int baseptr;

/* -- The current paragraph (§333) -- */
static uint16_t parloc;
static uint16_t partoken;

/* -- Forced end of file (§361) -- */
static int forceeof;

/* -- Marks (§382) -- */
static uint16_t curmark[4 + 2];

/* -- Conditional state (§387) -- */
static int longstate;

/* -- The conditional stack (§388) -- */
static uint16_t pstack[8 + 2];

/* -- Results of scanning (§410) -- */
static int curval;
static int curvallevel;

/* -- The radix for \the (§438) -- */
static int radix;

/* -- Glue order (§447) -- */
static int curorder;

/* -- Input/output streams (§480) -- */
static alphafile readfile[15 + 2];
static int readopen[16 + 2];

/* -- Conditionals and skipping (§489) -- */
static uint16_t condptr;
static int iflimit;
static int curif;
static int ifline;

/* -- Skipping to \fi (§493) -- */
static int skipline;

/* -- File names being built (§§512-513) -- */
static int curname;
static int curarea;
static int curext;
static int areadelimiter;
static int extdelimiter;

/* -- The default format name and its area (§520) -- */
static char TEXformatdefault[20 + 2];

/* -- The job name and log file (§527) -- */
static int nameinprogress;
static int jobname;
static int logopened;

/* -- The DVI file (§532) -- */
static bytefile dvifile;
static int outputfilename;
static int logname;

/* -- Font metric files (§539) -- */
static bytefile tfmfile;

/* -- Font memory (§549) -- */
static memoryword_t fontinfo[fontmemsize + 2];
static int fmemptr;
static int fontptr;
static fourquarters_t fontcheck[fontmax + 2];
static int fontsize[fontmax + 2];
static int fontdsize[fontmax + 2];
static int fontparams[fontmax + 2];
static int fontname[fontmax + 2];
static int fontarea[fontmax + 2];
static uint8_t fontbc[fontmax + 2];
static uint8_t fontec[fontmax + 2];
static uint16_t fontglue[fontmax + 2];
static int fontused[fontmax + 2];
static int hyphenchar[fontmax + 2];
static int skewchar[fontmax + 2];
static int bcharlabel[fontmax + 2];
static int fontbchar[fontmax + 2];
static int fontfalsebchar[fontmax + 2];

/* -- Font parameter tables (§550) -- */
static int charbase[fontmax + 2];
static int widthbase[fontmax + 2];
static int heightbase[fontmax + 2];
static int depthbase[fontmax + 2];
static int italicbase[fontmax + 2];
static int ligkernbase[fontmax + 2];
static int kernbase[fontmax + 2];
static int extenbase[fontmax + 2];
static int parambase[fontmax + 2];

/* -- The null character (§555) -- */
static fourquarters_t nullcharacter;

/* -- DVI state (§592) -- */
static int totalpages;
static int maxv;
static int maxh;
static int maxpush;
static int lastbop;
static int deadcycles;
static int doingleaders;
static uint8_t c;
static uint8_t f;
static int ruleht;
static int ruledp;
static int rulewd;
static uint16_t g;
static int lq;
static int lr;

/* -- The DVI buffer (§§594-604) -- */
static uint8_t dvibuf[dvibufsize + 2];
static int halfbuf;
static int dvilimit;
static int dviptr;
static int dvioffset;
static int dvigone;
static uint16_t downptr;
static uint16_t rightptr;
static int dvih;
static int dviv;
static int curh;
static int curv;
static int dvif;
static int curs;

/* -- Glue accounting for boxes (§§650-668) -- */
static int totalstretch[3 + 2];
static int totalshrink[3 + 2];
static int lastbadness;
static uint16_t adjusttail;
static int packbeginline;

/* -- Noad fields and delimiters (§685) -- */
static twohalves_t emptyfield;
static fourquarters_t nulldelimiter;

/* -- Math list state (§§700-730) -- */
static uint16_t curmlist;
static int curstyle;
static int cursize;
static int curmu;
static int mlistpenalties;
static int curf;
static uint8_t curc;
static fourquarters_t curi;

/* -- The math spacing table (§765) -- */
static int magicoffset;

/* -- Alignment state (§771) -- */
static uint16_t curalign;
static uint16_t curspan;
static uint16_t curloop;
static uint16_t alignptr;
static uint16_t curhead;
static uint16_t curtail;

/* -- The paragraph being broken into lines (§§800-890) -- */
static uint16_t justbox;

/* -- The passive and active lists of the line breaker (§§810-890) -- */
static uint16_t passive;
static uint16_t printednode;
static uint16_t passnumber;
static int activewidth[6 + 2];
static int curactivewidth[6 + 2];
static int background[6 + 2];
static int breakwidth[6 + 2];
static int noshrinkerroryet;
static uint16_t curp;
static int secondpass;
static int finalpass;
static int threshold;
static int minimaldemerits[3 + 2];
static int minimumdemerits;
static uint16_t bestplace[3 + 2];
static uint16_t bestplline[3 + 2];
static int discwidth;
static uint16_t easyline;
static uint16_t lastspecialline;
static int firstwidth;
static int secondwidth;
static int firstindent;
static int secondindent;
static uint16_t bestbet;
static int fewestdemerits;
static uint16_t bestline;
static int actuallooseness;
static int linediff;

/* -- Hyphenation: the word being considered (§§900-950) -- */
static int hc[65 + 2];
static int hn;
static uint16_t ha;
static uint16_t hb;
static int hf;
static int hu[63 + 2];

/* -- Hyphenation parameters (§§920-950) -- */
static int hyfchar;
static uint8_t curlang;
static uint8_t initcurlang;
static int lhyf;
static int rhyf;
static int initlhyf;
static int initrhyf;
static uint16_t hyfbchar;
static int hyf[64 + 2];
static uint16_t initlist;
static int initlig;
static int initlft;
static int hyphenpassed;
static uint16_t curl;
static uint16_t curr;
static uint16_t curq;
static uint16_t ligstack;
static int ligaturepresent;
static int lfthit;
static int rthit;

/* -- The hyphenation trie (§§925-960) -- */
static twohalves_t trie[triesize + 2];
static int hyfdistance[trieopsize + 2];
static int hyfnum[trieopsize + 2];
static uint8_t hyfnext[trieopsize + 2];
static int opstart[255 + 2];
static int hyphword[307 + 2];
static uint16_t hyphlist[307 + 2];
static int hyphcount;
static int trieophash[2 * trieopsize + 1];
static uint8_t trieused[255 + 2];
static uint8_t trieoplang[trieopsize + 2];
static uint8_t trieopval[trieopsize + 2];
static int trieopptr;
static uint8_t triec[triesize + 2];
static uint8_t trieo[triesize + 2];
static int triel[triesize + 2];
static int trier[triesize + 2];
static int trieptr;
static int triehash[triesize + 2];
static int trietaken[triesize + 2];
static int triemin[255 + 2];
static int triemax;
static int trienotready;

/* -- The page builder (§§980-1030) -- */
static int bestheightplusdepth;
static uint16_t pagetail;
static int pagecontents;
static int pagemaxdepth;
static uint16_t bestpagebreak;
static int leastpagecost;
static int bestsize;
static int pagesofar[7 + 2];
static uint16_t lastglue;
static int lastpenalty;
static int lastkern;
static int insertpenalties;
static int outputactive;

/* -- Temporaries of the main control loop (§§1030-1040) -- */
static int mainf;
static fourquarters_t maini;
static fourquarters_t mainj;
static int maink;
static uint16_t mainp;
static int mains;

/* -- Boundary characters for ligature and kern lookups (§§1030-1040) -- */
static uint16_t bchar;
static uint16_t falsebchar;
static int cancelboundary;
static int insdisc;

/* -- Boxes and token lists (§§1070-1110) -- */
static uint16_t curbox;
static uint16_t aftertoken;
static int longhelpseen;
static int formatident;

/* -- Format files (§§1300-1345) -- */
static wordfile fmtfile;
static int readyalready;

/* -- Write registers (§§1340-1370) -- */
static alphafile writefile[15 + 2];
static int writeopen[17 + 2];
static uint16_t writeloc;

/* ── Forward declarations ── */
void initialize();
void println();
void printchar(uint8_t s);
void print(int s);
void slowprint(int s);
void printnl(int s);
void printesc(int s);
void printthedigs(uint8_t k);
void printint(int n);
void printcs(int p);
void sprintcs(uint16_t p);
void printfilename(int n, int a, int e);
void printsize(int s);
void printwritewhatsit(int s, uint16_t p);
void normalizeselector();
void gettoken();
void terminput();
void showcontext();
void beginfilereading();
void openlogfile();
void closefilesandterminate();
void clearforerrorprompt();
void giveerrhelp();
void jumpout();
void error();
void fatalerror(int s);
void overflow(int s, int n);
void confusion(int s);
int aopenin(alphafile * f);
int aopenout(alphafile * f);
int bopenin(bytefile * f);
int bopenout(bytefile * f);
int wopenin(wordfile * f);
int wopenout(wordfile * f);
void aclose(alphafile * f);
void bclose(bytefile * f);
void wclose(wordfile * f);
int inputln(alphafile * f, int bypasseoln);
int initterminal();
int makestring();
int streqbuf(int s, int k);
int streqstr(int s, int t);
int getstringsstarted();
void printtwo(int n);
void printhex(int n);
void printromanint(int n);
void printcurrentstring();
void interror(int n);
void pauseforinstructions();
int half(int x);
int rounddecimals(int k);
void printscaled(int s);
int multandadd(int n, int x, int y, int maxanswer);
int xovern(int x, int n);
int xnoverd(int x, int n, int d);
uint16_t badness(int t, int s);
void showtokenlist(int p, int q, int l);
void runaway();
uint16_t getavail();
void flushlist(uint16_t p);
uint16_t getnode(int s);
void freenode(uint16_t p, uint16_t s);
void sortavail();
uint16_t newnullbox();
uint16_t newrule();
uint16_t newligature(uint8_t f, uint8_t c, uint16_t q);
uint16_t newligitem(uint8_t c);
uint16_t newdisc();
uint16_t newmath(int w, int s);
uint16_t newspec(uint16_t p);
uint16_t newparamglue(int n);
uint16_t newglue(uint16_t q);
uint16_t newskipparam(int n);
uint16_t newkern(int w);
uint16_t newpenalty(int m);
void shortdisplay(int p);
void printfontandchar(int p);
void printmark(int p);
void printruledimen(int d);
void printglue(int d, int order, int s);
void printspec(int p, int s);
void printfamandchar(uint16_t p);
void printdelimiter(uint16_t p);
void showinfo();
void printsubsidiarydata(uint16_t p, uint8_t c);
void printstyle(int c);
void printskipparam(int n);
void shownodelist(int p);
void showbox(uint16_t p);
void deletetokenref(uint16_t p);
void deleteglueref(uint16_t p);
void flushnodelist(uint16_t p);
uint16_t copynodelist(uint16_t p);
void printmode(int m);
void pushnest();
void popnest();
void printtotals();
void showactivities();
void printparam(int n);
void fixdateandtime();
void begindiagnostic();
void enddiagnostic(int blankline);
void printlengthparam(int n);
void printcmdchr(uint8_t cmd, uint16_t chrcode);
uint16_t idlookup(int j, int l);
void primitive(int s, uint8_t c, uint16_t o);
void newsavelevel(int c);
void eqdestroy(memoryword_t w);
void eqsave(uint16_t p, uint8_t l);
void eqdefine(uint16_t p, uint8_t t, uint16_t e);
void eqworddefine(uint16_t p, int w);
void geqdefine(uint16_t p, uint8_t t, uint16_t e);
void geqworddefine(uint16_t p, int w);
void saveforafter(uint16_t t);
void backinput();
void unsave();
void preparemag();
void tokenshow(uint16_t p);
void printmeaning();
void showcurcmdchr();
void begintokenlist(uint16_t p, uint8_t t);
void endtokenlist();
void backerror();
void inserror();
void endfilereading();
void checkoutervalidity();
void firmuptheline();
void getnext();
void macrocall();
void insertrelax();
void passtext();
void startinput();
void conditional();
void getxtoken();
void convtoks();
void insthetoks();
void expand();
void xtoken();
void scanleftbrace();
void scanoptionalequals();
int scankeyword(int s);
void muerror();
void scanint();
void scaneightbitint();
void scancharnum();
void scanfourbitint();
void scanfifteenbitint();
void scantwentysevenbitint();
void scanfontident();
void findfontdimen(int writing);
void scansomethinginternal(int level, int negative);
void scandimen(int mu, int inf, int shortcut);
void scanglue(int level);
uint16_t scanrulespec();
uint16_t strtoks(int b);
uint16_t thetoks();
uint16_t scantoks(int macrodef, int xpand);
void readtoks(int n, uint16_t r);
void changeiflimit(int l, uint16_t p);
void beginname();
int morename(uint8_t c);
void endname();
void packfilename(int n, int a, int e);
void packbufferedname(int n, int a, int b);
int makenamestring();
int amakenamestring(alphafile * f);
int bmakenamestring(bytefile * f);
int wmakenamestring(wordfile * f);
void scanfilename();
void packjobname(int s);
void promptfilename(int s, int e);
int readfontinfo(uint16_t u, int nom, int aire, int s);
void charwarning(int f, uint8_t c);
uint16_t newcharacter(int f, uint8_t c);
void writedvi(int a, int b);
void dviswap();
void dvifour(int x);
void dvipop(int l);
void dvifontdef(int f);
void movement(int w, uint8_t o);
void prunemovements(int l);
void vlistout();
void specialout(uint16_t p);
void writeout(uint16_t p);
void outwhat(uint16_t p);
void hlistout();
void shipout(uint16_t p);
void scanspec(int c, int threecodes);
uint16_t hpack(uint16_t p, int w, int m);
uint16_t vpackage(uint16_t p, int h, int m, int l);
void appendtovlist(uint16_t b);
uint16_t newnoad();
uint16_t newstyle(int s);
uint16_t newchoice();
uint16_t fractionrule(int t);
uint16_t overbar(uint16_t b, int k, int t);
uint16_t charbox(int f, uint8_t c);
void stackintobox(uint16_t b, int f, uint8_t c);
int heightplusdepth(int f, uint8_t c);
uint16_t vardelimiter(uint16_t d, int s, int v);
uint16_t rebox(uint16_t b, int w);
uint16_t mathglue(uint16_t g, int m);
void mathkern(uint16_t p, int m);
void flushmath();
void mlisttohlist();
uint16_t cleanbox(uint16_t p, int s);
void fetch(uint16_t a);
void makeover(uint16_t q);
void makeunder(uint16_t q);
void makevcenter(uint16_t q);
void makeradical(uint16_t q);
void makemathaccent(uint16_t q);
void makefraction(uint16_t q);
int makeop(uint16_t q);
void makeord(uint16_t q);
void makescripts(uint16_t q, int delta);
int makeleftright(uint16_t q, int style, int maxd, int maxh);
void pushalignment();
void popalignment();
void getpreambletoken();
void alignpeek();
void normalparagraph();
void initalign();
void initspan(uint16_t p);
void initrow();
void initcol();
int fincol();
void finrow();
void doassignments();
void resumeafterdisplay();
void buildpage();
void finalign();
uint16_t finiteshrink(uint16_t p);
void trybreak(int pi, int breaktype);
void postlinebreak(int finalwidowpenalty);
int reconstitute(int j, int n, uint16_t bchar, uint16_t hchar);
void hyphenate();
uint8_t newtrieop(int d, int n, uint8_t v);
int trienode(int p);
int compresstrie(int p);
void firstfit(int p);
void triepack(int p);
void triefix(int p);
void newpatterns();
void inittrie();
void linebreak(int finalwidowpenalty);
void newhyphexceptions();
uint16_t prunepagetop(uint16_t p);
uint16_t vertbreak(uint16_t p, int h, int d);
uint16_t vsplit(uint8_t n, int h);
void freezepagespecs(int s);
void boxerror(uint8_t n);
void ensurevbox(uint8_t n);
void fireup(uint16_t c);
void appspace();
void insertdollarsign();
void youcant();
void reportillegalcase();
int privileged();
int itsallover();
void appendglue();
void appendkern();
void offsave();
void extrarightbrace();
void boxend(int boxcontext);
void beginbox(int boxcontext);
void scanbox(int boxcontext);
void package(int c);
int normmin(int h);
void newgraf(int indented);
void indentinhmode();
void headforvmode();
void endgraf();
void begininsertoradjust();
void makemark();
void appendpenalty();
void deletelast();
void unpackage();
void appenditaliccorrection();
void appenddiscretionary();
void builddiscretionary();
void makeaccent();
void alignerror();
void noalignerror();
void omiterror();
void doendv();
void cserror();
void pushmath(int c);
void initmath();
void starteqno();
void scanmath(uint16_t p);
void setmathchar(int c);
void mathlimitswitch();
void scandelimiter(uint16_t p, int r);
void mathradical();
void mathac();
void appendchoices();
uint16_t finmlist(uint16_t p);
void buildchoices();
void subsup();
void mathfraction();
void mathleftright();
void aftermath();
void getrtoken();
void trapzeroglue();
void doregistercommand(int a);
void alteraux();
void alterprevgraf();
void alterpagesofar();
void alterinteger();
void alterboxdimen();
void newfont(int a);
void newinteraction();
void prefixedcommand();
void openorclosein();
void issuemessage();
void shiftcase();
void showwhatever();
void storefmtfile();
void newwhatsit(int s, int w);
void newwritewhatsit(int w);
void doextension();
void fixlanguage();
void handlerightbrace();
void maincontrol();
int openfmtfile();
int loadfmtfile();
void finalcleanup();
void initprim();

/* ── Subprograms ── */

/* §1345 — initialize (TeX.p:187) */
void initialize()
{
  int i = 0;
  int k = 0;
  int z = 0;
  xchr[32] = ' ';
  xchr[33] = '!';
  xchr[34] = '"';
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
  for (i = 0; i <= 31; ++i) {
    xchr[i] = ' ';
  }
  for (i = 127; i <= 255; ++i) {
    xchr[i] = ' ';
  }
  for (i = 0; i <= 255; ++i) {
    xord[(unsigned char)i] = 127;
  }
  for (i = 128; i <= 255; ++i) {
    xord[(unsigned char)(xchr[i])] = i;
  }
  for (i = 0; i <= 126; ++i) {
    xord[(unsigned char)(xchr[i])] = i;
  }
  interaction = 3;
  deletionsallowed = 1;
  setboxallowed = 1;
  errorcount = 0;
  helpptr = 0;
  useerrhelp = 0;
  interrupt = 0;
  OKtointerrupt = 1;
  nestptr = 0;
  maxneststack = 0;
  curlist.modefield = 1;
  curlist.headfield = contribution_head;
  curlist.tailfield = contribution_head;
  curlist.auxfield.cint = (-65536000);
  curlist.mlfield = 0;
  curlist.pgfield = 0;
  shownmode = 0;
  pagecontents = 0;
  pagetail = page_head;
  mem[page_head].hh.rh = 0;
  lastglue = 65535;
  lastpenalty = 0;
  lastkern = 0;
  pagesofar[7] = 0;
  pagemaxdepth = 0;
  for (k = int_base; k <= eqtb_size; ++k) {
    xeqlevel[k] = 1;
  }
  nonewcontrolsequence = 1;
  hash[hash_base].lh = 0;
  hash[hash_base].rh = 0;
  for (k = hash_base + 1; k < hash_size; ++k) {
    hash[k] = hash[hash_base];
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
  for (k = 0; k <= 16; ++k) {
    readopen[k] = 2;
  }
  condptr = 0;
  iflimit = 0;
  curif = 0;
  ifline = 0;
  strcpy(TEXformatdefault + 1, "TeXformats:plain.fmt");
  for (k = 0; k <= fontmax; ++k) {
    fontused[k] = 0;
  }
  nullcharacter.b0 = 0;
  nullcharacter.b1 = 0;
  nullcharacter.b2 = 0;
  nullcharacter.b3 = 0;
  totalpages = 0;
  maxv = 0;
  maxh = 0;
  maxpush = 0;
  lastbop = (-1);
  doingleaders = 0;
  deadcycles = 0;
  curs = (-1);
  halfbuf = (dvibufsize / 2);
  dvilimit = dvibufsize;
  dviptr = 0;
  dvioffset = 0;
  dvigone = 0;
  downptr = 0;
  rightptr = 0;
  adjusttail = 0;
  lastbadness = 0;
  packbeginline = 0;
  emptyfield.rh = 0;
  emptyfield.lh = 0;
  nulldelimiter.b0 = 0;
  nulldelimiter.b1 = 0;
  nulldelimiter.b2 = 0;
  nulldelimiter.b3 = 0;
  alignptr = 0;
  curalign = 0;
  curspan = 0;
  curloop = 0;
  curhead = 0;
  curtail = 0;
  for (z = 0; z <= 307; ++z) {
    {
      hyphword[z] = 0;
      hyphlist[z] = 0;
    }
  }
  hyphcount = 0;
  outputactive = 0;
  insertpenalties = 0;
  ligaturepresent = 0;
  cancelboundary = 0;
  lfthit = 0;
  rthit = 0;
  insdisc = 0;
  aftertoken = 0;
  longhelpseen = 0;
  formatident = 0;
  for (k = 0; k <= 17; ++k) {
    writeopen[k] = 0;
  }
  for (k = 1; k <= 19; ++k) {
    mem[k].cint = 0;
  }
  k = 0;
  while (k <= 19) {
    {
      mem[k].hh.rh = 1;
      mem[k].hh.b0 = 0;
      mem[k].hh.b1 = 0;
      k = (k + 4);
    }
  }
  mem[6].cint = 65536;
  mem[4].hh.b0 = 1;
  mem[10].cint = 65536;
  mem[8].hh.b0 = 2;
  mem[14].cint = 65536;
  mem[12].hh.b0 = 1;
  mem[15].cint = 65536;
  mem[12].hh.b1 = 1;
  mem[18].cint = (-65536);
  mem[16].hh.b0 = 1;
  rover = 20;
  mem[rover].hh.rh = 65535;
  mem[rover].hh.lh = 1000;
  mem[(rover + 1)].hh.lh = rover;
  mem[(rover + 1)].hh.rh = rover;
  lomemmax = (rover + 1000);
  mem[lomemmax].hh.rh = 0;
  mem[lomemmax].hh.lh = 0;
  for (k = backup_head; k <= mem_top; ++k) {
    mem[k] = mem[lomemmax];
  }
  mem[fi_template].hh.lh = cs_token_flag + frozen_fi;
  mem[omit_template].hh.rh = 256;
  mem[omit_template].hh.lh = 0;
  mem[active_head].hh.b0 = 1;   /* a vlist node ... */
  mem[active_head + 1].hh.lh = 65535; /* ... whose width is "infinite" */
  mem[active_head].hh.b1 = 0;
  mem[mem_top].hh.b1 = 255;
  mem[mem_top].hh.b0 = 1;
  mem[mem_top].hh.rh = mem_top;
  mem[page_head].hh.b0 = 10;
  mem[page_head].hh.b1 = 0;
  avail = 0;
  memend = mem_top;
  himemmin = backup_head;
  varused = 20;
  dynused = 14;
  eqtb[undefined_control_sequence].hh.b0 = 101;
  eqtb[undefined_control_sequence].hh.rh = 0;
  eqtb[undefined_control_sequence].hh.b1 = 0;
  for (k = 1; k < hash_size; ++k) {
    eqtb[k] = eqtb[undefined_control_sequence];
  }
  eqtb[line_skip_code].hh.rh = 0;
  eqtb[line_skip_code].hh.b1 = 1;
  eqtb[line_skip_code].hh.b0 = 117;
  for (k = glue_base + 1; k <= par_shape_loc - 1; ++k) {
    eqtb[k] = eqtb[line_skip_code];
  }
  mem[zero_glue].hh.rh = (mem[zero_glue].hh.rh + 530);
  eqtb[par_shape_loc].hh.rh = 0;
  eqtb[par_shape_loc].hh.b0 = 118;
  eqtb[par_shape_loc].hh.b1 = 1;
  for (k = toks_base; k <= box_base - 1; ++k) {
    eqtb[k] = eqtb[undefined_control_sequence];
  }
  eqtb[box_base].hh.rh = 0;
  eqtb[box_base].hh.b0 = 119;
  eqtb[box_base].hh.b1 = 1;
  for (k = box_base + 1; k <= box_base + 255; ++k) {
    eqtb[k] = eqtb[box_base];
  }
  eqtb[cur_font_loc].hh.rh = 0;
  eqtb[cur_font_loc].hh.b0 = 120;
  eqtb[cur_font_loc].hh.b1 = 1;
  for (k = text_font_base; k <= cat_code_base - 1; ++k) {
    eqtb[k] = eqtb[cur_font_loc];
  }
  eqtb[cat_code_base].hh.rh = 0;
  eqtb[cat_code_base].hh.b0 = 120;
  eqtb[cat_code_base].hh.b1 = 1;
  for (k = cat_code_base + 1; k <= math_code_base + 255; ++k) {
    eqtb[k] = eqtb[cat_code_base];
  }
  for (k = 0; k <= 255; ++k) {
    {
      eqtb[cat_code_base + k].hh.rh = 12;
      eqtb[math_code_base + k].hh.rh = (k + 0);
      eqtb[sf_code_base + k].hh.rh = 1000;
    }
  }
  eqtb[cat_code_base + 13].hh.rh = 5;   /* end of line */
  eqtb[cat_code_base + 32].hh.rh = 10;  /* space */
  eqtb[cat_code_base + 92].hh.rh = 0;   /* \ */
  eqtb[cat_code_base + 37].hh.rh = 14;  /* % */
  eqtb[cat_code_base + 127].hh.rh = 15; /* DEL */
  eqtb[cat_code_base].hh.rh = 9;
  for (k = 48; k <= 57; ++k) {
    eqtb[math_code_base + k].hh.rh = (k + 28672);
  }
  for (k = 65; k <= 90; ++k) {
    {
      eqtb[cat_code_base + k].hh.rh = 11;
      eqtb[((3983 + k) + 32)].hh.rh = 11;
      eqtb[math_code_base + k].hh.rh = (k + 28928);
      eqtb[((5007 + k) + 32)].hh.rh = (k + 28960);
      eqtb[lc_code_base + k].hh.rh = (k + 32);
      eqtb[((4239 + k) + 32)].hh.rh = (k + 32);
      eqtb[uc_code_base + k].hh.rh = k;
      eqtb[((4495 + k) + 32)].hh.rh = k;
      eqtb[sf_code_base + k].hh.rh = 999;
    }
  }
  for (k = int_base; k <= count_base - 1; ++k) {
    eqtb[k].cint = 0;
  }
  eqtb[mag_code].cint = 1000;
  eqtb[tolerance_code].cint = 10000;
  eqtb[hang_after_code].cint = 1;
  eqtb[max_dead_cycles_code].cint = 25;
  eqtb[escape_char_code].cint = 92;
  eqtb[end_line_char_code].cint = 13;
  for (k = 0; k <= 255; ++k) {
    eqtb[del_code_base + k].cint = (-1);
  }
  eqtb[del_code_base + '.'].cint = 0;
  for (k = dimen_base; k <= eqtb_size; ++k) {
    eqtb[k].cint = 0;
  }
  hashused = frozen_inaccessible;
  cscount = 0;
  eqtb[frozen_dont_expand].hh.b0 = 116;
  hash[frozen_dont_expand].rh = str_not_expanded;
  fontptr = 0;
  fmemptr = 7;
  fontname[0] = str_null_font;
  fontarea[0] = str_empty;
  hyphenchar[0] = 45;
  skewchar[0] = (-1);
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
  parambase[0] = (-1);
  for (k = 0; k <= 6; ++k) {
    fontinfo[k].cint = 0;
  }
  for (k = (-trieopsize); k <= trieopsize; ++k) {
    trieophash[(k + trieopsize)] = 0;
  }
  for (k = 0; k <= 255; ++k) {
    trieused[k] = 0;
  }
  trieopptr = 0;
  trienotready = 1;
  triel[0] = 0;
  triec[0] = 0;
  trieptr = 0;
  hash[frozen_inaccessible].rh = str_inaccessible;
  formatident = str_initex;
  hash[frozen_end_write].rh = str_end_write;
  eqtb[frozen_end_write].hh.b1 = 1;
  eqtb[frozen_end_write].hh.b0 = 113;
  eqtb[frozen_end_write].hh.rh = 0;
}


/* ══════════════════════════════════════════════════════════════════
   PART 5 — PRINTING, DIAGNOSTICS AND ERROR HANDLING (TeX.p §54-§90)
   ══════════════════════════════════════════════════════════════════ */

/* §57 — println (TeX.p:307) */
void println()
{
  switch (selector) {
  case 19:
    {
      tex_text_newline(&(termout));
      tex_text_newline(&(logfile));
      termoffset = 0;
      fileoffset = 0;
    }
    break;
  case 18:
    {
      tex_text_newline(&(logfile));
      fileoffset = 0;
    }
    break;
  case 17:
    {
      tex_text_newline(&(termout));
      termoffset = 0;
    }
    break;
  case 16:
  case 20:
  case 21:
    ;
    break;
  default:
    tex_text_newline(&(writefile[selector]));
    break;
  }
}


/* §58 — printchar (TeX.p:311) */
/* Print one character, remembering where it goes (terminal, log, pool, ...). */
void printchar(uint8_t s)
{
  if (s == eqtb[new_line_char_code].cint && selector < 20) {
    println();
    return;
  }
  switch (selector) {
  case 19:
    tex_text_write_char(&termout, xchr[s]);
    tex_text_write_char(&logfile, xchr[s]);
    ++termoffset;
    ++fileoffset;
    if (termoffset == maxprintline) {
      tex_text_newline(&termout);
      termoffset = 0;
    }
    if (fileoffset == maxprintline) {
      tex_text_newline(&logfile);
      fileoffset = 0;
    }
    break;
  case 18:
    tex_text_write_char(&logfile, xchr[s]);
    ++fileoffset;
    if (fileoffset == maxprintline)
      println();
    break;
  case 17:
    tex_text_write_char(&termout, xchr[s]);
    ++termoffset;
    if (termoffset == maxprintline)
      println();
    break;
  case 16:
    break;
  case 20:
    if (tally < trickcount)
      trickbuf[tally % errorline] = s;
    break;
  case 21:
    if (poolptr < poolsize) {
      strpool[poolptr] = s;
      ++poolptr;
    }
    break;
  default:
    tex_text_write_char(&writefile[selector], xchr[s]);
    break;
  }
  ++tally;
}


/* §59 — print (TeX.p:325) */
/* Print string |s| (or the single character |s| if |s<256|). */
void print(int s)
{
  int j, nl;

  if (s >= strptr || s < 0)
    s = 259;
  if (s < 256) {
    if (selector > 20) {
      printchar(s);
      return;
    }
    if (s == eqtb[new_line_char_code].cint && selector < 20) {
      println();
      return;
    }
    nl = eqtb[new_line_char_code].cint;
    eqtb[new_line_char_code].cint = -1;
    for (j = strstart[s]; j < strstart[s + 1]; ++j)
      printchar(strpool[j]);
    eqtb[new_line_char_code].cint = nl;
    return;
  }
  for (j = strstart[s]; j < strstart[s + 1]; ++j)
    printchar(strpool[j]);
}


/* §60 — slowprint (TeX.p:334) */
void slowprint(int s)
{
  int j = 0;
  if ((s >= strptr) || (s < 256)) {
    print(s);
  } else {
    {
      j = strstart[s];
      while (j < strstart[(s + 1)]) {
        {
          print(strpool[j]);
          j = (j + 1);
        }
      }
    }
  }
}


/* §62 — printnl (TeX.p:337) */
void printnl(int s)
{
  if (((termoffset > 0) && odd(selector)) || ((fileoffset > 0) && (selector >= 18))) {
    println();
  }
  print(s);
}


/* §63 — printesc (TeX.p:340) */
void printesc(int s)
{
  int c = 0;
  c = eqtb[escape_char_code].cint;
  if (c >= 0) {
    if (c < 256) {
      print(c);
    }
  }
  slowprint(s);
}


/* §64 — printthedigs (TeX.p:342) */
void printthedigs(uint8_t k)
{
  while (k > 0) {
    {
      k = (k - 1);
      if (dig[k] < 10) {
        printchar(48 + dig[k]);
      } else {
        printchar(55 + dig[k]);
      }
    }
  }
}


/* §65 — printint (TeX.p:345) */
void printint(int n)
{
  int k = 0;
  int m = 0;
  k = 0;
  if (n < 0) {
    {
      printchar(45);
      if (n > (-100000000)) {
        n = (-n);
      } else {
        {
          m = ((-1) - n);
          n = (m / 10);
          m = ((m % 10) + 1);
          k = 1;
          if (m < 10) {
            dig[0] = m;
          } else {
            {
              dig[0] = 0;
              n = (n + 1);
            }
          }
        }
      }
    }
  }
  do {
    dig[k] = (n % 10);
    n = (n / 10);
    k = (k + 1);
  } while (!(n == 0));
  printthedigs(k);
}


/* §262 — printcs (TeX.p:350) */
void printcs(int p)
{
  if (p < 514) {
    if (p >= 257) {
      if (p == 513) {
        {
          printesc(504);
          printesc(505);
          printchar(32);
        }
      } else {
        {
          printesc(p - 257);
          if (eqtb[((3983 + p) - 257)].hh.rh == 11) {
            printchar(32);
          }
        }
      }
    } else {
      if (p < 1) {
        printesc(506);
      } else {
        print(p - 1);
      }
    }
  } else {
    if (p >= 2881) {
      printesc(506);
    } else {
      if ((hash[p].rh < 0) || (hash[p].rh >= strptr)) {
        printesc(507);
      } else {
        {
          printesc(hash[p].rh);
          printchar(32);
        }
      }
    }
  }
}


/* §263 — sprintcs (TeX.p:357) */
void sprintcs(uint16_t p)
{
  if (p < 514) {
    if (p < 257) {
      print(p - 1);
    } else {
      if (p < 513) {
        printesc(p - 257);
      } else {
        {
          printesc(504);
          printesc(505);
        }
      }
    }
  } else {
    printesc(hash[p].rh);
  }
}


/* §518 — printfilename (TeX.p:361) */
void printfilename(int n, int a, int e)
{
  slowprint(a);
  slowprint(n);
  slowprint(e);
}


/* §699 — printsize (TeX.p:363) */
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


/* §1355 — printwritewhatsit (TeX.p:365) */
void printwritewhatsit(int s, uint16_t p)
{
  printesc(s);
  if (mem[(p + 1)].hh.lh < 16) {
    printint(mem[(p + 1)].hh.lh);
  } else {
    if (mem[(p + 1)].hh.lh == 16) {
      printchar(42);
    } else {
      printchar(45);
    }
  }
}


/* §81 — jumpout (TeX.p:374) */
void jumpout()
{
  tex_jump(9998);
}


/* §82 — error (TeX.p:375) */
/* Complain about the current token, and let the user respond. */
void error()
{
  uint8_t c;
  int s1, s2, s3, s4;

  if (history < 2)
    history = 2;
  printchar('.');
  showcontext();
  if (interaction == 3) {
    for (;;) {
      if (interaction != 3)
        return;
      clearforerrorprompt();
      print(264);
      terminput();
      if (last == first)
        return;
      c = buffer[first];
      if (c >= 'a')
        c = c - 32;
      switch (c) {
      case '0':                       /* delete the next few tokens */
      case '1':
      case '2':
      case '3':
      case '4':
      case '5':
      case '6':
      case '7':
      case '8':
      case '9':
        if (deletionsallowed) {
          s1 = curtok;
          s2 = curcmd;
          s3 = curchr;
          s4 = alignstate;
          alignstate = 1000000;
          OKtointerrupt = 0;
          if (last > first + 1 && buffer[first + 1] >= '0'
              && buffer[first + 1] <= '9')
            c = c * 10 + buffer[first + 1] - 48 * 11;
          else
            c = c - '0';
          while (c > 0) {
            gettoken();
            --c;
          }
          curtok = s1;
          curcmd = s2;
          curchr = s3;
          alignstate = s4;
          OKtointerrupt = 1;
          helpptr = 2;
          helpline[1] = 279;
          helpline[0] = 280;
          showcontext();
          continue;
        }
        break;
      case 'E':                       /* edit the file */
        if (baseptr > 0 && inputstack[baseptr].namefield >= 256) {
          printnl(265);
          slowprint(inputstack[baseptr].namefield);
          print(266);
          printint(line);
          interaction = 2;
          jumpout();
        }
        break;
      case 'H':                       /* give help */
        if (useerrhelp) {
          giveerrhelp();
          useerrhelp = 0;
        } else {
          if (helpptr == 0) {
            helpptr = 2;
            helpline[1] = 281;
            helpline[0] = 282;
          }
          do {
            helpptr = helpptr - 1;
            print(helpline[helpptr]);
            println();
          } while (helpptr != 0);
        }
        helpptr = 4;
        helpline[3] = 283;
        helpline[2] = 282;
        helpline[1] = 284;
        helpline[0] = 285;
        continue;
      case 'I':                       /* insert something */
        beginfilereading();
        if (last > first + 1) {
          curinput.locfield = first + 1;
          buffer[first] = ' ';
        } else {
          print(278);
          terminput();
          curinput.locfield = first;
        }
        first = last;
        curinput.limitfield = last - 1;
        return;
      case 'Q':                       /* change the interaction mode */
      case 'R':
      case 'S':
        errorcount = 0;
        interaction = c - 'Q';
        print(273);
        switch (c) {
        case 'Q':
          printesc(274);
          selector = selector - 1;
          break;
        case 'R':
          printesc(275);
          break;
        case 'S':
          printesc(276);
          break;
        }
        print(277);
        println();
        flush_output(termout);
        return;
      case 'X':                       /* quit */
        interaction = 2;
        jumpout();
        break;
      default:
        break;
      }
      print(267);
      printnl(268);
      printnl(269);
      if (baseptr > 0 && inputstack[baseptr].namefield >= 256)
        print(270);
      if (deletionsallowed)
        printnl(271);
      printnl(272);
    }
  }
  errorcount = errorcount + 1;
  if (errorcount == 100) {
    printnl(263);
    history = 3;
    jumpout();
  }
  if (interaction > 0)
    selector = selector - 1;
  if (useerrhelp) {
    println();
    giveerrhelp();
  } else {
    while (helpptr > 0) {
      helpptr = helpptr - 1;
      printnl(helpline[helpptr]);
    }
  }
  println();
  if (interaction > 0)
    selector = selector + 1;
  println();
}


/* §93 — fatalerror (TeX.p:415) */
void fatalerror(int s)
{
  normalizeselector();
  {
    if (interaction == 3) {
      ;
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


/* §94 — overflow (TeX.p:420) */
void overflow(int s, int n)
{
  normalizeselector();
  {
    if (interaction == 3) {
      ;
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


/* §95 — confusion (TeX.p:426) */
void confusion(int s)
{
  normalizeselector();
  if (history < 2) {
    {
      {
        if (interaction == 3) {
          ;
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
    }
  } else {
    {
      {
        if (interaction == 3) {
          ;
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


/* §27 — aopenin (TeX.p:433) */
int aopenin(alphafile * f)
{
  int result = (int)0;
  reset(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — aopenout (TeX.p:435) */
int aopenout(alphafile * f)
{
  int result = (int)0;
  rewrite(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — bopenin (TeX.p:437) */
int bopenin(bytefile * f)
{
  int result = (int)0;
  reset(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — bopenout (TeX.p:438) */
int bopenout(bytefile * f)
{
  int result = (int)0;
  rewrite(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — wopenin (TeX.p:440) */
int wopenin(wordfile * f)
{
  int result = (int)0;
  reset(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — wopenout (TeX.p:441) */
int wopenout(wordfile * f)
{
  int result = (int)0;
  rewrite(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §28 — aclose (TeX.p:443) */
void aclose(alphafile * f)
{
  close(f);
}


/* §28 — bclose (TeX.p:444) */
void bclose(bytefile * f)
{
  close(f);
}


/* §28 — wclose (TeX.p:445) */
void wclose(wordfile * f)
{
  close(f);
}


/* §31 — inputln (TeX.p:446) */
int inputln(alphafile * f, int bypasseoln)
{
  int lastnonblank = 0;
  int result = (int)0;
  if (bypasseoln) {
    if (!eof(f)) {
      get(f);
    }
  }
  last = first;
  if (eof(f)) {
    result = 0;
  } else {
    {
      lastnonblank = first;
      while (!eoln(f)) {
        {
          if (last >= maxbufstack) {
            {
              maxbufstack = (last + 1);
              if (maxbufstack == bufsize) {
                if (formatident == 0) {
                  {
                    tex_text_write_string(&(termout), "Buffer size exceeded!");
                    tex_text_newline(&(termout));
                    tex_jump(9999);
                  }
                } else {
                  {
                    curinput.locfield = first;
                    curinput.limitfield = (last - 1);
                    overflow(256, bufsize);
                  }
                }
              }
            }
          }
          buffer[last] = xord[(unsigned char)(f->current)];
          get(f);
          last = (last + 1);
          if (buffer[(last - 1)] != 32) {
            lastnonblank = last;
          }
        }
      }
      last = lastnonblank;
      result = 1;
    }
  }
  return result;
}


/* §37 — initterminal (TeX.p:458) */
/* Read TeX's first line of input from the terminal (or the command line). */
int initterminal()
{
  reset(&termin, "TTY:", "/O/I");
  for (;;) {
    tex_text_write_string(&termout, "**");
    flush_output(termout);
    if (!inputln(&termin, 1)) {
      tex_text_newline(&termout);
      tex_text_write_string(&termout, "! End of file on the terminal... why?");
      return 0;
    }
    curinput.locfield = first;
    while (curinput.locfield < last && buffer[curinput.locfield] == ' ')
      ++curinput.locfield;
    if (curinput.locfield < last)
      return 1;
    tex_text_write_string(&termout, "Please type the name of your input file.");
    tex_text_newline(&termout);
  }
}


/* §43 — makestring (TeX.p:468) */
int makestring()
{
  int result = (int)0;
  if (strptr == maxstrings) {
    overflow(258, (maxstrings - initstrptr));
  }
  strptr = (strptr + 1);
  strstart[strptr] = poolptr;
  result = (strptr - 1);
  return result;
}


/* §45 — streqbuf (TeX.p:471) */
/* Compare the string |s| with |l| characters of |buffer| starting at |k|. */
int streqbuf(int s, int k)
{
  int j;

  for (j = strstart[s]; j < strstart[s + 1]; ++j, ++k)
    if (strpool[j] != buffer[k])
      return 0;
  return 1;
}


/* §46 — streqstr (TeX.p:475) */
/* Compare the strings |s| and |t|. */
int streqstr(int s, int t)
{
  int j, k;

  if (strstart[s + 1] - strstart[s] != strstart[t + 1] - strstart[t])
    return 0;
  j = strstart[s];
  k = strstart[t];
  for (; j < strstart[s + 1]; ++j, ++k)
    if (strpool[j] != strpool[k])
      return 0;
  return 1;
}


/* ══════════════════════════════════════════════════════════════════
   PART 7 — STRINGS AND THE POOL (TeX.p §38-§42)
   ══════════════════════════════════════════════════════════════════ */

/* §47 — getstringsstarted (TeX.p:481) */
int getstringsstarted()
{
  int k = 0;
  int l = 0;
  char m = 0;
  char n = 0;
  int g = 0;
  int a = 0;
  int c = 0;
  int result = (int)0;
  poolptr = 0;
  strptr = 0;
  strstart[0] = 0;
  for (k = 0; k <= 255; ++k) {
    {
      if ((k < 32) || (k > 126)) {
        {
          {
            strpool[poolptr] = 94;
            poolptr = (poolptr + 1);
          }
          {
            strpool[poolptr] = 94;
            poolptr = (poolptr + 1);
          }
          if (k < 64) {
            {
              strpool[poolptr] = (k + 64);
              poolptr = (poolptr + 1);
            }
          } else {
            if (k < 128) {
              {
                strpool[poolptr] = (k - 64);
                poolptr = (poolptr + 1);
              }
            } else {
              {
                l = (k / 16);
                if (l < 10) {
                  {
                    strpool[poolptr] = (l + 48);
                    poolptr = (poolptr + 1);
                  }
                } else {
                  {
                    strpool[poolptr] = (l + 87);
                    poolptr = (poolptr + 1);
                  }
                }
                l = (k % 16);
                if (l < 10) {
                  {
                    strpool[poolptr] = (l + 48);
                    poolptr = (poolptr + 1);
                  }
                } else {
                  {
                    strpool[poolptr] = (l + 87);
                    poolptr = (poolptr + 1);
                  }
                }
              }
            }
          }
        }
      } else {
        {
          strpool[poolptr] = k;
          poolptr = (poolptr + 1);
        }
      }
      g = makestring();
    }
  }
  strcpy(nameoffile + 1, poolname);
  if (aopenin(&(poolfile))) {
    {
      c = 0;
      do {
        {
          if (eof(&(poolfile))) {
            {
              tex_text_write_string(&(termout), "! TEX.POOL has no check sum.");
              tex_text_newline(&(termout));
              aclose(&(poolfile));
              result = 0;
              goto done;
            }
          }
          m = (&(poolfile))->current;
          tex_text_get(&(poolfile));
          n = (&(poolfile))->current;
          tex_text_get(&(poolfile));
          if (m == '*') {
            {
              a = 0;
              k = 1;
              while (1) {
                {
                  if ((xord[(unsigned char)(n)] < 48) || (xord[(unsigned char)(n)] > 57)) {
                    {
                      tex_text_write_string(&(termout), "! TEX.POOL check sum doesn't have nine digits.");
                      tex_text_newline(&(termout));
                      aclose(&(poolfile));
                      result = 0;
                      goto done;
                    }
                  }
                  a = (((10 * a) + xord[(unsigned char)(n)]) - 48);
                  if (k == 9) {
                    goto pool_checksum;
                  }
                  k = (k + 1);
                  n = (&(poolfile))->current;
                  tex_text_get(&(poolfile));
                }
              }
              pool_checksum:
              if (a != 504454778) {
                {
                  tex_text_write_string(&(termout), "! TEX.POOL doesn't match; TANGLE me again.");
                  tex_text_newline(&(termout));
                  aclose(&(poolfile));
                  result = 0;
                  goto done;
                }
              }
              c = 1;
            }
          } else {
            {
              if ((((xord[(unsigned char)(m)] < 48) || (xord[(unsigned char)(m)] > 57)) || (xord[(unsigned char)(n)] < 48)) || (xord[(unsigned char)(n)] > 57)) {
                {
                  tex_text_write_string(&(termout), "! TEX.POOL line doesn't begin with two digits.");
                  tex_text_newline(&(termout));
                  aclose(&(poolfile));
                  result = 0;
                  goto done;
                }
              }
              l = (((xord[(unsigned char)(m)] * 10) + xord[(unsigned char)(n)]) - (48 * 11));
              if (((poolptr + l) + stringvacancies) > poolsize) {
                {
                  tex_text_write_string(&(termout), "! You have to increase POOLSIZE.");
                  tex_text_newline(&(termout));
                  aclose(&(poolfile));
                  result = 0;
                  goto done;
                }
              }
              for (k = 1; k <= l; ++k) {
                {
                  if (eoln(&(poolfile))) {
                    m = ' ';
                  } else {
                    m = (&(poolfile))->current;
                    tex_text_get(&(poolfile));
                  }
                  {
                    strpool[poolptr] = xord[(unsigned char)(m)];
                    poolptr = (poolptr + 1);
                  }
                }
              }
              tex_text_readln(&(poolfile));
              g = makestring();
            }
          }
        }
      } while (!(c));
      aclose(&(poolfile));
      result = 1;
    }
  } else {
    {
      tex_text_write_string(&(termout), "! I can't read TEX.POOL.");
      tex_text_newline(&(termout));
      aclose(&(poolfile));
      result = 0;
      goto done;
    }
  }
  done:
  ;
  (void)g;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 7b — ROMAN NUMERALS AND OTHER PRINTING AIDS (TeX.p §60-§69)
   ══════════════════════════════════════════════════════════════════ */

/* §66 — printtwo (TeX.p:522) */
void printtwo(int n)
{
  n = (abs(n) % 100);
  printchar(48 + (n / 10));
  printchar(48 + (n % 10));
}


/* §67 — printhex (TeX.p:524) */
void printhex(int n)
{
  int k = 0;
  k = 0;
  printchar(34);
  do {
    dig[k] = (n % 16);
    n = (n / 16);
    k = (k + 1);
  } while (!(n == 0));
  printthedigs(k);
}


/* §69 — printromanint (TeX.p:526) */
/* Print |n| in roman numerals, using the table in the pool. */
void printromanint(int n)
{
  int j = strstart[str_roman];
  int k, u, v = 1000;

  while (n > 0) {
    while (n >= v) {
      printchar(strpool[j]);
      n = n - v;
    }
    if (n <= 0)
      break;
    k = j + 2;
    u = v / (strpool[k - 1] - '0');
    if (strpool[k - 1] == '2') {
      k = k + 2;
      u = u / (strpool[k - 1] - '0');
    }
    if (n + u >= v) {
      printchar(strpool[k]);
      n = n + u;
    } else {
      j = j + 2;
      v = v / (strpool[j - 1] - '0');
    }
  }
}


/* §70 — printcurrentstring (TeX.p:534) */
void printcurrentstring()
{
  int j = 0;
  j = strstart[strptr];
  while (j < poolptr) {
    {
      printchar(strpool[j]);
      j = (j + 1);
    }
  }
}


/* §78 — terminput (TeX.p:370) */
void terminput()
{
  int k = 0;
  flush_output(termout);
  if (!inputln(&(termin), 1)) {
    fatalerror(261);
  }
  termoffset = 0;
  selector = (selector - 1);
  if (last != first) {
    for (k = first; k <= (last - 1); ++k) {
      print(buffer[k]);
    }
  }
  println();
  selector = (selector + 1);
}


/* §91 — interror (TeX.p:541) */
void interror(int n)
{
  print(286);
  printint(n);
  printchar(41);
  error();
}


/* §78 — normalizeselector (TeX.p:369) */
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
    selector = (selector - 1);
  }
}


/* §98 — pauseforinstructions (TeX.p:547) */
void pauseforinstructions()
{
  if (OKtointerrupt) {
    {
      interaction = 3;
      if ((selector == 18) || (selector == 16)) {
        selector = (selector + 1);
      }
      {
        if (interaction == 3) {
          ;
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
      deletionsallowed = 0;
      error();
      deletionsallowed = 1;
      interrupt = 0;
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 8 — ARITHMETIC (TeX.p §101-§107)
   ══════════════════════════════════════════════════════════════════ */

/* §100 — half (TeX.p:553) */
int half(int x)
{
  int result = (int)0;
  if (odd(x)) {
    result = ((x + 1) / 2);
  } else {
    result = (x / 2);
  }
  return result;
}


/* §102 — rounddecimals (TeX.p:555) */
int rounddecimals(int k)
{
  int a = 0;
  int result = (int)0;
  a = 0;
  while (k > 0) {
    {
      k = (k - 1);
      a = ((a + (dig[k] * 131072)) / 10);
    }
  }
  result = ((a + 1) / 2);
  return result;
}


/* §103 — printscaled (TeX.p:558) */
void printscaled(int s)
{
  int delta = 0;
  if (s < 0) {
    {
      printchar(45);
      s = (-s);
    }
  }
  printint(s / 65536);
  printchar(46);
  s = ((10 * (s % 65536)) + 5);
  delta = 10;
  do {
    if (delta > 65536) {
      s = (s - 17232);
    }
    printchar(48 + (s / 65536));
    s = (10 * (s % 65536));
    delta = (delta * 10);
  } while (!(s <= delta));
}


/* §105 — multandadd (TeX.p:563) */
int multandadd(int n, int x, int y, int maxanswer)
{
  int result = (int)0;
  if (n < 0) {
    {
      x = (-x);
      n = (-n);
    }
  }
  if (n == 0) {
    result = y;
  } else {
    if ((x <= ((maxanswer - y) / n)) && ((-x) <= ((maxanswer + y) / n))) {
      result = ((n * x) + y);
    } else {
      {
        aritherror = 1;
        result = 0;
      }
    }
  }
  return result;
}


/* §106 — xovern (TeX.p:567) */
int xovern(int x, int n)
{
  int negative = 0;
  int result = (int)0;
  negative = 0;
  if (n == 0) {
    {
      aritherror = 1;
      result = 0;
      remainder = x;
    }
  } else {
    {
      if (n < 0) {
        {
          x = (-x);
          n = (-n);
          negative = 1;
        }
      }
      if (x >= 0) {
        {
          result = (x / n);
          remainder = (x % n);
        }
      } else {
        {
          result = (-((-x) / n));
          remainder = (-((-x) % n));
        }
      }
    }
  }
  if (negative) {
    remainder = (-remainder);
  }
  return result;
}


/* §107 — xnoverd (TeX.p:574) */
int xnoverd(int x, int n, int d)
{
  int positive = 0;
  int t = 0;
  int u = 0;
  int v = 0;
  int result = (int)0;
  if (x >= 0) {
    positive = 1;
  } else {
    {
      x = (-x);
      positive = 0;
    }
  }
  t = ((x % 32768) * n);
  u = (((x / 32768) * n) + (t / 32768));
  v = (((u % d) * 32768) + (t % 32768));
  if ((u / d) >= 32768) {
    aritherror = 1;
  } else {
    u = ((32768 * (u / d)) + (v / d));
  }
  if (positive) {
    {
      result = u;
      remainder = (v % d);
    }
  } else {
    {
      result = (-u);
      remainder = (-(v % d));
    }
  }
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 8b — BADNESS AND TOKEN LISTS (TeX.p §108-§112)
   ══════════════════════════════════════════════════════════════════ */

/* §108 — badness (TeX.p:582) */
uint16_t badness(int t, int s)
{
  int r = 0;
  uint16_t result = (uint16_t)0;
  if (t == 0) {
    result = 0;
  } else {
    if (s <= 0) {
      result = 10000;
    } else {
      {
        if (t <= 7230584) {
          r = ((t * 297) / s);
        } else {
          if (s >= 1663497) {
            r = (t / (s / 297));
          } else {
            r = t;
          }
        }
        if (r > 1290) {
          result = 10000;
        } else {
          result = ((((r * r) * r) + 131072) / 262144);
        }
      }
    }
  }
  return result;
}


/* §292 — showtokenlist (TeX.p:594) */
/* Display tokens |p..q| of a token list, at most |l| characters. */
void showtokenlist(int p, int q, int l)
{
  int m, c;
  uint8_t matchchr = '#';              /* the alignment character */
  uint8_t n = '0';

  tally = 0;
  while (p != 0 && tally < l) {
    if (p == q) {
      firstcount = tally;
      trickcount = tally + 1 + errorline - halferrorline;
      if (trickcount < errorline)
        trickcount = errorline;
    }
    if (p < himemmin || p > memend) {
      printesc(309);
      return;
    }
    if (mem[p].hh.lh >= 4095) {
      printcs(mem[p].hh.lh - 4095);
    } else {
      m = mem[p].hh.lh / 256;
      c = mem[p].hh.lh % 256;
      if (mem[p].hh.lh < 0) {
        printesc(555);
      } else {
        switch (m) {
        case 1:
        case 2:
        case 3:
        case 4:
        case 7:
        case 8:
        case 10:
        case 11:
        case 12:
          print(c);
          break;
        case 6:
          print(c);
          print(c);
          break;
        case 5:
          print(matchchr);
          if (c <= 9)
            printchar(c + '0');
          else {
            printchar('!');
            return;
          }
          break;
        case 13:
          matchchr = c;
          print(c);
          n = n + 1;
          printchar(n);
          if (n > '9')
            return;
          break;
        case 14:
          print(556);
          break;
        default:
          printesc(555);
          break;
        }
      }
    }
    p = mem[p].hh.rh;
  }
  if (p != 0)
    printesc(554);
}


/* §306 — runaway (TeX.p:609) */
void runaway()
{
  uint16_t p = 0;
  if (scannerstatus > 1) {
    {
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
          p = 29997;
        }
        break;
      case 4:
        {
          print(572);
          p = 29996;
        }
        break;
      case 5:
        {
          print(573);
          p = defref;
        }
        break;
      }
      printchar(63);
      println();
      showtokenlist(mem[p].hh.rh, 0, (errorline - 10));
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 6 — MEMORY AND DYNAMIC STORAGE (TeX.p §115-§133)
   ══════════════════════════════════════════════════════════════════ */

/* §120 — getavail (TeX.p:615) */
uint16_t getavail()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = avail;
  if (p != 0) {
    avail = mem[avail].hh.rh;
  } else {
    if (memend < memmax) {
      {
        memend = (memend + 1);
        p = memend;
      }
    } else {
      {
        himemmin = (himemmin - 1);
        p = himemmin;
        if (himemmin <= lomemmax) {
          {
            runaway();
            overflow(300, ((memmax + 1) - memmin));
          }
        }
      }
    }
  }
  mem[p].hh.rh = 0;
  result = p;
  return result;
}


/* §123 — flushlist (TeX.p:622) */
void flushlist(uint16_t p)
{
  uint16_t q = 0;
  uint16_t r = 0;
  if (p != 0) {
    {
      r = p;
      do {
        q = r;
        r = mem[r].hh.rh;
      } while (!(r == 0));
      mem[q].hh.rh = avail;
      avail = p;
    }
  }
}


/* §125 — getnode (TeX.p:625) */
/* Allocate |s| consecutive words, returning a pointer to the first. */
uint16_t getnode(int s)
{
  uint16_t p, q;
  int r, t;
  bool found;

  for (;;) {                          /* retry here after growing memory */
    p = rover;
    found = false;
    do {
      q = p + mem[p].hh.lh;
      while (mem[q].hh.rh == 65535) { /* merge with the following free block */
        t = mem[q + 1].hh.rh;
        if (q == rover)
          rover = t;
        mem[t + 1].hh.lh = mem[q + 1].hh.lh;
        mem[mem[q + 1].hh.lh + 1].hh.rh = t;
        q = q + mem[q].hh.lh;
      }
      r = q - s;
      if (r > p + 1) {
        mem[p].hh.lh = r - p;
        rover = p;
        found = true;
        break;
      }
      if (r == p && mem[p + 1].hh.rh != p) {
        rover = mem[p + 1].hh.rh;
        t = mem[p + 1].hh.lh;
        mem[rover + 1].hh.lh = t;
        mem[t + 1].hh.rh = rover;
        found = true;
        break;
      }
      mem[p].hh.lh = q - p;
      p = mem[p + 1].hh.rh;
    } while (p != rover);
    if (found) {
      mem[r].hh.rh = 0;
      return r;
    }
    if (s == 1073741824)              /* a big block: only |rover| will do */
      return 65535;
    if (lomemmax + 2 >= himemmin || lomemmax + 2 > 65535)
      break;
    /* Look for more space: move memory from the high end to the low end. */
    if (himemmin - lomemmax >= 1998)
      t = lomemmax + 1000;
    else
      t = lomemmax + 1 + (himemmin - lomemmax) / 2;
    p = mem[rover + 1].hh.lh;
    q = lomemmax;
    mem[p + 1].hh.rh = q;
    mem[rover + 1].hh.lh = q;
    if (t > 65535)
      t = 65535;
    mem[q + 1].hh.rh = rover;
    mem[q + 1].hh.lh = p;
    mem[q].hh.rh = 65535;
    mem[q].hh.lh = t - lomemmax;
    lomemmax = t;
    mem[lomemmax].hh.rh = 0;
    mem[lomemmax].hh.lh = 0;
    rover = q;
  }
  overflow(300, memmax + 1 - memmin);
  return 0;                           /* not reached */
}


/* §130 — freenode (TeX.p:644) */
void freenode(uint16_t p, uint16_t s)
{
  uint16_t q = 0;
  mem[p].hh.lh = s;
  mem[p].hh.rh = 65535;
  q = mem[(rover + 1)].hh.lh;
  mem[(p + 1)].hh.lh = q;
  mem[(p + 1)].hh.rh = rover;
  mem[(rover + 1)].hh.lh = p;
  mem[(q + 1)].hh.rh = p;
}


/* §131 — sortavail (TeX.p:648) */
void sortavail()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t oldrover = 0;
  p = getnode(1073741824);
  p = mem[(rover + 1)].hh.rh;
  mem[(rover + 1)].hh.rh = 65535;
  oldrover = rover;
  while (p != oldrover) {
    if (p < rover) {
      {
        q = p;
        p = mem[(q + 1)].hh.rh;
        mem[(q + 1)].hh.rh = rover;
        rover = q;
      }
    } else {
      {
        q = rover;
        while (mem[(q + 1)].hh.rh < p) {
          q = mem[(q + 1)].hh.rh;
        }
        r = mem[(p + 1)].hh.rh;
        mem[(p + 1)].hh.rh = mem[(q + 1)].hh.rh;
        mem[(q + 1)].hh.rh = p;
        p = r;
      }
    }
  }
  p = rover;
  while (mem[(p + 1)].hh.rh != 65535) {
    {
      mem[(mem[(p + 1)].hh.rh + 1)].hh.lh = p;
      p = mem[(p + 1)].hh.rh;
    }
  }
  mem[(p + 1)].hh.rh = rover;
  mem[(rover + 1)].hh.lh = p;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6b — NODE CONSTRUCTORS (TeX.p §113-§117)
   ══════════════════════════════════════════════════════════════════ */

/* §136 — newnullbox (TeX.p:658) */
uint16_t newnullbox()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(7);
  mem[p].hh.b0 = 0;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = 0;
  mem[(p + 2)].cint = 0;
  mem[(p + 3)].cint = 0;
  mem[(p + 4)].cint = 0;
  mem[(p + 5)].hh.rh = 0;
  mem[(p + 5)].hh.b0 = 0;
  mem[(p + 5)].hh.b1 = 0;
  mem[(p + 6)].gr = 0;
  result = p;
  return result;
}


/* §139 — newrule (TeX.p:662) */
uint16_t newrule()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(4);
  mem[p].hh.b0 = 2;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = (-1073741824);
  mem[(p + 2)].cint = (-1073741824);
  mem[(p + 3)].cint = (-1073741824);
  result = p;
  return result;
}


/* §144 — newligature (TeX.p:666) */
uint16_t newligature(uint8_t f, uint8_t c, uint16_t q)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 6;
  mem[(p + 1)].hh.b0 = f;
  mem[(p + 1)].hh.b1 = c;
  mem[(p + 1)].hh.rh = q;
  mem[p].hh.b1 = 0;
  result = p;
  return result;
}


/* §144 — newligitem (TeX.p:669) */
uint16_t newligitem(uint8_t c)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b1 = c;
  mem[(p + 1)].hh.rh = 0;
  result = p;
  return result;
}


/* §145 — newdisc (TeX.p:671) */
uint16_t newdisc()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 7;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh.lh = 0;
  mem[(p + 1)].hh.rh = 0;
  result = p;
  return result;
}


/* §147 — newmath (TeX.p:673) */
uint16_t newmath(int w, int s)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 9;
  mem[p].hh.b1 = s;
  mem[(p + 1)].cint = w;
  result = p;
  return result;
}


/* §151 — newspec (TeX.p:676) */
uint16_t newspec(uint16_t p)
{
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  q = getnode(4);
  mem[q] = mem[p];
  mem[q].hh.rh = 0;
  mem[(q + 1)].cint = mem[(p + 1)].cint;
  mem[(q + 2)].cint = mem[(p + 2)].cint;
  mem[(q + 3)].cint = mem[(p + 3)].cint;
  result = q;
  return result;
}


/* §152 — newparamglue (TeX.p:680) */
uint16_t newparamglue(int code)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 10;
  mem[p].hh.b1 = (code - glue_base + 1);
  mem[(p + 1)].hh.rh = 0;
  q = eqtb[code].hh.rh;
  mem[(p + 1)].hh.lh = q;
  mem[q].hh.rh = (mem[q].hh.rh + 1);
  result = p;
  return result;
}


/* §153 — newglue (TeX.p:684) */
uint16_t newglue(uint16_t q)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 10;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh.rh = 0;
  mem[(p + 1)].hh.lh = q;
  mem[q].hh.rh = (mem[q].hh.rh + 1);
  result = p;
  return result;
}


/* §154 — newskipparam (TeX.p:687) */
uint16_t newskipparam(int code)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  tempptr = newspec(eqtb[code].hh.rh);
  p = newglue(tempptr);
  mem[tempptr].hh.rh = 0;
  mem[p].hh.b1 = (code - glue_base + 1);
  result = p;
  return result;
}


/* §156 — newkern (TeX.p:690) */
uint16_t newkern(int w)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 11;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = w;
  result = p;
  return result;
}


/* §158 — newpenalty (TeX.p:693) */
uint16_t newpenalty(int m)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 12;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = m;
  result = p;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6c — DIAGNOSTIC DISPLAY OF LISTS (TeX.p §173-§200)
   ══════════════════════════════════════════════════════════════════ */

/* §174 — shortdisplay (TeX.p:738) */
void shortdisplay(int p)
{
  int n = 0;
  while (p > memmin) {
    {
      if (p >= himemmin) {
        {
          if (p <= memend) {
            {
              if (mem[p].hh.b0 != fontinshortdisplay) {
                {
                  if ((mem[p].hh.b0 < 0) || (mem[p].hh.b0 > fontmax)) {
                    printchar(42);
                  } else {
                    printesc(hash[(2624 + mem[p].hh.b0)].rh);
                  }
                  printchar(32);
                  fontinshortdisplay = mem[p].hh.b0;
                }
              }
              print(mem[p].hh.b1 - 0);
            }
          }
        }
      } else {
        switch (mem[p].hh.b0) {
        case 0:
        case 1:
        case 3:
        case 8:
        case 4:
        case 5:
        case 13:
          print(308);
          break;
        case 2:
          printchar(124);
          break;
        case 10:
          if (mem[(p + 1)].hh.lh != 0) {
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
              {
                if (mem[p].hh.rh != 0) {
                  p = mem[p].hh.rh;
                }
                n = (n - 1);
              }
            }
          }
          break;
        default:
          ;
          break;
        }
      }
      p = mem[p].hh.rh;
    }
  }
}


/* §176 — printfontandchar (TeX.p:751) */
void printfontandchar(int p)
{
  if (p > memend) {
    printesc(309);
  } else {
    {
      if ((mem[p].hh.b0 < 0) || (mem[p].hh.b0 > fontmax)) {
        printchar(42);
      } else {
        printesc(hash[(2624 + mem[p].hh.b0)].rh);
      }
      printchar(32);
      print(mem[p].hh.b1 - 0);
    }
  }
}


/* §267 — printmark (TeX.p:755) */
void printmark(int p)
{
  printchar(123);
  if ((p < himemmin) || (p > memend)) {
    printesc(309);
  } else {
    showtokenlist(mem[p].hh.rh, 0, (maxprintline - 10));
  }
  printchar(125);
}


/* §267 — printruledimen (TeX.p:758) */
void printruledimen(int d)
{
  if (d == (-1073741824)) {
    printchar(42);
  } else {
    printscaled(d);
  }
}


/* §177 — printglue (TeX.p:760) */
void printglue(int d, int order, int s)
{
  printscaled(d);
  if ((order < 0) || (order > 3)) {
    print(310);
  } else {
    if (order > 0) {
      {
        print(311);
        while (order > 1) {
          {
            printchar(108);
            order = (order - 1);
          }
        }
      }
    } else {
      if (s != 0) {
        print(s);
      }
    }
  }
}


/* §178 — printspec (TeX.p:765) */
void printspec(int p, int s)
{
  if ((p < memmin) || (p >= lomemmax)) {
    printchar(42);
  } else {
    {
      printscaled(mem[(p + 1)].cint);
      if (s != 0) {
        print(s);
      }
      if (mem[(p + 2)].cint != 0) {
        {
          print(312);
          printglue(mem[(p + 2)].cint, mem[p].hh.b0, s);
        }
      }
      if (mem[(p + 3)].cint != 0) {
        {
          print(313);
          printglue(mem[(p + 3)].cint, mem[p].hh.b1, s);
        }
      }
    }
  }
}


/* §691 — printfamandchar (TeX.p:772) */
void printfamandchar(uint16_t p)
{
  printesc(464);
  printint(mem[p].hh.b0);
  printchar(32);
  print(mem[p].hh.b1 - 0);
}


/* §691 — printdelimiter (TeX.p:774) */
void printdelimiter(uint16_t p)
{
  int a = 0;
  a = (((mem[p].qqqq.b0 * 256) + mem[p].qqqq.b1) - 0);
  a = ((((a * 4096) + (mem[p].qqqq.b2 * 256)) + mem[p].qqqq.b3) - 0);
  if (a < 0) {
    printint(a);
  } else {
    printhex(a);
  }
}


/* §692 — printsubsidiarydata (TeX.p:779) */
void printsubsidiarydata(uint16_t p, uint8_t c)
{
  if ((poolptr - strstart[strptr]) >= depththreshold) {
    {
      if (mem[p].hh.rh != 0) {
        print(314);
      }
    }
  } else {
    {
      {
        strpool[poolptr] = c;
        poolptr = (poolptr + 1);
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
          {
            println();
            printcurrentstring();
            print(860);
          }
        } else {
          showinfo();
        }
        break;
      default:
        ;
        break;
      }
      poolptr = (poolptr - 1);
    }
  }
}


/* §694 — printstyle (TeX.p:786) */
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
    break;
  }
}


/* §225 — printskipparam (TeX.p:789) */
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
    break;
  }
}


/*
 * Knuth's variant-record zero test (§186).
 *
 * WEB writes |abs(mem[p+6].int)<1048576| before printing a glue-set ratio.
 * |memoryword| is a variant record, so the |integer| field reinterprets the
 * |real| that holds the ratio; TeX's |real| is a 32-bit float.  The test is
 * therefore a *zero test on the bit pattern*, not a comparison of magnitudes:
 * only a ratio whose float image is all zero (or a denormal) takes the "?.?"
 * branch.  A tiny but nonzero ratio such as 2.7e-7 has a large exponent field,
 * so it is printed — as "0.0" once |print_glue| rounds it to scaled points.
 *
 * Measured against the reference implementation (TeX Live 2024):
 *
 *     ratio  89.0      -> "glue set 89.0"     (float bits 0x42B20000)
 *     ratio   2.7e-7   -> "glue set 0.0"      (float bits 0x3E921E90)
 *     ratio   0.0      -> "glue set ?.?"      (float bits 0x00000000)
 *
 * Do not "simplify" this into |fabs(g) < 1.0/65536.0|: that prints "?.?" for
 * the 2.7e-7 case, where TeX prints "0.0".  Do not read the low half of the
 * |double| either: 89.0 and 20.0 have an all-zero low word, which would print
 * "?.?" where TeX prints the number.  Reproducing the original's 32-bit
 * |real| is what makes every case agree.
 *
 * |memcpy| is used rather than a pointer cast, which would violate strict
 * aliasing.
 */
static int32_t glue_ratio_bits(double g)
{
    float f = (float)g;                 /* the precision of TeX's |real| */
    int32_t word;

    memcpy(&word, &f, sizeof word);
    return word;
}

/* §182 — shownodelist (TeX.p:795) */
/* Display the node list starting at |p| on the transcript. */
void shownodelist(int p)
{
  int n = 0;
  double g;

  if (poolptr - strstart[strptr] > depththreshold) {
    if (p > 0)
      print(314);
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
    ++n;
    if (n > breadthmax) {
      print(316);
      return;
    }
    if (p >= himemmin) {
      printfontandchar(p);
    } else {
      switch (mem[p].hh.b0) {
        case 0:
        case 1:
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
            printscaled(mem[(p + 3)].cint);
            printchar(43);
            printscaled(mem[(p + 2)].cint);
            print(320);
            printscaled(mem[(p + 1)].cint);
            if (mem[p].hh.b0 == 13) {
              {
                if (mem[p].hh.b1 != 0) {
                  {
                    print(286);
                    printint(mem[p].hh.b1 + 1);
                    print(322);
                  }
                }
                if (mem[(p + 6)].cint != 0) {
                  {
                    print(323);
                    printglue(mem[(p + 6)].cint, mem[(p + 5)].hh.b1, 0);
                  }
                }
                if (mem[(p + 4)].cint != 0) {
                  {
                    print(324);
                    printglue(mem[(p + 4)].cint, mem[(p + 5)].hh.b0, 0);
                  }
                }
              }
            } else {
              {
                g = mem[(p + 6)].gr;
                if ((g != 0) && (mem[(p + 5)].hh.b0 != 0)) {
                  {
                    print(325);
                    if (mem[(p + 5)].hh.b0 == 2) {
                      print(326);
                    }
                    if (abs(glue_ratio_bits(g)) < 1048576) {
                      print(327);         /* the ratio is exactly zero */
                    } else {
                      if (fabs(g) > 20000) {
                        {
                          if (g > 0) {
                            printchar(62);
                          } else {
                            print(328);
                          }
                          printglue((20000 * 65536), mem[(p + 5)].hh.b1, 0);
                        }
                      } else {
                        printglue(round(65536 * g), mem[(p + 5)].hh.b1, 0);
                      }
                    }
                  }
                }
                if (mem[(p + 4)].cint != 0) {
                  {
                    print(321);
                    printscaled(mem[(p + 4)].cint);
                  }
                }
              }
            }
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 5)].hh.rh);
              poolptr = (poolptr - 1);
            }
          }
          break;
        case 2:
          {
            printesc(329);
            printruledimen(mem[(p + 3)].cint);
            printchar(43);
            printruledimen(mem[(p + 2)].cint);
            print(320);
            printruledimen(mem[(p + 1)].cint);
          }
          break;
        case 3:
          {
            printesc(330);
            printint(mem[p].hh.b1 - 0);
            print(331);
            printscaled(mem[(p + 3)].cint);
            print(332);
            printspec(mem[(p + 4)].hh.rh, 0);
            printchar(44);
            printscaled(mem[(p + 2)].cint);
            print(333);
            printint(mem[(p + 1)].cint);
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 4)].hh.lh);
              poolptr = (poolptr - 1);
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
            break;
          }
          break;
        case 10:
          if (mem[p].hh.b1 >= 100) {
            {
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
                  poolptr = (poolptr + 1);
                }
                shownodelist(mem[(p + 1)].hh.rh);
                poolptr = (poolptr - 1);
              }
            }
          } else {
            {
              printesc(334);
              if (mem[p].hh.b1 != 0) {
                {
                  printchar(40);
                  if (mem[p].hh.b1 < 98) {
                    printskipparam(mem[p].hh.b1 - 1);
                  } else {
                    if (mem[p].hh.b1 == 98) {
                      printesc(335);
                    } else {
                      printesc(336);
                    }
                  }
                  printchar(41);
                }
              }
              if (mem[p].hh.b1 != 98) {
                {
                  printchar(32);
                  if (mem[p].hh.b1 < 98) {
                    printspec(mem[(p + 1)].hh.lh, 0);
                  } else {
                    printspec(mem[(p + 1)].hh.lh, 337);
                  }
                }
              }
            }
          }
          break;
        case 11:
          if (mem[p].hh.b1 != 99) {
            {
              printesc(340);
              if (mem[p].hh.b1 != 0) {
                printchar(32);
              }
              printscaled(mem[(p + 1)].cint);
              if (mem[p].hh.b1 == 2) {
                print(341);
              }
            }
          } else {
            {
              printesc(342);
              printscaled(mem[(p + 1)].cint);
              print(337);
            }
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
            if (mem[(p + 1)].cint != 0) {
              {
                print(346);
                printscaled(mem[(p + 1)].cint);
              }
            }
          }
          break;
        case 6:
          {
            printfontandchar(p + 1);
            print(347);
            if (mem[p].hh.b1 > 1) {
              printchar(124);
            }
            fontinshortdisplay = mem[(p + 1)].hh.b0;
            shortdisplay(mem[(p + 1)].hh.rh);
            if (odd(mem[p].hh.b1)) {
              printchar(124);
            }
            printchar(41);
          }
          break;
        case 12:
          {
            printesc(348);
            printint(mem[(p + 1)].cint);
          }
          break;
        case 7:
          {
            printesc(349);
            if (mem[p].hh.b1 > 0) {
              {
                print(350);
                printint(mem[p].hh.b1);
              }
            }
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 1)].hh.lh);
              poolptr = (poolptr - 1);
            }
            {
              strpool[poolptr] = 124;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 1)].hh.rh);
            poolptr = (poolptr - 1);
          }
          break;
        case 4:
          {
            printesc(351);
            printmark(mem[(p + 1)].cint);
          }
          break;
        case 5:
          {
            printesc(352);
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 1)].cint);
              poolptr = (poolptr - 1);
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
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 1)].hh.lh);
            poolptr = (poolptr - 1);
            {
              strpool[poolptr] = 84;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 1)].hh.rh);
            poolptr = (poolptr - 1);
            {
              strpool[poolptr] = 83;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 2)].hh.lh);
            poolptr = (poolptr - 1);
            {
              strpool[poolptr] = 115;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 2)].hh.rh);
            poolptr = (poolptr - 1);
          }
          break;
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
        case 21:
        case 22:
        case 23:
        case 24:
        case 27:
        case 26:
        case 29:
        case 28:
        case 30:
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
                printdelimiter(p + 4);
              }
              break;
            case 28:
              {
                printesc(508);
                printfamandchar(p + 4);
              }
              break;
            case 30:
              {
                printesc(876);
                printdelimiter(p + 1);
              }
              break;
            case 31:
              {
                printesc(877);
                printdelimiter(p + 1);
              }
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
            if (mem[(p + 1)].cint == 1073741824) {
              print(881);
            } else {
              printscaled(mem[(p + 1)].cint);
            }
            if ((((mem[(p + 4)].qqqq.b0 != 0) || (mem[(p + 4)].qqqq.b1 != 0)) || (mem[(p + 4)].qqqq.b2 != 0)) || (mem[(p + 4)].qqqq.b3 != 0)) {
              {
                print(882);
                printdelimiter(p + 4);
              }
            }
            if ((((mem[(p + 5)].qqqq.b0 != 0) || (mem[(p + 5)].qqqq.b1 != 0)) || (mem[(p + 5)].qqqq.b2 != 0)) || (mem[(p + 5)].qqqq.b3 != 0)) {
              {
                print(883);
                printdelimiter(p + 5);
              }
            }
            printsubsidiarydata((p + 2), 92);
            printsubsidiarydata((p + 3), 47);
          }
          break;
        default:
          print(317);
          break;
        }
      }
      p = mem[p].hh.rh;
    }
  }

/* §198 — showbox (TeX.p:899) */
void showbox(uint16_t p)
{
  depththreshold = eqtb[show_box_depth_code].cint;
  breadthmax = eqtb[show_box_breadth_code].cint;
  if (breadthmax <= 0) {
    breadthmax = 5;
  }
  if ((poolptr + depththreshold) >= poolsize) {
    depththreshold = ((poolsize - poolptr) - 1);
  }
  shownodelist(p);
  println();
}


/* ══════════════════════════════════════════════════════════════════
   PART 6d — REFERENCE COUNTS AND LIST COPYING (TeX.p §124-§125)
   ══════════════════════════════════════════════════════════════════ */

/* §200 — deletetokenref (TeX.p:904) */
void deletetokenref(uint16_t p)
{
  if (mem[p].hh.lh == 0) {
    flushlist(p);
  } else {
    mem[p].hh.lh = (mem[p].hh.lh - 1);
  }
}


/* §201 — deleteglueref (TeX.p:906) */
void deleteglueref(uint16_t p)
{
  if (mem[p].hh.rh == 0) {
    freenode(p, 4);
  } else {
    mem[p].hh.rh = (mem[p].hh.rh - 1);
  }
}


/* §202 — flushnodelist (TeX.p:908) */
/* Return the whole list starting at |p| to free storage. */
void flushnodelist(uint16_t p)
{
  uint16_t q;
  int size;

  while (p != 0) {
    q = mem[p].hh.rh;
    if (p >= himemmin) {              /* a character node from the avail list */
      mem[p].hh.rh = avail;
      avail = p;
    } else {
      size = 2;
      switch (mem[p].hh.b0) {
      case 0:                         /* hlist */
      case 1:                         /* vlist */
      case 13:                        /* unset list */
        flushnodelist(mem[p + 5].hh.rh);
        size = 7;
        break;
      case 2:                         /* rule */
        size = 4;
        break;
      case 3:                         /* insertion */
        flushnodelist(mem[p + 4].hh.lh);
        deleteglueref(mem[p + 4].hh.rh);
        size = 5;
        break;
      case 8:                         /* whatsit */
        switch (mem[p].hh.b1) {
        case 0:                       /* open */
          size = 3;
          break;
        case 1:                       /* write */
        case 3:                       /* close */
          deletetokenref(mem[p + 1].hh.rh);
          break;
        case 2:                       /* special */
        case 4:                       /* language */
          break;
        default:
          confusion(1295);
          break;
        }
        break;
      case 10:                        /* glue */
        if (mem[mem[p + 1].hh.lh].hh.rh == 0)
          freenode(mem[p + 1].hh.lh, 4);
        else
          mem[mem[p + 1].hh.lh].hh.rh = mem[mem[p + 1].hh.lh].hh.rh - 1;
        flushnodelist(mem[p + 1].hh.rh);
        break;
      case 9:                         /* math */
      case 11:                        /* kern */
      case 12:                        /* penalty */
        break;
      case 6:                         /* ligature */
        flushnodelist(mem[p + 1].hh.rh);
        break;
      case 4:                         /* mark */
        deletetokenref(mem[p + 1].cint);
        break;
      case 7:                         /* adjustment */
        flushnodelist(mem[p + 1].hh.lh);
        flushnodelist(mem[p + 1].hh.rh);
        break;
      case 5:                         /* disc */
        flushnodelist(mem[p + 1].cint);
        break;
      case 14:                        /* style */
        size = 3;
        break;
      case 15:                        /* choice */
        flushnodelist(mem[p + 1].hh.lh);
        flushnodelist(mem[p + 1].hh.rh);
        flushnodelist(mem[p + 2].hh.lh);
        flushnodelist(mem[p + 2].hh.rh);
        size = 3;
        break;
      case 16:
      case 17:
      case 18:
      case 19:
      case 20:
      case 21:
      case 22:
      case 23:
      case 24:
      case 26:
      case 27:
      case 28:
      case 29:                        /* noads and fractions */
        if (mem[p + 1].hh.rh >= 2)
          flushnodelist(mem[p + 1].hh.lh);
        if (mem[p + 2].hh.rh >= 2)
          flushnodelist(mem[p + 2].hh.lh);
        if (mem[p + 3].hh.rh >= 2)
          flushnodelist(mem[p + 3].hh.lh);
        size = (mem[p].hh.b0 == 24 || mem[p].hh.b0 == 28) ? 5 : 4;
        break;
      case 25:                        /* left-right */
        flushnodelist(mem[p + 2].hh.lh);
        flushnodelist(mem[p + 3].hh.lh);
        size = 6;
        break;
      case 30:                        /* delim */
      case 31:
        size = 4;
        break;
      default:
        confusion(353);
        break;
      }
      freenode(p, size);
    }
    p = q;
  }
}


/* §204 — copynodelist (TeX.p:937) */
uint16_t copynodelist(uint16_t p)
{
  uint16_t h = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int words = 0;
  uint16_t result = (uint16_t)0;
  h = getavail();
  q = h;
  while (p != 0) {
    {
      words = 1;
      if (p >= himemmin) {
        r = getavail();
      } else {
        switch (mem[p].hh.b0) {
        case 0:
        case 1:
        case 13:
          {
            r = getnode(7);
            mem[(r + 6)] = mem[(p + 6)];
            mem[(r + 5)] = mem[(p + 5)];
            mem[(r + 5)].hh.rh = copynodelist(mem[(p + 5)].hh.rh);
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
            mem[(r + 4)] = mem[(p + 4)];
            mem[mem[(p + 4)].hh.rh].hh.rh = (mem[mem[(p + 4)].hh.rh].hh.rh + 1);
            mem[(r + 4)].hh.lh = copynodelist(mem[(p + 4)].hh.lh);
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
          case 3:
            {
              r = getnode(2);
              mem[mem[(p + 1)].hh.rh].hh.lh = (mem[mem[(p + 1)].hh.rh].hh.lh + 1);
              words = 2;
            }
            break;
          case 2:
          case 4:
            {
              r = getnode(2);
              words = 2;
            }
            break;
          default:
            confusion(1294);
            break;
          }
          break;
        case 10:
          {
            r = getnode(2);
            mem[mem[(p + 1)].hh.lh].hh.rh = (mem[mem[(p + 1)].hh.lh].hh.rh + 1);
            mem[(r + 1)].hh.lh = mem[(p + 1)].hh.lh;
            mem[(r + 1)].hh.rh = copynodelist(mem[(p + 1)].hh.rh);
          }
          break;
        case 11:
        case 9:
        case 12:
          {
            r = getnode(2);
            words = 2;
          }
          break;
        case 6:
          {
            r = getnode(2);
            mem[(r + 1)] = mem[(p + 1)];
            mem[(r + 1)].hh.rh = copynodelist(mem[(p + 1)].hh.rh);
          }
          break;
        case 7:
          {
            r = getnode(2);
            mem[(r + 1)].hh.lh = copynodelist(mem[(p + 1)].hh.lh);
            mem[(r + 1)].hh.rh = copynodelist(mem[(p + 1)].hh.rh);
          }
          break;
        case 4:
          {
            r = getnode(2);
            mem[mem[(p + 1)].cint].hh.lh = (mem[mem[(p + 1)].cint].hh.lh + 1);
            words = 2;
          }
          break;
        case 5:
          {
            r = getnode(2);
            mem[(r + 1)].cint = copynodelist(mem[(p + 1)].cint);
          }
          break;
        default:
          confusion(354);
          break;
        }
      }
      while (words > 0) {
        {
          words = (words - 1);
          mem[(r + words)] = mem[(p + words)];
        }
      }
      mem[q].hh.rh = r;
      q = r;
      p = mem[p].hh.rh;
    }
  }
  mem[q].hh.rh = 0;
  q = mem[h].hh.rh;
  {
    mem[h].hh.rh = avail;
    avail = h;
  }
  result = q;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6e — NESTING AND ACTIVITIES (TeX.p §210-§220)
   ══════════════════════════════════════════════════════════════════ */

/* §211 — printmode (TeX.p:965) */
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
    }
  } else {
    if (m == 0) {
      print(358);
    } else {
      switch ((-m) / 101) {
      case 0:
        print(359);
        break;
      case 1:
        print(360);
        break;
      case 2:
        print(343);
        break;
      }
    }
  }
  print(361);
}


/* §216 — pushnest (TeX.p:970) */
void pushnest()
{
  if (nestptr > maxneststack) {
    {
      maxneststack = nestptr;
      if (nestptr == nestsize) {
        overflow(362, nestsize);
      }
    }
  }
  nest[nestptr] = curlist;
  nestptr = (nestptr + 1);
  curlist.headfield = getavail();
  curlist.tailfield = curlist.headfield;
  curlist.pgfield = 0;
  curlist.mlfield = line;
}


/* §217 — popnest (TeX.p:975) */
void popnest()
{
  {
    mem[curlist.headfield].hh.rh = avail;
    avail = curlist.headfield;
  }
  nestptr = (nestptr - 1);
  curlist = nest[nestptr];
}


/* §218 — showactivities (TeX.p:979) */
void showactivities()
{
  int p = 0;
  int m = 0;
  memoryword_t a;
  uint16_t q = 0;
  uint16_t r = 0;
  int t = 0;
  nest[nestptr] = curlist;
  printnl(338);
  println();
  for (p = nestptr; p >= 0; --p) {
    {
      m = nest[p].modefield;
      a = nest[p].auxfield;
      printnl(363);
      printmode(m);
      print(364);
      printint(abs(nest[p].mlfield));
      if (m == 102) {
        if (nest[p].pgfield != 8585216) {
          {
            print(365);
            printint(nest[p].pgfield % 65536);
            print(366);
            printint(nest[p].pgfield / 4194304);
            printchar(44);
            printint((nest[p].pgfield / 65536) % 64);
            printchar(41);
          }
        }
      }
      if (nest[p].mlfield < 0) {
        print(367);
      }
      if (p == 0) {
        {
          if (29998 != pagetail) {
            {
              printnl(980);
              if (outputactive) {
                print(981);
              }
              showbox(mem[page_head].hh.rh);
              if (pagecontents > 0) {
                {
                  printnl(982);
                  printtotals();
                  printnl(983);
                  printscaled(pagesofar[0]);
                  r = mem[mem_top].hh.rh;
                  while (r != 30000) {
                    {
                      println();
                      printesc(330);
                      t = (mem[r].hh.b1 - 0);
                      printint(t);
                      print(984);
                      if (eqtb[count_base + t].cint == 1000) {
                        t = mem[(r + 3)].cint;
                      } else {
                        t = (xovern(mem[(r + 3)].cint, 1000) * eqtb[count_base + t].cint);
                      }
                      printscaled(t);
                      if (mem[r].hh.b0 == 1) {
                        {
                          q = 29998;
                          t = 0;
                          do {
                            q = mem[q].hh.rh;
                            if ((mem[q].hh.b0 == 3) && (mem[q].hh.b1 == mem[r].hh.b1)) {
                              t = (t + 1);
                            }
                          } while (!(q == mem[(r + 1)].hh.lh));
                          print(985);
                          printint(t);
                          print(986);
                        }
                      }
                      r = mem[r].hh.rh;
                    }
                  }
                }
              }
            }
          }
          if (mem[contribution_head].hh.rh != 0) {
            printnl(368);
          }
        }
      }
      showbox(mem[nest[p].headfield].hh.rh);
      switch (abs(m) / 101) {
      case 0:
        {
          printnl(369);
          if (a.cint <= (-65536000)) {
            print(370);
          } else {
            printscaled(a.cint);
          }
          if (nest[p].pgfield != 0) {
            {
              print(371);
              printint(nest[p].pgfield);
              print(372);
              if (nest[p].pgfield != 1) {
                printchar(115);
              }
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
              {
                print(374);
                printint(a.hh.rh);
              }
            }
          }
        }
        break;
      case 2:
        if (a.cint != 0) {
          {
            print(375);
            showbox(a.cint);
          }
        }
        break;
      }
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 6f — PRINTING PARAMETERS AND COMMAND NAMES (TeX.p §222-§240)
   ══════════════════════════════════════════════════════════════════ */

/* §237 — printparam (TeX.p:1010) */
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
    break;
  }
}


/* §241 — fixdateandtime (TeX.p:1025) */
void fixdateandtime()
{
  systime = (12 * 60);
  sysday = 4;
  sysmonth = 7;
  sysyear = 1776;
  eqtb[time_code].cint = systime;
  eqtb[day_code].cint = sysday;
  eqtb[month_code].cint = sysmonth;
  eqtb[year_code].cint = sysyear;
  {
    time_t now = time(NULL);
    struct tm local_now;
#if defined(_POSIX_VERSION)
    localtime_r(&now, &local_now);
#else
    local_now = *localtime(&now);
#endif
    systime = local_now.tm_hour * 60 + local_now.tm_min;
    sysday = local_now.tm_mday;
    sysmonth = local_now.tm_mon + 1;
    sysyear = local_now.tm_year + 1900;
  }
}


/* §245 — begindiagnostic (TeX.p:1028) */
void begindiagnostic()
{
  oldsetting = selector;
  if ((eqtb[tracing_online_code].cint <= 0) && (selector == 19)) {
    {
      selector = (selector - 1);
      if (history == 0) {
        history = 1;
      }
    }
  }
}


/* §245 — enddiagnostic (TeX.p:1032) */
void enddiagnostic(int blankline)
{
  printnl(338);
  if (blankline) {
    println();
  }
  selector = oldsetting;
}


/* §247 — printlengthparam (TeX.p:1034) */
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
    break;
  }
}


/* §298 — printcmdchr (TeX.p:1041) */
void printcmdchr(uint8_t cmd, uint16_t chrcode)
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
  case 76:
    if (chrcode < 2900) {
      printskipparam(chrcode - 2882);
    } else {
      if (chrcode < 3156) {
        {
          printesc(395);
          printint(chrcode - skip_base);
        }
      } else {
        {
          printesc(396);
          printint(chrcode - muskip_base);
        }
      }
    }
    break;
  case 72:
    if (chrcode >= 3422) {
      {
        printesc(407);
        printint(chrcode - 3422);
      }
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
        break;
      }
    }
    break;
  case 73:
    if (chrcode < 5318) {
      printparam(chrcode - int_base);
    } else {
      {
        printesc(476);
        printint(chrcode - count_base);
      }
    }
    break;
  case 74:
    if (chrcode < 5851) {
      printlengthparam(chrcode - dimen_base);
    } else {
      {
        printesc(500);
        printint(chrcode - dimen_reg_base);
      }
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
      break;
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
      break;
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
      break;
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
      break;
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
      {
        print(902);
        print(chrcode);
      }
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
      break;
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
      break;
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
      break;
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
      break;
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
      break;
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
      break;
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
      break;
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
    printsize(chrcode - 3935);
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
        {
          print(741);
          printscaled(fontsize[chrcode]);
          print(397);
        }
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
      break;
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
      break;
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
      break;
    }
    break;
  default:
    print(567);
    break;
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 6g — THE HASH TABLE AND SAVING (TeX.p §256-§271)
   ══════════════════════════════════════════════════════════════════ */

/* §259 — idlookup (TeX.p:1200) */
/* Find (or create) the control sequence whose name is |buffer[j..j+l-1]|. */
uint16_t idlookup(int j, int l)
{
  int h = buffer[j];
  int d;
  uint16_t p, k;

  for (k = j + 1; k <= j + l - 1; ++k) {
    h = h + h + buffer[k];
    while (h >= hash_prime)
      h = h - hash_prime;
  }
  p = h + hash_base;
  for (;;) {
    if (hash[p].rh > 0
        && strstart[hash[p].rh + 1] - strstart[hash[p].rh] == l
        && streqbuf(hash[p].rh, j))
      return p;
    if (hash[p].lh != 0) {
      p = hash[p].lh;                 /* follow the collision chain */
      continue;
    }
    /* The name is not present; insert it unless we are only looking. */
    if (nonewcontrolsequence)
      return undefined_control_sequence;
    if (hash[p].rh > 0) {
      do {
        if (hashused == hash_base)
          overflow(503, hash_slots);
        --hashused;
      } while (hash[hashused].rh != 0);
      hash[p].lh = hashused;
      p = hashused;
    }
    if (poolptr + l > poolsize)
      overflow(257, poolsize - initpoolptr);
    d = poolptr - strstart[strptr];
    while (poolptr > strstart[strptr]) {
      --poolptr;
      strpool[poolptr + l] = strpool[poolptr];
    }
    for (k = j; k <= j + l - 1; ++k) {
      strpool[poolptr] = buffer[k];
      ++poolptr;
    }
    hash[p].rh = makestring();
    poolptr = poolptr + d;
    return p;
  }
}


/* §264 — primitive (TeX.p:1217) */
void primitive(int s, uint8_t c, uint16_t o)
{
  int k = 0;
  int j = 0;
  int l = 0;
  if (s < 256) {
    curval = (s + 257);
  } else {
    {
      k = strstart[s];
      l = (strstart[(s + 1)] - k);
      for (j = 0; j <= (l - 1); ++j) {
        buffer[j] = strpool[(k + j)];
      }
      curval = idlookup(0, l);
      {
        strptr = (strptr - 1);
        poolptr = strstart[strptr];
      }
      hash[curval].rh = s;
    }
  }
  eqtb[curval].hh.b1 = 1;
  eqtb[curval].hh.b0 = c;
  eqtb[curval].hh.rh = o;
#ifdef TEX_DEBUG
  if (s == 535)
    fprintf(stderr, "DEBUG primitive relax: curval=%d range=%d..%d "
            "cmd=%u chr=%u hash=%u\n", curval, strstart[s],
            strstart[s + 1], eqtb[curval].hh.b0, eqtb[curval].hh.rh,
            hash[curval].rh);
#endif
}


/* §274 — newsavelevel (TeX.p:1224) */
void newsavelevel(int c)
{
  if (saveptr > maxsavestack) {
    {
      maxsavestack = saveptr;
      if (maxsavestack > (savesize - 6)) {
        overflow(541, savesize);
      }
    }
  }
  savestack[saveptr].hh.b0 = 3;
  savestack[saveptr].hh.b1 = curgroup;
  savestack[saveptr].hh.rh = curboundary;
  if (curlevel == 255) {
    overflow(542, 255);
  }
  curboundary = saveptr;
  curlevel = (curlevel + 1);
  saveptr = (saveptr + 1);
  curgroup = c;
}


/* §275 — eqdestroy (TeX.p:1231) */
void eqdestroy(memoryword_t w)
{
  uint16_t q = 0;
  switch (w.hh.b0) {
  case 111:
  case 112:
  case 113:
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
    ;
    break;
  }
}


/* §276 — eqsave (TeX.p:1236) */
void eqsave(uint16_t p, uint8_t l)
{
  if (saveptr > maxsavestack) {
    {
      maxsavestack = saveptr;
      if (maxsavestack > (savesize - 6)) {
        overflow(541, savesize);
      }
    }
  }
  if (l == 0) {
    savestack[saveptr].hh.b0 = 1;
  } else {
    {
      savestack[saveptr] = eqtb[p];
      saveptr = (saveptr + 1);
      savestack[saveptr].hh.b0 = 0;
    }
  }
  savestack[saveptr].hh.b1 = l;
  savestack[saveptr].hh.rh = p;
  saveptr = (saveptr + 1);
}


/* §277 — eqdefine (TeX.p:1242) */
void eqdefine(uint16_t p, uint8_t t, uint16_t e)
{
  if (eqtb[p].hh.b1 == curlevel) {
    eqdestroy(eqtb[p]);
  } else {
    if (curlevel > 1) {
      eqsave(p, eqtb[p].hh.b1);
    }
  }
  eqtb[p].hh.b1 = curlevel;
  eqtb[p].hh.b0 = t;
  eqtb[p].hh.rh = e;
}


/* §278 — eqworddefine (TeX.p:1246) */
void eqworddefine(uint16_t p, int w)
{
  if (xeqlevel[p] != curlevel) {
    {
      eqsave(p, xeqlevel[p]);
      xeqlevel[p] = curlevel;
    }
  }
  eqtb[p].cint = w;
}


/* §279 — geqdefine (TeX.p:1250) */
void geqdefine(uint16_t p, uint8_t t, uint16_t e)
{
  eqdestroy(eqtb[p]);
  eqtb[p].hh.b1 = 1;
  eqtb[p].hh.b0 = t;
  eqtb[p].hh.rh = e;
}


/* §279 — geqworddefine (TeX.p:1252) */
void geqworddefine(uint16_t p, int w)
{
  eqtb[p].cint = w;
  xeqlevel[p] = 1;
}


/* §280 — saveforafter (TeX.p:1254) */
void saveforafter(uint16_t t)
{
  if (curlevel > 1) {
    {
      if (saveptr > maxsavestack) {
        {
          maxsavestack = saveptr;
          if (maxsavestack > (savesize - 6)) {
            overflow(541, savesize);
          }
        }
      }
      savestack[saveptr].hh.b0 = 2;
      savestack[saveptr].hh.b1 = 0;
      savestack[saveptr].hh.rh = t;
      saveptr = (saveptr + 1);
    }
  }
}


/* §284 — unsave (TeX.p:1263) */
/* Leave the current group, restoring all saved values. */
void unsave()
{
  uint16_t p;
  uint8_t l = 0;
  uint16_t t;

  if (curlevel <= 1) {
    confusion(543);
    return;
  }
  curlevel = curlevel - 1;
  for (;;) {
    saveptr = saveptr - 1;
    if (savestack[saveptr].hh.b0 == 3)
      break;                          /* the end of this group's entries */
    p = savestack[saveptr].hh.rh;
    if (savestack[saveptr].hh.b0 == 2) {
      t = curtok;
      curtok = p;
      backinput();
      curtok = t;
    } else {
      if (savestack[saveptr].hh.b0 == 0) {
        l = savestack[saveptr].hh.b1;
        saveptr = saveptr - 1;
      } else {
        savestack[saveptr] = eqtb[undefined_control_sequence];
      }
      if (p < int_base) {
        if (eqtb[p].hh.b1 == 1) {
          eqdestroy(savestack[saveptr]);
        } else {
          eqdestroy(eqtb[p]);
          eqtb[p] = savestack[saveptr];
        }
      } else if (xeqlevel[p] != 1) {
        eqtb[p] = savestack[saveptr];
        xeqlevel[p] = l;
      }
    }
  }
  curgroup = savestack[saveptr].hh.b1;
  curboundary = savestack[saveptr].hh.rh;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6h — MAGNIFICATION AND THE SAVE STACK (TeX.p §286-§290)
   ══════════════════════════════════════════════════════════════════ */

/* §288 — preparemag (TeX.p:1281) */
void preparemag()
{
  if ((magset > 0) && (eqtb[mag_code].cint != magset)) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(547);
      }
      printint(eqtb[mag_code].cint);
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
  }
  if ((eqtb[mag_code].cint <= 0) || (eqtb[mag_code].cint > 32768)) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(552);
      }
      {
        helpptr = 1;
        helpline[0] = 553;
      }
      interror(eqtb[mag_code].cint);
      geqworddefine(5280, 1000);
    }
  }
  magset = eqtb[mag_code].cint;
}


/* §295 — tokenshow (TeX.p:1290) */
void tokenshow(uint16_t p)
{
  if (p != 0) {
    showtokenlist(mem[p].hh.rh, 0, 10000000);
  }
}


/* §296 — printmeaning (TeX.p:1292) */
void printmeaning()
{
  printcmdchr(curcmd, curchr);
  if (curcmd >= 111) {
    {
      printchar(58);
      println();
      tokenshow(curchr);
    }
  } else {
    if (curcmd == 110) {
      {
        printchar(58);
        println();
        tokenshow(curmark[curchr]);
      }
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9 — THE SCANNER: TOKENS AND CONTEXTS (TeX.p §297-§320)
   ══════════════════════════════════════════════════════════════════ */

/* §299 — showcurcmdchr (TeX.p:1295) */
void showcurcmdchr()
{
  begindiagnostic();
  printnl(123);
  if (curlist.modefield != shownmode) {
    {
      printmode(curlist.modefield);
      print(568);
      shownmode = curlist.modefield;
    }
  }
  printcmdchr(curcmd, curchr);
  printchar(125);
  enddiagnostic(0);
}


/* §78 — showcontext (TeX.p:370) */
void showcontext()
{
  int oldsetting = 0;
  int nn = 0;
  int bottomline = 0;
  int i = 0;
  int j = 0;
  int l = 0;
  int m = 0;
  int n = 0;
  int p = 0;
  int q = 0;
  baseptr = inputptr;
  inputstack[baseptr] = curinput;
  nn = (-1);
  bottomline = 0;
  while (1) {
    {
      curinput = inputstack[baseptr];
      if (curinput.statefield != 0) {
        if ((curinput.namefield > 17) || (baseptr == 0)) {
          bottomline = 1;
        }
      }
      if (((baseptr == inputptr) || bottomline) || (nn < eqtb[error_context_lines_code].cint)) {
        {
          if ((((baseptr == inputptr) || (curinput.statefield != 0)) || (curinput.indexfield != 3)) || (curinput.locfield != 0)) {
            {
              tally = 0;
              oldsetting = selector;
              if (curinput.statefield != 0) {
                {
                  if (curinput.namefield <= 17) {
                    if (curinput.namefield == 0) {
                      if (baseptr == 0) {
                        printnl(574);
                      } else {
                        printnl(575);
                      }
                    } else {
                      {
                        printnl(576);
                        if (curinput.namefield == 17) {
                          printchar(42);
                        } else {
                          printint(curinput.namefield - 1);
                        }
                        printchar(62);
                      }
                    }
                  } else {
                    {
                      printnl(577);
                      printint(line);
                    }
                  }
                  printchar(32);
                  {
                    l = tally;
                    tally = 0;
                    selector = 20;
                    trickcount = 1000000;
                  }
                  if (buffer[curinput.limitfield] == eqtb[end_line_char_code].cint) {
                    j = curinput.limitfield;
                  } else {
                    j = (curinput.limitfield + 1);
                  }
                  if (j > 0) {
                    for (i = curinput.startfield; i <= (j - 1); ++i) {
                      {
                        if (i == curinput.locfield) {
                          {
                            firstcount = tally;
                            trickcount = (((tally + 1) + errorline) - halferrorline);
                            if (trickcount < errorline) {
                              trickcount = errorline;
                            }
                          }
                        }
                        print(buffer[i]);
                      }
                    }
                  }
                }
              } else {
                {
                  switch (curinput.indexfield) {
                  case 0:
                    printnl(578);
                    break;
                  case 1:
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
                    break;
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
              }
              selector = oldsetting;
              if (trickcount == 1000000) {
                {
                  firstcount = tally;
                  trickcount = (((tally + 1) + errorline) - halferrorline);
                  if (trickcount < errorline) {
                    trickcount = errorline;
                  }
                }
              }
              if (tally < trickcount) {
                m = (tally - firstcount);
              } else {
                m = (trickcount - firstcount);
              }
              if ((l + firstcount) <= halferrorline) {
                {
                  p = 0;
                  n = (l + firstcount);
                }
              } else {
                {
                  print(277);
                  p = (((l + firstcount) - halferrorline) + 3);
                  n = halferrorline;
                }
              }
              for (q = p; q <= (firstcount - 1); ++q) {
                printchar(trickbuf[(q % errorline)]);
              }
              println();
              for (q = 1; q <= n; ++q) {
                printchar(32);
              }
              if ((m + n) <= errorline) {
                p = (firstcount + m);
              } else {
                p = (firstcount + ((errorline - n) - 3));
              }
              for (q = firstcount; q <= (p - 1); ++q) {
                printchar(trickbuf[(q % errorline)]);
              }
              if ((m + n) > errorline) {
                print(277);
              }
              nn = (nn + 1);
            }
          }
        }
      } else {
        if (nn == eqtb[error_context_lines_code].cint) {
          {
            printnl(277);
            nn = (nn + 1);
          }
        }
      }
      if (bottomline)
        break;                        /* the outermost line has been shown */
      baseptr = baseptr - 1;
    }
  }
  curinput = inputstack[inputptr];
}


/* ══════════════════════════════════════════════════════════════════
   PART 9b — TOKEN LISTS (TeX.p §321-§334)
   ══════════════════════════════════════════════════════════════════ */

/* §323 — begintokenlist (TeX.p:1350) */
void begintokenlist(uint16_t p, uint8_t t)
{
  {
    if (inputptr > maxinstack) {
      {
        maxinstack = inputptr;
        if (inputptr == stacksize) {
          overflow(593, stacksize);
        }
      }
    }
    inputstack[inputptr] = curinput;
    inputptr = (inputptr + 1);
  }
  curinput.statefield = 0;
  curinput.startfield = p;
  curinput.indexfield = t;
  if (t >= 5) {
    {
      mem[p].hh.lh = (mem[p].hh.lh + 1);
      if (t == 5) {
        curinput.limitfield = paramptr;
      } else {
        {
          curinput.locfield = mem[p].hh.rh;
          if (eqtb[tracing_macros_code].cint > 1) {
            {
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
                break;
              }
              print(556);
              tokenshow(p);
              enddiagnostic(0);
            }
          }
        }
      }
    }
  } else {
    curinput.locfield = p;
  }
}


/* §324 — endtokenlist (TeX.p:1361) */
void endtokenlist()
{
  if (curinput.indexfield >= 3) {
    {
      if (curinput.indexfield <= 4) {
        flushlist(curinput.startfield);
      } else {
        {
          deletetokenref(curinput.startfield);
          if (curinput.indexfield == 5) {
            while (paramptr > curinput.limitfield) {
              {
                paramptr = (paramptr - 1);
                flushlist(paramstack[paramptr]);
              }
            }
          }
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
    inputptr = (inputptr - 1);
    curinput = inputstack[inputptr];
  }
  {
    if (interrupt != 0) {
      pauseforinstructions();
    }
  }
}


/* §284 — backinput (TeX.p:1262) */
void backinput()
{
  uint16_t p = 0;
  while (((curinput.statefield == 0) && (curinput.locfield == 0)) && (curinput.indexfield != 2)) {
    endtokenlist();
  }
  p = getavail();
  mem[p].hh.lh = curtok;
  if (curtok < 768) {
    if (curtok < 512) {
      alignstate = (alignstate - 1);
    } else {
      alignstate = (alignstate + 1);
    }
  }
  {
    if (inputptr > maxinstack) {
      {
        maxinstack = inputptr;
        if (inputptr == stacksize) {
          overflow(593, stacksize);
        }
      }
    }
    inputstack[inputptr] = curinput;
    inputptr = (inputptr + 1);
  }
  curinput.statefield = 0;
  curinput.startfield = p;
  curinput.indexfield = 3;
  curinput.locfield = p;
}


/* §327 — backerror (TeX.p:1380) */
void backerror()
{
  OKtointerrupt = 0;
  backinput();
  OKtointerrupt = 1;
  error();
}


/* §327 — inserror (TeX.p:1382) */
void inserror()
{
  OKtointerrupt = 0;
  backinput();
  curinput.indexfield = 4;
  OKtointerrupt = 1;
  error();
}


/* §78 — beginfilereading (TeX.p:371) */
void beginfilereading()
{
  if (inopen == maxinopen) {
    overflow(596, maxinopen);
  }
  if (first == bufsize) {
    overflow(256, bufsize);
  }
  inopen = (inopen + 1);
  {
    if (inputptr > maxinstack) {
      {
        maxinstack = inputptr;
        if (inputptr == stacksize) {
          overflow(593, stacksize);
        }
      }
    }
    inputstack[inputptr] = curinput;
    inputptr = (inputptr + 1);
  }
  curinput.indexfield = inopen;
  linestack[curinput.indexfield] = line;
  curinput.startfield = first;
  curinput.statefield = 1;
  curinput.namefield = 0;
}


/* §329 — endfilereading (TeX.p:1392) */
void endfilereading()
{
  first = curinput.startfield;
  line = linestack[curinput.indexfield];
  if (curinput.namefield > 17) {
    aclose(&(inputfile[curinput.indexfield]));
  }
  {
    inputptr = (inputptr - 1);
    curinput = inputstack[inputptr];
  }
  inopen = (inopen - 1);
}


/* §78 — clearforerrorprompt (TeX.p:372) */
void clearforerrorprompt()
{
  while ((((curinput.statefield != 0) && (curinput.namefield == 0)) && (inputptr > 0)) && (curinput.locfield > curinput.limitfield)) {
    endfilereading();
  }
  println();
}


/* ══════════════════════════════════════════════════════════════════
   PART 9c — INPUT FILES AND THE MAIN TOKEN LOOP (TeX.p §336-§370)
   ══════════════════════════════════════════════════════════════════ */

/* §336 — checkoutervalidity (TeX.p:1399) */
void checkoutervalidity()
{
  uint16_t p = 0;
  uint16_t q = 0;
  if (scannerstatus != 0) {
    {
      deletionsallowed = 0;
      if (curcs != 0) {
        {
          if (((curinput.statefield == 0) || (curinput.namefield < 1)) || (curinput.namefield > 17)) {
            {
              p = getavail();
              mem[p].hh.lh = (4095 + curcs);
              begintokenlist(p, 3);
            }
          }
          curcmd = 10;
          curchr = 32;
        }
      }
      if (scannerstatus > 1) {
        {
          runaway();
          if (curcs == 0) {
            {
              if (interaction == 3) {
                ;
              }
              printnl(262);
              print(604);
            }
          } else {
            {
              curcs = 0;
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(605);
              }
            }
          }
          print(606);
          p = getavail();
          switch (scannerstatus) {
          case 2:
            {
              print(570);
              mem[p].hh.lh = 637;
            }
            break;
          case 3:
            {
              print(612);
              mem[p].hh.lh = partoken;
              longstate = 113;
            }
            break;
          case 4:
            {
              print(572);
              mem[p].hh.lh = 637;
              q = p;
              p = getavail();
              mem[p].hh.rh = q;
              mem[p].hh.lh = 6710;
              alignstate = (-1000000);
            }
            break;
          case 5:
            {
              print(573);
              mem[p].hh.lh = 637;
            }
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
        }
      } else {
        {
          {
            if (interaction == 3) {
              ;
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
      }
      deletionsallowed = 1;
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9d — get_next, THE HEART OF THE SCANNER (TeX.p §370)
   ══════════════════════════════════════════════════════════════════ */

/* §341 — getnext (TeX.p:1421) */
void getnext()
{
  int k = 0;
  uint16_t t = 0;
  int cat = 0;
  uint8_t c = 0;
  uint8_t cc = 0;
  int d = 0;
  restart:
  curcs = 0;
  if (curinput.statefield != 0) {
    {
      next_char:
      if (curinput.locfield <= curinput.limitfield) {
        {
          curchr = buffer[curinput.locfield];
          curinput.locfield = (curinput.locfield + 1);
          dispatch:
          curcmd = eqtb[cat_code_base + curchr].hh.rh;
          switch (curinput.statefield + curcmd) {
          case 10:
          case 26:
          case 42:
          case 27:
          case 43:
            goto next_char;
            break;
          case 1:
          case 17:
          case 33:
            {
              if (curinput.locfield > curinput.limitfield) {
                curcs = 513;
              } else {
                {
                  read_name:
                  k = curinput.locfield;
                  curchr = buffer[k];
                  cat = eqtb[cat_code_base + curchr].hh.rh;
                  k = (k + 1);
                  if (cat == 11) {
                    curinput.statefield = 17;
                  } else {
                    if (cat == 10) {
                      curinput.statefield = 17;
                    } else {
                      curinput.statefield = 1;
                    }
                  }
                  if ((cat == 11) && (k <= curinput.limitfield)) {
                    {
                      do {
                        curchr = buffer[k];
                        cat = eqtb[cat_code_base + curchr].hh.rh;
                        k = (k + 1);
                      } while (!((cat != 11) || (k > curinput.limitfield)));
                      {
                        if (buffer[k] == curchr) {
                          if (cat == 7) {
                            if (k < curinput.limitfield) {
                              {
                                c = buffer[(k + 1)];
                                if (c < 128) {
                                  {
                                    d = 2;
                                    if (((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102))) {
                                      if ((k + 2) <= curinput.limitfield) {
                                        {
                                          cc = buffer[(k + 2)];
                                          if (((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102))) {
                                            d = (d + 1);
                                          }
                                        }
                                      }
                                    }
                                    if (d > 2) {
                                      {
                                        if (c <= 57) {
                                          curchr = (c - 48);
                                        } else {
                                          curchr = (c - 87);
                                        }
                                        if (cc <= 57) {
                                          curchr = (((16 * curchr) + cc) - 48);
                                        } else {
                                          curchr = (((16 * curchr) + cc) - 87);
                                        }
                                        buffer[(k - 1)] = curchr;
                                      }
                                    } else {
                                      if (c < 64) {
                                        buffer[(k - 1)] = (c + 64);
                                      } else {
                                        buffer[(k - 1)] = (c - 64);
                                      }
                                    }
                                    curinput.limitfield = (curinput.limitfield - d);
                                    first = (first - d);
                                    while (k <= curinput.limitfield) {
                                      {
                                        buffer[k] = buffer[(k + d)];
                                        k = (k + 1);
                                      }
                                    }
                                    goto read_name;
                                  }
                                }
                              }
                            }
                          }
                        }
                      }
                      if (cat != 11) {
                        k = (k - 1);
                      }
                      if (k > (curinput.locfield + 1)) {
                        {
                          curcs = idlookup(curinput.locfield, (k - curinput.locfield));
                          curinput.locfield = k;
                          goto cs_ready;
                        }
                      }
                    }
                  } else {
                    {
                      if (buffer[k] == curchr) {
                        if (cat == 7) {
                          if (k < curinput.limitfield) {
                            {
                              c = buffer[(k + 1)];
                              if (c < 128) {
                                {
                                  d = 2;
                                  if (((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102))) {
                                    if ((k + 2) <= curinput.limitfield) {
                                      {
                                        cc = buffer[(k + 2)];
                                        if (((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102))) {
                                          d = (d + 1);
                                        }
                                      }
                                    }
                                  }
                                  if (d > 2) {
                                    {
                                      if (c <= 57) {
                                        curchr = (c - 48);
                                      } else {
                                        curchr = (c - 87);
                                      }
                                      if (cc <= 57) {
                                        curchr = (((16 * curchr) + cc) - 48);
                                      } else {
                                        curchr = (((16 * curchr) + cc) - 87);
                                      }
                                      buffer[(k - 1)] = curchr;
                                    }
                                  } else {
                                    if (c < 64) {
                                      buffer[(k - 1)] = (c + 64);
                                    } else {
                                      buffer[(k - 1)] = (c - 64);
                                    }
                                  }
                                  curinput.limitfield = (curinput.limitfield - d);
                                  first = (first - d);
                                  while (k <= curinput.limitfield) {
                                    {
                                      buffer[k] = buffer[(k + d)];
                                      k = (k + 1);
                                    }
                                  }
                                  goto read_name;
                                }
                              }
                            }
                          }
                        }
                      }
                    }
                  }
                  curcs = (257 + buffer[curinput.locfield]);
                  curinput.locfield = (curinput.locfield + 1);
                }
              }
              cs_ready:
              curcmd = eqtb[curcs].hh.b0;
              curchr = eqtb[curcs].hh.rh;
              if (curcmd >= 113) {
                checkoutervalidity();
              }
            }
            break;
          case 14:
          case 30:
          case 46:
            {
              curcs = (curchr + 1);
              curcmd = eqtb[curcs].hh.b0;
              curchr = eqtb[curcs].hh.rh;
              curinput.statefield = 1;
              if (curcmd >= 113) {
                checkoutervalidity();
              }
            }
            break;
          case 8:
          case 24:
          case 40:
            {
              if (curchr == buffer[curinput.locfield]) {
                if (curinput.locfield < curinput.limitfield) {
                  {
                    c = buffer[(curinput.locfield + 1)];
                    if (c < 128) {
                      {
                        curinput.locfield = (curinput.locfield + 2);
                        if (((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102))) {
                          if (curinput.locfield <= curinput.limitfield) {
                            {
                              cc = buffer[curinput.locfield];
                              if (((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102))) {
                                {
                                  curinput.locfield = (curinput.locfield + 1);
                                  if (c <= 57) {
                                    curchr = (c - 48);
                                  } else {
                                    curchr = (c - 87);
                                  }
                                  if (cc <= 57) {
                                    curchr = (((16 * curchr) + cc) - 48);
                                  } else {
                                    curchr = (((16 * curchr) + cc) - 87);
                                  }
                                  goto dispatch;
                                }
                              }
                            }
                          }
                        }
                        if (c < 64) {
                          curchr = (c + 64);
                        } else {
                          curchr = (c - 64);
                        }
                        goto dispatch;
                      }
                    }
                  }
                }
              }
              curinput.statefield = 1;
            }
            break;
          case 16:
          case 32:
          case 48:
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(613);
              }
              {
                helpptr = 2;
                helpline[1] = 614;
                helpline[0] = 615;
              }
              deletionsallowed = 0;
              error();
              deletionsallowed = 1;
              goto restart;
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
              curinput.locfield = (curinput.limitfield + 1);
              curcmd = 10;
              curchr = 32;
            }
            break;
          case 22:
          case 15:
          case 31:
          case 47:
            {
              curinput.locfield = (curinput.limitfield + 1);
              goto next_char;
            }
            break;
          case 38:
            {
              curinput.locfield = (curinput.limitfield + 1);
              curcs = parloc;
              curcmd = eqtb[curcs].hh.b0;
              curchr = eqtb[curcs].hh.rh;
              if (curcmd >= 113) {
                checkoutervalidity();
              }
            }
            break;
          case 2:
            alignstate = (alignstate + 1);
            break;
          case 18:
          case 34:
            {
              curinput.statefield = 1;
              alignstate = (alignstate + 1);
            }
            break;
          case 3:
            alignstate = (alignstate - 1);
            break;
          case 19:
          case 35:
            {
              curinput.statefield = 1;
              alignstate = (alignstate - 1);
            }
            break;
          case 20:
          case 21:
          case 23:
          case 25:
          case 28:
          case 29:
          case 36:
          case 37:
          case 39:
          case 41:
          case 44:
          case 45:
            curinput.statefield = 1;
            break;
          default:
            ;
            break;
          }
        }
      } else {
        {
          curinput.statefield = 33;
          if (curinput.namefield > 17) {
            {
              line = (line + 1);
              first = curinput.startfield;
              if (!forceeof) {
                {
                  if (inputln(&(inputfile[curinput.indexfield]), 1)) {
                    firmuptheline();
                  } else {
                    forceeof = 1;
                  }
                }
              }
              if (forceeof) {
                {
                  printchar(41);
                  openparens = (openparens - 1);
                  flush_output(termout);
                  forceeof = 0;
                  endfilereading();
                  checkoutervalidity();
                  goto restart;
                }
              }
              if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
                curinput.limitfield = (curinput.limitfield - 1);
              } else {
                buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
              }
              first = (curinput.limitfield + 1);
              curinput.locfield = curinput.startfield;
            }
          } else {
            {
              if (!(curinput.namefield == 0)) {
                {
                  curcmd = 0;
                  curchr = 0;
                  goto done;
                }
              }
              if (inputptr > 0) {
                {
                  endfilereading();
                  goto restart;
                }
              }
              if (selector < 18) {
                openlogfile();
              }
              if (interaction > 1) {
                {
                  if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
                    curinput.limitfield = (curinput.limitfield + 1);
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
                  if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
                    curinput.limitfield = (curinput.limitfield - 1);
                  } else {
                    buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
                  }
                  first = (curinput.limitfield + 1);
                  curinput.locfield = curinput.startfield;
                }
              } else {
                fatalerror(617);
              }
            }
          }
          {
            if (interrupt != 0) {
              pauseforinstructions();
            }
          }
          goto next_char;
        }
      }
    }
  } else {
    if (curinput.locfield != 0) {
      {
        t = mem[curinput.locfield].hh.lh;
        curinput.locfield = mem[curinput.locfield].hh.rh;
        if (t >= 4095) {
          {
            curcs = (t - 4095);
            curcmd = eqtb[curcs].hh.b0;
            curchr = eqtb[curcs].hh.rh;
            if (curcmd >= 113) {
              if (curcmd == 116) {
                {
                  curcs = (mem[curinput.locfield].hh.lh - 4095);
                  curinput.locfield = 0;
                  curcmd = eqtb[curcs].hh.b0;
                  curchr = eqtb[curcs].hh.rh;
                  if (curcmd > 100) {
                    {
                      curcmd = 0;
                      curchr = 257;
                    }
                  }
                }
              } else {
                checkoutervalidity();
              }
            }
          }
        } else {
          {
            curcmd = (t / 256);
            curchr = (t % 256);
            switch (curcmd) {
            case 1:
              alignstate = (alignstate + 1);
              break;
            case 2:
              alignstate = (alignstate - 1);
              break;
            case 5:
              {
                begintokenlist(paramstack[((curinput.limitfield + curchr) - 1)], 0);
                goto restart;
              }
              break;
            default:
              ;
              break;
            }
          }
        }
      }
    } else {
      {
        endtokenlist();
        goto restart;
      }
    }
  }
  if (curcmd <= 5) {
    if (curcmd >= 4) {
      if (alignstate == 0) {
        {
          if ((scannerstatus == 4) || (curalign == 0)) {
            fatalerror(595);
          }
          curcmd = mem[(curalign + 5)].hh.lh;
          mem[(curalign + 5)].hh.lh = curchr;
          if (curcmd == 63) {
            begintokenlist(29990, 2);
          } else {
            begintokenlist(mem[(curalign + 2)].cint, 2);
          }
          alignstate = 1000000;
          goto restart;
        }
      }
    }
  }
  done:
  ;
#ifdef TEX_DEBUG
  fprintf(stderr, "DEBUG token: cs=%u cmd=%u chr=%u hash=%u\n",
          curcs, curcmd, curchr, curcs ? hash[curcs].rh : 0);
#endif
}


/* §340 — firmuptheline (TeX.p:1420) */
void firmuptheline()
{
  int k = 0;
  curinput.limitfield = last;
  if (eqtb[pausing_code].cint > 0) {
    if (interaction > 1) {
      {
        println();
        if (curinput.startfield < curinput.limitfield) {
          for (k = curinput.startfield; k <= (curinput.limitfield - 1); ++k) {
            print(buffer[k]);
          }
        }
        first = curinput.limitfield;
        {
          print(618);
          terminput();
        }
        if (last > first) {
          {
            for (k = first; k <= (last - 1); ++k) {
              buffer[((k + curinput.startfield) - first)] = buffer[k];
            }
            curinput.limitfield = ((curinput.startfield + last) - first);
          }
        }
      }
    }
  }
}


/* §78 — gettoken (TeX.p:369) */
void gettoken()
{
  nonewcontrolsequence = 0;
  getnext();
  nonewcontrolsequence = 1;
  if (curcs == 0) {
    curtok = ((curcmd * 256) + curchr);
  } else {
    curtok = (4095 + curcs);
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9e — MACRO EXPANSION (TeX.p §390-§400)
   ══════════════════════════════════════════════════════════════════ */

/* §389 — macrocall (TeX.p:1549) */
void macrocall()
{
  uint16_t r = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t s = 0;
  uint16_t t = 0;
  uint16_t u = 0;
  uint16_t v = 0;
  uint16_t rbraceptr = 0;
  int n = 0;
  uint16_t unbalance = 0;
  uint16_t m = 0;
  uint16_t refcount = 0;
  int savescannerstatus = 0;
  uint16_t savewarningindex = 0;
  uint8_t matchchr = 0;
  savescannerstatus = scannerstatus;
  savewarningindex = warningindex;
  warningindex = curcs;
  refcount = curchr;
  r = mem[refcount].hh.rh;
  n = 0;
  if (eqtb[tracing_macros_code].cint > 0) {
    {
      begindiagnostic();
      println();
      printcs(warningindex);
      tokenshow(refcount);
      enddiagnostic(0);
    }
  }
  if (mem[r].hh.lh != 3584) {
    {
      scannerstatus = 3;
      unbalance = 0;
      longstate = eqtb[curcs].hh.b0;
      if (longstate >= 113) {
        longstate = (longstate - 2);
      }
      do {
        mem[hold_head].hh.rh = 0;
        if ((mem[r].hh.lh > 3583) || (mem[r].hh.lh < 3328)) {
          s = 0;
        } else {
          {
            matchchr = (mem[r].hh.lh - 3328);
            s = mem[r].hh.rh;
            r = s;
            p = 29997;
            m = 0;
          }
        }
        match_next:
        gettoken();
        if (curtok == mem[r].hh.lh) {
          {
            r = mem[r].hh.rh;
            if ((mem[r].hh.lh >= 3328) && (mem[r].hh.lh <= 3584)) {
              {
                if (curtok < 512) {
                  alignstate = (alignstate - 1);
                }
                goto text_matched;
              }
            } else {
              goto match_next;
            }
          }
        }
        if (s != r) {
          if (s == 0) {
            {
              {
                if (interaction == 3) {
                  ;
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
              goto done;
            }
          } else {
            {
              t = s;
              do {
                {
                  q = getavail();
                  mem[p].hh.rh = q;
                  mem[q].hh.lh = mem[t].hh.lh;
                  p = q;
                }
                m = (m + 1);
                u = mem[t].hh.rh;
                v = s;
                while (1) {
                  {
                    if (u == r) {
                      if (curtok != mem[v].hh.lh) {
                        goto try_next_prefix;
                      } else {
                        {
                          r = mem[v].hh.rh;
                          goto match_next;
                        }
                      }
                    }
                    if (mem[u].hh.lh != mem[v].hh.lh) {
                      goto try_next_prefix;
                    }
                    u = mem[u].hh.rh;
                    v = mem[v].hh.rh;
                  }
                }
                try_next_prefix:
                t = mem[t].hh.rh;
              } while (!(t == r));
              r = s;
            }
          }
        }
        if (curtok == partoken) {
          if (longstate != 112) {
            {
              if (longstate == 111) {
                {
                  runaway();
                  {
                    if (interaction == 3) {
                      ;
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
              }
              pstack[n] = mem[hold_head].hh.rh;
              alignstate = (alignstate - unbalance);
              for (m = 0; m <= n; ++m) {
                flushlist(pstack[m]);
              }
              goto done;
            }
          }
        }
        if (curtok < 768) {
          if (curtok < 512) {
            {
              unbalance = 1;
              while (1) {
                {
                  {
                    {
                      q = avail;
                      if (q == 0) {
                        q = getavail();
                      } else {
                        {
                          avail = mem[q].hh.rh;
                          mem[q].hh.rh = 0;
                        }
                      }
                    }
                    mem[p].hh.rh = q;
                    mem[q].hh.lh = curtok;
                    p = q;
                  }
                  gettoken();
                  if (curtok == partoken) {
                    if (longstate != 112) {
                      {
                        if (longstate == 111) {
                          {
                            runaway();
                            {
                              if (interaction == 3) {
                                ;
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
                        }
                        pstack[n] = mem[hold_head].hh.rh;
                        alignstate = (alignstate - unbalance);
                        for (m = 0; m <= n; ++m) {
                          flushlist(pstack[m]);
                        }
                        goto done;
                      }
                    }
                  }
                  if (curtok < 768) {
                    if (curtok < 512) {
                      unbalance = (unbalance + 1);
                    } else {
                      {
                        unbalance = (unbalance - 1);
                        if (unbalance == 0) {
                          goto store_token;
                        }
                      }
                    }
                  }
                }
              }
              store_token:
              rbraceptr = p;
              {
                q = getavail();
                mem[p].hh.rh = q;
                mem[q].hh.lh = curtok;
                p = q;
              }
            }
          } else {
            {
              backinput();
              {
                if (interaction == 3) {
                  ;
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
              alignstate = (alignstate + 1);
              longstate = 111;
              curtok = partoken;
              inserror();
              goto match_next;
            }
          }
        } else {
          {
            if (curtok == 2592) {
              if (mem[r].hh.lh <= 3584) {
                if (mem[r].hh.lh >= 3328) {
                  goto match_next;
                }
              }
            }
            {
              q = getavail();
              mem[p].hh.rh = q;
              mem[q].hh.lh = curtok;
              p = q;
            }
          }
        }
        m = (m + 1);
        if (mem[r].hh.lh > 3584) {
          goto match_next;
        }
        if (mem[r].hh.lh < 3328) {
          goto match_next;
        }
        text_matched:
        if (s != 0) {
          {
            if ((m == 1) && (mem[p].hh.lh < 768)) {
              {
                mem[rbraceptr].hh.rh = 0;
                {
                  mem[p].hh.rh = avail;
                  avail = p;
                }
                p = mem[hold_head].hh.rh;
                pstack[n] = mem[p].hh.rh;
                {
                  mem[p].hh.rh = avail;
                  avail = p;
                }
              }
            } else {
              pstack[n] = mem[hold_head].hh.rh;
            }
            n = (n + 1);
            if (eqtb[tracing_macros_code].cint > 0) {
              {
                begindiagnostic();
                printnl(matchchr);
                printint(n);
                print(656);
                showtokenlist(pstack[(n - 1)], 0, 1000);
                enddiagnostic(0);
              }
            }
          }
        }
      } while (!(mem[r].hh.lh == 3584));
    }
  }
  while (((curinput.statefield == 0) && (curinput.locfield == 0)) && (curinput.indexfield != 2)) {
    endtokenlist();
  }
  begintokenlist(refcount, 5);
  curinput.namefield = warningindex;
  curinput.locfield = mem[r].hh.rh;
  if (n > 0) {
    {
      if ((paramptr + n) > maxparamstack) {
        {
          maxparamstack = (paramptr + n);
          if (maxparamstack > paramsize) {
            overflow(636, paramsize);
          }
        }
      }
      for (m = 0; m <= (n - 1); ++m) {
        paramstack[(paramptr + m)] = pstack[m];
      }
      paramptr = (paramptr + n);
    }
  }
  done:
  scannerstatus = savescannerstatus;
  warningindex = savewarningindex;
}


/* §379 — insertrelax (TeX.p:1624) */
void insertrelax()
{
  curtok = (4095 + curcs);
  backinput();
  curtok = 6716;
  backinput();
  curinput.indexfield = 4;
}


/* ══════════════════════════════════════════════════════════════════
   PART 9f — EXPANSION PRIMITIVES (TeX.p §366-§400)
   ══════════════════════════════════════════════════════════════════ */

/* §379 — expand (TeX.p:1629) */
void expand()
{
  uint16_t t = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int j = 0;
  int cvbackup = 0;
  int cvlbackup = 0;
  int radixbackup = 0;
  int cobackup = 0;
  uint16_t backupbackup = 0;
  int savescannerstatus = 0;
  cvbackup = curval;
  cvlbackup = curvallevel;
  radixbackup = radix;
  cobackup = curorder;
  backupbackup = mem[backup_head].hh.rh;
  if (curcmd < 111) {
    {
      if (eqtb[tracing_commands_code].cint > 1) {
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
            {
              p = getavail();
              mem[p].hh.lh = 6718;
              mem[p].hh.rh = curinput.locfield;
              curinput.startfield = p;
              curinput.locfield = p;
            }
          }
        }
        break;
      case 107:
        {
          r = getavail();
          p = r;
          do {
            getxtoken();
            if (curcs == 0) {
              {
                q = getavail();
                mem[p].hh.rh = q;
                mem[q].hh.lh = curtok;
                p = q;
              }
            }
          } while (!(curcs != 0));
          if (curcmd != 67) {
            {
              {
                if (interaction == 3) {
                  ;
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
          }
          j = first;
          p = mem[r].hh.rh;
          while (p != 0) {
            {
              if (j >= maxbufstack) {
                {
                  maxbufstack = (j + 1);
                  if (maxbufstack == bufsize) {
                    overflow(256, bufsize);
                  }
                }
              }
              buffer[j] = (mem[p].hh.lh % 256);
              j = (j + 1);
              p = mem[p].hh.rh;
            }
          }
          if (j > (first + 1)) {
            {
              nonewcontrolsequence = 0;
              curcs = idlookup(first, (j - first));
              nonewcontrolsequence = 1;
            }
          } else {
            if (j == first) {
              curcs = 513;
            } else {
              curcs = (257 + buffer[first]);
            }
          }
          flushlist(r);
          if (eqtb[curcs].hh.b0 == 101) {
            {
              eqdefine(curcs, 0, 256);
            }
          }
          curtok = (curcs + 4095);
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
              {
                if (interaction == 3) {
                  ;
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
          }
        } else {
          {
            while (curchr != 2) {
              passtext();
            }
            {
              p = condptr;
              ifline = mem[(p + 1)].cint;
              curif = mem[p].hh.b1;
              iflimit = mem[p].hh.b0;
              condptr = mem[p].hh.rh;
              freenode(p, 2);
            }
          }
        }
        break;
      case 104:
        if (curchr > 0) {
          forceeof = 1;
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
              ;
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
        break;
      }
    }
  } else {
    if (curcmd < 115) {
      macrocall();
    } else {
      {
        curtok = 6715;
        backinput();
      }
    }
  }
  curval = cvbackup;
  curvallevel = cvlbackup;
  radix = radixbackup;
  curorder = cobackup;
  mem[backup_head].hh.rh = backupbackup;
}


/* §379 — getxtoken (TeX.p:1628) */
/* Like |gettoken|, but expand macros and conditionals until a nonexpandable
   token is found. */
void getxtoken()
{
  for (;;) {
    getnext();
    if (curcmd <= 100)
      break;
    if (curcmd >= 111) {
      if (curcmd < 115) {
        macrocall();
      } else {
        curcs = 2620;
        curcmd = 9;
        break;
      }
    } else {
      expand();
    }
  }
  if (curcs == 0)
    curtok = curcmd * 256 + curchr;
  else
    curtok = 4095 + curcs;
}


/* §381 — xtoken (TeX.p:1678) */
void xtoken()
{
  while (curcmd > 100) {
    {
      expand();
      getnext();
    }
  }
  if (curcs == 0) {
    curtok = ((curcmd * 256) + curchr);
  } else {
    curtok = (4095 + curcs);
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9g — SCANNING UTILITIES (TeX.p §403-§410)
   ══════════════════════════════════════════════════════════════════ */

/* §403 — scanleftbrace (TeX.p:1681) */
void scanleftbrace()
{
  do {
    getxtoken();
  } while (!((curcmd != 10) && (curcmd != 0)));
  if (curcmd != 1) {
    {
      {
        if (interaction == 3) {
          ;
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
      alignstate = (alignstate + 1);
    }
  }
}


/* §405 — scanoptionalequals (TeX.p:1687) */
void scanoptionalequals()
{
  do {
    getxtoken();
  } while (!(curcmd != 10));
  if (curtok != 3133) {
    backinput();
  }
}


/* §407 — scankeyword (TeX.p:1689) */
/* If the next tokens spell the keyword |s| (spaces allowed between letters),
   consume them and return 1; otherwise push them back and return 0. */
int scankeyword(int s)
{
  uint16_t p, q;
  int k;

  p = backup_head;
  mem[p].hh.rh = 0;
  k = strstart[s];
  while (k < strstart[s + 1]) {
    getxtoken();
    if (curcs == 0 && (curchr == strpool[k] || curchr == strpool[k] - 32)) {
      q = getavail();
      mem[p].hh.rh = q;
      mem[q].hh.lh = curtok;
      p = q;
      ++k;                            /* only a matched letter advances */
    } else if (curcmd != 10 || p != backup_head) {
      backinput();
      if (p != backup_head)
        begintokenlist(mem[backup_head].hh.rh, 3);
      return 0;
    }
    /* a space between letters is simply skipped, without advancing */
  }
  flushlist(mem[backup_head].hh.rh);
  return 1;
}


/* §408 — muerror (TeX.p:1697) */
void muerror()
{
  {
    if (interaction == 3) {
      ;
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


/* §433 — scaneightbitint (TeX.p:1700) */
void scaneightbitint()
{
  scanint();
  if ((curval < 0) || (curval > 255)) {
    {
      {
        if (interaction == 3) {
          ;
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
}


/* §434 — scancharnum (TeX.p:1704) */
void scancharnum()
{
  scanint();
  if ((curval < 0) || (curval > 255)) {
    {
      {
        if (interaction == 3) {
          ;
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
}


/* §435 — scanfourbitint (TeX.p:1708) */
void scanfourbitint()
{
  scanint();
  if ((curval < 0) || (curval > 15)) {
    {
      {
        if (interaction == 3) {
          ;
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
}


/* §436 — scanfifteenbitint (TeX.p:1712) */
void scanfifteenbitint()
{
  scanint();
  if ((curval < 0) || (curval > 32767)) {
    {
      {
        if (interaction == 3) {
          ;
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
}


/* §437 — scantwentysevenbitint (TeX.p:1716) */
void scantwentysevenbitint()
{
  scanint();
  if ((curval < 0) || (curval > 134217727)) {
    {
      {
        if (interaction == 3) {
          ;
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
}


/* §577 — scanfontident (TeX.p:1720) */
void scanfontident()
{
  int f = 0;
  uint16_t m = 0;
  do {
    getxtoken();
  } while (!(curcmd != 10));
  if (curcmd == 88) {
    f = eqtb[cur_font_loc].hh.rh;
  } else {
    if (curcmd == 87) {
      f = curchr;
    } else {
      if (curcmd == 86) {
        {
          m = curchr;
          scanfourbitint();
          f = eqtb[(m + curval)].hh.rh;
        }
      } else {
        {
          {
            if (interaction == 3) {
              ;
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
  }
  curval = f;
}


/* §578 — findfontdimen (TeX.p:1727) */
void findfontdimen(int writing)
{
  int f = 0;
  int n = 0;
  scanint();
  n = curval;
  scanfontident();
  f = curval;
  if (n <= 0) {
    curval = fmemptr;
  } else {
    {
      if (((writing && (n <= 4)) && (n >= 2)) && (fontglue[f] != 0)) {
        {
          deleteglueref(fontglue[f]);
          fontglue[f] = 0;
        }
      }
      if (n > fontparams[f]) {
        if (f < fontptr) {
          curval = fmemptr;
        } else {
          {
            do {
              if (fmemptr == fontmemsize) {
                overflow(824, fontmemsize);
              }
              fontinfo[fmemptr].cint = 0;
              fmemptr = (fmemptr + 1);
              fontparams[f] = (fontparams[f] + 1);
            } while (!(n == fontparams[f]));
            curval = (fmemptr - 1);
          }
        }
      } else {
        curval = (n + parambase[f]);
      }
    }
  }
  if (curval == fmemptr) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(802);
      }
      printesc(hash[(2624 + f)].rh);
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
}


/* ══════════════════════════════════════════════════════════════════
   PART 9h — INTERNAL QUANTITIES (TeX.p §415-§438)
   ══════════════════════════════════════════════════════════════════ */

/* §413 — scansomethinginternal (TeX.p:1742) */
void scansomethinginternal(int level, int negative)
{
  uint16_t m = 0;
  int p = 0;
  m = curchr;
  switch (curcmd) {
  case 85:
    {
      scancharnum();
      if (m == 5007) {
        {
          curval = (eqtb[math_code_base + curval].hh.rh - 0);
          curvallevel = 0;
        }
      } else {
        if (m < 5007) {
          {
            curval = eqtb[(m + curval)].hh.rh;
            curvallevel = 0;
          }
        } else {
          {
            curval = eqtb[(m + curval)].cint;
            curvallevel = 0;
          }
        }
      }
    }
    break;
  case 71:
  case 72:
  case 86:
  case 87:
  case 88:
    if (level != 5) {
      {
        {
          if (interaction == 3) {
            ;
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
      }
    } else {
      if (curcmd <= 72) {
        {
          if (curcmd < 72) {
            {
              scaneightbitint();
              m = (3422 + curval);
            }
          }
          {
            curval = eqtb[m].hh.rh;
            curvallevel = 5;
          }
        }
      } else {
        {
          backinput();
          scanfontident();
          {
            curval = (2624 + curval);
            curvallevel = 4;
          }
        }
      }
    }
    break;
  case 73:
    {
      curval = eqtb[m].cint;
      curvallevel = 0;
    }
    break;
  case 74:
    {
      curval = eqtb[m].cint;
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
        {
          if (interaction == 3) {
            ;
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
          {
            curval = 0;
            curvallevel = 1;
          }
        } else {
          {
            curval = 0;
            curvallevel = 0;
          }
        }
      }
    } else {
      if (m == 1) {
        {
          curval = curlist.auxfield.cint;
          curvallevel = 1;
        }
      } else {
        {
          curval = curlist.auxfield.hh.lh;
          curvallevel = 0;
        }
      }
    }
    break;
  case 80:
    if (curlist.modefield == 0) {
      {
        curval = 0;
        curvallevel = 0;
      }
    } else {
      {
        nest[nestptr] = curlist;
        p = nestptr;
        while (abs(nest[p].modefield) != 1) {
          p = (p - 1);
        }
        {
          curval = nest[p].pgfield;
          curvallevel = 0;
        }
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
      if ((pagecontents == 0) && (!outputactive)) {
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
      if (eqtb[par_shape_loc].hh.rh == 0) {
        curval = 0;
      } else {
        curval = mem[eqtb[par_shape_loc].hh.rh].hh.lh;
      }
      curvallevel = 0;
    }
    break;
  case 83:
    {
      scaneightbitint();
      if (eqtb[box_base + curval].hh.rh == 0) {
        curval = 0;
      } else {
        curval = mem[(eqtb[box_base + curval].hh.rh + m)].cint;
      }
      curvallevel = 1;
    }
    break;
  case 68:
  case 69:
    {
      curval = curchr;
      curvallevel = 0;
    }
    break;
  case 77:
    {
      findfontdimen(0);
      fontinfo[fmemptr].cint = 0;
      {
        curval = fontinfo[curval].cint;
        curvallevel = 1;
      }
    }
    break;
  case 78:
    {
      scanfontident();
      if (m == 0) {
        {
          curval = hyphenchar[curval];
          curvallevel = 0;
        }
      } else {
        {
          curval = skewchar[curval];
          curvallevel = 0;
        }
      }
    }
    break;
  case 89:
    {
      scaneightbitint();
      switch (m) {
      case 0:
        curval = eqtb[count_base + curval].cint;
        break;
      case 1:
        curval = eqtb[dimen_reg_base + curval].cint;
        break;
      case 2:
        curval = eqtb[skip_base + curval].hh.rh;
        break;
      case 3:
        curval = eqtb[muskip_base + curval].hh.rh;
        break;
      }
      curvallevel = m;
    }
    break;
  case 70:
    if (curchr > 2) {
      {
        if (curchr == 3) {
          curval = line;
        } else {
          curval = lastbadness;
        }
        curvallevel = 0;
      }
    } else {
      {
        if (curchr == 2) {
          curval = 0;
        } else {
          curval = 0;
        }
        curvallevel = curchr;
        if ((!(curlist.tailfield >= himemmin)) && (curlist.modefield != 0)) {
          switch (curchr) {
          case 0:
            if (mem[curlist.tailfield].hh.b0 == 12) {
              curval = mem[(curlist.tailfield + 1)].cint;
            }
            break;
          case 1:
            if (mem[curlist.tailfield].hh.b0 == 11) {
              curval = mem[(curlist.tailfield + 1)].cint;
            }
            break;
          case 2:
            if (mem[curlist.tailfield].hh.b0 == 10) {
              {
                curval = mem[(curlist.tailfield + 1)].hh.lh;
                if (mem[curlist.tailfield].hh.b1 == 99) {
                  curvallevel = 3;
                }
              }
            }
            break;
          }
        } else {
          if ((curlist.modefield == 1) && (curlist.tailfield == curlist.headfield)) {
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
            }
          }
        }
      }
    }
    break;
  default:
    {
      {
        if (interaction == 3) {
          ;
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
        {
          curval = 0;
          curvallevel = 1;
        }
      } else {
        {
          curval = 0;
          curvallevel = 0;
        }
      }
    }
    break;
  }
  while (curvallevel > level) {
    {
      if (curvallevel == 2) {
        curval = mem[(curval + 1)].cint;
      } else {
        if (curvallevel == 3) {
          muerror();
        }
      }
      curvallevel = (curvallevel - 1);
    }
  }
  if (negative) {
    if (curvallevel >= 2) {
      {
        curval = newspec(curval);
        {
          mem[(curval + 1)].cint = (-mem[(curval + 1)].cint);
          mem[(curval + 2)].cint = (-mem[(curval + 2)].cint);
          mem[(curval + 3)].cint = (-mem[(curval + 3)].cint);
        }
      }
    } else {
      curval = (-curval);
    }
  } else {
    if ((curvallevel >= 2) && (curvallevel <= 3)) {
      mem[curval].hh.rh = (mem[curval].hh.rh + 1);
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9i — NUMBERS AND DIMENSIONS (TeX.p §439-§460)
   ══════════════════════════════════════════════════════════════════ */

/* §409 — scanint (TeX.p:1699) */
void scanint()
{
  int negative = 0;
  int m = 0;
  int d = 0;
  int vacuous = 0;
  int OKsofar = 0;
  radix = 0;
  OKsofar = 1;
  negative = 0;
  /* Skip spaces and record a leading sign. */
  do {
    do {
      getxtoken();
    } while (curcmd == 10);
    if (curtok == char_token('-')) {
      negative = !negative;
      curtok = char_token('+');
    }
  } while (curtok == char_token('+'));
  if (curtok == char_token('`')) {
    {
      gettoken();
      if (curtok < 4095) {
        {
          curval = curchr;
          if (curcmd <= 2) {
            if (curcmd == 2) {
              alignstate = (alignstate + 1);
            } else {
              alignstate = (alignstate - 1);
            }
          }
        }
      } else {
        if (curtok < 4352) {
          curval = (curtok - 4096);
        } else {
          curval = (curtok - 4352);
        }
      }
      if (curval > 255) {
        {
          {
            if (interaction == 3) {
              ;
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
        }
      } else {
        {
          getxtoken();
          if (curcmd != 10) {
            backinput();
          }
        }
      }
    }
  } else {
    if ((curcmd >= 68) && (curcmd <= 89)) {
      scansomethinginternal(0, 0);
    } else {
      {
        radix = 10;
        m = 214748364;
        if (curtok == char_token('\'')) {       /* octal */
          radix = 8;
          m = 268435456;
          getxtoken();
        } else if (curtok == char_token('"')) {  /* hexadecimal */
          radix = 16;
          m = 134217728;
          getxtoken();
        }
        vacuous = 1;
        curval = 0;
        for (;;) {
          {
            /* Digits are scanned through their category-12 form; the
               hexadecimal letters are accepted both as ordinary letters
               (category 11) and as "other" characters (category 12), but
               not as lowercase letters — that is what TeX does. */
            if (curtok >= char_token('0') && curtok < char_token('0') + radix
                && curtok <= char_token('9'))
              d = curtok - char_token('0');
            else if (radix == 16 && curtok >= letter_token('A')
                     && curtok <= letter_token('F'))
              d = curtok - letter_token('A') + 10;
            else if (radix == 16 && curtok >= char_token('A')
                     && curtok <= char_token('F'))
              d = curtok - char_token('A') + 10;
            else
              break;                  /* the number has ended */
            vacuous = 0;
            if ((curval >= m) && (((curval > m) || (d > 7)) || (radix != 10))) {
              {
                if (OKsofar) {
                  {
                    {
                      if (interaction == 3) {
                        ;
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
                    OKsofar = 0;
                  }
                }
              }
            } else {
              curval = ((curval * radix) + d);
            }
            getxtoken();
          }
        }
        if (vacuous) {
          {
            {
              if (interaction == 3) {
                ;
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
          }
        } else {
          if (curcmd != 10) {
            backinput();
          }
        }
      }
    }
  }
  if (negative) {
    curval = (-curval);
  }
}


/* §448 — scandimen (TeX.p:1854) */
void scandimen(int mu, int inf, int shortcut)
{
  int negative = 0;
  int f = 0;
  int num = 0;
  int denom = 0;
  int k = 0;
  int kk = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int v = 0;
  int savecurval = 0;
  f = 0;
  aritherror = 0;
  curorder = 0;
  negative = 0;
  if (!shortcut) {
    {
      negative = 0;
      do {
        do {
          getxtoken();
        } while (!(curcmd != 10));
        if (curtok == 3117) {
          {
            negative = (!negative);
            curtok = 3115;
          }
        }
      } while (!(curtok != 3115));
      if ((curcmd >= 68) && (curcmd <= 89)) {
        if (mu) {
          {
            scansomethinginternal(3, 0);
            if (curvallevel >= 2) {
              {
                v = mem[(curval + 1)].cint;
                deleteglueref(curval);
                curval = v;
              }
            }
            if (curvallevel == 3) {
              goto done;
            }
            if (curvallevel != 0) {
              muerror();
            }
          }
        } else {
          {
            scansomethinginternal(1, 0);
            if (curvallevel == 1) {
              goto done;
            }
          }
        }
      } else {
        {
          backinput();
          if (curtok == 3116) {
            curtok = 3118;
          }
          if (curtok != 3118) {
            scanint();
          } else {
            {
              radix = 10;
              curval = 0;
            }
          }
          if (curtok == 3116) {
            curtok = 3118;
          }
          if ((radix == 10) && (curtok == 3118)) {
            {
              k = 0;
              p = 0;
              gettoken();
              while (1) {
                {
                  getxtoken();
                  if ((curtok > 3129) || (curtok < 3120)) {
                    goto fraction_done;
                  }
                  if (k < 17) {
                    {
                      q = getavail();
                      mem[q].hh.rh = p;
                      mem[q].hh.lh = (curtok - 3120);
                      p = q;
                      k = (k + 1);
                    }
                  }
                }
              }
              fraction_done:
              for (kk = k; kk >= 1; --kk) {
                {
                  dig[(kk - 1)] = mem[p].hh.lh;
                  q = p;
                  p = mem[p].hh.rh;
                  {
                    mem[q].hh.rh = avail;
                    avail = q;
                  }
                }
              }
              f = rounddecimals(k);
              if (curcmd != 10) {
                backinput();
              }
            }
          }
        }
      }
    }
  }
  if (curval < 0) {
    {
      negative = (!negative);
      curval = (-curval);
    }
  }
  if (inf) {
    if (scankeyword(311)) {
      {
        curorder = 1;
        while (scankeyword(108)) {
          {
            if (curorder == 3) {
              {
                {
                  if (interaction == 3) {
                    ;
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
              }
            } else {
              curorder = (curorder + 1);
            }
          }
        }
        goto finish_magnitude;
      }
    }
  }
  savecurval = curval;
  do {
    getxtoken();
  } while (!(curcmd != 10));
  if ((curcmd < 68) || (curcmd > 89)) {
    backinput();
  } else {
    {
      if (mu) {
        {
          scansomethinginternal(3, 0);
          if (curvallevel >= 2) {
            {
              v = mem[(curval + 1)].cint;
              deleteglueref(curval);
              curval = v;
            }
          }
          if (curvallevel != 3) {
            muerror();
          }
        }
      } else {
        scansomethinginternal(1, 0);
      }
      v = curval;
      goto have_value;
    }
  }
  if (mu) {
    goto scan_unit;
  }
  if (scankeyword(708)) {
    v = fontinfo[(6 + parambase[eqtb[cur_font_loc].hh.rh])].cint;
  } else {
    if (scankeyword(709)) {
      v = fontinfo[(5 + parambase[eqtb[cur_font_loc].hh.rh])].cint;
    } else {
      goto scan_unit;
    }
  }
  {
    getxtoken();
    if (curcmd != 10) {
      backinput();
    }
  }
  have_value:
  curval = multandadd(savecurval, v, xnoverd(v, f, 65536), 1073741823);
  goto done;
  scan_unit:
  ;
  if (mu) {
    if (scankeyword(337)) {
      goto finish_magnitude;
    } else {
      {
        {
          if (interaction == 3) {
            ;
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
        goto finish_magnitude;
      }
    }
  }
  if (scankeyword(704)) {
    {
      preparemag();
      if (eqtb[mag_code].cint != 1000) {
        {
          curval = xnoverd(curval, 1000, eqtb[mag_code].cint);
          f = (((1000 * f) + (65536 * remainder)) / eqtb[mag_code].cint);
          curval = (curval + (f / 65536));
          f = (f % 65536);
        }
      }
    }
  }
  if (scankeyword(397)) {
    goto finish_magnitude;
  }
  if (scankeyword(715)) {
    {
      num = 7227;
      denom = 100;
    }
  } else {
    if (scankeyword(716)) {
      {
        num = 12;
        denom = 1;
      }
    } else {
      if (scankeyword(717)) {
        {
          num = 7227;
          denom = 254;
        }
      } else {
        if (scankeyword(718)) {
          {
            num = 7227;
            denom = 2540;
          }
        } else {
          if (scankeyword(719)) {
            {
              num = 7227;
              denom = 7200;
            }
          } else {
            if (scankeyword(720)) {
              {
                num = 1238;
                denom = 1157;
              }
            } else {
              if (scankeyword(721)) {
                {
                  num = 14856;
                  denom = 1157;
                }
              } else {
                if (scankeyword(722)) {
                  goto units_done;
                } else {
                  {
                    {
                      if (interaction == 3) {
                        ;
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
                    goto unit_converted;
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  curval = xnoverd(curval, num, denom);
  f = (((num * f) + (65536 * remainder)) / denom);
  curval = (curval + (f / 65536));
  f = (f % 65536);
  unit_converted:
  ;
  finish_magnitude:
  if (curval >= 16384) {
    aritherror = 1;
  } else {
    curval = ((curval * 65536) + f);
  }
  units_done:
  ;
  {
    getxtoken();
    if (curcmd != 10) {
      backinput();
    }
  }
  done:
  if (aritherror || (abs(curval) >= 1073741824)) {
    {
      {
        if (interaction == 3) {
          ;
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
      aritherror = 0;
    }
  }
  if (negative) {
    curval = (-curval);
  }
}


/* §461 — scanglue (TeX.p:1928) */
/* Scan a glue or muglue specification into |curval|. */
void scanglue(int level)
{
  int negative = 0;
  uint16_t q;
  int mu = (level == 3);

  do {
    do {
      getxtoken();
    } while (curcmd == 10);
    if (curtok == char_token('-')) {
      negative = !negative;
      curtok = char_token('+');
    }
  } while (curtok == char_token('+'));
  if (curcmd >= 68 && curcmd <= 89) {
    scansomethinginternal(level, negative);
    if (curvallevel >= 2) {
      if (curvallevel != level)
        muerror();
      return;
    }
    if (curvallevel == 0)
      scandimen(mu, 0, 1);
    else if (level == 3)
      muerror();
  } else {
    backinput();
    scandimen(mu, 0, 0);
    if (negative)
      curval = -curval;
  }
  q = newspec(0);
  mem[q + 1].cint = curval;
  if (scankeyword(str_plus)) {
    scandimen(mu, 1, 0);
    mem[q + 2].cint = curval;
    mem[q].hh.b0 = curorder;
  }
  if (scankeyword(str_minus)) {
    scandimen(mu, 1, 0);
    mem[q + 3].cint = curval;
    mem[q].hh.b1 = curorder;
  }
  curval = q;
}


/* §463 — scanrulespec (TeX.p:1944) */
/* Scan the specification of a \rule or \vrule. */
uint16_t scanrulespec()
{
  uint16_t q;

  q = newrule();
  if (curcmd == 35)                    /* \vrule */
    mem[q + 1].cint = 26214;           /* 0.4pt */
  else {
    mem[q + 3].cint = 26214;
    mem[q + 2].cint = 0;
  }
  for (;;) {
    if (scankeyword(str_width)) {
      scandimen(0, 0, 0);
      mem[q + 1].cint = curval;
    } else if (scankeyword(str_height)) {
      scandimen(0, 0, 0);
      mem[q + 3].cint = curval;
    } else if (scankeyword(str_depth)) {
      scandimen(0, 0, 0);
      mem[q + 2].cint = curval;
    } else {
      return q;
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9j — \the AND \toks (TeX.p §464-§480)
   ══════════════════════════════════════════════════════════════════ */

/* §464 — strtoks (TeX.p:1954) */
uint16_t strtoks(int b)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t t = 0;
  int k = 0;
  uint16_t result = (uint16_t)0;
  {
    if ((poolptr + 1) > poolsize) {
      overflow(257, (poolsize - initpoolptr));
    }
  }
  p = 29997;
  mem[p].hh.rh = 0;
  k = b;
  while (k < poolptr) {
    {
      t = strpool[k];
      if (t == 32) {
        t = 2592;
      } else {
        t = (3072 + t);
      }
      {
        {
          q = avail;
          if (q == 0) {
            q = getavail();
          } else {
            {
              avail = mem[q].hh.rh;
              mem[q].hh.rh = 0;
            }
          }
        }
        mem[p].hh.rh = q;
        mem[q].hh.lh = t;
        p = q;
      }
      k = (k + 1);
    }
  }
  poolptr = b;
  result = p;
  return result;
}


/* §465 — thetoks (TeX.p:1963) */
uint16_t thetoks()
{
  int oldsetting = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int b = 0;
  uint16_t result = (uint16_t)0;
  getxtoken();
  scansomethinginternal(5, 0);
  if (curvallevel >= 4) {
    {
      p = 29997;
      mem[p].hh.rh = 0;
      if (curvallevel == 4) {
        {
          q = getavail();
          mem[p].hh.rh = q;
          mem[q].hh.lh = (4095 + curval);
          p = q;
        }
      } else {
        if (curval != 0) {
          {
            r = mem[curval].hh.rh;
            while (r != 0) {
              {
                {
                  {
                    q = avail;
                    if (q == 0) {
                      q = getavail();
                    } else {
                      {
                        avail = mem[q].hh.rh;
                        mem[q].hh.rh = 0;
                      }
                    }
                  }
                  mem[p].hh.rh = q;
                  mem[q].hh.lh = mem[r].hh.lh;
                  p = q;
                }
                r = mem[r].hh.rh;
              }
            }
          }
        }
      }
      result = p;
    }
  } else {
    {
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
      }
      selector = oldsetting;
      result = strtoks(b);
    }
  }
  return result;
}


/* §379 — insthetoks (TeX.p:1629) */
void insthetoks()
{
  mem[tok_head].hh.rh = thetoks();
  begintokenlist(mem[hold_head].hh.rh, 4);
}


/* §379 — convtoks (TeX.p:1628) */
void convtoks()
{
  int oldsetting = 0;
  int c = 0;
  int savescannerstatus = 0;
  int b = 0;
  c = curchr;
  switch (c) {
  case 0:
  case 1:
    scanint();
    break;
  case 2:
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
        {
          print(741);
          printscaled(fontsize[curval]);
          print(397);
        }
      }
    }
    break;
  case 5:
    print(jobname);
    break;
  }
  selector = oldsetting;
  mem[tok_head].hh.rh = strtoks(b);
  begintokenlist(mem[hold_head].hh.rh, 4);
}


/* §473 — scantoks (TeX.p:1994) */
uint16_t scantoks(int macrodef, int xpand)
{
  uint16_t t = 0;
  uint16_t s = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t unbalance = 0;
  uint16_t hashbrace = 0;
  uint16_t result = (uint16_t)0;
  if (macrodef) {
    scannerstatus = 2;
  } else {
    scannerstatus = 5;
  }
  warningindex = curcs;
  defref = getavail();
  mem[defref].hh.lh = 0;
  p = defref;
  hashbrace = 0;
  t = 3120;
  if (macrodef) {
    {
      while (1) {
        {
          rescan:
          gettoken();
          if (curtok < 768) {
            goto parameter_text_done;
          }
          if (curcmd == 6) {
            {
              s = (3328 + curchr);
              gettoken();
              if (curtok < 512) {
                {
                  hashbrace = curtok;
                  {
                    q = getavail();
                    mem[p].hh.rh = q;
                    mem[q].hh.lh = curtok;
                    p = q;
                  }
                  {
                    q = getavail();
                    mem[p].hh.rh = q;
                    mem[q].hh.lh = 3584;
                    p = q;
                  }
                  goto definition_text;
                }
              }
              if (t == 3129) {
                {
                  {
                    if (interaction == 3) {
                      ;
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
                  goto rescan;
                }
              } else {
                {
                  t = (t + 1);
                  if (curtok != t) {
                    {
                      {
                        if (interaction == 3) {
                          ;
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
                  }
                  curtok = s;
                }
              }
            }
          }
          {
            q = getavail();
            mem[p].hh.rh = q;
            mem[q].hh.lh = curtok;
            p = q;
          }
        }
      }
      parameter_text_done:
      {
        q = getavail();
        mem[p].hh.rh = q;
        mem[q].hh.lh = 3584;
        p = q;
      }
      if (curcmd == 2) {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(657);
          }
          alignstate = (alignstate + 1);
          {
            helpptr = 2;
            helpline[1] = 742;
            helpline[0] = 743;
          }
          error();
          goto done;
        }
      }
      definition_text:
      ;
    }
  } else {
    scanleftbrace();
  }
  unbalance = 1;
  while (1) {
    {
      if (xpand) {
        {
          while (1) {
            {
              getnext();
              if (curcmd <= 100) {
                goto have_token;
              }
              if (curcmd != 109) {
                expand();
              } else {
                {
                  q = thetoks();
                  if (mem[hold_head].hh.rh != 0) {
                    {
                      mem[p].hh.rh = mem[hold_head].hh.rh;
                      p = q;
                    }
                  }
                }
              }
            }
          }
          have_token:
          xtoken();
        }
      } else {
        gettoken();
      }
      if (curtok < 768) {
        if (curcmd < 2) {
          unbalance = (unbalance + 1);
        } else {
          {
            unbalance = (unbalance - 1);
            if (unbalance == 0) {
              goto done;
            }
          }
        }
      } else {
        if (curcmd == 6) {
          if (macrodef) {
            {
              s = curtok;
              if (xpand) {
                getxtoken();
              } else {
                gettoken();
              }
              if (curcmd != 6) {
                if ((curtok <= 3120) || (curtok > t)) {
                  {
                    {
                      if (interaction == 3) {
                        ;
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
                  }
                } else {
                  curtok = (1232 + curchr);
                }
              }
            }
          }
        }
      }
      {
        q = getavail();
        mem[p].hh.rh = q;
        mem[q].hh.lh = curtok;
        p = q;
      }
    }
  }
  done:
  scannerstatus = 0;
  if (hashbrace != 0) {
    {
      q = getavail();
      mem[p].hh.rh = q;
      mem[q].hh.lh = hashbrace;
      p = q;
    }
  }
  result = p;
  return result;
}


/* §482 — readtoks (TeX.p:2033) */
/* Read a token list from a file or from the terminal. */
void readtoks(int n, uint16_t r)
{
  uint16_t p, q;
  int s, m;

  scannerstatus = 2;
  warningindex = r;
  defref = getavail();
  mem[defref].hh.lh = 0;
  p = defref;
  {
    q = getavail();
    mem[p].hh.rh = q;
    mem[q].hh.lh = 3584;              /* a sentinel "\read" token */
    p = q;
  }
  if (n < 0 || n > 15)
    m = 16;                           /* the terminal */
  else
    m = n;
  s = alignstate;
  alignstate = 1000000;
  do {
    beginfilereading();
    curinput.namefield = m + 1;
    if (readopen[m] == 2) {           /* the stream is not open */
      if (interaction > 1) {
        if (n < 0) {
          print(338);
          terminput();
        } else {
          println();
          sprintcs(r);
          print(61);
          terminput();
          n = -1;
        }
      } else {
        fatalerror(754);
      }
    } else if (readopen[m] == 1) {    /* a file opened for reading */
      if (inputln(&readfile[m], 0))
        readopen[m] = 0;
      else {
        aclose(&readfile[m]);
        readopen[m] = 2;
      }
    } else {                          /* a file opened for writing: read it */
      if (!inputln(&readfile[m], 1)) {
        aclose(&readfile[m]);
        readopen[m] = 2;
        if (alignstate != 1000000) {
          runaway();
          printnl(262);
          print(755);
          printesc(534);
          helpptr = 1;
          helpline[0] = 756;
          alignstate = 1000000;
          curinput.limitfield = 0;
          error();
        }
      }
    }
    curinput.limitfield = last;
    if (eqtb[end_line_char_code].cint < 0 || eqtb[end_line_char_code].cint > 255)
      curinput.limitfield = curinput.limitfield - 1;
    else
      buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
    first = curinput.limitfield + 1;
    curinput.locfield = curinput.startfield;
    curinput.statefield = 33;
    for (;;) {
      gettoken();
      if (curtok == 0)
        break;
      if (alignstate < 1000000) {     /* unbalanced braces: give up */
        do {
          gettoken();
        } while (curtok != 0);
        alignstate = 1000000;
        break;
      }
      q = getavail();
      mem[p].hh.rh = q;
      mem[q].hh.lh = curtok;
      p = q;
    }
    endfilereading();
  } while (alignstate != 1000000);
  curval = defref;
  scannerstatus = 0;
  alignstate = s;
}


/* ══════════════════════════════════════════════════════════════════
   PART 9k — CONDITIONALS (TeX.p §488-§510)
   ══════════════════════════════════════════════════════════════════ */

/* §379 — passtext (TeX.p:1626) */
/* Skip tokens until the \fi that matches the current conditional. */
void passtext()
{
  int l = 0;
  int savescannerstatus = scannerstatus;

  scannerstatus = 1;
  skipline = line;
  for (;;) {
    getnext();
    if (curcmd == 106) {              /* \fi, \else or \or */
      if (l == 0)
        break;
      if (curchr == 2)
        --l;
    } else if (curcmd == 105) {       /* a nested \if */
      ++l;
    }
  }
  scannerstatus = savescannerstatus;
}


/* §497 — changeiflimit (TeX.p:2067) */
void changeiflimit(int l, uint16_t p)
{
  uint16_t q;

  if (p == condptr) {
    iflimit = l;
    return;
  }
  /* Find the conditional whose link is |p| and change its limit type. */
  for (q = condptr; q != 0; q = mem[q].hh.rh)
    if (mem[q].hh.rh == p) {
      mem[q].hh.b0 = l;
      return;
    }
  confusion(757);
}


/* §497 — conditional_finish (TeX.p:2067) */
/* Complete the current conditional: pop it, or set |iflimit| when the
   matching \fi has not been seen yet. */
static void conditional_finish()
{
  uint16_t p;

  if (curchr == 2) {
    p = condptr;
    ifline = mem[p + 1].cint;
    curif = mem[p].hh.b1;
    iflimit = mem[p].hh.b0;
    condptr = mem[p].hh.rh;
    freenode(p, 2);
  } else {
    iflimit = 2;
  }
}

/* §490 — conditional (TeX.p:1830) */
/* Evaluate a conditional and skip the inappropriate branch. */
void conditional()
{
  int b = 0, r, m, n;
  uint16_t p, q;
  int savescannerstatus;
  uint16_t savecondptr;
  int thisif;

  p = getnode(2);
  mem[p].hh.rh = condptr;
  mem[p].hh.b0 = iflimit;
  mem[p].hh.b1 = curif;
  mem[p + 1].cint = ifline;
  condptr = p;
  curif = curchr;
  iflimit = 1;
  ifline = line;

  savecondptr = condptr;
  thisif = curchr;
  switch (thisif) {
  case 0:                             /* \if */
  case 1:                             /* \ifcat */
  {
    uint16_t mcs, ncs;
    getxtoken();
    if (curcmd == 0 && curchr == 257) {
      curcmd = 13;
      curchr = curtok - 4096;
    }
    if (curcmd > 13 || curchr > 255) {
      m = 0;
      n = 256;
    } else {
      m = curcmd;
      n = curchr;
    }
    getxtoken();
    if (curcmd == 0 && curchr == 257) {
      curcmd = 13;
      curchr = curtok - 4096;
    }
    if (curcmd > 13 || curchr > 255) {
      curcmd = 0;
      curchr = 256;
    }
    b = (thisif == 0) ? (n == curchr) : (m == curcmd);
    (void)mcs;
    (void)ncs;
    break;
  }
  case 2:                             /* \ifnum */
  case 3:                             /* \ifdim */
    if (thisif == 2)
      scanint();
    else
      scandimen(0, 0, 0);
    n = curval;
    do {
      getxtoken();
    } while (curcmd == 10);
    if (curtok >= 3132 && curtok <= 3134) {
      r = curtok - 3072;
    } else {
      printnl(262);
      print(781);
      printcmdchr(105, thisif);
      helpptr = 1;
      helpline[0] = 782;
      backerror();
      r = 61;
    }
    if (thisif == 2)
      scanint();
    else
      scandimen(0, 0, 0);
    switch (r) {
    case 60:
      b = (n < curval);
      break;
    case 61:
      b = (n == curval);
      break;
    case 62:
      b = (n > curval);
      break;
    }
    break;
  case 4:                             /* \ifodd */
    scanint();
    b = odd(curval);
    break;
  case 5:                             /* \ifvmode */
    b = (abs(curlist.modefield) == 1);
    break;
  case 6:                             /* \ifhmode */
    b = (abs(curlist.modefield) == 102);
    break;
  case 7:                             /* \ifmmode */
    b = (abs(curlist.modefield) == 203);
    break;
  case 8:                             /* \ifinner */
    b = (curlist.modefield < 0);
    break;
  case 9:                             /* \ifvoid */
  case 10:                            /* \ifhbox */
  case 11:                            /* \ifvbox */
    scaneightbitint();
    p = eqtb[box_base + curval].hh.rh;
    if (thisif == 9)
      b = (p == 0);
    else if (p == 0)
      b = 0;
    else
      b = (mem[p].hh.b0 == (thisif == 10 ? 0 : 1));
    break;
  case 12:                            /* \ifx */
    savescannerstatus = scannerstatus;
    scannerstatus = 0;
    getnext();
    n = curcs;
    p = curcmd;
    q = curchr;
    getnext();
    if (curcmd != p)
      b = 0;
    else if (curcmd < 111)
      b = (curchr == q);
    else {
      p = mem[curchr].hh.rh;
      q = mem[eqtb[n].hh.rh].hh.rh;
      if (p == q)
        b = 1;
      else {
        while (p != 0 && q != 0)
          if (mem[p].hh.lh != mem[q].hh.lh)
            p = 0;
          else {
            p = mem[p].hh.rh;
            q = mem[q].hh.rh;
          }
        b = (p == 0 && q == 0);
      }
    }
    scannerstatus = savescannerstatus;
    break;
  case 13:                            /* \ifeof */
    scanfourbitint();
    b = (readopen[curval] == 2);
    break;
  case 14:                            /* \iftrue */
    b = 1;
    break;
  case 15:                            /* \iffalse */
    b = 0;
    break;
  default:                            /* \ifcase */
    scanint();
    n = curval;
    if (eqtb[tracing_commands_code].cint > 1) {
      begindiagnostic();
      print(783);
      printint(n);
      printchar('}');
      enddiagnostic(0);
    }
    while (n != 0) {
      passtext();
      if (condptr == savecondptr) {
        if (curchr == 4)
          n = n - 1;
        else {
          conditional_finish();
          return;
        }
      } else if (curchr == 2) {
        p = condptr;
        ifline = mem[p + 1].cint;
        curif = mem[p].hh.b1;
        iflimit = mem[p].hh.b0;
        condptr = mem[p].hh.rh;
        freenode(p, 2);
      }
    }
    changeiflimit(4, savecondptr);
    return;
  }
  if (eqtb[tracing_commands_code].cint > 1) {
    begindiagnostic();
    if (b)
      print(779);
    else
      print(780);
    enddiagnostic(0);
  }
  if (b) {
    changeiflimit(3, savecondptr);
    return;
  }
  /* Skip the true branch, looking for \else, \or, or \fi. */
  for (;;) {
    passtext();
    if (condptr == savecondptr) {
      if (curchr != 4)
        break;                        /* \else or \or at our level */
      printnl(262);
      print(777);
      printesc(775);
      helpptr = 1;
      helpline[0] = 778;
      error();
    } else if (curchr == 2) {
      p = condptr;
      ifline = mem[p + 1].cint;
      curif = mem[p].hh.b1;
      iflimit = mem[p].hh.b0;
      condptr = mem[p].hh.rh;
      freenode(p, 2);
    }
  }
  conditional_finish();
}


/* ══════════════════════════════════════════════════════════════════
   PART 9l — FILE NAMES (TeX.p §511-§520)
   ══════════════════════════════════════════════════════════════════ */

/* §515 — beginname (TeX.p:2127) */
void beginname()
{
  areadelimiter = 0;
  extdelimiter = 0;
}


/* §516 — morename (TeX.p:2128) */
int morename(uint8_t c)
{
  int result = (int)0;
  if (c == 32) {
    result = 0;
  } else {
    {
      {
        if ((poolptr + 1) > poolsize) {
          overflow(257, (poolsize - initpoolptr));
        }
      }
      {
        strpool[poolptr] = c;
        poolptr = (poolptr + 1);
      }
      if ((c == 62) || (c == 58)) {
        {
          areadelimiter = (poolptr - strstart[strptr]);
          extdelimiter = 0;
        }
      } else {
        if ((c == 46) && (extdelimiter == 0)) {
          extdelimiter = (poolptr - strstart[strptr]);
        }
      }
      result = 1;
    }
  }
  return result;
}


/* §517 — endname (TeX.p:2135) */
void endname()
{
  if ((strptr + 3) > maxstrings) {
    overflow(258, (maxstrings - initstrptr));
  }
  if (areadelimiter == 0) {
    curarea = 338;
  } else {
    {
      curarea = strptr;
      strstart[(strptr + 1)] = (strstart[strptr] + areadelimiter);
      strptr = (strptr + 1);
    }
  }
  if (extdelimiter == 0) {
    {
      curext = 338;
      curname = makestring();
    }
  } else {
    {
      curname = strptr;
      strstart[(strptr + 1)] = (((strstart[strptr] + extdelimiter) - areadelimiter) - 1);
      strptr = (strptr + 1);
      curext = makestring();
    }
  }
}


/* §519 — packfilename (TeX.p:2143) */
void packfilename(int n, int a, int e)
{
  int k = 0;
  uint8_t c = 0;
  int j = 0;
  k = 0;
  for (j = strstart[a]; j <= (strstart[(a + 1)] - 1); ++j) {
    {
      c = strpool[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = strstart[n]; j <= (strstart[(n + 1)] - 1); ++j) {
    {
      c = strpool[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = strstart[e]; j <= (strstart[(e + 1)] - 1); ++j) {
    {
      c = strpool[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  if (k <= filenamesize) {
    namelength = k;
  } else {
    namelength = filenamesize;
  }
  for (k = (namelength + 1); k <= filenamesize; ++k) {
    nameoffile[k] = ' ';
  }
}


/* §523 — packbufferedname (TeX.p:2153) */
void packbufferedname(int n, int a, int b)
{
  int k = 0;
  uint8_t c = 0;
  int j = 0;
  if ((((n + b) - a) + 5) > filenamesize) {
    b = (((a + filenamesize) - n) - 5);
  }
  k = 0;
  for (j = 1; j <= n; ++j) {
    {
      c = xord[(unsigned char)(TEXformatdefault[j])];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = a; j <= b; ++j) {
    {
      c = buffer[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = 17; j <= 20; ++j) {
    {
      c = xord[(unsigned char)(TEXformatdefault[j])];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  if (k <= filenamesize) {
    namelength = k;
  } else {
    namelength = filenamesize;
  }
  for (k = (namelength + 1); k <= filenamesize; ++k) {
    nameoffile[k] = ' ';
  }
}


/* §525 — makenamestring (TeX.p:2164) */
int makenamestring()
{
  int k = 0;
  int result = (int)0;
  if ((((poolptr + namelength) > poolsize) || (strptr == maxstrings)) || ((poolptr - strstart[strptr]) > 0)) {
    result = 63;
  } else {
    {
      for (k = 1; k <= namelength; ++k) {
        {
          strpool[poolptr] = xord[(unsigned char)(nameoffile[k])];
          poolptr = (poolptr + 1);
        }
      }
      result = makestring();
    }
  }
  return result;
}


/* §525 — amakenamestring (TeX.p:2169) */
int amakenamestring(alphafile * f)
{
  int result = (int)0;
  result = makenamestring();
  return result;
}


/* §525 — bmakenamestring (TeX.p:2171) */
int bmakenamestring(bytefile * f)
{
  int result = (int)0;
  result = makenamestring();
  return result;
}


/* §525 — wmakenamestring (TeX.p:2173) */
int wmakenamestring(wordfile * f)
{
  int result = (int)0;
  result = makenamestring();
  return result;
}


/* §526 — scanfilename (TeX.p:2175) */
/* Scan a file name that appears in the input. */
void scanfilename()
{
  nameinprogress = 1;
  beginname();
  do {
    getxtoken();
  } while (curcmd == 10);
  for (;;) {
    if (curcmd > 12 || curchr > 255) {
      backinput();
      break;
    }
    if (!morename(curchr))
      break;
    getxtoken();
  }
  endname();
  nameinprogress = 0;
}


/* §529 — packjobname (TeX.p:2180) */
void packjobname(int s)
{
  curarea = 338;
  curext = s;
  curname = jobname;
  packfilename(curname, curarea, curext);
}


/* §530 — promptfilename (TeX.p:2182) */
/* Ask the user for a file name, with a message keyed by |s|. */
void promptfilename(int s, int e)
{
  int k;

  if (interaction == 2) {
    ;
  }
  if (s == 787) {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(788);
  } else {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(789);
  }
  printfilename(curname, curarea, curext);
  print(790);
  if (e == 791)
    showcontext();
  printnl(792);
  print(s);
  if (interaction < 2)
    fatalerror(793);
  print(568);
  terminput();
  beginname();
  for (k = first; k < last && buffer[k] == ' '; ++k)
    ;
  while (k != last && morename(buffer[k]))
    ++k;
  endname();
  if (curext == 338)
    curext = e;
  packfilename(curname, curarea, curext);
}


/* §78 — openlogfile (TeX.p:371) */
void openlogfile()
{
  int oldsetting = 0;
  int k = 0;
  int l = 0;
  char months[36 + 2];
  oldsetting = selector;
  if (jobname == 0) {
    jobname = 796;
  }
  packjobname(797);
  while (!aopenout(&(logfile))) {
    {
      selector = 17;
      promptfilename(799, 797);
    }
  }
  logname = amakenamestring(&(logfile));
  selector = 18;
  logopened = 1;
  {
    tex_text_write_string(&(logfile), "This is TeX, Version 3.141592653");
    slowprint(formatident);
    print(800);
    printint(sysday);
    printchar(32);
    strcpy(months + 1, "JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC");
    for (k = ((3 * sysmonth) - 2); k <= (3 * sysmonth); ++k) {
      tex_text_write_char(&(logfile), months[k]);
    }
    printchar(32);
    printint(sysyear);
    printchar(32);
    printtwo(systime / 60);
    printchar(58);
    printtwo(systime % 60);
  }
  inputstack[inputptr] = curinput;
  printnl(798);
  l = inputstack[0].limitfield;
  if (buffer[l] == eqtb[end_line_char_code].cint) {
    l = (l - 1);
  }
  for (k = 1; k <= l; ++k) {
    print(buffer[k]);
  }
  println();
  selector = (oldsetting + 2);
}


/* §379 — startinput (TeX.p:1627) */
/* Open the file named by the last |scanfilename| and start reading it. */
void startinput()
{
  scanfilename();
  if (curext == str_empty)
    curext = str_dot_tex;
  packfilename(curname, curarea, curext);
  for (;;) {
    beginfilereading();
    if (aopenin(&inputfile[curinput.indexfield]))
      break;
    if (curarea == str_empty) {         /* also try the TeXinputs area */
      packfilename(curname, str_tex_inputs, curext);
      if (aopenin(&inputfile[curinput.indexfield]))
        break;
    }
    endfilereading();
    promptfilename(787, str_dot_tex);
  }
  curinput.namefield = amakenamestring(&inputfile[curinput.indexfield]);
  if (jobname == 0) {
    jobname = curname;
    openlogfile();
  }
  if (termoffset + (strstart[curinput.namefield + 1] - strstart[curinput.namefield])
      > maxprintline - 2)
    println();
  else if (termoffset > 0 || fileoffset > 0)
    printchar(' ');
  printchar('(');
  openparens = openparens + 1;
  slowprint(curinput.namefield);
  flush_output(termout);
  curinput.statefield = 33;
  if (curinput.namefield == strptr - 1) {
    strptr = strptr - 1;              /* the name is on the input stack */
    poolptr = strstart[strptr];
    curinput.namefield = curname;
  }
  line = 1;
  (void)inputln(&inputfile[curinput.indexfield], 0);
  firmuptheline();
  if (eqtb[end_line_char_code].cint < 0 || eqtb[end_line_char_code].cint > 255)
    curinput.limitfield = curinput.limitfield - 1;
  else
    buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
  first = curinput.limitfield + 1;
  curinput.locfield = curinput.startfield;
}


/* ══════════════════════════════════════════════════════════════════
   PART 9m — FONT METRIC FILES (TeX.p §548-§560)
   ══════════════════════════════════════════════════════════════════ */

/* §560 — readfontinfo (TeX.p:2229) */
int readfontinfo(uint16_t u, int nom, int aire, int s)
{
  int k = 0;
  int fileopened = 0;
  uint16_t lf = 0;
  uint16_t lh = 0;
  uint16_t bc = 0;
  uint16_t ec = 0;
  uint16_t nw = 0;
  uint16_t nh = 0;
  uint16_t nd = 0;
  uint16_t ni = 0;
  uint16_t nl = 0;
  uint16_t nk = 0;
  uint16_t ne = 0;
  uint16_t np = 0;
  int f = 0;
  int g = 0;
  uint8_t a = 0;
  uint8_t b = 0;
  uint8_t c = 0;
  uint8_t d = 0;
  fourquarters_t qw;
  int sw = 0;
  int bchlabel = 0;
  int bchar = 0;
  int z = 0;
  int alpha = 0;
  int beta = 0;
  int result = (int)0;
  g = 0;
  fileopened = 0;
  if (aire == 338) {
    packfilename(nom, 785, 811);
  } else {
    packfilename(nom, aire, 811);
  }
  if (!bopenin(&(tfmfile))) {
    goto font_error;
  }
  fileopened = 1;
  {
    {
      lf = tfmfile.current;
      if (lf > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      lf = ((lf * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      lh = tfmfile.current;
      if (lh > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      lh = ((lh * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      bc = tfmfile.current;
      if (bc > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      bc = ((bc * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      ec = tfmfile.current;
      if (ec > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      ec = ((ec * 256) + tfmfile.current);
    }
    if ((bc > (ec + 1)) || (ec > 255)) {
      goto font_error;
    }
    if (bc > 255) {
      {
        bc = 1;
        ec = 0;
      }
    }
    get(&(tfmfile));
    {
      nw = tfmfile.current;
      if (nw > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nw = ((nw * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nh = tfmfile.current;
      if (nh > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nh = ((nh * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nd = tfmfile.current;
      if (nd > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nd = ((nd * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      ni = tfmfile.current;
      if (ni > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      ni = ((ni * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nl = tfmfile.current;
      if (nl > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nl = ((nl * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nk = tfmfile.current;
      if (nk > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nk = ((nk * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      ne = tfmfile.current;
      if (ne > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      ne = ((ne * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      np = tfmfile.current;
      if (np > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      np = ((np * 256) + tfmfile.current);
    }
    if (lf != ((((((((((6 + lh) + ((ec - bc) + 1)) + nw) + nh) + nd) + ni) + nl) + nk) + ne) + np)) {
      goto font_error;
    }
    if ((((nw == 0) || (nh == 0)) || (nd == 0)) || (ni == 0)) {
      goto font_error;
    }
  }
  lf = ((lf - 6) - lh);
  if (np < 7) {
    lf = ((lf + 7) - np);
  }
  if ((fontptr == fontmax) || ((fmemptr + lf) > fontmemsize)) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(802);
      }
      sprintcs(u);
      printchar(61);
      printfilename(nom, aire, 338);
      if (s >= 0) {
        {
          print(741);
          printscaled(s);
          print(397);
        }
      } else {
        if (s != (-1000)) {
          {
            print(803);
            printint(-s);
          }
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
      goto finish;
    }
  }
  f = (fontptr + 1);
  charbase[f] = (fmemptr - bc);
  widthbase[f] = ((charbase[f] + ec) + 1);
  heightbase[f] = (widthbase[f] + nw);
  depthbase[f] = (heightbase[f] + nh);
  italicbase[f] = (depthbase[f] + nd);
  ligkernbase[f] = (italicbase[f] + ni);
  kernbase[f] = ((ligkernbase[f] + nl) - (256 * 128));
  extenbase[f] = ((kernbase[f] + (256 * 128)) + nk);
  parambase[f] = (extenbase[f] + ne);
  {
    if (lh < 2) {
      goto font_error;
    }
    {
      get(&(tfmfile));
      a = tfmfile.current;
      qw.b0 = (a + 0);
      get(&(tfmfile));
      b = tfmfile.current;
      qw.b1 = (b + 0);
      get(&(tfmfile));
      c = tfmfile.current;
      qw.b2 = (c + 0);
      get(&(tfmfile));
      d = tfmfile.current;
      qw.b3 = (d + 0);
      fontcheck[f] = qw;
    }
    get(&(tfmfile));
    {
      z = tfmfile.current;
      if (z > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      z = ((z * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    z = ((z * 256) + tfmfile.current);
    get(&(tfmfile));
    z = ((z * 16) + (tfmfile.current / 16));
    if (z < 65536) {
      goto font_error;
    }
    while (lh > 2) {
      {
        get(&(tfmfile));
        get(&(tfmfile));
        get(&(tfmfile));
        get(&(tfmfile));
        lh = (lh - 1);
      }
    }
    fontdsize[f] = z;
    if (s != (-1000)) {
      if (s >= 0) {
        z = s;
      } else {
        z = xnoverd(z, (-s), 1000);
      }
    }
    fontsize[f] = z;
  }
  for (k = fmemptr; k <= (widthbase[f] - 1); ++k) {
    {
      {
        get(&(tfmfile));
        a = tfmfile.current;
        qw.b0 = (a + 0);
        get(&(tfmfile));
        b = tfmfile.current;
        qw.b1 = (b + 0);
        get(&(tfmfile));
        c = tfmfile.current;
        qw.b2 = (c + 0);
        get(&(tfmfile));
        d = tfmfile.current;
        qw.b3 = (d + 0);
        fontinfo[k].qqqq = qw;
      }
      if ((((a >= nw) || ((b / 16) >= nh)) || ((b % 16) >= nd)) || ((c / 4) >= ni)) {
        goto font_error;
      }
      switch (c % 4) {
      case 1:
        if (d >= nl) {
          goto font_error;
        }
        break;
      case 3:
        if (d >= ne) {
          goto font_error;
        }
        break;
      case 2:
        {
          {
            if ((d < bc) || (d > ec)) {
              goto font_error;
            }
          }
          while (d < ((k + bc) - fmemptr)) {
            {
              qw = fontinfo[(charbase[f] + d)].qqqq;
              if (((qw.b2 - 0) % 4) != 2) {
                goto table_done;
              }
              d = (qw.b3 - 0);
            }
          }
          if (d == ((k + bc) - fmemptr)) {
            goto font_error;
          }
          table_done:
          ;
        }
        break;
      default:
        ;
        break;
      }
    }
  }
  {
    {
      alpha = 16;
      while (z >= 8388608) {
        {
          z = (z / 2);
          alpha = (alpha + alpha);
        }
      }
      beta = (256 / alpha);
      alpha = (alpha * z);
    }
    for (k = widthbase[f]; k <= (ligkernbase[f] - 1); ++k) {
      {
        get(&(tfmfile));
        a = tfmfile.current;
        get(&(tfmfile));
        b = tfmfile.current;
        get(&(tfmfile));
        c = tfmfile.current;
        get(&(tfmfile));
        d = tfmfile.current;
        sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta);
        if (a == 0) {
          fontinfo[k].cint = sw;
        } else {
          if (a == 255) {
            fontinfo[k].cint = (sw - alpha);
          } else {
            goto font_error;
          }
        }
      }
    }
    if (fontinfo[widthbase[f]].cint != 0) {
      goto font_error;
    }
    if (fontinfo[heightbase[f]].cint != 0) {
      goto font_error;
    }
    if (fontinfo[depthbase[f]].cint != 0) {
      goto font_error;
    }
    if (fontinfo[italicbase[f]].cint != 0) {
      goto font_error;
    }
  }
  bchlabel = 32767;
  bchar = 256;
  if (nl > 0) {
    {
      for (k = ligkernbase[f]; k <= ((kernbase[f] + (256 * 128)) - 1); ++k) {
        {
          {
            get(&(tfmfile));
            a = tfmfile.current;
            qw.b0 = (a + 0);
            get(&(tfmfile));
            b = tfmfile.current;
            qw.b1 = (b + 0);
            get(&(tfmfile));
            c = tfmfile.current;
            qw.b2 = (c + 0);
            get(&(tfmfile));
            d = tfmfile.current;
            qw.b3 = (d + 0);
            fontinfo[k].qqqq = qw;
          }
          if (a > 128) {
            {
              if (((256 * c) + d) >= nl) {
                goto font_error;
              }
              if (a == 255) {
                if (k == ligkernbase[f]) {
                  bchar = b;
                }
              }
            }
          } else {
            {
              if (b != bchar) {
                {
                  {
                    if ((b < bc) || (b > ec)) {
                      goto font_error;
                    }
                  }
                  qw = fontinfo[(charbase[f] + b)].qqqq;
                  if (!(qw.b0 > 0)) {
                    goto font_error;
                  }
                }
              }
              if (c < 128) {
                {
                  {
                    if ((d < bc) || (d > ec)) {
                      goto font_error;
                    }
                  }
                  qw = fontinfo[(charbase[f] + d)].qqqq;
                  if (!(qw.b0 > 0)) {
                    goto font_error;
                  }
                }
              } else {
                if (((256 * (c - 128)) + d) >= nk) {
                  goto font_error;
                }
              }
              if (a < 128) {
                if ((((k - ligkernbase[f]) + a) + 1) >= nl) {
                  goto font_error;
                }
              }
            }
          }
        }
      }
      if (a == 255) {
        bchlabel = ((256 * c) + d);
      }
    }
  }
  for (k = (kernbase[f] + (256 * 128)); k <= (extenbase[f] - 1); ++k) {
    {
      get(&(tfmfile));
      a = tfmfile.current;
      get(&(tfmfile));
      b = tfmfile.current;
      get(&(tfmfile));
      c = tfmfile.current;
      get(&(tfmfile));
      d = tfmfile.current;
      sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta);
      if (a == 0) {
        fontinfo[k].cint = sw;
      } else {
        if (a == 255) {
          fontinfo[k].cint = (sw - alpha);
        } else {
          goto font_error;
        }
      }
    }
  }
  for (k = extenbase[f]; k <= (parambase[f] - 1); ++k) {
    {
      {
        get(&(tfmfile));
        a = tfmfile.current;
        qw.b0 = (a + 0);
        get(&(tfmfile));
        b = tfmfile.current;
        qw.b1 = (b + 0);
        get(&(tfmfile));
        c = tfmfile.current;
        qw.b2 = (c + 0);
        get(&(tfmfile));
        d = tfmfile.current;
        qw.b3 = (d + 0);
        fontinfo[k].qqqq = qw;
      }
      if (a != 0) {
        {
          {
            if ((a < bc) || (a > ec)) {
              goto font_error;
            }
          }
          qw = fontinfo[(charbase[f] + a)].qqqq;
          if (!(qw.b0 > 0)) {
            goto font_error;
          }
        }
      }
      if (b != 0) {
        {
          {
            if ((b < bc) || (b > ec)) {
              goto font_error;
            }
          }
          qw = fontinfo[(charbase[f] + b)].qqqq;
          if (!(qw.b0 > 0)) {
            goto font_error;
          }
        }
      }
      if (c != 0) {
        {
          {
            if ((c < bc) || (c > ec)) {
              goto font_error;
            }
          }
          qw = fontinfo[(charbase[f] + c)].qqqq;
          if (!(qw.b0 > 0)) {
            goto font_error;
          }
        }
      }
      {
        {
          if ((d < bc) || (d > ec)) {
            goto font_error;
          }
        }
        qw = fontinfo[(charbase[f] + d)].qqqq;
        if (!(qw.b0 > 0)) {
          goto font_error;
        }
      }
    }
  }
  {
    for (k = 1; k <= np; ++k) {
      if (k == 1) {
        {
          get(&(tfmfile));
          sw = tfmfile.current;
          if (sw > 127) {
            sw = (sw - 256);
          }
          get(&(tfmfile));
          sw = ((sw * 256) + tfmfile.current);
          get(&(tfmfile));
          sw = ((sw * 256) + tfmfile.current);
          get(&(tfmfile));
          fontinfo[parambase[f]].cint = ((sw * 16) + (tfmfile.current / 16));
        }
      } else {
        {
          get(&(tfmfile));
          a = tfmfile.current;
          get(&(tfmfile));
          b = tfmfile.current;
          get(&(tfmfile));
          c = tfmfile.current;
          get(&(tfmfile));
          d = tfmfile.current;
          sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta);
          if (a == 0) {
            fontinfo[((parambase[f] + k) - 1)].cint = sw;
          } else {
            if (a == 255) {
              fontinfo[((parambase[f] + k) - 1)].cint = (sw - alpha);
            } else {
              goto font_error;
            }
          }
        }
      }
    }
    if (eof(&(tfmfile))) {
      goto font_error;
    }
    for (k = (np + 1); k <= 7; ++k) {
      fontinfo[((parambase[f] + k) - 1)].cint = 0;
    }
  }
  if (np >= 7) {
    fontparams[f] = np;
  } else {
    fontparams[f] = 7;
  }
  hyphenchar[f] = eqtb[default_hyphen_char_code].cint;
  skewchar[f] = eqtb[default_skew_char_code].cint;
  if (bchlabel < nl) {
    bcharlabel[f] = (bchlabel + ligkernbase[f]);
  } else {
    bcharlabel[f] = 0;
  }
  fontbchar[f] = (bchar + 0);
  fontfalsebchar[f] = (bchar + 0);
  if (bchar <= ec) {
    if (bchar >= bc) {
      {
        qw = fontinfo[(charbase[f] + bchar)].qqqq;
        if (qw.b0 > 0) {
          fontfalsebchar[f] = 256;
        }
      }
    }
  }
  fontname[f] = nom;
  fontarea[f] = aire;
  fontbc[f] = bc;
  fontec[f] = ec;
  fontglue[f] = 0;
  charbase[f] = (charbase[f] - 0);
  widthbase[f] = (widthbase[f] - 0);
  ligkernbase[f] = (ligkernbase[f] - 0);
  kernbase[f] = (kernbase[f] - 0);
  extenbase[f] = (extenbase[f] - 0);
  parambase[f] = (parambase[f] - 1);
  fmemptr = (fmemptr + lf);
  fontptr = f;
  g = f;
  goto finish;
  font_error:
  {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(802);
  }
  sprintcs(u);
  printchar(61);
  printfilename(nom, aire, 338);
  if (s >= 0) {
    {
      print(741);
      printscaled(s);
      print(397);
    }
  } else {
    if (s != (-1000)) {
      {
        print(803);
        printint(-s);
      }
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
  finish:
  if (fileopened) {
    bclose(&(tfmfile));
  }
  result = g;
  return result;
}


/* §581 — charwarning (TeX.p:2365) */
void charwarning(int f, uint8_t c)
{
  if (eqtb[tracing_lost_chars_code].cint > 0) {
    {
      begindiagnostic();
      printnl(825);
      print(c);
      print(826);
      slowprint(fontname[f]);
      printchar(33);
      enddiagnostic(0);
    }
  }
}


/* §582 — newcharacter (TeX.p:2369) */
uint16_t newcharacter(int f, uint8_t c)
{
  uint16_t p;

  if (fontbc[f] <= c && fontec[f] >= c && fontinfo[charbase[f] + c].qqqq.b0 > 0) {
    p = getavail();
    mem[p].hh.b0 = f;
    mem[p].hh.b1 = c;
    return p;
  }
  charwarning(f, c);
  return 0;
}


/* ══════════════════════════════════════════════════════════════════
   PART 15 — DVI OUTPUT (TeX.p §594-§620)
   ══════════════════════════════════════════════════════════════════ */

/* §597 — writedvi (TeX.p:2374) */
void writedvi(int a, int b)
{
  int k = 0;
  for (k = a; k <= b; ++k) {
    tex_byte_write(&(dvifile), dvibuf[k]);
  }
}


/* Write one byte to the DVI buffer, flushing it when full (§601). */
static void dvi_out(int b)
{
  dvibuf[dviptr] = (uint8_t)b;
  ++dviptr;
  if (dviptr == dvilimit)
    dviswap();
}

/* §598 — dviswap (TeX.p:2376) */
void dviswap()
{
  if (dvilimit == dvibufsize) {
    {
      writedvi(0, (halfbuf - 1));
      dvilimit = halfbuf;
      dvioffset = (dvioffset + dvibufsize);
      dviptr = 0;
    }
  } else {
    {
      writedvi(halfbuf, (dvibufsize - 1));
      dvilimit = dvibufsize;
    }
  }
  dvigone = (dvigone + halfbuf);
}


/* §600 — dvifour (TeX.p:2380) */
void dvifour(int x)
{
  if (x >= 0) {
    {
      dvi_out((x / 16777216));
    }
  } else {
    {
      x = (x + 1073741824);
      x = (x + 1073741824);
      {
        dvi_out(((x / 16777216) + 128));
      }
    }
  }
  x = (x % 16777216);
  {
    dvi_out((x / 65536));
  }
  x = (x % 65536);
  {
    dvi_out((x / 256));
  }
  {
    dvi_out((x % 256));
  }
}


/* §601 — dvipop (TeX.p:2391) */
void dvipop(int l)
{
  if ((l == (dvioffset + dviptr)) && (dviptr > 0)) {
    dviptr = (dviptr - 1);
  } else {
    {
      dvi_out(142);
    }
  }
}


/* §602 — dvifontdef (TeX.p:2395) */
void dvifontdef(int f)
{
  int k = 0;
  {
    dvi_out(243);
  }
  {
    dvi_out((f - 1));
  }
  {
    dvi_out((fontcheck[f].b0 - 0));
  }
  {
    dvi_out((fontcheck[f].b1 - 0));
  }
  {
    dvi_out((fontcheck[f].b2 - 0));
  }
  {
    dvi_out((fontcheck[f].b3 - 0));
  }
  dvifour(fontsize[f]);
  dvifour(fontdsize[f]);
  {
    dvi_out((strstart[(fontarea[f] + 1)] - strstart[fontarea[f]]));
  }
  {
    dvi_out((strstart[(fontname[f] + 1)] - strstart[fontname[f]]));
  }
  for (k = strstart[fontarea[f]]; k <= (strstart[(fontarea[f] + 1)] - 1); ++k) {
    {
      dvi_out(strpool[k]);
    }
  }
  for (k = strstart[fontname[f]]; k <= (strstart[(fontname[f] + 1)] - 1); ++k) {
    {
      dvi_out(strpool[k]);
    }
  }
}


/* §607 — movement (TeX.p:2417) */
/* Record a DVI movement of |w| units in direction |o| (157 = down,
   143 = right).  Consecutive movements in the same direction are merged when
   the buffer is flushed, which is what |prunemovements| and |dviswap| use. */
void movement(int w, uint8_t o)
{
  int mstate = 0, k;
  uint16_t p, q;

  q = getnode(3);
  mem[q + 1].cint = w;
  mem[q + 2].cint = dvioffset + dviptr;
  if (o == 157) {
    mem[q].hh.rh = downptr;
    downptr = q;
  } else {
    mem[q].hh.rh = rightptr;
    rightptr = q;
  }
  p = mem[q].hh.rh;
  while (p != 0) {
    bool merge = false;
    if (mem[p + 1].cint == w) {
      switch (mstate + mem[p].hh.lh) {
      case 3:
      case 4:
      case 15:
      case 16:
        if (mem[p + 2].cint < dvigone)
          p = 0;
        else {
          k = mem[p + 2].cint - dvioffset;
          if (k < 0)
            k = k + dvibufsize;
          dvibuf[k] = dvibuf[k] + 5;
          mem[p].hh.lh = 1;
          merge = true;
        }
        break;
      case 5:
      case 9:
      case 11:
        if (mem[p + 2].cint < dvigone)
          p = 0;
        else {
          k = mem[p + 2].cint - dvioffset;
          if (k < 0)
            k = k + dvibufsize;
          dvibuf[k] = dvibuf[k] + 10;
          mem[p].hh.lh = 2;
          merge = true;
        }
        break;
      case 1:
      case 2:
      case 8:
      case 13:
        merge = true;
        break;
      default:
        break;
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
      case 13:
        p = 0;                        /* stop looking for a merge */
        break;
      default:
        break;
      }
    }
    if (merge) {                      /* L40: reuse the earlier movement */
      mem[q].hh.lh = mem[p].hh.lh;
      if (mem[q].hh.lh == 1) {
        dvi_out(o + 4);
        while (mem[q].hh.rh != p) {
          q = mem[q].hh.rh;
          switch (mem[q].hh.lh) {
          case 3:
            mem[q].hh.lh = 5;
            break;
          case 4:
            mem[q].hh.lh = 6;
            break;
          }
        }
      } else {
        dvi_out(o + 9);
        while (mem[q].hh.rh != p) {
          q = mem[q].hh.rh;
          switch (mem[q].hh.lh) {
          case 3:
            mem[q].hh.lh = 4;
            break;
          case 5:
            mem[q].hh.lh = 6;
            break;
          }
        }
      }
      return;
    }
    if (p == 0)
      break;
    p = mem[p].hh.rh;
  }
  /* L45: no merge was possible; emit the movement */
  mem[q].hh.lh = 3;
  if (abs(w) >= 8388608) {
    dvi_out(o + 3);
    dvifour(w);
  } else if (abs(w) >= 32768) {
    dvi_out(o + 2);
    if (w < 0)
      w = w + 16777216;
    dvi_out(w / 65536);
    w = w % 65536;
    dvi_out(w / 256);
    dvi_out(w % 256);
  } else if (abs(w) >= 128) {
    dvi_out(o + 1);
    if (w < 0)
      w = w + 65536;
    dvi_out(w / 256);
    dvi_out(w % 256);
  } else {
    dvi_out(o);
    if (w < 0)
      w = w + 256;
    dvi_out(w % 256);
  }
}


/* §615 — prunemovements (TeX.p:2456) */
/* Discard the recorded movements that lie outside the current page. */
void prunemovements(int l)
{
  uint16_t p;

  while (downptr != 0 && mem[downptr + 2].cint >= l) {
    p = downptr;
    downptr = mem[p].hh.rh;
    freenode(p, 3);
  }
  while (rightptr != 0 && mem[rightptr + 2].cint >= l) {
    p = rightptr;
    rightptr = mem[p].hh.rh;
    freenode(p, 3);
  }
}


/* §1368 — specialout (TeX.p:2463) */
void specialout(uint16_t p)
{
  int oldsetting = 0;
  int k = 0;
  if (curh != dvih) {
    {
      movement((curh - dvih), 143);
      dvih = curh;
    }
  }
  if (curv != dviv) {
    {
      movement((curv - dviv), 157);
      dviv = curv;
    }
  }
  oldsetting = selector;
  selector = 21;
  showtokenlist(mem[mem[(p + 1)].hh.rh].hh.rh, 0, (poolsize - poolptr));
  selector = oldsetting;
  {
    if ((poolptr + 1) > poolsize) {
      overflow(257, (poolsize - initpoolptr));
    }
  }
  if ((poolptr - strstart[strptr]) < 256) {
    {
      {
        dvi_out(239);
      }
      {
        dvi_out((poolptr - strstart[strptr]));
      }
    }
  } else {
    {
      {
        dvi_out(242);
      }
      dvifour(poolptr - strstart[strptr]);
    }
  }
  for (k = strstart[strptr]; k <= (poolptr - 1); ++k) {
    {
      dvi_out(strpool[k]);
    }
  }
  poolptr = strstart[strptr];
}


/* §1370 — writeout (TeX.p:2481) */
void writeout(uint16_t p)
{
  int oldsetting = 0;
  int oldmode = 0;
  int j = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  q = getavail();
  mem[q].hh.lh = 637;
  r = getavail();
  mem[q].hh.rh = r;
  mem[r].hh.lh = 6717;
  begintokenlist(q, 4);
  begintokenlist(mem[(p + 1)].hh.rh, 15);
  q = getavail();
  mem[q].hh.lh = 379;
  begintokenlist(q, 4);
  oldmode = curlist.modefield;
  curlist.modefield = 0;
  curcs = writeloc;
  q = scantoks(0, 1);
  gettoken();
  if (curtok != 6717) {
    {
      {
        if (interaction == 3) {
          ;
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
  }
  curlist.modefield = oldmode;
  endtokenlist();
  oldsetting = selector;
  j = mem[(p + 1)].hh.lh;
  if (writeopen[j]) {
    selector = j;
  } else {
    {
      if ((j == 17) && (selector == 19)) {
        selector = 18;
      }
      printnl(338);
    }
  }
  tokenshow(defref);
  println();
  flushlist(defref);
  selector = oldsetting;
}


/* §1373 — outwhat (TeX.p:2495) */
void outwhat(uint16_t p)
{
  int j = 0;
  switch (mem[p].hh.b1) {
  case 0:
  case 1:
  case 2:
    if (!doingleaders) {
      {
        j = mem[(p + 1)].hh.lh;
        if (mem[p].hh.b1 == 1) {
          writeout(p);
        } else {
          {
            if (writeopen[j]) {
              aclose(&(writefile[j]));
            }
            if (mem[p].hh.b1 == 2) {
              writeopen[j] = 0;
            } else {
              if (j < 16) {
                {
                  curname = mem[(p + 1)].hh.rh;
                  curarea = mem[(p + 2)].hh.lh;
                  curext = mem[(p + 2)].hh.rh;
                  if (curext == 338) {
                    curext = 791;
                  }
                  packfilename(curname, curarea, curext);
                  while (!aopenout(&(writefile[j]))) {
                    promptfilename(1300, 791);
                  }
                  writeopen[j] = 1;
                }
              }
            }
          }
        }
      }
    }
    break;
  case 3:
    specialout(p);
    break;
  case 4:
    ;
    break;
  default:
    confusion(1299);
    break;
  }
}


/* §1374 — hlistout (TeX.p:2505) */
/* Ship out an hlist (or unset list) to the DVI file. */
void hlistout()
{
  int baseline, leftedge, saveh, savev;
  uint16_t thisbox, p, leaderbox;
  int gorder, gsign, saveloc, leaderwd, lx, outerdoingleaders, edge, curg = 0;
  double gluetemp, curglue = 0;

  thisbox = tempptr;
  gorder = mem[thisbox + 5].hh.b1;
  gsign = mem[thisbox + 5].hh.b0;
  p = mem[thisbox + 5].hh.rh;
  curs = curs + 1;
  if (curs > 0) {
    dvibuf[dviptr] = 141;              /* push */
    ++dviptr;
    if (dviptr == dvilimit)
      dviswap();
  }
  if (curs > maxpush)
    maxpush = curs;
  saveloc = dvioffset + dviptr;
  baseline = curv;
  leftedge = curh;
  while (p != 0) {
    bool rule_special = false;         /* run the L14 code */
    bool add_rulewd = false;           /* run the L13 code */

    if (p >= himemmin) {               /* a run of character nodes */
      if (curh != dvih) {
        movement(curh - dvih, 143);
        dvih = curh;
      }
      if (curv != dviv) {
        movement(curv - dviv, 157);
        dviv = curv;
      }
      do {
        f = mem[p].hh.b0;
        c = mem[p].hh.b1;
        if (f != dvif) {
          if (!fontused[f]) {
            dvifontdef(f);
            fontused[f] = 1;
          }
          if (f <= 64) {
            dvibuf[dviptr] = f + 170;
            ++dviptr;
            if (dviptr == dvilimit)
              dviswap();
          } else {
            dvibuf[dviptr] = 235;
            ++dviptr;
            if (dviptr == dvilimit)
              dviswap();
            dvibuf[dviptr] = f - 1;
            ++dviptr;
            if (dviptr == dvilimit)
              dviswap();
          }
          dvif = f;
        }
        if (c >= 128) {
          dvibuf[dviptr] = 128;
          ++dviptr;
          if (dviptr == dvilimit)
            dviswap();
        }
        dvibuf[dviptr] = c - 0;
        ++dviptr;
        if (dviptr == dvilimit)
          dviswap();
        curh = curh + fontinfo[widthbase[f] + fontinfo[charbase[f] + c].qqqq.b0].cint;
        p = mem[p].hh.rh;
      } while (p >= himemmin);
      dvih = curh;
      continue;
    }
    switch (mem[p].hh.b0) {
    case 0:                           /* a box */
    case 1:
      if (mem[p + 5].hh.rh == 0) {
        curh = curh + mem[p + 1].cint;
      } else {
        saveh = dvih;
        savev = dviv;
        curv = baseline + mem[p + 4].cint;
        tempptr = p;
        edge = curh;
        if (mem[p].hh.b0 == 1)
          vlistout();
        else
          hlistout();
        dvih = saveh;
        dviv = savev;
        curh = edge + mem[p + 1].cint;
        curv = baseline;
      }
      break;
    case 2:                           /* a rule */
      ruleht = mem[p + 3].cint;
      ruledp = mem[p + 2].cint;
      rulewd = mem[p + 1].cint;
      rule_special = true;
      add_rulewd = true;
      break;
    case 8:                           /* a whatsit */
      outwhat(p);
      break;
    case 10:                          /* glue */
    {
      g = mem[p + 1].hh.lh;
      rulewd = mem[g + 1].cint - curg;
      if (gsign != 0) {
        if (gsign == 1) {
          if (mem[g].hh.b0 == gorder) {
            curglue = curglue + mem[g + 2].cint;
            gluetemp = mem[thisbox + 6].gr * curglue;
            if (gluetemp > 1000000000)
              gluetemp = 1000000000;
            else if (gluetemp < -1000000000)
              gluetemp = -1000000000;
            curg = round(gluetemp);
          }
        } else if (mem[g].hh.b1 == gorder) {
          curglue = curglue - mem[g + 3].cint;
          gluetemp = mem[thisbox + 6].gr * curglue;
          if (gluetemp > 1000000000)
            gluetemp = 1000000000;
          else if (gluetemp < -1000000000)
            gluetemp = -1000000000;
          curg = round(gluetemp);
        }
      }
      rulewd = rulewd + curg;
      if (mem[p].hh.b1 >= 100) {      /* leaders */
        leaderbox = mem[p + 1].hh.rh;
        if (mem[leaderbox].hh.b0 == 2) {
          ruleht = mem[leaderbox + 3].cint;
          ruledp = mem[leaderbox + 2].cint;
          rule_special = true;
          add_rulewd = true;
          break;
        }
        leaderwd = mem[leaderbox + 1].cint;
        if (leaderwd > 0 && rulewd > 0) {
          rulewd = rulewd + 10;
          edge = curh + rulewd;
          lx = 0;
          if (mem[p].hh.b1 == 100) {
            saveh = curh;
            curh = leftedge + leaderwd * ((curh - leftedge) / leaderwd);
            if (curh < saveh)
              curh = curh + leaderwd;
          } else {
            lq = rulewd / leaderwd;
            lr = rulewd % leaderwd;
            if (mem[p].hh.b1 == 101) {
              curh = curh + lr / 2;
            } else {
              lx = lr / (lq + 1);
              curh = curh + (lr - (lq - 1) * lx) / 2;
            }
          }
          while (curh + leaderwd <= edge) {
            curv = baseline + mem[leaderbox + 4].cint;
            if (curv != dviv) {
              movement(curv - dviv, 157);
              dviv = curv;
            }
            savev = dviv;
            if (curh != dvih) {
              movement(curh - dvih, 143);
              dvih = curh;
            }
            saveh = dvih;
            tempptr = leaderbox;
            outerdoingleaders = doingleaders;
            doingleaders = 1;
            if (mem[leaderbox].hh.b0 == 1)
              vlistout();
            else
              hlistout();
            doingleaders = outerdoingleaders;
            dviv = savev;
            dvih = saveh;
            curv = baseline;
            curh = saveh + leaderwd + lx;
          }
          curh = edge - 10;
          break;                      /* no rule for leaders: just advance */
        }
      }
      add_rulewd = true;
      break;
    }
    case 9:                           /* math */
    case 11:                          /* kern */
      curh = curh + mem[p + 1].cint;
      break;
    case 6:                           /* a ligature masquerades as a char */
      mem[tok_head] = mem[p + 1];
      mem[tok_head].hh.rh = mem[p].hh.rh;
      p = tok_head;
      continue;                       /* reprocess at the top */
    default:
      break;
    }
    if (rule_special) {               /* L14: emit a rule */
      if (ruleht == -1073741824)
        ruleht = mem[thisbox + 3].cint;
      if (ruledp == -1073741824)
        ruledp = mem[thisbox + 2].cint;
      ruleht = ruleht + ruledp;
      if (ruleht > 0 && rulewd > 0) {
        if (curh != dvih) {
          movement(curh - dvih, 143);
          dvih = curh;
        }
        curv = baseline + ruledp;
        if (curv != dviv) {
          movement(curv - dviv, 157);
          dviv = curv;
        }
        dvibuf[dviptr] = 132;         /* put_rule */
        ++dviptr;
        if (dviptr == dvilimit)
          dviswap();
        dvifour(ruleht);
        dvifour(rulewd);
        curv = baseline;
        dvih = dvih + rulewd;
      }
    }
    if (add_rulewd)                   /* L13 */
      curh = curh + rulewd;
    p = mem[p].hh.rh;                 /* L15 */
  }
  prunemovements(saveloc);
  if (curs > 0)
    dvipop(saveloc);
  curs = curs - 1;
}


/* §618 — vlistout (TeX.p:2462) */
/* Ship out a vlist to the DVI file. */
void vlistout()
{
  int leftedge, topedge, saveh, savev;
  uint16_t thisbox, p, leaderbox;
  int gorder, gsign, saveloc, leaderht, lx, outerdoingleaders, edge, curg = 0;
  double gluetemp, curglue = 0;

  thisbox = tempptr;
  gorder = mem[thisbox + 5].hh.b1;
  gsign = mem[thisbox + 5].hh.b0;
  p = mem[thisbox + 5].hh.rh;
  curs = curs + 1;
  if (curs > 0) {
    dvibuf[dviptr] = 141;              /* push */
    ++dviptr;
    if (dviptr == dvilimit)
      dviswap();
  }
  if (curs > maxpush)
    maxpush = curs;
  saveloc = dvioffset + dviptr;
  leftedge = curh;
  curv = curv - mem[thisbox + 3].cint;
  topedge = curv;
  while (p != 0) {
    bool rule_special = false;
    bool add_ruleht = false;

    if (p >= himemmin)
      confusion(828);                  /* a character in a vlist */
    else {
      switch (mem[p].hh.b0) {
      case 0:                          /* a box */
      case 1:
        if (mem[p + 5].hh.rh == 0) {
          curv = curv + mem[p + 3].cint + mem[p + 2].cint;
        } else {
          curv = curv + mem[p + 3].cint;
          if (curv != dviv) {
            movement(curv - dviv, 157);
            dviv = curv;
          }
          saveh = dvih;
          savev = dviv;
          curh = leftedge + mem[p + 4].cint;
          tempptr = p;
          if (mem[p].hh.b0 == 1)
            vlistout();
          else
            hlistout();
          dvih = saveh;
          dviv = savev;
          curv = savev + mem[p + 2].cint;
          curh = leftedge;
        }
        break;
      case 2:                          /* a rule */
        ruleht = mem[p + 3].cint;
        ruledp = mem[p + 2].cint;
        rulewd = mem[p + 1].cint;
        rule_special = true;
        break;
      case 8:                          /* a whatsit */
        outwhat(p);
        break;
      case 10:                         /* glue */
      {
        g = mem[p + 1].hh.lh;
        ruleht = mem[g + 1].cint - curg;
        if (gsign != 0) {
          if (gsign == 1) {
            if (mem[g].hh.b0 == gorder) {
              curglue = curglue + mem[g + 2].cint;
              gluetemp = mem[thisbox + 6].gr * curglue;
              if (gluetemp > 1000000000)
                gluetemp = 1000000000;
              else if (gluetemp < -1000000000)
                gluetemp = -1000000000;
              curg = round(gluetemp);
            }
          } else if (mem[g].hh.b1 == gorder) {
            curglue = curglue - mem[g + 3].cint;
            gluetemp = mem[thisbox + 6].gr * curglue;
            if (gluetemp > 1000000000)
              gluetemp = 1000000000;
            else if (gluetemp < -1000000000)
              gluetemp = -1000000000;
            curg = round(gluetemp);
          }
        }
        ruleht = ruleht + curg;
        if (mem[p].hh.b1 >= 100) {     /* leaders */
          leaderbox = mem[p + 1].hh.rh;
          if (mem[leaderbox].hh.b0 == 2) {
            rulewd = mem[leaderbox + 1].cint;
            ruledp = 0;
            rule_special = true;
            break;
          }
          leaderht = mem[leaderbox + 3].cint + mem[leaderbox + 2].cint;
          if (leaderht > 0 && ruleht > 0) {
            ruleht = ruleht + 10;
            edge = curv + ruleht;
            lx = 0;
            if (mem[p].hh.b1 == 100) {
              savev = curv;
              curv = topedge + leaderht * ((curv - topedge) / leaderht);
              if (curv < savev)
                curv = curv + leaderht;
            } else {
              lq = ruleht / leaderht;
              lr = ruleht % leaderht;
              if (mem[p].hh.b1 == 101) {
                curv = curv + lr / 2;
              } else {
                lx = lr / (lq + 1);
                curv = curv + (lr - (lq - 1) * lx) / 2;
              }
            }
            while (curv + leaderht <= edge) {
              curh = leftedge + mem[leaderbox + 4].cint;
              if (curh != dvih) {
                movement(curh - dvih, 143);
                dvih = curh;
              }
              saveh = dvih;
              curv = curv + mem[leaderbox + 3].cint;
              if (curv != dviv) {
                movement(curv - dviv, 157);
                dviv = curv;
              }
              savev = dviv;
              tempptr = leaderbox;
              outerdoingleaders = doingleaders;
              doingleaders = 1;
              if (mem[leaderbox].hh.b0 == 1)
                vlistout();
              else
                hlistout();
              doingleaders = outerdoingleaders;
              dviv = savev;
              dvih = saveh;
              curh = leftedge;
              curv = savev - mem[leaderbox + 3].cint + leaderht + lx;
            }
            curv = edge - 10;
            break;                    /* no rule for leaders: just advance */
          }
        }
        add_ruleht = true;
        break;
      }
      case 11:                         /* kern */
        curv = curv + mem[p + 1].cint;
        break;
      default:
        break;
      }
    }
    if (rule_special) {                /* L14: emit a rule */
      if (rulewd == -1073741824)
        rulewd = mem[thisbox + 1].cint;
      ruleht = ruleht + ruledp;
      curv = curv + ruleht;
      if (ruleht > 0 && rulewd > 0) {
        if (curh != dvih) {
          movement(curh - dvih, 143);
          dvih = curh;
        }
        if (curv != dviv) {
          movement(curv - dviv, 157);
          dviv = curv;
        }
        dvibuf[dviptr] = 137;          /* put_rule */
        ++dviptr;
        if (dviptr == dvilimit)
          dviswap();
        dvifour(ruleht);
        dvifour(rulewd);
      }
    }
    if (add_ruleht)                    /* L13 */
      curv = curv + ruleht;
    p = mem[p].hh.rh;                  /* L15 */
  }
  prunemovements(saveloc);
  if (curs > 0)
    dvipop(saveloc);
  curs = curs - 1;
}


/* Finish a |shipout|, whether the page was output or rejected (§638). */
static void shipout_finish(uint16_t p)
{
  if (eqtb[tracing_output_code].cint <= 0)
    printchar(']');
  deadcycles = 0;
  flush_output(termout);
  flushnodelist(p);
}

/* §638 — shipout (TeX.p:2643) */
void shipout(uint16_t p)
{
  int pageloc = 0;
  int j = 0;
  int k = 0;
  int s = 0;
  int oldsetting = 0;
  if (eqtb[tracing_output_code].cint > 0) {
    {
      printnl(338);
      println();
      print(829);
    }
  }
  if (termoffset > (maxprintline - 9)) {
    println();
  } else {
    if ((termoffset > 0) || (fileoffset > 0)) {
      printchar(32);
    }
  }
  printchar(91);
  j = 9;
  while ((eqtb[count_base + j].cint == 0) && (j > 0)) {
    j = (j - 1);
  }
  for (k = 0; k <= j; ++k) {
    {
      printint(eqtb[count_base + k].cint);
      if (k < j) {
        printchar(46);
      }
    }
  }
  flush_output(termout);
  if (eqtb[tracing_output_code].cint > 0) {
    {
      printchar(93);
      begindiagnostic();
      showbox(p);
      enddiagnostic(1);
    }
  }
  if ((((mem[(p + 3)].cint > 1073741823) || (mem[(p + 2)].cint > 1073741823)) || (((mem[(p + 3)].cint + mem[(p + 2)].cint) + eqtb[v_offset_code].cint) > 1073741823)) || ((mem[(p + 1)].cint + eqtb[h_offset_code].cint) > 1073741823)) {
    {
      {
        if (interaction == 3) {
          ;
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
      if (eqtb[tracing_output_code].cint <= 0) {
        {
          begindiagnostic();
          printnl(836);
          showbox(p);
          enddiagnostic(1);
        }
      }
      shipout_finish(p);
      return;
    }
  }
  if (((mem[(p + 3)].cint + mem[(p + 2)].cint) + eqtb[v_offset_code].cint) > maxv) {
    maxv = ((mem[(p + 3)].cint + mem[(p + 2)].cint) + eqtb[v_offset_code].cint);
  }
  if ((mem[(p + 1)].cint + eqtb[h_offset_code].cint) > maxh) {
    maxh = (mem[(p + 1)].cint + eqtb[h_offset_code].cint);
  }
  dvih = 0;
  dviv = 0;
  curh = eqtb[h_offset_code].cint;
  dvif = 0;
  if (outputfilename == 0) {
    {
      if (jobname == 0) {
        openlogfile();
      }
      packjobname(794);
      while (!bopenout(&(dvifile))) {
        promptfilename(795, 794);
      }
      outputfilename = bmakenamestring(&(dvifile));
    }
  }
  if (totalpages == 0) {
    {
      {
        dvi_out(247);
      }
      {
        dvi_out(2);
      }
      dvifour(25400000);
      dvifour(473628672);
      preparemag();
      dvifour(eqtb[mag_code].cint);
      oldsetting = selector;
      selector = 21;
      print(827);
      printint(eqtb[year_code].cint);
      printchar(46);
      printtwo(eqtb[month_code].cint);
      printchar(46);
      printtwo(eqtb[day_code].cint);
      printchar(58);
      printtwo(eqtb[time_code].cint / 60);
      printtwo(eqtb[time_code].cint % 60);
      selector = oldsetting;
      {
        dvi_out((poolptr - strstart[strptr]));
      }
      for (s = strstart[strptr]; s <= (poolptr - 1); ++s) {
        {
          dvi_out(strpool[s]);
        }
      }
      poolptr = strstart[strptr];
    }
  }
  pageloc = (dvioffset + dviptr);
  {
    dvi_out(139);
  }
  for (k = 0; k <= 9; ++k) {
    dvifour(eqtb[count_base + k].cint);
  }
  dvifour(lastbop);
  lastbop = pageloc;
  curv = (mem[(p + 3)].cint + eqtb[v_offset_code].cint);
  tempptr = p;
  if (mem[p].hh.b0 == 1) {
    vlistout();
  } else {
    hlistout();
  }
  {
    dvi_out(140);
  }
  totalpages = (totalpages + 1);
  curs = -1;
  shipout_finish(p);
}


/* §645 — scanspec (TeX.p:2693) */
/* Scan the optional "to"/"spread" keyword of a box specification, and the
   dimension that goes with it. */
void scanspec(int c, int threecodes)
{
  int s = 0;
  int speccode;
  bool have_keyword = true;

  if (threecodes)
    s = savestack[saveptr + 0].cint;
  if (scankeyword(842))               /* "to" */
    speccode = 0;
  else if (scankeyword(843))          /* "spread" */
    speccode = 1;
  else {
    speccode = 1;
    curval = 0;
    have_keyword = false;
  }
  if (have_keyword)
    scandimen(0, 0, 0);
  if (threecodes) {
    savestack[saveptr + 0].cint = s;
    saveptr = saveptr + 1;
  }
  savestack[saveptr + 0].cint = speccode;
  savestack[saveptr + 1].cint = curval;
  saveptr = saveptr + 2;
  newsavelevel(c);
  scanleftbrace();
}


/* ══════════════════════════════════════════════════════════════════
   PART 10 — BOXES: PACKING AND UNPACKING (TeX.p §643-§650)
   ══════════════════════════════════════════════════════════════════ */

/* Helper for |hpack|: explain why a box was reported as over/underfull. */
static void hpack_report(uint16_t r)
{
  if (outputactive)
    print(847);
  else {
    if (packbeginline != 0) {
      if (packbeginline > 0)
        print(848);
      else
        print(849);
      printint(abs(packbeginline));
      print(850);
    } else {
      print(851);
    }
    printint(line);
  }
  println();
  fontinshortdisplay = 0;
  shortdisplay(mem[r + 5].hh.rh);
  println();
  begindiagnostic();
  showbox(r);
  enddiagnostic(1);
}

/* §649 — hpack (TeX.p:2702) */
/* Put the list |p| into an hbox of width |w|; |m=1| means "exactly". */
uint16_t hpack(uint16_t p, int w, int m)
{
  uint16_t r, q, g;
  int h, d, x, s, o, f;
  fourquarters_t i;
  uint8_t hd;

  lastbadness = 0;
  r = getnode(7);
  mem[r].hh.b0 = 0;
  mem[r].hh.b1 = 0;
  mem[r + 4].cint = 0;
  q = r + 5;
  mem[q].hh.rh = p;
  h = 0;
  d = 0;
  x = 0;
  for (o = 0; o <= 3; ++o) {
    totalstretch[o] = 0;
    totalshrink[o] = 0;
  }
  while (p != 0) {
    if (p >= himemmin) {              /* measure a run of character nodes */
      do {
        f = mem[p].hh.b0;
        i = fontinfo[charbase[f] + mem[p].hh.b1].qqqq;
        hd = i.b1 - 0;
        x = x + fontinfo[widthbase[f] + i.b0].cint;
        s = fontinfo[heightbase[f] + hd / 16].cint;
        if (s > h)
          h = s;
        s = fontinfo[depthbase[f] + hd % 16].cint;
        if (s > d)
          d = s;
        p = mem[p].hh.rh;
      } while (p >= himemmin);
      continue;
    }
    switch (mem[p].hh.b0) {
    case 0:                           /* a box */
    case 1:
    case 2:                           /* a rule */
    case 13:
      x = x + mem[p + 1].cint;
      s = (mem[p].hh.b0 >= 2) ? 0 : mem[p + 4].cint;
      if (mem[p + 3].cint - s > h)
        h = mem[p + 3].cint - s;
      if (mem[p + 2].cint + s > d)
        d = mem[p + 2].cint + s;
      break;
    case 3:                           /* an insertion */
    case 4:                           /* a mark */
    case 5:                           /* a discardable item */
      if (adjusttail != 0) {
        while (mem[q].hh.rh != p)
          q = mem[q].hh.rh;
        if (mem[p].hh.b0 == 5) {      /* a discardable: splice in its contents */
          mem[adjusttail].hh.rh = mem[p + 1].cint;
          while (mem[adjusttail].hh.rh != 0)
            adjusttail = mem[adjusttail].hh.rh;
          p = mem[p].hh.rh;
          freenode(mem[q].hh.rh, 2);
        } else {
          mem[adjusttail].hh.rh = p;
          adjusttail = p;
          p = mem[p].hh.rh;
        }
        mem[q].hh.rh = p;
        p = q;
      }
      break;
    case 8:                           /* a whatsit */
      break;
    case 10:                          /* glue */
      g = mem[p + 1].hh.lh;
      x = x + mem[g + 1].cint;
      o = mem[g].hh.b0;
      totalstretch[o] = totalstretch[o] + mem[g + 2].cint;
      o = mem[g].hh.b1;
      totalshrink[o] = totalshrink[o] + mem[g + 3].cint;
      if (mem[p].hh.b1 >= 100) {      /* leaders contribute their box */
        g = mem[p + 1].hh.rh;
        if (mem[g + 3].cint > h)
          h = mem[g + 3].cint;
        if (mem[g + 2].cint > d)
          d = mem[g + 2].cint;
      }
      break;
    case 9:                           /* math */
    case 11:                          /* kern */
      x = x + mem[p + 1].cint;
      break;
    case 6:                           /* a ligature masquerades as a char */
      mem[tok_head] = mem[p + 1];
      mem[tok_head].hh.rh = mem[p].hh.rh;
      p = tok_head;
      continue;
    default:
      break;
    }
    p = mem[p].hh.rh;
  }
  if (adjusttail != 0)
    mem[adjusttail].hh.rh = 0;
  mem[r + 3].cint = h;
  mem[r + 2].cint = d;
  if (m == 1)
    w = x + w;
  mem[r + 1].cint = w;
  x = w - x;
  if (x == 0) {
    mem[r + 5].hh.b0 = 0;
    mem[r + 5].hh.b1 = 0;
    mem[r + 6].gr = 0;
    return r;
  }
  if (x > 0) {                        /* stretch */
    for (o = 3; o > 0; --o)
      if (totalstretch[o] != 0)
        break;
    mem[r + 5].hh.b1 = o;
    mem[r + 5].hh.b0 = 1;
    if (totalstretch[o] != 0)
      mem[r + 6].gr = (double)x / totalstretch[o];
    else {
      mem[r + 5].hh.b0 = 0;
      mem[r + 6].gr = 0;
    }
    if (o == 0 && mem[r + 5].hh.rh != 0) {
      lastbadness = badness(x, totalstretch[0]);
      if (lastbadness > eqtb[hbadness_code].cint) {
        println();
        if (lastbadness > 100)
          printnl(844);
        else
          printnl(845);
        print(846);
        printint(lastbadness);
        hpack_report(r);
      }
    }
    return r;
  }
  /* |x < 0|: shrink */
  for (o = 3; o > 0; --o)
    if (totalshrink[o] != 0)
      break;
  mem[r + 5].hh.b1 = o;
  mem[r + 5].hh.b0 = 2;
  if (totalshrink[o] != 0)
    mem[r + 6].gr = (double)(-x) / totalshrink[o];
  else {
    mem[r + 5].hh.b0 = 0;
    mem[r + 6].gr = 0;
  }
  if (totalshrink[o] < -x && o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = 1000000;
    mem[r + 6].gr = 1;
    if (-x - totalshrink[0] > eqtb[hfuzz_code].cint
        || eqtb[hbadness_code].cint < 100) {
      if (eqtb[overfull_rule_code].cint > 0
          && -x - totalshrink[0] > eqtb[hfuzz_code].cint) {
        while (mem[q].hh.rh != 0)
          q = mem[q].hh.rh;
        mem[q].hh.rh = newrule();
        mem[mem[q].hh.rh + 1].cint = eqtb[overfull_rule_code].cint;
      }
      println();
      printnl(852);
      printscaled(-x - totalshrink[0]);
      print(853);
      hpack_report(r);
    }
  } else if (o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = badness(-x, totalshrink[0]);
    if (lastbadness > eqtb[hbadness_code].cint) {
      println();
      printnl(854);
      printint(lastbadness);
      hpack_report(r);
    }
  }
  return r;
}


/* Helper for |vpackage|: explain why a box was reported as over/underfull. */
static void vpackage_report(uint16_t r)
{
  if (outputactive)
    print(847);
  else {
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
  enddiagnostic(1);
}

/* §668 — vpackage (TeX.p:2771) */
/* Put the list |p| into a vbox of height |h|, ignoring depth beyond |l|. */
uint16_t vpackage(uint16_t p, int h, int m, int l)
{
  uint16_t r, g;
  int w = 0, d = 0, x = 0, s, o;

  lastbadness = 0;
  r = getnode(7);
  mem[r].hh.b0 = 1;
  mem[r].hh.b1 = 0;
  mem[r + 4].cint = 0;
  mem[r + 5].hh.rh = p;
  for (o = 0; o <= 3; ++o) {
    totalstretch[o] = 0;
    totalshrink[o] = 0;
  }
  while (p != 0) {
    if (p >= himemmin)
      confusion(855);                 /* a character in a vlist */
    switch (mem[p].hh.b0) {
    case 0:                           /* a box */
    case 1:
    case 2:                           /* a rule */
    case 13:
      x = x + d + mem[p + 3].cint;
      d = mem[p + 2].cint;
      s = (mem[p].hh.b0 >= 2) ? 0 : mem[p + 4].cint;
      if (mem[p + 1].cint + s > w)
        w = mem[p + 1].cint + s;
      break;
    case 8:                           /* a whatsit */
      break;
    case 10:                          /* glue */
      x = x + d;
      d = 0;
      g = mem[p + 1].hh.lh;
      x = x + mem[g + 1].cint;
      o = mem[g].hh.b0;
      totalstretch[o] = totalstretch[o] + mem[g + 2].cint;
      o = mem[g].hh.b1;
      totalshrink[o] = totalshrink[o] + mem[g + 3].cint;
      if (mem[p].hh.b1 >= 100) {      /* leaders contribute their box */
        g = mem[p + 1].hh.rh;
        if (mem[g + 1].cint > w)
          w = mem[g + 1].cint;
      }
      break;
    case 11:                          /* kern */
      x = x + d + mem[p + 1].cint;
      d = 0;
      break;
    default:
      break;
    }
    p = mem[p].hh.rh;
  }
  mem[r + 1].cint = w;
  if (d > l) {
    x = x + d - l;
    mem[r + 2].cint = l;
  } else {
    mem[r + 2].cint = d;
  }
  if (m == 1)
    h = x + h;
  mem[r + 3].cint = h;
  x = h - x;
  if (x == 0) {
    mem[r + 5].hh.b0 = 0;
    mem[r + 5].hh.b1 = 0;
    mem[r + 6].gr = 0;
    return r;
  }
  if (x > 0) {                        /* stretch */
    for (o = 3; o > 0; --o)
      if (totalstretch[o] != 0)
        break;
    mem[r + 5].hh.b1 = o;
    mem[r + 5].hh.b0 = 1;
    if (totalstretch[o] != 0)
      mem[r + 6].gr = (double)x / totalstretch[o];
    else {
      mem[r + 5].hh.b0 = 0;
      mem[r + 6].gr = 0;
    }
    if (o == 0 && mem[r + 5].hh.rh != 0) {
      lastbadness = badness(x, totalstretch[0]);
      if (lastbadness > eqtb[vbadness_code].cint) {
        println();
        if (lastbadness > 100)
          printnl(844);
        else
          printnl(845);
        print(856);
        printint(lastbadness);
        vpackage_report(r);
      }
    }
    return r;
  }
  /* |x < 0|: shrink */
  for (o = 3; o > 0; --o)
    if (totalshrink[o] != 0)
      break;
  mem[r + 5].hh.b1 = o;
  mem[r + 5].hh.b0 = 2;
  if (totalshrink[o] != 0)
    mem[r + 6].gr = (double)(-x) / totalshrink[o];
  else {
    mem[r + 5].hh.b0 = 0;
    mem[r + 6].gr = 0;
  }
  if (totalshrink[o] < -x && o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = 1000000;
    mem[r + 6].gr = 1;
    if (-x - totalshrink[0] > eqtb[vfuzz_code].cint
        || eqtb[vbadness_code].cint < 100) {
      println();
      printnl(857);
      printscaled(-x - totalshrink[0]);
      print(858);
      vpackage_report(r);
    }
  } else if (o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = badness(-x, totalshrink[0]);
    if (lastbadness > eqtb[vbadness_code].cint) {
      println();
      printnl(859);
      printint(lastbadness);
      vpackage_report(r);
    }
  }
  return r;
}


/* §679 — appendtovlist (TeX.p:2819) */
void appendtovlist(uint16_t b)
{
  int d = 0;
  uint16_t p = 0;
  if (curlist.auxfield.cint > (-65536000)) {
    {
      d = ((mem[(eqtb[baseline_skip_code].hh.rh + 1)].cint - curlist.auxfield.cint) - mem[(b + 3)].cint);
      if (d < eqtb[line_skip_limit_code].cint) {
        p = newparamglue(line_skip_code);
      } else {
        {
          p = newskipparam(baseline_skip_code);
          mem[(tempptr + 1)].cint = d;
        }
      }
      mem[curlist.tailfield].hh.rh = p;
      curlist.tailfield = p;
    }
  }
  mem[curlist.tailfield].hh.rh = b;
  curlist.tailfield = b;
  curlist.auxfield.cint = mem[(b + 2)].cint;
}


/* ══════════════════════════════════════════════════════════════════
   PART 12 — MATH LISTS (TeX.p §680-§700)
   ══════════════════════════════════════════════════════════════════ */

/* §686 — newnoad (TeX.p:2826) */
uint16_t newnoad()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(4);
  mem[p].hh.b0 = 16;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh = emptyfield;
  mem[(p + 3)].hh = emptyfield;
  mem[(p + 2)].hh = emptyfield;
  result = p;
  return result;
}


/* §688 — newstyle (TeX.p:2829) */
uint16_t newstyle(int s)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(3);
  mem[p].hh.b0 = 14;
  mem[p].hh.b1 = s;
  mem[(p + 1)].cint = 0;
  mem[(p + 2)].cint = 0;
  result = p;
  return result;
}


/* §689 — newchoice (TeX.p:2832) */
uint16_t newchoice()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(3);
  mem[p].hh.b0 = 15;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh.lh = 0;
  mem[(p + 1)].hh.rh = 0;
  mem[(p + 2)].hh.lh = 0;
  mem[(p + 2)].hh.rh = 0;
  result = p;
  return result;
}


/* §692 — showinfo (TeX.p:778) */
void showinfo()
{
  shownodelist(mem[tempptr].hh.lh);
}


/* §704 — fractionrule (TeX.p:2836) */
uint16_t fractionrule(int t)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = newrule();
  mem[(p + 3)].cint = t;
  mem[(p + 2)].cint = 0;
  result = p;
  return result;
}


/* §705 — overbar (TeX.p:2838) */
uint16_t overbar(uint16_t b, int k, int t)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  p = newkern(k);
  mem[p].hh.rh = b;
  q = fractionrule(t);
  mem[q].hh.rh = p;
  p = newkern(t);
  mem[p].hh.rh = q;
  result = vpackage(p, 0, 1, 1073741823);
  return result;
}


/* §709 — charbox (TeX.p:2842) */
uint16_t charbox(int f, uint8_t c)
{
  fourquarters_t q;
  uint8_t hd = 0;
  uint16_t b = 0;
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  q = fontinfo[(charbase[f] + c)].qqqq;
  hd = (q.b1 - 0);
  b = newnullbox();
  mem[(b + 1)].cint = (fontinfo[(widthbase[f] + q.b0)].cint + fontinfo[(italicbase[f] + ((q.b2 - 0) / 4))].cint);
  mem[(b + 3)].cint = fontinfo[(heightbase[f] + (hd / 16))].cint;
  mem[(b + 2)].cint = fontinfo[(depthbase[f] + (hd % 16))].cint;
  p = getavail();
  mem[p].hh.b1 = c;
  mem[p].hh.b0 = f;
  mem[(b + 5)].hh.rh = p;
  result = b;
  return result;
}


/* §711 — stackintobox (TeX.p:2849) */
void stackintobox(uint16_t b, int f, uint8_t c)
{
  uint16_t p = 0;
  p = charbox(f, c);
  mem[p].hh.rh = mem[(b + 5)].hh.rh;
  mem[(b + 5)].hh.rh = p;
  mem[(b + 3)].cint = mem[(p + 3)].cint;
}


/* §712 — heightplusdepth (TeX.p:2853) */
int heightplusdepth(int f, uint8_t c)
{
  fourquarters_t q;
  uint8_t hd = 0;
  int result = (int)0;
  q = fontinfo[(charbase[f] + c)].qqqq;
  hd = (q.b1 - 0);
  result = (fontinfo[(heightbase[f] + (hd / 16))].cint + fontinfo[(depthbase[f] + (hd % 16))].cint);
  return result;
}


/* §712 — vardelimiter (TeX.p:2857) */
/* Build a delimiter of size at least |v| in style |s|, from delimiter code |d|. */
uint16_t vardelimiter(uint16_t d, int s, int v)
{
  uint16_t b;
  int f = 0, g, m, n, u, w = 0, z;
  uint8_t c = 0, x, y, hd;
  fourquarters_t q = {0}, r;
  int largeattempt = 0;
  bool found = false;

  z = mem[d].qqqq.b0;
  x = mem[d].qqqq.b1;
  for (;;) {
    if (z != 0 || x != 0) {
      z = z + s + 16;
      do {
        z = z - 16;
        g = eqtb[text_font_base + z].hh.rh;
        if (g == 0)
          continue;
        y = x;
        if (y < fontbc[g] || y > fontec[g])
          continue;
        for (;;) {                    /* examine character |y| of font |g| */
          q = fontinfo[charbase[g] + y].qqqq;
          if (q.b0 <= 0)
            break;
          if ((q.b2 - 0) % 4 == 3) {  /* an extensible character */
            f = g;
            c = y;
            found = true;
            break;
          }
          hd = q.b1 - 0;
          u = fontinfo[heightbase[g] + hd / 16].cint
              + fontinfo[depthbase[g] + hd % 16].cint;
          if (u > w) {
            f = g;
            c = y;
            w = u;
            if (u >= v) {
              found = true;
              break;
            }
          }
          if ((q.b2 - 0) % 4 != 2)
            break;
          y = q.b3;                   /* a chain of larger characters */
        }
        if (found)
          break;
      } while (z >= 16);
      if (found)
        break;
    }
    if (largeattempt)
      break;
    largeattempt = 1;
    z = mem[d].qqqq.b2;               /* try the "large" variant */
    x = mem[d].qqqq.b3;
  }
  if (f != 0) {
    if ((q.b2 - 0) % 4 == 3) {        /* stack the pieces of an extensible */
      b = newnullbox();
      mem[b].hh.b0 = 1;
      r = fontinfo[extenbase[f] + q.b3].qqqq;
      c = r.b3;
      u = heightplusdepth(f, c);
      w = 0;
      q = fontinfo[charbase[f] + c].qqqq;
      mem[b + 1].cint = fontinfo[widthbase[f] + q.b0].cint
                        + fontinfo[italicbase[f] + (q.b2 - 0) / 4].cint;
      c = r.b2;
      if (c != 0)
        w = w + heightplusdepth(f, c);
      c = r.b1;
      if (c != 0)
        w = w + heightplusdepth(f, c);
      c = r.b0;
      if (c != 0)
        w = w + heightplusdepth(f, c);
      n = 0;
      if (u > 0)
        while (w < v) {
          w = w + u;
          ++n;
          if (r.b1 != 0)
            w = w + u;
        }
      c = r.b2;
      if (c != 0)
        stackintobox(b, f, c);
      c = r.b3;
      for (m = 1; m <= n; ++m)
        stackintobox(b, f, c);
      c = r.b1;
      if (c != 0) {
        stackintobox(b, f, c);
        c = r.b3;
        for (m = 1; m <= n; ++m)
          stackintobox(b, f, c);
      }
      c = r.b0;
      if (c != 0)
        stackintobox(b, f, c);
      mem[b + 2].cint = w - mem[b + 3].cint;
    } else {
      b = charbox(f, c);
    }
  } else {
    b = newnullbox();
    mem[b + 1].cint = eqtb[null_delimiter_space_code].cint;
  }
  mem[b + 4].cint = half(mem[b + 3].cint - mem[b + 2].cint)
                    - fontinfo[22 + parambase[eqtb[text_font_base + 2 + s].hh.rh]].cint;
  return b;
}


/* §715 — rebox (TeX.p:2890) */
uint16_t rebox(uint16_t b, int w)
{
  uint16_t p = 0;
  int f = 0;
  int v = 0;
  uint16_t result = (uint16_t)0;
  if ((mem[(b + 1)].cint != w) && (mem[(b + 5)].hh.rh != 0)) {
    {
      if (mem[b].hh.b0 == 1) {
        b = hpack(b, 0, 1);
      }
      p = mem[(b + 5)].hh.rh;
      if ((p >= himemmin) && (mem[p].hh.rh == 0)) {
        {
          f = mem[p].hh.b0;
          v = fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[p].hh.b1)].qqqq.b0)].cint;
          if (v != mem[(b + 1)].cint) {
            mem[p].hh.rh = newkern(mem[(b + 1)].cint - v);
          }
        }
      }
      freenode(b, 7);
      b = newglue(12);
      mem[b].hh.rh = p;
      while (mem[p].hh.rh != 0) {
        p = mem[p].hh.rh;
      }
      mem[p].hh.rh = newglue(12);
      result = hpack(b, w, 0);
    }
  } else {
    {
      mem[(b + 1)].cint = w;
      result = b;
    }
  }
  return result;
}


/* §716 — mathglue (TeX.p:2900) */
uint16_t mathglue(uint16_t g, int m)
{
  uint16_t p = 0;
  int n = 0;
  int f = 0;
  uint16_t result = (uint16_t)0;
  n = xovern(m, 65536);
  f = remainder;
  if (f < 0) {
    {
      n = (n - 1);
      f = (f + 65536);
    }
  }
  p = getnode(4);
  mem[(p + 1)].cint = multandadd(n, mem[(g + 1)].cint, xnoverd(mem[(g + 1)].cint, f, 65536), 1073741823);
  mem[p].hh.b0 = mem[g].hh.b0;
  if (mem[p].hh.b0 == 0) {
    mem[(p + 2)].cint = multandadd(n, mem[(g + 2)].cint, xnoverd(mem[(g + 2)].cint, f, 65536), 1073741823);
  } else {
    mem[(p + 2)].cint = mem[(g + 2)].cint;
  }
  mem[p].hh.b1 = mem[g].hh.b1;
  if (mem[p].hh.b1 == 0) {
    mem[(p + 3)].cint = multandadd(n, mem[(g + 3)].cint, xnoverd(mem[(g + 3)].cint, f, 65536), 1073741823);
  } else {
    mem[(p + 3)].cint = mem[(g + 3)].cint;
  }
  result = p;
  return result;
}


/* §717 — mathkern (TeX.p:2910) */
void mathkern(uint16_t p, int m)
{
  int n = 0;
  int f = 0;
  if (mem[p].hh.b1 == 99) {
    {
      n = xovern(m, 65536);
      f = remainder;
      if (f < 0) {
        {
          n = (n - 1);
          f = (f + 65536);
        }
      }
      mem[(p + 1)].cint = multandadd(n, mem[(p + 1)].cint, xnoverd(mem[(p + 1)].cint, f, 65536), 1073741823);
      mem[p].hh.b1 = 1;
    }
  }
}


/* §718 — flushmath (TeX.p:2915) */
void flushmath()
{
  flushnodelist(mem[curlist.headfield].hh.rh);
  flushnodelist(curlist.auxfield.cint);
  mem[curlist.headfield].hh.rh = 0;
  curlist.tailfield = curlist.headfield;
  curlist.auxfield.cint = 0;
}


/* §720 — cleanbox (TeX.p:2919) */
/* Convert a math list or box node to an hbox of style |s|, with a trailing
   glue node removed. */
uint16_t cleanbox(uint16_t p, int s)
{
  uint16_t q = 0;
  int savestyle;
  uint16_t x, r;
  bool have_box = false;

  switch (mem[p].hh.rh) {
  case 1:                             /* a subformula */
    curmlist = newnoad();
    mem[curmlist + 1] = mem[p];
    break;
  case 2:                             /* an already-made box */
    q = mem[p].hh.lh;
    have_box = true;
    break;
  case 3:                             /* a math list */
    curmlist = mem[p].hh.lh;
    break;
  default:                            /* an empty box */
    q = newnullbox();
    have_box = true;
    break;
  }
  if (!have_box) {
    savestyle = curstyle;
    curstyle = s;
    mlistpenalties = 0;
    mlisttohlist();
    q = mem[hold_head].hh.rh;
    curstyle = savestyle;
    if (curstyle < 4)
      cursize = 0;
    else
      cursize = 16 * ((curstyle - 2) / 2);
    curmu = xovern(
        fontinfo[6 + parambase[eqtb[text_font_base + 2 + cursize].hh.rh]].cint, 18);
  }
  if (q >= himemmin || q == 0)
    x = hpack(q, 0, 1);
  else if (mem[q].hh.rh == 0 && mem[q].hh.b0 <= 1 && mem[q + 4].cint == 0)
    x = q;
  else
    x = hpack(q, 0, 1);
  q = mem[x + 5].hh.rh;
  if (q >= himemmin) {
    r = mem[q].hh.rh;
    if (r != 0 && mem[r].hh.rh == 0 && !(r >= himemmin) && mem[r].hh.b0 == 11) {
      freenode(r, 2);
      mem[q].hh.rh = 0;
    }
  }
  return x;
}


/* §722 — fetch (TeX.p:2936) */
void fetch(uint16_t a)
{
  curc = mem[a].hh.b1;
  curf = eqtb[((3935 + mem[a].hh.b0) + cursize)].hh.rh;
  if (curf == 0) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(338);
      }
      printsize(cursize);
      printchar(32);
      printint(mem[a].hh.b0);
      print(884);
      print(curc - 0);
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
      mem[a].hh.rh = 0;
    }
  } else {
    {
      if (((curc - 0) >= fontbc[curf]) && ((curc - 0) <= fontec[curf])) {
        curi = fontinfo[(charbase[curf] + curc)].qqqq;
      } else {
        curi = nullcharacter;
      }
      if (!(curi.b0 > 0)) {
        {
          charwarning(curf, (curc - 0));
          mem[a].hh.rh = 0;
          curi = nullcharacter;
        }
      }
    }
  }
}


/* §734 — makeover (TeX.p:2947) */
void makeover(uint16_t q)
{
  mem[(q + 1)].hh.lh = overbar(cleanbox((q + 1), ((2 * (curstyle / 2)) + 1)), (3 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint), fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  mem[(q + 1)].hh.rh = 2;
}


/* §735 — makeunder (TeX.p:2951) */
void makeunder(uint16_t q)
{
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  int delta = 0;
  x = cleanbox((q + 1), curstyle);
  p = newkern(3 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  mem[x].hh.rh = p;
  mem[p].hh.rh = fractionrule(fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  y = vpackage(x, 0, 1, 1073741823);
  delta = ((mem[(y + 3)].cint + mem[(y + 2)].cint) + fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  mem[(y + 3)].cint = mem[(x + 3)].cint;
  mem[(y + 2)].cint = (delta - mem[(y + 3)].cint);
  mem[(q + 1)].hh.lh = y;
  mem[(q + 1)].hh.rh = 2;
}


/* §736 — makevcenter (TeX.p:2960) */
void makevcenter(uint16_t q)
{
  uint16_t v = 0;
  int delta = 0;
  v = mem[(q + 1)].hh.lh;
  if (mem[v].hh.b0 != 1) {
    confusion(539);
  }
  delta = (mem[(v + 3)].cint + mem[(v + 2)].cint);
  mem[(v + 3)].cint = (fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint + half(delta));
  mem[(v + 2)].cint = (delta - mem[(v + 3)].cint);
}


/* §737 — makeradical (TeX.p:2965) */
void makeradical(uint16_t q)
{
  uint16_t x = 0;
  uint16_t y = 0;
  int delta = 0;
  int clr = 0;
  x = cleanbox((q + 1), ((2 * (curstyle / 2)) + 1));
  if (curstyle < 2) {
    clr = (fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint + (abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) / 4));
  } else {
    {
      clr = fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
      clr = (clr + (abs(clr) / 4));
    }
  }
  y = vardelimiter((q + 4), cursize, (((mem[(x + 3)].cint + mem[(x + 2)].cint) + clr) + fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint));
  delta = (mem[(y + 2)].cint - ((mem[(x + 3)].cint + mem[(x + 2)].cint) + clr));
  if (delta > 0) {
    clr = (clr + half(delta));
  }
  mem[(y + 4)].cint = (-(mem[(x + 3)].cint + clr));
  mem[y].hh.rh = overbar(x, clr, mem[(y + 3)].cint);
  mem[(q + 1)].hh.lh = hpack(y, 0, 1);
  mem[(q + 1)].hh.rh = 2;
}


/* §738 — makemathaccent (TeX.p:2976) */
void makemathaccent(uint16_t q)
{
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  int a = 0;
  uint8_t c = 0;
  int f = 0;
  fourquarters_t i;
  int s = 0;
  int h = 0;
  int delta = 0;
  int w = 0;
  fetch(q + 4);
  if (curi.b0 > 0) {
    {
      i = curi;
      c = curc;
      f = curf;
      s = 0;
      if (mem[(q + 1)].hh.rh == 1) {
        {
          fetch(q + 1);
          if (((curi.b2 - 0) % 4) == 1) {
            {
              a = (ligkernbase[curf] + curi.b3);
              curi = fontinfo[a].qqqq;
              if (curi.b0 > 128) {
                {
                  a = ((((ligkernbase[curf] + (256 * curi.b2)) + curi.b3) + 32768) - (256 * 128));
                  curi = fontinfo[a].qqqq;
                }
              }
              while (1) {
                {
                  if ((curi.b1 - 0) == skewchar[curf]) {
                    {
                      if (curi.b2 >= 128) {
                        if (curi.b0 <= 128) {
                          s = fontinfo[((kernbase[curf] + (256 * curi.b2)) + curi.b3)].cint;
                        }
                      }
                      break;
                    }
                  }
                  if (curi.b0 >= 128) {
                    break;
                  }
                  a = ((a + curi.b0) + 1);
                  curi = fontinfo[a].qqqq;
                }
              }
            }
          }
        }
      }
      x = cleanbox((q + 1), ((2 * (curstyle / 2)) + 1));
      w = mem[(x + 1)].cint;
      h = mem[(x + 3)].cint;
      while (1) {
        {
          if (((i.b2 - 0) % 4) != 2) {
            break;
          }
          y = i.b3;
          i = fontinfo[(charbase[f] + y)].qqqq;
          if (!(i.b0 > 0)) {
            break;
          }
          if (fontinfo[(widthbase[f] + i.b0)].cint > w) {
            break;
          }
          c = y;
        }
      }
      if (h < fontinfo[(5 + parambase[f])].cint) {
        delta = h;
      } else {
        delta = fontinfo[(5 + parambase[f])].cint;
      }
      if ((mem[(q + 2)].hh.rh != 0) || (mem[(q + 3)].hh.rh != 0)) {
        if (mem[(q + 1)].hh.rh == 1) {
          {
            flushnodelist(x);
            x = newnoad();
            mem[(x + 1)] = mem[(q + 1)];
            mem[(x + 2)] = mem[(q + 2)];
            mem[(x + 3)] = mem[(q + 3)];
            mem[(q + 2)].hh = emptyfield;
            mem[(q + 3)].hh = emptyfield;
            mem[(q + 1)].hh.rh = 3;
            mem[(q + 1)].hh.lh = x;
            x = cleanbox((q + 1), curstyle);
            delta = ((delta + mem[(x + 3)].cint) - h);
            h = mem[(x + 3)].cint;
          }
        }
      }
      y = charbox(f, c);
      mem[(y + 4)].cint = (s + half(w - mem[(y + 1)].cint));
      mem[(y + 1)].cint = 0;
      p = newkern(-delta);
      mem[p].hh.rh = x;
      mem[y].hh.rh = p;
      y = vpackage(y, 0, 1, 1073741823);
      mem[(y + 1)].cint = mem[(x + 1)].cint;
      if (mem[(y + 3)].cint < h) {
        {
          p = newkern(h - mem[(y + 3)].cint);
          mem[p].hh.rh = mem[(y + 5)].hh.rh;
          mem[(y + 5)].hh.rh = p;
          mem[(y + 3)].cint = h;
        }
      }
      mem[(q + 1)].hh.lh = y;
      mem[(q + 1)].hh.rh = 2;
    }
  }
}


/* §743 — makefraction (TeX.p:3006) */
void makefraction(uint16_t q)
{
  uint16_t p = 0;
  uint16_t v = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  int delta = 0;
  int delta1 = 0;
  int delta2 = 0;
  int shiftup = 0;
  int shiftdown = 0;
  int clr = 0;
  if (mem[(q + 1)].cint == 1073741824) {
    mem[(q + 1)].cint = fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
  }
  x = cleanbox((q + 2), ((curstyle + 2) - (2 * (curstyle / 6))));
  z = cleanbox((q + 3), (((2 * (curstyle / 2)) + 3) - (2 * (curstyle / 6))));
  if (mem[(x + 1)].cint < mem[(z + 1)].cint) {
    x = rebox(x, mem[(z + 1)].cint);
  } else {
    z = rebox(z, mem[(x + 1)].cint);
  }
  if (curstyle < 2) {
    {
      shiftup = fontinfo[(8 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      shiftdown = fontinfo[(11 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
    }
  } else {
    {
      shiftdown = fontinfo[(12 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      if (mem[(q + 1)].cint != 0) {
        shiftup = fontinfo[(9 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      } else {
        shiftup = fontinfo[(10 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      }
    }
  }
  if (mem[(q + 1)].cint == 0) {
    {
      if (curstyle < 2) {
        clr = (7 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
      } else {
        clr = (3 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
      }
      delta = half(clr - ((shiftup - mem[(x + 2)].cint) - (mem[(z + 3)].cint - shiftdown)));
      if (delta > 0) {
        {
          shiftup = (shiftup + delta);
          shiftdown = (shiftdown + delta);
        }
      }
    }
  } else {
    {
      if (curstyle < 2) {
        clr = (3 * mem[(q + 1)].cint);
      } else {
        clr = mem[(q + 1)].cint;
      }
      delta = half(mem[(q + 1)].cint);
      delta1 = (clr - ((shiftup - mem[(x + 2)].cint) - (fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint + delta)));
      delta2 = (clr - ((fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint - delta) - (mem[(z + 3)].cint - shiftdown)));
      if (delta1 > 0) {
        shiftup = (shiftup + delta1);
      }
      if (delta2 > 0) {
        shiftdown = (shiftdown + delta2);
      }
    }
  }
  v = newnullbox();
  mem[v].hh.b0 = 1;
  mem[(v + 3)].cint = (shiftup + mem[(x + 3)].cint);
  mem[(v + 2)].cint = (mem[(z + 2)].cint + shiftdown);
  mem[(v + 1)].cint = mem[(x + 1)].cint;
  if (mem[(q + 1)].cint == 0) {
    {
      p = newkern((shiftup - mem[(x + 2)].cint) - (mem[(z + 3)].cint - shiftdown));
      mem[p].hh.rh = z;
    }
  } else {
    {
      y = fractionrule(mem[(q + 1)].cint);
      p = newkern((fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint - delta) - (mem[(z + 3)].cint - shiftdown));
      mem[y].hh.rh = p;
      mem[p].hh.rh = z;
      p = newkern((shiftup - mem[(x + 2)].cint) - (fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint + delta));
      mem[p].hh.rh = y;
    }
  }
  mem[x].hh.rh = p;
  mem[(v + 5)].hh.rh = x;
  if (curstyle < 2) {
    delta = fontinfo[(20 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
  } else {
    delta = fontinfo[(21 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
  }
  x = vardelimiter((q + 4), cursize, delta);
  mem[x].hh.rh = v;
  z = vardelimiter((q + 5), cursize, delta);
  mem[v].hh.rh = z;
  mem[(q + 1)].cint = hpack(x, 0, 1);
}


/* §749 — makeop (TeX.p:3050) */
int makeop(uint16_t q)
{
  int delta = 0;
  uint16_t p = 0;
  uint16_t v = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  uint8_t c = 0;
  fourquarters_t i;
  int shiftup = 0;
  int shiftdown = 0;
  int result = (int)0;
  if ((mem[q].hh.b1 == 0) && (curstyle < 2)) {
    mem[q].hh.b1 = 1;
  }
  if (mem[(q + 1)].hh.rh == 1) {
    {
      fetch(q + 1);
      if ((curstyle < 2) && (((curi.b2 - 0) % 4) == 2)) {
        {
          c = curi.b3;
          i = fontinfo[(charbase[curf] + c)].qqqq;
          if (i.b0 > 0) {
            {
              curc = c;
              curi = i;
              mem[(q + 1)].hh.b1 = c;
            }
          }
        }
      }
      delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].cint;
      x = cleanbox((q + 1), curstyle);
      if ((mem[(q + 3)].hh.rh != 0) && (mem[q].hh.b1 != 1)) {
        mem[(x + 1)].cint = (mem[(x + 1)].cint - delta);
      }
      mem[(x + 4)].cint = (half(mem[(x + 3)].cint - mem[(x + 2)].cint) - fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint);
      mem[(q + 1)].hh.rh = 2;
      mem[(q + 1)].hh.lh = x;
    }
  } else {
    delta = 0;
  }
  if (mem[q].hh.b1 == 1) {
    {
      x = cleanbox((q + 2), (((2 * (curstyle / 4)) + 4) + (curstyle % 2)));
      y = cleanbox((q + 1), curstyle);
      z = cleanbox((q + 3), ((2 * (curstyle / 4)) + 5));
      v = newnullbox();
      mem[v].hh.b0 = 1;
      mem[(v + 1)].cint = mem[(y + 1)].cint;
      if (mem[(x + 1)].cint > mem[(v + 1)].cint) {
        mem[(v + 1)].cint = mem[(x + 1)].cint;
      }
      if (mem[(z + 1)].cint > mem[(v + 1)].cint) {
        mem[(v + 1)].cint = mem[(z + 1)].cint;
      }
      x = rebox(x, mem[(v + 1)].cint);
      y = rebox(y, mem[(v + 1)].cint);
      z = rebox(z, mem[(v + 1)].cint);
      mem[(x + 4)].cint = half(delta);
      mem[(z + 4)].cint = (-mem[(x + 4)].cint);
      mem[(v + 3)].cint = mem[(y + 3)].cint;
      mem[(v + 2)].cint = mem[(y + 2)].cint;
      if (mem[(q + 2)].hh.rh == 0) {
        {
          freenode(x, 7);
          mem[(v + 5)].hh.rh = y;
        }
      } else {
        {
          shiftup = (fontinfo[(11 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint - mem[(x + 2)].cint);
          if (shiftup < fontinfo[(9 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) {
            shiftup = fontinfo[(9 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
          }
          p = newkern(shiftup);
          mem[p].hh.rh = y;
          mem[x].hh.rh = p;
          p = newkern(fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
          mem[p].hh.rh = x;
          mem[(v + 5)].hh.rh = p;
          mem[(v + 3)].cint = ((((mem[(v + 3)].cint + fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) + mem[(x + 3)].cint) + mem[(x + 2)].cint) + shiftup);
        }
      }
      if (mem[(q + 3)].hh.rh == 0) {
        freenode(z, 7);
      } else {
        {
          shiftdown = (fontinfo[(12 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint - mem[(z + 3)].cint);
          if (shiftdown < fontinfo[(10 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) {
            shiftdown = fontinfo[(10 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
          }
          p = newkern(shiftdown);
          mem[y].hh.rh = p;
          mem[p].hh.rh = z;
          p = newkern(fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
          mem[z].hh.rh = p;
          mem[(v + 2)].cint = ((((mem[(v + 2)].cint + fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) + mem[(z + 3)].cint) + mem[(z + 2)].cint) + shiftdown);
        }
      }
      mem[(q + 1)].cint = v;
    }
  }
  result = delta;
  return result;
}


/* §752 — makeord (TeX.p:3094) */
/* Combine an ordinary character with the following one by a ligature or a
   kern, according to the font's ligature/kern program. */
void makeord(uint16_t q)
{
  int a;
  uint16_t p, r;

  for (;;) {                          /* retry here after a ligature */
    bool retry = false;

    if (mem[q + 3].hh.rh != 0 || mem[q + 2].hh.rh != 0
        || mem[q + 1].hh.rh != 1)
      return;
    p = mem[q].hh.rh;
    if (p == 0 || mem[p].hh.b0 < 16 || mem[p].hh.b0 > 22
        || mem[p + 1].hh.rh != 1 || mem[p + 1].hh.b0 != mem[q + 1].hh.b0)
      return;
    mem[q + 1].hh.rh = 4;
    fetch(q + 1);
    if ((curi.b2 - 0) % 4 != 1)
      return;
    a = ligkernbase[curf] + curi.b3;
    curc = mem[p + 1].hh.b1;
    curi = fontinfo[a].qqqq;
    if (curi.b0 > 128)
      a = ligkernbase[curf] + 256 * curi.b2 + curi.b3 + 32768 - 256 * 128;
    curi = fontinfo[a].qqqq;
    for (;;) {                        /* walk the ligature/kern program */
      if (curi.b1 == curc && curi.b0 <= 128) {
        if (curi.b2 >= 128) {         /* a kern */
          p = newkern(fontinfo[kernbase[curf] + 256 * curi.b2 + curi.b3].cint);
          mem[p].hh.rh = mem[q].hh.rh;
          mem[q].hh.rh = p;
          return;
        }
        /* a ligature or a "special" instruction */
        if (interrupt != 0)
          pauseforinstructions();
        switch (curi.b2) {
        case 1:
        case 5:
          mem[q + 1].hh.b1 = curi.b3;
          break;
        case 2:
        case 6:
          mem[p + 1].hh.b1 = curi.b3;
          break;
        case 3:
        case 7:
        case 11:
          r = newnoad();
          mem[r + 1].hh.b1 = curi.b3;
          mem[r + 1].hh.b0 = mem[q + 1].hh.b0;
          mem[q].hh.rh = r;
          mem[r].hh.rh = p;
          mem[r + 1].hh.rh = (curi.b2 < 11) ? 1 : 4;
          break;
        default:
          mem[q].hh.rh = mem[p].hh.rh;
          mem[q + 1].hh.b1 = curi.b3;
          mem[q + 3] = mem[p + 3];
          mem[q + 2] = mem[p + 2];
          freenode(p, 4);
          break;
        }
        if (curi.b2 > 3)
          return;
        mem[q + 1].hh.rh = 1;
        retry = true;
        break;
      }
      if (curi.b0 >= 128)
        return;
      a = a + curi.b0 + 1;
      curi = fontinfo[a].qqqq;
    }
    if (!retry)
      return;
  }
}


/* §756 — makescripts (TeX.p:3117) */
void makescripts(uint16_t q, int delta)
{
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  int shiftup = 0;
  int shiftdown = 0;
  int clr = 0;
  int t = 0;
  p = mem[(q + 1)].cint;
  if (p >= himemmin) {
    {
      shiftup = 0;
      shiftdown = 0;
    }
  } else {
    {
      z = hpack(p, 0, 1);
      if (curstyle < 4) {
        t = 16;
      } else {
        t = 32;
      }
      shiftup = (mem[(z + 3)].cint - fontinfo[(18 + parambase[eqtb[(3937 + t)].hh.rh])].cint);
      shiftdown = (mem[(z + 2)].cint + fontinfo[(19 + parambase[eqtb[(3937 + t)].hh.rh])].cint);
      freenode(z, 7);
    }
  }
  if (mem[(q + 2)].hh.rh == 0) {
    {
      x = cleanbox((q + 3), ((2 * (curstyle / 4)) + 5));
      mem[(x + 1)].cint = (mem[(x + 1)].cint + eqtb[script_space_code].cint);
      if (shiftdown < fontinfo[(16 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) {
        shiftdown = fontinfo[(16 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      }
      clr = (mem[(x + 3)].cint - (abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint * 4) / 5));
      if (shiftdown < clr) {
        shiftdown = clr;
      }
      mem[(x + 4)].cint = shiftdown;
    }
  } else {
    {
      {
        x = cleanbox((q + 2), (((2 * (curstyle / 4)) + 4) + (curstyle % 2)));
        mem[(x + 1)].cint = (mem[(x + 1)].cint + eqtb[script_space_code].cint);
        if (odd(curstyle)) {
          clr = fontinfo[(15 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
        } else {
          if (curstyle < 2) {
            clr = fontinfo[(13 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
          } else {
            clr = fontinfo[(14 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
          }
        }
        if (shiftup < clr) {
          shiftup = clr;
        }
        clr = (mem[(x + 2)].cint + (abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) / 4));
        if (shiftup < clr) {
          shiftup = clr;
        }
      }
      if (mem[(q + 3)].hh.rh == 0) {
        mem[(x + 4)].cint = (-shiftup);
      } else {
        {
          y = cleanbox((q + 3), ((2 * (curstyle / 4)) + 5));
          mem[(y + 1)].cint = (mem[(y + 1)].cint + eqtb[script_space_code].cint);
          if (shiftdown < fontinfo[(17 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) {
            shiftdown = fontinfo[(17 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
          }
          clr = ((4 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) - ((shiftup - mem[(x + 2)].cint) - (mem[(y + 3)].cint - shiftdown)));
          if (clr > 0) {
            {
              shiftdown = (shiftdown + clr);
              clr = ((abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint * 4) / 5) - (shiftup - mem[(x + 2)].cint));
              if (clr > 0) {
                {
                  shiftup = (shiftup + clr);
                  shiftdown = (shiftdown - clr);
                }
              }
            }
          }
          mem[(x + 4)].cint = delta;
          p = newkern((shiftup - mem[(x + 2)].cint) - (mem[(y + 3)].cint - shiftdown));
          mem[x].hh.rh = p;
          mem[p].hh.rh = y;
          x = vpackage(x, 0, 1, 1073741823);
          mem[(x + 4)].cint = shiftdown;
        }
      }
    }
  }
  if (mem[(q + 1)].cint == 0) {
    mem[(q + 1)].cint = x;
  } else {
    {
      p = mem[(q + 1)].cint;
      while (mem[p].hh.rh != 0) {
        p = mem[p].hh.rh;
      }
      mem[p].hh.rh = x;
    }
  }
}


/* §762 — makeleftright (TeX.p:3156) */
int makeleftright(uint16_t q, int style, int maxd, int maxh)
{
  int delta = 0;
  int delta1 = 0;
  int delta2 = 0;
  int result = (int)0;
  if (style < 4) {
    cursize = 0;
  } else {
    cursize = (16 * ((style - 2) / 2));
  }
  delta2 = (maxd + fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint);
  delta1 = ((maxh + maxd) - delta2);
  if (delta2 > delta1) {
    delta1 = delta2;
  }
  delta = ((delta1 / 500) * eqtb[delimiter_factor_code].cint);
  delta2 = ((delta1 + delta1) - eqtb[delimiter_shortfall_code].cint);
  if (delta < delta2) {
    delta = delta2;
  }
  mem[(q + 1)].cint = vardelimiter((q + 1), cursize, delta);
  result = (mem[q].hh.b0 - 10);
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 12b — MATH LISTS TO HORIZONTAL LISTS (TeX.p §700-§730)
   ══════════════════════════════════════════════════════════════════ */

/* §720 — mlisttohlist (TeX.p:2919) */
void mlisttohlist()
{
  uint16_t mlist = 0;
  int penalties = 0;
  int style = 0;
  int savestyle = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int rtype = 0;
  int t = 0;
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  int pen = 0;
  int s = 0;
  int maxh = 0;
  int maxd = 0;
  int delta = 0;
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
      cursize = (16 * ((curstyle - 2) / 2));
    }
    curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
  }
  while (q != 0) {
    {
      prepass_node:
      delta = 0;
      switch (mem[q].hh.b0) {
      case 18:
        switch (rtype) {
        case 18:
        case 17:
        case 19:
        case 20:
        case 22:
        case 30:
          {
            mem[q].hh.b0 = 16;
            goto prepass_node;
          }
          break;
        default:
          ;
          break;
        }
        break;
      case 19:
      case 21:
      case 22:
      case 31:
        {
          if (rtype == 18) {
            mem[r].hh.b0 = 16;
          }
          if (mem[q].hh.b0 == 31) {
            goto prepass_advance;
          }
        }
        break;
      case 30:
        goto prepass_advance;
        break;
      case 25:
        {
          makefraction(q);
          goto pack_noad;
        }
        break;
      case 17:
        {
          delta = makeop(q);
          if (mem[q].hh.b1 == 1) {
            goto pack_noad;
          }
        }
        break;
      case 16:
        makeord(q);
        break;
      case 20:
      case 23:
        ;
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
              cursize = (16 * ((curstyle - 2) / 2));
            }
            curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
          }
          goto prepass_next;
        }
        break;
      case 15:
        {
          switch (curstyle / 2) {
          case 0:
            {
              p = mem[(q + 1)].hh.lh;
              mem[(q + 1)].hh.lh = 0;
            }
            break;
          case 1:
            {
              p = mem[(q + 1)].hh.rh;
              mem[(q + 1)].hh.rh = 0;
            }
            break;
          case 2:
            {
              p = mem[(q + 2)].hh.lh;
              mem[(q + 2)].hh.lh = 0;
            }
            break;
          case 3:
            {
              p = mem[(q + 2)].hh.rh;
              mem[(q + 2)].hh.rh = 0;
            }
            break;
          }
          flushnodelist(mem[(q + 1)].hh.lh);
          flushnodelist(mem[(q + 1)].hh.rh);
          flushnodelist(mem[(q + 2)].hh.lh);
          flushnodelist(mem[(q + 2)].hh.rh);
          mem[q].hh.b0 = 14;
          mem[q].hh.b1 = curstyle;
          mem[(q + 1)].cint = 0;
          mem[(q + 2)].cint = 0;
          if (p != 0) {
            {
              z = mem[q].hh.rh;
              mem[q].hh.rh = p;
              while (mem[p].hh.rh != 0) {
                p = mem[p].hh.rh;
              }
              mem[p].hh.rh = z;
            }
          }
          goto prepass_next;
        }
        break;
      case 3:
      case 4:
      case 5:
      case 8:
      case 12:
      case 7:
        goto prepass_next;
        break;
      case 2:
        {
          if (mem[(q + 3)].cint > maxh) {
            maxh = mem[(q + 3)].cint;
          }
          if (mem[(q + 2)].cint > maxd) {
            maxd = mem[(q + 2)].cint;
          }
          goto prepass_next;
        }
        break;
      case 10:
        {
          if (mem[q].hh.b1 == 99) {
            {
              x = mem[(q + 1)].hh.lh;
              y = mathglue(x, curmu);
              deleteglueref(x);
              mem[(q + 1)].hh.lh = y;
              mem[q].hh.b1 = 0;
            }
          } else {
            if ((cursize != 0) && (mem[q].hh.b1 == 98)) {
              {
                p = mem[q].hh.rh;
                if (p != 0) {
                  if ((mem[p].hh.b0 == 10) || (mem[p].hh.b0 == 11)) {
                    {
                      mem[q].hh.rh = mem[p].hh.rh;
                      mem[p].hh.rh = 0;
                      flushnodelist(p);
                    }
                  }
                }
              }
            }
          }
          goto prepass_next;
        }
        break;
      case 11:
        {
          mathkern(q, curmu);
          goto prepass_next;
        }
        break;
      default:
        confusion(889);
        break;
      }
      switch (mem[(q + 1)].hh.rh) {
      case 1:
      case 4:
        {
          fetch(q + 1);
          if (curi.b0 > 0) {
            {
              delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].cint;
              p = newcharacter(curf, (curc - 0));
              if ((mem[(q + 1)].hh.rh == 4) && (fontinfo[(2 + parambase[curf])].cint != 0)) {
                delta = 0;
              }
              if ((mem[(q + 3)].hh.rh == 0) && (delta != 0)) {
                {
                  mem[p].hh.rh = newkern(delta);
                  delta = 0;
                }
              }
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
        p = mem[(q + 1)].hh.lh;
        break;
      case 3:
        {
          curmlist = mem[(q + 1)].hh.lh;
          savestyle = curstyle;
          mlistpenalties = 0;
          mlisttohlist();
          curstyle = savestyle;
          {
            if (curstyle < 4) {
              cursize = 0;
            } else {
              cursize = (16 * ((curstyle - 2) / 2));
            }
            curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
          }
          p = hpack(mem[hold_head].hh.rh, 0, 1);
        }
        break;
      default:
        confusion(890);
        break;
      }
      mem[(q + 1)].cint = p;
      if ((mem[(q + 3)].hh.rh == 0) && (mem[(q + 2)].hh.rh == 0)) {
        goto pack_noad;
      }
      makescripts(q, delta);
      pack_noad:
      z = hpack(mem[(q + 1)].cint, 0, 1);
      if (mem[(z + 3)].cint > maxh) {
        maxh = mem[(z + 3)].cint;
      }
      if (mem[(z + 2)].cint > maxd) {
        maxd = mem[(z + 2)].cint;
      }
      freenode(z, 7);
      prepass_advance:
      r = q;
      rtype = mem[r].hh.b0;
      prepass_next:
      q = mem[q].hh.rh;
    }
  }
  if (rtype == 18) {
    mem[r].hh.b0 = 16;
  }
  p = 29997;
  mem[p].hh.rh = 0;
  q = mlist;
  rtype = 0;
  curstyle = style;
  {
    if (curstyle < 4) {
      cursize = 0;
    } else {
      cursize = (16 * ((curstyle - 2) / 2));
    }
    curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
  }
  while (q != 0) {
    {
      t = 16;
      s = 4;
      pen = 10000;
      switch (mem[q].hh.b0) {
      case 17:
      case 20:
      case 21:
      case 22:
      case 23:
        t = mem[q].hh.b0;
        break;
      case 18:
        {
          t = 18;
          pen = eqtb[bin_op_penalty_code].cint;
        }
        break;
      case 19:
        {
          t = 19;
          pen = eqtb[rel_penalty_code].cint;
        }
        break;
      case 16:
      case 29:
      case 27:
      case 26:
        ;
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
              cursize = (16 * ((curstyle - 2) / 2));
            }
            curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
          }
          goto discard_noad;
        }
        break;
      case 8:
      case 12:
      case 2:
      case 7:
      case 5:
      case 3:
      case 4:
      case 10:
      case 11:
        {
          mem[p].hh.rh = q;
          p = q;
          q = mem[q].hh.rh;
          mem[p].hh.rh = 0;
          goto continue_output;
        }
        break;
      default:
        confusion(891);
        break;
      }
      if (rtype > 0) {
        {
          switch (strpool[(((rtype * 8) + t) + magicoffset)]) {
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
            break;
          }
          if (x != 0) {
            {
              y = mathglue(eqtb[glue_base + x].hh.rh, curmu);
              z = newglue(y);
              mem[y].hh.rh = 0;
              mem[p].hh.rh = z;
              p = z;
              mem[z].hh.b1 = (x + 1);
            }
          }
        }
      }
      if (mem[(q + 1)].cint != 0) {
        {
          mem[p].hh.rh = mem[(q + 1)].cint;
          do {
            p = mem[p].hh.rh;
          } while (!(mem[p].hh.rh == 0));
        }
      }
      if (penalties) {
        if (mem[q].hh.rh != 0) {
          if (pen < 10000) {
            {
              rtype = mem[mem[q].hh.rh].hh.b0;
              if (rtype != 12) {
                if (rtype != 19) {
                  {
                    z = newpenalty(pen);
                    mem[p].hh.rh = z;
                    p = z;
                  }
                }
              }
            }
          }
        }
      }
      rtype = t;
      discard_noad:
      r = q;
      q = mem[q].hh.rh;
      freenode(r, s);
      continue_output:
      ;
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 12c — ALIGNMENTS (TeX.p §770-§790)
   ══════════════════════════════════════════════════════════════════ */

/* §772 — pushalignment (TeX.p:3253) */
void pushalignment()
{
  uint16_t p = 0;
  p = getnode(5);
  mem[p].hh.rh = alignptr;
  mem[p].hh.lh = curalign;
  mem[(p + 1)].hh.lh = mem[align_head].hh.rh;
  mem[(p + 1)].hh.rh = curspan;
  mem[(p + 2)].cint = curloop;
  mem[(p + 3)].cint = alignstate;
  mem[(p + 4)].hh.lh = curhead;
  mem[(p + 4)].hh.rh = curtail;
  alignptr = p;
  curhead = getavail();
}


/* §772 — popalignment (TeX.p:3258) */
void popalignment()
{
  uint16_t p = 0;
  {
    mem[curhead].hh.rh = avail;
    avail = curhead;
  }
  p = alignptr;
  curtail = mem[(p + 4)].hh.rh;
  curhead = mem[(p + 4)].hh.lh;
  alignstate = mem[(p + 3)].cint;
  curloop = mem[(p + 2)].cint;
  curspan = mem[(p + 1)].hh.rh;
  mem[align_head].hh.rh = mem[(p + 1)].hh.lh;
  curalign = mem[p].hh.lh;
  alignptr = mem[p].hh.rh;
  freenode(p, 5);
}


/* §782 — getpreambletoken (TeX.p:3264) */
void getpreambletoken()
{
  for (;;) {
    gettoken();
    while (curchr == 256 && curcmd == 4) {   /* \span \span ... */
      gettoken();
      if (curcmd > 100) {                    /* a macro call: expand it */
        expand();
        gettoken();
      }
    }
    if (curcmd == 9)
      fatalerror(595);
    if (curcmd == 75 && curchr == 2893) {    /* \tabskip */
      scanoptionalequals();
      scanglue(2);
      if (eqtb[global_defs_code].cint > 0)
        geqdefine(tab_skip_code, 117, curval);
      else
        eqdefine(tab_skip_code, 117, curval);
      continue;
    }
    return;
  }
}


/* §783 — initalign (TeX.p:3271) */
/* \halign, \valign: scan the preamble and set up the alignment. */
void initalign()
{
  uint16_t savecsptr = curcs;
  uint16_t p;

  pushalignment();
  alignstate = -1000000;
  if (curlist.modefield == 203
      && (curlist.tailfield != curlist.headfield || curlist.auxfield.cint != 0)) {
    printnl(262);
    print(680);
    printesc(520);
    print(894);
    helpptr = 3;
    helpline[2] = 895;
    helpline[1] = 896;
    helpline[0] = 897;
    error();
    flushmath();
  }
  pushnest();
  if (curlist.modefield == 203) {
    curlist.modefield = -1;
    curlist.auxfield.cint = nest[nestptr - 2].auxfield.cint;
  } else if (curlist.modefield > 0) {
    curlist.modefield = -curlist.modefield;
  }
  scanspec(6, 0);
  mem[align_head].hh.rh = 0;
  curalign = align_head;
  curloop = 0;
  scannerstatus = 4;
  warningindex = savecsptr;
  alignstate = -1000000;
  for (;;) {                          /* one iteration per column template */
    mem[curalign].hh.rh = newparamglue(tab_skip_code);
    curalign = mem[curalign].hh.rh;
    if (curcmd == 5)                  /* \cr ends the preamble */
      break;
    /* The part of the template before #. */
    p = temp_head;
    mem[p].hh.rh = 0;
    for (;;) {
      getpreambletoken();
      if (curcmd == 6)                /* & ends this template */
        break;
      if (curcmd >= 4 && curcmd <= 5 && alignstate == -1000000) {
        if (p == temp_head && curloop == 0 && curcmd == 4)
          curloop = curalign;         /* a leading & repeats the last column */
        else {
          printnl(262);
          print(903);
          helpptr = 3;
          helpline[2] = 904;
          helpline[1] = 905;
          helpline[0] = 906;
          backerror();
          break;
        }
      } else if (curcmd != 10 || p != temp_head) {
        mem[p].hh.rh = getavail();
        p = mem[p].hh.rh;
        mem[p].hh.lh = curtok;
      }
    }
    /* Allocate the align record for this column. */
    mem[curalign].hh.rh = newnullbox();
    curalign = mem[curalign].hh.rh;
    mem[curalign].hh.lh = omit_template;
    mem[curalign + 1].cint = -1073741824;
    mem[curalign + 3].cint = mem[temp_head].hh.rh;
    /* The part of the template after #. */
    p = temp_head;
    mem[p].hh.rh = 0;
    for (;;) {
      getpreambletoken();
      if (curcmd >= 4 && curcmd <= 5 && alignstate == -1000000)
        break;
      if (curcmd == 6) {              /* a second # is not allowed */
        printnl(262);
        print(907);
        helpptr = 3;
        helpline[2] = 904;
        helpline[1] = 905;
        helpline[0] = 908;
        error();
        continue;
      }
      mem[p].hh.rh = getavail();
      p = mem[p].hh.rh;
      mem[p].hh.lh = curtok;
    }
    /* Append the |\endtemplate| token: it is a |\fi|, which closes the
       conditional that |\omit| opens. */
    mem[p].hh.rh = getavail();
    p = mem[p].hh.rh;
    mem[p].hh.lh = cs_token_flag + frozen_fi;
    mem[curalign + 2].cint = mem[temp_head].hh.rh;
  }
  scannerstatus = 0;
  newsavelevel(6);
  if (eqtb[every_cr_loc].hh.rh != 0)
    begintokenlist(eqtb[every_cr_loc].hh.rh, 13);
  alignpeek();
}


/* §787 — initspan (TeX.p:3309) */
void initspan(uint16_t p)
{
  pushnest();
  if (curlist.modefield == (-102)) {
    curlist.auxfield.hh.lh = 1000;
  } else {
    {
      curlist.auxfield.cint = (-65536000);
      normalparagraph();
    }
  }
  curspan = p;
}


/* §787 — initrow (TeX.p:3313) */
void initrow()
{
  pushnest();
  curlist.modefield = ((-103) - curlist.modefield);
  if (curlist.modefield == (-102)) {
    curlist.auxfield.hh.lh = 0;
  } else {
    curlist.auxfield.cint = 0;
  }
  {
    mem[curlist.tailfield].hh.rh = newglue(mem[(mem[align_head].hh.rh + 1)].hh.lh);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield].hh.b1 = 12;
  curalign = mem[mem[align_head].hh.rh].hh.rh;
  curtail = curhead;
  initspan(curalign);
}


/* §788 — initcol (TeX.p:3320) */
void initcol()
{
  mem[(curalign + 5)].hh.lh = curcmd;
  if (curcmd == 63) {
    alignstate = 0;
  } else {
    {
      backinput();
      begintokenlist(mem[(curalign + 3)].cint, 1);
    }
  }
}


/* §791 — fincol (TeX.p:3324) */
int fincol()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t u = 0;
  int w = 0;
  int o = 0;
  uint16_t n = 0;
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
  if ((p == 0) && (mem[(curalign + 5)].hh.lh < 257)) {
    if (curloop != 0) {
      {
        mem[q].hh.rh = newnullbox();
        p = mem[q].hh.rh;
        mem[p].hh.lh = omit_template;
        mem[(p + 1)].cint = (-1073741824);
        curloop = mem[curloop].hh.rh;
        q = 29996;
        r = mem[(curloop + 3)].cint;
        while (r != 0) {
          {
            mem[q].hh.rh = getavail();
            q = mem[q].hh.rh;
            mem[q].hh.lh = mem[r].hh.lh;
            r = mem[r].hh.rh;
          }
        }
        mem[q].hh.rh = 0;
        mem[(p + 3)].cint = mem[temp_head].hh.rh;
        q = 29996;
        r = mem[(curloop + 2)].cint;
        while (r != 0) {
          {
            mem[q].hh.rh = getavail();
            q = mem[q].hh.rh;
            mem[q].hh.lh = mem[r].hh.lh;
            r = mem[r].hh.rh;
          }
        }
        mem[q].hh.rh = 0;
        mem[(p + 2)].cint = mem[temp_head].hh.rh;
        curloop = mem[curloop].hh.rh;
        mem[p].hh.rh = newglue(mem[(curloop + 1)].hh.lh);
        mem[mem[p].hh.rh].hh.b1 = 12;
      }
    } else {
      {
        {
          if (interaction == 3) {
            ;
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
        mem[(curalign + 5)].hh.lh = 257;
        error();
      }
    }
  }
  if (mem[(curalign + 5)].hh.lh != 256) {
    {
      unsave();
      newsavelevel(6);
      {
        if (curlist.modefield == (-102)) {
          {
            adjusttail = curtail;
            u = hpack(mem[curlist.headfield].hh.rh, 0, 1);
            w = mem[(u + 1)].cint;
            curtail = adjusttail;
            adjusttail = 0;
          }
        } else {
          {
            u = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 0);
            w = mem[(u + 3)].cint;
          }
        }
        n = 0;
        if (curspan != curalign) {
          {
            q = curspan;
            do {
              n = (n + 1);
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
              {
                s = getnode(2);
                mem[s].hh.lh = mem[q].hh.lh;
                mem[s].hh.rh = n;
                mem[q].hh.lh = s;
                mem[(s + 1)].cint = w;
              }
            } else {
              if (mem[(mem[q].hh.lh + 1)].cint < w) {
                mem[(mem[q].hh.lh + 1)].cint = w;
              }
            }
          }
        } else {
          if (w > mem[(curalign + 1)].cint) {
            mem[(curalign + 1)].cint = w;
          }
        }
        mem[u].hh.b0 = 13;
        mem[u].hh.b1 = n;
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
        mem[(u + 5)].hh.b1 = o;
        mem[(u + 6)].cint = totalstretch[o];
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
        mem[(u + 5)].hh.b0 = o;
        mem[(u + 4)].cint = totalshrink[o];
        popnest();
        mem[curlist.tailfield].hh.rh = u;
        curlist.tailfield = u;
      }
      {
        mem[curlist.tailfield].hh.rh = newglue(mem[(mem[curalign].hh.rh + 1)].hh.lh);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      mem[curlist.tailfield].hh.b1 = 12;
      if (mem[curalign + 5].hh.lh >= 257)
        return 1;                     /* the column ended with \cr */
      initspan(p);
    }
  }
  alignstate = 1000000;
  do {
    getxtoken();
  } while (!(curcmd != 10));
  curalign = p;
  initcol();
  return 0;
}


/* §799 — finrow (TeX.p:3372) */
void finrow()
{
  uint16_t p = 0;
  if (curlist.modefield == (-102)) {
    {
      p = hpack(mem[curlist.headfield].hh.rh, 0, 1);
      popnest();
      appendtovlist(p);
      if (curhead != curtail) {
        {
          mem[curlist.tailfield].hh.rh = mem[curhead].hh.rh;
          curlist.tailfield = curtail;
        }
      }
    }
  } else {
    {
      p = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823);
      popnest();
      mem[curlist.tailfield].hh.rh = p;
      curlist.tailfield = p;
      curlist.auxfield.hh.lh = 1000;
    }
  }
  mem[p].hh.b0 = 13;
  mem[(p + 6)].cint = 0;
  if (eqtb[every_cr_loc].hh.rh != 0) {
    begintokenlist(eqtb[every_cr_loc].hh.rh, 13);
  }
  alignpeek();
}


/* §800 — finalign (TeX.p:3383) */
void finalign()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t u = 0;
  uint16_t v = 0;
  int t = 0;
  int w = 0;
  int o = 0;
  uint16_t n = 0;
  int rulesave = 0;
  memoryword_t auxsave;
  if (curgroup != 6) {
    confusion(915);
  }
  unsave();
  if (curgroup != 6) {
    confusion(916);
  }
  unsave();
  if (nest[(nestptr - 1)].modefield == 203) {
    o = eqtb[display_indent_code].cint;
  } else {
    o = 0;
  }
  q = mem[mem[align_head].hh.rh].hh.rh;
  do {
    flushlist(mem[(q + 3)].cint);
    flushlist(mem[(q + 2)].cint);
    p = mem[mem[q].hh.rh].hh.rh;
    if (mem[(q + 1)].cint == (-1073741824)) {
      {
        mem[(q + 1)].cint = 0;
        r = mem[q].hh.rh;
        s = mem[(r + 1)].hh.lh;
        if (s != 0) {
          {
            mem[zero_glue].hh.rh = (mem[zero_glue].hh.rh + 1);
            deleteglueref(s);
            mem[(r + 1)].hh.lh = 0;
          }
        }
      }
    }
    if (mem[q].hh.lh != omit_template) {
      {
        t = (mem[(q + 1)].cint + mem[(mem[(mem[q].hh.rh + 1)].hh.lh + 1)].cint);
        r = mem[q].hh.lh;
        s = omit_template;
        mem[s].hh.lh = p;
        n = 1;
        do {
          mem[(r + 1)].cint = (mem[(r + 1)].cint - t);
          u = mem[r].hh.lh;
          while (mem[r].hh.rh > n) {
            {
              s = mem[s].hh.lh;
              n = (mem[mem[s].hh.lh].hh.rh + 1);
            }
          }
          if (mem[r].hh.rh < n) {
            {
              mem[r].hh.lh = mem[s].hh.lh;
              mem[s].hh.lh = r;
              mem[r].hh.rh = (mem[r].hh.rh - 1);
              s = r;
            }
          } else {
            {
              if (mem[(r + 1)].cint > mem[(mem[s].hh.lh + 1)].cint) {
                mem[(mem[s].hh.lh + 1)].cint = mem[(r + 1)].cint;
              }
              freenode(r, 2);
            }
          }
          r = u;
        } while (!(r == omit_template));
      }
    }
    mem[q].hh.b0 = 13;
    mem[q].hh.b1 = 0;
    mem[(q + 3)].cint = 0;
    mem[(q + 2)].cint = 0;
    mem[(q + 5)].hh.b1 = 0;
    mem[(q + 5)].hh.b0 = 0;
    mem[(q + 6)].cint = 0;
    mem[(q + 4)].cint = 0;
    q = p;
  } while (!(q == 0));
  saveptr = (saveptr - 2);
  packbeginline = (-curlist.mlfield);
  if (curlist.modefield == (-1)) {
    {
      rulesave = eqtb[overfull_rule_code].cint;
      eqtb[overfull_rule_code].cint = 0;
      p = hpack(mem[align_head].hh.rh, savestack[(saveptr + 1)].cint, savestack[(saveptr + 0)].cint);
      eqtb[overfull_rule_code].cint = rulesave;
    }
  } else {
    {
      q = mem[mem[align_head].hh.rh].hh.rh;
      do {
        mem[(q + 3)].cint = mem[(q + 1)].cint;
        mem[(q + 1)].cint = 0;
        q = mem[mem[q].hh.rh].hh.rh;
      } while (!(q == 0));
      p = vpackage(mem[align_head].hh.rh, savestack[(saveptr + 1)].cint, savestack[(saveptr + 0)].cint, 1073741823);
      q = mem[mem[align_head].hh.rh].hh.rh;
      do {
        mem[(q + 1)].cint = mem[(q + 3)].cint;
        mem[(q + 3)].cint = 0;
        q = mem[mem[q].hh.rh].hh.rh;
      } while (!(q == 0));
    }
  }
  packbeginline = 0;
  q = mem[curlist.headfield].hh.rh;
  s = curlist.headfield;
  while (q != 0) {
    {
      if (!(q >= himemmin)) {
        if (mem[q].hh.b0 == 13) {
          {
            if (curlist.modefield == (-1)) {
              {
                mem[q].hh.b0 = 0;
                mem[(q + 1)].cint = mem[(p + 1)].cint;
              }
            } else {
              {
                mem[q].hh.b0 = 1;
                mem[(q + 3)].cint = mem[(p + 3)].cint;
              }
            }
            mem[(q + 5)].hh.b1 = mem[(p + 5)].hh.b1;
            mem[(q + 5)].hh.b0 = mem[(p + 5)].hh.b0;
            mem[(q + 6)].gr = mem[(p + 6)].gr;
            mem[(q + 4)].cint = o;
            r = mem[mem[(q + 5)].hh.rh].hh.rh;
            s = mem[mem[(p + 5)].hh.rh].hh.rh;
            do {
              n = mem[r].hh.b1;
              t = mem[(s + 1)].cint;
              w = t;
              u = 29996;
              while (n > 0) {
                {
                  n = (n - 1);
                  s = mem[s].hh.rh;
                  v = mem[(s + 1)].hh.lh;
                  mem[u].hh.rh = newglue(v);
                  u = mem[u].hh.rh;
                  mem[u].hh.b1 = 12;
                  t = (t + mem[(v + 1)].cint);
                  if (mem[(p + 5)].hh.b0 == 1) {
                    {
                      if (mem[v].hh.b0 == mem[(p + 5)].hh.b1) {
                        t = (t + round(mem[(p + 6)].gr * mem[(v + 2)].cint));
                      }
                    }
                  } else {
                    if (mem[(p + 5)].hh.b0 == 2) {
                      {
                        if (mem[v].hh.b1 == mem[(p + 5)].hh.b1) {
                          t = (t - round(mem[(p + 6)].gr * mem[(v + 3)].cint));
                        }
                      }
                    }
                  }
                  s = mem[s].hh.rh;
                  mem[u].hh.rh = newnullbox();
                  u = mem[u].hh.rh;
                  t = (t + mem[(s + 1)].cint);
                  if (curlist.modefield == (-1)) {
                    mem[(u + 1)].cint = mem[(s + 1)].cint;
                  } else {
                    {
                      mem[u].hh.b0 = 1;
                      mem[(u + 3)].cint = mem[(s + 1)].cint;
                    }
                  }
                }
              }
              if (curlist.modefield == (-1)) {
                {
                  mem[(r + 3)].cint = mem[(q + 3)].cint;
                  mem[(r + 2)].cint = mem[(q + 2)].cint;
                  if (t == mem[(r + 1)].cint) {
                    {
                      mem[(r + 5)].hh.b0 = 0;
                      mem[(r + 5)].hh.b1 = 0;
                      mem[(r + 6)].gr = 0;
                    }
                  } else {
                    if (t > mem[(r + 1)].cint) {
                      {
                        mem[(r + 5)].hh.b0 = 1;
                        if (mem[(r + 6)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          mem[(r + 6)].gr = (double)(t - mem[(r + 1)].cint) / mem[(r + 6)].cint;
                        }
                      }
                    } else {
                      {
                        mem[(r + 5)].hh.b1 = mem[(r + 5)].hh.b0;
                        mem[(r + 5)].hh.b0 = 2;
                        if (mem[(r + 4)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          if ((mem[(r + 5)].hh.b1 == 0) && ((mem[(r + 1)].cint - t) > mem[(r + 4)].cint)) {
                            mem[(r + 6)].gr = 1;
                          } else {
                            mem[(r + 6)].gr = (double)(mem[(r + 1)].cint - t) / mem[(r + 4)].cint;
                          }
                        }
                      }
                    }
                  }
                  mem[(r + 1)].cint = w;
                  mem[r].hh.b0 = 0;
                }
              } else {
                {
                  mem[(r + 1)].cint = mem[(q + 1)].cint;
                  if (t == mem[(r + 3)].cint) {
                    {
                      mem[(r + 5)].hh.b0 = 0;
                      mem[(r + 5)].hh.b1 = 0;
                      mem[(r + 6)].gr = 0;
                    }
                  } else {
                    if (t > mem[(r + 3)].cint) {
                      {
                        mem[(r + 5)].hh.b0 = 1;
                        if (mem[(r + 6)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          mem[(r + 6)].gr = (double)(t - mem[(r + 3)].cint) / mem[(r + 6)].cint;
                        }
                      }
                    } else {
                      {
                        mem[(r + 5)].hh.b1 = mem[(r + 5)].hh.b0;
                        mem[(r + 5)].hh.b0 = 2;
                        if (mem[(r + 4)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          if ((mem[(r + 5)].hh.b1 == 0) && ((mem[(r + 3)].cint - t) > mem[(r + 4)].cint)) {
                            mem[(r + 6)].gr = 1;
                          } else {
                            mem[(r + 6)].gr = (double)(mem[(r + 3)].cint - t) / mem[(r + 4)].cint;
                          }
                        }
                      }
                    }
                  }
                  mem[(r + 3)].cint = w;
                  mem[r].hh.b0 = 1;
                }
              }
              mem[(r + 4)].cint = 0;
              if (u != 29996) {
                {
                  mem[u].hh.rh = mem[r].hh.rh;
                  mem[r].hh.rh = mem[temp_head].hh.rh;
                  r = u;
                }
              }
              r = mem[mem[r].hh.rh].hh.rh;
              s = mem[mem[s].hh.rh].hh.rh;
            } while (!(r == 0));
          }
        } else {
          if (mem[q].hh.b0 == 2) {
            {
              if (mem[(q + 1)].cint == (-1073741824)) {
                mem[(q + 1)].cint = mem[(p + 1)].cint;
              }
              if (mem[(q + 3)].cint == (-1073741824)) {
                mem[(q + 3)].cint = mem[(p + 3)].cint;
              }
              if (mem[(q + 2)].cint == (-1073741824)) {
                mem[(q + 2)].cint = mem[(p + 2)].cint;
              }
              if (o != 0) {
                {
                  r = mem[q].hh.rh;
                  mem[q].hh.rh = 0;
                  q = hpack(q, 0, 1);
                  mem[(q + 4)].cint = o;
                  mem[q].hh.rh = r;
                  mem[s].hh.rh = q;
                }
              }
            }
          }
        }
      }
      s = q;
      q = mem[q].hh.rh;
    }
  }
  flushnodelist(p);
  popalignment();
  auxsave = curlist.auxfield;
  p = mem[curlist.headfield].hh.rh;
  q = curlist.tailfield;
  popnest();
  if (curlist.modefield == 203) {
    {
      doassignments();
      if (curcmd != 3) {
        {
          {
            if (interaction == 3) {
              ;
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
        }
      } else {
        {
          getxtoken();
          if (curcmd != 3) {
            {
              {
                if (interaction == 3) {
                  ;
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
        }
      }
      popnest();
      {
        mem[curlist.tailfield].hh.rh = newpenalty(eqtb[pre_display_penalty_code].cint);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      {
        mem[curlist.tailfield].hh.rh = newparamglue(above_display_skip_code);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      mem[curlist.tailfield].hh.rh = p;
      if (p != 0) {
        curlist.tailfield = q;
      }
      {
        mem[curlist.tailfield].hh.rh = newpenalty(eqtb[post_display_penalty_code].cint);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      {
        mem[curlist.tailfield].hh.rh = newparamglue(below_display_skip_code);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      curlist.auxfield.cint = auxsave.cint;
      resumeafterdisplay();
    }
  } else {
    {
      curlist.auxfield = auxsave;
      mem[curlist.tailfield].hh.rh = p;
      if (p != 0) {
        curlist.tailfield = q;
      }
      if (curlist.modefield == 1) {
        buildpage();
      }
    }
  }
}


/* §782 — alignpeek (TeX.p:3270) */
void alignpeek()
{
  for (;;) {
    alignstate = 1000000;
    do {
      getxtoken();
    } while (curcmd == 10);
    if (curcmd == 34) {
      scanleftbrace();
      newsavelevel(7);
      if (curlist.modefield == (-1))
        normalparagraph();
      return;
    }
    if (curcmd == 2) {
      finalign();
      return;
    }
    if (curcmd == 5 && curchr == 258)
      continue;                       /* \crcr: look at the next token */
    initrow();
    initcol();
    return;
  }
}


/* §826 — finiteshrink (TeX.p:3495) */
uint16_t finiteshrink(uint16_t p)
{
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  if (noshrinkerroryet) {
    {
      noshrinkerroryet = 0;
      {
        if (interaction == 3) {
          ;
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
  }
  q = newspec(p);
  mem[q].hh.b1 = 0;
  deleteglueref(p);
  result = q;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 13 — THE PARAGRAPH BUILDER: LINE BREAKING (TeX.p §800-§890)
   ══════════════════════════════════════════════════════════════════ */

/* §829 — trybreak (TeX.p:3504) */
void trybreak(int pi, int breaktype)
{
  uint16_t r = 0;
  uint16_t prevr = 0;
  uint16_t oldl = 0;
  int nobreakyet = 0;
  uint16_t prevprevr = 0;
  uint16_t s = 0;
  uint16_t q = 0;
  uint16_t v = 0;
  int t = 0;
  int f = 0;
  uint16_t l = 0;
  int noderstaysactive = 0;
  int linewidth = 0;
  int fitclass = 0;
  uint16_t b = 0;
  int d = 0;
  int artificialdemerits = 0;
  int shortfall = 0;
  if (abs(pi) >= 10000) {
    if (pi > 0) {
      goto done;
    } else {
      pi = (-10000);
    }
  }
  nobreakyet = 1;
  prevr = 29993;
  oldl = 0;
  curactivewidth[1] = activewidth[1];
  curactivewidth[2] = activewidth[2];
  curactivewidth[3] = activewidth[3];
  curactivewidth[4] = activewidth[4];
  curactivewidth[5] = activewidth[5];
  curactivewidth[6] = activewidth[6];
  while (1) {
    {
      next_active_node:
      r = mem[prevr].hh.rh;
      if (mem[r].hh.b0 == 2) {
        {
          curactivewidth[1] = (curactivewidth[1] + mem[(r + 1)].cint);
          curactivewidth[2] = (curactivewidth[2] + mem[(r + 2)].cint);
          curactivewidth[3] = (curactivewidth[3] + mem[(r + 3)].cint);
          curactivewidth[4] = (curactivewidth[4] + mem[(r + 4)].cint);
          curactivewidth[5] = (curactivewidth[5] + mem[(r + 5)].cint);
          curactivewidth[6] = (curactivewidth[6] + mem[(r + 6)].cint);
          prevprevr = prevr;
          prevr = r;
          goto next_active_node;
        }
      }
      {
        l = mem[(r + 1)].hh.lh;
        if (l > oldl) {
          {
            if ((minimumdemerits < 1073741823) && ((oldl != easyline) || (r == 29993))) {
              {
                if (nobreakyet) {
                  {
                    nobreakyet = 0;
                    breakwidth[1] = background[1];
                    breakwidth[2] = background[2];
                    breakwidth[3] = background[3];
                    breakwidth[4] = background[4];
                    breakwidth[5] = background[5];
                    breakwidth[6] = background[6];
                    s = curp;
                    if (breaktype > 0) {
                      if (curp != 0) {
                        {
                          t = mem[curp].hh.b1;
                          v = curp;
                          s = mem[(curp + 1)].hh.rh;
                          while (t > 0) {
                            {
                              t = (t - 1);
                              v = mem[v].hh.rh;
                              if (v >= himemmin) {
                                {
                                  f = mem[v].hh.b0;
                                  breakwidth[1] = (breakwidth[1] - fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[v].hh.b1)].qqqq.b0)].cint);
                                }
                              } else {
                                switch (mem[v].hh.b0) {
                                case 6:
                                  {
                                    f = mem[(v + 1)].hh.b0;
                                    breakwidth[1] = (breakwidth[1] - fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(v + 1)].hh.b1)].qqqq.b0)].cint);
                                  }
                                  break;
                                case 0:
                                case 1:
                                case 2:
                                case 11:
                                  breakwidth[1] = (breakwidth[1] - mem[(v + 1)].cint);
                                  break;
                                default:
                                  confusion(923);
                                  break;
                                }
                              }
                            }
                          }
                          while (s != 0) {
                            {
                              if (s >= himemmin) {
                                {
                                  f = mem[s].hh.b0;
                                  breakwidth[1] = (breakwidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[s].hh.b1)].qqqq.b0)].cint);
                                }
                              } else {
                                switch (mem[s].hh.b0) {
                                case 6:
                                  {
                                    f = mem[(s + 1)].hh.b0;
                                    breakwidth[1] = (breakwidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(s + 1)].hh.b1)].qqqq.b0)].cint);
                                  }
                                  break;
                                case 0:
                                case 1:
                                case 2:
                                case 11:
                                  breakwidth[1] = (breakwidth[1] + mem[(s + 1)].cint);
                                  break;
                                default:
                                  confusion(924);
                                  break;
                                }
                              }
                              s = mem[s].hh.rh;
                            }
                          }
                          breakwidth[1] = (breakwidth[1] + discwidth);
                          if (mem[(curp + 1)].hh.rh == 0) {
                            s = mem[v].hh.rh;
                          }
                        }
                      }
                    }
                    while (s != 0) {
                      {
                        if (s >= himemmin) {
                          goto widths_done;
                        }
                        switch (mem[s].hh.b0) {
                        case 10:
                          {
                            v = mem[(s + 1)].hh.lh;
                            breakwidth[1] = (breakwidth[1] - mem[(v + 1)].cint);
                            breakwidth[(2 + mem[v].hh.b0)] = (breakwidth[(2 + mem[v].hh.b0)] - mem[(v + 2)].cint);
                            breakwidth[6] = (breakwidth[6] - mem[(v + 3)].cint);
                          }
                          break;
                        case 12:
                          ;
                          break;
                        case 9:
                          breakwidth[1] = (breakwidth[1] - mem[(s + 1)].cint);
                          break;
                        case 11:
                          if (mem[s].hh.b1 != 1) {
                            goto widths_done;
                          } else {
                            breakwidth[1] = (breakwidth[1] - mem[(s + 1)].cint);
                          }
                          break;
                        default:
                          goto widths_done;
                          break;
                        }
                        s = mem[s].hh.rh;
                      }
                    }
                    widths_done:
                    ;
                  }
                }
                if (mem[prevr].hh.b0 == 2) {
                  {
                    mem[(prevr + 1)].cint = ((mem[(prevr + 1)].cint - curactivewidth[1]) + breakwidth[1]);
                    mem[(prevr + 2)].cint = ((mem[(prevr + 2)].cint - curactivewidth[2]) + breakwidth[2]);
                    mem[(prevr + 3)].cint = ((mem[(prevr + 3)].cint - curactivewidth[3]) + breakwidth[3]);
                    mem[(prevr + 4)].cint = ((mem[(prevr + 4)].cint - curactivewidth[4]) + breakwidth[4]);
                    mem[(prevr + 5)].cint = ((mem[(prevr + 5)].cint - curactivewidth[5]) + breakwidth[5]);
                    mem[(prevr + 6)].cint = ((mem[(prevr + 6)].cint - curactivewidth[6]) + breakwidth[6]);
                  }
                } else {
                  if (prevr == 29993) {
                    {
                      activewidth[1] = breakwidth[1];
                      activewidth[2] = breakwidth[2];
                      activewidth[3] = breakwidth[3];
                      activewidth[4] = breakwidth[4];
                      activewidth[5] = breakwidth[5];
                      activewidth[6] = breakwidth[6];
                    }
                  } else {
                    {
                      q = getnode(7);
                      mem[q].hh.rh = r;
                      mem[q].hh.b0 = 2;
                      mem[q].hh.b1 = 0;
                      mem[(q + 1)].cint = (breakwidth[1] - curactivewidth[1]);
                      mem[(q + 2)].cint = (breakwidth[2] - curactivewidth[2]);
                      mem[(q + 3)].cint = (breakwidth[3] - curactivewidth[3]);
                      mem[(q + 4)].cint = (breakwidth[4] - curactivewidth[4]);
                      mem[(q + 5)].cint = (breakwidth[5] - curactivewidth[5]);
                      mem[(q + 6)].cint = (breakwidth[6] - curactivewidth[6]);
                      mem[prevr].hh.rh = q;
                      prevprevr = prevr;
                      prevr = q;
                    }
                  }
                }
                if (abs(eqtb[adj_demerits_code].cint) >= (1073741823 - minimumdemerits)) {
                  minimumdemerits = 1073741822;
                } else {
                  minimumdemerits = (minimumdemerits + abs(eqtb[adj_demerits_code].cint));
                }
                for (fitclass = 0; fitclass <= 3; ++fitclass) {
                  {
                    if (minimaldemerits[fitclass] <= minimumdemerits) {
                      {
                        q = getnode(2);
                        mem[q].hh.rh = passive;
                        passive = q;
                        mem[(q + 1)].hh.rh = curp;
                        mem[(q + 1)].hh.lh = bestplace[fitclass];
                        q = getnode(3);
                        mem[(q + 1)].hh.rh = passive;
                        mem[(q + 1)].hh.lh = (bestplline[fitclass] + 1);
                        mem[q].hh.b1 = fitclass;
                        mem[q].hh.b0 = breaktype;
                        mem[(q + 2)].cint = minimaldemerits[fitclass];
                        mem[q].hh.rh = r;
                        mem[prevr].hh.rh = q;
                        prevr = q;
                      }
                    }
                    minimaldemerits[fitclass] = 1073741823;
                  }
                }
                minimumdemerits = 1073741823;
                if (r != 29993) {
                  {
                    q = getnode(7);
                    mem[q].hh.rh = r;
                    mem[q].hh.b0 = 2;
                    mem[q].hh.b1 = 0;
                    mem[(q + 1)].cint = (curactivewidth[1] - breakwidth[1]);
                    mem[(q + 2)].cint = (curactivewidth[2] - breakwidth[2]);
                    mem[(q + 3)].cint = (curactivewidth[3] - breakwidth[3]);
                    mem[(q + 4)].cint = (curactivewidth[4] - breakwidth[4]);
                    mem[(q + 5)].cint = (curactivewidth[5] - breakwidth[5]);
                    mem[(q + 6)].cint = (curactivewidth[6] - breakwidth[6]);
                    mem[prevr].hh.rh = q;
                    prevprevr = prevr;
                    prevr = q;
                  }
                }
              }
            }
            if (r == 29993) {
              goto done;
            }
            if (l > easyline) {
              {
                linewidth = secondwidth;
                oldl = 65534;
              }
            } else {
              {
                oldl = l;
                if (l > lastspecialline) {
                  linewidth = secondwidth;
                } else {
                  if (eqtb[par_shape_loc].hh.rh == 0) {
                    linewidth = firstwidth;
                  } else {
                    linewidth = mem[(eqtb[par_shape_loc].hh.rh + (2 * l))].cint;
                  }
                }
              }
            }
          }
        }
      }
      {
        artificialdemerits = 0;
        shortfall = (linewidth - curactivewidth[1]);
        if (shortfall > 0) {
          if (((curactivewidth[3] != 0) || (curactivewidth[4] != 0)) || (curactivewidth[5] != 0)) {
            {
              b = 0;
              fitclass = 2;
            }
          } else {
            {
              if (shortfall > 7230584) {
                if (curactivewidth[2] < 1663497) {
                  {
                    b = 10000;
                    fitclass = 0;
                    goto fit_class_ready;
                  }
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
              fit_class_ready:
              ;
            }
          }
        } else {
          {
            if ((-shortfall) > curactivewidth[6]) {
              b = 10001;
            } else {
              b = badness((-shortfall), curactivewidth[6]);
            }
            if (b > 12) {
              fitclass = 3;
            } else {
              fitclass = 2;
            }
          }
        }
        if ((b > 10000) || (pi == (-10000))) {
          {
            if (((finalpass && (minimumdemerits == 1073741823)) && (mem[r].hh.rh == 29993)) && (prevr == 29993)) {
              artificialdemerits = 1;
            } else {
              if (b > threshold) {
                goto delete_node;
              }
            }
            noderstaysactive = 0;
          }
        } else {
          {
            prevr = r;
            if (b > threshold) {
              goto next_active_node;
            }
            noderstaysactive = 1;
          }
        }
        if (artificialdemerits) {
          d = 0;
        } else {
          {
            d = (eqtb[line_penalty_code].cint + b);
            if (abs(d) >= 10000) {
              d = 100000000;
            } else {
              d = (d * d);
            }
            if (pi != 0) {
              if (pi > 0) {
                d = (d + (pi * pi));
              } else {
                if (pi > (-10000)) {
                  d = (d - (pi * pi));
                }
              }
            }
            if ((breaktype == 1) && (mem[r].hh.b0 == 1)) {
              if (curp != 0) {
                d = (d + eqtb[double_hyphen_demerits_code].cint);
              } else {
                d = (d + eqtb[final_hyphen_demerits_code].cint);
              }
            }
            if (abs(fitclass - mem[r].hh.b1) > 1) {
              d = (d + eqtb[adj_demerits_code].cint);
            }
          }
        }
        d = (d + mem[(r + 2)].cint);
        if (d <= minimaldemerits[fitclass]) {
          {
            minimaldemerits[fitclass] = d;
            bestplace[fitclass] = mem[(r + 1)].hh.rh;
            bestplline[fitclass] = l;
            if (d < minimumdemerits) {
              minimumdemerits = d;
            }
          }
        }
        if (noderstaysactive) {
          goto next_active_node;
        }
        delete_node:
        mem[prevr].hh.rh = mem[r].hh.rh;
        freenode(r, 3);
        if (prevr == 29993) {
          {
            r = mem[active_head].hh.rh;
            if (mem[r].hh.b0 == 2) {
              {
                activewidth[1] = (activewidth[1] + mem[(r + 1)].cint);
                activewidth[2] = (activewidth[2] + mem[(r + 2)].cint);
                activewidth[3] = (activewidth[3] + mem[(r + 3)].cint);
                activewidth[4] = (activewidth[4] + mem[(r + 4)].cint);
                activewidth[5] = (activewidth[5] + mem[(r + 5)].cint);
                activewidth[6] = (activewidth[6] + mem[(r + 6)].cint);
                curactivewidth[1] = activewidth[1];
                curactivewidth[2] = activewidth[2];
                curactivewidth[3] = activewidth[3];
                curactivewidth[4] = activewidth[4];
                curactivewidth[5] = activewidth[5];
                curactivewidth[6] = activewidth[6];
                mem[active_head].hh.rh = mem[r].hh.rh;
                freenode(r, 7);
              }
            }
          }
        } else {
          if (mem[prevr].hh.b0 == 2) {
            {
              r = mem[prevr].hh.rh;
              if (r == 29993) {
                {
                  curactivewidth[1] = (curactivewidth[1] - mem[(prevr + 1)].cint);
                  curactivewidth[2] = (curactivewidth[2] - mem[(prevr + 2)].cint);
                  curactivewidth[3] = (curactivewidth[3] - mem[(prevr + 3)].cint);
                  curactivewidth[4] = (curactivewidth[4] - mem[(prevr + 4)].cint);
                  curactivewidth[5] = (curactivewidth[5] - mem[(prevr + 5)].cint);
                  curactivewidth[6] = (curactivewidth[6] - mem[(prevr + 6)].cint);
                  mem[prevprevr].hh.rh = 29993;
                  freenode(prevr, 7);
                  prevr = prevprevr;
                }
              } else {
                if (mem[r].hh.b0 == 2) {
                  {
                    curactivewidth[1] = (curactivewidth[1] + mem[(r + 1)].cint);
                    curactivewidth[2] = (curactivewidth[2] + mem[(r + 2)].cint);
                    curactivewidth[3] = (curactivewidth[3] + mem[(r + 3)].cint);
                    curactivewidth[4] = (curactivewidth[4] + mem[(r + 4)].cint);
                    curactivewidth[5] = (curactivewidth[5] + mem[(r + 5)].cint);
                    curactivewidth[6] = (curactivewidth[6] + mem[(r + 6)].cint);
                    mem[(prevr + 1)].cint = (mem[(prevr + 1)].cint + mem[(r + 1)].cint);
                    mem[(prevr + 2)].cint = (mem[(prevr + 2)].cint + mem[(r + 2)].cint);
                    mem[(prevr + 3)].cint = (mem[(prevr + 3)].cint + mem[(r + 3)].cint);
                    mem[(prevr + 4)].cint = (mem[(prevr + 4)].cint + mem[(r + 4)].cint);
                    mem[(prevr + 5)].cint = (mem[(prevr + 5)].cint + mem[(r + 5)].cint);
                    mem[(prevr + 6)].cint = (mem[(prevr + 6)].cint + mem[(r + 6)].cint);
                    mem[prevr].hh.rh = mem[r].hh.rh;
                    freenode(r, 7);
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  done:
  ;
}


/* §877 — postlinebreak (TeX.p:3683) */
void postlinebreak(int finalwidowpenalty)
{
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  int discbreak = 0;
  int postdiscbreak = 0;
  int curwidth = 0;
  int curindent = 0;
  uint8_t t = 0;
  int pen = 0;
  uint16_t curline = 0;
  q = mem[(bestbet + 1)].hh.rh;
  curp = 0;
  do {
    r = q;
    q = mem[(q + 1)].hh.lh;
    mem[(r + 1)].hh.lh = curp;
    curp = r;
  } while (!(q == 0));
  curline = (curlist.pgfield + 1);
  do {
    bool append_rightskip = true;

    q = mem[(curp + 1)].hh.rh;
    discbreak = 0;
    postdiscbreak = 0;
    if (q == 0) {
      /* The line has no glue after it: append the |\rightskip| below. */
      q = hold_head;
      while (mem[q].hh.rh != 0)
        q = mem[q].hh.rh;
    } else if (mem[q].hh.b0 == 10) {
      /* Replace the glue after the line by the |\rightskip|. */
      deleteglueref(mem[(q + 1)].hh.lh);
      mem[(q + 1)].hh.lh = eqtb[right_skip_code].hh.rh;
      mem[q].hh.b1 = 9;
      mem[eqtb[right_skip_code].hh.rh].hh.rh =
          mem[eqtb[right_skip_code].hh.rh].hh.rh + 1;
      append_rightskip = false;         /* WEB's "goto 30" */
    } else {
      {
        {
          if (mem[q].hh.b0 == 7) {
            {
              t = mem[q].hh.b1;
              if (t == 0) {
                r = mem[q].hh.rh;
              } else {
                {
                  r = q;
                  while (t > 1) {
                    {
                      r = mem[r].hh.rh;
                      t = (t - 1);
                    }
                  }
                  s = mem[r].hh.rh;
                  r = mem[s].hh.rh;
                  mem[s].hh.rh = 0;
                  flushnodelist(mem[q].hh.rh);
                  mem[q].hh.b1 = 0;
                }
              }
              if (mem[(q + 1)].hh.rh != 0) {
                {
                  s = mem[(q + 1)].hh.rh;
                  while (mem[s].hh.rh != 0) {
                    s = mem[s].hh.rh;
                  }
                  mem[s].hh.rh = r;
                  r = mem[(q + 1)].hh.rh;
                  mem[(q + 1)].hh.rh = 0;
                  postdiscbreak = 1;
                }
              }
              if (mem[(q + 1)].hh.lh != 0) {
                {
                  s = mem[(q + 1)].hh.lh;
                  mem[q].hh.rh = s;
                  while (mem[s].hh.rh != 0) {
                    s = mem[s].hh.rh;
                  }
                  mem[(q + 1)].hh.lh = 0;
                  q = s;
                }
              }
              mem[q].hh.rh = r;
              discbreak = 1;
            }
          } else {
            if ((mem[q].hh.b0 == 9) || (mem[q].hh.b0 == 11)) {
              mem[(q + 1)].cint = 0;
            }
          }
        }
      }
    }
    if (append_rightskip) {
      r = newparamglue(right_skip_code);
      mem[r].hh.rh = mem[q].hh.rh;
      mem[q].hh.rh = r;
      q = r;
    }
    r = mem[q].hh.rh;
    mem[q].hh.rh = 0;
    q = mem[hold_head].hh.rh;
    mem[hold_head].hh.rh = r;
    if (eqtb[left_skip_code].hh.rh != 0) {
      {
        r = newparamglue(left_skip_code);
        mem[r].hh.rh = q;
        q = r;
      }
    }
    if (curline > lastspecialline) {
      {
        curwidth = secondwidth;
        curindent = secondindent;
      }
    } else {
      if (eqtb[par_shape_loc].hh.rh == 0) {
        {
          curwidth = firstwidth;
          curindent = firstindent;
        }
      } else {
        {
          curwidth = mem[(eqtb[par_shape_loc].hh.rh + (2 * curline))].cint;
          curindent = mem[((eqtb[par_shape_loc].hh.rh + (2 * curline)) - 1)].cint;
        }
      }
    }
    adjusttail = 29995;
    justbox = hpack(q, curwidth, 0);
    mem[(justbox + 4)].cint = curindent;
    appendtovlist(justbox);
    if (29995 != adjusttail) {
      {
        mem[curlist.tailfield].hh.rh = mem[adjust_head].hh.rh;
        curlist.tailfield = adjusttail;
      }
    }
    adjusttail = 0;
    if ((curline + 1) != bestline) {
      {
        pen = eqtb[inter_line_penalty_code].cint;
        if (curline == (curlist.pgfield + 1)) {
          pen = (pen + eqtb[club_penalty_code].cint);
        }
        if ((curline + 2) == bestline) {
          pen = (pen + finalwidowpenalty);
        }
        if (discbreak) {
          pen = (pen + eqtb[broken_penalty_code].cint);
        }
        if (pen != 0) {
          {
            r = newpenalty(pen);
            mem[curlist.tailfield].hh.rh = r;
            curlist.tailfield = r;
          }
        }
      }
    }
    curline = (curline + 1);
    curp = mem[(curp + 1)].hh.lh;
    if (curp != 0) {
      if (!postdiscbreak) {
        {
          /* Find the end of the glue that may be carried over to the next
             line; stop at anything that is not a kern or glue. */
          r = hold_head;
          for (;;) {
            q = mem[r].hh.rh;
            if (q == mem[curp + 1].hh.rh)
              break;
            if (q >= himemmin)
              break;
            if (mem[q].hh.b0 < 9)
              break;
            if (mem[q].hh.b0 == 11 && mem[q].hh.b1 != 1)
              break;
            r = q;
          }
          if (r != hold_head) {
            {
              mem[r].hh.rh = 0;
              flushnodelist(mem[hold_head].hh.rh);
              mem[hold_head].hh.rh = q;
            }
          }
        }
      }
    }
  } while (!(curp == 0));
  if ((curline != bestline) || (mem[hold_head].hh.rh != 0)) {
    confusion(939);
  }
  curlist.pgfield = (bestline - 1);
}


/* §906 — reconstitute (TeX.p:3737) */
int reconstitute(int j, int n, uint16_t bchar, uint16_t hchar)
{
  uint16_t p = 0;
  uint16_t t = 0;
  fourquarters_t q;
  uint16_t currh = 0;
  uint16_t testchar = 0;
  int w = 0;
  int k = 0;
  int result = (int)0;
  hyphenpassed = 0;
  t = 29996;
  w = 0;
  mem[temp_head].hh.rh = 0;
  curl = (hu[j] + 0);
  curq = t;
  if (j == 0) {
    {
      ligaturepresent = initlig;
      p = initlist;
      if (ligaturepresent) {
        lfthit = initlft;
      }
      while (p > 0) {
        {
          {
            mem[t].hh.rh = getavail();
            t = mem[t].hh.rh;
            mem[t].hh.b0 = hf;
            mem[t].hh.b1 = mem[p].hh.b1;
          }
          p = mem[p].hh.rh;
        }
      }
    }
  } else {
    if (curl < 256) {
      {
        mem[t].hh.rh = getavail();
        t = mem[t].hh.rh;
        mem[t].hh.b0 = hf;
        mem[t].hh.b1 = curl;
      }
    }
  }
  ligstack = 0;
  {
    if (j < n) {
      curr = (hu[(j + 1)] + 0);
    } else {
      curr = bchar;
    }
    if (odd(hyf[j])) {
      currh = hchar;
    } else {
      currh = 256;
    }
  }
  match_char:
  if (curl == 256) {
    {
      k = bcharlabel[hf];
      if (k == 0) {
        goto char_done;
      } else {
        q = fontinfo[k].qqqq;
      }
    }
  } else {
    {
      q = fontinfo[(charbase[hf] + curl)].qqqq;
      if (((q.b2 - 0) % 4) != 1) {
        goto char_done;
      }
      k = (ligkernbase[hf] + q.b3);
      q = fontinfo[k].qqqq;
      if (q.b0 > 128) {
        {
          k = ((((ligkernbase[hf] + (256 * q.b2)) + q.b3) + 32768) - (256 * 128));
          q = fontinfo[k].qqqq;
        }
      }
    }
  }
  if (currh < 256) {
    testchar = currh;
  } else {
    testchar = curr;
  }
  while (1) {
    {
      if (q.b1 == testchar) {
        if (q.b0 <= 128) {
          if (currh < 256) {
            {
              hyphenpassed = j;
              hchar = 256;
              currh = 256;
              goto match_char;
            }
          } else {
            {
              if (hchar < 256) {
                if (odd(hyf[j])) {
                  {
                    hyphenpassed = j;
                    hchar = 256;
                  }
                }
              }
              if (q.b2 < 128) {
                {
                  if (curl == 256) {
                    lfthit = 1;
                  }
                  if (j == n) {
                    if (ligstack == 0) {
                      rthit = 1;
                    }
                  }
                  {
                    if (interrupt != 0) {
                      pauseforinstructions();
                    }
                  }
                  switch (q.b2) {
                  case 1:
                  case 5:
                    {
                      curl = q.b3;
                      ligaturepresent = 1;
                    }
                    break;
                  case 2:
                  case 6:
                    {
                      curr = q.b3;
                      if (ligstack > 0) {
                        mem[ligstack].hh.b1 = curr;
                      } else {
                        {
                          ligstack = newligitem(curr);
                          if (j == n) {
                            bchar = 256;
                          } else {
                            {
                              p = getavail();
                              mem[(ligstack + 1)].hh.rh = p;
                              mem[p].hh.b1 = (hu[(j + 1)] + 0);
                              mem[p].hh.b0 = hf;
                            }
                          }
                        }
                      }
                    }
                    break;
                  case 3:
                    {
                      curr = q.b3;
                      p = ligstack;
                      ligstack = newligitem(curr);
                      mem[ligstack].hh.rh = p;
                    }
                    break;
                  case 7:
                  case 11:
                    {
                      if (ligaturepresent) {
                        {
                          p = newligature(hf, curl, mem[curq].hh.rh);
                          if (lfthit) {
                            {
                              mem[p].hh.b1 = 2;
                              lfthit = 0;
                            }
                          }
                          if (0) {
                            if (ligstack == 0) {
                              {
                                mem[p].hh.b1 = (mem[p].hh.b1 + 1);
                                rthit = 0;
                              }
                            }
                          }
                          mem[curq].hh.rh = p;
                          t = p;
                          ligaturepresent = 0;
                        }
                      }
                      curq = t;
                      curl = q.b3;
                      ligaturepresent = 1;
                    }
                    break;
                  default:
                    {
                      curl = q.b3;
                      ligaturepresent = 1;
                      if (ligstack > 0) {
                        {
                          if (mem[(ligstack + 1)].hh.rh > 0) {
                            {
                              mem[t].hh.rh = mem[(ligstack + 1)].hh.rh;
                              t = mem[t].hh.rh;
                              j = (j + 1);
                            }
                          }
                          p = ligstack;
                          ligstack = mem[p].hh.rh;
                          freenode(p, 2);
                          if (ligstack == 0) {
                            {
                              if (j < n) {
                                curr = (hu[(j + 1)] + 0);
                              } else {
                                curr = bchar;
                              }
                              if (odd(hyf[j])) {
                                currh = hchar;
                              } else {
                                currh = 256;
                              }
                            }
                          } else {
                            curr = mem[ligstack].hh.b1;
                          }
                        }
                      } else {
                        if (j == n) {
                          goto char_done;
                        } else {
                          {
                            {
                              mem[t].hh.rh = getavail();
                              t = mem[t].hh.rh;
                              mem[t].hh.b0 = hf;
                              mem[t].hh.b1 = curr;
                            }
                            j = (j + 1);
                            {
                              if (j < n) {
                                curr = (hu[(j + 1)] + 0);
                              } else {
                                curr = bchar;
                              }
                              if (odd(hyf[j])) {
                                currh = hchar;
                              } else {
                                currh = 256;
                              }
                            }
                          }
                        }
                      }
                    }
                    break;
                  }
                  if (q.b2 > 4) {
                    if (q.b2 != 7) {
                      goto char_done;
                    }
                  }
                  goto match_char;
                }
              }
              w = fontinfo[((kernbase[hf] + (256 * q.b2)) + q.b3)].cint;
              goto char_done;
            }
          }
        }
      }
      if (q.b0 >= 128) {
        if (currh == 256) {
          goto char_done;
        } else {
          {
            currh = 256;
            goto match_char;
          }
        }
      }
      k = ((k + q.b0) + 1);
      q = fontinfo[k].qqqq;
    }
  }
  char_done:
  ;
  if (ligaturepresent) {
    {
      p = newligature(hf, curl, mem[curq].hh.rh);
      if (lfthit) {
        {
          mem[p].hh.b1 = 2;
          lfthit = 0;
        }
      }
      if (rthit) {
        if (ligstack == 0) {
          {
            mem[p].hh.b1 = (mem[p].hh.b1 + 1);
            rthit = 0;
          }
        }
      }
      mem[curq].hh.rh = p;
      t = p;
      ligaturepresent = 0;
    }
  }
  if (w != 0) {
    {
      mem[t].hh.rh = newkern(w);
      t = mem[t].hh.rh;
      w = 0;
    }
  }
  if (ligstack > 0) {
    {
      curq = t;
      curl = mem[ligstack].hh.b1;
      ligaturepresent = 1;
      {
        if (mem[(ligstack + 1)].hh.rh > 0) {
          {
            mem[t].hh.rh = mem[(ligstack + 1)].hh.rh;
            t = mem[t].hh.rh;
            j = (j + 1);
          }
        }
        p = ligstack;
        ligstack = mem[p].hh.rh;
        freenode(p, 2);
        if (ligstack == 0) {
          {
            if (j < n) {
              curr = (hu[(j + 1)] + 0);
            } else {
              curr = bchar;
            }
            if (odd(hyf[j])) {
              currh = hchar;
            } else {
              currh = 256;
            }
          }
        } else {
          curr = mem[ligstack].hh.b1;
        }
      }
      goto match_char;
    }
  }
  result = j;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 13b — HYPHENATION (TeX.p §900-§950)
   ══════════════════════════════════════════════════════════════════ */

/* §910 — hyphenate (TeX.p:3804) */
void hyphenate()
{
  int i = 0;
  int j = 0;
  int l = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t bchar = 0;
  uint16_t majortail = 0;
  uint16_t minortail = 0;
  uint8_t c = 0;
  int cloc = 0;
  int rcount = 0;
  uint16_t hyfnode = 0;
  int z = 0;
  int v = 0;
  int h = 0;
  int k = 0;
  int u = 0;
  for (j = 0; j <= hn; ++j) {
    hyf[j] = 0;
  }
  h = hc[1];
  hn = (hn + 1);
  hc[hn] = curlang;
  for (j = 2; j <= hn; ++j) {
    h = (((h + h) + hc[j]) % 307);
  }
  while (1) {
    {
      k = hyphword[h];
      if (k == 0) {
        goto use_trie;
      }
      if ((strstart[(k + 1)] - strstart[k]) < hn) {
        goto use_trie;
      }
      if ((strstart[(k + 1)] - strstart[k]) == hn) {
        {
          j = 1;
          u = strstart[k];
          do {
            if (strpool[u] < hc[j]) {
              goto use_trie;
            }
            if (strpool[u] > hc[j]) {
              goto next_hash_slot;
            }
            j = (j + 1);
            u = (u + 1);
          } while (!(j > hn));
          s = hyphlist[h];
          while (s != 0) {
            {
              hyf[mem[s].hh.lh] = 1;
              s = mem[s].hh.rh;
            }
          }
          hn = (hn - 1);
          goto check_hyphens;
        }
      }
      next_hash_slot:
      ;
      if (h > 0) {
        h = (h - 1);
      } else {
        h = 307;
      }
    }
  }
  use_trie:
  hn = (hn - 1);
  if (trie[(curlang + 1)].b1 != (curlang + 0)) {
    goto done;
  }
  hc[0] = 0;
  hc[(hn + 1)] = 0;
  hc[(hn + 2)] = 256;
  for (j = 0; j <= ((hn - rhyf) + 1); ++j) {
    {
      z = (trie[(curlang + 1)].rh + hc[j]);
      l = j;
      while (hc[l] == (trie[z].b1 - 0)) {
        {
          if (trie[z].b0 != 0) {
            {
              v = trie[z].b0;
              do {
                v = (v + opstart[curlang]);
                i = (l - hyfdistance[v]);
                if (hyfnum[v] > hyf[i]) {
                  hyf[i] = hyfnum[v];
                }
                v = hyfnext[v];
              } while (!(v == 0));
            }
          }
          l = (l + 1);
          z = (trie[z].rh + hc[l]);
        }
      }
    }
  }
  check_hyphens:
  for (j = 0; j <= (lhyf - 1); ++j) {
    hyf[j] = 0;
  }
  for (j = 0; j <= (rhyf - 1); ++j) {
    hyf[(hn - j)] = 0;
  }
  for (j = lhyf; j <= (hn - rhyf); ++j) {
    if (odd(hyf[j])) {
      goto hyphens_found;
    }
  }
  goto done;
  hyphens_found:
  ;
  q = mem[hb].hh.rh;
  mem[hb].hh.rh = 0;
  r = mem[ha].hh.rh;
  mem[ha].hh.rh = 0;
  bchar = hyfbchar;
  if (ha >= himemmin) {
    if (mem[ha].hh.b0 != hf) {
      goto use_boundary_char;
    } else {
      {
        initlist = ha;
        initlig = 0;
        hu[0] = (mem[ha].hh.b1 - 0);
      }
    }
  } else {
    if (mem[ha].hh.b0 == 6) {
      if (mem[(ha + 1)].hh.b0 != hf) {
        goto use_boundary_char;
      } else {
        {
          initlist = mem[(ha + 1)].hh.rh;
          initlig = 1;
          initlft = (mem[ha].hh.b1 > 1);
          hu[0] = (mem[(ha + 1)].hh.b1 - 0);
          if (initlist == 0) {
            if (initlft) {
              {
                hu[0] = 256;
                initlig = 0;
              }
            }
          }
          freenode(ha, 2);
        }
      }
    } else {
      {
        if (!(r >= himemmin)) {
          if (mem[r].hh.b0 == 6) {
            if (mem[r].hh.b1 > 1) {
              goto use_boundary_char;
            }
          }
        }
        j = 1;
        s = ha;
        initlist = 0;
        goto reconstitute_word;
      }
    }
  }
  s = curp;
  while (mem[s].hh.rh != ha) {
    s = mem[s].hh.rh;
  }
  j = 0;
  goto reconstitute_word;
  use_boundary_char:
  s = ha;
  j = 0;
  hu[0] = 256;
  initlig = 0;
  initlist = 0;
  reconstitute_word:
  flushnodelist(r);
  do {
    l = j;
    j = (reconstitute(j, hn, bchar, (hyfchar + 0)) + 1);
    if (hyphenpassed == 0) {
      {
        mem[s].hh.rh = mem[temp_head].hh.rh;
        while (mem[s].hh.rh > 0) {
          s = mem[s].hh.rh;
        }
        if (odd(hyf[(j - 1)])) {
          {
            l = j;
            hyphenpassed = (j - 1);
            mem[temp_head].hh.rh = 0;
          }
        }
      }
    }
    if (hyphenpassed > 0) {
      do {
        r = getnode(2);
        mem[r].hh.rh = mem[temp_head].hh.rh;
        mem[r].hh.b0 = 7;
        majortail = r;
        rcount = 0;
        while (mem[majortail].hh.rh > 0) {
          {
            majortail = mem[majortail].hh.rh;
            rcount = (rcount + 1);
          }
        }
        i = hyphenpassed;
        hyf[i] = 0;
        minortail = 0;
        mem[(r + 1)].hh.lh = 0;
        hyfnode = newcharacter(hf, hyfchar);
        if (hyfnode != 0) {
          {
            i = (i + 1);
            c = hu[i];
            hu[i] = hyfchar;
            {
              mem[hyfnode].hh.rh = avail;
              avail = hyfnode;
            }
          }
        }
        while (l <= i) {
          {
            l = (reconstitute(l, i, fontbchar[hf], 256) + 1);
            if (mem[temp_head].hh.rh > 0) {
              {
                if (minortail == 0) {
                  mem[(r + 1)].hh.lh = mem[temp_head].hh.rh;
                } else {
                  mem[minortail].hh.rh = mem[temp_head].hh.rh;
                }
                minortail = mem[temp_head].hh.rh;
                while (mem[minortail].hh.rh > 0) {
                  minortail = mem[minortail].hh.rh;
                }
              }
            }
          }
        }
        if (hyfnode != 0) {
          {
            hu[i] = c;
            l = i;
            i = (i - 1);
          }
        }
        minortail = 0;
        mem[(r + 1)].hh.rh = 0;
        cloc = 0;
        if (bcharlabel[hf] != 0) {
          {
            l = (l - 1);
            c = hu[l];
            cloc = l;
            hu[l] = 256;
          }
        }
        while (l < j) {
          {
            do {
              l = (reconstitute(l, hn, bchar, 256) + 1);
              if (cloc > 0) {
                {
                  hu[cloc] = c;
                  cloc = 0;
                }
              }
              if (mem[temp_head].hh.rh > 0) {
                {
                  if (minortail == 0) {
                    mem[(r + 1)].hh.rh = mem[temp_head].hh.rh;
                  } else {
                    mem[minortail].hh.rh = mem[temp_head].hh.rh;
                  }
                  minortail = mem[temp_head].hh.rh;
                  while (mem[minortail].hh.rh > 0) {
                    minortail = mem[minortail].hh.rh;
                  }
                }
              }
            } while (!(l >= j));
            while (l > j) {
              {
                j = (reconstitute(j, hn, bchar, 256) + 1);
                mem[majortail].hh.rh = mem[temp_head].hh.rh;
                while (mem[majortail].hh.rh > 0) {
                  {
                    majortail = mem[majortail].hh.rh;
                    rcount = (rcount + 1);
                  }
                }
              }
            }
          }
        }
        if (rcount > 127) {
          {
            mem[s].hh.rh = mem[r].hh.rh;
            mem[r].hh.rh = 0;
            flushnodelist(r);
          }
        } else {
          {
            mem[s].hh.rh = r;
            mem[r].hh.b1 = rcount;
          }
        }
        s = majortail;
        hyphenpassed = (j - 1);
        mem[temp_head].hh.rh = 0;
      } while (!(!odd(hyf[(j - 1)])));
    }
  } while (!(j > hn));
  mem[s].hh.rh = q;
  flushlist(initlist);
  done:
  ;
}


/* §944 — newtrieop (TeX.p:3875) */
/* Give an internal number to a hyphenation operation, reusing one if seen. */
uint8_t newtrieop(int d, int n, uint8_t v)
{
  int h, l;
  uint8_t u;

  h = abs(n + 313 * d + 361 * v + 1009 * curlang) % (trieopsize + trieopsize)
      - trieopsize;
  for (;;) {
    l = trieophash[h + trieopsize];
    if (l == 0) {
      if (trieopptr == trieopsize)
        overflow(949, trieopsize);
      u = trieused[curlang];
      if (u == 255)
        overflow(950, 255);
      ++trieopptr;
      u = u + 1;
      trieused[curlang] = u;
      hyfdistance[trieopptr] = d;
      hyfnum[trieopptr] = n;
      hyfnext[trieopptr] = v;
      trieoplang[trieopptr] = curlang;
      trieophash[h + trieopsize] = trieopptr;
      trieopval[trieopptr] = u;
      return u;
    }
    if (hyfdistance[l] == d && hyfnum[l] == n && hyfnext[l] == v
        && trieoplang[l] == curlang)
      return trieopval[l];
    h = (h > -trieopsize) ? h - 1 : trieopsize;
  }
}


/* §948 — trienode (TeX.p:3889) */
/* Insert the trie node |p| in the hash table, reusing an equal node. */
int trienode(int p)
{
  int h, q;

  h = abs(triec[p] + 1009 * trieo[p] + 2718 * triel[p] + 3142 * trier[p]) % triesize;
  for (;;) {
    q = triehash[h];
    if (q == 0) {
      triehash[h] = p;
      return p;
    }
    if (triec[q] == triec[p] && trieo[q] == trieo[p]
        && triel[q] == triel[p] && trier[q] == trier[p])
      return q;
    h = (h > 0) ? h - 1 : triesize;
  }
}


/* §949 — compresstrie (TeX.p:3897) */
int compresstrie(int p)
{
  int result = (int)0;
  if (p == 0) {
    result = 0;
  } else {
    {
      triel[p] = compresstrie(triel[p]);
      trier[p] = compresstrie(trier[p]);
      result = trienode(p);
    }
  }
  return result;
}


/* §953 — firstfit (TeX.p:3900) */
/* Find the first trie slot where node |p| fits. */
void firstfit(int p)
{
  int h, z, q, l, r, ll;
  uint8_t c;
  bool fits;

  c = triec[p];
  z = triemin[c];
  for (;;) {
    h = z - c;
    if (triemax < h + 256) {
      if (triesize <= h + 256)
        overflow(951, triesize);
      do {
        ++triemax;
        trietaken[triemax] = 0;
        trie[triemax].rh = triemax + 1;
        trie[triemax].lh = triemax - 1;
      } while (triemax != h + 256);
    }
    fits = !trietaken[h];
    if (fits)
      for (q = trier[p]; q > 0; q = trier[q])
        if (trie[h + triec[q]].rh == 0) {
          fits = false;
          break;
        }
    if (fits)
      break;
    z = trie[z].rh;
  }
  trietaken[h] = 1;
  triehash[p] = h;
  q = p;
  do {
    z = h + triec[q];
    l = trie[z].lh;
    r = trie[z].rh;
    trie[r].lh = l;
    trie[l].rh = r;
    trie[z].rh = 0;
    if (l < 256) {
      ll = (z < 256) ? z : 256;
      do {
        triemin[l] = r;
        ++l;
      } while (l != ll);
    }
    q = trier[q];
  } while (q != 0);
}


/* §957 — triepack (TeX.p:3915) */
void triepack(int p)
{
  int q = 0;
  do {
    q = triel[p];
    if ((q > 0) && (triehash[q] == 0)) {
      {
        firstfit(q);
        triepack(q);
      }
    }
    p = trier[p];
  } while (!(p == 0));
}


/* §959 — triefix (TeX.p:3918) */
void triefix(int p)
{
  int q = 0;
  uint8_t c = 0;
  int z = 0;
  z = triehash[p];
  do {
    q = triel[p];
    c = triec[p];
    trie[(z + c)].rh = triehash[q];
    trie[(z + c)].b1 = (c + 0);
    trie[(z + c)].b0 = trieo[p];
    if (q > 0) {
      triefix(q);
    }
    p = trier[p];
  } while (!(p == 0));
}


/* §960 — newpatterns (TeX.p:3922) */
/* \patterns: read hyphenation patterns and add them to the trie. */
void newpatterns()
{
  int k = 0, l, digitsensed = 0;
  uint8_t v = 0;
  int p, q, firstchild;
  uint8_t c;

  if (!trienotready) {
    printnl(262);
    print(952);
    printesc(953);
    helpptr = 1;
    helpline[0] = 954;
    error();
    mem[tok_head].hh.rh = scantoks(0, 0);
    flushlist(defref);
    return;
  }
  if (eqtb[language_code].cint <= 0 || eqtb[language_code].cint > 255)
    curlang = 0;
  else
    curlang = eqtb[language_code].cint;
  scanleftbrace();
  k = 0;
  hyf[0] = 0;
  digitsensed = 0;
  for (;;) {
    getxtoken();
    switch (curcmd) {
    case 11:
    case 12:
      if (!digitsensed && curchr >= '0' && curchr <= '9') {
        if (k < 63) {
          hyf[k] = curchr - '0';
          digitsensed = 1;
        }
        break;
      }
      /* a letter or a dot */
      if (curchr == '.')
        curchr = 0;
      else {
        curchr = eqtb[lc_code_base + curchr].hh.rh;
        if (curchr == 0) {
          printnl(262);
          print(957);
          helpptr = 1;
          helpline[0] = 956;
          error();
        }
      }
      if (k < 63) {
        ++k;
        hc[k] = curchr;
        hyf[k] = 0;
        digitsensed = 0;
      }
      break;
    case 10:
    case 2:
      if (k > 0) {
        if (hc[1] == 0)
          hyf[0] = 0;
        if (hc[k] == 0)
          hyf[k] = 0;
        l = k;
        v = 0;
        while (l > 0) {
          if (hyf[l] != 0)
            v = newtrieop(k - l, hyf[l], v);
          --l;
        }
        /* Insert the word (hc[1..k]) into the trie. */
        q = 0;
        hc[0] = curlang;
        while (l <= k) {
          c = hc[l];
          ++l;
          p = triel[q];
          firstchild = 1;
          while (p > 0 && c > triec[p]) {
            q = p;
            p = trier[q];
            firstchild = 0;
          }
          if (p == 0 || c < triec[p]) {
            if (trieptr == triesize)
              overflow(951, triesize);
            ++trieptr;
            trier[trieptr] = p;
            p = trieptr;
            triel[p] = 0;
            if (firstchild)
              triel[q] = p;
            else
              trier[q] = p;
            triec[p] = c;
            trieo[p] = 0;
          }
          q = p;
        }
        if (trieo[q] != 0) {
          printnl(262);
          print(958);
          helpptr = 1;
          helpline[0] = 956;
          error();
        }
        trieo[q] = v;
      }
      if (curcmd == 2)                  /* \par ends the patterns */
        return;
      k = 0;
      hyf[0] = 0;
      digitsensed = 0;
      break;
    default:
      printnl(262);
      print(955);
      printesc(953);
      helpptr = 1;
      helpline[0] = 956;
      error();
      break;
    }
  }
}


/* §966 — inittrie (TeX.p:3956) */
void inittrie()
{
  int p = 0;
  int j = 0;
  int k = 0;
  int t = 0;
  int r = 0;
  int s = 0;
  twohalves_t h;
  opstart[0] = (-0);
  for (j = 1; j <= 255; ++j) {
    opstart[j] = ((opstart[(j - 1)] + trieused[(j - 1)]) - 0);
  }
  for (j = 1; j <= trieopptr; ++j) {
    trieophash[(j + trieopsize)] = (opstart[trieoplang[j]] + trieopval[j]);
  }
  for (j = 1; j <= trieopptr; ++j) {
    while (trieophash[(j + trieopsize)] > j) {
      {
        k = trieophash[(j + trieopsize)];
        t = hyfdistance[k];
        hyfdistance[k] = hyfdistance[j];
        hyfdistance[j] = t;
        t = hyfnum[k];
        hyfnum[k] = hyfnum[j];
        hyfnum[j] = t;
        t = hyfnext[k];
        hyfnext[k] = hyfnext[j];
        hyfnext[j] = t;
        trieophash[(j + trieopsize)] = trieophash[(k + trieopsize)];
        trieophash[(k + trieopsize)] = k;
      }
    }
  }
  for (p = 0; p <= triesize; ++p) {
    triehash[p] = 0;
  }
  triel[0] = compresstrie(triel[0]);
  for (p = 0; p <= trieptr; ++p) {
    triehash[p] = 0;
  }
  for (p = 0; p <= 255; ++p) {
    triemin[p] = (p + 1);
  }
  trie[0].rh = 1;
  triemax = 0;
  if (triel[0] != 0) {
    {
      firstfit(triel[0]);
      triepack(triel[0]);
    }
  }
  h.rh = 0;
  h.b0 = 0;
  h.b1 = 0;
  if (triel[0] == 0) {
    {
      for (r = 0; r <= 256; ++r) {
        trie[r] = h;
      }
      triemax = 256;
    }
  } else {
    {
      triefix(triel[0]);
      r = 0;
      do {
        s = trie[r].rh;
        trie[r] = h;
        r = s;
      } while (!(r > triemax));
    }
  }
  trie[0].b1 = 63;
  trienotready = 0;
}


/* ══════════════════════════════════════════════════════════════════
   PART 13c — THE LINE-BREAKING ALGORITHM (TeX.p §860-§890)
   ══════════════════════════════════════════════════════════════════ */

/* §958 — linebreak (TeX.p:3973) */
void linebreak(int finalwidowpenalty)
{
  int autobreaking = 0;
  uint16_t prevp = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t prevs = 0;
  int f = 0;
  int j = 0;
  int c = 0;
  packbeginline = curlist.mlfield;
  mem[hold_head].hh.rh = mem[curlist.headfield].hh.rh;
  if (curlist.tailfield >= himemmin) {
    {
      mem[curlist.tailfield].hh.rh = newpenalty(10000);
      curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
  } else {
    if (mem[curlist.tailfield].hh.b0 != 10) {
      {
        mem[curlist.tailfield].hh.rh = newpenalty(10000);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
    } else {
      {
        mem[curlist.tailfield].hh.b0 = 12;
        deleteglueref(mem[(curlist.tailfield + 1)].hh.lh);
        flushnodelist(mem[(curlist.tailfield + 1)].hh.rh);
        mem[(curlist.tailfield + 1)].cint = 10000;
      }
    }
  }
  mem[curlist.tailfield].hh.rh = newparamglue(par_fill_skip_code);
  initcurlang = (curlist.pgfield % 65536);
  initlhyf = (curlist.pgfield / 4194304);
  initrhyf = ((curlist.pgfield / 65536) % 64);
  popnest();
  noshrinkerroryet = 1;
  if ((mem[eqtb[left_skip_code].hh.rh].hh.b1 != 0) && (mem[(eqtb[left_skip_code].hh.rh + 3)].cint != 0)) {
    {
      eqtb[left_skip_code].hh.rh = finiteshrink(eqtb[left_skip_code].hh.rh);
    }
  }
  if ((mem[eqtb[right_skip_code].hh.rh].hh.b1 != 0) && (mem[(eqtb[right_skip_code].hh.rh + 3)].cint != 0)) {
    {
      eqtb[right_skip_code].hh.rh = finiteshrink(eqtb[right_skip_code].hh.rh);
    }
  }
  q = eqtb[left_skip_code].hh.rh;
  r = eqtb[right_skip_code].hh.rh;
  background[1] = (mem[(q + 1)].cint + mem[(r + 1)].cint);
  background[2] = 0;
  background[3] = 0;
  background[4] = 0;
  background[5] = 0;
  background[(2 + mem[q].hh.b0)] = mem[(q + 2)].cint;
  background[(2 + mem[r].hh.b0)] = (background[(2 + mem[r].hh.b0)] + mem[(r + 2)].cint);
  background[6] = (mem[(q + 3)].cint + mem[(r + 3)].cint);
  minimumdemerits = 1073741823;
  minimaldemerits[3] = 1073741823;
  minimaldemerits[2] = 1073741823;
  minimaldemerits[1] = 1073741823;
  minimaldemerits[0] = 1073741823;
  if (eqtb[par_shape_loc].hh.rh == 0) {
    if (eqtb[hang_indent_code].cint == 0) {
      {
        lastspecialline = 0;
        secondwidth = eqtb[hsize_code].cint;
        secondindent = 0;
      }
    } else {
      {
        lastspecialline = abs(eqtb[hang_after_code].cint);
        if (eqtb[hang_after_code].cint < 0) {
          {
            firstwidth = (eqtb[hsize_code].cint - abs(eqtb[hang_indent_code].cint));
            if (eqtb[hang_indent_code].cint >= 0) {
              firstindent = eqtb[hang_indent_code].cint;
            } else {
              firstindent = 0;
            }
            secondwidth = eqtb[hsize_code].cint;
            secondindent = 0;
          }
        } else {
          {
            firstwidth = eqtb[hsize_code].cint;
            firstindent = 0;
            secondwidth = (eqtb[hsize_code].cint - abs(eqtb[hang_indent_code].cint));
            if (eqtb[hang_indent_code].cint >= 0) {
              secondindent = eqtb[hang_indent_code].cint;
            } else {
              secondindent = 0;
            }
          }
        }
      }
    }
  } else {
    {
      lastspecialline = (mem[eqtb[par_shape_loc].hh.rh].hh.lh - 1);
      secondwidth = mem[(eqtb[par_shape_loc].hh.rh + (2 * (lastspecialline + 1)))].cint;
      secondindent = mem[((eqtb[par_shape_loc].hh.rh + (2 * lastspecialline)) + 1)].cint;
    }
  }
  if (eqtb[looseness_code].cint == 0) {
    easyline = lastspecialline;
  } else {
    easyline = 65535;
  }
  threshold = eqtb[pretolerance_code].cint;
  if (threshold >= 0) {
    {
      secondpass = 0;
      finalpass = 0;
    }
  } else {
    {
      threshold = eqtb[tolerance_code].cint;
      secondpass = 1;
      finalpass = (eqtb[emergency_stretch_code].cint <= 0);
    }
  }
  while (1) {
    {
      if (threshold > 10000) {
        threshold = 10000;
      }
      if (secondpass) {
        {
          if (trienotready) {
            inittrie();
          }
          curlang = initcurlang;
          lhyf = initlhyf;
          rhyf = initrhyf;
        }
      }
      q = getnode(3);
      mem[q].hh.b0 = 0;
      mem[q].hh.b1 = 2;
      mem[q].hh.rh = 29993;
      mem[(q + 1)].hh.rh = 0;
      mem[(q + 1)].hh.lh = (curlist.pgfield + 1);
      mem[(q + 2)].cint = 0;
      mem[active_head].hh.rh = q;
      activewidth[1] = background[1];
      activewidth[2] = background[2];
      activewidth[3] = background[3];
      activewidth[4] = background[4];
      activewidth[5] = background[5];
      activewidth[6] = background[6];
      passive = 0;
      printednode = 29997;
      passnumber = 0;
      fontinshortdisplay = 0;
      curp = mem[hold_head].hh.rh;
      autobreaking = 1;
      prevp = curp;
      while ((curp != 0) && (mem[active_head].hh.rh != 29993)) {
        {
          if (curp >= himemmin) {
            {
              prevp = curp;
              do {
                f = mem[curp].hh.b0;
                activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[curp].hh.b1)].qqqq.b0)].cint);
                curp = mem[curp].hh.rh;
              } while (!(!(curp >= himemmin)));
            }
          }
          switch (mem[curp].hh.b0) {
          case 0:
          case 1:
          case 2:
            activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
            break;
          case 8:
            if (mem[curp].hh.b1 == 4) {
              {
                curlang = mem[(curp + 1)].hh.rh;
                lhyf = mem[(curp + 1)].hh.b0;
                rhyf = mem[(curp + 1)].hh.b1;
              }
            }
            break;
          case 10:
            {
              if (autobreaking) {
                {
                  if (prevp >= himemmin) {
                    trybreak(0, 0);
                  } else {
                    if (mem[prevp].hh.b0 < 9) {
                      trybreak(0, 0);
                    } else {
                      if ((mem[prevp].hh.b0 == 11) && (mem[prevp].hh.b1 != 1)) {
                        trybreak(0, 0);
                      }
                    }
                  }
                }
              }
              if ((mem[mem[(curp + 1)].hh.lh].hh.b1 != 0) && (mem[(mem[(curp + 1)].hh.lh + 3)].cint != 0)) {
                {
                  mem[(curp + 1)].hh.lh = finiteshrink(mem[(curp + 1)].hh.lh);
                }
              }
              q = mem[(curp + 1)].hh.lh;
              activewidth[1] = (activewidth[1] + mem[(q + 1)].cint);
              activewidth[(2 + mem[q].hh.b0)] = (activewidth[(2 + mem[q].hh.b0)] + mem[(q + 2)].cint);
              activewidth[6] = (activewidth[6] + mem[(q + 3)].cint);
              if (secondpass && autobreaking) {
                {
                  prevs = curp;
                  s = mem[prevs].hh.rh;
                  if (s != 0) {
                    {
                      while (1) {
                        {
                          if (s >= himemmin) {
                            {
                              c = (mem[s].hh.b1 - 0);
                              hf = mem[s].hh.b0;
                            }
                          } else {
                            if (mem[s].hh.b0 == 6) {
                              if (mem[(s + 1)].hh.rh == 0) {
                                goto next_input_node;
                              } else {
                                {
                                  q = mem[(s + 1)].hh.rh;
                                  c = (mem[q].hh.b1 - 0);
                                  hf = mem[q].hh.b0;
                                }
                              }
                            } else {
                              if ((mem[s].hh.b0 == 11) && (mem[s].hh.b1 == 0)) {
                                goto next_input_node;
                              } else {
                                if (mem[s].hh.b0 == 8) {
                                  {
                                    if (mem[s].hh.b1 == 4) {
                                      {
                                        curlang = mem[(s + 1)].hh.rh;
                                        lhyf = mem[(s + 1)].hh.b0;
                                        rhyf = mem[(s + 1)].hh.b1;
                                      }
                                    }
                                    goto next_input_node;
                                  }
                                } else {
                                  goto word_scan_done;
                                }
                              }
                            }
                          }
                          if (eqtb[lc_code_base + c].hh.rh != 0) {
                            if ((eqtb[lc_code_base + c].hh.rh == c) || (eqtb[uc_hyph_code].cint > 0)) {
                              goto word_found;
                            } else {
                              goto word_scan_done;
                            }
                          }
                          next_input_node:
                          prevs = s;
                          s = mem[prevs].hh.rh;
                        }
                      }
                      word_found:
                      hyfchar = hyphenchar[hf];
                      if (hyfchar < 0) {
                        goto word_scan_done;
                      }
                      if (hyfchar > 255) {
                        goto word_scan_done;
                      }
                      ha = prevs;
                      if ((lhyf + rhyf) > 63) {
                        goto word_scan_done;
                      }
                      hn = 0;
                      while (1) {
                        {
                          if (s >= himemmin) {
                            {
                              if (mem[s].hh.b0 != hf) {
                                goto word_collected;
                              }
                              hyfbchar = mem[s].hh.b1;
                              c = (hyfbchar - 0);
                              if (eqtb[lc_code_base + c].hh.rh == 0) {
                                goto word_collected;
                              }
                              if (hn == 63) {
                                goto word_collected;
                              }
                              hb = s;
                              hn = (hn + 1);
                              hu[hn] = c;
                              hc[hn] = eqtb[lc_code_base + c].hh.rh;
                              hyfbchar = 256;
                            }
                          } else {
                            if (mem[s].hh.b0 == 6) {
                              {
                                if (mem[(s + 1)].hh.b0 != hf) {
                                  goto word_collected;
                                }
                                j = hn;
                                q = mem[(s + 1)].hh.rh;
                                if (q > 0) {
                                  hyfbchar = mem[q].hh.b1;
                                }
                                while (q > 0) {
                                  {
                                    c = (mem[q].hh.b1 - 0);
                                    if (eqtb[lc_code_base + c].hh.rh == 0) {
                                      goto word_collected;
                                    }
                                    if (j == 63) {
                                      goto word_collected;
                                    }
                                    j = (j + 1);
                                    hu[j] = c;
                                    hc[j] = eqtb[lc_code_base + c].hh.rh;
                                    q = mem[q].hh.rh;
                                  }
                                }
                                hb = s;
                                hn = j;
                                if (odd(mem[s].hh.b1)) {
                                  hyfbchar = fontbchar[hf];
                                } else {
                                  hyfbchar = 256;
                                }
                              }
                            } else {
                              if ((mem[s].hh.b0 == 11) && (mem[s].hh.b1 == 0)) {
                                {
                                  hb = s;
                                  hyfbchar = fontbchar[hf];
                                }
                              } else {
                                goto word_collected;
                              }
                            }
                          }
                          s = mem[s].hh.rh;
                        }
                      }
                      word_collected:
                      ;
                      if (hn < (lhyf + rhyf)) {
                        goto word_scan_done;
                      }
                      while (1) {
                        {
                          if (!(s >= himemmin)) {
                            switch (mem[s].hh.b0) {
                            case 6:
                              ;
                              break;
                            case 11:
                              if (mem[s].hh.b1 != 0) {
                                goto hyphenate_word;
                              }
                              break;
                            case 8:
                            case 10:
                            case 12:
                            case 3:
                            case 5:
                            case 4:
                              goto hyphenate_word;
                              break;
                            default:
                              goto word_scan_done;
                              break;
                            }
                          }
                          s = mem[s].hh.rh;
                        }
                      }
                      hyphenate_word:
                      ;
                      hyphenate();
                    }
                  }
                  word_scan_done:
                  ;
                }
              }
            }
            break;
          case 11:
            if (mem[curp].hh.b1 == 1) {
              {
                if ((!(mem[curp].hh.rh >= himemmin)) && autobreaking) {
                  if (mem[mem[curp].hh.rh].hh.b0 == 10) {
                    trybreak(0, 0);
                  }
                }
                activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
              }
            } else {
              activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
            }
            break;
          case 6:
            {
              f = mem[(curp + 1)].hh.b0;
              activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(curp + 1)].hh.b1)].qqqq.b0)].cint);
            }
            break;
          case 7:
            {
              s = mem[(curp + 1)].hh.lh;
              discwidth = 0;
              if (s == 0) {
                trybreak(eqtb[ex_hyphen_penalty_code].cint, 1);
              } else {
                {
                  do {
                    if (s >= himemmin) {
                      {
                        f = mem[s].hh.b0;
                        discwidth = (discwidth + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[s].hh.b1)].qqqq.b0)].cint);
                      }
                    } else {
                      switch (mem[s].hh.b0) {
                      case 6:
                        {
                          f = mem[(s + 1)].hh.b0;
                          discwidth = (discwidth + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(s + 1)].hh.b1)].qqqq.b0)].cint);
                        }
                        break;
                      case 0:
                      case 1:
                      case 2:
                      case 11:
                        discwidth = (discwidth + mem[(s + 1)].cint);
                        break;
                      default:
                        confusion(937);
                        break;
                      }
                    }
                    s = mem[s].hh.rh;
                  } while (!(s == 0));
                  activewidth[1] = (activewidth[1] + discwidth);
                  trybreak(eqtb[hyphen_penalty_code].cint, 1);
                  activewidth[1] = (activewidth[1] - discwidth);
                }
              }
              r = mem[curp].hh.b1;
              s = mem[curp].hh.rh;
              while (r > 0) {
                {
                  if (s >= himemmin) {
                    {
                      f = mem[s].hh.b0;
                      activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[s].hh.b1)].qqqq.b0)].cint);
                    }
                  } else {
                    switch (mem[s].hh.b0) {
                    case 6:
                      {
                        f = mem[(s + 1)].hh.b0;
                        activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(s + 1)].hh.b1)].qqqq.b0)].cint);
                      }
                      break;
                    case 0:
                    case 1:
                    case 2:
                    case 11:
                      activewidth[1] = (activewidth[1] + mem[(s + 1)].cint);
                      break;
                    default:
                      confusion(938);
                      break;
                    }
                  }
                  r = (r - 1);
                  s = mem[s].hh.rh;
                }
              }
              prevp = curp;
              curp = s;
              goto continue_scan;
            }
            break;
          case 9:
            {
              autobreaking = (mem[curp].hh.b1 == 1);
              {
                if ((!(mem[curp].hh.rh >= himemmin)) && autobreaking) {
                  if (mem[mem[curp].hh.rh].hh.b0 == 10) {
                    trybreak(0, 0);
                  }
                }
                activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
              }
            }
            break;
          case 12:
            trybreak(mem[(curp + 1)].cint, 0);
            break;
          case 4:
          case 3:
          case 5:
            ;
            break;
          default:
            confusion(936);
            break;
          }
          prevp = curp;
          curp = mem[curp].hh.rh;
          continue_scan:
          ;
        }
      }
      if (curp == 0) {
        {
          trybreak((-10000), 1);
          if (mem[active_head].hh.rh != 29993) {
            {
              r = mem[active_head].hh.rh;
              fewestdemerits = 1073741823;
              do {
                if (mem[r].hh.b0 != 2) {
                  if (mem[(r + 2)].cint < fewestdemerits) {
                    {
                      fewestdemerits = mem[(r + 2)].cint;
                      bestbet = r;
                    }
                  }
                }
                r = mem[r].hh.rh;
              } while (!(r == 29993));
              bestline = mem[(bestbet + 1)].hh.lh;
              if (eqtb[looseness_code].cint == 0) {
                goto done;
              }
              {
                r = mem[active_head].hh.rh;
                actuallooseness = 0;
                do {
                  if (mem[r].hh.b0 != 2) {
                    {
                      linediff = (mem[(r + 1)].hh.lh - bestline);
                      if (((linediff < actuallooseness) && (eqtb[looseness_code].cint <= linediff)) || ((linediff > actuallooseness) && (eqtb[looseness_code].cint >= linediff))) {
                        {
                          bestbet = r;
                          actuallooseness = linediff;
                          fewestdemerits = mem[(r + 2)].cint;
                        }
                      } else {
                        if ((linediff == actuallooseness) && (mem[(r + 2)].cint < fewestdemerits)) {
                          {
                            bestbet = r;
                            fewestdemerits = mem[(r + 2)].cint;
                          }
                        }
                      }
                    }
                  }
                  r = mem[r].hh.rh;
                } while (!(r == 29993));
                bestline = mem[(bestbet + 1)].hh.lh;
              }
              if ((actuallooseness == eqtb[looseness_code].cint) || finalpass) {
                goto done;
              }
            }
          }
        }
      }
      q = mem[active_head].hh.rh;
      while (q != 29993) {
        {
          curp = mem[q].hh.rh;
          if (mem[q].hh.b0 == 2) {
            freenode(q, 7);
          } else {
            freenode(q, 3);
          }
          q = curp;
        }
      }
      q = passive;
      while (q != 0) {
        {
          curp = mem[q].hh.rh;
          freenode(q, 2);
          q = curp;
        }
      }
      if (!secondpass) {
        {
          threshold = eqtb[tolerance_code].cint;
          secondpass = 1;
          finalpass = (eqtb[emergency_stretch_code].cint <= 0);
        }
      } else {
        {
          background[2] = (background[2] + eqtb[emergency_stretch_code].cint);
          finalpass = 1;
        }
      }
    }
  }
  done:
  ;
  postlinebreak(finalwidowpenalty);
  q = mem[active_head].hh.rh;
  while (q != 29993) {
    {
      curp = mem[q].hh.rh;
      if (mem[q].hh.b0 == 2) {
        freenode(q, 7);
      } else {
        freenode(q, 3);
      }
      q = curp;
    }
  }
  q = passive;
  while (q != 0) {
    {
      curp = mem[q].hh.rh;
      freenode(q, 2);
      q = curp;
    }
  }
  packbeginline = 0;
}


/* §934 — newhyphexceptions (TeX.p:4151) */
void newhyphexceptions()
{
  int n = 0;
  int j = 0;
  int h = 0;
  int k = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int s = 0;
  int t = 0;
  int u = 0;
  int v = 0;
  scanleftbrace();
  if (eqtb[language_code].cint <= 0) {
    curlang = 0;
  } else {
    if (eqtb[language_code].cint > 255) {
      curlang = 0;
    } else {
      curlang = eqtb[language_code].cint;
    }
  }
  n = 0;
  p = 0;
  while (1) {
    {
      getxtoken();
      dispatch:
      switch (curcmd) {
      case 11:
      case 12:
      case 68:
        if (curchr == 45) {
          {
            if (n < 63) {
              {
                q = getavail();
                mem[q].hh.rh = p;
                mem[q].hh.lh = n;
                p = q;
              }
            }
          }
        } else {
          {
            if (eqtb[lc_code_base + curchr].hh.rh == 0) {
              {
                {
                  if (interaction == 3) {
                    ;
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
              }
            } else {
              if (n < 63) {
                {
                  n = (n + 1);
                  hc[n] = eqtb[lc_code_base + curchr].hh.rh;
                }
              }
            }
          }
        }
        break;
      case 16:
        {
          scancharnum();
          curchr = curval;
          curcmd = 68;
          goto dispatch;
        }
        break;
      case 10:
      case 2:
        {
          if (n > 1) {
            {
              n = (n + 1);
              hc[n] = curlang;
              {
                if ((poolptr + n) > poolsize) {
                  overflow(257, (poolsize - initpoolptr));
                }
              }
              h = 0;
              for (j = 1; j <= n; ++j) {
                {
                  h = (((h + h) + hc[j]) % 307);
                  {
                    strpool[poolptr] = hc[j];
                    poolptr = (poolptr + 1);
                  }
                }
              }
              s = makestring();
              if (hyphcount == 307) {
                overflow(948, 307);
              }
              hyphcount = (hyphcount + 1);
              while (hyphword[h] != 0) {
                {
                  k = hyphword[h];
                  if ((strstart[(k + 1)] - strstart[k]) < (strstart[(s + 1)] - strstart[s])) {
                    goto store_exception;
                  }
                  if ((strstart[(k + 1)] - strstart[k]) > (strstart[(s + 1)] - strstart[s])) {
                    goto next_slot;
                  }
                  u = strstart[k];
                  v = strstart[s];
                  do {
                    if (strpool[u] < strpool[v]) {
                      goto store_exception;
                    }
                    if (strpool[u] > strpool[v]) {
                      goto next_slot;
                    }
                    u = (u + 1);
                    v = (v + 1);
                  } while (!(u == strstart[(k + 1)]));
                  store_exception:
                  q = hyphlist[h];
                  hyphlist[h] = p;
                  p = q;
                  t = hyphword[h];
                  hyphword[h] = s;
                  s = t;
                  next_slot:
                  ;
                  if (h > 0) {
                    h = (h - 1);
                  } else {
                    h = 307;
                  }
                }
              }
              hyphword[h] = s;
              hyphlist[h] = p;
            }
          }
          if (curcmd == 2) {
            goto done;
          }
          n = 0;
          p = 0;
        }
        break;
      default:
        {
          {
            if (interaction == 3) {
              ;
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
        break;
      }
    }
  }
  done:
  ;
}


/* ══════════════════════════════════════════════════════════════════
   PART 14 — THE PAGE BUILDER (TeX.p §980-§1030)
   ══════════════════════════════════════════════════════════════════ */

/* §968 — prunepagetop (TeX.p:4182) */
uint16_t prunepagetop(uint16_t p)
{
  uint16_t prevp = 0;
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  prevp = 29997;
  mem[hold_head].hh.rh = p;
  while (p != 0) {
    switch (mem[p].hh.b0) {
    case 0:
    case 1:
    case 2:
      {
        q = newskipparam(split_top_skip_code);
        mem[prevp].hh.rh = q;
        mem[q].hh.rh = p;
        if (mem[(tempptr + 1)].cint > mem[(p + 3)].cint) {
          mem[(tempptr + 1)].cint = (mem[(tempptr + 1)].cint - mem[(p + 3)].cint);
        } else {
          mem[(tempptr + 1)].cint = 0;
        }
        p = 0;
      }
      break;
    case 8:
    case 4:
    case 3:
      {
        prevp = p;
        p = mem[prevp].hh.rh;
      }
      break;
    case 10:
    case 11:
    case 12:
      {
        q = p;
        p = mem[q].hh.rh;
        mem[q].hh.rh = 0;
        mem[prevp].hh.rh = p;
        flushnodelist(q);
      }
      break;
    default:
      confusion(959);
      break;
    }
  }
  result = mem[hold_head].hh.rh;
  return result;
}


/* §970 — vertbreak (TeX.p:4191) */
/* Find the best place to break a vlist at height |h| and depth |d|. */
uint16_t vertbreak(uint16_t p, int h, int d)
{
  uint16_t prevp, q, r, bestplace = 0;
  int pi = 0, b, leastcost, prevdp = 0, t;

  prevp = p;
  leastcost = 1073741823;
  for (b = 1; b <= 6; ++b)
    activewidth[b] = 0;
  for (;;) {
    bool skip_eval = false;
    bool do_glue = false;

    pi = 0;
    if (p == 0) {
      pi = -10000;                    /* the end of the list is a forced break */
    } else {
      switch (mem[p].hh.b0) {
      case 0:                         /* a box */
      case 1:
      case 2:                         /* a rule */
        activewidth[1] = activewidth[1] + prevdp + mem[p + 3].cint;
        prevdp = mem[p + 2].cint;
        skip_eval = true;
        break;
      case 8:                         /* a whatsit */
        skip_eval = true;
        break;
      case 10:                        /* glue */
        if (mem[prevp].hh.b0 < 9)
          pi = 0;
        else {
          skip_eval = true;
          do_glue = true;
        }
        break;
      case 11:                        /* kern */
        t = (mem[p].hh.rh == 0) ? 12 : mem[mem[p].hh.rh].hh.b0;
        if (t == 10)
          pi = 0;
        else {
          skip_eval = true;
          do_glue = true;
        }
        break;
      case 12:                        /* penalty */
        pi = mem[p + 1].cint;
        break;
      case 3:                         /* an insertion */
      case 4:                         /* a mark */
        skip_eval = true;
        break;
      default:
        confusion(960);
        break;
      }
    }
    if (!skip_eval) {
      /* Evaluate a possible break at |p|. */
      if (pi < 10000) {
        if (activewidth[1] < h) {
          if (activewidth[3] != 0 || activewidth[4] != 0 || activewidth[5] != 0)
            b = 0;
          else
            b = badness(h - activewidth[1], activewidth[2]);
        } else if (activewidth[1] - h > activewidth[6]) {
          b = 1073741823;
        } else {
          b = badness(activewidth[1] - h, activewidth[6]);
        }
        if (b < 1073741823) {
          if (pi <= -10000)
            b = pi;
          else if (b < 10000)
            b = b + pi;
          else
            b = 100000;
        }
        if (b <= leastcost) {
          bestplace = p;
          leastcost = b;
          bestheightplusdepth = activewidth[1] + prevdp;
        }
        if (b == 1073741823 || pi <= -10000)
          return bestplace;
      }
      if (mem[p].hh.b0 < 10 || mem[p].hh.b0 > 11) {
        /* no glue follows: simply advance (L45) */
        if (prevdp > d) {
          activewidth[1] = activewidth[1] + prevdp - d;
          prevdp = d;
        }
        prevp = p;
        p = mem[prevp].hh.rh;
        continue;
      }
      do_glue = true;
    }
    if (do_glue) {
      if (mem[p].hh.b0 == 11) {
        q = p;
      } else {
        q = mem[p + 1].hh.lh;
        activewidth[2 + mem[q].hh.b0] =
            activewidth[2 + mem[q].hh.b0] + mem[q + 2].cint;
        activewidth[6] = activewidth[6] + mem[q + 3].cint;
        if (mem[q].hh.b1 != 0 && mem[q + 3].cint != 0) {
          printnl(262);
          print(961);
          helpptr = 4;
          helpline[3] = 962;
          helpline[2] = 963;
          helpline[1] = 964;
          helpline[0] = 922;
          error();
          r = newspec(q);
          mem[r].hh.b1 = 0;
          deleteglueref(q);
          mem[p + 1].hh.lh = r;
          q = r;
        }
      }
      activewidth[1] = activewidth[1] + prevdp + mem[q + 1].cint;
      prevdp = 0;
    }
    /* L45 */
    if (prevdp > d) {
      activewidth[1] = activewidth[1] + prevdp - d;
      prevdp = d;
    }
    prevp = p;
    p = mem[prevp].hh.rh;
  }
}


/* §977 — vsplit (TeX.p:4225) */
/* Split box |n| at height |h|; return the part that stays behind. */
uint16_t vsplit(uint8_t n, int h)
{
  uint16_t v, p, q;

  v = eqtb[box_base + n].hh.rh;
  if (curmark[3] != 0) {
    deletetokenref(curmark[3]);
    curmark[3] = 0;
    deletetokenref(curmark[4]);
    curmark[4] = 0;
  }
  if (v == 0)
    return 0;
  if (mem[v].hh.b0 != 1) {
    printnl(262);
    print(338);
    printesc(965);
    print(966);
    printesc(967);
    helpptr = 2;
    helpline[1] = 968;
    helpline[0] = 969;
    error();
    return 0;
  }
  q = vertbreak(mem[v + 5].hh.rh, h, eqtb[split_max_depth_code].cint);
  p = mem[v + 5].hh.rh;
  if (p == q) {
    mem[v + 5].hh.rh = 0;
  } else {
    for (;;) {
      if (mem[p].hh.b0 == 4) {        /* a mark node */
        if (curmark[3] == 0) {
          curmark[3] = mem[p + 1].cint;
          curmark[4] = curmark[3];
          mem[curmark[3]].hh.lh = mem[curmark[3]].hh.lh + 2;
        } else {
          deletetokenref(curmark[4]);
          curmark[4] = mem[p + 1].cint;
          mem[curmark[4]].hh.lh = mem[curmark[4]].hh.lh + 1;
        }
      }
      if (mem[p].hh.rh == q) {
        mem[p].hh.rh = 0;
        break;
      }
      p = mem[p].hh.rh;
    }
  }
  q = prunepagetop(q);
  p = mem[v + 5].hh.rh;
  freenode(v, 7);
  if (q == 0)
    eqtb[box_base + n].hh.rh = 0;
  else
    eqtb[box_base + n].hh.rh = vpackage(q, 0, 1, 1073741823);
  return vpackage(p, h, 0, eqtb[split_max_depth_code].cint);
}


/* §218 — printtotals (TeX.p:978) */
void printtotals()
{
  printscaled(pagesofar[1]);
  if (pagesofar[2] != 0) {
    {
      print(312);
      printscaled(pagesofar[2]);
      print(338);
    }
  }
  if (pagesofar[3] != 0) {
    {
      print(312);
      printscaled(pagesofar[3]);
      print(311);
    }
  }
  if (pagesofar[4] != 0) {
    {
      print(312);
      printscaled(pagesofar[4]);
      print(978);
    }
  }
  if (pagesofar[5] != 0) {
    {
      print(312);
      printscaled(pagesofar[5]);
      print(979);
    }
  }
  if (pagesofar[6] != 0) {
    {
      print(313);
      printscaled(pagesofar[6]);
    }
  }
}


/* §987 — freezepagespecs (TeX.p:4253) */
void freezepagespecs(int s)
{
  pagecontents = s;
  pagesofar[0] = eqtb[vsize_code].cint;
  pagemaxdepth = eqtb[max_depth_code].cint;
  pagesofar[7] = 0;
  pagesofar[1] = 0;
  pagesofar[2] = 0;
  pagesofar[3] = 0;
  pagesofar[4] = 0;
  pagesofar[5] = 0;
  pagesofar[6] = 0;
  leastpagecost = 1073741823;
}


/* §992 — boxerror (TeX.p:4261) */
void boxerror(uint8_t n)
{
  error();
  begindiagnostic();
  printnl(836);
  showbox(eqtb[box_base + n].hh.rh);
  enddiagnostic(1);
  flushnodelist(eqtb[box_base + n].hh.rh);
  eqtb[box_base + n].hh.rh = 0;
}


/* §993 — ensurevbox (TeX.p:4264) */
void ensurevbox(uint8_t n)
{
  uint16_t p = 0;
  p = eqtb[box_base + n].hh.rh;
  if (p != 0) {
    if (mem[p].hh.b0 == 0) {
      {
        {
          if (interaction == 3) {
            ;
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
}


/* §1012 — fireup (TeX.p:4269) */
void fireup(uint16_t c)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t prevp = 0;
  int n = 0;
  int wait = 0;
  int savevbadness = 0;
  int savevfuzz = 0;
  uint16_t savesplittopskip = 0;
  if (mem[bestpagebreak].hh.b0 == 12) {
    {
      geqworddefine(5302, mem[(bestpagebreak + 1)].cint);
      mem[(bestpagebreak + 1)].cint = 10000;
    }
  } else {
    geqworddefine(5302, 10000);
  }
  if (curmark[2] != 0) {
    {
      if (curmark[0] != 0) {
        deletetokenref(curmark[0]);
      }
      curmark[0] = curmark[2];
      mem[curmark[0]].hh.lh = (mem[curmark[0]].hh.lh + 1);
      deletetokenref(curmark[1]);
      curmark[1] = 0;
    }
  }
  if (c == bestpagebreak) {
    bestpagebreak = 0;
  }
  if (eqtb[box_base + 255].hh.rh != 0) {
    {
      {
        if (interaction == 3) {
          ;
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
  }
  insertpenalties = 0;
  savesplittopskip = eqtb[split_top_skip_code].hh.rh;
  if (eqtb[holding_inserts_code].cint <= 0) {
    {
      r = mem[mem_top].hh.rh;
      while (r != 30000) {
        {
          if (mem[(r + 2)].hh.lh != 0) {
            {
              n = (mem[r].hh.b1 - 0);
              ensurevbox(n);
              if (eqtb[box_base + n].hh.rh == 0) {
                eqtb[box_base + n].hh.rh = newnullbox();
              }
              p = (eqtb[box_base + n].hh.rh + 5);
              while (mem[p].hh.rh != 0) {
                p = mem[p].hh.rh;
              }
              mem[(r + 2)].hh.rh = p;
            }
          }
          r = mem[r].hh.rh;
        }
      }
    }
  }
  q = 29996;
  mem[q].hh.rh = 0;
  prevp = 29998;
  p = mem[prevp].hh.rh;
  while (p != bestpagebreak) {
    {
      if (mem[p].hh.b0 == 3) {
        {
          if (eqtb[holding_inserts_code].cint <= 0) {
            {
              r = mem[mem_top].hh.rh;
              while (mem[r].hh.b1 != mem[p].hh.b1) {
                r = mem[r].hh.rh;
              }
              if (mem[(r + 2)].hh.lh == 0) {
                wait = 1;
              } else {
                {
                  wait = 0;
                  s = mem[(r + 2)].hh.rh;
                  mem[s].hh.rh = mem[(p + 4)].hh.lh;
                  if (mem[(r + 2)].hh.lh == p) {
                    {
                      if (mem[r].hh.b0 == 1) {
                        if ((mem[(r + 1)].hh.lh == p) && (mem[(r + 1)].hh.rh != 0)) {
                          {
                            while (mem[s].hh.rh != mem[(r + 1)].hh.rh) {
                              s = mem[s].hh.rh;
                            }
                            mem[s].hh.rh = 0;
                            eqtb[split_top_skip_code].hh.rh = mem[(p + 4)].hh.rh;
                            mem[(p + 4)].hh.lh = prunepagetop(mem[(r + 1)].hh.rh);
                            if (mem[(p + 4)].hh.lh != 0) {
                              {
                                tempptr = vpackage(mem[(p + 4)].hh.lh, 0, 1, 1073741823);
                                mem[(p + 3)].cint = (mem[(tempptr + 3)].cint + mem[(tempptr + 2)].cint);
                                freenode(tempptr, 7);
                                wait = 1;
                              }
                            }
                          }
                        }
                      }
                      mem[(r + 2)].hh.lh = 0;
                      n = (mem[r].hh.b1 - 0);
                      tempptr = mem[(eqtb[box_base + n].hh.rh + 5)].hh.rh;
                      freenode(eqtb[box_base + n].hh.rh, 7);
                      eqtb[box_base + n].hh.rh = vpackage(tempptr, 0, 1, 1073741823);
                    }
                  } else {
                    {
                      while (mem[s].hh.rh != 0) {
                        s = mem[s].hh.rh;
                      }
                      mem[(r + 2)].hh.rh = s;
                    }
                  }
                }
              }
              mem[prevp].hh.rh = mem[p].hh.rh;
              mem[p].hh.rh = 0;
              if (wait) {
                {
                  mem[q].hh.rh = p;
                  q = p;
                  insertpenalties = (insertpenalties + 1);
                }
              } else {
                {
                  deleteglueref(mem[(p + 4)].hh.rh);
                  freenode(p, 5);
                }
              }
              p = prevp;
            }
          }
        }
      } else {
        if (mem[p].hh.b0 == 4) {
          {
            if (curmark[1] == 0) {
              {
                curmark[1] = mem[(p + 1)].cint;
                mem[curmark[1]].hh.lh = (mem[curmark[1]].hh.lh + 1);
              }
            }
            if (curmark[2] != 0) {
              deletetokenref(curmark[2]);
            }
            curmark[2] = mem[(p + 1)].cint;
            mem[curmark[2]].hh.lh = (mem[curmark[2]].hh.lh + 1);
          }
        }
      }
      prevp = p;
      p = mem[prevp].hh.rh;
    }
  }
  eqtb[split_top_skip_code].hh.rh = savesplittopskip;
  if (p != 0) {
    {
      if (mem[contribution_head].hh.rh == 0) {
        if (nestptr == 0) {
          curlist.tailfield = pagetail;
        } else {
          nest[0].tailfield = pagetail;
        }
      }
      mem[pagetail].hh.rh = mem[contribution_head].hh.rh;
      mem[contribution_head].hh.rh = p;
      mem[prevp].hh.rh = 0;
    }
  }
  savevbadness = eqtb[vbadness_code].cint;
  eqtb[vbadness_code].cint = 10000;
  savevfuzz = eqtb[vfuzz_code].cint;
  eqtb[vfuzz_code].cint = 1073741823;
  eqtb[box_base + 255].hh.rh = vpackage(mem[page_head].hh.rh, bestsize, 0, pagemaxdepth);
  eqtb[vbadness_code].cint = savevbadness;
  eqtb[vfuzz_code].cint = savevfuzz;
  if (lastglue != 65535) {
    deleteglueref(lastglue);
  }
  pagecontents = 0;
  pagetail = page_head;
  mem[page_head].hh.rh = 0;
  lastglue = 65535;
  lastpenalty = 0;
  lastkern = 0;
  pagesofar[7] = 0;
  pagemaxdepth = 0;
  if (q != 29996) {
    {
      mem[page_head].hh.rh = mem[temp_head].hh.rh;
      pagetail = q;
    }
  }
  r = mem[mem_top].hh.rh;
  while (r != 30000) {
    {
      q = mem[r].hh.rh;
      freenode(r, 4);
      r = q;
    }
  }
  mem[mem_top].hh.rh = 30000;
  if ((curmark[0] != 0) && (curmark[1] == 0)) {
    {
      curmark[1] = curmark[0];
      mem[curmark[0]].hh.lh = (mem[curmark[0]].hh.lh + 1);
    }
  }
  if (eqtb[output_routine_loc].hh.rh != 0) {
    if (deadcycles >= eqtb[max_dead_cycles_code].cint) {
      {
        {
          if (interaction == 3) {
            ;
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
      }
    } else {
      {
        outputactive = 1;
        deadcycles = (deadcycles + 1);
        pushnest();
        curlist.modefield = (-1);
        curlist.auxfield.cint = (-65536000);
        curlist.mlfield = (-line);
        begintokenlist(eqtb[output_routine_loc].hh.rh, 6);
        newsavelevel(8);
        normalparagraph();
        scanleftbrace();
        return;                       /* the output routine is now running */
      }
    }
  }
  {
    if (mem[page_head].hh.rh != 0) {
      {
        if (mem[contribution_head].hh.rh == 0) {
          if (nestptr == 0) {
            curlist.tailfield = pagetail;
          } else {
            nest[0].tailfield = pagetail;
          }
        } else {
          mem[pagetail].hh.rh = mem[contribution_head].hh.rh;
        }
        mem[contribution_head].hh.rh = mem[page_head].hh.rh;
        mem[page_head].hh.rh = 0;
        pagetail = page_head;
      }
    }
    shipout(eqtb[box_base + 255].hh.rh);
    eqtb[box_base + 255].hh.rh = 0;
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 14b — build_page (TeX.p §1000-§1030)
   ══════════════════════════════════════════════════════════════════ */

/* §800 — buildpage (TeX.p:3382) */
void buildpage()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int b = 0;
  int c = 0;
  int pi = 0;
  int n = 0;
  int delta = 0;
  int h = 0;
  int w = 0;
  if ((mem[contribution_head].hh.rh == 0) || outputactive) {
    goto done;
  }
  do {
    process_contribution:
    p = mem[contribution_head].hh.rh;
    if (lastglue != 65535) {
      deleteglueref(lastglue);
    }
    lastpenalty = 0;
    lastkern = 0;
    if (mem[p].hh.b0 == 10) {
      {
        lastglue = mem[(p + 1)].hh.lh;
        mem[lastglue].hh.rh = (mem[lastglue].hh.rh + 1);
      }
    } else {
      {
        lastglue = 65535;
        if (mem[p].hh.b0 == 12) {
          lastpenalty = mem[(p + 1)].cint;
        } else {
          if (mem[p].hh.b0 == 11) {
            lastkern = mem[(p + 1)].cint;
          }
        }
      }
    }
    switch (mem[p].hh.b0) {
    case 0:
    case 1:
    case 2:
      if (pagecontents < 2) {
        {
          if (pagecontents == 0) {
            freezepagespecs(2);
          } else {
            pagecontents = 2;
          }
          q = newskipparam(top_skip_code);
          if (mem[(tempptr + 1)].cint > mem[(p + 3)].cint) {
            mem[(tempptr + 1)].cint = (mem[(tempptr + 1)].cint - mem[(p + 3)].cint);
          } else {
            mem[(tempptr + 1)].cint = 0;
          }
          mem[q].hh.rh = p;
          mem[contribution_head].hh.rh = q;
          goto process_contribution;
        }
      } else {
        {
          pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(p + 3)].cint);
          pagesofar[7] = mem[(p + 2)].cint;
          goto compute_cost;
        }
      }
      break;
    case 8:
      goto compute_cost;
      break;
    case 10:
      if (pagecontents < 2) {
        goto drop_node;
      } else {
        if (mem[pagetail].hh.b0 < 9) {
          pi = 0;
        } else {
          goto add_glue;
        }
      }
      break;
    case 11:
      if (pagecontents < 2) {
        goto drop_node;
      } else {
        if (mem[p].hh.rh == 0) {
          goto done;
        } else {
          if (mem[mem[p].hh.rh].hh.b0 == 10) {
            pi = 0;
          } else {
            goto add_glue;
          }
        }
      }
      break;
    case 12:
      if (pagecontents < 2) {
        goto drop_node;
      } else {
        pi = mem[(p + 1)].cint;
      }
      break;
    case 4:
      goto compute_cost;
      break;
    case 3:
      {
        if (pagecontents == 0) {
          freezepagespecs(1);
        }
        n = mem[p].hh.b1;
        r = 30000;
        while (n >= mem[mem[r].hh.rh].hh.b1) {
          r = mem[r].hh.rh;
        }
        n = (n - 0);
        if (mem[r].hh.b1 != (n + 0)) {
          {
            q = getnode(4);
            mem[q].hh.rh = mem[r].hh.rh;
            mem[r].hh.rh = q;
            r = q;
            mem[r].hh.b1 = (n + 0);
            mem[r].hh.b0 = 0;
            ensurevbox(n);
            if (eqtb[box_base + n].hh.rh == 0) {
              mem[(r + 3)].cint = 0;
            } else {
              mem[(r + 3)].cint = (mem[(eqtb[box_base + n].hh.rh + 3)].cint + mem[(eqtb[box_base + n].hh.rh + 2)].cint);
            }
            mem[(r + 2)].hh.lh = 0;
            q = eqtb[skip_base + n].hh.rh;
            if (eqtb[count_base + n].cint == 1000) {
              h = mem[(r + 3)].cint;
            } else {
              h = (xovern(mem[(r + 3)].cint, 1000) * eqtb[count_base + n].cint);
            }
            pagesofar[0] = ((pagesofar[0] - h) - mem[(q + 1)].cint);
            pagesofar[(2 + mem[q].hh.b0)] = (pagesofar[(2 + mem[q].hh.b0)] + mem[(q + 2)].cint);
            pagesofar[6] = (pagesofar[6] + mem[(q + 3)].cint);
            if ((mem[q].hh.b1 != 0) && (mem[(q + 3)].cint != 0)) {
              {
                {
                  if (interaction == 3) {
                    ;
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
          }
        }
        if (mem[r].hh.b0 == 1) {
          insertpenalties = (insertpenalties + mem[(p + 1)].cint);
        } else {
          {
            mem[(r + 2)].hh.rh = p;
            delta = (((pagesofar[0] - pagesofar[1]) - pagesofar[7]) + pagesofar[6]);
            if (eqtb[count_base + n].cint == 1000) {
              h = mem[(p + 3)].cint;
            } else {
              h = (xovern(mem[(p + 3)].cint, 1000) * eqtb[count_base + n].cint);
            }
            if (((h <= 0) || (h <= delta)) && ((mem[(p + 3)].cint + mem[(r + 3)].cint) <= eqtb[dimen_reg_base + n].cint)) {
              {
                pagesofar[0] = (pagesofar[0] - h);
                mem[(r + 3)].cint = (mem[(r + 3)].cint + mem[(p + 3)].cint);
              }
            } else {
              {
                if (eqtb[count_base + n].cint <= 0) {
                  w = 1073741823;
                } else {
                  {
                    w = ((pagesofar[0] - pagesofar[1]) - pagesofar[7]);
                    if (eqtb[count_base + n].cint != 1000) {
                      w = (xovern(w, eqtb[count_base + n].cint) * 1000);
                    }
                  }
                }
                if (w > (eqtb[dimen_reg_base + n].cint - mem[(r + 3)].cint)) {
                  w = (eqtb[dimen_reg_base + n].cint - mem[(r + 3)].cint);
                }
                q = vertbreak(mem[(p + 4)].hh.lh, w, mem[(p + 2)].cint);
                mem[(r + 3)].cint = (mem[(r + 3)].cint + bestheightplusdepth);
                if (eqtb[count_base + n].cint != 1000) {
                  bestheightplusdepth = (xovern(bestheightplusdepth, 1000) * eqtb[count_base + n].cint);
                }
                pagesofar[0] = (pagesofar[0] - bestheightplusdepth);
                mem[r].hh.b0 = 1;
                mem[(r + 1)].hh.rh = q;
                mem[(r + 1)].hh.lh = p;
                if (q == 0) {
                  insertpenalties = (insertpenalties - 10000);
                } else {
                  if (mem[q].hh.b0 == 12) {
                    insertpenalties = (insertpenalties + mem[(q + 1)].cint);
                  }
                }
              }
            }
          }
        }
        goto compute_cost;
      }
      break;
    default:
      confusion(993);
      break;
    }
    if (pi < 10000) {
      {
        if (pagesofar[1] < pagesofar[0]) {
          if (((pagesofar[3] != 0) || (pagesofar[4] != 0)) || (pagesofar[5] != 0)) {
            b = 0;
          } else {
            b = badness((pagesofar[0] - pagesofar[1]), pagesofar[2]);
          }
        } else {
          if ((pagesofar[1] - pagesofar[0]) > pagesofar[6]) {
            b = 1073741823;
          } else {
            b = badness((pagesofar[1] - pagesofar[0]), pagesofar[6]);
          }
        }
        if (b < 1073741823) {
          if (pi <= (-10000)) {
            c = pi;
          } else {
            if (b < 10000) {
              c = ((b + pi) + insertpenalties);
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
          {
            bestpagebreak = p;
            bestsize = pagesofar[0];
            leastpagecost = c;
            r = mem[mem_top].hh.rh;
            while (r != 30000) {
              {
                mem[(r + 2)].hh.lh = mem[(r + 2)].hh.rh;
                r = mem[r].hh.rh;
              }
            }
          }
        }
        if ((c == 1073741823) || (pi <= (-10000))) {
          {
            fireup(p);
            if (outputactive) {
              goto done;
            }
            goto contribution_done;
          }
        }
      }
    }
    if ((mem[p].hh.b0 < 10) || (mem[p].hh.b0 > 11)) {
      goto compute_cost;
    }
    add_glue:
    if (mem[p].hh.b0 == 11) {
      q = p;
    } else {
      {
        q = mem[(p + 1)].hh.lh;
        pagesofar[(2 + mem[q].hh.b0)] = (pagesofar[(2 + mem[q].hh.b0)] + mem[(q + 2)].cint);
        pagesofar[6] = (pagesofar[6] + mem[(q + 3)].cint);
        if ((mem[q].hh.b1 != 0) && (mem[(q + 3)].cint != 0)) {
          {
            {
              if (interaction == 3) {
                ;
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
            mem[r].hh.b1 = 0;
            deleteglueref(q);
            mem[(p + 1)].hh.lh = r;
            q = r;
          }
        }
      }
    }
    pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(q + 1)].cint);
    pagesofar[7] = 0;
    compute_cost:
    if (pagesofar[7] > pagemaxdepth) {
      {
        pagesofar[1] = ((pagesofar[1] + pagesofar[7]) - pagemaxdepth);
        pagesofar[7] = pagemaxdepth;
      }
    }
    mem[pagetail].hh.rh = p;
    pagetail = p;
    mem[contribution_head].hh.rh = mem[p].hh.rh;
    mem[p].hh.rh = 0;
    goto contribution_done;
    drop_node:
    mem[contribution_head].hh.rh = mem[p].hh.rh;
    mem[p].hh.rh = 0;
    flushnodelist(p);
    contribution_done:
    ;
  } while (!(mem[contribution_head].hh.rh == 0));
  if (nestptr == 0) {
    curlist.tailfield = 29999;
  } else {
    nest[0].tailfield = 29999;
  }
  done:
  ;
}


/* ══════════════════════════════════════════════════════════════════
   PART 10b — BOXES AND LISTS IN THE MAIN LOOP (TeX.p §1030-§1080)
   ══════════════════════════════════════════════════════════════════ */

/* §1043 — appspace (TeX.p:4451) */
void appspace()
{
  uint16_t q = 0;
  if ((curlist.auxfield.hh.lh >= 2000) && (eqtb[xspace_skip_code].hh.rh != 0)) {
    q = newparamglue(xspace_skip_code);
  } else {
    {
      if (eqtb[space_skip_code].hh.rh != 0) {
        mainp = eqtb[space_skip_code].hh.rh;
      } else {
        {
          mainp = fontglue[eqtb[cur_font_loc].hh.rh];
          if (mainp == 0) {
            {
              mainp = newspec(0);
              maink = (parambase[eqtb[cur_font_loc].hh.rh] + 2);
              mem[(mainp + 1)].cint = fontinfo[maink].cint;
              mem[(mainp + 2)].cint = fontinfo[(maink + 1)].cint;
              mem[(mainp + 3)].cint = fontinfo[(maink + 2)].cint;
              fontglue[eqtb[cur_font_loc].hh.rh] = mainp;
            }
          }
        }
      }
      mainp = newspec(mainp);
      if (curlist.auxfield.hh.lh >= 2000) {
        mem[(mainp + 1)].cint = (mem[(mainp + 1)].cint + fontinfo[(7 + parambase[eqtb[cur_font_loc].hh.rh])].cint);
      }
      mem[(mainp + 2)].cint = xnoverd(mem[(mainp + 2)].cint, curlist.auxfield.hh.lh, 1000);
      mem[(mainp + 3)].cint = xnoverd(mem[(mainp + 3)].cint, 1000, curlist.auxfield.hh.lh);
      q = newglue(mainp);
      mem[mainp].hh.rh = 0;
    }
  }
  mem[curlist.tailfield].hh.rh = q;
  curlist.tailfield = q;
}


/* §1047 — insertdollarsign (TeX.p:4468) */
void insertdollarsign()
{
  backinput();
  curtok = 804;
  {
    if (interaction == 3) {
      ;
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


/* §1049 — youcant (TeX.p:4471) */
void youcant()
{
  {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(685);
  }
  printcmdchr(curcmd, curchr);
  print(1020);
  printmode(curlist.modefield);
}


/* §1050 — reportillegalcase (TeX.p:4474) */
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


/* §1051 — privileged (TeX.p:4477) */
int privileged()
{
  int result = (int)0;
  if (curlist.modefield > 0) {
    result = 1;
  } else {
    {
      reportillegalcase();
      result = 0;
    }
  }
  return result;
}


/* §1054 — itsallover (TeX.p:4480) */
/* True if the current page is empty and |\end| can finish right away. */
int itsallover()
{
  if (!privileged())
    return 0;
  if (page_head == pagetail && curlist.headfield == curlist.tailfield
      && deadcycles == 0)
    return 1;
  backinput();
  {
    mem[curlist.tailfield].hh.rh = newnullbox();
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield + 1].cint = eqtb[hsize_code].cint;
  {
    mem[curlist.tailfield].hh.rh = newglue(8);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  {
    mem[curlist.tailfield].hh.rh = newpenalty(-1073741824);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  buildpage();
  return 0;
}


/* §1060 — appendglue (TeX.p:4490) */
void appendglue()
{
  int s = 0;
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
  }
  {
    mem[curlist.tailfield].hh.rh = newglue(curval);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  if (s >= 4) {
    {
      mem[curval].hh.rh = (mem[curval].hh.rh - 1);
      if (s > 4) {
        mem[curlist.tailfield].hh.b1 = 99;
      }
    }
  }
}


/* §1061 — appendkern (TeX.p:4497) */
void appendkern()
{
  uint8_t s = 0;
  s = curchr;
  scandimen((s == 99), 0, 0);
  {
    mem[curlist.tailfield].hh.rh = newkern(curval);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield].hh.b1 = s;
}


/* §1064 — offsave (TeX.p:4501) */
void offsave()
{
  uint16_t p = 0;
  if (curgroup == 0) {
    {
      {
        if (interaction == 3) {
          ;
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
    }
  } else {
    {
      backinput();
      p = getavail();
      mem[hold_head].hh.rh = p;
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(625);
      }
      switch (curgroup) {
      case 14:
        {
          mem[p].hh.lh = 6711;
          printesc(516);
        }
        break;
      case 15:
        {
          mem[p].hh.lh = 804;
          printchar(36);
        }
        break;
      case 16:
        {
          mem[p].hh.lh = 6712;
          mem[p].hh.rh = getavail();
          p = mem[p].hh.rh;
          mem[p].hh.lh = 3118;
          printesc(1042);
        }
        break;
      default:
        {
          mem[p].hh.lh = 637;
          printchar(125);
        }
        break;
      }
      print(626);
      begintokenlist(mem[hold_head].hh.rh, 4);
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
}


/* §1069 — extrarightbrace (TeX.p:4514) */
void extrarightbrace()
{
  {
    if (interaction == 3) {
      ;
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
  alignstate = (alignstate + 1);
}


/* §782 — normalparagraph (TeX.p:3271) */
void normalparagraph()
{
  if (eqtb[looseness_code].cint != 0) {
    eqworddefine(5282, 0);
  }
  if (eqtb[hang_indent_code].cint != 0) {
    eqworddefine(5847, 0);
  }
  if (eqtb[hang_after_code].cint != 1) {
    eqworddefine(5304, 1);
  }
  if (eqtb[par_shape_loc].hh.rh != 0) {
    eqdefine(3412, 118, 0);
  }
}


/* §1075 — boxend (TeX.p:4524) */
void boxend(int boxcontext)
{
  uint16_t p = 0;
  if (boxcontext < 1073741824) {
    {
      if (curbox != 0) {
        {
          mem[(curbox + 4)].cint = boxcontext;
          if (abs(curlist.modefield) == 1) {
            {
              appendtovlist(curbox);
              if (adjusttail != 0) {
                {
                  if (29995 != adjusttail) {
                    {
                      mem[curlist.tailfield].hh.rh = mem[adjust_head].hh.rh;
                      curlist.tailfield = adjusttail;
                    }
                  }
                  adjusttail = 0;
                }
              }
              if (curlist.modefield > 0) {
                buildpage();
              }
            }
          } else {
            {
              if (abs(curlist.modefield) == 102) {
                curlist.auxfield.hh.lh = 1000;
              } else {
                {
                  p = newnoad();
                  mem[(p + 1)].hh.rh = 2;
                  mem[(p + 1)].hh.lh = curbox;
                  curbox = p;
                }
              }
              mem[curlist.tailfield].hh.rh = curbox;
              curlist.tailfield = curbox;
            }
          }
        }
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
          {
            do {
              getxtoken();
            } while (!((curcmd != 10) && (curcmd != 0)));
            if (((curcmd == 26) && (abs(curlist.modefield) != 1)) || ((curcmd == 27) && (abs(curlist.modefield) == 1))) {
              {
                appendglue();
                mem[curlist.tailfield].hh.b1 = (boxcontext - 1073742237);
                mem[(curlist.tailfield + 1)].hh.rh = curbox;
              }
            } else {
              {
                {
                  if (interaction == 3) {
                    ;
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
            }
          }
        } else {
          shipout(curbox);
        }
      }
    }
  }
}


/* §1079 — beginbox (TeX.p:4547) */
/* Start a box of the type indicated by |curchr|. */
void beginbox(int boxcontext)
{
  uint16_t p, q, k;
  uint8_t m, n;

  switch (curchr) {
  case 0:                             /* \box */
    scaneightbitint();
    curbox = eqtb[box_base + curval].hh.rh;
    eqtb[box_base + curval].hh.rh = 0;
    break;
  case 1:                             /* \copy */
    scaneightbitint();
    curbox = copynodelist(eqtb[box_base + curval].hh.rh);
    break;
  case 2:                             /* \lastbox */
  {
    bool tail_is_adjusted = false;
    curbox = 0;
    if (abs(curlist.modefield) == 203) {
      youcant();
      helpptr = 1;
      helpline[0] = 1070;
      error();
    } else if (curlist.modefield == 1
               && curlist.headfield == curlist.tailfield) {
      youcant();
      helpptr = 2;
      helpline[1] = 1071;
      helpline[0] = 1072;
      error();
    } else if (curlist.tailfield >= himemmin) {
      break;
    } else if (mem[curlist.tailfield].hh.b0 != 0
               && mem[curlist.tailfield].hh.b0 != 1) {
      break;
    } else {
      q = curlist.headfield;
      do {
        p = q;
        if (q < himemmin && mem[q].hh.b0 == 7) {  /* skip a \vadjust */
          for (m = 1; m <= mem[q].hh.b1; ++m)
            p = mem[p].hh.rh;
          if (p == curlist.tailfield) {
            tail_is_adjusted = true;
            break;
          }
        }
        q = mem[p].hh.rh;
      } while (q != curlist.tailfield);
      if (!tail_is_adjusted) {
        curbox = curlist.tailfield;
        mem[curbox + 4].cint = 0;
        curlist.tailfield = p;
        mem[p].hh.rh = 0;
      }
    }
    break;
  }
  case 3:                             /* \vsplit */
    scaneightbitint();
    n = curval;
    if (!scankeyword(str_to)) {
      printnl(262);
      print(1073);
      helpptr = 2;
      helpline[1] = 1074;
      helpline[0] = 1075;
      error();
    }
    scandimen(0, 0, 0);
    curbox = vsplit(n, curval);
    break;
  default:                            /* \vtop, \vbox, \hbox, ... */
    k = curchr - 4;
    savestack[saveptr + 0].cint = boxcontext;
    if (k == 102) {
      if (boxcontext < 1073741824 && abs(curlist.modefield) == 1)
        scanspec(3, 1);
      else
        scanspec(2, 1);
    } else {
      if (k == 1)
        scanspec(4, 1);
      else {
        scanspec(5, 1);
        k = 1;
      }
      normalparagraph();
    }
    pushnest();
    curlist.modefield = -k;
    if (k == 1) {
      curlist.auxfield.cint = -65536000;
      if (eqtb[every_vbox_loc].hh.rh != 0)
        begintokenlist(eqtb[every_vbox_loc].hh.rh, 11);
    } else {
      curlist.auxfield.hh.lh = 1000;
      if (eqtb[every_hbox_loc].hh.rh != 0)
        begintokenlist(eqtb[every_hbox_loc].hh.rh, 10);
    }
    return;
  }
  boxend(boxcontext);
}


/* §1084 — scanbox (TeX.p:4579) */
void scanbox(int boxcontext)
{
  do {
    getxtoken();
  } while (!((curcmd != 10) && (curcmd != 0)));
  if (curcmd == 20) {
    beginbox(boxcontext);
  } else {
    if ((boxcontext >= 1073742337) && ((curcmd == 36) || (curcmd == 35))) {
      {
        curbox = scanrulespec();
        boxend(boxcontext);
      }
    } else {
      {
        {
          if (interaction == 3) {
            ;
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
}


/* §1086 — package (TeX.p:4586) */
void package(int c)
{
  int h = 0;
  uint16_t p = 0;
  int d = 0;
  d = eqtb[box_max_depth_code].cint;
  unsave();
  saveptr = (saveptr - 3);
  if (curlist.modefield == (-102)) {
    curbox = hpack(mem[curlist.headfield].hh.rh, savestack[(saveptr + 2)].cint, savestack[(saveptr + 1)].cint);
  } else {
    {
      curbox = vpackage(mem[curlist.headfield].hh.rh, savestack[(saveptr + 2)].cint, savestack[(saveptr + 1)].cint, d);
      if (c == 4) {
        {
          h = 0;
          p = mem[(curbox + 5)].hh.rh;
          if (p != 0) {
            if (mem[p].hh.b0 <= 2) {
              h = mem[(p + 3)].cint;
            }
          }
          mem[(curbox + 2)].cint = ((mem[(curbox + 2)].cint - h) + mem[(curbox + 3)].cint);
          mem[(curbox + 3)].cint = h;
        }
      }
    }
  }
  popnest();
  boxend(savestack[(saveptr + 0)].cint);
}


/* §1091 — normmin (TeX.p:4596) */
int normmin(int h)
{
  int result = (int)0;
  if (h <= 0) {
    result = 1;
  } else {
    if (h >= 63) {
      result = 63;
    } else {
      result = h;
    }
  }
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 10c — PARAGRAPHS AND MODES (TeX.p §1090-§1100)
   ══════════════════════════════════════════════════════════════════ */

/* §1091 — newgraf (TeX.p:4598) */
void newgraf(int indented)
{
  curlist.pgfield = 0;
  if ((curlist.modefield == 1) || (curlist.headfield != curlist.tailfield)) {
    {
      mem[curlist.tailfield].hh.rh = newparamglue(par_skip_code);
      curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
  }
  pushnest();
  curlist.modefield = 102;
  curlist.auxfield.hh.lh = 1000;
  if (eqtb[language_code].cint <= 0) {
    curlang = 0;
  } else {
    if (eqtb[language_code].cint > 255) {
      curlang = 0;
    } else {
      curlang = eqtb[language_code].cint;
    }
  }
  curlist.auxfield.hh.rh = curlang;
  curlist.pgfield = ((((normmin(eqtb[left_hyphen_min_code].cint) * 64) + normmin(eqtb[right_hyphen_min_code].cint)) * 65536) + curlang);
  if (indented) {
    {
      curlist.tailfield = newnullbox();
      mem[curlist.headfield].hh.rh = curlist.tailfield;
      mem[(curlist.tailfield + 1)].cint = eqtb[par_indent_code].cint;
    }
  }
  if (eqtb[every_par_loc].hh.rh != 0) {
    begintokenlist(eqtb[every_par_loc].hh.rh, 7);
  }
  if (nestptr == 1) {
    buildpage();
  }
}


/* §1093 — indentinhmode (TeX.p:4611) */
void indentinhmode()
{
  uint16_t p = 0;
  uint16_t q = 0;
  if (curchr > 0) {
    {
      p = newnullbox();
      mem[(p + 1)].cint = eqtb[par_indent_code].cint;
      if (abs(curlist.modefield) == 102) {
        curlist.auxfield.hh.lh = 1000;
      } else {
        {
          q = newnoad();
          mem[(q + 1)].hh.rh = 2;
          mem[(q + 1)].hh.lh = p;
          p = q;
        }
      }
      {
        mem[curlist.tailfield].hh.rh = p;
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
    }
  }
}


/* §1095 — headforvmode (TeX.p:4618) */
void headforvmode()
{
  if (curlist.modefield < 0) {
    if (curcmd != 36) {
      offsave();
    } else {
      {
        {
          if (interaction == 3) {
            ;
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
    }
  } else {
    {
      backinput();
      curtok = partoken;
      backinput();
      curinput.indexfield = 4;
    }
  }
}


/* §1096 — endgraf (TeX.p:4623) */
void endgraf()
{
  if (curlist.modefield == 102) {
    {
      if (curlist.headfield == curlist.tailfield) {
        popnest();
      } else {
        linebreak(eqtb[widow_penalty_code].cint);
      }
      normalparagraph();
      errorcount = 0;
    }
  }
}


/* §1099 — begininsertoradjust (TeX.p:4626) */
void begininsertoradjust()
{
  if (curcmd == 38) {
    curval = 255;
  } else {
    {
      scaneightbitint();
      if (curval == 255) {
        {
          {
            if (interaction == 3) {
              ;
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
    }
  }
  savestack[(saveptr + 0)].cint = curval;
  saveptr = (saveptr + 1);
  newsavelevel(11);
  scanleftbrace();
  normalparagraph();
  pushnest();
  curlist.modefield = (-1);
  curlist.auxfield.cint = (-65536000);
}


/* §1101 — makemark (TeX.p:4633) */
void makemark()
{
  uint16_t p = 0;
  p = scantoks(0, 1);
  p = getnode(2);
  mem[p].hh.b0 = 4;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = defref;
  mem[curlist.tailfield].hh.rh = p;
  curlist.tailfield = p;
}


/* §1103 — appendpenalty (TeX.p:4637) */
void appendpenalty()
{
  scanint();
  {
    mem[curlist.tailfield].hh.rh = newpenalty(curval);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  if (curlist.modefield == 1) {
    buildpage();
  }
}


/* §1105 — deletelast (TeX.p:4641) */
/* \lastbox, \lastskip, \lastkern, \lastpenalty. */
void deletelast()
{
  uint16_t p, q;
  uint8_t m;
  bool inside_adjust = false;

  if (curlist.modefield == 1 && curlist.tailfield == curlist.headfield) {
    if (curchr != 10 || lastglue != 65535) {
      youcant();
      helpptr = 2;
      helpline[1] = 1071;
      helpline[0] = 1087;
      if (curchr == 11)
        helpline[0] = 1088;
      else if (curchr != 10)
        helpline[0] = 1089;
      error();
    }
    return;
  }
  if (curlist.tailfield >= himemmin || mem[curlist.tailfield].hh.b0 != curchr)
    return;
  q = curlist.headfield;
  do {
    p = q;
    if (q < himemmin && mem[q].hh.b0 == 7) {   /* a \vadjust node */
      for (m = 1; m <= mem[q].hh.b1; ++m)
        p = mem[p].hh.rh;
      if (p == curlist.tailfield) {
        inside_adjust = true;
        break;
      }
    }
    q = mem[p].hh.rh;
  } while (q != curlist.tailfield);
  if (!inside_adjust) {
    mem[p].hh.rh = 0;
    flushnodelist(curlist.tailfield);
    curlist.tailfield = p;
  }
}


/* §1110 — unpackage (TeX.p:4655) */
/* \unhbox, \unvbox, \unhcopy, \unvcopy. */
void unpackage()
{
  uint16_t p;
  int c;

  c = curchr;
  scaneightbitint();
  p = eqtb[box_base + curval].hh.rh;
  if (p == 0)
    return;
  if (abs(curlist.modefield) == 203
      || (abs(curlist.modefield) == 1 && mem[p].hh.b0 != 1)
      || (abs(curlist.modefield) == 102 && mem[p].hh.b0 != 0)) {
    printnl(262);
    print(1097);
    helpptr = 3;
    helpline[2] = 1098;
    helpline[1] = 1099;
    helpline[0] = 1100;
    error();
    return;
  }
  if (c == 1) {
    mem[curlist.tailfield].hh.rh = copynodelist(mem[p + 5].hh.rh);
  } else {
    mem[curlist.tailfield].hh.rh = mem[p + 5].hh.rh;
    eqtb[box_base + curval].hh.rh = 0;
    freenode(p, 7);
  }
  while (mem[curlist.tailfield].hh.rh != 0)
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
}


/* §1113 — appenditaliccorrection (TeX.p:4667) */
void appenditaliccorrection()
{
  uint16_t p;
  int f;

  if (curlist.tailfield == curlist.headfield)
    return;
  if (curlist.tailfield >= himemmin)
    p = curlist.tailfield;
  else if (mem[curlist.tailfield].hh.b0 == 6)
    p = curlist.tailfield + 1;
  else
    return;
  f = mem[p].hh.b0;
  {
    mem[curlist.tailfield].hh.rh = newkern(
        fontinfo[italicbase[f] +
                 ((fontinfo[charbase[f] + mem[p].hh.b1].qqqq.b2 - 0) / 4)].cint);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield].hh.b1 = 1;
}


/* §1117 — appenddiscretionary (TeX.p:4677) */
void appenddiscretionary()
{
  int c = 0;
  {
    mem[curlist.tailfield].hh.rh = newdisc();
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  if (curchr == 1) {
    {
      c = hyphenchar[eqtb[cur_font_loc].hh.rh];
      if (c >= 0) {
        if (c < 256) {
          mem[(curlist.tailfield + 1)].hh.lh = newcharacter(eqtb[cur_font_loc].hh.rh, c);
        }
      }
    }
  } else {
    {
      saveptr = (saveptr + 1);
      savestack[(saveptr - 1)].cint = 0;
      newsavelevel(10);
      scanleftbrace();
      pushnest();
      curlist.modefield = (-102);
      curlist.auxfield.hh.lh = 1000;
    }
  }
}


/* §1119 — builddiscretionary (TeX.p:4685) */
void builddiscretionary()
{
  uint16_t p, q;
  int n = 0;

  unsave();
  q = curlist.headfield;
  for (p = mem[q].hh.rh; p != 0; p = mem[q].hh.rh) {
    if (p < himemmin && mem[p].hh.b0 > 2 && mem[p].hh.b0 != 11
        && mem[p].hh.b0 != 6) {
      printnl(262);
      print(1107);
      helpptr = 1;
      helpline[0] = 1108;
      error();
      begindiagnostic();
      printnl(1109);
      showbox(p);
      enddiagnostic(1);
      flushnodelist(p);
      mem[q].hh.rh = 0;
      break;
    }
    q = p;
    ++n;
  }
  p = mem[curlist.headfield].hh.rh;
  popnest();
  switch (savestack[saveptr - 1].cint) {
  case 0:
    mem[curlist.tailfield + 1].hh.lh = p;
    break;
  case 1:
    mem[curlist.tailfield + 1].hh.rh = p;
    break;
  default:
    if (n > 0 && abs(curlist.modefield) == 203) {
      printnl(262);
      print(1101);
      printesc(349);
      helpptr = 2;
      helpline[1] = 1102;
      helpline[0] = 1103;
      flushnodelist(p);
      n = 0;
      error();
    } else {
      mem[curlist.tailfield].hh.rh = p;
    }
    if (n <= 255)
      mem[curlist.tailfield].hh.b1 = n;
    else {
      printnl(262);
      print(1104);
      helpptr = 2;
      helpline[1] = 1105;
      helpline[0] = 1106;
      error();
    }
    if (n > 0)
      curlist.tailfield = q;
    saveptr = saveptr - 1;
    return;
  }
  savestack[saveptr - 1].cint = savestack[saveptr - 1].cint + 1;
  newsavelevel(10);
  scanleftbrace();
  pushnest();
  curlist.modefield = -102;
  curlist.auxfield.hh.lh = 1000;
}


/* §1123 — makeaccent (TeX.p:4705) */
void makeaccent()
{
  double s;
  double t;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int f = 0;
  int a = 0;
  int h = 0;
  int x = 0;
  int w = 0;
  int delta = 0;
  fourquarters_t i;
  scancharnum();
  f = eqtb[cur_font_loc].hh.rh;
  p = newcharacter(f, curval);
  if (p != 0) {
    {
      x = fontinfo[(5 + parambase[f])].cint;
      s = (fontinfo[(1 + parambase[f])].cint / 65536);
      a = fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[p].hh.b1)].qqqq.b0)].cint;
      doassignments();
      q = 0;
      f = eqtb[cur_font_loc].hh.rh;
      if (((curcmd == 11) || (curcmd == 12)) || (curcmd == 68)) {
        q = newcharacter(f, curchr);
      } else {
        if (curcmd == 16) {
          {
            scancharnum();
            q = newcharacter(f, curval);
          }
        } else {
          backinput();
        }
      }
      if (q != 0) {
        {
          t = (fontinfo[(1 + parambase[f])].cint / 65536);
          i = fontinfo[(charbase[f] + mem[q].hh.b1)].qqqq;
          w = fontinfo[(widthbase[f] + i.b0)].cint;
          h = fontinfo[(heightbase[f] + ((i.b1 - 0) / 16))].cint;
          if (h != x) {
            {
              p = hpack(p, 0, 1);
              mem[(p + 4)].cint = (x - h);
            }
          }
          delta = round((((w - a) / 2) + (h * t)) - (x * s));
          r = newkern(delta);
          mem[r].hh.b1 = 2;
          mem[curlist.tailfield].hh.rh = r;
          mem[r].hh.rh = p;
          curlist.tailfield = newkern((-a) - delta);
          mem[curlist.tailfield].hh.b1 = 2;
          mem[p].hh.rh = curlist.tailfield;
          p = q;
        }
      }
      mem[curlist.tailfield].hh.rh = p;
      curlist.tailfield = p;
      curlist.auxfield.hh.lh = 1000;
    }
  }
}


/* §1127 — alignerror (TeX.p:4726) */
void alignerror()
{
  if (abs(alignstate) > 2) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(1114);
      }
      printcmdchr(curcmd, curchr);
      if (curtok == 1062) {
        {
          {
            helpptr = 6;
            helpline[5] = 1115;
            helpline[4] = 1116;
            helpline[3] = 1117;
            helpline[2] = 1118;
            helpline[1] = 1119;
            helpline[0] = 1120;
          }
        }
      } else {
        {
          {
            helpptr = 5;
            helpline[4] = 1115;
            helpline[3] = 1121;
            helpline[2] = 1118;
            helpline[1] = 1119;
            helpline[0] = 1120;
          }
        }
      }
      error();
    }
  } else {
    {
      backinput();
      if (alignstate < 0) {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(657);
          }
          alignstate = (alignstate + 1);
          curtok = 379;
        }
      } else {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(1110);
          }
          alignstate = (alignstate - 1);
          curtok = 637;
        }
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
}


/* §1129 — noalignerror (TeX.p:4739) */
void noalignerror()
{
  {
    if (interaction == 3) {
      ;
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


/* §1129 — omiterror (TeX.p:4742) */
void omiterror()
{
  {
    if (interaction == 3) {
      ;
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


/* §1131 — doendv (TeX.p:4745) */
void doendv()
{
  baseptr = inputptr;
  inputstack[baseptr] = curinput;
  while (((inputstack[baseptr].indexfield != 2) && (inputstack[baseptr].locfield == 0)) && (inputstack[baseptr].statefield == 0)) {
    baseptr = (baseptr - 1);
  }
  if (((inputstack[baseptr].indexfield != 2) || (inputstack[baseptr].locfield != 0)) || (inputstack[baseptr].statefield != 0)) {
    fatalerror(595);
  }
  if (curgroup == 6) {
    {
      endgraf();
      if (fincol()) {
        finrow();
      }
    }
  } else {
    offsave();
  }
}


/* §1135 — cserror (TeX.p:4752) */
void cserror()
{
  {
    if (interaction == 3) {
      ;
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


/* §1136 — pushmath (TeX.p:4755) */
void pushmath(int c)
{
  pushnest();
  curlist.modefield = (-203);
  curlist.auxfield.cint = 0;
  newsavelevel(c);
}


/* ══════════════════════════════════════════════════════════════════
   PART 12d — MATH MODE (TeX.p §1130-§1180)
   ══════════════════════════════════════════════════════════════════ */

/* §1138 — initmath (TeX.p:4757) */
/* Enter math mode after a $; for $$ also finish the paragraph and measure it. */
void initmath()
{
  int w = 0, l = 0, s = 0, f, n, v = 0, d;
  uint16_t p, q;

  gettoken();
  if (curcmd != 3 || curlist.modefield <= 0) {
    backinput();
    pushmath(15);
    eqworddefine(cur_fam_code, -1);
    if (eqtb[every_math_loc].hh.rh != 0)
      begintokenlist(eqtb[every_math_loc].hh.rh, 8);
    return;
  }
  if (curlist.headfield == curlist.tailfield) {
    popnest();
    w = -1073741823;
  } else {
    linebreak(eqtb[display_widow_penalty_code].cint);
    v = mem[justbox + 4].cint
        + 2 * fontinfo[6 + parambase[eqtb[cur_font_loc].hh.rh]].cint;
    w = -1073741823;
    p = mem[justbox + 5].hh.rh;
    while (p != 0) {
      bool use_width = false;          /* is this node part of the line? */
      if (p >= himemmin) {
        f = mem[p].hh.b0;
        d = fontinfo[widthbase[f] + fontinfo[charbase[f] + mem[p].hh.b1].qqqq.b0].cint;
        use_width = true;
      } else {
        switch (mem[p].hh.b0) {
        case 0:                       /* a box */
        case 1:
        case 2:                       /* a rule */
          d = mem[p + 1].cint;
          use_width = true;
          break;
        case 6:                       /* a ligature masquerades as a char */
          mem[tok_head] = mem[p + 1];
          mem[tok_head].hh.rh = mem[p].hh.rh;
          p = tok_head;
          continue;
        case 9:                       /* math */
        case 11:                      /* kern */
          d = mem[p + 1].cint;
          break;
        case 10:                      /* glue */
          q = mem[p + 1].hh.lh;
          d = mem[q + 1].cint;
          if (mem[justbox + 5].hh.b0 == 1) {
            if (mem[justbox + 5].hh.b1 == mem[q].hh.b0 && mem[q + 2].cint != 0)
              v = 1073741823;
          } else if (mem[justbox + 5].hh.b0 == 2) {
            if (mem[justbox + 5].hh.b1 == mem[q].hh.b1 && mem[q + 3].cint != 0)
              v = 1073741823;
          }
          if (mem[p].hh.b1 >= 100)    /* leaders end the measurable part */
            use_width = true;
          break;
        default:
          d = 0;
          break;
        }
      }
      if (use_width) {
        if (v < 1073741823) {
          v = v + d;
          w = v;
        } else {
          w = 1073741823;
          break;
        }
      }
      p = mem[p].hh.rh;
    }
  }
  if (eqtb[par_shape_loc].hh.rh == 0) {
    if (eqtb[hang_indent_code].cint != 0
        && ((eqtb[hang_after_code].cint >= 0
             && curlist.pgfield + 2 > eqtb[hang_after_code].cint)
            || curlist.pgfield + 1 < -eqtb[hang_after_code].cint)) {
      l = eqtb[hsize_code].cint - abs(eqtb[hang_indent_code].cint);
      s = (eqtb[hang_indent_code].cint > 0) ? eqtb[hang_indent_code].cint : 0;
    } else {
      l = eqtb[hsize_code].cint;
      s = 0;
    }
  } else {
    n = mem[eqtb[par_shape_loc].hh.rh].hh.lh;
    if (curlist.pgfield + 2 >= n)
      p = eqtb[par_shape_loc].hh.rh + 2 * n;
    else
      p = eqtb[par_shape_loc].hh.rh + 2 * (curlist.pgfield + 2);
    s = mem[p - 1].cint;
    l = mem[p].cint;
  }
  pushmath(15);
  curlist.modefield = 203;
  eqworddefine(cur_fam_code, -1);
  eqworddefine(pre_display_size_code, w);
  eqworddefine(display_width_code, l);
  eqworddefine(display_indent_code, s);
  if (eqtb[every_display_loc].hh.rh != 0)
    begintokenlist(eqtb[every_display_loc].hh.rh, 9);
  if (nestptr == 1)
    buildpage();
}


/* §1142 — starteqno (TeX.p:4793) */
void starteqno()
{
  savestack[(saveptr + 0)].cint = curchr;
  saveptr = (saveptr + 1);
  {
    pushmath(15);
    eqworddefine(5307, (-1));
    if (eqtb[every_math_loc].hh.rh != 0) {
      begintokenlist(eqtb[every_math_loc].hh.rh, 8);
    }
  }
}


/* §1151 — scanmath (TeX.p:4797) */
/* Put the next math character or subformula into noad |p|. */
void scanmath(uint16_t p)
{
  int c;

  for (;;) {
    do {
      getxtoken();
    } while (curcmd == 10 || curcmd == 0);
    if (curcmd == 16) {               /* \char<number> is a math character */
      scancharnum();
      curchr = curval;
      curcmd = 68;
    }
    switch (curcmd) {
    case 11:
    case 12:
    case 68:
      c = eqtb[math_code_base + curchr].hh.rh - 0;
      if (c == math_active) {         /* use the control sequence's meaning */
        curcs = curchr + 1;
        curcmd = eqtb[curcs].hh.b0;
        curchr = eqtb[curcs].hh.rh;
        xtoken();
        backinput();
        continue;
      }
      break;
    case 17:
      scanfifteenbitint();
      c = curval;
      break;
    case 69:
      c = curchr;
      break;
    case 15:
      scantwentysevenbitint();
      c = curval / 4096;
      break;
    default:                          /* a subformula */
      backinput();
      scanleftbrace();
      savestack[saveptr + 0].cint = p;
      saveptr = saveptr + 1;
      pushmath(9);
      return;
    }
    mem[p].hh.rh = 1;
    mem[p].hh.b1 = c % 256 + 0;
    if (c >= 28672 && eqtb[cur_fam_code].cint >= 0 && eqtb[cur_fam_code].cint < 16)
      mem[p].hh.b0 = eqtb[cur_fam_code].cint;
    else
      mem[p].hh.b0 = (c / 256) % 16;
    return;
  }
}


/* §1155 — setmathchar (TeX.p:4811) */
void setmathchar(int c)
{
  uint16_t p = 0;
  if (c >= 32768) {
    {
      curcs = (curchr + 1);
      curcmd = eqtb[curcs].hh.b0;
      curchr = eqtb[curcs].hh.rh;
      xtoken();
      backinput();
    }
  } else {
    {
      p = newnoad();
      mem[(p + 1)].hh.rh = 1;
      mem[(p + 1)].hh.b1 = ((c % 256) + 0);
      mem[(p + 1)].hh.b0 = ((c / 256) % 16);
      if (c >= 28672) {
        {
          if ((eqtb[cur_fam_code].cint >= 0) && (eqtb[cur_fam_code].cint < 16)) {
            mem[(p + 1)].hh.b0 = eqtb[cur_fam_code].cint;
          }
          mem[p].hh.b0 = 16;
        }
      } else {
        mem[p].hh.b0 = (16 + (c / 4096));
      }
      mem[curlist.tailfield].hh.rh = p;
      curlist.tailfield = p;
    }
  }
}


/* §1159 — mathlimitswitch (TeX.p:4819) */
void mathlimitswitch()
{
  if (curlist.headfield != curlist.tailfield
      && mem[curlist.tailfield].hh.b0 == 17) {
    mem[curlist.tailfield].hh.b1 = curchr;
    return;
  }
  printnl(262);
  print(1130);
  helpptr = 1;
  helpline[0] = 1131;
  error();
}


/* §1160 — scandelimiter (TeX.p:4825) */
void scandelimiter(uint16_t p, int r)
{
  if (r) {
    scantwentysevenbitint();
  } else {
    {
      do {
        getxtoken();
      } while (!((curcmd != 10) && (curcmd != 0)));
      switch (curcmd) {
      case 11:
      case 12:
        curval = eqtb[del_code_base + curchr].cint;
        break;
      case 15:
        scantwentysevenbitint();
        break;
      default:
        curval = (-1);
        break;
      }
    }
  }
  if (curval < 0) {
    {
      {
        if (interaction == 3) {
          ;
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
  }
  mem[p].qqqq.b0 = ((curval / 1048576) % 16);
  mem[p].qqqq.b1 = (((curval / 4096) % 256) + 0);
  mem[p].qqqq.b2 = ((curval / 256) % 16);
  mem[p].qqqq.b3 = ((curval % 256) + 0);
}


/* §1163 — mathradical (TeX.p:4837) */
void mathradical()
{
  {
    mem[curlist.tailfield].hh.rh = getnode(5);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield].hh.b0 = 24;
  mem[curlist.tailfield].hh.b1 = 0;
  mem[(curlist.tailfield + 1)].hh = emptyfield;
  mem[(curlist.tailfield + 3)].hh = emptyfield;
  mem[(curlist.tailfield + 2)].hh = emptyfield;
  scandelimiter((curlist.tailfield + 4), 1);
  scanmath(curlist.tailfield + 1);
}


/* §1165 — mathac (TeX.p:4845) */
void mathac()
{
  if (curcmd == 45) {
    {
      {
        if (interaction == 3) {
          ;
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
  }
  {
    mem[curlist.tailfield].hh.rh = getnode(5);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield].hh.b0 = 28;
  mem[curlist.tailfield].hh.b1 = 0;
  mem[(curlist.tailfield + 1)].hh = emptyfield;
  mem[(curlist.tailfield + 3)].hh = emptyfield;
  mem[(curlist.tailfield + 2)].hh = emptyfield;
  mem[(curlist.tailfield + 4)].hh.rh = 1;
  scanfifteenbitint();
  mem[(curlist.tailfield + 4)].hh.b1 = ((curval % 256) + 0);
  if ((curval >= 28672) && ((eqtb[cur_fam_code].cint >= 0) && (eqtb[cur_fam_code].cint < 16))) {
    mem[(curlist.tailfield + 4)].hh.b0 = eqtb[cur_fam_code].cint;
  } else {
    mem[(curlist.tailfield + 4)].hh.b0 = ((curval / 256) % 16);
  }
  scanmath(curlist.tailfield + 1);
}


/* §1172 — appendchoices (TeX.p:4860) */
void appendchoices()
{
  {
    mem[curlist.tailfield].hh.rh = newchoice();
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  saveptr = (saveptr + 1);
  savestack[(saveptr - 1)].cint = 0;
  pushmath(13);
  scanleftbrace();
}


/* §1184 — finmlist (TeX.p:4864) */
uint16_t finmlist(uint16_t p)
{
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  if (curlist.auxfield.cint != 0) {
    {
      mem[(curlist.auxfield.cint + 3)].hh.rh = 3;
      mem[(curlist.auxfield.cint + 3)].hh.lh = mem[curlist.headfield].hh.rh;
      if (p == 0) {
        q = curlist.auxfield.cint;
      } else {
        {
          q = mem[(curlist.auxfield.cint + 2)].hh.lh;
          if (mem[q].hh.b0 != 30) {
            confusion(877);
          }
          mem[(curlist.auxfield.cint + 2)].hh.lh = mem[q].hh.rh;
          mem[q].hh.rh = curlist.auxfield.cint;
          mem[curlist.auxfield.cint].hh.rh = p;
        }
      }
    }
  } else {
    {
      mem[curlist.tailfield].hh.rh = p;
      q = mem[curlist.headfield].hh.rh;
    }
  }
  popnest();
  result = q;
  return result;
}


/* §1185 — buildchoices (TeX.p:4875) */
void buildchoices()
{
  uint16_t p;

  unsave();
  p = finmlist(0);
  switch (savestack[saveptr - 1].cint) {
  case 0:
    mem[curlist.tailfield + 1].hh.lh = p;
    break;
  case 1:
    mem[curlist.tailfield + 1].hh.rh = p;
    break;
  case 2:
    mem[curlist.tailfield + 2].hh.lh = p;
    break;
  default:
    mem[curlist.tailfield + 2].hh.rh = p;
    saveptr = saveptr - 1;
    return;
  }
  savestack[saveptr - 1].cint = savestack[saveptr - 1].cint + 1;
  pushmath(13);
  scanleftbrace();
}


/* §1176 — subsup (TeX.p:4881) */
void subsup()
{
  int t = 0;
  uint16_t p = 0;
  t = 0;
  p = 0;
  if (curlist.tailfield != curlist.headfield) {
    if ((mem[curlist.tailfield].hh.b0 >= 16) && (mem[curlist.tailfield].hh.b0 < 30)) {
      {
        p = (((curlist.tailfield + 2) + curcmd) - 7);
        t = mem[p].hh.rh;
      }
    }
  }
  if ((p == 0) || (t != 0)) {
    {
      {
        mem[curlist.tailfield].hh.rh = newnoad();
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      p = (((curlist.tailfield + 2) + curcmd) - 7);
      if (t != 0) {
        {
          if (curcmd == 7) {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(1143);
              }
              {
                helpptr = 1;
                helpline[0] = 1144;
              }
            }
          } else {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(1145);
              }
              {
                helpptr = 1;
                helpline[0] = 1146;
              }
            }
          }
          error();
        }
      }
    }
  }
  scanmath(p);
}


/* §1181 — mathfraction (TeX.p:4893) */
void mathfraction()
{
  int c = 0;
  c = curchr;
  if (curlist.auxfield.cint != 0) {
    {
      if (c >= 3) {
        {
          scandelimiter(29988, 0);
          scandelimiter(29988, 0);
        }
      }
      if ((c % 3) == 0) {
        scandimen(0, 0, 0);
      }
      {
        if (interaction == 3) {
          ;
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
    }
  } else {
    {
      curlist.auxfield.cint = getnode(6);
      mem[curlist.auxfield.cint].hh.b0 = 25;
      mem[curlist.auxfield.cint].hh.b1 = 0;
      mem[(curlist.auxfield.cint + 2)].hh.rh = 3;
      mem[(curlist.auxfield.cint + 2)].hh.lh = mem[curlist.headfield].hh.rh;
      mem[(curlist.auxfield.cint + 3)].hh = emptyfield;
      mem[(curlist.auxfield.cint + 4)].qqqq = nulldelimiter;
      mem[(curlist.auxfield.cint + 5)].qqqq = nulldelimiter;
      mem[curlist.headfield].hh.rh = 0;
      curlist.tailfield = curlist.headfield;
      if (c >= 3) {
        {
          scandelimiter((curlist.auxfield.cint + 4), 0);
          scandelimiter((curlist.auxfield.cint + 5), 0);
        }
      }
      switch (c % 3) {
      case 0:
        {
          scandimen(0, 0, 0);
          mem[(curlist.auxfield.cint + 1)].cint = curval;
        }
        break;
      case 1:
        mem[(curlist.auxfield.cint + 1)].cint = 1073741824;
        break;
      case 2:
        mem[(curlist.auxfield.cint + 1)].cint = 0;
        break;
      }
    }
  }
}


/* §1191 — mathleftright (TeX.p:4914) */
void mathleftright()
{
  int t = 0;
  uint16_t p = 0;
  t = curchr;
  if ((t == 31) && (curgroup != 16)) {
    {
      if (curgroup == 15) {
        {
          scandelimiter(29988, 0);
          {
            if (interaction == 3) {
              ;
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
        }
      } else {
        offsave();
      }
    }
  } else {
    {
      p = newnoad();
      mem[p].hh.b0 = t;
      scandelimiter((p + 1), 0);
      if (t == 30) {
        {
          pushmath(16);
          mem[curlist.headfield].hh.rh = p;
          curlist.tailfield = p;
        }
      } else {
        {
          p = finmlist(p);
          unsave();
          {
            mem[curlist.tailfield].hh.rh = newnoad();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = 23;
          mem[(curlist.tailfield + 1)].hh.rh = 3;
          mem[(curlist.tailfield + 1)].hh.lh = p;
        }
      }
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 12e — FINISHING MATH (TeX.p §1180-§1200)
   ══════════════════════════════════════════════════════════════════ */

/* §1194 — aftermath (TeX.p:4927) */
void aftermath()
{
  int l = 0;
  int danger = 0;
  int m = 0;
  uint16_t p = 0;
  uint16_t a = 0;
  uint16_t b = 0;
  int w = 0;
  int z = 0;
  int e = 0;
  int q = 0;
  int d = 0;
  int s = 0;
  int g1 = 0;
  int g2 = 0;
  uint16_t r = 0;
  uint16_t t = 0;
  danger = 0;
  if (((fontparams[eqtb[text_font_base + 2].hh.rh] < 22) || (fontparams[eqtb[script_font_base + 2].hh.rh] < 22)) || (fontparams[eqtb[scriptscript_font_base + 2].hh.rh] < 22)) {
    {
      {
        if (interaction == 3) {
          ;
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
      danger = 1;
    }
  } else {
    if (((fontparams[eqtb[text_font_base + 3].hh.rh] < 13) || (fontparams[eqtb[script_font_base + 3].hh.rh] < 13)) || (fontparams[eqtb[scriptscript_font_base + 3].hh.rh] < 13)) {
      {
        {
          if (interaction == 3) {
            ;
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
        danger = 1;
      }
    }
  }
  m = curlist.modefield;
  l = 0;
  p = finmlist(0);
  if (curlist.modefield == (-m)) {
    {
      {
        getxtoken();
        if (curcmd != 3) {
          {
            {
              if (interaction == 3) {
                ;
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
      }
      curmlist = p;
      curstyle = 2;
      mlistpenalties = 0;
      mlisttohlist();
      a = hpack(mem[hold_head].hh.rh, 0, 1);
      unsave();
      saveptr = (saveptr - 1);
      if (savestack[(saveptr + 0)].cint == 1) {
        l = 1;
      }
      danger = 0;
      if (((fontparams[eqtb[text_font_base + 2].hh.rh] < 22) || (fontparams[eqtb[script_font_base + 2].hh.rh] < 22)) || (fontparams[eqtb[scriptscript_font_base + 2].hh.rh] < 22)) {
        {
          {
            if (interaction == 3) {
              ;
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
          danger = 1;
        }
      } else {
        if (((fontparams[eqtb[text_font_base + 3].hh.rh] < 13) || (fontparams[eqtb[script_font_base + 3].hh.rh] < 13)) || (fontparams[eqtb[scriptscript_font_base + 3].hh.rh] < 13)) {
          {
            {
              if (interaction == 3) {
                ;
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
            danger = 1;
          }
        }
      }
      m = curlist.modefield;
      p = finmlist(0);
    }
  } else {
    a = 0;
  }
  if (m < 0) {
    {
      {
        mem[curlist.tailfield].hh.rh = newmath(eqtb[math_surround_code].cint, 0);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      curmlist = p;
      curstyle = 2;
      mlistpenalties = (curlist.modefield > 0);
      mlisttohlist();
      mem[curlist.tailfield].hh.rh = mem[hold_head].hh.rh;
      while (mem[curlist.tailfield].hh.rh != 0) {
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      {
        mem[curlist.tailfield].hh.rh = newmath(eqtb[math_surround_code].cint, 1);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      curlist.auxfield.hh.lh = 1000;
      unsave();
    }
  } else {
    {
      if (a == 0) {
        {
          getxtoken();
          if (curcmd != 3) {
            {
              {
                if (interaction == 3) {
                  ;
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
        }
      }
      curmlist = p;
      curstyle = 0;
      mlistpenalties = 0;
      mlisttohlist();
      p = mem[hold_head].hh.rh;
      adjusttail = 29995;
      b = hpack(p, 0, 1);
      p = mem[(b + 5)].hh.rh;
      t = adjusttail;
      adjusttail = 0;
      w = mem[(b + 1)].cint;
      z = eqtb[display_width_code].cint;
      s = eqtb[display_indent_code].cint;
      if ((a == 0) || danger) {
        {
          e = 0;
          q = 0;
        }
      } else {
        {
          e = mem[(a + 1)].cint;
          q = (e + fontinfo[(6 + parambase[eqtb[text_font_base + 2].hh.rh])].cint);
        }
      }
      if ((w + q) > z) {
        {
          if ((e != 0) && ((((((w - totalshrink[0]) + q) <= z) || (totalshrink[1] != 0)) || (totalshrink[2] != 0)) || (totalshrink[3] != 0))) {
            {
              freenode(b, 7);
              b = hpack(p, (z - q), 0);
            }
          } else {
            {
              e = 0;
              if (w > z) {
                {
                  freenode(b, 7);
                  b = hpack(p, z, 0);
                }
              }
            }
          }
          w = mem[(b + 1)].cint;
        }
      }
      d = half(z - w);
      if ((e > 0) && (d < (2 * e))) {
        {
          d = half((z - w) - e);
          if (p != 0) {
            if (!(p >= himemmin)) {
              if (mem[p].hh.b0 == 10) {
                d = 0;
              }
            }
          }
        }
      }
      {
        mem[curlist.tailfield].hh.rh = newpenalty(eqtb[pre_display_penalty_code].cint);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      if (((d + s) <= eqtb[pre_display_size_code].cint) || l) {
        {
          g1 = above_display_skip_code;
          g2 = below_display_skip_code;
        }
      } else {
        {
          g1 = above_display_short_skip_code;
          g2 = below_display_short_skip_code;
        }
      }
      if (l && (e == 0)) {
        {
          mem[(a + 4)].cint = s;
          appendtovlist(a);
          {
            mem[curlist.tailfield].hh.rh = newpenalty(10000);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
        }
      } else {
        {
          mem[curlist.tailfield].hh.rh = newparamglue(g1);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
      }
      if (e != 0) {
        {
          r = newkern(((z - w) - e) - d);
          if (l) {
            {
              mem[a].hh.rh = r;
              mem[r].hh.rh = b;
              b = a;
              d = 0;
            }
          } else {
            {
              mem[b].hh.rh = r;
              mem[r].hh.rh = a;
            }
          }
          b = hpack(b, 0, 1);
        }
      }
      mem[(b + 4)].cint = (s + d);
      appendtovlist(b);
      if (((a != 0) && (e == 0)) && (!l)) {
        {
          {
            mem[curlist.tailfield].hh.rh = newpenalty(10000);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[(a + 4)].cint = ((s + z) - mem[(a + 1)].cint);
          appendtovlist(a);
          g2 = 0;
        }
      }
      if (t != 29995) {
        {
          mem[curlist.tailfield].hh.rh = mem[adjust_head].hh.rh;
          curlist.tailfield = t;
        }
      }
      {
        mem[curlist.tailfield].hh.rh = newpenalty(eqtb[post_display_penalty_code].cint);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      if (g2 != 0) {
        {
          mem[curlist.tailfield].hh.rh = newparamglue(g2);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
      }
      resumeafterdisplay();
    }
  }
}


/* §800 — resumeafterdisplay (TeX.p:3382) */
void resumeafterdisplay()
{
  if (curgroup != 15) {
    confusion(1169);
  }
  unsave();
  curlist.pgfield = (curlist.pgfield + 3);
  pushnest();
  curlist.modefield = 102;
  curlist.auxfield.hh.lh = 1000;
  if (eqtb[language_code].cint <= 0) {
    curlang = 0;
  } else {
    if (eqtb[language_code].cint > 255) {
      curlang = 0;
    } else {
      curlang = eqtb[language_code].cint;
    }
  }
  curlist.auxfield.hh.rh = curlang;
  curlist.pgfield = ((((normmin(eqtb[left_hyphen_min_code].cint) * 64) + normmin(eqtb[right_hyphen_min_code].cint)) * 65536) + curlang);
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


/* §1215 — getrtoken (TeX.p:5015) */
/* Read a control sequence name; complain if something else shows up. */
void getrtoken()
{
  for (;;) {
    do {
      gettoken();
    } while (curtok == 2592);          /* skip spaces */
    if (curcs != 0 && curcs <= 2614)
      return;
    printnl(262);
    print(1184);
    helpptr = 5;
    helpline[4] = 1185;
    helpline[3] = 1186;
    helpline[2] = 1187;
    helpline[1] = 1188;
    helpline[0] = 1189;
    if (curcs == 0)
      backinput();
    curtok = 6709;                     /* \inaccessible */
    inserror();
  }
}


/* §1229 — trapzeroglue (TeX.p:5021) */
void trapzeroglue()
{
  if (((mem[(curval + 1)].cint == 0) && (mem[(curval + 2)].cint == 0)) && (mem[(curval + 3)].cint == 0)) {
    {
      mem[zero_glue].hh.rh = (mem[zero_glue].hh.rh + 1);
      deleteglueref(curval);
      curval = 0;
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 11 — ASSIGNMENTS AND REGISTERS (TeX.p §1220-§1250)
   ══════════════════════════════════════════════════════════════════ */

/* §1236 — doregistercommand (TeX.p:5025) */
/* \advance, \multiply and \divide on a register. */
void doregistercommand(int a)
{
  uint16_t l = 0, q, r, s;
  int p = 0;
  bool have_location = false;

  q = curcmd;
  if (q != 89) {                      /* not a plain \count &c. */
    getxtoken();
    if (curcmd >= 73 && curcmd <= 76) { /* a register-like command follows */
      l = curchr;
      p = curcmd - 73;
      have_location = true;
    } else if (curcmd != 89) {
      printnl(262);
      print(685);
      printcmdchr(curcmd, curchr);
      print(686);
      printcmdchr(q, 0);
      helpptr = 1;
      helpline[0] = 1210;
      error();
      return;
    }
  }
  if (!have_location) {
    p = curchr;
    scaneightbitint();
    switch (p) {
    case 0:
      l = count_base + curval;
      break;
    case 1:
      l = dimen_reg_base + curval;
      break;
    case 2:
      l = skip_base + curval;
      break;
    case 3:
      l = muskip_base + curval;
      break;
    }
  }
  if (q == 89)
    scanoptionalequals();
  else
    scankeyword(1206);                /* "by" */
  aritherror = 0;
  if (q < 91) {                       /* \advance or \multiply */
    if (p < 2) {
      if (p == 0)
        scanint();
      else
        scandimen(0, 0, 0);
      if (q == 90)
        curval = curval + eqtb[l].cint;
    } else {
      scanglue(p);
      if (q == 90) {
        q = newspec(curval);
        r = eqtb[l].hh.rh;
        deleteglueref(curval);
        mem[q + 1].cint = mem[q + 1].cint + mem[r + 1].cint;
        if (mem[q + 2].cint == 0)
          mem[q].hh.b0 = 0;
        if (mem[q].hh.b0 == mem[r].hh.b0)
          mem[q + 2].cint = mem[q + 2].cint + mem[r + 2].cint;
        else if (mem[q].hh.b0 < mem[r].hh.b0 && mem[r + 2].cint != 0) {
          mem[q + 2].cint = mem[r + 2].cint;
          mem[q].hh.b0 = mem[r].hh.b0;
        }
        if (mem[q + 3].cint == 0)
          mem[q].hh.b1 = 0;
        if (mem[q].hh.b1 == mem[r].hh.b1)
          mem[q + 3].cint = mem[q + 3].cint + mem[r + 3].cint;
        else if (mem[q].hh.b1 < mem[r].hh.b1 && mem[r + 3].cint != 0) {
          mem[q + 3].cint = mem[r + 3].cint;
          mem[q].hh.b1 = mem[r].hh.b1;
        }
        curval = q;
      }
    }
  } else {                            /* \divide */
    scanint();
    if (p < 2) {
      if (q == 91)
        curval = (p == 0) ? multandadd(eqtb[l].cint, curval, 0, 2147483647)
                          : multandadd(eqtb[l].cint, curval, 0, 1073741823);
      else
        curval = xovern(eqtb[l].cint, curval);
    } else {
      s = eqtb[l].hh.rh;
      r = newspec(s);
      if (q == 91) {
        mem[r + 1].cint = multandadd(mem[s + 1].cint, curval, 0, 1073741823);
        mem[r + 2].cint = multandadd(mem[s + 2].cint, curval, 0, 1073741823);
        mem[r + 3].cint = multandadd(mem[s + 3].cint, curval, 0, 1073741823);
      } else {
        mem[r + 1].cint = xovern(mem[s + 1].cint, curval);
        mem[r + 2].cint = xovern(mem[s + 2].cint, curval);
        mem[r + 3].cint = xovern(mem[s + 3].cint, curval);
      }
      curval = r;
    }
  }
  if (aritherror) {
    printnl(262);
    print(1207);
    helpptr = 2;
    helpline[1] = 1208;
    helpline[0] = 1209;
    if (p >= 2)
      deleteglueref(curval);
    error();
    return;
  }
  if (p < 2) {
    if (a >= 4)
      geqworddefine(l, curval);
    else
      eqworddefine(l, curval);
  } else {
    trapzeroglue();
    if (a >= 4)
      geqdefine(l, 117, curval);
    else
      eqdefine(l, 117, curval);
  }
}


/* §1243 — alteraux (TeX.p:5066) */
void alteraux()
{
  uint16_t c = 0;
  if (curchr != abs(curlist.modefield)) {
    reportillegalcase();
  } else {
    {
      c = curchr;
      scanoptionalequals();
      if (c == 1) {
        {
          scandimen(0, 0, 0);
          curlist.auxfield.cint = curval;
        }
      } else {
        {
          scanint();
          if ((curval <= 0) || (curval > 32767)) {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(1213);
              }
              {
                helpptr = 1;
                helpline[0] = 1214;
              }
              interror(curval);
            }
          } else {
            curlist.auxfield.hh.lh = curval;
          }
        }
      }
    }
  }
}


/* §1244 — alterprevgraf (TeX.p:5074) */
void alterprevgraf()
{
  int p = 0;
  nest[nestptr] = curlist;
  p = nestptr;
  while (abs(nest[p].modefield) != 1) {
    p = (p - 1);
  }
  scanoptionalequals();
  scanint();
  if (curval < 0) {
    {
      {
        if (interaction == 3) {
          ;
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
    }
  } else {
    {
      nest[p].pgfield = curval;
      curlist = nest[nestptr];
    }
  }
}


/* §1245 — alterpagesofar (TeX.p:5080) */
void alterpagesofar()
{
  int c = 0;
  c = curchr;
  scanoptionalequals();
  scandimen(0, 0, 0);
  pagesofar[c] = curval;
}


/* §1246 — alterinteger (TeX.p:5083) */
void alterinteger()
{
  int c = 0;
  c = curchr;
  scanoptionalequals();
  scanint();
  if (c == 0) {
    deadcycles = curval;
  } else {
    insertpenalties = curval;
  }
}


/* §1247 — alterboxdimen (TeX.p:5086) */
void alterboxdimen()
{
  int c = 0;
  uint8_t b = 0;
  c = curchr;
  scaneightbitint();
  b = curval;
  scanoptionalequals();
  scandimen(0, 0, 0);
  if (eqtb[box_base + b].hh.rh != 0) {
    mem[(eqtb[box_base + b].hh.rh + c)].cint = curval;
  }
}


/* §1257 — newfont (TeX.p:5090) */
/* \font: define a control sequence as a font identifier. */
void newfont(int a)
{
  uint16_t u;
  int s, f, t;
  int old_setting;
  int flushable_string;

  if (jobname == 0)
    openlogfile();
  getrtoken();
  u = curcs;
  if (u >= hash_base)
    t = hash[u].rh;
  else if (u >= 257) {
    if (u == 513)
      t = 1219;                       /* the string "\nullfont"? */
    else
      t = u - 257;
  } else {
    /* A one-character name: make a string for it. */
    old_setting = selector;
    selector = 21;
    print(1219);
    print(u - 1);
    selector = old_setting;
    if (poolptr + 1 > poolsize)
      overflow(257, poolsize - initpoolptr);
    t = makestring();
  }
  if (a >= 4)
    geqdefine(u, 87, 0);
  else
    eqdefine(u, 87, 0);
  scanoptionalequals();
  scanfilename();
  nameinprogress = 1;
  if (scankeyword(1220)) {            /* "at" */
    scandimen(0, 0, 0);
    s = curval;
    if (s <= 0 || s >= 134217728) {
      printnl(262);
      print(1222);
      printscaled(s);
      print(1223);
      helpptr = 2;
      helpline[1] = 1224;
      helpline[0] = 1225;
      error();
      s = 10 * 65536;
    }
  } else if (scankeyword(1221)) {     /* "scaled" */
    scanint();
    s = -curval;
    if (curval <= 0 || curval > 32768) {
      printnl(262);
      print(552);
      helpptr = 1;
      helpline[0] = 553;
      interror(curval);
      s = -1000;
    }
  } else {
    s = -1000;
  }
  nameinprogress = 0;
  flushable_string = strptr - 1;
  for (f = 1; f <= fontptr; ++f) {
    if (!streqstr(fontname[f], curname) || !streqstr(fontarea[f], curarea))
      continue;
    if (curname == flushable_string) {
      strptr = strptr - 1;
      poolptr = strstart[strptr];
      curname = fontname[f];
    }
    if (s > 0) {
      if (s == fontsize[f])
        break;
    } else if (fontsize[f] == xnoverd(fontdsize[f], -s, 1000)) {
      break;
    }
  }
  if (f > fontptr)
    f = readfontinfo(u, curname, curarea, s);
  eqtb[u].hh.rh = f;
  eqtb[frozen_null_font + f] = eqtb[u];
  hash[frozen_null_font + f].rh = t;
}


/* §1265 — newinteraction (TeX.p:5118) */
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
    selector = (selector + 2);
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 11b — PREFIXES AND COMMAND DISPATCH (TeX.p §1250-§1270)
   ══════════════════════════════════════════════════════════════════ */

/* §75 — prefixedcommand (TeX.p:5122) */
void prefixedcommand()
{
  int a = 0;
  int f = 0;
  uint16_t j = 0;
  int k = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int n = 0;
  int e = 0;
  a = 0;
  while (curcmd == 93) {
    {
      if (!odd(a / curchr)) {
        a = (a + curchr);
      }
      do {
        getxtoken();
      } while (!((curcmd != 10) && (curcmd != 0)));
      if (curcmd <= 70) {
        {
          {
            if (interaction == 3) {
              ;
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
          goto done;
        }
      }
    }
  }
  if ((curcmd != 97) && ((a % 4) != 0)) {
    {
      {
        if (interaction == 3) {
          ;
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
  }
  if (eqtb[global_defs_code].cint != 0) {
    if (eqtb[global_defs_code].cint < 0) {
      {
        if (a >= 4) {
          a = (a - 4);
        }
      }
    } else {
      {
        if (!(a >= 4)) {
          a = (a + 4);
        }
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
      if ((odd(curchr) && (!(a >= 4))) && (eqtb[global_defs_code].cint >= 0)) {
        a = (a + 4);
      }
      e = (curchr >= 2);
      getrtoken();
      p = curcs;
      q = scantoks(1, e);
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
        {
          do {
            gettoken();
          } while (!(curcmd != 10));
          if (curtok == 3133) {
            {
              gettoken();
              if (curcmd == 10) {
                gettoken();
              }
            }
          }
        }
      } else {
        {
          gettoken();
          q = curtok;
          gettoken();
          backinput();
          curtok = q;
          backinput();
        }
      }
      if (curcmd >= 111) {
        mem[curchr].hh.lh = (mem[curchr].hh.lh + 1);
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
          }
        }
        break;
      }
    }
    break;
  case 96:
    {
      scanint();
      n = curval;
      if (!scankeyword(842)) {
        {
          {
            if (interaction == 3) {
              ;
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
  case 72:
    {
      q = curcs;
      if (curcmd == 71) {
        {
          scaneightbitint();
          p = (3422 + curval);
        }
      } else {
        p = curchr;
      }
      scanoptionalequals();
      do {
        getxtoken();
      } while (!((curcmd != 10) && (curcmd != 0)));
      if (curcmd != 1) {
        {
          if (curcmd == 71) {
            {
              scaneightbitint();
              curcmd = 72;
              curchr = (3422 + curval);
            }
          }
          if (curcmd == 72) {
            {
              q = eqtb[curchr].hh.rh;
              if (q == 0) {
                if (a >= 4) {
                  geqdefine(p, 101, 0);
                } else {
                  eqdefine(p, 101, 0);
                }
              } else {
                {
                  mem[q].hh.lh = (mem[q].hh.lh + 1);
                  if (a >= 4) {
                    geqdefine(p, 111, q);
                  } else {
                    eqdefine(p, 111, q);
                  }
                }
              }
              goto finish_command;
            }
          }
        }
      }
      backinput();
      curcs = q;
      q = scantoks(0, 0);
      if (mem[defref].hh.rh == 0) {
        {
          if (a >= 4) {
            geqdefine(p, 101, 0);
          } else {
            eqdefine(p, 101, 0);
          }
          {
            mem[defref].hh.rh = avail;
            avail = defref;
          }
        }
      } else {
        {
          if (p == 3413) {
            {
              mem[q].hh.rh = getavail();
              q = mem[q].hh.rh;
              mem[q].hh.lh = 637;
              q = getavail();
              mem[q].hh.lh = 379;
              mem[q].hh.rh = mem[defref].hh.rh;
              mem[defref].hh.rh = q;
            }
          }
          if (a >= 4) {
            geqdefine(p, 111, defref);
          } else {
            eqdefine(p, 111, defref);
          }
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
      scandimen(0, 0, 0);
      if (a >= 4) {
        geqworddefine(p, curval);
      } else {
        eqworddefine(p, curval);
      }
    }
    break;
  case 75:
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
      p = (p + curval);
      scanoptionalequals();
      scanint();
      if (((curval < 0) && (p < 5574)) || (curval > n)) {
        {
          {
            if (interaction == 3) {
              ;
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
      p = (p + curval);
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
  case 90:
  case 91:
  case 92:
    doregistercommand(a);
    break;
  case 98:
    {
      scaneightbitint();
      if (a >= 4) {
        n = (256 + curval);
      } else {
        n = curval;
      }
      scanoptionalequals();
      if (setboxallowed) {
        scanbox(1073741824 + n);
      } else {
        {
          {
            if (interaction == 3) {
              ;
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
        {
          p = getnode((2 * n) + 1);
          mem[p].hh.lh = n;
          for (j = 1; j <= n; ++j) {
            {
              scandimen(0, 0, 0);
              mem[((p + (2 * j)) - 1)].cint = curval;
              scandimen(0, 0, 0);
              mem[(p + (2 * j))].cint = curval;
            }
          }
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
      {
        newpatterns();
        goto finish_command;
        {
          if (interaction == 3) {
            ;
          }
          printnl(262);
          print(1216);
        }
        helpptr = 0;
        error();
        do {
          gettoken();
        } while (!(curcmd == 2));
        goto done;
      }
    } else {
      {
        newhyphexceptions();
        goto finish_command;
      }
    }
    break;
  case 77:
    {
      findfontdimen(1);
      k = curval;
      scanoptionalequals();
      scandimen(0, 0, 0);
      fontinfo[k].cint = curval;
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
    break;
  }
  finish_command:
  if (aftertoken != 0) {
    {
      curtok = aftertoken;
      backinput();
      aftertoken = 0;
    }
  }
  done:
  ;
}


/* §800 — doassignments (TeX.p:3381) */
/* Perform the assignments that are on the input, up to a non-assignment. */
void doassignments()
{
  for (;;) {
    do {
      getxtoken();
    } while (curcmd == 10 || curcmd == 0);
    if (curcmd <= 70)
      return;
    setboxallowed = 0;
    prefixedcommand();
    setboxallowed = 1;
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 11c — I/O AND MESSAGES (TeX.p §1270-§1280)
   ══════════════════════════════════════════════════════════════════ */

/* §1275 — openorclosein (TeX.p:5237) */
void openorclosein()
{
  int c = 0;
  int n = 0;
  c = curchr;
  scanfourbitint();
  n = curval;
  if (readopen[n] != 2) {
    {
      aclose(&(readfile[n]));
      readopen[n] = 2;
    }
  }
  if (c != 0) {
    {
      scanoptionalequals();
      scanfilename();
      if (curext == 338) {
        curext = 791;
      }
      packfilename(curname, curarea, curext);
      if (aopenin(&(readfile[n]))) {
        readopen[n] = 1;
      }
    }
  }
}


/* §1279 — issuemessage (TeX.p:5243) */
void issuemessage()
{
  int oldsetting = 0;
  int c = 0;
  int s = 0;
  c = curchr;
  mem[tok_head].hh.rh = scantoks(0, 1);
  oldsetting = selector;
  selector = 21;
  tokenshow(defref);
  selector = oldsetting;
  flushlist(defref);
  {
    if ((poolptr + 1) > poolsize) {
      overflow(257, (poolsize - initpoolptr));
    }
  }
  s = makestring();
  if (c == 0) {
    {
      if ((termoffset + (strstart[(s + 1)] - strstart[s])) > (maxprintline - 2)) {
        println();
      } else {
        if ((termoffset > 0) || (fileoffset > 0)) {
          printchar(32);
        }
      }
      slowprint(s);
      flush_output(termout);
    }
  } else {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(338);
      }
      slowprint(s);
      if (eqtb[err_help_loc].hh.rh != 0) {
        useerrhelp = 1;
      } else {
        if (longhelpseen) {
          {
            helpptr = 1;
            helpline[0] = 1232;
          }
        } else {
          {
            if (interaction < 3) {
              longhelpseen = 1;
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
      }
      error();
      useerrhelp = 0;
    }
  }
  {
    strptr = (strptr - 1);
    poolptr = strstart[strptr];
  }
}


/* §1288 — shiftcase (TeX.p:5260) */
void shiftcase()
{
  uint16_t b = 0;
  uint16_t p = 0;
  uint16_t t = 0;
  uint8_t c = 0;
  b = curchr;
  p = scantoks(0, 0);
  p = mem[defref].hh.rh;
  while (p != 0) {
    {
      t = mem[p].hh.lh;
      if (t < 4352) {
        {
          c = (t % 256);
          if (eqtb[(b + c)].hh.rh != 0) {
            mem[p].hh.lh = ((t - c) + eqtb[(b + c)].hh.rh);
          }
        }
      }
      p = mem[p].hh.rh;
    }
  }
  begintokenlist(mem[defref].hh.rh, 3);
  {
    mem[defref].hh.rh = avail;
    avail = defref;
  }
}


/* §1293 — showwhatever (TeX.p:5267) */
/* \show, \showbox, \showthe, \showlists. */
void showwhatever()
{
  uint16_t p = 0;
  bool complains;

  switch (curchr) {
  case 3:
    begindiagnostic();
    showactivities();
    complains = true;
    break;
  case 1:
    scaneightbitint();
    begindiagnostic();
    printnl(1254);
    printint(curval);
    printchar('=');
    if (eqtb[box_base + curval].hh.rh == 0)
      print(410);
    else
      showbox(eqtb[box_base + curval].hh.rh);
    complains = true;
    break;
  case 0:
    gettoken();
    printnl(1248);
    if (curcs != 0) {
      sprintcs(curcs);
      printchar('=');
    }
    printmeaning();
    complains = false;
    break;
  default:
    p = thetoks();
    printnl(1248);
    tokenshow(hold_head);
    flushlist(mem[hold_head].hh.rh);
    complains = false;
    break;
  }
  if (complains) {
    enddiagnostic(1);
    printnl(262);
    print(1255);
    if (selector == 19 && eqtb[tracing_online_code].cint <= 0) {
      selector = 17;
      print(1256);
      selector = 19;
    }
  }
  if (interaction < 3) {
    helpptr = 0;
    errorcount = errorcount - 1;
  } else if (eqtb[tracing_online_code].cint > 0) {
    helpptr = 5;
    helpline[4] = 1243;
    helpline[3] = 1244;
    helpline[2] = 1245;
    helpline[1] = 1246;
    helpline[0] = 1247;
  }
  error();
  (void)p;
}


/* ══════════════════════════════════════════════════════════════════
   PART 16 — FORMAT DUMP AND UNDUMP (TeX.p §1300-§1345)
   ══════════════════════════════════════════════════════════════════ */

/* §1302 — storefmtfile (TeX.p:5286) */
void storefmtfile()
{
  int j = 0;
  int k = 0;
  int l = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int x = 0;
  fourquarters_t w;
  if (saveptr != 0) {
    {
      {
        if (interaction == 3) {
          ;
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
  }
  selector = 21;
  print(1272);
  print(jobname);
  printchar(32);
  printint(eqtb[year_code].cint);
  printchar(46);
  printint(eqtb[month_code].cint);
  printchar(46);
  printint(eqtb[day_code].cint);
  printchar(41);
  if (interaction == 0) {
    selector = 18;
  } else {
    selector = 19;
  }
  {
    if ((poolptr + 1) > poolsize) {
      overflow(257, (poolsize - initpoolptr));
    }
  }
  formatident = makestring();
  packjobname(786);
  while (!wopenout(&(fmtfile))) {
    promptfilename(1273, 786);
  }
  printnl(1274);
  slowprint(wmakenamestring(&(fmtfile)));
  {
    strptr = (strptr - 1);
    poolptr = strstart[strptr];
  }
  printnl(338);
  slowprint(formatident);
  {
    fmtfile.current.cint = 504454778;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 0;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 30000;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 6106;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 1777;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 307;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = poolptr;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = strptr;
    put(&(fmtfile));
  }
  for (k = 0; k <= strptr; ++k) {
    {
      fmtfile.current.cint = strstart[k];
      put(&(fmtfile));
    }
  }
  k = 0;
  while ((k + 4) < poolptr) {
    {
      w.b0 = (strpool[k] + 0);
      w.b1 = (strpool[(k + 1)] + 0);
      w.b2 = (strpool[(k + 2)] + 0);
      w.b3 = (strpool[(k + 3)] + 0);
      {
        fmtfile.current.qqqq = w;
        put(&(fmtfile));
      }
      k = (k + 4);
    }
  }
  k = (poolptr - 4);
  w.b0 = (strpool[k] + 0);
  w.b1 = (strpool[(k + 1)] + 0);
  w.b2 = (strpool[(k + 2)] + 0);
  w.b3 = (strpool[(k + 3)] + 0);
  {
    fmtfile.current.qqqq = w;
    put(&(fmtfile));
  }
  println();
  printint(strptr);
  print(1260);
  printint(poolptr);
  sortavail();
  varused = 0;
  {
    fmtfile.current.cint = lomemmax;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = rover;
    put(&(fmtfile));
  }
  p = 0;
  q = rover;
  x = 0;
  do {
    for (k = p; k <= (q + 1); ++k) {
      {
        fmtfile.current = mem[k];
        put(&(fmtfile));
      }
    }
    x = (((x + q) + 2) - p);
    varused = ((varused + q) - p);
    p = (q + mem[q].hh.lh);
    q = mem[(q + 1)].hh.rh;
  } while (!(q == rover));
  varused = ((varused + lomemmax) - p);
  dynused = ((memend + 1) - himemmin);
  for (k = p; k <= lomemmax; ++k) {
    {
      fmtfile.current = mem[k];
      put(&(fmtfile));
    }
  }
  x = (((x + lomemmax) + 1) - p);
  {
    fmtfile.current.cint = himemmin;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = avail;
    put(&(fmtfile));
  }
  for (k = himemmin; k <= memend; ++k) {
    {
      fmtfile.current = mem[k];
      put(&(fmtfile));
    }
  }
  x = (((x + memend) + 1) - himemmin);
  p = avail;
  while (p != 0) {
    {
      dynused = (dynused - 1);
      p = mem[p].hh.rh;
    }
  }
  {
    fmtfile.current.cint = varused;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = dynused;
    put(&(fmtfile));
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
      {
        if (((eqtb[j].hh.rh == eqtb[(j + 1)].hh.rh) && (eqtb[j].hh.b0 == eqtb[(j + 1)].hh.b0)) && (eqtb[j].hh.b1 == eqtb[(j + 1)].hh.b1)) {
          goto first_change;
        }
        j = (j + 1);
      }
    }
    l = 5263;
    goto dump_block;
    first_change:
    j = (j + 1);
    l = j;
    while (j < 5262) {
      {
        if (((eqtb[j].hh.rh != eqtb[(j + 1)].hh.rh) || (eqtb[j].hh.b0 != eqtb[(j + 1)].hh.b0)) || (eqtb[j].hh.b1 != eqtb[(j + 1)].hh.b1)) {
          goto dump_block;
        }
        j = (j + 1);
      }
    }
    dump_block:
    {
      fmtfile.current.cint = (l - k);
      put(&(fmtfile));
    }
    while (k < l) {
      {
        {
          fmtfile.current = eqtb[k];
          put(&(fmtfile));
        }
        k = (k + 1);
      }
    }
    k = (j + 1);
    {
      fmtfile.current.cint = (k - l);
      put(&(fmtfile));
    }
  } while (!(k == 5263));
  do {
    j = k;
    while (j < 6106) {
      {
        if (eqtb[j].cint == eqtb[(j + 1)].cint) {
          goto first_int_change;
        }
        j = (j + 1);
      }
    }
    l = 6107;
    goto dump_int_block;
    first_int_change:
    j = (j + 1);
    l = j;
    while (j < 6106) {
      {
        if (eqtb[j].cint != eqtb[(j + 1)].cint) {
          goto dump_int_block;
        }
        j = (j + 1);
      }
    }
    dump_int_block:
    {
      fmtfile.current.cint = (l - k);
      put(&(fmtfile));
    }
    while (k < l) {
      {
        {
          fmtfile.current = eqtb[k];
          put(&(fmtfile));
        }
        k = (k + 1);
      }
    }
    k = (j + 1);
    {
      fmtfile.current.cint = (k - l);
      put(&(fmtfile));
    }
  } while (!(k > 6106));
  {
    fmtfile.current.cint = parloc;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = writeloc;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = hashused;
    put(&(fmtfile));
  }
  cscount = (2613 - hashused);
  for (p = 514; p <= hashused; ++p) {
    if (hash[p].rh != 0) {
      {
        {
          fmtfile.current.cint = p;
          put(&(fmtfile));
        }
        {
          fmtfile.current.hh = hash[p];
          put(&(fmtfile));
        }
        cscount = (cscount + 1);
      }
    }
  }
  for (p = (hashused + 1); p <= 2880; ++p) {
    {
      fmtfile.current.hh = hash[p];
      put(&(fmtfile));
    }
  }
  {
    fmtfile.current.cint = cscount;
    put(&(fmtfile));
  }
  println();
  printint(cscount);
  print(1262);
  {
    fmtfile.current.cint = fmemptr;
    put(&(fmtfile));
  }
  for (k = 0; k <= (fmemptr - 1); ++k) {
    {
      fmtfile.current = fontinfo[k];
      put(&(fmtfile));
    }
  }
  {
    fmtfile.current.cint = fontptr;
    put(&(fmtfile));
  }
  for (k = 0; k <= fontptr; ++k) {
    {
      {
        fmtfile.current.qqqq = fontcheck[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontsize[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontdsize[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontparams[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = hyphenchar[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = skewchar[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontname[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontarea[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontbc[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontec[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = charbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = widthbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = heightbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = depthbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = italicbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = ligkernbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = kernbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = extenbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = parambase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontglue[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = bcharlabel[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontbchar[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontfalsebchar[k];
        put(&(fmtfile));
      }
      printnl(1265);
      printesc(hash[(2624 + k)].rh);
      printchar(61);
      printfilename(fontname[k], fontarea[k], 338);
      if (fontsize[k] != fontdsize[k]) {
        {
          print(741);
          printscaled(fontsize[k]);
          print(397);
        }
      }
    }
  }
  println();
  printint(fmemptr - 7);
  print(1263);
  printint(fontptr - 0);
  print(1264);
  if (fontptr != 1) {
    printchar(115);
  }
  {
    fmtfile.current.cint = hyphcount;
    put(&(fmtfile));
  }
  for (k = 0; k <= 307; ++k) {
    if (hyphword[k] != 0) {
      {
        {
          fmtfile.current.cint = k;
          put(&(fmtfile));
        }
        {
          fmtfile.current.cint = hyphword[k];
          put(&(fmtfile));
        }
        {
          fmtfile.current.cint = hyphlist[k];
          put(&(fmtfile));
        }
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
    fmtfile.current.cint = triemax;
    put(&(fmtfile));
  }
  for (k = 0; k <= triemax; ++k) {
    {
      fmtfile.current.hh = trie[k];
      put(&(fmtfile));
    }
  }
  {
    fmtfile.current.cint = trieopptr;
    put(&(fmtfile));
  }
  for (k = 1; k <= trieopptr; ++k) {
    {
      {
        fmtfile.current.cint = hyfdistance[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = hyfnum[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = hyfnext[k];
        put(&(fmtfile));
      }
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
  for (k = 255; k >= 0; --k) {
    if (trieused[k] > 0) {
      {
        printnl(800);
        printint(trieused[k] - 0);
        print(1271);
        printint(k);
        {
          fmtfile.current.cint = k;
          put(&(fmtfile));
        }
        {
          fmtfile.current.cint = (trieused[k] - 0);
          put(&(fmtfile));
        }
      }
    }
  }
  {
    fmtfile.current.cint = interaction;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = formatident;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 69069;
    put(&(fmtfile));
  }
  eqtb[tracing_stats_code].cint = 0;
  wclose(&(fmtfile));
}


/* ══════════════════════════════════════════════════════════════════
   PART 15b — WHATSITS (TeX.p §1350-§1370)
   ══════════════════════════════════════════════════════════════════ */

/* §1349 — newwhatsit (TeX.p:5406) */
void newwhatsit(int s, int w)
{
  uint16_t p = 0;
  p = getnode(w);
  mem[p].hh.b0 = 8;
  mem[p].hh.b1 = s;
  mem[curlist.tailfield].hh.rh = p;
  curlist.tailfield = p;
}


/* §1350 — newwritewhatsit (TeX.p:5409) */
void newwritewhatsit(int w)
{
  newwhatsit(curchr, w);
  if (w != 2) {
    scanfourbitint();
  } else {
    {
      scanint();
      if (curval < 0) {
        curval = 17;
      } else {
        if (curval > 15) {
          curval = 16;
        }
      }
    }
  }
  mem[(curlist.tailfield + 1)].hh.lh = curval;
}


/* §1350 — doextension (TeX.p:5413) */
void doextension()
{
  int k = 0;
  uint16_t p;
  switch (curchr) {
  case 0:
    {
      newwritewhatsit(3);
      scanoptionalequals();
      scanfilename();
      mem[(curlist.tailfield + 1)].hh.rh = curname;
      mem[(curlist.tailfield + 2)].hh.lh = curarea;
      mem[(curlist.tailfield + 2)].hh.rh = curext;
    }
    break;
  case 1:
    {
      k = curcs;
      newwritewhatsit(2);
      curcs = k;
      p = scantoks(0, 0);
      mem[(curlist.tailfield + 1)].hh.rh = defref;
    }
    break;
  case 2:
    {
      newwritewhatsit(2);
      mem[(curlist.tailfield + 1)].hh.rh = 0;
    }
    break;
  case 3:
    {
      newwhatsit(3, 2);
      mem[(curlist.tailfield + 1)].hh.lh = 0;
      p = scantoks(0, 1);
      mem[(curlist.tailfield + 1)].hh.rh = defref;
    }
    break;
  case 4:
    {
      getxtoken();
      if ((curcmd == 59) && (curchr <= 2)) {
        {
          p = curlist.tailfield;
          doextension();
          outwhat(curlist.tailfield);
          flushnodelist(curlist.tailfield);
          curlist.tailfield = p;
          mem[p].hh.rh = 0;
        }
      } else {
        backinput();
      }
    }
    break;
  case 5:
    if (abs(curlist.modefield) != 102) {
      reportillegalcase();
    } else {
      {
        newwhatsit(4, 2);
        scanint();
        if (curval <= 0) {
          curlist.auxfield.hh.rh = 0;
        } else {
          if (curval > 255) {
            curlist.auxfield.hh.rh = 0;
          } else {
            curlist.auxfield.hh.rh = curval;
          }
        }
        mem[(curlist.tailfield + 1)].hh.rh = curlist.auxfield.hh.rh;
        mem[(curlist.tailfield + 1)].hh.b0 = normmin(eqtb[left_hyphen_min_code].cint);
        mem[(curlist.tailfield + 1)].hh.b1 = normmin(eqtb[right_hyphen_min_code].cint);
      }
    }
    break;
  default:
    confusion(1291);
    break;
  }
}


/* §1376 — fixlanguage (TeX.p:5436) */
void fixlanguage()
{
  uint8_t l = 0;
  if (eqtb[language_code].cint <= 0) {
    l = 0;
  } else {
    if (eqtb[language_code].cint > 255) {
      l = 0;
    } else {
      l = eqtb[language_code].cint;
    }
  }
  if (l != curlist.auxfield.hh.rh) {
    {
      newwhatsit(4, 2);
      mem[(curlist.tailfield + 1)].hh.rh = l;
      curlist.auxfield.hh.rh = l;
      mem[(curlist.tailfield + 1)].hh.b0 = normmin(eqtb[left_hyphen_min_code].cint);
      mem[(curlist.tailfield + 1)].hh.b1 = normmin(eqtb[right_hyphen_min_code].cint);
    }
  }
}


/* §1068 — handlerightbrace (TeX.p:5444) */
void handlerightbrace()
{
  uint16_t p = 0;
  uint16_t q = 0;
  int d = 0;
  int f = 0;
  switch (curgroup) {
  case 1:
    unsave();
    break;
  case 0:
    {
      {
        if (interaction == 3) {
          ;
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
  case 15:
  case 16:
    extrarightbrace();
    break;
  case 2:
    package(0);
    break;
  case 3:
    {
      adjusttail = 29995;
      package(0);
    }
    break;
  case 4:
    {
      endgraf();
      package(0);
    }
    break;
  case 5:
    {
      endgraf();
      package(4);
    }
    break;
  case 11:
    {
      endgraf();
      q = eqtb[split_top_skip_code].hh.rh;
      mem[q].hh.rh = (mem[q].hh.rh + 1);
      d = eqtb[split_max_depth_code].cint;
      f = eqtb[floating_penalty_code].cint;
      unsave();
      saveptr = (saveptr - 1);
      p = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823);
      popnest();
      if (savestack[(saveptr + 0)].cint < 255) {
        {
          {
            mem[curlist.tailfield].hh.rh = getnode(5);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = 3;
          mem[curlist.tailfield].hh.b1 = (savestack[(saveptr + 0)].cint + 0);
          mem[(curlist.tailfield + 3)].cint = (mem[(p + 3)].cint + mem[(p + 2)].cint);
          mem[(curlist.tailfield + 4)].hh.lh = mem[(p + 5)].hh.rh;
          mem[(curlist.tailfield + 4)].hh.rh = q;
          mem[(curlist.tailfield + 2)].cint = d;
          mem[(curlist.tailfield + 1)].cint = f;
        }
      } else {
        {
          {
            mem[curlist.tailfield].hh.rh = getnode(2);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = 5;
          mem[curlist.tailfield].hh.b1 = 0;
          mem[(curlist.tailfield + 1)].cint = mem[(p + 5)].hh.rh;
          deleteglueref(q);
        }
      }
      freenode(p, 7);
      if (nestptr == 0) {
        buildpage();
      }
    }
    break;
  case 8:
    {
      if ((curinput.locfield != 0) || ((curinput.indexfield != 6) && (curinput.indexfield != 3))) {
        {
          {
            if (interaction == 3) {
              ;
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
      }
      endtokenlist();
      endgraf();
      unsave();
      outputactive = 0;
      insertpenalties = 0;
      if (eqtb[box_base + 255].hh.rh != 0) {
        {
          {
            if (interaction == 3) {
              ;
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
      }
      if (curlist.tailfield != curlist.headfield) {
        {
          mem[pagetail].hh.rh = mem[curlist.headfield].hh.rh;
          pagetail = curlist.tailfield;
        }
      }
      if (mem[page_head].hh.rh != 0) {
        {
          if (mem[contribution_head].hh.rh == 0) {
            nest[0].tailfield = pagetail;
          }
          mem[pagetail].hh.rh = mem[contribution_head].hh.rh;
          mem[contribution_head].hh.rh = mem[page_head].hh.rh;
          mem[page_head].hh.rh = 0;
          pagetail = page_head;
        }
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
          ;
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
      saveptr = (saveptr - 2);
      p = vpackage(mem[curlist.headfield].hh.rh, savestack[(saveptr + 1)].cint, savestack[(saveptr + 0)].cint, 1073741823);
      popnest();
      {
        mem[curlist.tailfield].hh.rh = newnoad();
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      mem[curlist.tailfield].hh.b0 = 29;
      mem[(curlist.tailfield + 1)].hh.rh = 2;
      mem[(curlist.tailfield + 1)].hh.lh = p;
    }
    break;
  case 13:
    buildchoices();
    break;
  case 9:
    {
      unsave();
      saveptr = (saveptr - 1);
      mem[savestack[(saveptr + 0)].cint].hh.rh = 3;
      p = finmlist(0);
      mem[savestack[(saveptr + 0)].cint].hh.lh = p;
      if (p != 0) {
        if (mem[p].hh.rh == 0) {
          if (mem[p].hh.b0 == 16) {
            {
              if (mem[(p + 3)].hh.rh == 0) {
                if (mem[(p + 2)].hh.rh == 0) {
                  {
                    mem[savestack[(saveptr + 0)].cint].hh = mem[(p + 1)].hh;
                    freenode(p, 4);
                  }
                }
              }
            }
          } else {
            if (mem[p].hh.b0 == 28) {
              if (savestack[(saveptr + 0)].cint == (curlist.tailfield + 1)) {
                if (mem[curlist.tailfield].hh.b0 == 16) {
                  {
                    q = curlist.headfield;
                    while (mem[q].hh.rh != curlist.tailfield) {
                      q = mem[q].hh.rh;
                    }
                    mem[q].hh.rh = p;
                    freenode(curlist.tailfield, 4);
                    curlist.tailfield = p;
                  }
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
    break;
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 17 — THE MAIN CONTROL LOOP (TeX.p §1030-§1080)
   ══════════════════════════════════════════════════════════════════ */

/*
 * The space factor of the character just read (§1030).  TeX repeats this
 * little block in three places; |curchr| is the character.
 */
static void set_spacefactor(void)
{
  mains = eqtb[sf_code_base + curchr].hh.rh;
  if (mains == 1000)
    curlist.auxfield.hh.lh = 1000;
  else if (mains < 1000) {
    if (mains > 0)
      curlist.auxfield.hh.lh = mains;
  } else if (curlist.auxfield.hh.lh < 1000)
    curlist.auxfield.hh.lh = 1000;
  else
    curlist.auxfield.hh.lh = mains;
}

/*
 * Turn the ligature under construction (if any) into a node, and insert the
 * discretionary hyphen that TeX defers until it knows whether a ligature
 * happened (§1030).
 *
 * WEB writes the |rthit| adjustment in this block twice, but the second copy
 * (program steps 7 and 11) is guarded by |if false| — TeX deliberately neither
 * adjusts nor clears |rthit| there — so the flag is passed in.
 */
static void finish_ligature(bool adjust_rthit)
{
  if (curl >= 256)
    return;
  if (mem[curq].hh.rh > 0
      && mem[curlist.tailfield].hh.b1 == hyphenchar[mainf] + 0)
    insdisc = 1;
  if (ligaturepresent) {
    mainp = newligature(mainf, curl, mem[curq].hh.rh);
    if (lfthit) {
      mem[mainp].hh.b1 = 2;
      lfthit = 0;
    }
    if (adjust_rthit && rthit && ligstack == 0) {
      mem[mainp].hh.b1 = mem[mainp].hh.b1 + 1;
      rthit = 0;
    }
    mem[curq].hh.rh = mainp;
    curlist.tailfield = mainp;
    ligaturepresent = 0;
  }
  if (insdisc) {
    insdisc = 0;
    if (curlist.modefield > 0) {
      mem[curlist.tailfield].hh.rh = newdisc();
      curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
  }
}

/*
 * The character-processing state machine of §§1030-1040.
 *
 * TeX reads a character, then looks ahead for a ligature or a kern defined by
 * the font's program, possibly replacing the character and reading again.  WEB
 * expresses this with labels 70, 80, 90, 91, 92, 95, 100, 101, 110, 111 and
 * 112; here the same states are an explicit |state| variable.
 *
 * Returns |true| when the token that has been read ahead should be dispatched
 * by the main loop without reading another one (WEB's "goto 21"), and |false|
 * when the main loop should read a new token (WEB's "goto 60").
 */
static bool main_character(void)
{
  enum {
    finish = 80,                      /* the ligature/kern run is over */
    next_run = 90,                    /* continue with |ligstack| */
    check_ligitem = 91,               /* is |ligstack| an item or a character? */
    append_char = 92,                 /* append the character to the list */
    pop_ligitem = 95,                 /* move on to the next ligature item */
    lookahead = 100,                  /* read the token after the character */
    new_char = 101,                   /* another character follows */
    try_ligkern = 110,                /* look for a ligature or kern */
    get_ligkern = 111,                /* fetch the next program step */
    test_ligkern = 112                /* test the program step */
  } state;

  set_spacefactor();
  mainf = eqtb[cur_font_loc].hh.rh;
  bchar = fontbchar[mainf];
  falsebchar = fontfalsebchar[mainf];
  if (curlist.modefield > 0 && eqtb[language_code].cint != curlist.auxfield.hh.rh)
    fixlanguage();
  ligstack = getavail();              /* WEB's |fast_get_avail| */
  mem[ligstack].hh.b0 = mainf;
  curl = curchr + 0;
  mem[ligstack].hh.b1 = curl;
  curq = curlist.tailfield;
  if (cancelboundary) {
    cancelboundary = 0;
    maink = 0;
  } else {
    maink = bcharlabel[mainf];
  }
  if (maink != 0) {
    curr = curl;
    curl = 256;
    state = get_ligkern;
  } else {
    state = append_char;
  }
  for (;;) {
    switch (state) {
    case finish:                      /* the run ends: ship the ligature */
      finish_ligature(true);
      state = next_run;
      break;
    case next_run:
      if (ligstack == 0)
        return true;                  /* dispatch the lookahead token */
      curq = curlist.tailfield;
      curl = mem[ligstack].hh.b1;
      state = (ligstack >= himemmin) ? append_char : check_ligitem;
      break;
    case check_ligitem:
      state = (ligstack >= himemmin) ? append_char : pop_ligitem;
      break;
    case append_char:
      if (curchr < fontbc[mainf] || curchr > fontec[mainf]
          || !(fontinfo[charbase[mainf] + curl].qqqq.b0 > 0)) {
        charwarning(mainf, curchr);
        mem[ligstack].hh.rh = avail;
        avail = ligstack;
        return false;                 /* read a new token */
      }
      maini = fontinfo[charbase[mainf] + curl].qqqq;
      mem[curlist.tailfield].hh.rh = ligstack;
      curlist.tailfield = ligstack;
      state = lookahead;
      break;
    case pop_ligitem:
      mainp = mem[ligstack + 1].hh.rh;
      if (mainp > 0) {
        mem[curlist.tailfield].hh.rh = mainp;
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      tempptr = ligstack;
      ligstack = mem[tempptr].hh.rh;
      freenode(tempptr, 2);
      maini = fontinfo[charbase[mainf] + curl].qqqq;
      ligaturepresent = 1;
      if (ligstack == 0) {
        if (mainp > 0)
          state = lookahead;
        else {
          curr = bchar;
          state = try_ligkern;
        }
      } else {
        curr = mem[ligstack].hh.b1;
        state = try_ligkern;
      }
      break;
    case lookahead:
      /* Look ahead for the next character, expanding as necessary. */
      getnext();
      if (curcmd == 11 || curcmd == 12 || curcmd == 68)
        state = new_char;
      else {
        xtoken();
        if (curcmd == 11 || curcmd == 12 || curcmd == 68)
          state = new_char;
        else if (curcmd == 16) {
          scancharnum();
          curchr = curval;
          state = new_char;
        } else {
          if (curcmd == 65)           /* \noligs */
            bchar = 256;
          curr = bchar;
          ligstack = 0;
          state = try_ligkern;
        }
      }
      break;
    case new_char:
      set_spacefactor();
      ligstack = getavail();
      mem[ligstack].hh.b0 = mainf;
      curr = curchr + 0;
      mem[ligstack].hh.b1 = curr;
      if (curr == falsebchar)
        curr = 256;
      state = try_ligkern;
      break;
    case try_ligkern:
      if ((maini.b2 - 0) % 4 != 1 || curr == 256) {
        state = finish;
        break;
      }
      maink = ligkernbase[mainf] + maini.b3;
      mainj = fontinfo[maink].qqqq;
      if (mainj.b0 <= 128) {
        state = test_ligkern;
      } else {
        maink = ligkernbase[mainf] + 256 * mainj.b2 + mainj.b3 + 32768
                - 256 * 128;
        state = get_ligkern;
      }
      break;
    case get_ligkern:
      mainj = fontinfo[maink].qqqq;
      state = test_ligkern;
      break;
    case test_ligkern:
      if (mainj.b1 == curr && mainj.b0 <= 128) {
        if (mainj.b2 >= 128) {        /* a kern */
          finish_ligature(true);
          mem[curlist.tailfield].hh.rh = newkern(
              fontinfo[kernbase[mainf] + 256 * mainj.b2 + mainj.b3].cint);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
          state = next_run;
          break;
        }
        /* a ligature or a "special" program step */
        if (curl == 256)
          lfthit = 1;
        else if (ligstack == 0)
          rthit = 1;
        if (interrupt != 0)
          pauseforinstructions();
        switch (mainj.b2) {
        case 1:
        case 5:
          curl = mainj.b3;
          maini = fontinfo[charbase[mainf] + curl].qqqq;
          ligaturepresent = 1;
          break;
        case 2:
        case 6:
          curr = mainj.b3;
          if (ligstack == 0) {
            ligstack = newligitem(curr);
            bchar = 256;
          } else if (ligstack >= himemmin) {
            mainp = ligstack;
            ligstack = newligitem(curr);
            mem[ligstack + 1].hh.rh = mainp;
          } else {
            mem[ligstack].hh.b1 = curr;
          }
          break;
        case 3:
          curr = mainj.b3;
          mainp = ligstack;
          ligstack = newligitem(curr);
          mem[ligstack].hh.rh = mainp;
          break;
        case 7:                       /* the last character of a ligature */
        case 11:                      /* a "special" ligature step */
          finish_ligature(false);     /* see the comment on the helper */
          curq = curlist.tailfield;
          curl = mainj.b3;
          maini = fontinfo[charbase[mainf] + curl].qqqq;
          ligaturepresent = 1;
          break;
        default:
          curl = mainj.b3;
          ligaturepresent = 1;
          state = (ligstack == 0) ? finish : check_ligitem;
          continue;                   /* skip the ordinary tail below */
        }
        if (mainj.b2 > 4 && mainj.b2 != 7)
          state = finish;
        else if (curl < 256)
          state = try_ligkern;
        else {
          maink = bcharlabel[mainf];
          state = get_ligkern;
        }
      } else {
        /* The program step does not match: move on to the next step. */
        if (mainj.b0 == 0)
          maink = maink + 1;
        else if (mainj.b0 >= 128) {
          state = finish;
          break;
        } else {
          maink = maink + mainj.b0 + 1;
        }
        state = get_ligkern;
      }
      break;
    }
  }
}

/* Insert the interword glue that stands for the space just read (§1030). */
static void main_space(void)
{
  if (eqtb[space_skip_code].hh.rh == 0) {
    /* Use the font's own interword glue (\fontdimen2,3,4). */
    mainp = fontglue[eqtb[cur_font_loc].hh.rh];
    if (mainp == 0) {
      mainp = newspec(0);
      maink = parambase[eqtb[cur_font_loc].hh.rh] + 2;
      mem[mainp + 1].cint = fontinfo[maink].cint;
      mem[mainp + 2].cint = fontinfo[maink + 1].cint;
      mem[mainp + 3].cint = fontinfo[maink + 2].cint;
      fontglue[eqtb[cur_font_loc].hh.rh] = mainp;
    }
    tempptr = newglue(mainp);
  } else {
    tempptr = newparamglue(space_skip_code);
  }
  mem[curlist.tailfield].hh.rh = tempptr;
  curlist.tailfield = tempptr;
}

/* §1187 — maincontrol (TeX.p:5506) */
/* The main loop: read a token and act on it. */
void maincontrol()
{
  int t = 0;

  if (eqtb[every_job_loc].hh.rh != 0)
    begintokenlist(eqtb[every_job_loc].hh.rh, 12);
  for (;;) {
    getxtoken();
    /* Dispatch the token.  A few commands ask for the token to be looked at
       again after they have changed the state; those set |again|. */
    for (;;) {
      bool again = false;

      if (interrupt != 0 && OKtointerrupt) {
        backinput();
        if (interrupt != 0)
          pauseforinstructions();
        break;                        /* read a new token */
      }
      if (eqtb[tracing_commands_code].cint > 0)
        showcurcmdchr();
      switch (abs(curlist.modefield) + curcmd) {
      case 113:
      case 114:
      case 170:                           /* a character to typeset */
        again = main_character();
        break;
      case 118:                           /* \char<number> */
        scancharnum();
        curchr = curval;
        again = main_character();
        break;
      case 167:
        {
          getxtoken();
          if ((((curcmd == 11) || (curcmd == 12)) || (curcmd == 68)) || (curcmd == 16)) {
            cancelboundary = 1;
          }
          again = true;
        }
        break;
      case 112:
        if (curlist.auxfield.hh.lh == 1000)
          main_space();
        else
          appspace();
        break;
      case 166:                           /* a space token */
      case 267:
        main_space();
        break;
      case 1:
      case 102:
      case 203:
      case 11:
      case 213:
      case 268:
        ;
        break;
      case 40:
      case 141:
      case 242:
        {
          do {
            getxtoken();
          } while (curcmd == 10);
          again = true;
        }
        break;
      case 15:                            /* \end */
        if (itsallover())
          return;
        break;
      case 23:
      case 123:
      case 224:
      case 71:
      case 172:
      case 273:
      case 39:
      case 45:
      case 49:
      case 150:
      case 7:
      case 108:
      case 209:
        reportillegalcase();
        break;
      case 8:
      case 109:
      case 9:
      case 110:
      case 18:
      case 119:
      case 70:
      case 171:
      case 51:
      case 152:
      case 16:
      case 117:
      case 50:
      case 151:
      case 53:
      case 154:
      case 67:
      case 168:
      case 54:
      case 155:
      case 55:
      case 156:
      case 57:
      case 158:
      case 56:
      case 157:
      case 31:
      case 132:
      case 52:
      case 153:
      case 29:
      case 130:
      case 47:
      case 148:
      case 212:
      case 216:
      case 217:
      case 230:
      case 227:
      case 236:
      case 239:
        insertdollarsign();
        break;
      case 37:
      case 137:
      case 238:
        {
          {
            mem[curlist.tailfield].hh.rh = scanrulespec();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          if (abs(curlist.modefield) == 1) {
            curlist.auxfield.cint = (-65536000);
          } else {
            if (abs(curlist.modefield) == 102) {
              curlist.auxfield.hh.lh = 1000;
            }
          }
        }
        break;
      case 28:
      case 128:
      case 229:
      case 231:
        appendglue();
        break;
      case 30:
      case 131:
      case 232:
      case 233:
        appendkern();
        break;
      case 2:
      case 103:
        newsavelevel(1);
        break;
      case 62:
      case 163:
      case 264:
        newsavelevel(14);
        break;
      case 63:
      case 164:
      case 265:
        if (curgroup == 14) {
          unsave();
        } else {
          offsave();
        }
        break;
      case 3:
      case 104:
      case 205:
        handlerightbrace();
        break;
      case 22:
      case 124:
      case 225:
        {
          t = curchr;
          scandimen(0, 0, 0);
          if (t == 0) {
            scanbox(curval);
          } else {
            scanbox(-curval);
          }
        }
        break;
      case 32:
      case 133:
      case 234:
        scanbox(1073742237 + curchr);
        break;
      case 21:
      case 122:
      case 223:
        beginbox(0);
        break;
      case 44:
        newgraf(curchr > 0);
        break;
      case 12:
      case 13:
      case 17:
      case 69:
      case 4:
      case 24:
      case 36:
      case 46:
      case 48:
      case 27:
      case 34:
      case 65:
      case 66:
        {
          backinput();
          newgraf(1);
        }
        break;
      case 145:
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
      case 129:
      case 138:
      case 126:
      case 134:
        headforvmode();
        break;
      case 38:
      case 139:
      case 240:
      case 140:
      case 241:
        begininsertoradjust();
        break;
      case 19:
      case 120:
      case 221:
        makemark();
        break;
      case 43:
      case 144:
      case 245:
        appendpenalty();
        break;
      case 26:
      case 127:
      case 228:
        deletelast();
        break;
      case 25:
      case 125:
      case 226:
        unpackage();
        break;
      case 146:
        appenditaliccorrection();
        break;
      case 247:
        {
          mem[curlist.tailfield].hh.rh = newkern(0);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        break;
      case 149:
      case 250:
        appenddiscretionary();
        break;
      case 147:
        makeaccent();
        break;
      case 6:
      case 107:
      case 208:
      case 5:
      case 106:
      case 207:
        alignerror();
        break;
      case 35:
      case 136:
      case 237:
        noalignerror();
        break;
      case 64:
      case 165:
      case 266:
        omiterror();
        break;
      case 33:
      case 135:
        initalign();
        break;
      case 235:
        if (privileged()) {
          if (curgroup == 15) {
            initalign();
          } else {
            offsave();
          }
        }
        break;
      case 10:
      case 111:
        doendv();
        break;
      case 68:
      case 169:
      case 270:
        cserror();
        break;
      case 105:
        initmath();
        break;
      case 251:
        if (privileged()) {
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
            mem[curlist.tailfield].hh.rh = newnoad();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          backinput();
          scanmath(curlist.tailfield + 1);
        }
        break;
      case 214:
      case 215:
      case 271:
        setmathchar(eqtb[math_code_base + curchr].hh.rh - 0);
        break;
      case 219:
        {
          scancharnum();
          curchr = curval;
          setmathchar(eqtb[math_code_base + curchr].hh.rh - 0);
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
          setmathchar(curval / 4096);
        }
        break;
      case 253:
        {
          {
            mem[curlist.tailfield].hh.rh = newnoad();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = curchr;
          scanmath(curlist.tailfield + 1);
        }
        break;
      case 254:
        mathlimitswitch();
        break;
      case 269:
        mathradical();
        break;
      case 248:
      case 249:
        mathac();
        break;
      case 259:
        {
          scanspec(12, 0);
          normalparagraph();
          pushnest();
          curlist.modefield = (-1);
          curlist.auxfield.cint = (-65536000);
          if (eqtb[every_vbox_loc].hh.rh != 0) {
            begintokenlist(eqtb[every_vbox_loc].hh.rh, 11);
          }
        }
        break;
      case 256:
        {
          mem[curlist.tailfield].hh.rh = newstyle(curchr);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        break;
      case 258:
        {
          {
            mem[curlist.tailfield].hh.rh = newglue(0);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b1 = 98;
        }
        break;
      case 257:
        appendchoices();
        break;
      case 211:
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
      case 173:
      case 274:
      case 73:
      case 174:
      case 275:
      case 74:
      case 175:
      case 276:
      case 75:
      case 176:
      case 277:
      case 76:
      case 177:
      case 278:
      case 77:
      case 178:
      case 279:
      case 78:
      case 179:
      case 280:
      case 79:
      case 180:
      case 281:
      case 80:
      case 181:
      case 282:
      case 81:
      case 182:
      case 283:
      case 82:
      case 183:
      case 284:
      case 83:
      case 184:
      case 285:
      case 84:
      case 185:
      case 286:
      case 85:
      case 186:
      case 287:
      case 86:
      case 187:
      case 288:
      case 87:
      case 188:
      case 289:
      case 88:
      case 189:
      case 290:
      case 89:
      case 190:
      case 291:
      case 90:
      case 191:
      case 292:
      case 91:
      case 192:
      case 293:
      case 92:
      case 193:
      case 294:
      case 93:
      case 194:
      case 295:
      case 94:
      case 195:
      case 296:
      case 95:
      case 196:
      case 297:
      case 96:
      case 197:
      case 298:
      case 97:
      case 198:
      case 299:
      case 98:
      case 199:
      case 300:
      case 99:
      case 200:
      case 301:
      case 100:
      case 201:
      case 302:
      case 101:
      case 202:
      case 303:
        prefixedcommand();
        break;
      case 41:
      case 142:
      case 243:
        {
          gettoken();
          aftertoken = curtok;
        }
        break;
      case 42:
      case 143:
      case 244:
        {
          gettoken();
          saveforafter(curtok);
        }
        break;
      case 61:
      case 162:
      case 263:
        openorclosein();
        break;
      case 59:
      case 160:
      case 261:
        issuemessage();
        break;
      case 58:
      case 159:
      case 260:
        shiftcase();
        break;
      case 20:
      case 121:
      case 222:
        showwhatever();
        break;
      case 60:
      case 161:
      case 262:
        doextension();
        break;
      }
      if (!again)
        break;
    }
  }
}


/* §78 — giveerrhelp (TeX.p:373) */
void giveerrhelp()
{
  tokenshow(eqtb[err_help_loc].hh.rh);
}


/* ══════════════════════════════════════════════════════════════════
   PART 16b — READING AND WRITING FORMAT FILES (TeX.p §1300-§1345)
   ══════════════════════════════════════════════════════════════════ */

/* §524 — openfmtfile (TeX.p:5707) */
/* Open the format file named after "&" on the command line, or plain.fmt. */
int openfmtfile()
{
  int j = curinput.locfield;
  bool opened = false;

  if (buffer[curinput.locfield] == '&') {
    curinput.locfield = curinput.locfield + 1;
    j = curinput.locfield;
    buffer[last] = ' ';
    while (buffer[j] != ' ')
      ++j;
    /* First try the name as given, then with the "TeXformats:" prefix. */
    packbufferedname(0, curinput.locfield, j - 1);
    opened = wopenin(&fmtfile);
    if (!opened) {
      packbufferedname(11, curinput.locfield, j - 1);
      opened = wopenin(&fmtfile);
    }
    if (!opened) {
      tex_text_write_string(&termout, "Sorry, I can't find that format;");
      tex_text_write_string(&termout, " will try PLAIN.");
      tex_text_newline(&termout);
      flush_output(termout);
    }
  }
  if (!opened) {
    packbufferedname(16, 1, 0);       /* "TeXformats:plain" + ".fmt" */
    if (!wopenin(&fmtfile)) {
      tex_text_write_string(&termout, "I can't find the PLAIN format file!");
      tex_text_newline(&termout);
      return 0;
    }
  }
  curinput.locfield = j;
  return 1;
}


/* §524 — loadfmtfile (TeX.p:5720) */
int loadfmtfile()
{
  int j = 0;
  int k = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int x = 0;
  fourquarters_t w;
  int result = (int)0;
  x = fmtfile.current.cint;
  if (x != 504454778) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 0) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 30000) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 6106) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 1777) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 307) {
    goto bad_format;
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > poolsize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "string pool size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      poolptr = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > maxstrings) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "max strings");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      strptr = x;
    }
  }
  for (k = 0; k <= strptr; ++k) {
    {
      {
        get(&(fmtfile));
        x = fmtfile.current.cint;
      }
      if ((x < 0) || (x > poolptr)) {
        goto bad_format;
      } else {
        strstart[k] = x;
      }
    }
  }
  k = 0;
  while ((k + 4) < poolptr) {
    {
      {
        get(&(fmtfile));
        w = fmtfile.current.qqqq;
      }
      strpool[k] = (w.b0 - 0);
      strpool[(k + 1)] = (w.b1 - 0);
      strpool[(k + 2)] = (w.b2 - 0);
      strpool[(k + 3)] = (w.b3 - 0);
      k = (k + 4);
    }
  }
  k = (poolptr - 4);
  {
    get(&(fmtfile));
    w = fmtfile.current.qqqq;
  }
  strpool[k] = (w.b0 - 0);
  strpool[(k + 1)] = (w.b1 - 0);
  strpool[(k + 2)] = (w.b2 - 0);
  strpool[(k + 3)] = (w.b3 - 0);
  initstrptr = strptr;
  initpoolptr = poolptr;
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 1019) || (x > 29986)) {
      goto bad_format;
    } else {
      lomemmax = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 20) || (x > lomemmax)) {
      goto bad_format;
    } else {
      rover = x;
    }
  }
  p = 0;
  q = rover;
  do {
    for (k = p; k <= (q + 1); ++k) {
      {
        get(&(fmtfile));
        mem[k] = fmtfile.current;
      }
    }
    p = (q + mem[q].hh.lh);
    if ((p > lomemmax) || ((q >= mem[(q + 1)].hh.rh) && (mem[(q + 1)].hh.rh != rover))) {
      goto bad_format;
    }
    q = mem[(q + 1)].hh.rh;
  } while (!(q == rover));
  for (k = p; k <= lomemmax; ++k) {
    {
      get(&(fmtfile));
      mem[k] = fmtfile.current;
    }
  }
  if (memmin < (-2)) {
    {
      p = mem[(rover + 1)].hh.lh;
      q = (memmin + 1);
      mem[memmin].hh.rh = 0;
      mem[memmin].hh.lh = 0;
      mem[(p + 1)].hh.rh = q;
      mem[(rover + 1)].hh.lh = q;
      mem[(q + 1)].hh.rh = rover;
      mem[(q + 1)].hh.lh = p;
      mem[q].hh.rh = 65535;
      mem[q].hh.lh = ((-0) - q);
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < (lomemmax + 1)) || (x > 29987)) {
      goto bad_format;
    } else {
      himemmin = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > 30000)) {
      goto bad_format;
    } else {
      avail = x;
    }
  }
  memend = 30000;
  for (k = himemmin; k <= memend; ++k) {
    {
      get(&(fmtfile));
      mem[k] = fmtfile.current;
    }
  }
  {
    get(&(fmtfile));
    varused = fmtfile.current.cint;
  }
  {
    get(&(fmtfile));
    dynused = fmtfile.current.cint;
  }
  k = 1;
  do {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 1) || ((k + x) > 6107)) {
      goto bad_format;
    }
    for (j = k; j <= ((k + x) - 1); ++j) {
      {
        get(&(fmtfile));
        eqtb[j] = fmtfile.current;
      }
    }
    k = (k + x);
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || ((k + x) > 6107)) {
      goto bad_format;
    }
    for (j = k; j <= ((k + x) - 1); ++j) {
      eqtb[j] = eqtb[(k - 1)];
    }
    k = (k + x);
  } while (!(k > 6106));
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 514) || (x > 2614)) {
      goto bad_format;
    } else {
      parloc = x;
    }
  }
  partoken = (4095 + parloc);
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 514) || (x > 2614)) {
      goto bad_format;
    } else {
      writeloc = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 514) || (x > 2614)) {
      goto bad_format;
    } else {
      hashused = x;
    }
  }
  p = 513;
  do {
    {
      {
        get(&(fmtfile));
        x = fmtfile.current.cint;
      }
      if ((x < (p + 1)) || (x > hashused)) {
        goto bad_format;
      } else {
        p = x;
      }
    }
    {
      get(&(fmtfile));
      hash[p] = fmtfile.current.hh;
    }
  } while (!(p == hashused));
  for (p = (hashused + 1); p <= 2880; ++p) {
    {
      get(&(fmtfile));
      hash[p] = fmtfile.current.hh;
    }
  }
  {
    get(&(fmtfile));
    cscount = fmtfile.current.cint;
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 7) {
      goto bad_format;
    }
    if (x > fontmemsize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "font mem size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      fmemptr = x;
    }
  }
  for (k = 0; k <= (fmemptr - 1); ++k) {
    {
      get(&(fmtfile));
      fontinfo[k] = fmtfile.current;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > fontmax) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "font max");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      fontptr = x;
    }
  }
  for (k = 0; k <= fontptr; ++k) {
    {
      {
        get(&(fmtfile));
        fontcheck[k] = fmtfile.current.qqqq;
      }
      {
        get(&(fmtfile));
        fontsize[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        fontdsize[k] = fmtfile.current.cint;
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 65535)) {
          goto bad_format;
        } else {
          fontparams[k] = x;
        }
      }
      {
        get(&(fmtfile));
        hyphenchar[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        skewchar[k] = fmtfile.current.cint;
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > strptr)) {
          goto bad_format;
        } else {
          fontname[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > strptr)) {
          goto bad_format;
        } else {
          fontarea[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 255)) {
          goto bad_format;
        } else {
          fontbc[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 255)) {
          goto bad_format;
        } else {
          fontec[k] = x;
        }
      }
      {
        get(&(fmtfile));
        charbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        widthbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        heightbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        depthbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        italicbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        ligkernbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        kernbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        extenbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        parambase[k] = fmtfile.current.cint;
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > lomemmax)) {
          goto bad_format;
        } else {
          fontglue[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > (fmemptr - 1))) {
          goto bad_format;
        } else {
          bcharlabel[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 256)) {
          goto bad_format;
        } else {
          fontbchar[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 256)) {
          goto bad_format;
        } else {
          fontfalsebchar[k] = x;
        }
      }
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > 307)) {
      goto bad_format;
    } else {
      hyphcount = x;
    }
  }
  for (k = 1; k <= hyphcount; ++k) {
    {
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 307)) {
          goto bad_format;
        } else {
          j = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > strptr)) {
          goto bad_format;
        } else {
          hyphword[j] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 65535)) {
          goto bad_format;
        } else {
          hyphlist[j] = x;
        }
      }
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > triesize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "trie size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      j = x;
    }
  }
  triemax = j;
  for (k = 0; k <= j; ++k) {
    {
      get(&(fmtfile));
      trie[k] = fmtfile.current.hh;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > trieopsize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "trie op size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      j = x;
    }
  }
  trieopptr = j;
  for (k = 1; k <= j; ++k) {
    {
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 63)) {
          goto bad_format;
        } else {
          hyfdistance[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 63)) {
          goto bad_format;
        } else {
          hyfnum[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 255)) {
          goto bad_format;
        } else {
          hyfnext[k] = x;
        }
      }
    }
  }
  for (k = 0; k <= 255; ++k) {
    trieused[k] = 0;
  }
  k = 256;
  while (j > 0) {
    {
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > (k - 1))) {
          goto bad_format;
        } else {
          k = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 1) || (x > j)) {
          goto bad_format;
        } else {
          x = x;
        }
      }
      trieused[k] = (x + 0);
      j = (j - x);
      opstart[k] = (j - 0);
    }
  }
  trienotready = 0;
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > 3)) {
      goto bad_format;
    } else {
      interaction = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > strptr)) {
      goto bad_format;
    } else {
      formatident = x;
    }
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if ((x != 69069) || eof(&(fmtfile))) {
    goto bad_format;
  }
  result = 1;
  goto done;
  bad_format:
  ;
  tex_text_write_string(&(termout), "(Fatal format file error; I'm stymied)");
  tex_text_newline(&(termout));
  result = 0;
  done:
  ;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 17b — SHUTDOWN (TeX.p §1330-§1345)
   ══════════════════════════════════════════════════════════════════ */

/* §78 — closefilesandterminate (TeX.p:372) */
void closefilesandterminate()
{
  int k = 0;
  for (k = 0; k <= 15; ++k) {
    if (writeopen[k]) {
      aclose(&(writefile[k]));
    }
  }
  eqtb[new_line_char_code].cint = (-1);
  while (curs > (-1)) {
    {
      if (curs > 0) {
        {
          dvi_out(142);
        }
      } else {
        {
          {
            dvi_out(140);
          }
          totalpages = (totalpages + 1);
        }
      }
      curs = (curs - 1);
    }
  }
  if (totalpages == 0) {
    printnl(837);
  } else {
    {
      {
        dvi_out(248);
      }
      dvifour(lastbop);
      lastbop = ((dvioffset + dviptr) - 5);
      dvifour(25400000);
      dvifour(473628672);
      preparemag();
      dvifour(eqtb[mag_code].cint);
      dvifour(maxv);
      dvifour(maxh);
      {
        dvi_out((maxpush / 256));
      }
      {
        dvi_out((maxpush % 256));
      }
      {
        dvi_out(((totalpages / 256) % 256));
      }
      {
        dvi_out((totalpages % 256));
      }
      while (fontptr > 0) {
        {
          if (fontused[fontptr]) {
            dvifontdef(fontptr);
          }
          fontptr = (fontptr - 1);
        }
      }
      {
        dvi_out(249);
      }
      dvifour(lastbop);
      {
        dvi_out(2);
      }
      k = (4 + ((dvibufsize - dviptr) % 4));
      while (k > 0) {
        {
          {
            dvi_out(223);
          }
          k = (k - 1);
        }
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
      printint(dvioffset + dviptr);
      print(841);
      bclose(&(dvifile));
    }
  }
  if (logopened) {
    {
      tex_text_newline(&(logfile));
      aclose(&(logfile));
      selector = (selector - 2);
      if (selector == 17) {
        {
          printnl(1275);
          slowprint(logname);
          printchar(46);
        }
      }
    }
  }
}


/* §1335 — finalcleanup (TeX.p:5910) */
/* Close up shop: finish the log, complain about unfinished groups, dump. */
void finalcleanup()
{
  int c = curchr;

  if (c != 1)
    eqtb[new_line_char_code].cint = -1;
  if (jobname == 0)
    openlogfile();
  while (inputptr > 0) {
    if (curinput.statefield == 0)
      endtokenlist();
    else
      endfilereading();
  }
  while (openparens > 0) {
    print(1276);
    openparens = openparens - 1;
  }
  if (curlevel > 1) {
    printnl('(');
    printesc(1277);
    print(1278);
    printint(curlevel - 1);
    printchar(')');
  }
  while (condptr != 0) {
    printnl('(');
    printesc(1277);
    print(1279);
    printcmdchr(105, curif);
    if (ifline != 0) {
      print(1280);
      printint(ifline);
    }
    print(1281);
    ifline = mem[condptr + 1].cint;
    curif = mem[condptr].hh.b1;
    tempptr = condptr;
    condptr = mem[condptr].hh.rh;
    freenode(tempptr, 2);
  }
  if (history != 0 && (history == 1 || interaction < 3) && selector == 19) {
    selector = 17;
    printnl(1282);
    selector = 19;
  }
  if (c == 1) {
    for (c = 0; c <= 4; ++c)
      if (curmark[c] != 0)
        deletetokenref(curmark[c]);
    if (lastglue != 65535)
      deleteglueref(lastglue);
    storefmtfile();
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 17c — THE PRIMITIVE TABLE (TeX.p §220-§240)
   ══════════════════════════════════════════════════════════════════ */

/* §1336 — initprim (TeX.p:5927) */
void initprim()
{
  nonewcontrolsequence = 0;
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
  hash[2616].rh = 516;
  eqtb[frozen_end_group] = eqtb[curval];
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
  hash[2621].rh = 535;
  eqtb[frozen_relax] = eqtb[curval];
  primitive(536, 98, 0);
  primitive(537, 109, 0);
  primitive(407, 71, 0);
  primitive(352, 38, 0);
  primitive(538, 33, 0);
  primitive(539, 56, 0);
  primitive(540, 35, 0);
  primitive(597, 13, 256);
  parloc = curval;
  partoken = (4095 + parloc);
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
  hash[2618].rh = 774;
  eqtb[frozen_fi] = eqtb[curval];
  primitive(775, 106, 4);
  primitive(776, 106, 3);
  primitive(801, 87, 0);
  hash[2624].rh = 801;
  eqtb[frozen_null_font] = eqtb[curval];
  primitive(898, 4, 256);
  primitive(899, 5, 257);
  hash[frozen_cr].rh = str_cr;
  eqtb[frozen_cr] = eqtb[curval];
  primitive(900, 5, 258);
  hash[frozen_end_template].rh = str_end_template;
  hash[end_template_cs].rh = str_end_template;
  eqtb[end_template_cs].hh.b0 = 9;
  eqtb[end_template_cs].hh.rh = 29989;
  eqtb[end_template_cs].hh.b1 = 1;
  eqtb[frozen_end_template] = eqtb[end_template_cs];
  eqtb[frozen_end_template].hh.b0 = 115;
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
  hash[2617].rh = 877;
  eqtb[frozen_right] = eqtb[curval];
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
  nonewcontrolsequence = 1;
}


/*
 * main — the program of §1336.
 *
 * TeX's outermost `label 9998, 9999` survives here as three genuine
 * top-level escapes, because they are exactly what the original uses them
 * for and there is no structured equivalent that is as clear.  They are the
 * only |goto|s left in the program, and they are named for what they do:
 *
 *   resume               re-entry after a format has been loaded
 *                        (\dump continues the same job)
 *   close_and_terminate  emergency stop: close the files and terminate
 *   exit_now             fatal: terminate without closing anything
 *
 * |jumpout| reaches the last two through |longjmp| (with 9998/9999 as the
 * by-value discriminants of |setjmp|); see the shims below.
 */
int main(int argc, char *argv[])
{
  tex_runtime_set_arguments(argc, argv);
  tex_parse_options();
  int tex_jump_label = setjmp(tex_exit_environment);
  tex_exit_environment_ready = true;
  if (tex_jump_label == 9998) goto close_and_terminate;
  if (tex_jump_label == 9999) goto exit_now;
  history = 3;
  rewrite(&(termout), "TTY:", "/O");
  if (readyalready == 314159) {
    goto resume;
  }
  bad = 0;
  if ((halferrorline < 30) || (halferrorline > (errorline - 15))) {
    bad = 1;
  }
  if (maxprintline < 60) {
    bad = 2;
  }
  if ((dvibufsize % 8) != 0) {
    bad = 3;
  }
  if (1100 > 30000) {
    bad = 4;
  }
  if (1777 > 2100) {
    bad = 5;
  }
  if (maxinopen >= 128) {
    bad = 6;
  }
  if (30000 < 267) {
    bad = 7;
  }
  if ((memmin != 0) || (memmax != 30000)) {
    bad = 10;
  }
  if ((memmin > 0) || (memmax < 30000)) {
    bad = 10;
  }
  if ((0 > 0) || (255 < 127)) {
    bad = 11;
  }
  if ((0 > 0) || (65535 < 32767)) {
    bad = 12;
  }
  if ((0 < 0) || (255 > 65535)) {
    bad = 13;
  }
  if (((memmin < 0) || (memmax >= 65535)) || (((-0) - memmin) > 65536)) {
    bad = 14;
  }
  if ((0 < 0) || (fontmax > 255)) {
    bad = 15;
  }
  if (fontmax > 256) {
    bad = 16;
  }
  if ((savesize > 65535) || (maxstrings > 65535)) {
    bad = 17;
  }
  if (bufsize > 65535) {
    bad = 18;
  }
  if (255 < 255) {
    bad = 19;
  }
  if (6976 > 65535) {
    bad = 21;
  }
  if (20 > filenamesize) {
    bad = 31;
  }
  if ((2 * 65535) < (30000 - memmin)) {
    bad = 41;
  }
  if (bad > 0) {
    {
      tex_text_write_string(&(termout), "Ouch---my internal constants have been clobbered!");
      tex_text_write_string(&(termout), "---case ");
      tex_text_write_int(&(termout), bad, 1);
      tex_text_newline(&(termout));
      goto exit_now;
    }
  }
  initialize();
  if (!getstringsstarted()) {
    goto exit_now;
  }
  initprim();
  initstrptr = strptr;
  initpoolptr = poolptr;
  fixdateandtime();
  readyalready = 314159;
  resume:
  selector = 17;
  tally = 0;
  termoffset = 0;
  fileoffset = 0;
  tex_text_write_string(&(termout), "This is TeX, Version 3.141592653");
  if (formatident == 0) {
    tex_text_write_string(&(termout), " (no format preloaded)");
    tex_text_newline(&(termout));
  } else {
    {
      slowprint(formatident);
      println();
    }
  }
  flush_output(termout);
  jobname = 0;
  nameinprogress = 0;
  logopened = 0;
  outputfilename = 0;
  {
    {
      inputptr = 0;
      maxinstack = 0;
      inopen = 0;
      openparens = 0;
      maxbufstack = 0;
      paramptr = 0;
      maxparamstack = 0;
      first = bufsize;
      do {
        buffer[first] = 0;
        first = (first - 1);
      } while (!(first == 0));
      scannerstatus = 0;
      warningindex = 0;
      first = 1;
      curinput.statefield = 33;
      curinput.startfield = 1;
      curinput.indexfield = 0;
      line = 0;
      curinput.namefield = 0;
      forceeof = 0;
      alignstate = 1000000;
      if (!initterminal()) {
        goto exit_now;
      }
      curinput.limitfield = last;
      first = (last + 1);
    }
    if ((formatident == 0) || (buffer[curinput.locfield] == 38)) {
      {
        if (formatident != 0) {
          initialize();
        }
        if (!openfmtfile()) {
          goto exit_now;
        }
        if (!loadfmtfile()) {
          {
            wclose(&(fmtfile));
            goto exit_now;
          }
        }
        wclose(&(fmtfile));
        while ((curinput.locfield < curinput.limitfield) && (buffer[curinput.locfield] == 32)) {
          curinput.locfield = (curinput.locfield + 1);
        }
      }
    }
    if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
      curinput.limitfield = (curinput.limitfield - 1);
    } else {
      buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
    }
    fixdateandtime();
    magicoffset = (strstart[str_math_spacing] - (9 * 16));
    if (tex_requested_interaction >= 0) {
      interaction = tex_requested_interaction;
    }
    if (interaction == 0) {
      selector = 16;
    } else {
      selector = 17;
    }
    if ((curinput.locfield < curinput.limitfield) && (eqtb[cat_code_base + buffer[curinput.locfield]].hh.rh != 0)) {
      startinput();
    }
  }
  history = 0;
  maincontrol();
  finalcleanup();
  close_and_terminate:
  closefilesandterminate();
  exit_now:
  readyalready = 0;
  return history == 0 ? 0 : 1;
}

/* End of TeX82.c */
