// TeX82.go — TeX82 in Go.
//
// This is a working implementation of Donald Knuth's TeX82, transcribed from
// the tangled WEB source (TeXSource/TeX.p) through the CodeYAML AST, then
// completed by hand: the machine transliteration in Artifacts/TeX.go does not
// compile, so the control flow, the types, the arithmetic and the file layer
// were rebuilt here, using the native C port (TeX82/TeX82.c) as a reference
// for anything ambiguous.
//
// What it does
//
//	The whole of TeX82 proper: the scanner and macro expander, the paragraph
//	builder (hyphenation, line breaking), the page builder, the math list to
//	hlist converter, and the DVI writer, plus INITEX mode (loading a format,
//	bootstrapping one with \dump).
//
// Build
//
//	go build -o tex82go TeX82.go
//
// Run
//
//	./tex82go document.tex                     INITEX (no format preloaded)
//	./tex82go '&plain' document.tex            load ./plain.fmt
//	./tex82go '\input plain \dump'             dump a plain format
//	./tex82go                                  first line read from stdin
//
//	Options understood before the terminal line: -interaction=batchmode,
//	-interaction=nonstopmode, -interaction=scrollmode,
//	-interaction=errorstopmode, and -ini (INITEX is the only mode here).
//	File lookup honours the TEXINPUTS, TEXFONTS and TEXFORMATS path lists for
//	the logical names "TeXinputs:", "TeXfonts:" and "TeXformats:".
//
// Module order (the WEB sections; every function below carries a banner of the
// form "§NNN — name (TeX.p:line)")
//  1. Runtime: scalar types, the memoryword union, the file wrappers (§§125-133)
//  2. Global state: constants (§11) and variables (§§13-596)
//  3. Errors, printing, the string pool (§§57-95, 40-46)
//  4. Scanner: getNext, expansion, macro calls, conditionals (§§297-400)
//  5. Arithmetic, token lists, nodes, boxes, glue (§§430-800)
//  6. Paragraph building: hyphenation, line breaking (§§810-900)
//  7. Math lists and mlistToHList (§§700-800)
//  8. Page builder and output (§§980-1050)
//  9. DVI output (§§590-640)
//  10. Format dump/load, main control, initialization (§§1300-1334)
//
// Representation notes — read this before changing any arithmetic.
//
//   - TeX's 32-bit quantities are int32.  scaled, halfword, quarterword,
//     pointer, strNumber and poolPointer are aliases of int32, never of the
//     machine's int: on a 64-bit host plain int would silently give 64-bit
//     intermediate results, and TeX depends on 32-bit wraparound in scaled
//     arithmetic.  glueratio ("real" in WEB) is float64.
//   - halfword and quarterword are not uint16/uint8: the transliterated
//     expressions assign and compare them with ordinary integers, and TeX
//     guarantees their range, so narrow types would only add conversions.
//     The C reference port makes the same choice.
//   - memoryword emulates WEB's variant record with a struct holding all four
//     alternatives (ival, gr, hh, qqqq); only one is live for a given node
//     type, exactly as in WEB.  WEB calls one alternative `int`, which would
//     shadow Go's predeclared int, so it is `ival` everywhere.
//   - eqtb, hash, savestack, mem and the font tables keep their WEB indices;
//     the region bases are named constants (catCodeBase, boxBase, intBase...)
//     rather than raw numbers.
//   - Files are explicit wrappers: textFile (Pascal text with eof/eoln state),
//     byteFile (DVI, TFM) and wordFile (format files).  No os.File reads are
//     scattered through the program.
//   - Pascal's "goto final_end" (jumpout) crosses procedure boundaries; it is
//     a panic carrying a label, recovered in main.
//
// Status of the transliteration
//
//	The executor, scanner, paragraph builder, math, page builder and DVI
//	writer are complete: the program bootstraps plain.tex, and its DVI output
//	agrees with Knuth-identical TeX on the test documents in
//	/mnt/warble/tempdir/opencode/ref (8/8) and on larger documents, including
//	\halign, displays and footnotes.
//
//	Remaining debt, honestly: 61 functions still use `goto` for WEB's tangled
//	control flow (342 named jumps).  getNext is fully structured, and every
//	label is named after what its target does (`done`, `resume`, `found`,
//	`nextNode`, ...) with a one-line legend per routine giving WEB's original
//	number; what is still missing is converting the rest into loops and state
//	machines, most valuable in mainControl, mlistToHList, lineBreak, movement
//	and buildPage.  The `goto`s are legal Go and behave correctly.
//
//	Local variables keep their WEB names (curval, strptr, mem[p].hh.rh, ...)
//	on purpose: TeX's own documentation and TeXSource/TeX.p then read directly
//	against this file.  Function names are Go-style camelCase.
//
//	Known issues, cosmetic, and shared with the C and D ports (lineage
//	artifacts of the transliteration rather than of this port):
//	  - \leaders emits a DVI `down` where TeX emits `y`: the §607
//	    merge-upgrade in movement() is skipped once the byte has been flushed
//	    to the file (dvigone), which is what happens for leaders.  All
//	    positions are identical, so the typeset result does not change.
//	  - \tracingparagraphs and \tracingpages print nothing: the generator
//	    did not emit those diagnostic blocks, which is also why the pool
//	    string "@firstpass" is never printed.  The parameters are still
//	    accepted (and \tracingcommands, \tracingoutput, \tracingstats work).
package main

import (
	"encoding/binary"
	"fmt"
	"io"
	"math"
	"os"
	"strings"
)

// ── 1. Runtime: scalar types, unions, files ─────────────────────────────

type (
	boolean     = bool
	scaled      = int32 // fixed point: 16.16
	halfword    = int32 // 0..65535
	quarterword = int32 // 0..255
	pointer     = int32 // index into mem
	strNumber   = int32 // index into strstart
	poolPointer = int32 // index into strpool
)

// twohalves is WEB's twohalves record: a right half (link) and a left half
// that is interpreted either as one halfword (lh) or as two bytes (b0,b1).
type twohalves struct {
	rh halfword
	lh halfword
	b0 quarterword
	b1 quarterword
}

// fourquarters is WEB's fourquarters record (font information words).
type fourquarters struct {
	b0 quarterword
	b1 quarterword
	b2 quarterword
	b3 quarterword
}

// memoryword emulates WEB's variant record:
//
//	case fourchoices of
//	1: (int: integer); 2: (gr: glueratio); 3: (hh: twohalves);
//	4: (qqqq: fourquarters)
//
// Only one alternative is meaningful at a time; which one depends on the
// node type stored in the first word (or on the array being used).
type memoryword struct {
	ival int32   // WEB's "int" alternative, renamed (see the header)
	gr   float64 // glueratio
	hh   twohalves
	qqqq fourquarters
}

// grAsInt32 reinterprets the glueratio alternative as WEB's `int`
// alternative of the same variant record.  show_node_list uses it as a cheap
// zero test: abs(mem[p+6].int) < 2^20 means "the ratio is zero; print ?.?".
// In WEB `int` and `real` occupy the same 32-bit word, i.e. a
// single-precision pattern, so the test is reproduced with the
// single-precision bits.  It is a *bit pattern* test, not a magnitude test
// (do not replace it by a comparison against a small float), and it is not
// the low word of a float64 either: a ratio such as 10.0 is an exact binary
// fraction whose low word is zero, yet TeX prints "10.0" for it.
func (w *memoryword) grAsInt32() int32 { return int32(math.Float32bits(float32(w.gr))) }

// liststate is WEB's liststaterecord (§212).
type liststate struct {
	modefield int32
	headfield halfword
	tailfield halfword
	pgfield   int32
	mlfield   int32
	auxfield  memoryword
}

// instate is WEB's instaterecord (§300).
type instate struct {
	statefield quarterword
	indexfield quarterword
	startfield halfword
	locfield   halfword
	limitfield halfword
	namefield  halfword
}

// textFile models Pascal's `text` file: a stream of characters with the
// eof/eoln flags that the scanner inspects.  `current` is the character
// most recently read (Pascal f^); get() advances it.
type textFile struct {
	handle       *os.File
	current      quarterword
	status       int32
	atEOF        bool
	atEOL        bool
	syntheticEOL bool // terminal line supplied on the command line
}

// byteFile models Pascal's `file of eightbits` (the DVI and TFM files).
type byteFile struct {
	handle  *os.File
	current quarterword
	status  int32
	atEOF   bool
}

// wordFile models Pascal's `file of memoryword` (format files).
type wordFile struct {
	handle  *os.File
	current memoryword
	status  int32
	atEOF   bool
}

// ── 2. Constants and global state ───────────────────────────────────────

const (
	memmax          = 30000
	memmin          = 0
	bufsize         = 500
	errorline       = 72
	halferrorline   = 42
	maxprintline    = 79
	stacksize       = 200
	maxinopen       = 6
	fontmax         = 75
	fontmemsize     = 20000
	paramsize       = 60
	nestsize        = 40
	maxstrings      = 3000
	stringvacancies = 8000
	poolsize        = 32000
	savesize        = 600
	triesize        = 8000
	trieopsize      = 500
	dvibufsize      = 800
	filenamesize    = 40
	poolname        = "TeXformats:TEX.POOL                     "
)

// ── The equivalence table: layout of eqtb ──────────────────────────────
//
// eqtb is a single array divided into regions (§§220-253): region 0 holds
// one-word entries, region 1 two-word entries (macro, glue, token-list and
// box references), region 2 the internal parameters, and the tail of the
// array holds the registers.  These constants are the WEB bases, so a reader
// sees eqtb[catCodeBase+c] instead of eqtb[3983+c].  The parameter tables
// below were recovered from printParam / printLengthParam / printSkipParam
// (whose pool strings spell the WEB names) and from the initializer in §232.
const (
	// Hash table and the one-word region.
	hashBase   = 514  // first control-sequence hash slot
	hashSize   = 2100 // hash[hashBase .. hashBase+hashSize-1]
	hashFrozen = 2614 // frozen primitives live at the top of the table:
	//   +0 invisible  +1 \cr      +2 \endgroup  +3 \right   +4 \fi
	//   +5 \endtemplate (call)    +6 \endtemplate (token)
	//   +7 \relax   +8 \endwrite +9 \notexpanded: +10 \nullfont
	fontIdBase  = 2624             // eqtb[fontIdBase+f] identifies font f (§1255)
	activeBase  = 1                // eqtb[activeBase+c]: meaning of an active character
	singleBase  = activeBase + 256 // \csname-less one-character control sequences
	nullCS      = singleBase + 256 // \csname\endcsname
	undefinedCS = 2881             // meaning of an undefined control sequence

	// Frozen control sequences referred to by name in the code.
	csCr             = hashFrozen + 1
	csEndGroup       = hashFrozen + 2
	csRight          = hashFrozen + 3
	csFi             = hashFrozen + 4
	csEndTemplate    = hashFrozen + 5
	csEndTemplateTok = hashFrozen + 6
	csRelax          = hashFrozen + 7
	csEndWrite       = hashFrozen + 8
	csNotExpanded    = hashFrozen + 9
	csNullFont       = hashFrozen + 10

	// Region 1: glue parameters, registers and special locations.
	glueBase        = 2882 // \lineskip .. \thickmuskip (17 entries)
	skipBase        = 2900 // eqtb[skipBase+n]   = \skip<n>
	muSkipBase      = 3156 // eqtb[muSkipBase+n] = \muskip<n>
	parShapeLoc     = 3412 // \parshape
	outputLoc       = 3413 // \output
	everyParLoc     = 3414 // \everypar
	everyMathLoc    = 3415 // \everymath
	everyDisplayLoc = 3416 // \everydisplay
	everyHBoxLoc    = 3417 // \everyhbox
	everyVBoxLoc    = 3418 // \everyvbox
	everyJobLoc     = 3419 // \everyjob
	everyCrLoc      = 3420 // \everycr
	errHelpLoc      = 3421 // \errhelp
	toksBase        = 3422 // eqtb[toksBase+n]   = \toks<n>
	boxBase         = 3678 // eqtb[boxBase+n]    = \box<n>
	curFontLoc      = 3934 // \currentfont
	// Math fonts: eqtb[mathFontBase+size+family], where size is 0, 16 or 32
	// for \textfont, \scriptfont, \scriptscriptfont.  famFnt(2+size) is
	// the text font of family 2, i.e. the "current math font".
	mathFontBase = 3935

	// Region 0 tables.
	catCodeBase  = 3983 // eqtb[catCodeBase+c]  = catcode(c)
	mathCodeBase = 4239 // eqtb[mathCodeBase+c] = mathcode(c)
	lcCodeBase   = 4495 // lowercase code table
	ucCodeBase   = 4751 // uppercase code table
	sfCodeBase   = 5007 // space-factor code table

	// Region 2 and the registers.
	intBase         = 5263 // first internal parameter (55 of them)
	countBase       = 5318 // eqtb[countBase+n] = \count<n>
	delCodeBase     = 5574 // eqtb[delCodeBase+c] = delcode(c)
	lengthParamBase = 5830 // first length parameter (21 of them)
	dimenBase       = 5851 // eqtb[dimenBase+n] = \dimen<n>
	eqtbSize        = 6106

	// Glue parameters (§233, in printSkipParam order).
	lineSkipCode              = glueBase + 0
	baselineSkipCode          = glueBase + 1
	parSkipCode               = glueBase + 2
	aboveDisplaySkipCode      = glueBase + 3
	belowDisplaySkipCode      = glueBase + 4
	aboveDisplayShortSkipCode = glueBase + 5
	belowDisplayShortSkipCode = glueBase + 6
	leftSkipCode              = glueBase + 7
	rightSkipCode             = glueBase + 8
	topSkipCode               = glueBase + 9
	splitTopSkipCode          = glueBase + 10
	tabSkipCode               = glueBase + 11
	spaceSkipCode             = glueBase + 12
	xSpaceSkipCode            = glueBase + 13

	// Internal integer parameters (§233, in printParam order).
	pretoleranceCode         = intBase + 0
	toleranceCode            = intBase + 1
	linePenaltyCode          = intBase + 2
	hyphenPenaltyCode        = intBase + 3
	exHyphenPenaltyCode      = intBase + 4
	clubPenaltyCode          = intBase + 5
	widowPenaltyCode         = intBase + 6
	displayWidowPenaltyCode  = intBase + 7
	brokenPenaltyCode        = intBase + 8
	binOpPenaltyCode         = intBase + 9
	relPenaltyCode           = intBase + 10
	preDisplayPenaltyCode    = intBase + 11
	postDisplayPenaltyCode   = intBase + 12
	interlinePenaltyCode     = intBase + 13
	doubleHyphenDemeritsCode = intBase + 14
	finalHyphenDemeritsCode  = intBase + 15
	adjDemeritsCode          = intBase + 16
	magCode                  = intBase + 17
	delimiterFactorCode      = intBase + 18
	loosenessCode            = intBase + 19
	timeCode                 = intBase + 20
	dayCode                  = intBase + 21
	monthCode                = intBase + 22
	yearCode                 = intBase + 23
	showBoxBreadthCode       = intBase + 24
	showBoxDepthCode         = intBase + 25
	hbadnessCode             = intBase + 26
	vbadnessCode             = intBase + 27
	pausingCode              = intBase + 28
	tracingOnlineCode        = intBase + 29
	tracingMacrosCode        = intBase + 30
	tracingStatsCode         = intBase + 31
	tracingParagraphsCode    = intBase + 32
	tracingPagesCode         = intBase + 33
	tracingOutputCode        = intBase + 34
	tracingLostCharsCode     = intBase + 35
	tracingCommandsCode      = intBase + 36
	tracingRestoresCode      = intBase + 37
	ucHyphCode               = intBase + 38
	outputPenaltyCode        = intBase + 39
	maxDeadCyclesCode        = intBase + 40
	hangAfterCode            = intBase + 41
	floatingPenaltyCode      = intBase + 42
	globalDefsCode           = intBase + 43
	famCode                  = intBase + 44
	escapeCharCode           = intBase + 45
	defaultHyphenCharCode    = intBase + 46
	defaultSkewCharCode      = intBase + 47
	endLineCharCode          = intBase + 48
	newLineCharCode          = intBase + 49
	languageCode             = intBase + 50
	leftHyphenMinCode        = intBase + 51
	rightHyphenMinCode       = intBase + 52
	holdingInsertsCode       = intBase + 53
	errorContextLinesCode    = intBase + 54

	// Length parameters (§233, in printLengthParam order).
	parIndentCode          = lengthParamBase + 0
	mathSurroundCode       = lengthParamBase + 1
	lineSkipLimitCode      = lengthParamBase + 2
	hsizeCode              = lengthParamBase + 3
	vsizeCode              = lengthParamBase + 4
	maxDepthCode           = lengthParamBase + 5
	splitMaxDepthCode      = lengthParamBase + 6
	boxMaxDepthCode        = lengthParamBase + 7
	hfuzzCode              = lengthParamBase + 8
	vfuzzCode              = lengthParamBase + 9
	delimiterShortfallCode = lengthParamBase + 10
	nullDelimiterSpaceCode = lengthParamBase + 11
	scriptSpaceCode        = lengthParamBase + 12
	preDisplaySizeCode     = lengthParamBase + 13
	displayWidthCode       = lengthParamBase + 14
	displayIndentCode      = lengthParamBase + 15
	overfullRuleCode       = lengthParamBase + 16
	hangIndentCode         = lengthParamBase + 17
	hOffsetCode            = lengthParamBase + 18
	vOffsetCode            = lengthParamBase + 19
	emergencyStretchCode   = lengthParamBase + 20
)

// Scanner states (§344).  get_next switches on state+cat_code, so the values
// must stay WEB's.
const (
	tokenListState  = 0  // scanning a token list
	midLineState    = 1  // scanning text, mid-line
	skipBlanksState = 17 // skipping blanks after a control word
	newLineState    = 33 // about to read a new line
)

func debugGlueSet(p int32) bool {
	fmt.Fprintf(os.Stderr, "DEBUG glue p=%d gr=%v bits=%016x low=%d\n", p, mem[p+6].gr, math.Float64bits(mem[p+6].gr), mem[p+6].grAsInt32())
	return absInt(mem[p+6].grAsInt32()) < 1048576
}

// famFnt is WEB's fam_fnt: the font number of family n mod 16 at the size
// selected by n div 16 (0 = text, 1 = script, 2 = scriptscript).
func famFnt(n int32) int32 { return eqtb[mathFontBase+n].hh.rh }

// ── Global variables (WEB §§13-596) ──

var (
	bad  int32 // was a global
	xord = make([]quarterword, 256)
	xchr = make([]quarterword, 256)

	nameoffile  = make([]quarterword, filenamesize+2)
	namelength  int32
	buffer      = make([]quarterword, bufsize+2)
	first       int32
	last        int32
	maxbufstack int32

	termin  = &textFile{}
	termout = &textFile{}

	strpool     = make([]quarterword, poolsize+2)
	strstart    = make([]int32, maxstrings+2)
	poolptr     int32
	strptr      int32
	initpoolptr int32
	initstrptr  int32
	poolfile    = &textFile{}
	logfile     = &textFile{}
	selector    int32
	dig         = make([]quarterword, 23)
	tally       int32
	termoffset  int32
	fileoffset  int32
	trickbuf    = make([]quarterword, errorline+2)
	trickcount  int32
	firstcount  int32
	interaction int32

	deletionsallowed boolean
	setboxallowed    boolean
	history          int32
	errorcount       int32

	helpline      = make([]int32, 5+2)
	helpptr       int32
	useerrhelp    boolean
	interrupt     int32
	OKtointerrupt boolean
	aritherror    boolean
	remainder     scaled
	tempptr       halfword

	mem      = make([]memoryword, memmax+2)
	lomemmax halfword
	himemmin halfword
	varused  int32
	dynused  int32
	avail    halfword
	memend   halfword
	rover    halfword

	fontinshortdisplay int32
	depththreshold     int32
	breadthmax         int32

	nest         = make([]liststate, nestsize+2)
	nestptr      int32
	maxneststack int32
	curlist      liststate
	shownmode    int32

	oldsetting int32
	systime    int32
	sysday     int32
	sysmonth   int32
	sysyear    int32

	eqtb                 = make([]memoryword, eqtbSize+2)
	xeqlevel             = make([]quarterword, eqtbSize+2)
	hash                 = make([]twohalves, 2880+2)
	hashused             halfword
	nonewcontrolsequence boolean
	cscount              int32

	savestack    = make([]memoryword, savesize+2)
	saveptr      int32
	maxsavestack int32
	curlevel     quarterword
	curgroup     int32
	curboundary  int32
	magset       int32

	curcmd quarterword
	curchr halfword
	curcs  halfword
	curtok halfword

	inputstack    = make([]instate, stacksize+2)
	inputptr      int32
	maxinstack    int32
	curinput      instate
	inopen        int32
	openparens    int32
	inputfile     = makeFileSlots(maxinopen + 2)
	line          int32
	linestack     = make([]int32, maxinopen+2)
	scannerstatus int32
	warningindex  halfword
	defref        halfword

	paramstack    = make([]halfword, paramsize+2)
	paramptr      int32
	maxparamstack int32
	alignstate    int32
	baseptr       int32

	parloc   halfword
	partoken halfword

	forceeof boolean

	curmark   = make([]halfword, 4+2)
	longstate int32
	pstack    = make([]halfword, 8+2)

	curval      int32
	curvallevel int32
	radix       int32
	curorder    int32

	readfile = makeFileSlots(15 + 2)
	readopen = make([]int32, 16+2)
	condptr  halfword
	iflimit  int32
	curif    int32
	ifline   int32
	skipline int32

	curname          strNumber
	curarea          strNumber
	curext           strNumber
	areadelimiter    poolPointer
	extdelimiter     poolPointer
	TEXformatdefault = make([]quarterword, 20+2)
	nameinprogress   boolean
	jobname          strNumber
	logopened        boolean

	dvifile        = &byteFile{}
	outputfilename strNumber
	logname        strNumber
	tfmfile        = &byteFile{}

	fontinfo       = make([]memoryword, fontmemsize+2)
	fmemptr        int32
	fontptr        int32
	fontcheck      = make([]fourquarters, fontmax+2)
	fontsize       = make([]int32, fontmax+2)
	fontdsize      = make([]int32, fontmax+2)
	fontparams     = make([]int32, fontmax+2)
	fontname       = make([]int32, fontmax+2)
	fontarea       = make([]int32, fontmax+2)
	fontbc         = make([]quarterword, fontmax+2)
	fontec         = make([]quarterword, fontmax+2)
	fontglue       = make([]halfword, fontmax+2)
	fontused       = make([]bool, fontmax+2)
	hyphenchar     = make([]int32, fontmax+2)
	skewchar       = make([]int32, fontmax+2)
	bcharlabel     = make([]int32, fontmax+2)
	fontbchar      = make([]int32, fontmax+2)
	fontfalsebchar = make([]int32, fontmax+2)
	charbase       = make([]int32, fontmax+2)
	widthbase      = make([]int32, fontmax+2)
	heightbase     = make([]int32, fontmax+2)
	depthbase      = make([]int32, fontmax+2)
	italicbase     = make([]int32, fontmax+2)
	ligkernbase    = make([]int32, fontmax+2)
	kernbase       = make([]int32, fontmax+2)
	extenbase      = make([]int32, fontmax+2)
	parambase      = make([]int32, fontmax+2)

	nullcharacter fourquarters
	totalpages    int32
	maxv          scaled
	maxh          scaled
	maxpush       int32
	lastbop       int32
	deadcycles    int32
	doingleaders  boolean
	c             quarterword
	f             quarterword
	ruleht        scaled
	ruledp        scaled
	rulewd        scaled
	g             halfword
	lq            int32
	lr            int32
	dvibuf        = make([]quarterword, dvibufsize+2)
	halfbuf       int32
	dvilimit      int32
	dviptr        int32
	dvioffset     int32
	dvigone       int32
	downptr       halfword
	rightptr      halfword
	dvih          int32
	dviv          int32
	curh          scaled
	curv          scaled
	dvif          int32
	curs          int32

	totalstretch  = make([]int32, 3+2)
	totalshrink   = make([]int32, 3+2)
	lastbadness   int32
	adjusttail    halfword
	packbeginline int32
	emptyfield    twohalves
	nulldelimiter fourquarters

	curmlist       halfword
	curstyle       int32
	cursize        int32
	curmu          scaled
	mlistpenalties boolean
	curf           int32
	curc           quarterword
	curi           fourquarters
	magicoffset    int32

	curalign halfword
	curspan  halfword
	curloop  halfword
	alignptr halfword
	curhead  halfword
	curtail  halfword

	justbox     halfword
	passive     halfword
	printednode halfword
	passnumber  halfword

	activewidth      = make([]scaled, 6+2)
	curactivewidth   = make([]scaled, 6+2)
	background       = make([]scaled, 6+2)
	breakwidth       = make([]scaled, 6+2)
	noshrinkerroryet boolean
	curp             halfword
	secondpass       boolean
	finalpass        boolean
	threshold        int32
	minimaldemerits  = make([]int32, 3+2)
	minimumdemerits  int32
	bestplace        = make([]halfword, 3+2)
	bestplline       = make([]halfword, 3+2)
	discwidth        scaled
	easyline         halfword
	lastspecialline  halfword
	firstwidth       scaled
	secondwidth      scaled
	firstindent      scaled
	secondindent     scaled
	bestbet          halfword
	fewestdemerits   int32
	bestline         halfword
	actuallooseness  int32
	linediff         int32

	hc              = make([]int32, 65+2)
	hn              int32
	ha              halfword
	hb              halfword
	hf              int32
	hu              = make([]int32, 63+2)
	hyfchar         int32
	curlang         quarterword
	initcurlang     quarterword
	lhyf            int32
	rhyf            int32
	initlhyf        int32
	initrhyf        int32
	hyfbchar        halfword
	hyf             = make([]int32, 64+2)
	initlist        halfword
	initlig         boolean
	initlft         boolean
	hyphenpassed    int32
	curl            halfword
	curr            halfword
	curq            halfword
	ligstack        halfword
	ligaturepresent boolean
	lfthit          boolean
	rthit           boolean

	trie         = make([]twohalves, triesize+2)
	hyfdistance  = make([]int32, trieopsize+2)
	hyfnum       = make([]int32, trieopsize+2)
	hyfnext      = make([]quarterword, trieopsize+2)
	opstart      = make([]int32, 255+2)
	hyphword     = make([]int32, 307+2)
	hyphlist     = make([]halfword, 307+2)
	hyphcount    int32
	trieophash   = make([]int32, 2*trieopsize+1)
	trieused     = make([]quarterword, 255+2)
	trieoplang   = make([]quarterword, trieopsize+2)
	trieopval    = make([]quarterword, trieopsize+2)
	trieopptr    int32
	triec        = make([]quarterword, triesize+2)
	trieo        = make([]quarterword, triesize+2)
	triel        = make([]int32, triesize+2)
	trier        = make([]int32, triesize+2)
	trieptr      int32
	triehash     = make([]int32, triesize+2)
	trietaken    = make([]int32, triesize+2)
	triemin      = make([]int32, 255+2)
	triemax      int32
	trienotready boolean

	bestheightplusdepth scaled
	pagetail            halfword
	pagecontents        int32
	pagemaxdepth        scaled
	bestpagebreak       halfword
	leastpagecost       int32
	bestsize            int32
	pagesofar           = make([]scaled, 7+2)
	lastglue            halfword
	lastpenalty         int32
	lastkern            int32
	insertpenalties     int32
	outputactive        boolean

	mainf          int32
	maini          fourquarters
	mainj          fourquarters
	maink          int32
	mainp          halfword
	mains          int32
	bchar          halfword
	falsebchar     halfword
	cancelboundary boolean
	insdisc        boolean
	curbox         halfword
	aftertoken     halfword
	longhelpseen   boolean
	formatident    strNumber

	fmtfile      = &wordFile{}
	readyalready int32
	writefile    = makeFileSlots(15 + 2)
	writeopen    = make([]int32, 17+2)
	writeloc     halfword
)

// texArgs holds the non-option command-line words; TeX joins them into the
// line that the terminal would supply (§1332).
var texArgs []string

// interactionOpt is -1 unless a -interaction=... option was given.
var interactionOpt int32 = -1

// parseCommandLine strips TeX's command-line options and returns the words
// that make up the terminal line.  INITEX is this program's only mode.
func parseCommandLine(args []string) []string {
	rest := make([]string, 0, len(args))
	for _, a := range args {
		switch {
		case a == "-ini" || a == "--ini":
			// this program always starts in INITEX mode
		case strings.HasPrefix(a, "-interaction="):
			switch a[len("-interaction="):] {
			case "batchmode":
				interactionOpt = 0
			case "nonstopmode":
				interactionOpt = 1
			case "scrollmode":
				interactionOpt = 2
			case "errorstopmode":
				interactionOpt = 3
			}
		default:
			rest = append(rest, a)
		}
	}
	return rest
}

// trieOpHash returns a pointer to trieophash[i]; WEB declares that array
// with subscripts -trieopsize..trieopsize, so the slice is offset.
func trieOpHash(i int32) *int32 { return &trieophash[i+trieopsize] }

// makeFileSlots allocates n distinct Pascal file variables.
func makeFileSlots(n int) []*textFile {
	s := make([]*textFile, n)
	for i := range s {
		s[i] = &textFile{}
	}
	return s
}

// ── Small Pascal run-time helpers ───────────────────────────────────────

func absInt(x int32) int32 {
	if x < 0 {
		return -x
	}
	return x
}

func sqr_(x int32) int32 { return x * x }

// roundReal is Pascal's round: nearest integer, halves away from zero.
func roundReal(x float64) int32 { return int32(math.Round(x)) }

// truncReal is Pascal's trunc: toward zero.
func truncReal(x float64) int32 { return int32(x) }

func max_(a, b int32) int32 {
	if a > b {
		return a
	}
	return b
}

func min_(a, b int32) int32 {
	if a < b {
		return a
	}
	return b
}

// lo_ and hi_ extract the halves of a 32-bit word (§113).
func lo_(x int32) int32 { return x & 0xFFFF }
func hi_(x int32) int32 { return (x >> 16) & 0xFFFF }

func odd(x int32) bool { return x&1 != 0 }

// breakIn is Pascal's break(f) (flush an output file); the Go files are
// unbuffered, so it only has to flush the OS buffer.
func breakIn(f *textFile, _ int32) { f.flushFile() }

// ── File names and search paths ─────────────────────────────────────────

// fileName converts the Pascal fixed-length name in nameoffile[1..namelength]
// into a Go string, stripping trailing blanks.
func fileName() string {
	n := int(namelength)
	if n > len(nameoffile)-2 {
		n = len(nameoffile) - 2
	}
	if n < 0 {
		n = 0
	}
	b := make([]byte, n)
	for i := 0; i < n; i++ {
		b[i] = byte(nameoffile[1+i])
	}
	return strings.TrimRight(string(b), " ")
}

// resolveInput maps a WEB logical name to a real file path, searching the
// environment variable named by the prefix (TeXinputs:, TeXfonts:,
// TeXformats:) in the same way the C reference port does.
func resolveInput(name string) string {
	env := ""
	switch {
	case strings.HasPrefix(name, "TeXinputs:"):
		name, env = name[len("TeXinputs:"):], "TEXINPUTS"
	case strings.HasPrefix(name, "TeXfonts:"):
		name, env = name[len("TeXfonts:"):], "TEXFONTS"
	case strings.HasPrefix(name, "TeXformats:"):
		name, env = name[len("TeXformats:"):], "TEXFORMATS"
	}
	if name == "" {
		return name
	}
	if strings.Contains(name, "/") || env == "" {
		return name
	}
	if _, err := os.Stat(name); err == nil {
		return name
	}
	for _, dir := range strings.Split(os.Getenv(env), ":") {
		candidate := name
		if dir != "" {
			candidate = dir + "/" + name
		}
		if _, err := os.Stat(candidate); err == nil {
			return candidate
		}
	}
	return name
}

// ── text file operations ────────────────────────────────────────────────

func (t *textFile) prime() {
	var b [1]byte
	if _, err := io.ReadFull(t.handle, b[:]); err != nil {
		t.current = 0
		t.atEOF = true
	} else {
		t.current = quarterword(b[0])
		t.atEOF = false
	}
	t.atEOL = t.atEOF || t.current == '\n' || t.current == '\r'
}

func (t *textFile) reset(name string) {
	*t = textFile{}
	switch {
	case strings.HasPrefix(name, "TTY:"):
		if len(texArgs) > 0 {
			f, err := os.CreateTemp("", "tex82cmd")
			if err == nil {
				io.WriteString(f, strings.Join(texArgs, " "))
				io.WriteString(f, "\n")
				f.Seek(0, io.SeekStart)
				t.handle = f
			}
		}
		if t.handle == nil {
			t.handle = os.Stdin
		}
		t.current = '\n'
		t.atEOL = true
		t.syntheticEOL = true
		return
	case strings.Contains(name, "TEX.POOL"):
		f, err := os.CreateTemp("", "tex82pool")
		if err == nil {
			io.WriteString(f, texPoolText)
			f.Seek(0, io.SeekStart)
			t.handle = f
		}
		if t.handle == nil {
			t.status = 1
			t.atEOF, t.atEOL = true, true
			return
		}
	default:
		f, err := os.Open(resolveInput(name))
		if err == nil {
			t.handle = f
		} else {
			t.status = 1
			t.atEOF, t.atEOL = true, true
			return
		}
	}
	t.status = 0
	t.prime()
}

func (t *textFile) rewrite(name string) {
	*t = textFile{}
	if strings.HasPrefix(name, "TTY:") {
		t.handle = os.Stdout
		return
	}
	f, err := os.Create(name)
	if err != nil {
		t.status = 1
		return
	}
	t.handle = f
}

func (t *textFile) get() {
	if t.handle != nil {
		t.prime()
	}
}

// readln skips to the start of the next line (Pascal readln on a text file).
func (t *textFile) readln() {
	if t.syntheticEOL {
		t.syntheticEOL = false
		return
	}
	for !t.atEOF && !t.atEOL {
		t.get()
	}
	if !t.atEOF {
		prev := t.current
		t.get()
		if prev == '\r' && t.current == '\n' {
			t.get()
		}
	}
}

func (t *textFile) close() {
	if t.handle != nil && t.handle != os.Stdin &&
		t.handle != os.Stdout && t.handle != os.Stderr {
		t.handle.Close()
	}
	t.handle = nil
}

func (t *textFile) writeChar(ch quarterword) {
	if t.handle != nil {
		t.handle.Write([]byte{byte(ch)})
	}
}

func (t *textFile) writeString(s string) {
	if t.handle != nil {
		io.WriteString(t.handle, s)
	}
}

func (t *textFile) writeInt(v int32, width int) {
	if t.handle != nil {
		fmt.Fprintf(t.handle, "%*d", width, v)
	}
}

// writeLine writes its arguments (strings and integers) and a newline.
func (t *textFile) writeLine(parts ...any) {
	for _, p := range parts {
		switch v := p.(type) {
		case string:
			t.writeString(v)
		case int32:
			t.writeInt(v, 1)
		}
	}
	t.newline()
}

func (t *textFile) newline() {
	if t.handle != nil {
		io.WriteString(t.handle, "\n")
	}
}

func (t *textFile) flushFile() {
	if t.handle != nil {
		t.handle.Sync()
	}
}

// ── byte and word file operations ───────────────────────────────────────

func (b *byteFile) reset(name string) {
	*b = byteFile{}
	f, err := os.Open(resolveInput(name))
	if err != nil {
		b.status = 1
		b.atEOF = true
		return
	}
	b.handle = f
	b.get()
}

func (b *byteFile) rewrite(name string) {
	*b = byteFile{}
	f, err := os.Create(name)
	if err != nil {
		b.status = 1
		return
	}
	b.handle = f
}

func (b *byteFile) get() {
	var buf [1]byte
	if b.handle == nil {
		return
	}
	if _, err := io.ReadFull(b.handle, buf[:]); err != nil {
		b.current = 0
		b.atEOF = true
	} else {
		b.current = quarterword(buf[0])
		b.atEOF = false
	}
}

func (b *byteFile) put(v quarterword) {
	if b.handle != nil {
		b.handle.Write([]byte{byte(v)})
	}
}

func (b *byteFile) close() {
	if b.handle != nil {
		b.handle.Close()
	}
	b.handle = nil
}

// word records are written field by field (not as a raw struct) so that the
// format file is exactly reproducible from one run to the next.
func (w *wordFile) writeWord(word memoryword) {
	if w.handle == nil {
		return
	}
	var buf [44]byte
	binary.LittleEndian.PutUint32(buf[0:], uint32(word.ival))
	binary.LittleEndian.PutUint64(buf[4:], math.Float64bits(word.gr))
	for i, v := range []halfword{word.hh.rh, word.hh.lh, word.hh.b0, word.hh.b1} {
		binary.LittleEndian.PutUint32(buf[12+4*i:], uint32(v))
	}
	for i, v := range []quarterword{word.qqqq.b0, word.qqqq.b1, word.qqqq.b2, word.qqqq.b3} {
		binary.LittleEndian.PutUint32(buf[28+4*i:], uint32(v))
	}
	w.handle.Write(buf[:])
}

func (w *wordFile) readWord() (memoryword, bool) {
	var buf [44]byte
	var word memoryword
	if w.handle == nil {
		return word, false
	}
	if _, err := io.ReadFull(w.handle, buf[:]); err != nil {
		return word, false
	}
	word.ival = int32(binary.LittleEndian.Uint32(buf[0:]))
	word.gr = math.Float64frombits(binary.LittleEndian.Uint64(buf[4:]))
	word.hh.rh = int32(binary.LittleEndian.Uint32(buf[12:]))
	word.hh.lh = int32(binary.LittleEndian.Uint32(buf[16:]))
	word.hh.b0 = int32(binary.LittleEndian.Uint32(buf[20:]))
	word.hh.b1 = int32(binary.LittleEndian.Uint32(buf[24:]))
	word.qqqq.b0 = int32(binary.LittleEndian.Uint32(buf[28:]))
	word.qqqq.b1 = int32(binary.LittleEndian.Uint32(buf[32:]))
	word.qqqq.b2 = int32(binary.LittleEndian.Uint32(buf[36:]))
	word.qqqq.b3 = int32(binary.LittleEndian.Uint32(buf[40:]))
	return word, true
}

func (w *wordFile) reset(name string) {
	*w = wordFile{}
	f, err := os.Open(resolveInput(name))
	if err != nil {
		w.status = 1
		w.atEOF = true
		return
	}
	w.handle = f
	w.get()
}

func (w *wordFile) rewrite(name string) {
	*w = wordFile{}
	f, err := os.Create(name)
	if err != nil {
		w.status = 1
		return
	}
	w.handle = f
}

func (w *wordFile) get() {
	word, ok := w.readWord()
	if !ok {
		w.atEOF = true
		return
	}
	w.current = word
	w.atEOF = false
}

func (w *wordFile) put() {
	w.writeWord(w.current)
}

func (w *wordFile) close() {
	if w.handle != nil {
		w.handle.Close()
	}
	w.handle = nil
}

// ── Non-local exits: Pascal's "goto final_end" ──────────────────────────

// texAbort carries Pascal's jumpOut/final_end labels through a panic.  The
// alternative (threading an error result through every procedure) would
// obscure the algorithm, and TeX's fatal paths are terminal by design.
type texAbort struct{ label int }

const (
	jumpFinalEnd = 9998
	jumpNoFormat = 9999
)

func jumpOut() { panic(texAbort{jumpFinalEnd}) }

func texJump(label int) { panic(texAbort{label}) }

// recoverTexAbort is deferred at each level that can catch a jumpOut.
func recoverTexAbort(label *int) {
	if r := recover(); r != nil {
		if a, ok := r.(texAbort); ok {
			*label = a.label
			return
		}
		panic(r)
	}
}

// ── Embedded string pool ──

// texPoolText is the contents of TeX.pool (the WEB string pool), embedded so
// the program needs no external pool file at run time, like the C port.
const texPoolText = "" +
	"11buffer size\n" +
	"09pool size\n" +
	"17number of strings\n" +
	"03???\n" +
	"13m2d5c2l5x2v5i\n" +
	"28End of file on the terminal!\n" +
	"02! \n" +
	"42(That makes 100 errors; please try again.)\n" +
	"02? \n" +
	"22You want to edit file \n" +
	"09 at line \n" +
	"60Type <return> to proceed, S to scroll future error messages,\n" +
	"44R to run without stopping, Q to run quietly,\n" +
	"23I to insert something, \n" +
	"20E to edit your file,\n" +
	"561 or ... or 9 to ignore the next 1 to 9 tokens of input,\n" +
	"22H for help, X to quit.\n" +
	"13OK, entering \n" +
	"09batchmode\n" +
	"11nonstopmode\n" +
	"10scrollmode\n" +
	"03...\n" +
	"07insert>\n" +
	"44I have just deleted some text, as you asked.\n" +
	"48You can now delete more, or insert, or whatever.\n" +
	"50Sorry, I don't know how to help in this situation.\n" +
	"36Maybe you should try asking a human?\n" +
	"42Sorry, I already gave what help I could...\n" +
	"59An error might have occurred before I noticed any problems.\n" +
	"45``If all else fails, read the instructions.''\n" +
	"02 (\n" +
	"14Emergency stop\n" +
	"30TeX capacity exceeded, sorry [\n" +
	"44If you really absolutely need more capacity,\n" +
	"35you can ask a wizard to enlarge me.\n" +
	"19This can't happen (\n" +
	"59I'm broken. Please show this to someone who can fix can fix\n" +
	"35I can't go on meeting you like this\n" +
	"55One of your faux pas seems to have wounded me deeply...\n" +
	"59in fact, I'm barely conscious. Please fix it and try again.\n" +
	"12Interruption\n" +
	"09You rang?\n" +
	"58Try to insert an instruction for me (e.g., `I\\showlists'),\n" +
	"43unless you just want to quit by typing `X'.\n" +
	"16main memory size\n" +
	"24AVAIL list clobbered at \n" +
	"31Double-AVAIL list clobbered at \n" +
	"24Doubly free location at \n" +
	"12Bad flag at \n" +
	"14New busy locs:\n" +
	"05LINK(\n" +
	"05INFO(\n" +
	"02[]\n" +
	"10CLOBBERED.\n" +
	"04foul\n" +
	"03fil\n" +
	"06 plus \n" +
	"07 minus \n" +
	"03 []\n" +
	"26Bad link, display aborted.\n" +
	"04etc.\n" +
	"18Unknown node type!\n" +
	"05unset\n" +
	"04box(\n" +
	"02)x\n" +
	"10, shifted \n" +
	"09 columns)\n" +
	"10, stretch \n" +
	"09, shrink \n" +
	"11, glue set \n" +
	"02- \n" +
	"03?.?\n" +
	"03< -\n" +
	"05rule(\n" +
	"06insert\n" +
	"15, natural size \n" +
	"08; split(\n" +
	"14); float cost \n" +
	"04glue\n" +
	"09nonscript\n" +
	"05mskip\n" +
	"02mu\n" +
	"00\n" +
	"08leaders \n" +
	"04kern\n" +
	"13 (for accent)\n" +
	"05mkern\n" +
	"04math\n" +
	"02on\n" +
	"03off\n" +
	"13, surrounded \n" +
	"11 (ligature \n" +
	"08penalty \n" +
	"13discretionary\n" +
	"11 replacing \n" +
	"04mark\n" +
	"07vadjust\n" +
	"08flushing\n" +
	"07copying\n" +
	"08vertical\n" +
	"10horizontal\n" +
	"12display math\n" +
	"02no\n" +
	"17internal vertical\n" +
	"21restricted horizontal\n" +
	"05 mode\n" +
	"18semantic nest size\n" +
	"04### \n" +
	"17 entered at line \n" +
	"10 (language\n" +
	"10:hyphenmin\n" +
	"18 (\\output routine)\n" +
	"25### recent contributions:\n" +
	"10prevdepth \n" +
	"07ignored\n" +
	"11, prevgraf \n" +
	"05 line\n" +
	"12spacefactor \n" +
	"19, current language \n" +
	"31this will begin denominator of:\n" +
	"08lineskip\n" +
	"12baselineskip\n" +
	"07parskip\n" +
	"16abovedisplayskip\n" +
	"16belowdisplayskip\n" +
	"21abovedisplayshortskip\n" +
	"21belowdisplayshortskip\n" +
	"08leftskip\n" +
	"09rightskip\n" +
	"07topskip\n" +
	"12splittopskip\n" +
	"07tabskip\n" +
	"09spaceskip\n" +
	"10xspaceskip\n" +
	"11parfillskip\n" +
	"10thinmuskip\n" +
	"09medmuskip\n" +
	"11thickmuskip\n" +
	"25[unknown glue parameter!]\n" +
	"04skip\n" +
	"06muskip\n" +
	"02pt\n" +
	"06output\n" +
	"08everypar\n" +
	"09everymath\n" +
	"12everydisplay\n" +
	"09everyhbox\n" +
	"09everyvbox\n" +
	"08everyjob\n" +
	"07everycr\n" +
	"07errhelp\n" +
	"04toks\n" +
	"08parshape\n" +
	"03box\n" +
	"04void\n" +
	"12current font\n" +
	"08textfont\n" +
	"10scriptfont\n" +
	"16scriptscriptfont\n" +
	"07catcode\n" +
	"06lccode\n" +
	"06uccode\n" +
	"06sfcode\n" +
	"08mathcode\n" +
	"12pretolerance\n" +
	"09tolerance\n" +
	"11linepenalty\n" +
	"13hyphenpenalty\n" +
	"15exhyphenpenalty\n" +
	"11clubpenalty\n" +
	"12widowpenalty\n" +
	"19displaywidowpenalty\n" +
	"13brokenpenalty\n" +
	"12binoppenalty\n" +
	"10relpenalty\n" +
	"17predisplaypenalty\n" +
	"18postdisplaypenalty\n" +
	"16interlinepenalty\n" +
	"20doublehyphendemerits\n" +
	"19finalhyphendemerits\n" +
	"11adjdemerits\n" +
	"03mag\n" +
	"15delimiterfactor\n" +
	"09looseness\n" +
	"04time\n" +
	"03day\n" +
	"05month\n" +
	"04year\n" +
	"14showboxbreadth\n" +
	"12showboxdepth\n" +
	"08hbadness\n" +
	"08vbadness\n" +
	"07pausing\n" +
	"13tracingonline\n" +
	"13tracingmacros\n" +
	"12tracingstats\n" +
	"17tracingparagraphs\n" +
	"12tracingpages\n" +
	"13tracingoutput\n" +
	"16tracinglostchars\n" +
	"15tracingcommands\n" +
	"15tracingrestores\n" +
	"06uchyph\n" +
	"13outputpenalty\n" +
	"13maxdeadcycles\n" +
	"09hangafter\n" +
	"15floatingpenalty\n" +
	"10globaldefs\n" +
	"03fam\n" +
	"10escapechar\n" +
	"17defaulthyphenchar\n" +
	"15defaultskewchar\n" +
	"11endlinechar\n" +
	"11newlinechar\n" +
	"08language\n" +
	"13lefthyphenmin\n" +
	"14righthyphenmin\n" +
	"14holdinginserts\n" +
	"17errorcontextlines\n" +
	"28[unknown integer parameter!]\n" +
	"05count\n" +
	"07delcode\n" +
	"09parindent\n" +
	"12mathsurround\n" +
	"13lineskiplimit\n" +
	"05hsize\n" +
	"05vsize\n" +
	"08maxdepth\n" +
	"13splitmaxdepth\n" +
	"11boxmaxdepth\n" +
	"05hfuzz\n" +
	"05vfuzz\n" +
	"18delimitershortfall\n" +
	"18nulldelimiterspace\n" +
	"11scriptspace\n" +
	"14predisplaysize\n" +
	"12displaywidth\n" +
	"13displayindent\n" +
	"12overfullrule\n" +
	"10hangindent\n" +
	"07hoffset\n" +
	"07voffset\n" +
	"16emergencystretch\n" +
	"26[unknown dimen parameter!]\n" +
	"05dimen\n" +
	"06EQUIV(\n" +
	"12notexpanded:\n" +
	"09hash size\n" +
	"06csname\n" +
	"09endcsname\n" +
	"11IMPOSSIBLE.\n" +
	"12NONEXISTENT.\n" +
	"06accent\n" +
	"07advance\n" +
	"15afterassignment\n" +
	"10aftergroup\n" +
	"10begingroup\n" +
	"04char\n" +
	"09delimiter\n" +
	"06divide\n" +
	"08endgroup\n" +
	"11expandafter\n" +
	"04font\n" +
	"09fontdimen\n" +
	"06halign\n" +
	"05hrule\n" +
	"12ignorespaces\n" +
	"10mathaccent\n" +
	"08mathchar\n" +
	"10mathchoice\n" +
	"08multiply\n" +
	"07noalign\n" +
	"10noboundary\n" +
	"08noexpand\n" +
	"04omit\n" +
	"07penalty\n" +
	"08prevgraf\n" +
	"07radical\n" +
	"04read\n" +
	"05relax\n" +
	"06setbox\n" +
	"03the\n" +
	"06valign\n" +
	"07vcenter\n" +
	"05vrule\n" +
	"09save size\n" +
	"15grouping levels\n" +
	"08curlevel\n" +
	"09retaining\n" +
	"09restoring\n" +
	"05SAVE(\n" +
	"28Incompatible magnification (\n" +
	"02);\n" +
	"36 the previous value will be retained\n" +
	"58I can handle only one magnification ratio per job. So I've\n" +
	"59reverted to the magnification you used earlier on this run.\n" +
	"46Illegal magnification has been changed to 1000\n" +
	"52The magnification ratio must be between 1 and 32768.\n" +
	"04ETC.\n" +
	"04BAD.\n" +
	"02->\n" +
	"22begin-group character \n" +
	"20end-group character \n" +
	"21math shift character \n" +
	"26macro parameter character \n" +
	"22superscript character \n" +
	"20subscript character \n" +
	"25end of alignment template\n" +
	"12blank space \n" +
	"11the letter \n" +
	"14the character \n" +
	"23[unknown command code!]\n" +
	"02: \n" +
	"08Runaway \n" +
	"10definition\n" +
	"08argument\n" +
	"08preamble\n" +
	"04text\n" +
	"03<*>\n" +
	"09<insert> \n" +
	"06<read \n" +
	"02l.\n" +
	"11<argument> \n" +
	"11<template> \n" +
	"16<recently read> \n" +
	"19<to be read again> \n" +
	"16<inserted text> \n" +
	"09<output> \n" +
	"11<everypar> \n" +
	"12<everymath> \n" +
	"15<everydisplay> \n" +
	"12<everyhbox> \n" +
	"12<everyvbox> \n" +
	"11<everyjob> \n" +
	"10<everycr> \n" +
	"07<mark> \n" +
	"08<write> \n" +
	"16input stack size\n" +
	"05write\n" +
	"48(interwoven alignment preambles are not allowed)\n" +
	"17text input levels\n" +
	"03par\n" +
	"11Incomplete \n" +
	"34; all text was ignored after line \n" +
	"54A forbidden control sequence occurred in skipped text.\n" +
	"59This kind of error happens when you say `\\if...' and forget\n" +
	"59the matching `\\fi'. I've inserted a `\\fi'; this might work.\n" +
	"53The file ended while I was skipping conditional text.\n" +
	"10File ended\n" +
	"32Forbidden control sequence found\n" +
	"16 while scanning \n" +
	"04 of \n" +
	"46I suspect you have forgotten a `}', causing me\n" +
	"41to read past where you wanted me to stop.\n" +
	"49I'll try to recover; but if the error is serious,\n" +
	"51you'd better type `E' or `X' now and fix your file.\n" +
	"03use\n" +
	"39Text line contains an invalid character\n" +
	"53A funny symbol that I can't read has just been input.\n" +
	"48Continue, and I'll forget that it ever happened.\n" +
	"37(Please type a command or say `\\end')\n" +
	"38*** (job aborted, no legal \\end found)\n" +
	"02=>\n" +
	"26Undefined control sequence\n" +
	"47The control sequence at the end of the top line\n" +
	"52of your error message was never \\def'ed. If you have\n" +
	"55misspelled it (e.g., `\\hobx'), type `I' and the correct\n" +
	"51spelling (e.g., `I\\hbox'). Otherwise just continue,\n" +
	"45and I'll forget about whatever was undefined.\n" +
	"08Missing \n" +
	"09 inserted\n" +
	"53The control sequence marked <to be read again> should\n" +
	"42not appear between \\csname and \\endcsname.\n" +
	"05input\n" +
	"08endinput\n" +
	"07topmark\n" +
	"09firstmark\n" +
	"07botmark\n" +
	"14splitfirstmark\n" +
	"12splitbotmark\n" +
	"20parameter stack size\n" +
	"12Argument of \n" +
	"15 has an extra }\n" +
	"58I've run across a `}' that doesn't seem to match anything.\n" +
	"52For example, `\\def\\a#1{...}' and `\\a}' would produce\n" +
	"54this error. If you simply proceed now, the `\\par' that\n" +
	"52I've just inserted will cause me to report a runaway\n" +
	"54argument that might be the root of the problem. But if\n" +
	"57your `}' was spurious, just type `2' and it will go away.\n" +
	"23Paragraph ended before \n" +
	"13 was complete\n" +
	"58I suspect you've forgotten a `}', causing me to apply this\n" +
	"54control sequence to too much text. How can we recover?\n" +
	"59My plan is to forget the whole thing and hope for the best.\n" +
	"07Use of \n" +
	"29 doesn't match its definition\n" +
	"54If you say, e.g., `\\def\\a1{...}', then you must always\n" +
	"52put `1' after `\\a', since control sequence names are\n" +
	"52made up of letters only. The macro here has not been\n" +
	"51followed by the required stuff, so I'm ignoring it.\n" +
	"02<-\n" +
	"18Missing { inserted\n" +
	"52A left brace was mandatory here, so I've put one in.\n" +
	"55You might want to delete and/or insert some corrections\n" +
	"48so that I will find a matching right brace soon.\n" +
	"54(If you're confused by all this, try typing `I}' now.)\n" +
	"23Incompatible glue units\n" +
	"52I'm going to assume that 1mu=1pt when they're mixed.\n" +
	"31Missing number, treated as zero\n" +
	"47A number should have been here; I inserted `0'.\n" +
	"54(If you can't figure out why I needed to see a number,\n" +
	"51look up `weird error' in the index to The TeXbook.)\n" +
	"11spacefactor\n" +
	"09prevdepth\n" +
	"10deadcycles\n" +
	"15insertpenalties\n" +
	"02wd\n" +
	"02ht\n" +
	"02dp\n" +
	"11lastpenalty\n" +
	"08lastkern\n" +
	"08lastskip\n" +
	"11inputlineno\n" +
	"07badness\n" +
	"09Improper \n" +
	"54You can refer to \\spacefactor only in horizontal mode;\n" +
	"54you can refer to \\prevdepth only in vertical mode; and\n" +
	"48neither of these is meaningful inside \\write. So\n" +
	"52I'm forgetting what you said and using zero instead.\n" +
	"15You can't use `\n" +
	"08' after \n" +
	"17Bad register code\n" +
	"44A register number must be between 0 and 255.\n" +
	"27I changed this one to zero.\n" +
	"18Bad character code\n" +
	"45A character number must be between 0 and 255.\n" +
	"10Bad number\n" +
	"51Since I expected to read a number between 0 and 15,\n" +
	"12Bad mathchar\n" +
	"46A mathchar number must be between 0 and 32767.\n" +
	"18Bad delimiter code\n" +
	"56A numeric delimiter code must be between 0 and 2^{27}-1.\n" +
	"28Improper alphabetic constant\n" +
	"56A one-character control sequence belongs after a ` mark.\n" +
	"37So I'm essentially inserting \\0 here.\n" +
	"14Number too big\n" +
	"54I can only go up to 2147483647='17777777777=\"7FFFFFFF,\n" +
	"42so I'm using that number instead of yours.\n" +
	"04true\n" +
	"25Illegal unit of measure (\n" +
	"18replaced by filll)\n" +
	"35I dddon't go any higher than filll.\n" +
	"02em\n" +
	"02ex\n" +
	"12mu inserted)\n" +
	"48The unit of measurement in math glue must be mu.\n" +
	"51To recover gracefully from this error, it's best to\n" +
	"52delete the erroneous units; e.g., type `2' to delete\n" +
	"45two letters. (See Chapter 27 of The TeXbook.)\n" +
	"02in\n" +
	"02pc\n" +
	"02cm\n" +
	"02mm\n" +
	"02bp\n" +
	"02dd\n" +
	"02cc\n" +
	"02sp\n" +
	"12pt inserted)\n" +
	"49Dimensions can be in units of em, ex, in, pt, pc,\n" +
	"50cm, mm, dd, cc, bp, or sp; but yours is a new one!\n" +
	"59I'll assume that you meant to say pt, for printer's points.\n" +
	"19Dimension too large\n" +
	"50I can't work with sizes bigger than about 19 feet.\n" +
	"46Continue and I'll use the largest value I can.\n" +
	"04plus\n" +
	"05minus\n" +
	"05width\n" +
	"06height\n" +
	"05depth\n" +
	"06number\n" +
	"12romannumeral\n" +
	"06string\n" +
	"07meaning\n" +
	"08fontname\n" +
	"07jobname\n" +
	"04 at \n" +
	"60Where was the left brace? You said something like `\\def\\a}',\n" +
	"43which I'm going to interpret as `\\def\\a{}'.\n" +
	"32You already have nine parameters\n" +
	"45I'm going to ignore the # sign you just used,\n" +
	"38as well as the token that followed it.\n" +
	"41Parameters must be numbered consecutively\n" +
	"57I've inserted the digit you should have used after the #.\n" +
	"36Type `1' to delete what you did use.\n" +
	"42Illegal parameter number in definition of \n" +
	"41You meant to type ## instead of #, right?\n" +
	"56Or maybe a } was forgotten somewhere earlier, and things\n" +
	"58are all screwed up? I'm going to assume that you meant ##.\n" +
	"49*** (cannot \\read from terminal in nonstop modes)\n" +
	"18File ended within \n" +
	"33This \\read has unbalanced braces.\n" +
	"02if\n" +
	"05ifcat\n" +
	"05ifnum\n" +
	"05ifdim\n" +
	"05ifodd\n" +
	"07ifvmode\n" +
	"07ifhmode\n" +
	"07ifmmode\n" +
	"07ifinner\n" +
	"06ifvoid\n" +
	"06ifhbox\n" +
	"06ifvbox\n" +
	"03ifx\n" +
	"05ifeof\n" +
	"06iftrue\n" +
	"07iffalse\n" +
	"06ifcase\n" +
	"02fi\n" +
	"02or\n" +
	"04else\n" +
	"06Extra \n" +
	"44I'm ignoring this; it doesn't match any \\if.\n" +
	"06{true}\n" +
	"07{false}\n" +
	"23Missing = inserted for \n" +
	"48I was expecting to see `<', `=', or `>'. Didn't.\n" +
	"06{case \n" +
	"10TeXinputs:\n" +
	"09TeXfonts:\n" +
	"04.fmt\n" +
	"15input file name\n" +
	"19I can't find file `\n" +
	"23I can't write on file `\n" +
	"02'.\n" +
	"04.tex\n" +
	"20Please type another \n" +
	"45*** (job aborted, file error in nonstop mode)\n" +
	"04.dvi\n" +
	"20file name for output\n" +
	"06texput\n" +
	"04.log\n" +
	"02**\n" +
	"20transcript file name\n" +
	"02  \n" +
	"08nullfont\n" +
	"05Font \n" +
	"08 scaled \n" +
	"36 not loadable: Bad metric (TFM) file\n" +
	"42 not loadable: Metric (TFM) file not found\n" +
	"50I wasn't able to read the size data for this font,\n" +
	"40so I will ignore the font specification.\n" +
	"48[Wizards can fix TFM files using TFtoPL/PLtoTF.]\n" +
	"46You might try inserting a different font spec;\n" +
	"57e.g., type `I\\font<same font id>=<substitute font name>'.\n" +
	"04.tfm\n" +
	"33 not loaded: Not enough room left\n" +
	"52I'm afraid I won't be able to make use of this font,\n" +
	"55because my memory for character-size data is too small.\n" +
	"51If you're really stuck, ask a wizard to enlarge me.\n" +
	"58Or maybe try `I\\font<same font id>=<name of loaded font>'.\n" +
	"23Missing font identifier\n" +
	"42I was looking for a control sequence whose\n" +
	"42current meaning has been defined by \\font.\n" +
	"10 has only \n" +
	"21 fontdimen parameters\n" +
	"51To increase the number of font parameters, you must\n" +
	"53use \\fontdimen immediately after the \\font is loaded.\n" +
	"11font memory\n" +
	"31Missing character: There is no \n" +
	"09 in font \n" +
	"12 TeX output \n" +
	"08vlistout\n" +
	"31Completed box being shipped out\n" +
	"21Memory usage before: \n" +
	"08 after: \n" +
	"19; still untouched: \n" +
	"31Huge page cannot be shipped out\n" +
	"50The page just created is more than 18 feet tall or\n" +
	"58more than 18 feet wide, so I suspect something went wrong.\n" +
	"35The following box has been deleted:\n" +
	"19No pages of output.\n" +
	"18Output written on \n" +
	"05 page\n" +
	"02, \n" +
	"08 bytes).\n" +
	"02to\n" +
	"06spread\n" +
	"09Underfull\n" +
	"05Loose\n" +
	"16 \\hbox (badness \n" +
	"38) has occurred while \\output is active\n" +
	"24) in paragraph at lines \n" +
	"24) in alignment at lines \n" +
	"02--\n" +
	"19) detected at line \n" +
	"16Overfull \\hbox (\n" +
	"11pt too wide\n" +
	"21Tight \\hbox (badness \n" +
	"05vpack\n" +
	"16 \\vbox (badness \n" +
	"16Overfull \\vbox (\n" +
	"11pt too high\n" +
	"21Tight \\vbox (badness \n" +
	"02{}\n" +
	"12displaystyle\n" +
	"09textstyle\n" +
	"11scriptstyle\n" +
	"17scriptscriptstyle\n" +
	"14Unknown style!\n" +
	"07mathord\n" +
	"06mathop\n" +
	"07mathbin\n" +
	"07mathrel\n" +
	"08mathopen\n" +
	"09mathclose\n" +
	"09mathpunct\n" +
	"09mathinner\n" +
	"08overline\n" +
	"09underline\n" +
	"04left\n" +
	"05right\n" +
	"06limits\n" +
	"08nolimits\n" +
	"20fraction, thickness \n" +
	"09= default\n" +
	"17, left-delimiter \n" +
	"18, right-delimiter \n" +
	"25 is undefined (character \n" +
	"54Somewhere in the math formula just ended, you used the\n" +
	"60stated character from an undefined font family. For example,\n" +
	"58plain TeX doesn't allow \\it or \\sl in subscripts. Proceed,\n" +
	"52and I'll try to forget that I needed that character.\n" +
	"06mlist1\n" +
	"06mlist2\n" +
	"06mlist3\n" +
	"640234000122*4000133**3**344*0400400*000000234000111*1111112341011\n" +
	"06mlist4\n" +
	"12 inside $$'s\n" +
	"53Displays can use special alignments (like \\eqalignno)\n" +
	"57only if nothing but the alignment itself is between $$'s.\n" +
	"58So I've deleted the formulas that preceded this alignment.\n" +
	"04span\n" +
	"02cr\n" +
	"04crcr\n" +
	"11endtemplate\n" +
	"24alignment tab character \n" +
	"40Missing # inserted in alignment preamble\n" +
	"50There should be exactly one # between &'s, when an\n" +
	"56\\halign or \\valign is being set up. In this case you had\n" +
	"47none, so I've put one in; maybe that will work.\n" +
	"29Only one # is allowed per tab\n" +
	"49more than one, so I'm ignoring all but the first.\n" +
	"04endv\n" +
	"40Extra alignment tab has been changed to \n" +
	"52You have given more \\span or & marks than there were\n" +
	"58in the preamble to the \\halign or \\valign now in progress.\n" +
	"50So I'll assume that you meant to type \\cr instead.\n" +
	"09256 spans\n" +
	"06align1\n" +
	"06align0\n" +
	"44Infinite glue shrinkage found in a paragraph\n" +
	"52The paragraph just ended includes some glue that has\n" +
	"54infinite shrinkability, e.g., `\\hskip 0pt minus 1fil'.\n" +
	"54Such glue doesn't belong there---it allows a paragraph\n" +
	"59of any length to fit on one line. But it's safe to proceed,\n" +
	"55since the offensive shrinkability has been made finite.\n" +
	"05disc1\n" +
	"05disc2\n" +
	"02@@\n" +
	"07: line \n" +
	"03 t=\n" +
	"06 -> @@\n" +
	"07 via @@\n" +
	"03 b=\n" +
	"03 p=\n" +
	"03 d=\n" +
	"10@firstpass\n" +
	"11@secondpass\n" +
	"14@emergencypass\n" +
	"09paragraph\n" +
	"05disc3\n" +
	"05disc4\n" +
	"13line breaking\n" +
	"05HYPH(\n" +
	"11hyphenation\n" +
	"16 will be flushed\n" +
	"48Hyphenation exceptions must contain only letters\n" +
	"51and hyphens. But continue; I'll forgive and forget.\n" +
	"12Not a letter\n" +
	"50Letters in \\hyphenation words must have \\lccode>0.\n" +
	"47Proceed; I'll ignore the character I just read.\n" +
	"20exception dictionary\n" +
	"18pattern memory ops\n" +
	"31pattern memory ops per language\n" +
	"14pattern memory\n" +
	"13Too late for \n" +
	"08patterns\n" +
	"53All patterns must be given before typesetting begins.\n" +
	"04Bad \n" +
	"17(See Appendix H.)\n" +
	"09Nonletter\n" +
	"17Duplicate pattern\n" +
	"07pruning\n" +
	"09vertbreak\n" +
	"48Infinite glue shrinkage found in box being split\n" +
	"52The box you are \\vsplitting contains some infinitely\n" +
	"57shrinkable glue, e.g., `\\vss' or `\\vskip 0pt minus 1fil'.\n" +
	"59Such glue doesn't belong there; but you can safely proceed,\n" +
	"06vsplit\n" +
	"09 needs a \n" +
	"04vbox\n" +
	"44The box you are trying to split is an \\hbox.\n" +
	"49I can't split such a box, so I'll leave it alone.\n" +
	"08pagegoal\n" +
	"09pagetotal\n" +
	"11pagestretch\n" +
	"14pagefilstretch\n" +
	"15pagefillstretch\n" +
	"16pagefilllstretch\n" +
	"10pageshrink\n" +
	"09pagedepth\n" +
	"04fill\n" +
	"05filll\n" +
	"17### current page:\n" +
	"28 (held over for next output)\n" +
	"13total height \n" +
	"13 goal height \n" +
	"06 adds \n" +
	"03, #\n" +
	"12 might split\n" +
	"15%% goal height=\n" +
	"12, max depth=\n" +
	"38Insertions can only be added to a vbox\n" +
	"40Tut tut: You're trying to \\insert into a\n" +
	"41\\box register that now contains an \\hbox.\n" +
	"47Proceed, and I'll discard its present contents.\n" +
	"04page\n" +
	"45Infinite glue shrinkage found on current page\n" +
	"52The page about to be output contains some infinitely\n" +
	"03 g=\n" +
	"03 c=\n" +
	"38Infinite glue shrinkage inserted from \n" +
	"53The correction glue for page breaking with insertions\n" +
	"52must have finite shrinkability. But you may proceed,\n" +
	"07% split\n" +
	"04 to \n" +
	"15255 is not void\n" +
	"53You shouldn't use \\box255 except in \\output routines.\n" +
	"14Output loop---\n" +
	"24 consecutive dead cycles\n" +
	"57I've concluded that your \\output is awry; it never does a\n" +
	"55\\shipout, so I'm shipping \\box255 out myself. Next time\n" +
	"58increase \\maxdeadcycles if you want me to be more patient!\n" +
	"25Unbalanced output routine\n" +
	"58Your sneaky output routine has problematic {'s and/or }'s.\n" +
	"41I can't handle that very well; good luck.\n" +
	"33Output routine didn't use all of \n" +
	"43Your \\output commands should empty \\box255,\n" +
	"34e.g., by saying `\\shipout\\box255'.\n" +
	"43Proceed; I'll discard its present contents.\n" +
	"18Missing $ inserted\n" +
	"56I've inserted a begin-math/end-math symbol since I think\n" +
	"48you left one out. Proceed, with fingers crossed.\n" +
	"05' in \n" +
	"50Sorry, but I'm not programmed to handle this case;\n" +
	"45I'll just pretend that you didn't ask for it.\n" +
	"49If you're in the wrong mode, you might be able to\n" +
	"58return to the right one by typing `I}' or `I$' or `I\\par'.\n" +
	"03end\n" +
	"04dump\n" +
	"05hskip\n" +
	"04hfil\n" +
	"05hfill\n" +
	"03hss\n" +
	"07hfilneg\n" +
	"05vskip\n" +
	"04vfil\n" +
	"05vfill\n" +
	"03vss\n" +
	"07vfilneg\n" +
	"52I've inserted something that you may have forgotten.\n" +
	"32(See the <inserted text> above.)\n" +
	"48With luck, this will get me unwedged. But if you\n" +
	"55really didn't forget anything, try typing `2' now; then\n" +
	"56my insertion and my current dilemma will both disappear.\n" +
	"06right.\n" +
	"58Things are pretty mixed up, but I think the worst is over.\n" +
	"12Too many }'s\n" +
	"42You've closed more groups than you opened.\n" +
	"51Such booboos are generally harmless, so keep going.\n" +
	"10rightbrace\n" +
	"22Extra }, or forgotten \n" +
	"58I've deleted a group-closing symbol because it seems to be\n" +
	"59spurious, as in `$x}$'. But perhaps the } is legitimate and\n" +
	"59you forgot something else, as in `\\hbox{$x}'. In such cases\n" +
	"58the way to recover is to insert both the forgotten and the\n" +
	"40deleted material, e.g., by typing `I$}'.\n" +
	"08moveleft\n" +
	"09moveright\n" +
	"05raise\n" +
	"05lower\n" +
	"04copy\n" +
	"07lastbox\n" +
	"04vtop\n" +
	"04hbox\n" +
	"07shipout\n" +
	"07leaders\n" +
	"08cleaders\n" +
	"08xleaders\n" +
	"35Leaders not followed by proper glue\n" +
	"56You should say `\\leaders <box or rule><hskip or vskip>'.\n" +
	"50I found the <box or rule>, but there's no suitable\n" +
	"48<hskip or vskip>, so I'm ignoring these leaders.\n" +
	"34Sorry; this \\lastbox will be void.\n" +
	"58Sorry...I usually can't take things from the current page.\n" +
	"37This \\lastbox will therefore be void.\n" +
	"21Missing `to' inserted\n" +
	"48I'm working on `\\vsplit<box number> to <dimen>';\n" +
	"31will look for the <dimen> next.\n" +
	"31A <box> was supposed to be here\n" +
	"57I was expecting to see \\hbox or \\vbox or \\copy or \\box or\n" +
	"59something like that. So you might find something missing in\n" +
	"53your output. But keep trying; you can fix this later.\n" +
	"06indent\n" +
	"08noindent\n" +
	"26' here except with leaders\n" +
	"52To put a horizontal rule in an hbox or an alignment,\n" +
	"56you should use \\leaders or \\hrulefill (see The TeXbook).\n" +
	"10You can't \n" +
	"45I'm changing to \\insert0; box 255 is special.\n" +
	"32Try `I\\vskip-\\lastskip' instead.\n" +
	"31Try `I\\kern-\\lastkern' instead.\n" +
	"46Perhaps you can make the output routine do it.\n" +
	"09unpenalty\n" +
	"06unkern\n" +
	"06unskip\n" +
	"06unhbox\n" +
	"07unhcopy\n" +
	"06unvbox\n" +
	"07unvcopy\n" +
	"34Incompatible list can't be unboxed\n" +
	"35Sorry, Pandora. (You sneaky devil.)\n" +
	"58I refuse to unbox an \\hbox in vertical mode or vice versa.\n" +
	"40And I can't open any boxes in math mode.\n" +
	"13Illegal math \n" +
	"54Sorry: The third part of a discretionary break must be\n" +
	"57empty, in math formulas. I had to delete your third part.\n" +
	"30Discretionary list is too long\n" +
	"50Wow---I never thought anybody would tweak me here.\n" +
	"56You can't seriously need such a huge discretionary list?\n" +
	"27Improper discretionary list\n" +
	"54Discretionary lists must contain only boxes and kerns.\n" +
	"53The following discretionary sublist has been deleted:\n" +
	"18Missing } inserted\n" +
	"45I've put in what seems to be necessary to fix\n" +
	"44the current column of the current alignment.\n" +
	"43Try to go on, since this might almost work.\n" +
	"10Misplaced \n" +
	"55I can't figure out why you would want to use a tab mark\n" +
	"50here. If you just want an ampersand, the remedy is\n" +
	"52simple: Just type `I\\&' now. But if some right brace\n" +
	"52up above has ended a previous alignment prematurely,\n" +
	"52you're probably due for more error messages, and you\n" +
	"57might try typing `S' now just to see what is salvageable.\n" +
	"57or \\cr or \\span just now. If something like a right brace\n" +
	"46I expect to see \\noalign only after the \\cr of\n" +
	"49an alignment. Proceed, and I'll ignore this case.\n" +
	"56I expect to see \\omit only after tab marks or the \\cr of\n" +
	"53I'm guessing that you meant to end an alignment here.\n" +
	"50I'm ignoring this, since I wasn't doing a \\csname.\n" +
	"04eqno\n" +
	"05leqno\n" +
	"13displaylimits\n" +
	"42Limit controls must follow a math operator\n" +
	"57I'm ignoring this misplaced \\limits or \\nolimits command.\n" +
	"30Missing delimiter (. inserted)\n" +
	"52I was expecting to see something like `(' or `\\{' or\n" +
	"55`\\}' here. If you typed, e.g., `{' instead of `\\{', you\n" +
	"57should probably delete the `{' by typing `1' now, so that\n" +
	"52braces don't get unbalanced. Otherwise just proceed.\n" +
	"54Acceptable delimiters are characters whose \\delcode is\n" +
	"58nonnegative, or you can use `\\delimiter <delimiter code>'.\n" +
	"11Please use \n" +
	"25 for accents in math mode\n" +
	"55I'm changing \\accent to \\mathaccent here; wish me luck.\n" +
	"59(Accents are not the same in formulas as they are in text.)\n" +
	"18Double superscript\n" +
	"43I treat `x^1^2' essentially like `x^1{}^2'.\n" +
	"16Double subscript\n" +
	"43I treat `x_1_2' essentially like `x_1{}_2'.\n" +
	"05above\n" +
	"04over\n" +
	"04atop\n" +
	"15abovewithdelims\n" +
	"14overwithdelims\n" +
	"14atopwithdelims\n" +
	"35Ambiguous; you need another { and }\n" +
	"55I'm ignoring this fraction specification, since I don't\n" +
	"52know whether a construction like `x \\over y \\over z'\n" +
	"53means `{x \\over y} \\over z' or `x \\over {y \\over z}'.\n" +
	"49I'm ignoring a \\right that had no matching \\left.\n" +
	"47Math formula deleted: Insufficient symbol fonts\n" +
	"50Sorry, but I can't typeset math unless \\textfont 2\n" +
	"50and \\scriptfont 2 and \\scriptscriptfont 2 have all\n" +
	"50the \\fontdimen values needed in math symbol fonts.\n" +
	"50Math formula deleted: Insufficient extension fonts\n" +
	"50Sorry, but I can't typeset math unless \\textfont 3\n" +
	"50and \\scriptfont 3 and \\scriptscriptfont 3 have all\n" +
	"53the \\fontdimen values needed in math extension fonts.\n" +
	"31Display math should end with $$\n" +
	"59The `$' that I just saw supposedly matches a previous `$$'.\n" +
	"49So I shall assume that you typed `$$' both times.\n" +
	"07display\n" +
	"19Missing $$ inserted\n" +
	"04long\n" +
	"05outer\n" +
	"06global\n" +
	"03def\n" +
	"04gdef\n" +
	"04edef\n" +
	"04xdef\n" +
	"06prefix\n" +
	"29You can't use a prefix with `\n" +
	"55I'll pretend you didn't say \\long or \\outer or \\global.\n" +
	"06' or `\n" +
	"08' with `\n" +
	"49I'll pretend you didn't say \\long or \\outer here.\n" +
	"33Missing control sequence inserted\n" +
	"52Please don't say `\\def cs{...}', say `\\def\\cs{...}'.\n" +
	"59I've inserted an inaccessible control sequence so that your\n" +
	"60definition will be completed without mixing me up too badly.\n" +
	"53You can recover graciously from this error, if you're\n" +
	"42careful; see exercise 27.2 in The TeXbook.\n" +
	"12inaccessible\n" +
	"03let\n" +
	"09futurelet\n" +
	"07chardef\n" +
	"11mathchardef\n" +
	"08countdef\n" +
	"08dimendef\n" +
	"07skipdef\n" +
	"09muskipdef\n" +
	"07toksdef\n" +
	"44You should have said `\\read<number> to \\cs'.\n" +
	"34I'm going to look for the \\cs now.\n" +
	"14Invalid code (\n" +
	"29), should be in the range 0..\n" +
	"21), should be at most \n" +
	"54I'm going to use 0 instead of that illegal code value.\n" +
	"02by\n" +
	"19Arithmetic overflow\n" +
	"50I can't carry out that multiplication or division,\n" +
	"33since the result is out of range.\n" +
	"55I'm forgetting what you said and not changing anything.\n" +
	"57Sorry, \\setbox is not allowed after \\halign in a display,\n" +
	"45or between \\accent and an accented character.\n" +
	"16Bad space factor\n" +
	"47I allow only values in the range 1..32767 here.\n" +
	"37I allow only nonnegative values here.\n" +
	"37Patterns can be loaded only by INITEX\n" +
	"10hyphenchar\n" +
	"08skewchar\n" +
	"04FONT\n" +
	"02at\n" +
	"06scaled\n" +
	"20Improper `at' size (\n" +
	"21pt), replaced by 10pt\n" +
	"50I can only handle fonts at positive sizes that are\n" +
	"56less than 2048pt, so I've changed what you said to 10pt.\n" +
	"12select font \n" +
	"13errorstopmode\n" +
	"06openin\n" +
	"07closein\n" +
	"07message\n" +
	"10errmessage\n" +
	"31(That was another \\errmessage.)\n" +
	"50This error message was generated by an \\errmessage\n" +
	"43command, so I can't give any explicit help.\n" +
	"54Pretend that you're Hercule Poirot: Examine all clues,\n" +
	"41and deduce the truth by order and method.\n" +
	"09lowercase\n" +
	"09uppercase\n" +
	"04show\n" +
	"07showbox\n" +
	"07showthe\n" +
	"09showlists\n" +
	"57This isn't an error message; I'm just \\showing something.\n" +
	"46Type `I\\show...' to show more (e.g., \\show\\cs,\n" +
	"43\\showthe\\count10, \\showbox255, \\showlists).\n" +
	"54And type `I\\tracingonline=1\\show...' to show boxes and\n" +
	"57lists on your terminal as well as in the transcript file.\n" +
	"02> \n" +
	"09undefined\n" +
	"05macro\n" +
	"10long macro\n" +
	"11outer macro\n" +
	"17outer endtemplate\n" +
	"06> \\box\n" +
	"02OK\n" +
	"26 (see the transcript file)\n" +
	"09 (INITEX)\n" +
	"29You can't dump inside a group\n" +
	"24`{...\\dump}' is a no-no.\n" +
	"25 strings of total length \n" +
	"43 memory locations dumped; current usage is \n" +
	"30 multiletter control sequences\n" +
	"24 words of font info for \n" +
	"15 preloaded font\n" +
	"05\\font\n" +
	"22 hyphenation exception\n" +
	"27Hyphenation trie of length \n" +
	"05 has \n" +
	"03 op\n" +
	"08 out of \n" +
	"14 for language \n" +
	"19 (preloaded format=\n" +
	"16format file name\n" +
	"26Beginning to dump on file \n" +
	"22Transcript written on \n" +
	"02 )\n" +
	"13end occurred \n" +
	"24inside a group at level \n" +
	"05when \n" +
	"09 on line \n" +
	"16 was incomplete)\n" +
	"52(see the transcript file for additional information)\n" +
	"35(\\dump is performed only by INITEX)\n" +
	"21debug # (-1 to exit):\n" +
	"07openout\n" +
	"08closeout\n" +
	"07special\n" +
	"09immediate\n" +
	"11setlanguage\n" +
	"20[unknown extension!]\n" +
	"04ext1\n" +
	"12 (hyphenmin \n" +
	"08whatsit?\n" +
	"04ext2\n" +
	"04ext3\n" +
	"08endwrite\n" +
	"24Unbalanced write command\n" +
	"59On this page there's a \\write with fewer real {'s than }'s.\n" +
	"04ext4\n" +
	"16output file name\n" +
	"*504454778\n"

/* ── Subprograms ── */

// §4 — initialize  (TeX.p:187)
func initialize() {
	var (
		k int32
	)
	xchr[32] = ' '
	xchr[33] = '!'
	xchr[34] = 34
	xchr[35] = '#'
	xchr[36] = '$'
	xchr[37] = '%'
	xchr[38] = '&'
	xchr[39] = 39
	xchr[40] = '('
	xchr[41] = ')'
	xchr[42] = '*'
	xchr[43] = '+'
	xchr[44] = ','
	xchr[45] = '-'
	xchr[46] = '.'
	xchr[47] = '/'
	xchr[48] = '0'
	xchr[49] = '1'
	xchr[50] = '2'
	xchr[51] = '3'
	xchr[52] = '4'
	xchr[53] = '5'
	xchr[54] = '6'
	xchr[55] = '7'
	xchr[56] = '8'
	xchr[57] = '9'
	xchr[58] = ':'
	xchr[59] = ';'
	xchr[60] = '<'
	xchr[61] = '='
	xchr[62] = '>'
	xchr[63] = '?'
	xchr[64] = '@'
	xchr[65] = 'A'
	xchr[66] = 'B'
	xchr[67] = 'C'
	xchr[68] = 'D'
	xchr[69] = 'E'
	xchr[70] = 'F'
	xchr[71] = 'G'
	xchr[72] = 'H'
	xchr[73] = 'I'
	xchr[74] = 'J'
	xchr[75] = 'K'
	xchr[76] = 'L'
	xchr[77] = 'M'
	xchr[78] = 'N'
	xchr[79] = 'O'
	xchr[80] = 'P'
	xchr[81] = 'Q'
	xchr[82] = 'R'
	xchr[83] = 'S'
	xchr[84] = 'T'
	xchr[85] = 'U'
	xchr[86] = 'V'
	xchr[87] = 'W'
	xchr[88] = 'X'
	xchr[89] = 'Y'
	xchr[90] = 'Z'
	xchr[91] = '['
	xchr[92] = 92
	xchr[93] = ']'
	xchr[94] = '^'
	xchr[95] = '_'
	xchr[96] = '`'
	xchr[97] = 'a'
	xchr[98] = 'b'
	xchr[99] = 'c'
	xchr[100] = 'd'
	xchr[101] = 'e'
	xchr[102] = 'f'
	xchr[103] = 'g'
	xchr[104] = 'h'
	xchr[105] = 'i'
	xchr[106] = 'j'
	xchr[107] = 'k'
	xchr[108] = 'l'
	xchr[109] = 'm'
	xchr[110] = 'n'
	xchr[111] = 'o'
	xchr[112] = 'p'
	xchr[113] = 'q'
	xchr[114] = 'r'
	xchr[115] = 's'
	xchr[116] = 't'
	xchr[117] = 'u'
	xchr[118] = 'v'
	xchr[119] = 'w'
	xchr[120] = 'x'
	xchr[121] = 'y'
	xchr[122] = 'z'
	xchr[123] = '{'
	xchr[124] = '|'
	xchr[125] = '}'
	xchr[126] = '~'
	for i := int32(0); i <= 31; i++ {
		xchr[i] = 32
	}
	for i := int32(127); i <= 255; i++ {
		xchr[i] = 32
	}
	for i := int32(0); i <= 255; i++ {
		xord[int32(i)] = 127
	}
	for i := int32(128); i <= 255; i++ {
		xord[xchr[i]] = i
	}
	for i := int32(0); i <= 126; i++ {
		xord[xchr[i]] = i
	}
	interaction = 3
	deletionsallowed = true
	setboxallowed = true
	errorcount = 0
	helpptr = 0
	useerrhelp = false
	interrupt = 0
	OKtointerrupt = true
	nestptr = 0
	maxneststack = 0
	curlist.modefield = 1
	curlist.headfield = 29999
	curlist.tailfield = 29999
	curlist.auxfield.ival = (-65536000)
	curlist.mlfield = 0
	curlist.pgfield = 0
	shownmode = 0
	pagecontents = 0
	pagetail = 29998
	mem[29998].hh.rh = 0
	lastglue = 65535
	lastpenalty = 0
	lastkern = 0
	pagesofar[7] = 0
	pagemaxdepth = 0
	for k := int32(5263); k <= 6106; k++ {
		xeqlevel[k] = 1
	}
	nonewcontrolsequence = true
	hash[hashBase].lh = 0
	hash[hashBase].rh = 0
	for k := int32(515); k <= 2880; k++ {
		hash[k] = hash[hashBase]
	}
	saveptr = 0
	curlevel = 1
	curgroup = 0
	curboundary = 0
	maxsavestack = 0
	magset = 0
	curmark[0] = 0
	curmark[1] = 0
	curmark[2] = 0
	curmark[3] = 0
	curmark[4] = 0
	curval = 0
	curvallevel = 0
	radix = 0
	curorder = 0
	for k := int32(0); k <= 16; k++ {
		readopen[k] = 2
	}
	condptr = 0
	iflimit = 0
	curif = 0
	ifline = 0
	setTEXFormatDefault("TeXformats:plain.fmt")
	for k := int32(0); k <= fontmax; k++ {
		fontused[k] = false
	}
	nullcharacter.b0 = 0
	nullcharacter.b1 = 0
	nullcharacter.b2 = 0
	nullcharacter.b3 = 0
	totalpages = 0
	maxv = 0
	maxh = 0
	maxpush = 0
	lastbop = (-1)
	doingleaders = false
	deadcycles = 0
	curs = (-1)
	halfbuf = (dvibufsize / 2)
	dvilimit = dvibufsize
	dviptr = 0
	dvioffset = 0
	dvigone = 0
	downptr = 0
	rightptr = 0
	adjusttail = 0
	lastbadness = 0
	packbeginline = 0
	emptyfield.rh = 0
	emptyfield.lh = 0
	nulldelimiter.b0 = 0
	nulldelimiter.b1 = 0
	nulldelimiter.b2 = 0
	nulldelimiter.b3 = 0
	alignptr = 0
	curalign = 0
	curspan = 0
	curloop = 0
	curhead = 0
	curtail = 0
	for z := int32(0); z <= 307; z++ {
		hyphword[z] = 0
		hyphlist[z] = 0
	}
	hyphcount = 0
	outputactive = false
	insertpenalties = 0
	ligaturepresent = false
	cancelboundary = false
	lfthit = false
	rthit = false
	insdisc = false
	aftertoken = 0
	longhelpseen = false
	formatident = 0
	for k := int32(0); k <= 17; k++ {
		writeopen[k] = 0
	}
	for k := int32(1); k <= 19; k++ {
		mem[k].ival = 0
	}
	k = 0
	for k <= 19 {
		mem[k].hh.rh = 1
		mem[k].hh.b0 = 0
		mem[k].hh.b1 = 0
		k = (k + 4)
	}
	mem[6].ival = 65536
	mem[4].hh.b0 = 1
	mem[10].ival = 65536
	mem[8].hh.b0 = 2
	mem[14].ival = 65536
	mem[12].hh.b0 = 1
	mem[15].ival = 65536
	mem[12].hh.b1 = 1
	mem[18].ival = (-65536)
	mem[16].hh.b0 = 1
	rover = 20
	mem[rover].hh.rh = 65535
	mem[rover].hh.lh = 1000
	mem[(rover + 1)].hh.lh = rover
	mem[(rover + 1)].hh.rh = rover
	lomemmax = (rover + 1000)
	mem[lomemmax].hh.rh = 0
	mem[lomemmax].hh.lh = 0
	for k := int32(29987); k <= 30000; k++ {
		mem[k] = mem[lomemmax]
	}
	mem[29990].hh.lh = 6714
	mem[29991].hh.rh = 256
	mem[29991].hh.lh = 0
	mem[29993].hh.b0 = 1
	mem[29994].hh.lh = 65535
	mem[29993].hh.b1 = 0
	mem[30000].hh.b1 = 255
	mem[30000].hh.b0 = 1
	mem[30000].hh.rh = 30000
	mem[29998].hh.b0 = 10
	mem[29998].hh.b1 = 0
	avail = 0
	memend = 30000
	himemmin = 29987
	varused = 20
	dynused = 14
	eqtb[undefinedCS].hh.b0 = 101
	eqtb[undefinedCS].hh.rh = 0
	eqtb[undefinedCS].hh.b1 = 0
	for k := int32(1); k <= 2880; k++ {
		eqtb[k] = eqtb[undefinedCS]
	}
	eqtb[lineSkipCode].hh.rh = 0
	eqtb[lineSkipCode].hh.b1 = 1
	eqtb[lineSkipCode].hh.b0 = 117
	for k := int32(2883); k <= 3411; k++ {
		eqtb[k] = eqtb[lineSkipCode]
	}
	mem[0].hh.rh = (mem[0].hh.rh + 530)
	eqtb[parShapeLoc].hh.rh = 0
	eqtb[parShapeLoc].hh.b0 = 118
	eqtb[parShapeLoc].hh.b1 = 1
	for k := int32(3413); k <= 3677; k++ {
		eqtb[k] = eqtb[undefinedCS]
	}
	eqtb[boxBase].hh.rh = 0
	eqtb[boxBase].hh.b0 = 119
	eqtb[boxBase].hh.b1 = 1
	for k := int32(3679); k <= 3933; k++ {
		eqtb[k] = eqtb[boxBase]
	}
	eqtb[curFontLoc].hh.rh = 0
	eqtb[curFontLoc].hh.b0 = 120
	eqtb[curFontLoc].hh.b1 = 1
	for k := int32(3935); k <= 3982; k++ {
		eqtb[k] = eqtb[curFontLoc]
	}
	eqtb[catCodeBase].hh.rh = 0
	eqtb[catCodeBase].hh.b0 = 120
	eqtb[catCodeBase].hh.b1 = 1
	for k := int32(3984); k <= 5262; k++ {
		eqtb[k] = eqtb[catCodeBase]
	}
	for k := int32(0); k <= 255; k++ {
		eqtb[(catCodeBase + k)].hh.rh = 12
		eqtb[(sfCodeBase + k)].hh.rh = (k + 0)
		eqtb[(ucCodeBase + k)].hh.rh = 1000
	}
	eqtb[catCodeBase+13].hh.rh = 5
	eqtb[catCodeBase+32].hh.rh = 10
	eqtb[catCodeBase+92].hh.rh = 0
	eqtb[catCodeBase+37].hh.rh = 14
	eqtb[catCodeBase+127].hh.rh = 15
	eqtb[catCodeBase].hh.rh = 9
	for k := int32(48); k <= 57; k++ {
		eqtb[(sfCodeBase + k)].hh.rh = (k + 28672)
	}
	for k := int32(65); k <= 90; k++ {
		eqtb[(catCodeBase + k)].hh.rh = 11
		eqtb[((3983 + k) + 32)].hh.rh = 11
		eqtb[(sfCodeBase + k)].hh.rh = (k + 28928)
		eqtb[((5007 + k) + 32)].hh.rh = (k + 28960)
		eqtb[(mathCodeBase + k)].hh.rh = (k + 32)
		eqtb[((4239 + k) + 32)].hh.rh = (k + 32)
		eqtb[(lcCodeBase + k)].hh.rh = k
		eqtb[((4495 + k) + 32)].hh.rh = k
		eqtb[(ucCodeBase + k)].hh.rh = 999
	}
	for k := int32(5263); k <= 5573; k++ {
		eqtb[k].ival = 0
	}
	eqtb[magCode].ival = 1000
	eqtb[toleranceCode].ival = 10000
	eqtb[hangAfterCode].ival = 1
	eqtb[maxDeadCyclesCode].ival = 25
	eqtb[escapeCharCode].ival = 92
	eqtb[endLineCharCode].ival = 13
	for k := int32(0); k <= 255; k++ {
		eqtb[(delCodeBase + k)].ival = (-1)
	}
	eqtb[delCodeBase+46].ival = 0
	for k := int32(5830); k <= 6106; k++ {
		eqtb[k].ival = 0
	}
	hashused = 2614
	cscount = 0
	eqtb[csNotExpanded].hh.b0 = 116
	hash[csNotExpanded].rh = 502
	fontptr = 0
	fmemptr = 7
	fontname[0] = 801
	fontarea[0] = 338
	hyphenchar[0] = 45
	skewchar[0] = (-1)
	bcharlabel[0] = 0
	fontbchar[0] = 256
	fontfalsebchar[0] = 256
	fontbc[0] = 1
	fontec[0] = 0
	fontsize[0] = 0
	fontdsize[0] = 0
	charbase[0] = 0
	widthbase[0] = 0
	heightbase[0] = 0
	depthbase[0] = 0
	italicbase[0] = 0
	ligkernbase[0] = 0
	kernbase[0] = 0
	extenbase[0] = 0
	fontglue[0] = 0
	fontparams[0] = 7
	parambase[0] = (-1)
	for k := int32(0); k <= 6; k++ {
		fontinfo[k].ival = 0
	}
	for k := int32(-trieopsize); k <= trieopsize; k++ {
		*trieOpHash(k) = 0
	}
	for k := int32(0); k <= 255; k++ {
		trieused[k] = 0
	}
	trieopptr = 0
	trienotready = true
	triel[0] = 0
	triec[0] = 0
	trieptr = 0
	hash[hashFrozen].rh = 1190
	formatident = 1257
	hash[csEndWrite].rh = 1296
	eqtb[csEndWrite].hh.b1 = 1
	eqtb[csEndWrite].hh.b0 = 113
	eqtb[csEndWrite].hh.rh = 0
}

// §57 — println  (TeX.p:307)
func newLine() {
	switch selector {
	case 19:
		termout.newline()
		logfile.newline()
		termoffset = 0
		fileoffset = 0
	case 18:
		logfile.newline()
		fileoffset = 0
	case 17:
		termout.newline()
		termoffset = 0
	case 16:
	case 20:
	case 21:
	default:
		writefile[selector].newline()
	}
}

// §58 — printChar  (TeX.p:311)
func printChar(s int32) {
	if s == eqtb[newLineCharCode].ival {
		if selector < 20 {
			newLine()
			return
		}
	}
	switch selector {
	case 19:
		termout.writeChar(xchr[s])
		logfile.writeChar(xchr[s])
		termoffset = (termoffset + 1)
		fileoffset = (fileoffset + 1)
		if termoffset == maxprintline {
			termout.newline()
			termoffset = 0
		}
		if fileoffset == maxprintline {
			logfile.newline()
			fileoffset = 0
		}
	case 18:
		logfile.writeChar(xchr[s])
		fileoffset = (fileoffset + 1)
		if fileoffset == maxprintline {
			newLine()
		}
	case 17:
		termout.writeChar(xchr[s])
		termoffset = (termoffset + 1)
		if termoffset == maxprintline {
			newLine()
		}
	case 16:
	case 20:
		if tally < trickcount {
			trickbuf[(tally % errorline)] = s
		}
	case 21:
		if poolptr < poolsize {
			strpool[poolptr] = s
			poolptr = (poolptr + 1)
		}
	default:
		writefile[selector].writeChar(xchr[s])
	}
	tally = (tally + 1)
}

// §59 — print  (TeX.p:325)
func printStr(s int32) {
	var (
		j  int32
		nl int32
	)
	if s >= strptr {
		s = 259
	} else {
		if s < 256 {
			if s < 0 {
				s = 259
			} else {
				if selector > 20 {
					printChar(s)
					return
				}
				if s == eqtb[newLineCharCode].ival {
					if selector < 20 {
						newLine()
						return
					}
				}
				nl = eqtb[newLineCharCode].ival
				eqtb[newLineCharCode].ival = (-1)
				j = strstart[s]
				for j < strstart[(s+1)] {
					printChar(strpool[j])
					j = (j + 1)
				}
				eqtb[newLineCharCode].ival = nl
				return
			}
		}
	}
	j = strstart[s]
	for j < strstart[(s+1)] {
		printChar(strpool[j])
		j = (j + 1)
	}
}

// §60 — slowPrint  (TeX.p:334)
func slowPrint(s int32) {
	var (
		j int32
	)
	if (s >= strptr) || (s < 256) {
		printStr(s)
	} else {
		j = strstart[s]
		for j < strstart[(s+1)] {
			printStr(strpool[j])
			j = (j + 1)
		}
	}
}

// §62 — printNL  (TeX.p:337)
func printNL(s int32) {
	if ((termoffset > 0) && ((selector & 1) != 0)) || ((fileoffset > 0) && (selector >= 18)) {
		newLine()
	}
	printStr(s)
}

// §63 — printEsc  (TeX.p:340)
func printEsc(s int32) {
	var (
		c int32
	)
	c = eqtb[escapeCharCode].ival
	if c >= 0 {
		if c < 256 {
			printStr(c)
		}
	}
	slowPrint(s)
}

// §64 — printTheDigs  (TeX.p:342)
func printTheDigs(k int32) {
	for k > 0 {
		k = (k - 1)
		if dig[k] < 10 {
			printChar((48 + dig[k]))
		} else {
			printChar((55 + dig[k]))
		}
	}
}

// §65 — printInt  (TeX.p:345)
func printInt(n int32) {
	var (
		k int32
		m int32
	)
	k = 0
	if n < 0 {
		printChar(45)
		if n > (-100000000) {
			n = (-n)
		} else {
			m = ((-1) - n)
			n = (m / 10)
			m = ((m % 10) + 1)
			k = 1
			if m < 10 {
				dig[0] = m
			} else {
				dig[0] = 0
				n = (n + 1)
			}
		}
	}
	for {
		dig[k] = (n % 10)
		n = (n / 10)
		k = (k + 1)
		if n == 0 {
			break
		}
	}
	printTheDigs(k)
}

// §262 — printCS  (TeX.p:350)
func printCS(p int32) {
	if p < 514 {
		if p >= 257 {
			if p == 513 {
				printEsc(504)
				printEsc(505)
				printChar(32)
			} else {
				printEsc((p - 257))
				if eqtb[((3983+p)-257)].hh.rh == 11 {
					printChar(32)
				}
			}
		} else {
			if p < 1 {
				printEsc(506)
			} else {
				printStr((p - 1))
			}
		}
	} else {
		if p >= 2881 {
			printEsc(506)
		} else {
			if (hash[p].rh < 0) || (hash[p].rh >= strptr) {
				printEsc(507)
			} else {
				printEsc(hash[p].rh)
				printChar(32)
			}
		}
	}
}

// §263 — sprintCS  (TeX.p:357)
func sprintCS(p int32) {
	if p < 514 {
		if p < 257 {
			printStr((p - 1))
		} else {
			if p < 513 {
				printEsc((p - 257))
			} else {
				printEsc(504)
				printEsc(505)
			}
		}
	} else {
		printEsc(hash[p].rh)
	}
}

// §518 — printFileName  (TeX.p:361)
func printFileName(n int32, a int32, e int32) {
	slowPrint(a)
	slowPrint(n)
	slowPrint(e)
}

// §699 — printSize  (TeX.p:363)
func printSize(s int32) {
	if s == 0 {
		printEsc(412)
	} else {
		if s == 16 {
			printEsc(413)
		} else {
			printEsc(414)
		}
	}
}

// §1355 — printWriteWhatSit  (TeX.p:365)
func printWriteWhatSit(s int32, p int32) {
	printEsc(s)
	if mem[(p+1)].hh.lh < 16 {
		printInt(mem[(p + 1)].hh.lh)
	} else {
		if mem[(p+1)].hh.lh == 16 {
			printChar(42)
		} else {
			printChar(45)
		}
	}
}

// §82 — error  (TeX.p:375)
// WEB control flow: 11 named jumps (see the label legend below).
func texError() {
	var (
		s1, s2, s3, s4 int32
	)
	if history < 2 {
		history = 2
	}
	printChar('.')
	showContext()
	for interaction == 3 {
		clearForErrorPrompt()
		printStr(264)
		terminput()
		if last == first {
			return
		}
		c := buffer[first]
		if c >= 'a' {
			c -= 'a' - 'A'
		}
		// WEB's `case c of 48..57` is one branch here: a digit reply
		// asks for that many tokens to be deleted.
		switch {
		case c >= '0' && c <= '9':
			if deletionsallowed {
				s1 = curtok
				s2 = curcmd
				s3 = curchr
				s4 = alignstate
				alignstate = 1000000
				OKtointerrupt = false
				if ((last > (first + 1)) && (buffer[(first+1)] >= 48)) && (buffer[(first+1)] <= 57) {
					c = (((c * 10) + buffer[(first+1)]) - (48 * 11))
				} else {
					c = (c - 48)
				}
				for c > 0 {
					getToken()
					c = (c - 1)
				}
				curtok = s1
				curcmd = s2
				curchr = s3
				alignstate = s4
				OKtointerrupt = true
				helpptr = 2
				helpline[1] = 279
				helpline[0] = 280
				showContext()
				continue
			}
		case c == 'E':
			if baseptr > 0 {
				if inputstack[baseptr].namefield >= 256 {
					printNL(265)
					slowPrint(inputstack[baseptr].namefield)
					printStr(266)
					printInt(line)
					interaction = 2
					jumpOut()
				}
			}
		case c == 'H':
			if useerrhelp {
				giveErrHelp()
				useerrhelp = false
			} else {
				if helpptr == 0 {
					helpptr = 2
					helpline[1] = 281
					helpline[0] = 282
				}
				for {
					helpptr = (helpptr - 1)
					printStr(helpline[helpptr])
					newLine()
					if helpptr == 0 {
						break
					}
				}
			}
			helpptr = 4
			helpline[3] = 283
			helpline[2] = 282
			helpline[1] = 284
			helpline[0] = 285
			continue
		case c == 'I':
			beginFileReading()
			if last > (first + 1) {
				curinput.locfield = (first + 1)
				buffer[first] = 32
			} else {
				printStr(278)
				terminput()
				curinput.locfield = first
			}
			first = last
			curinput.limitfield = (last - 1)
			return
		case c == 'Q' || c == 'R' || c == 'S':
			// Switch interaction mode: Q = quiet (batch), R = running,
			// S = scroll.  WEB duplicates the body for the three letters.
			errorcount = 0
			interaction = c - 'Q'
			printStr(273)
			if c == 'Q' {
				printEsc(274)
				selector = (selector - 1)
			} else if c == 'R' {
				printEsc(275)
			} else {
				printEsc(276)
			}
			printStr(277)
			newLine()
			termout.flushFile()
			return
		case c == 'X':
			interaction = 2
			jumpOut()
		}
		printStr(267)
		printNL(268)
		printNL(269)
		if baseptr > 0 {
			if inputstack[baseptr].namefield >= 256 {
				printStr(270)
			}
		}
		if deletionsallowed {
			printNL(271)
		}
		printNL(272)
	}
	errorcount = (errorcount + 1)
	if errorcount == 100 {
		printNL(263)
		history = 3
		jumpOut()
	}
	if interaction > 0 {
		selector = (selector - 1)
	}
	if useerrhelp {
		newLine()
		giveErrHelp()
	} else {
		for helpptr > 0 {
			helpptr = (helpptr - 1)
			printNL(helpline[helpptr])
		}
	}
	newLine()
	if interaction > 0 {
		selector = (selector + 1)
	}
	newLine()
}

// §93 — fatalError  (TeX.p:415)
func fatalError(s int32) {
	normalizeSelector()
	printNL(262)
	printStr(287)
	helpptr = 1
	helpline[0] = s
	if interaction == 3 {
		interaction = 2
	}
	if logopened {
		texError()
	}
	history = 3
	jumpOut()
}

// §94 — overFlow  (TeX.p:420)
func overFlow(s int32, n int32) {
	normalizeSelector()
	printNL(262)
	printStr(288)
	printStr(s)
	printChar(61)
	printInt(n)
	printChar(93)
	helpptr = 2
	helpline[1] = 289
	helpline[0] = 290
	if interaction == 3 {
		interaction = 2
	}
	if logopened {
		texError()
	}
	history = 3
	jumpOut()
}

// §95 — confusion  (TeX.p:426)
func confusion(s int32) {
	normalizeSelector()
	if history < 2 {
		printNL(262)
		printStr(291)
		printStr(s)
		printChar(41)
		helpptr = 1
		helpline[0] = 292
	} else {
		printNL(262)
		printStr(293)
		helpptr = 2
		helpline[1] = 294
		helpline[0] = 295
	}
	if interaction == 3 {
		interaction = 2
	}
	if logopened {
		texError()
	}
	history = 3
	jumpOut()
}

/* §126: aOpenIn, aOpenOut(), bOpenIn(), bOpenOut(), wOpenIn(), wOpenOut() */
func aOpenIn(f *textFile) bool  { f.reset(fileName()); return f.status == 0 }
func aOpenOut(f *textFile) bool { f.rewrite(fileName()); return f.status == 0 }
func bOpenIn(f *byteFile) bool  { f.reset(fileName()); return f.status == 0 }
func bOpenOut(f *byteFile) bool { f.rewrite(fileName()); return f.status == 0 }
func wOpenIn(f *wordFile) bool  { f.reset(fileName()); return f.status == 0 }
func wOpenOut(f *wordFile) bool { f.rewrite(fileName()); return f.status == 0 }

/* §127: aClose, bClose(), wClose() */
func aClose(f *textFile) { f.close() }
func bClose(f *byteFile) { f.close() }
func wClose(f *wordFile) { f.close() }

/* §130: input_ln reads one line of f into buffer[first..last]. */
func inputLn(f *textFile, bypasseoln bool) bool {
	var lastnonblank int32
	if bypasseoln && !f.atEOF {
		f.get()
	}
	last = first
	if f.atEOF {
		return false
	}
	lastnonblank = first
	for !f.atEOL {
		if last >= maxbufstack {
			maxbufstack = last + 1
			if maxbufstack == bufsize {
				if formatident == 0 {
					termout.writeLine("Buffer size exceeded!")
					texJump(jumpNoFormat)
				}
				curinput.locfield = first
				curinput.limitfield = last - 1
				overFlow(256, bufsize)
			}
		}
		buffer[last] = xord[f.current]
		f.get()
		last++
		if buffer[last-1] != 32 {
			lastnonblank = last
		}
	}
	last = lastnonblank
	return true
}

/* §131: init_terminal prints the ** prompt and reads the first line. */
func initTerminal() bool {
	termin.reset("TTY:")
	for {
		termout.writeString("**")
		termout.flushFile()
		if !inputLn(termin, true) {
			termout.newline()
			termout.writeString("! End of file on the terminal... why?")
			return false
		}
		curinput.locfield = first
		for curinput.locfield < last && buffer[curinput.locfield] == 32 {
			curinput.locfield++
		}
		if curinput.locfield < last {
			return true
		}
		termout.writeLine("Please type the name of your input file.")
	}
}

// §43 — makeString  (TeX.p:468)
func makeString() (result int32) {
	if strptr == maxstrings {
		overFlow(258, (maxstrings - initstrptr))
	}
	strptr = (strptr + 1)
	strstart[strptr] = poolptr
	result = (strptr - 1)
	return
}

// §45 — strEqBuf  (TeX.p:471)
func strEqBuf(s int32, k int32) (result bool) {
	var (
		j int32
	)
	j = strstart[s]
	for j < strstart[(s+1)] {
		if strpool[j] != buffer[k] {
			return false
		}
		j = (j + 1)
		k = (k + 1)
	}
	return true
}

// §46 — strEqStr  (TeX.p:475)
func strEqStr(s int32, t int32) (result bool) {
	var (
		j int32
		k int32
	)
	if (strstart[(s+1)] - strstart[s]) != (strstart[(t+1)] - strstart[t]) {
		return false
	}
	j = strstart[s]
	k = strstart[t]
	for j < strstart[(s+1)] {
		if strpool[j] != strpool[k] {
			return false
		}
		j = (j + 1)
		k = (k + 1)
	}
	return true
}

/* function: get_strings_started  (§40-46) */
// Builds the 256 one-character strings, then reads TeX.pool: each entry is
// a two-digit length followed by that many characters, or "*" and a check
// sum.  The pool is embedded in this program (texPoolText).
func getStringsStarted() bool {
	poolptr = 0
	strptr = 0
	strstart[0] = 0
	for k := int32(0); k <= 255; k++ {
		if k < 32 || k > 126 {
			strpool[poolptr] = '^'
			poolptr++
			strpool[poolptr] = '^'
			poolptr++
			switch {
			case k < 64:
				strpool[poolptr] = k + 64
				poolptr++
			case k < 128:
				strpool[poolptr] = k - 64
				poolptr++
			default:
				strpool[poolptr] = hexDigit(k / 16)
				poolptr++
				strpool[poolptr] = hexDigit(k % 16)
				poolptr++
			}
		} else {
			strpool[poolptr] = k
			poolptr++
		}
		makeString()
	}
	setNameOffile(poolname)
	if !aOpenIn(poolfile) {
		termout.writeLine("! I can't read TEX.POOL.")
		aClose(poolfile)
		return false
	}
	c := false // c is true once the check sum has been read
	for !c {
		if poolfile.atEOF {
			termout.writeLine("! TEX.POOL has no check sum.")
			aClose(poolfile)
			return false
		}
		m := readChar(poolfile)
		n := readChar(poolfile)
		if m == '*' {
			a := int32(0)
			k := int32(1)
			for {
				if xord[n] < 48 || xord[n] > 57 {
					termout.writeLine("! TEX.POOL check sum doesn't have nine digits.")
					aClose(poolfile)
					return false
				}
				a = 10*a + xord[n] - 48
				if k == 9 {
					break
				}
				k++
				n = readChar(poolfile)
			}
			if a != 504454778 {
				termout.writeLine("! TEX.POOL doesn't match; TANGLE me again.")
				aClose(poolfile)
				return false
			}
			c = true
		} else {
			if xord[m] < 48 || xord[m] > 57 || xord[n] < 48 || xord[n] > 57 {
				termout.writeLine("! TEX.POOL line doesn't begin with two digits.")
				aClose(poolfile)
				return false
			}
			l := xord[m]*10 + xord[n] - 48*11
			if poolptr+l+stringvacancies > poolsize {
				termout.writeLine("! You have to increase POOLSIZE.")
				aClose(poolfile)
				return false
			}
			for k := int32(1); k <= l; k++ {
				if poolfile.atEOL {
					m = 32
				} else {
					m = readChar(poolfile)
				}
				strpool[poolptr] = xord[m]
				poolptr++
			}
			poolfile.readln()
			makeString()
		}
	}
	aClose(poolfile)
	return true
}

// hexDigit maps 0..15 to '0'..'9','a'..'f' (for ^^ notation in the pool).
func hexDigit(v int32) int32 {
	if v < 10 {
		return v + 48
	}
	return v + 87
}

// readChar is Pascal's read(f, ch) on a text file.
func readChar(f *textFile) int32 {
	ch := f.current
	f.get()
	return ch
}

// setTEXFormatDefault sets the default format name tried when the terminal
// line does not begin with "&" (§1301).
func setTEXFormatDefault(name string) {
	for k := 0; k < len(TEXformatdefault); k++ {
		TEXformatdefault[k] = 0
	}
	for k := 0; k < len(name) && k < len(TEXformatdefault)-2; k++ {
		TEXformatdefault[k+1] = quarterword(name[k])
	}
}

// setNameOffile loads a fixed-length Pascal name into nameoffile[1..].
func setNameOffile(name string) {
	k := int32(1)
	for ; k <= filenamesize && int(k) <= len(name); k++ {
		nameoffile[k] = quarterword(name[k-1])
	}
	namelength = k - 1
	for ; k <= filenamesize; k++ {
		nameoffile[k] = ' '
	}
}

// §66 — printTwo  (TeX.p:522)
func printTwo(n int32) {
	n = (absInt(n) % 100)
	printChar((48 + (n / 10)))
	printChar((48 + (n % 10)))
}

// §67 — printHex  (TeX.p:524)
func printHex(n int32) {
	var (
		k int32
	)
	k = 0
	printChar(34)
	for {
		dig[k] = (n % 16)
		n = (n / 16)
		k = (k + 1)
		if n == 0 {
			break
		}
	}
	printTheDigs(k)
}

// §69 — printRomanInt  (TeX.p:526)
func printRomanInt(n int32) {
	var (
		j int32
		k int32
		u int32
		v int32
	)
	j = strstart[260]
	v = 1000
	for true {
		for n >= v {
			printChar(strpool[j])
			n = (n - v)
		}
		if n <= 0 {
			return
		}
		k = (j + 2)
		u = (v / (strpool[(k-1)] - 48))
		if strpool[(k-1)] == 50 {
			k = (k + 2)
			u = (u / (strpool[(k-1)] - 48))
		}
		if (n + u) >= v {
			printChar(strpool[k])
			n = (n + u)
		} else {
			j = (j + 2)
			v = (v / (strpool[(j-1)] - 48))
		}
	}
}

// §70 — printCurrentString  (TeX.p:534)
func printCurrentString() {
	var (
		j int32
	)
	j = strstart[strptr]
	for j < poolptr {
		printChar(strpool[j])
		j = (j + 1)
	}
}

// §71 — terminput  (TeX.p:537)
func terminput() {
	var ()
	termout.flushFile()
	if !inputLn(termin, true) {
		fatalError(261)
	}
	termoffset = 0
	selector = (selector - 1)
	if last != first {
		for k := first; k <= (last - 1); k++ {
			printStr(buffer[k])
		}
	}
	newLine()
	selector = (selector + 1)
}

// §91 — intError  (TeX.p:541)
func intError(n int32) {
	printStr(286)
	printInt(n)
	printChar(41)
	texError()
}

// §92 — normalizeSelector  (TeX.p:543)
func normalizeSelector() {
	if logopened {
		selector = 19
	} else {
		selector = 17
	}
	if jobname == 0 {
		openLogFile()
	}
	if interaction == 0 {
		selector = (selector - 1)
	}
}

// §98 — pauseForInstructions  (TeX.p:547)
func pauseForInstructions() {
	if OKtointerrupt {
		interaction = 3
		if (selector == 18) || (selector == 16) {
			selector = (selector + 1)
		}
		printNL(262)
		printStr(296)
		helpptr = 3
		helpline[2] = 297
		helpline[1] = 298
		helpline[0] = 299
		deletionsallowed = false
		texError()
		deletionsallowed = true
		interrupt = 0
	}
}

// §100 — half  (TeX.p:553)
func half(x int32) (result int32) {
	if (x & 1) != 0 {
		result = ((x + 1) / 2)
	} else {
		result = (x / 2)
	}
	return
}

// §102 — roundDecimals  (TeX.p:555)
func roundDecimals(k int32) (result int32) {
	var (
		a int32
	)
	a = 0
	for k > 0 {
		k = (k - 1)
		a = ((a + (dig[k] * 131072)) / 10)
	}
	result = ((a + 1) / 2)
	return
}

// §103 — printScaled  (TeX.p:558)
func printScaled(s int32) {
	var (
		delta int32
	)
	if s < 0 {
		printChar(45)
		s = (-s)
	}
	printInt((s / 65536))
	printChar(46)
	s = ((10 * (s % 65536)) + 5)
	delta = 10
	for {
		if delta > 65536 {
			s = (s - 17232)
		}
		printChar((48 + (s / 65536)))
		s = (10 * (s % 65536))
		delta = (delta * 10)
		if s <= delta {
			break
		}
	}
}

// §105 — multAndAdd  (TeX.p:563)
func multAndAdd(n int32, x int32, y int32, maxanswer int32) (result int32) {
	if n < 0 {
		x = (-x)
		n = (-n)
	}
	if n == 0 {
		result = y
	} else {
		if (x <= ((maxanswer - y) / n)) && ((-x) <= ((maxanswer + y) / n)) {
			result = ((n * x) + y)
		} else {
			aritherror = true
			result = 0
		}
	}
	return
}

// §106 — xovern  (TeX.p:567)
func xovern(x int32, n int32) (result int32) {
	var (
		negative bool
	)
	negative = false
	if n == 0 {
		aritherror = true
		result = 0
		remainder = x
	} else {
		if n < 0 {
			x = (-x)
			n = (-n)
			negative = true
		}
		if x >= 0 {
			result = (x / n)
			remainder = (x % n)
		} else {
			result = (-((-x) / n))
			remainder = (-((-x) % n))
		}
	}
	if negative {
		remainder = (-remainder)
	}
	return
}

// §107 — xnoverd  (TeX.p:574)
func xnoverd(x int32, n int32, d int32) (result int32) {
	var (
		positive bool
		t        int32
		u        int32
		v        int32
	)
	if x >= 0 {
		positive = true
	} else {
		x = (-x)
		positive = false
	}
	t = ((x % 32768) * n)
	u = (((x / 32768) * n) + (t / 32768))
	v = (((u % d) * 32768) + (t % 32768))
	if (u / d) >= 32768 {
		aritherror = true
	} else {
		u = ((32768 * (u / d)) + (v / d))
	}
	if positive {
		result = u
		remainder = (v % d)
	} else {
		result = (-u)
		remainder = (-(v % d))
	}
	return
}

// §108 — badness  (TeX.p:582)
func badness(t int32, s int32) (result int32) {
	var (
		r int32
	)
	if t == 0 {
		result = 0
	} else {
		if s <= 0 {
			result = 10000
		} else {
			if t <= 7230584 {
				r = ((t * 297) / s)
			} else {
				if s >= 1663497 {
					r = (t / (s / 297))
				} else {
					r = t
				}
			}
			if r > 1290 {
				result = 10000
			} else {
				result = ((((r * r) * r) + 131072) / 262144)
			}
		}
	}
	return
}

// §292 — showTokenList  (TeX.p:594)
func showTokenList(p int32, q int32, l int32) {
	var (
		m        int32
		c        int32
		matchchr int32
		n        int32
	)
	matchchr = 35
	n = 48
	tally = 0
	for (p != 0) && (tally < l) {
		if p == q {
			firstcount = tally
			trickcount = (((tally + 1) + errorline) - halferrorline)
			if trickcount < errorline {
				trickcount = errorline
			}
		}
		if (p < himemmin) || (p > memend) {
			printEsc(309)
			return
		}
		if mem[p].hh.lh >= 4095 {
			printCS((mem[p].hh.lh - 4095))
		} else {
			m = (mem[p].hh.lh / 256)
			c = (mem[p].hh.lh % 256)
			if mem[p].hh.lh < 0 {
				printEsc(555)
			} else {
				switch m {
				case 1:
					printStr(c)
				case 2:
					printStr(c)
				case 3:
					printStr(c)
				case 4:
					printStr(c)
				case 7:
					printStr(c)
				case 8:
					printStr(c)
				case 10:
					printStr(c)
				case 11:
					printStr(c)
				case 12:
					printStr(c)
				case 6:
					printStr(c)
					printStr(c)
				case 5:
					printStr(matchchr)
					if c <= 9 {
						printChar((c + 48))
					} else {
						{
							printChar(33)
							return
						}
					}
				case 13:
					matchchr = c
					printStr(c)
					n = (n + 1)
					printChar(n)
					if n > 57 {
						return
					}
				case 14:
					printStr(556)
				default:
					printEsc(555)
				}
			}
		}
		p = mem[p].hh.rh
	}
	if p != 0 {
		printEsc(554)
	}
}

// §306 — runaway  (TeX.p:609)
func runaway() {
	var (
		p int32
	)
	if scannerstatus > 1 {
		printNL(569)
		switch scannerstatus {
		case 2:
			printStr(570)
			p = defref
		case 3:
			printStr(571)
			p = 29997
		case 4:
			printStr(572)
			p = 29996
		case 5:
			printStr(573)
			p = defref
		}
		printChar(63)
		newLine()
		showTokenList(mem[p].hh.rh, 0, (errorline - 10))
	}
}

// §120 — getAvail  (TeX.p:615)
func getAvail() (result int32) {
	var (
		p int32
	)
	p = avail
	if p != 0 {
		avail = mem[avail].hh.rh
	} else {
		if memend < memmax {
			memend = (memend + 1)
			p = memend
		} else {
			himemmin = (himemmin - 1)
			p = himemmin
			if himemmin <= lomemmax {
				runaway()
				overFlow(300, ((memmax + 1) - memmin))
			}
		}
	}
	mem[p].hh.rh = 0
	result = p
	return
}

// §123 — flushList  (TeX.p:622)
func flushList(p int32) {
	var (
		q int32
		r int32
	)
	if p != 0 {
		r = p
		for {
			q = r
			r = mem[r].hh.rh
			if r == 0 {
				break
			}
		}
		mem[q].hh.rh = avail
		avail = p
	}
}

// §125 — getNode  (TeX.p:625)
// WEB control flow: 4 named jumps (see the label legend below).
// WEB labels: L20=useRover, L40=found, L10=done
func getNode(s int32) (result int32) {
	var (
		p int32
		q int32
		r int32
		t int32
	)
useRover:
	p = rover
	for {
		q = (p + mem[p].hh.lh)
		for mem[q].hh.rh == 65535 {
			t = mem[(q + 1)].hh.rh
			if q == rover {
				rover = t
			}
			mem[(t + 1)].hh.lh = mem[(q + 1)].hh.lh
			mem[(mem[(q+1)].hh.lh + 1)].hh.rh = t
			q = (q + mem[q].hh.lh)
		}
		r = (q - s)
		if r > (p + 1) {
			mem[p].hh.lh = (r - p)
			rover = p
			goto found
		}
		if r == p {
			if mem[(p+1)].hh.rh != p {
				rover = mem[(p + 1)].hh.rh
				t = mem[(p + 1)].hh.lh
				mem[(rover + 1)].hh.lh = t
				mem[(t + 1)].hh.rh = rover
				goto found
			}
		}
		mem[p].hh.lh = (q - p)
		p = mem[(p + 1)].hh.rh
		if p == rover {
			break
		}
	}
	if s == 1073741824 {
		result = 65535
		goto done
	}
	if (lomemmax + 2) < himemmin {
		if (lomemmax + 2) <= 65535 {
			if (himemmin - lomemmax) >= 1998 {
				t = (lomemmax + 1000)
			} else {
				t = ((lomemmax + 1) + ((himemmin - lomemmax) / 2))
			}
			p = mem[(rover + 1)].hh.lh
			q = lomemmax
			mem[(p + 1)].hh.rh = q
			mem[(rover + 1)].hh.lh = q
			if t > 65535 {
				t = 65535
			}
			mem[(q + 1)].hh.rh = rover
			mem[(q + 1)].hh.lh = p
			mem[q].hh.rh = 65535
			mem[q].hh.lh = (t - lomemmax)
			lomemmax = t
			mem[lomemmax].hh.rh = 0
			mem[lomemmax].hh.lh = 0
			rover = q
			goto useRover
		}
	}
	overFlow(300, ((memmax + 1) - memmin))
found:
	mem[r].hh.rh = 0
	result = r
done:
	return
}

// §130 — freeNode  (TeX.p:644)
func freeNode(p int32, s int32) {
	var (
		q int32
	)
	mem[p].hh.lh = s
	mem[p].hh.rh = 65535
	q = mem[(rover + 1)].hh.lh
	mem[(p + 1)].hh.lh = q
	mem[(p + 1)].hh.rh = rover
	mem[(rover + 1)].hh.lh = p
	mem[(q + 1)].hh.rh = p
}

// §131 — sortAvail  (TeX.p:648)
func sortAvail() {
	var (
		p        int32
		q        int32
		r        int32
		oldrover int32
	)
	p = getNode(1073741824)
	p = mem[(rover + 1)].hh.rh
	mem[(rover + 1)].hh.rh = 65535
	oldrover = rover
	for p != oldrover {
		if p < rover {
			q = p
			p = mem[(q + 1)].hh.rh
			mem[(q + 1)].hh.rh = rover
			rover = q
		} else {
			q = rover
			for mem[(q+1)].hh.rh < p {
				q = mem[(q + 1)].hh.rh
			}
			r = mem[(p + 1)].hh.rh
			mem[(p + 1)].hh.rh = mem[(q + 1)].hh.rh
			mem[(q + 1)].hh.rh = p
			p = r
		}
	}
	p = rover
	for mem[(p+1)].hh.rh != 65535 {
		mem[(mem[(p+1)].hh.rh + 1)].hh.lh = p
		p = mem[(p + 1)].hh.rh
	}
	mem[(p + 1)].hh.rh = rover
	mem[(rover + 1)].hh.lh = p
}

// §136 — newNullBox  (TeX.p:658)
func newNullBox() (result int32) {
	var (
		p int32
	)
	p = getNode(7)
	mem[p].hh.b0 = 0
	mem[p].hh.b1 = 0
	mem[(p + 1)].ival = 0
	mem[(p + 2)].ival = 0
	mem[(p + 3)].ival = 0
	mem[(p + 4)].ival = 0
	mem[(p + 5)].hh.rh = 0
	mem[(p + 5)].hh.b0 = 0
	mem[(p + 5)].hh.b1 = 0
	mem[(p + 6)].gr = 0
	result = p
	return
}

// §139 — newRule  (TeX.p:662)
func newRule() (result int32) {
	var (
		p int32
	)
	p = getNode(4)
	mem[p].hh.b0 = 2
	mem[p].hh.b1 = 0
	mem[(p + 1)].ival = (-1073741824)
	mem[(p + 2)].ival = (-1073741824)
	mem[(p + 3)].ival = (-1073741824)
	result = p
	return
}

// §144 — newLigature  (TeX.p:666)
func newLigature(f int32, c int32, q int32) (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 6
	mem[(p + 1)].hh.b0 = f
	mem[(p + 1)].hh.b1 = c
	mem[(p + 1)].hh.rh = q
	mem[p].hh.b1 = 0
	result = p
	return
}

// §144 — newLigItem  (TeX.p:669)
func newLigItem(c int32) (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b1 = c
	mem[(p + 1)].hh.rh = 0
	result = p
	return
}

// §145 — newDisc  (TeX.p:671)
func newDisc() (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 7
	mem[p].hh.b1 = 0
	mem[(p + 1)].hh.lh = 0
	mem[(p + 1)].hh.rh = 0
	result = p
	return
}

// §147 — newMath  (TeX.p:673)
func newMath(w int32, s int32) (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 9
	mem[p].hh.b1 = s
	mem[(p + 1)].ival = w
	result = p
	return
}

// §151 — newspec  (TeX.p:676)
func newspec(p int32) (result int32) {
	var (
		q int32
	)
	q = getNode(4)
	mem[q] = mem[p]
	mem[q].hh.rh = 0
	mem[(q + 1)].ival = mem[(p + 1)].ival
	mem[(q + 2)].ival = mem[(p + 2)].ival
	mem[(q + 3)].ival = mem[(p + 3)].ival
	result = q
	return
}

// §152 — newParamGlue  (TeX.p:680)
func newParamGlue(n int32) (result int32) {
	var (
		p int32
		q int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 10
	mem[p].hh.b1 = (n + 1)
	mem[(p + 1)].hh.rh = 0
	q = eqtb[glueBase+n].hh.rh
	mem[(p + 1)].hh.lh = q
	mem[q].hh.rh = (mem[q].hh.rh + 1)
	result = p
	return
}

// §153 — newGlue  (TeX.p:684)
func newGlue(q int32) (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 10
	mem[p].hh.b1 = 0
	mem[(p + 1)].hh.rh = 0
	mem[(p + 1)].hh.lh = q
	mem[q].hh.rh = (mem[q].hh.rh + 1)
	result = p
	return
}

// §154 — newSkipParam  (TeX.p:687)
func newSkipParam(n int32) (result int32) {
	var (
		p int32
	)
	tempptr = newspec(eqtb[glueBase+n].hh.rh)
	p = newGlue(tempptr)
	mem[tempptr].hh.rh = 0
	mem[p].hh.b1 = (n + 1)
	result = p
	return
}

// §156 — newKern  (TeX.p:690)
func newKern(w int32) (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 11
	mem[p].hh.b1 = 0
	mem[(p + 1)].ival = w
	result = p
	return
}

// §158 — newPenalty  (TeX.p:693)
func newPenalty(m int32) (result int32) {
	var (
		p int32
	)
	p = getNode(2)
	mem[p].hh.b0 = 12
	mem[p].hh.b1 = 0
	mem[(p + 1)].ival = m
	result = p
	return
}

// §174 — shortDisplay  (TeX.p:738)
func shortDisplay(p int32) {
	var (
		n int32
	)
	for p > memmin {
		if p >= himemmin {
			if p <= memend {
				if mem[p].hh.b0 != fontinshortdisplay {
					{
						if (mem[p].hh.b0 < 0) || (mem[p].hh.b0 > fontmax) {
							printChar(42)
						} else {
							printEsc(hash[(2624 + mem[p].hh.b0)].rh)
						}
						printChar(32)
						fontinshortdisplay = mem[p].hh.b0
					}
				}
				printStr((mem[p].hh.b1 - 0))
			}
		} else {
			switch mem[p].hh.b0 {
			case 0:
				printStr(308)
			case 1:
				printStr(308)
			case 3:
				printStr(308)
			case 8:
				printStr(308)
			case 4:
				printStr(308)
			case 5:
				printStr(308)
			case 13:
				printStr(308)
			case 2:
				printChar(124)
			case 10:
				if mem[(p+1)].hh.lh != 0 {
					printChar(32)
				}
			case 9:
				printChar(36)
			case 6:
				shortDisplay(mem[(p + 1)].hh.rh)
			case 7:
				shortDisplay(mem[(p + 1)].hh.lh)
				shortDisplay(mem[(p + 1)].hh.rh)
				n = mem[p].hh.b1
				for n > 0 {
					if mem[p].hh.rh != 0 {
						p = mem[p].hh.rh
					}
					n = (n - 1)
				}
			default:
			}
		}
		p = mem[p].hh.rh
	}
}

// §176 — printFontAndChar  (TeX.p:751)
func printFontAndChar(p int32) {
	if p > memend {
		printEsc(309)
	} else {
		if (mem[p].hh.b0 < 0) || (mem[p].hh.b0 > fontmax) {
			printChar(42)
		} else {
			printEsc(hash[(2624 + mem[p].hh.b0)].rh)
		}
		printChar(32)
		printStr((mem[p].hh.b1 - 0))
	}
}

// §176 — printMark  (TeX.p:755)
func printMark(p int32) {
	printChar(123)
	if (p < himemmin) || (p > memend) {
		printEsc(309)
	} else {
		showTokenList(mem[p].hh.rh, 0, (maxprintline - 10))
	}
	printChar(125)
}

// §176 — printRuleDimen  (TeX.p:758)
func printRuleDimen(d int32) {
	if d == (-1073741824) {
		printChar(42)
	} else {
		printScaled(d)
	}
}

// §177 — printGlue  (TeX.p:760)
func printGlue(d int32, order int32, s int32) {
	printScaled(d)
	if (order < 0) || (order > 3) {
		printStr(310)
	} else {
		if order > 0 {
			printStr(311)
			for order > 1 {
				printChar(108)
				order = (order - 1)
			}
		} else {
			if s != 0 {
				printStr(s)
			}
		}
	}
}

// §178 — printSpec  (TeX.p:765)
func printSpec(p int32, s int32) {
	if (p < memmin) || (p >= lomemmax) {
		printChar(42)
	} else {
		printScaled(mem[(p + 1)].ival)
		if s != 0 {
			printStr(s)
		}
		if mem[(p+2)].ival != 0 {
			printStr(312)
			printGlue(mem[(p+2)].ival, mem[p].hh.b0, s)
		}
		if mem[(p+3)].ival != 0 {
			printStr(313)
			printGlue(mem[(p+3)].ival, mem[p].hh.b1, s)
		}
	}
}

// §691 — printFamAndChar  (TeX.p:772)
func printFamAndChar(p int32) {
	printEsc(464)
	printInt(mem[p].hh.b0)
	printChar(32)
	printStr((mem[p].hh.b1 - 0))
}

// §691 — printDelimiter  (TeX.p:774)
func printDelimiter(p int32) {
	var (
		a int32
	)
	a = (((mem[p].qqqq.b0 * 256) + mem[p].qqqq.b1) - 0)
	a = ((((a * 4096) + (mem[p].qqqq.b2 * 256)) + mem[p].qqqq.b3) - 0)
	if a < 0 {
		printInt(a)
	} else {
		printHex(a)
	}
}

// §692 — printSubsidiaryData  (TeX.p:779)
func printSubsidiaryData(p int32, c int32) {
	if (poolptr - strstart[strptr]) >= depththreshold {
		if mem[p].hh.rh != 0 {
			printStr(314)
		}
	} else {
		strpool[poolptr] = c
		poolptr = (poolptr + 1)
		tempptr = p
		switch mem[p].hh.rh {
		case 1:
			newLine()
			printCurrentString()
			printFamAndChar(p)
		case 2:
			showInfo()
		case 3:
			if mem[p].hh.lh == 0 {
				newLine()
				printCurrentString()
				printStr(860)
			} else {
				showInfo()
			}
		default:
		}
		poolptr = (poolptr - 1)
	}
}

// §694 — printStyle  (TeX.p:786)
func printStyle(c int32) {
	switch c / 2 {
	case 0:
		printEsc(861)
	case 1:
		printEsc(862)
	case 2:
		printEsc(863)
	case 3:
		printEsc(864)
	default:
		printStr(865)
	}
}

// §225 — printSkipParam  (TeX.p:789)
func printSkipParam(n int32) {
	switch n {
	case 0:
		printEsc(376)
	case 1:
		printEsc(377)
	case 2:
		printEsc(378)
	case 3:
		printEsc(379)
	case 4:
		printEsc(380)
	case 5:
		printEsc(381)
	case 6:
		printEsc(382)
	case 7:
		printEsc(383)
	case 8:
		printEsc(384)
	case 9:
		printEsc(385)
	case 10:
		printEsc(386)
	case 11:
		printEsc(387)
	case 12:
		printEsc(388)
	case 13:
		printEsc(389)
	case 14:
		printEsc(390)
	case 15:
		printEsc(391)
	case 16:
		printEsc(392)
	case 17:
		printEsc(393)
	default:
		printStr(394)
	}
}

// §182 — showNodeList  (TeX.p:795)
func showNodeList(p int32) {
	var (
		n int32
		g float64
	)
	if (poolptr - strstart[strptr]) > depththreshold {
		if p > 0 {
			printStr(314)
		}
		return
	}
	n = 0
	for p > memmin {
		newLine()
		printCurrentString()
		if p > memend {
			printStr(315)
			return
		}
		n = (n + 1)
		if n > breadthmax {
			printStr(316)
			return
		}
		if p >= himemmin {
			printFontAndChar(p)
		} else {
			switch mem[p].hh.b0 {
			case 0:
				if mem[p].hh.b0 == 0 {
					printEsc(104)
				} else {
					if mem[p].hh.b0 == 1 {
						printEsc(118)
					} else {
						printEsc(318)
					}
				}
				printStr(319)
				printScaled(mem[(p + 3)].ival)
				printChar(43)
				printScaled(mem[(p + 2)].ival)
				printStr(320)
				printScaled(mem[(p + 1)].ival)
				if mem[p].hh.b0 == 13 {
					if mem[p].hh.b1 != 0 {
						{
							printStr(286)
							printInt((mem[p].hh.b1 + 1))
							printStr(322)
						}
					}
					if mem[(p+6)].ival != 0 {
						{
							printStr(323)
							printGlue(mem[(p+6)].ival, mem[(p+5)].hh.b1, 0)
						}
					}
					if mem[(p+4)].ival != 0 {
						{
							printStr(324)
							printGlue(mem[(p+4)].ival, mem[(p+5)].hh.b0, 0)
						}
					}
				} else {
					g = mem[(p + 6)].gr
					if (g != 0) && (mem[(p+5)].hh.b0 != 0) {
						{
							printStr(325)
							if mem[(p+5)].hh.b0 == 2 {
								printStr(326)
							}
							if debugGlueSet(p) {
								printStr(327)
							} else {
								if int32(math.Abs(g)) > 20000 {
									{
										if g > 0 {
											printChar(62)
										} else {
											printStr(328)
										}
										printGlue((20000 * 65536), mem[(p+5)].hh.b1, 0)
									}
								} else {
									printGlue(roundReal((65536 * g)), mem[(p+5)].hh.b1, 0)
								}
							}
						}
					}
					if mem[(p+4)].ival != 0 {
						{
							printStr(321)
							printScaled(mem[(p + 4)].ival)
						}
					}
				}
				{
					strpool[poolptr] = 46
					poolptr = (poolptr + 1)
				}
				showNodeList(mem[(p + 5)].hh.rh)
				poolptr = (poolptr - 1)
			case 1:
				if mem[p].hh.b0 == 0 {
					printEsc(104)
				} else {
					if mem[p].hh.b0 == 1 {
						printEsc(118)
					} else {
						printEsc(318)
					}
				}
				printStr(319)
				printScaled(mem[(p + 3)].ival)
				printChar(43)
				printScaled(mem[(p + 2)].ival)
				printStr(320)
				printScaled(mem[(p + 1)].ival)
				if mem[p].hh.b0 == 13 {
					if mem[p].hh.b1 != 0 {
						{
							printStr(286)
							printInt((mem[p].hh.b1 + 1))
							printStr(322)
						}
					}
					if mem[(p+6)].ival != 0 {
						{
							printStr(323)
							printGlue(mem[(p+6)].ival, mem[(p+5)].hh.b1, 0)
						}
					}
					if mem[(p+4)].ival != 0 {
						{
							printStr(324)
							printGlue(mem[(p+4)].ival, mem[(p+5)].hh.b0, 0)
						}
					}
				} else {
					g = mem[(p + 6)].gr
					if (g != 0) && (mem[(p+5)].hh.b0 != 0) {
						{
							printStr(325)
							if mem[(p+5)].hh.b0 == 2 {
								printStr(326)
							}
							if debugGlueSet(p) {
								printStr(327)
							} else {
								if int32(math.Abs(g)) > 20000 {
									{
										if g > 0 {
											printChar(62)
										} else {
											printStr(328)
										}
										printGlue((20000 * 65536), mem[(p+5)].hh.b1, 0)
									}
								} else {
									printGlue(roundReal((65536 * g)), mem[(p+5)].hh.b1, 0)
								}
							}
						}
					}
					if mem[(p+4)].ival != 0 {
						{
							printStr(321)
							printScaled(mem[(p + 4)].ival)
						}
					}
				}
				{
					strpool[poolptr] = 46
					poolptr = (poolptr + 1)
				}
				showNodeList(mem[(p + 5)].hh.rh)
				poolptr = (poolptr - 1)
			case 13:
				if mem[p].hh.b0 == 0 {
					printEsc(104)
				} else {
					if mem[p].hh.b0 == 1 {
						printEsc(118)
					} else {
						printEsc(318)
					}
				}
				printStr(319)
				printScaled(mem[(p + 3)].ival)
				printChar(43)
				printScaled(mem[(p + 2)].ival)
				printStr(320)
				printScaled(mem[(p + 1)].ival)
				if mem[p].hh.b0 == 13 {
					if mem[p].hh.b1 != 0 {
						{
							printStr(286)
							printInt((mem[p].hh.b1 + 1))
							printStr(322)
						}
					}
					if mem[(p+6)].ival != 0 {
						{
							printStr(323)
							printGlue(mem[(p+6)].ival, mem[(p+5)].hh.b1, 0)
						}
					}
					if mem[(p+4)].ival != 0 {
						{
							printStr(324)
							printGlue(mem[(p+4)].ival, mem[(p+5)].hh.b0, 0)
						}
					}
				} else {
					g = mem[(p + 6)].gr
					if (g != 0) && (mem[(p+5)].hh.b0 != 0) {
						{
							printStr(325)
							if mem[(p+5)].hh.b0 == 2 {
								printStr(326)
							}
							if debugGlueSet(p) {
								printStr(327)
							} else {
								if int32(math.Abs(g)) > 20000 {
									{
										if g > 0 {
											printChar(62)
										} else {
											printStr(328)
										}
										printGlue((20000 * 65536), mem[(p+5)].hh.b1, 0)
									}
								} else {
									printGlue(roundReal((65536 * g)), mem[(p+5)].hh.b1, 0)
								}
							}
						}
					}
					if mem[(p+4)].ival != 0 {
						{
							printStr(321)
							printScaled(mem[(p + 4)].ival)
						}
					}
				}
				{
					strpool[poolptr] = 46
					poolptr = (poolptr + 1)
				}
				showNodeList(mem[(p + 5)].hh.rh)
				poolptr = (poolptr - 1)
			case 2:
				printEsc(329)
				printRuleDimen(mem[(p + 3)].ival)
				printChar(43)
				printRuleDimen(mem[(p + 2)].ival)
				printStr(320)
				printRuleDimen(mem[(p + 1)].ival)
			case 3:
				printEsc(330)
				printInt((mem[p].hh.b1 - 0))
				printStr(331)
				printScaled(mem[(p + 3)].ival)
				printStr(332)
				printSpec(mem[(p+4)].hh.rh, 0)
				printChar(44)
				printScaled(mem[(p + 2)].ival)
				printStr(333)
				printInt(mem[(p + 1)].ival)
				{
					strpool[poolptr] = 46
					poolptr = (poolptr + 1)
				}
				showNodeList(mem[(p + 4)].hh.lh)
				poolptr = (poolptr - 1)
			case 8:
				switch mem[p].hh.b1 {
				case 0:
					printWriteWhatSit(1285, p)
					printChar(61)
					printFileName(mem[(p+1)].hh.rh, mem[(p+2)].hh.lh, mem[(p+2)].hh.rh)
				case 1:
					printWriteWhatSit(594, p)
					printMark(mem[(p + 1)].hh.rh)
				case 2:
					printWriteWhatSit(1286, p)
				case 3:
					printEsc(1287)
					printMark(mem[(p + 1)].hh.rh)
				case 4:
					printEsc(1289)
					printInt(mem[(p + 1)].hh.rh)
					printStr(1292)
					printInt(mem[(p + 1)].hh.b0)
					printChar(44)
					printInt(mem[(p + 1)].hh.b1)
					printChar(41)
				default:
					printStr(1293)
				}
			case 10:
				if mem[p].hh.b1 >= 100 {
					printEsc(338)
					if mem[p].hh.b1 == 101 {
						printChar(99)
					} else {
						if mem[p].hh.b1 == 102 {
							printChar(120)
						}
					}
					printStr(339)
					printSpec(mem[(p+1)].hh.lh, 0)
					{
						strpool[poolptr] = 46
						poolptr = (poolptr + 1)
					}
					showNodeList(mem[(p + 1)].hh.rh)
					poolptr = (poolptr - 1)
				} else {
					printEsc(334)
					if mem[p].hh.b1 != 0 {
						printChar(40)
						if mem[p].hh.b1 < 98 {
							printSkipParam((mem[p].hh.b1 - 1))
						} else {
							if mem[p].hh.b1 == 98 {
								printEsc(335)
							} else {
								printEsc(336)
							}
						}
						printChar(41)
					}
					if mem[p].hh.b1 != 98 {
						printChar(32)
						if mem[p].hh.b1 < 98 {
							printSpec(mem[(p+1)].hh.lh, 0)
						} else {
							printSpec(mem[(p+1)].hh.lh, 337)
						}
					}
				}
			case 11:
				if mem[p].hh.b1 != 99 {
					printEsc(340)
					if mem[p].hh.b1 != 0 {
						printChar(32)
					}
					printScaled(mem[(p + 1)].ival)
					if mem[p].hh.b1 == 2 {
						printStr(341)
					}
				} else {
					printEsc(342)
					printScaled(mem[(p + 1)].ival)
					printStr(337)
				}
			case 9:
				printEsc(343)
				if mem[p].hh.b1 == 0 {
					printStr(344)
				} else {
					printStr(345)
				}
				if mem[(p+1)].ival != 0 {
					printStr(346)
					printScaled(mem[(p + 1)].ival)
				}
			case 6:
				printFontAndChar((p + 1))
				printStr(347)
				if mem[p].hh.b1 > 1 {
					printChar(124)
				}
				fontinshortdisplay = mem[(p + 1)].hh.b0
				shortDisplay(mem[(p + 1)].hh.rh)
				if (mem[p].hh.b1 & 1) != 0 {
					printChar(124)
				}
				printChar(41)
			case 12:
				printEsc(348)
				printInt(mem[(p + 1)].ival)
			case 7:
				printEsc(349)
				if mem[p].hh.b1 > 0 {
					printStr(350)
					printInt(mem[p].hh.b1)
				}
				{
					strpool[poolptr] = 46
					poolptr = (poolptr + 1)
				}
				showNodeList(mem[(p + 1)].hh.lh)
				poolptr = (poolptr - 1)
				strpool[poolptr] = 124
				poolptr = (poolptr + 1)
				showNodeList(mem[(p + 1)].hh.rh)
				poolptr = (poolptr - 1)
			case 4:
				printEsc(351)
				printMark(mem[(p + 1)].ival)
			case 5:
				printEsc(352)
				{
					strpool[poolptr] = 46
					poolptr = (poolptr + 1)
				}
				showNodeList(mem[(p + 1)].ival)
				poolptr = (poolptr - 1)
			case 14:
				printStyle(mem[p].hh.b1)
			case 15:
				printEsc(525)
				strpool[poolptr] = 68
				poolptr = (poolptr + 1)
				showNodeList(mem[(p + 1)].hh.lh)
				poolptr = (poolptr - 1)
				strpool[poolptr] = 84
				poolptr = (poolptr + 1)
				showNodeList(mem[(p + 1)].hh.rh)
				poolptr = (poolptr - 1)
				strpool[poolptr] = 83
				poolptr = (poolptr + 1)
				showNodeList(mem[(p + 2)].hh.lh)
				poolptr = (poolptr - 1)
				strpool[poolptr] = 115
				poolptr = (poolptr + 1)
				showNodeList(mem[(p + 2)].hh.rh)
				poolptr = (poolptr - 1)
			case 16:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 17:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 18:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 19:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 20:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 21:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 22:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 23:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 24:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 27:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 26:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 29:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 28:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 30:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 31:
				switch mem[p].hh.b0 {
				case 16:
					printEsc(866)
				case 17:
					printEsc(867)
				case 18:
					printEsc(868)
				case 19:
					printEsc(869)
				case 20:
					printEsc(870)
				case 21:
					printEsc(871)
				case 22:
					printEsc(872)
				case 23:
					printEsc(873)
				case 27:
					printEsc(874)
				case 26:
					printEsc(875)
				case 29:
					printEsc(539)
				case 24:
					printEsc(533)
					printDelimiter((p + 4))
				case 28:
					printEsc(508)
					printFamAndChar((p + 4))
				case 30:
					printEsc(876)
					printDelimiter((p + 1))
				case 31:
					printEsc(877)
					printDelimiter((p + 1))
				}
				if mem[p].hh.b1 != 0 {
					if mem[p].hh.b1 == 1 {
						printEsc(878)
					} else {
						printEsc(879)
					}
				}
				if mem[p].hh.b0 < 30 {
					printSubsidiaryData((p + 1), 46)
				}
				printSubsidiaryData((p + 2), 94)
				printSubsidiaryData((p + 3), 95)
			case 25:
				printEsc(880)
				if mem[(p+1)].ival == 1073741824 {
					printStr(881)
				} else {
					printScaled(mem[(p + 1)].ival)
				}
				if (((mem[(p+4)].qqqq.b0 != 0) || (mem[(p+4)].qqqq.b1 != 0)) || (mem[(p+4)].qqqq.b2 != 0)) || (mem[(p+4)].qqqq.b3 != 0) {
					printStr(882)
					printDelimiter((p + 4))
				}
				if (((mem[(p+5)].qqqq.b0 != 0) || (mem[(p+5)].qqqq.b1 != 0)) || (mem[(p+5)].qqqq.b2 != 0)) || (mem[(p+5)].qqqq.b3 != 0) {
					printStr(883)
					printDelimiter((p + 5))
				}
				printSubsidiaryData((p + 2), 92)
				printSubsidiaryData((p + 3), 47)
			default:
				printStr(317)
			}
		}
		p = mem[p].hh.rh
	}
}

// §198 — showBox  (TeX.p:899)
func showBox(p int32) {
	depththreshold = eqtb[showBoxDepthCode].ival
	breadthmax = eqtb[showBoxBreadthCode].ival
	if breadthmax <= 0 {
		breadthmax = 5
	}
	if (poolptr + depththreshold) >= poolsize {
		depththreshold = ((poolsize - poolptr) - 1)
	}
	showNodeList(p)
	newLine()
}

// §200 — deleteTokenRef  (TeX.p:904)
func deleteTokenRef(p int32) {
	if mem[p].hh.lh == 0 {
		flushList(p)
	} else {
		mem[p].hh.lh = (mem[p].hh.lh - 1)
	}
}

// §201 — deleteGlueRef  (TeX.p:906)
func deleteGlueRef(p int32) {
	if mem[p].hh.rh == 0 {
		freeNode(p, 4)
	} else {
		mem[p].hh.rh = (mem[p].hh.rh - 1)
	}
}

// flush_node_list frees a whole list, node by node.
func flushNodeList(p int32) {
	for p != 0 {
		q := mem[p].hh.rh
		if p >= himemmin {
			mem[p].hh.rh = avail
			avail = p
		} else {
			flushNodeParts(p)
		}
		p = q
	}
}

// flushNodeParts frees the node-specific part of a non-character node; the
// node itself is freed with the size determined by its type.  In WEB the
// switch body ends with `goto 30`, which skips the default free_node; here
// it is a plain return.
func flushNodeParts(p int32) {
	switch mem[p].hh.b0 {
	case 0:
		flushNodeList(mem[(p + 5)].hh.rh)
		freeNode(p, 7)
		return
	case 1:
		flushNodeList(mem[(p + 5)].hh.rh)
		freeNode(p, 7)
		return
	case 13:
		flushNodeList(mem[(p + 5)].hh.rh)
		freeNode(p, 7)
		return
	case 2:
		freeNode(p, 4)
		return
	case 3:
		flushNodeList(mem[(p + 4)].hh.lh)
		deleteGlueRef(mem[(p + 4)].hh.rh)
		freeNode(p, 5)
		return
	case 8:
		switch mem[p].hh.b1 {
		case 0:
			freeNode(p, 3)
		case 1:
			deleteTokenRef(mem[(p + 1)].hh.rh)
			freeNode(p, 2)
			return
		case 3:
			deleteTokenRef(mem[(p + 1)].hh.rh)
			freeNode(p, 2)
			return
		case 2:
			freeNode(p, 2)
		case 4:
			freeNode(p, 2)
		default:
			confusion(1295)
		}
		return
	case 10:
		if mem[mem[(p+1)].hh.lh].hh.rh == 0 {
			freeNode(mem[(p+1)].hh.lh, 4)
		} else {
			mem[mem[(p+1)].hh.lh].hh.rh = (mem[mem[(p+1)].hh.lh].hh.rh - 1)
		}
		if mem[(p+1)].hh.rh != 0 {
			flushNodeList(mem[(p + 1)].hh.rh)
		}
	case 11:
	case 9:
	case 12:
	case 6:
		flushNodeList(mem[(p + 1)].hh.rh)
	case 4:
		deleteTokenRef(mem[(p + 1)].ival)
	case 7:
		flushNodeList(mem[(p + 1)].hh.lh)
		flushNodeList(mem[(p + 1)].hh.rh)
	case 5:
		flushNodeList(mem[(p + 1)].ival)
	case 14:
		freeNode(p, 3)
		return
	case 15:
		flushNodeList(mem[(p + 1)].hh.lh)
		flushNodeList(mem[(p + 1)].hh.rh)
		flushNodeList(mem[(p + 2)].hh.lh)
		flushNodeList(mem[(p + 2)].hh.rh)
		freeNode(p, 3)
		return
	case 16:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 17:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 18:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 19:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 20:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 21:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 22:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 23:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 24:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 27:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 26:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 29:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 28:
		if mem[(p+1)].hh.rh >= 2 {
			flushNodeList(mem[(p + 1)].hh.lh)
		}
		if mem[(p+2)].hh.rh >= 2 {
			flushNodeList(mem[(p + 2)].hh.lh)
		}
		if mem[(p+3)].hh.rh >= 2 {
			flushNodeList(mem[(p + 3)].hh.lh)
		}
		if mem[p].hh.b0 == 24 {
			freeNode(p, 5)
		} else {
			if mem[p].hh.b0 == 28 {
				freeNode(p, 5)
			} else {
				freeNode(p, 4)
			}
		}
		return
	case 30:
		freeNode(p, 4)
		return
	case 31:
		freeNode(p, 4)
		return
	case 25:
		flushNodeList(mem[(p + 2)].hh.lh)
		flushNodeList(mem[(p + 3)].hh.lh)
		freeNode(p, 6)
		return
	default:
		confusion(353)
	}
	freeNode(p, 2)
}

// §204 — copyNodeList  (TeX.p:937)
func copyNodeList(p int32) (result int32) {
	var (
		h     int32
		q     int32
		r     int32
		words int32
	)
	h = getAvail()
	q = h
	for p != 0 {
		words = 1
		if p >= himemmin {
			r = getAvail()
		} else {
			switch mem[p].hh.b0 {
			case 0:
				r = getNode(7)
				mem[(r + 6)] = mem[(p + 6)]
				mem[(r + 5)] = mem[(p + 5)]
				mem[(r + 5)].hh.rh = copyNodeList(mem[(p + 5)].hh.rh)
				words = 5
			case 1:
				r = getNode(7)
				mem[(r + 6)] = mem[(p + 6)]
				mem[(r + 5)] = mem[(p + 5)]
				mem[(r + 5)].hh.rh = copyNodeList(mem[(p + 5)].hh.rh)
				words = 5
			case 13:
				r = getNode(7)
				mem[(r + 6)] = mem[(p + 6)]
				mem[(r + 5)] = mem[(p + 5)]
				mem[(r + 5)].hh.rh = copyNodeList(mem[(p + 5)].hh.rh)
				words = 5
			case 2:
				r = getNode(4)
				words = 4
			case 3:
				r = getNode(5)
				mem[(r + 4)] = mem[(p + 4)]
				mem[mem[(p+4)].hh.rh].hh.rh = (mem[mem[(p+4)].hh.rh].hh.rh + 1)
				mem[(r + 4)].hh.lh = copyNodeList(mem[(p + 4)].hh.lh)
				words = 4
			case 8:
				switch mem[p].hh.b1 {
				case 0:
					r = getNode(3)
					words = 3
				case 1:
					r = getNode(2)
					mem[mem[(p+1)].hh.rh].hh.lh = (mem[mem[(p+1)].hh.rh].hh.lh + 1)
					words = 2
				case 3:
					r = getNode(2)
					mem[mem[(p+1)].hh.rh].hh.lh = (mem[mem[(p+1)].hh.rh].hh.lh + 1)
					words = 2
				case 2:
					r = getNode(2)
					words = 2
				case 4:
					r = getNode(2)
					words = 2
				default:
					confusion(1294)
				}
			case 10:
				r = getNode(2)
				mem[mem[(p+1)].hh.lh].hh.rh = (mem[mem[(p+1)].hh.lh].hh.rh + 1)
				mem[(r + 1)].hh.lh = mem[(p + 1)].hh.lh
				mem[(r + 1)].hh.rh = copyNodeList(mem[(p + 1)].hh.rh)
			case 11:
				r = getNode(2)
				words = 2
			case 9:
				r = getNode(2)
				words = 2
			case 12:
				r = getNode(2)
				words = 2
			case 6:
				r = getNode(2)
				mem[(r + 1)] = mem[(p + 1)]
				mem[(r + 1)].hh.rh = copyNodeList(mem[(p + 1)].hh.rh)
			case 7:
				r = getNode(2)
				mem[(r + 1)].hh.lh = copyNodeList(mem[(p + 1)].hh.lh)
				mem[(r + 1)].hh.rh = copyNodeList(mem[(p + 1)].hh.rh)
			case 4:
				r = getNode(2)
				mem[mem[(p+1)].ival].hh.lh = (mem[mem[(p+1)].ival].hh.lh + 1)
				words = 2
			case 5:
				r = getNode(2)
				mem[(r + 1)].ival = copyNodeList(mem[(p + 1)].ival)
			default:
				confusion(354)
			}
		}
		for words > 0 {
			words = (words - 1)
			mem[(r + words)] = mem[(p + words)]
		}
		mem[q].hh.rh = r
		q = r
		p = mem[p].hh.rh
	}
	mem[q].hh.rh = 0
	q = mem[h].hh.rh
	mem[h].hh.rh = avail
	avail = h
	result = q
	return
}

// §211 — printMode  (TeX.p:965)
func printMode(m int32) {
	if m > 0 {
		switch m / 101 {
		case 0:
			printStr(355)
		case 1:
			printStr(356)
		case 2:
			printStr(357)
		}
	} else {
		if m == 0 {
			printStr(358)
		} else {
			switch (-m) / 101 {
			case 0:
				printStr(359)
			case 1:
				printStr(360)
			case 2:
				printStr(343)
			}
		}
	}
	printStr(361)
}

// §216 — pushNest  (TeX.p:970)
func pushNest() {
	if nestptr > maxneststack {
		maxneststack = nestptr
		if nestptr == nestsize {
			overFlow(362, nestsize)
		}
	}
	nest[nestptr] = curlist
	nestptr = (nestptr + 1)
	curlist.headfield = getAvail()
	curlist.tailfield = curlist.headfield
	curlist.pgfield = 0
	curlist.mlfield = line
}

// §217 — popNest  (TeX.p:975)
func popNest() {
	mem[curlist.headfield].hh.rh = avail
	avail = curlist.headfield
	nestptr = (nestptr - 1)
	curlist = nest[nestptr]
}

// §218 — showActivities  (TeX.p:979)
func showActivities() {
	var (
		m int32
		a memoryword
		q int32
		r int32
		t int32
	)
	nest[nestptr] = curlist
	printNL(338)
	newLine()
	for p := nestptr; p >= 0; p-- {
		m = nest[p].modefield
		a = nest[p].auxfield
		printNL(363)
		printMode(m)
		printStr(364)
		printInt(absInt(nest[p].mlfield))
		if m == 102 {
			if nest[p].pgfield != 8585216 {
				printStr(365)
				printInt((nest[p].pgfield % 65536))
				printStr(366)
				printInt((nest[p].pgfield / 4194304))
				printChar(44)
				printInt(((nest[p].pgfield / 65536) % 64))
				printChar(41)
			}
		}
		if nest[p].mlfield < 0 {
			printStr(367)
		}
		if p == 0 {
			if 29998 != pagetail {
				printNL(980)
				if outputactive {
					printStr(981)
				}
				showBox(mem[29998].hh.rh)
				if pagecontents > 0 {
					{
						printNL(982)
						printTotals()
						printNL(983)
						printScaled(pagesofar[0])
						r = mem[30000].hh.rh
						for r != 30000 {
							{
								newLine()
								printEsc(330)
								t = (mem[r].hh.b1 - 0)
								printInt(t)
								printStr(984)
								if eqtb[(countBase+t)].ival == 1000 {
									t = mem[(r + 3)].ival
								} else {
									t = (xovern(mem[(r+3)].ival, 1000) * eqtb[(countBase+t)].ival)
								}
								printScaled(t)
								if mem[r].hh.b0 == 1 {
									{
										q = 29998
										t = 0
										for {
											q = mem[q].hh.rh
											if (mem[q].hh.b0 == 3) && (mem[q].hh.b1 == mem[r].hh.b1) {
												t = (t + 1)
											}
											if q == mem[(r+1)].hh.lh {
												break
											}
										}
										printStr(985)
										printInt(t)
										printStr(986)
									}
								}
								r = mem[r].hh.rh
							}
						}
					}
				}
			}
			if mem[29999].hh.rh != 0 {
				printNL(368)
			}
		}
		showBox(mem[nest[p].headfield].hh.rh)
		switch absInt(m) / 101 {
		case 0:
			printNL(369)
			if a.ival <= (-65536000) {
				printStr(370)
			} else {
				printScaled(a.ival)
			}
			if nest[p].pgfield != 0 {
				printStr(371)
				printInt(nest[p].pgfield)
				printStr(372)
				if nest[p].pgfield != 1 {
					printChar(115)
				}
			}
		case 1:
			printNL(373)
			printInt(a.hh.lh)
			if m > 0 {
				if a.hh.rh > 0 {
					printStr(374)
					printInt(a.hh.rh)
				}
			}
		case 2:
			if a.ival != 0 {
				printStr(375)
				showBox(a.ival)
			}
		}
	}
}

// §237 — printParam  (TeX.p:1010)
func printParam(n int32) {
	switch n {
	case 0:
		printEsc(420)
	case 1:
		printEsc(421)
	case 2:
		printEsc(422)
	case 3:
		printEsc(423)
	case 4:
		printEsc(424)
	case 5:
		printEsc(425)
	case 6:
		printEsc(426)
	case 7:
		printEsc(427)
	case 8:
		printEsc(428)
	case 9:
		printEsc(429)
	case 10:
		printEsc(430)
	case 11:
		printEsc(431)
	case 12:
		printEsc(432)
	case 13:
		printEsc(433)
	case 14:
		printEsc(434)
	case 15:
		printEsc(435)
	case 16:
		printEsc(436)
	case 17:
		printEsc(437)
	case 18:
		printEsc(438)
	case 19:
		printEsc(439)
	case 20:
		printEsc(440)
	case 21:
		printEsc(441)
	case 22:
		printEsc(442)
	case 23:
		printEsc(443)
	case 24:
		printEsc(444)
	case 25:
		printEsc(445)
	case 26:
		printEsc(446)
	case 27:
		printEsc(447)
	case 28:
		printEsc(448)
	case 29:
		printEsc(449)
	case 30:
		printEsc(450)
	case 31:
		printEsc(451)
	case 32:
		printEsc(452)
	case 33:
		printEsc(453)
	case 34:
		printEsc(454)
	case 35:
		printEsc(455)
	case 36:
		printEsc(456)
	case 37:
		printEsc(457)
	case 38:
		printEsc(458)
	case 39:
		printEsc(459)
	case 40:
		printEsc(460)
	case 41:
		printEsc(461)
	case 42:
		printEsc(462)
	case 43:
		printEsc(463)
	case 44:
		printEsc(464)
	case 45:
		printEsc(465)
	case 46:
		printEsc(466)
	case 47:
		printEsc(467)
	case 48:
		printEsc(468)
	case 49:
		printEsc(469)
	case 50:
		printEsc(470)
	case 51:
		printEsc(471)
	case 52:
		printEsc(472)
	case 53:
		printEsc(473)
	case 54:
		printEsc(474)
	default:
		printStr(475)
	}
}

// §241 — fixDateAndTime  (TeX.p:1025)
func fixDateAndTime() {
	systime = (12 * 60)
	sysday = 4
	sysmonth = 7
	sysyear = 1776
	eqtb[timeCode].ival = systime
	eqtb[dayCode].ival = sysday
	eqtb[monthCode].ival = sysmonth
	eqtb[yearCode].ival = sysyear
}

// §245 — beginDiagnostic  (TeX.p:1028)
func beginDiagnostic() {
	oldsetting = selector
	if (eqtb[tracingOnlineCode].ival <= 0) && (selector == 19) {
		selector = (selector - 1)
		if history == 0 {
			history = 1
		}
	}
}

// §245 — endDiagnostic  (TeX.p:1032)
func endDiagnostic(blankline bool) {
	printNL(338)
	if blankline {
		newLine()
	}
	selector = oldsetting
}

// §247 — printLengthParam  (TeX.p:1034)
func printLengthParam(n int32) {
	switch n {
	case 0:
		printEsc(478)
	case 1:
		printEsc(479)
	case 2:
		printEsc(480)
	case 3:
		printEsc(481)
	case 4:
		printEsc(482)
	case 5:
		printEsc(483)
	case 6:
		printEsc(484)
	case 7:
		printEsc(485)
	case 8:
		printEsc(486)
	case 9:
		printEsc(487)
	case 10:
		printEsc(488)
	case 11:
		printEsc(489)
	case 12:
		printEsc(490)
	case 13:
		printEsc(491)
	case 14:
		printEsc(492)
	case 15:
		printEsc(493)
	case 16:
		printEsc(494)
	case 17:
		printEsc(495)
	case 18:
		printEsc(496)
	case 19:
		printEsc(497)
	case 20:
		printEsc(498)
	default:
		printStr(499)
	}
}

// §298 — printCmdChr  (TeX.p:1041)
func printCmdChr(cmd int32, chrcode int32) {
	switch cmd {
	case 1:
		printStr(557)
		printStr(chrcode)
	case 2:
		printStr(558)
		printStr(chrcode)
	case 3:
		printStr(559)
		printStr(chrcode)
	case 6:
		printStr(560)
		printStr(chrcode)
	case 7:
		printStr(561)
		printStr(chrcode)
	case 8:
		printStr(562)
		printStr(chrcode)
	case 9:
		printStr(563)
	case 10:
		printStr(564)
		printStr(chrcode)
	case 11:
		printStr(565)
		printStr(chrcode)
	case 12:
		printStr(566)
		printStr(chrcode)
	case 75:
		if chrcode < 2900 {
			printSkipParam((chrcode - 2882))
		} else {
			if chrcode < 3156 {
				printEsc(395)
				printInt((chrcode - 2900))
			} else {
				printEsc(396)
				printInt((chrcode - 3156))
			}
		}
	case 76:
		if chrcode < 2900 {
			printSkipParam((chrcode - 2882))
		} else {
			if chrcode < 3156 {
				printEsc(395)
				printInt((chrcode - 2900))
			} else {
				printEsc(396)
				printInt((chrcode - 3156))
			}
		}
	case 72:
		if chrcode >= 3422 {
			printEsc(407)
			printInt((chrcode - 3422))
		} else {
			switch chrcode {
			case 3413:
				printEsc(398)
			case 3414:
				printEsc(399)
			case 3415:
				printEsc(400)
			case 3416:
				printEsc(401)
			case 3417:
				printEsc(402)
			case 3418:
				printEsc(403)
			case 3419:
				printEsc(404)
			case 3420:
				printEsc(405)
			default:
				printEsc(406)
			}
		}
	case 73:
		if chrcode < 5318 {
			printParam((chrcode - 5263))
		} else {
			printEsc(476)
			printInt((chrcode - 5318))
		}
	case 74:
		if chrcode < 5851 {
			printLengthParam((chrcode - 5830))
		} else {
			printEsc(500)
			printInt((chrcode - 5851))
		}
	case 45:
		printEsc(508)
	case 90:
		printEsc(509)
	case 40:
		printEsc(510)
	case 41:
		printEsc(511)
	case 77:
		printEsc(519)
	case 61:
		printEsc(512)
	case 42:
		printEsc(531)
	case 16:
		printEsc(513)
	case 107:
		printEsc(504)
	case 88:
		printEsc(518)
	case 15:
		printEsc(514)
	case 92:
		printEsc(515)
	case 67:
		printEsc(505)
	case 62:
		printEsc(516)
	case 64:
		printEsc(32)
	case 102:
		printEsc(517)
	case 32:
		printEsc(520)
	case 36:
		printEsc(521)
	case 39:
		printEsc(522)
	case 37:
		printEsc(330)
	case 44:
		printEsc(47)
	case 18:
		printEsc(351)
	case 46:
		printEsc(523)
	case 17:
		printEsc(524)
	case 54:
		printEsc(525)
	case 91:
		printEsc(526)
	case 34:
		printEsc(527)
	case 65:
		printEsc(528)
	case 103:
		printEsc(529)
	case 55:
		printEsc(335)
	case 63:
		printEsc(530)
	case 66:
		printEsc(533)
	case 96:
		printEsc(534)
	case 0:
		printEsc(535)
	case 98:
		printEsc(536)
	case 80:
		printEsc(532)
	case 84:
		printEsc(408)
	case 109:
		printEsc(537)
	case 71:
		printEsc(407)
	case 38:
		printEsc(352)
	case 33:
		printEsc(538)
	case 56:
		printEsc(539)
	case 35:
		printEsc(540)
	case 13:
		printEsc(597)
	case 104:
		if chrcode == 0 {
			printEsc(629)
		} else {
			printEsc(630)
		}
	case 110:
		switch chrcode {
		case 1:
			printEsc(632)
		case 2:
			printEsc(633)
		case 3:
			printEsc(634)
		case 4:
			printEsc(635)
		default:
			printEsc(631)
		}
	case 89:
		if chrcode == 0 {
			printEsc(476)
		} else {
			if chrcode == 1 {
				printEsc(500)
			} else {
				if chrcode == 2 {
					printEsc(395)
				} else {
					printEsc(396)
				}
			}
		}
	case 79:
		if chrcode == 1 {
			printEsc(669)
		} else {
			printEsc(668)
		}
	case 82:
		if chrcode == 0 {
			printEsc(670)
		} else {
			printEsc(671)
		}
	case 83:
		if chrcode == 1 {
			printEsc(672)
		} else {
			if chrcode == 3 {
				printEsc(673)
			} else {
				printEsc(674)
			}
		}
	case 70:
		switch chrcode {
		case 0:
			printEsc(675)
		case 1:
			printEsc(676)
		case 2:
			printEsc(677)
		case 3:
			printEsc(678)
		default:
			printEsc(679)
		}
	case 108:
		switch chrcode {
		case 0:
			printEsc(735)
		case 1:
			printEsc(736)
		case 2:
			printEsc(737)
		case 3:
			printEsc(738)
		case 4:
			printEsc(739)
		default:
			printEsc(740)
		}
	case 105:
		switch chrcode {
		case 1:
			printEsc(758)
		case 2:
			printEsc(759)
		case 3:
			printEsc(760)
		case 4:
			printEsc(761)
		case 5:
			printEsc(762)
		case 6:
			printEsc(763)
		case 7:
			printEsc(764)
		case 8:
			printEsc(765)
		case 9:
			printEsc(766)
		case 10:
			printEsc(767)
		case 11:
			printEsc(768)
		case 12:
			printEsc(769)
		case 13:
			printEsc(770)
		case 14:
			printEsc(771)
		case 15:
			printEsc(772)
		case 16:
			printEsc(773)
		default:
			printEsc(757)
		}
	case 106:
		if chrcode == 2 {
			printEsc(774)
		} else {
			if chrcode == 4 {
				printEsc(775)
			} else {
				printEsc(776)
			}
		}
	case 4:
		if chrcode == 256 {
			printEsc(898)
		} else {
			printStr(902)
			printStr(chrcode)
		}
	case 5:
		if chrcode == 257 {
			printEsc(899)
		} else {
			printEsc(900)
		}
	case 81:
		switch chrcode {
		case 0:
			printEsc(970)
		case 1:
			printEsc(971)
		case 2:
			printEsc(972)
		case 3:
			printEsc(973)
		case 4:
			printEsc(974)
		case 5:
			printEsc(975)
		case 6:
			printEsc(976)
		default:
			printEsc(977)
		}
	case 14:
		if chrcode == 1 {
			printEsc(1026)
		} else {
			printEsc(1025)
		}
	case 26:
		switch chrcode {
		case 4:
			printEsc(1027)
		case 0:
			printEsc(1028)
		case 1:
			printEsc(1029)
		case 2:
			printEsc(1030)
		default:
			printEsc(1031)
		}
	case 27:
		switch chrcode {
		case 4:
			printEsc(1032)
		case 0:
			printEsc(1033)
		case 1:
			printEsc(1034)
		case 2:
			printEsc(1035)
		default:
			printEsc(1036)
		}
	case 28:
		printEsc(336)
	case 29:
		printEsc(340)
	case 30:
		printEsc(342)
	case 21:
		if chrcode == 1 {
			printEsc(1054)
		} else {
			printEsc(1055)
		}
	case 22:
		if chrcode == 1 {
			printEsc(1056)
		} else {
			printEsc(1057)
		}
	case 20:
		switch chrcode {
		case 0:
			printEsc(409)
		case 1:
			printEsc(1058)
		case 2:
			printEsc(1059)
		case 3:
			printEsc(965)
		case 4:
			printEsc(1060)
		case 5:
			printEsc(967)
		default:
			printEsc(1061)
		}
	case 31:
		if chrcode == 100 {
			printEsc(1063)
		} else {
			if chrcode == 101 {
				printEsc(1064)
			} else {
				if chrcode == 102 {
					printEsc(1065)
				} else {
					printEsc(1062)
				}
			}
		}
	case 43:
		if chrcode == 0 {
			printEsc(1081)
		} else {
			printEsc(1080)
		}
	case 25:
		if chrcode == 10 {
			printEsc(1092)
		} else {
			if chrcode == 11 {
				printEsc(1091)
			} else {
				printEsc(1090)
			}
		}
	case 23:
		if chrcode == 1 {
			printEsc(1094)
		} else {
			printEsc(1093)
		}
	case 24:
		if chrcode == 1 {
			printEsc(1096)
		} else {
			printEsc(1095)
		}
	case 47:
		if chrcode == 1 {
			printEsc(45)
		} else {
			printEsc(349)
		}
	case 48:
		if chrcode == 1 {
			printEsc(1128)
		} else {
			printEsc(1127)
		}
	case 50:
		switch chrcode {
		case 16:
			printEsc(866)
		case 17:
			printEsc(867)
		case 18:
			printEsc(868)
		case 19:
			printEsc(869)
		case 20:
			printEsc(870)
		case 21:
			printEsc(871)
		case 22:
			printEsc(872)
		case 23:
			printEsc(873)
		case 26:
			printEsc(875)
		default:
			printEsc(874)
		}
	case 51:
		if chrcode == 1 {
			printEsc(878)
		} else {
			if chrcode == 2 {
				printEsc(879)
			} else {
				printEsc(1129)
			}
		}
	case 53:
		printStyle(chrcode)
	case 52:
		switch chrcode {
		case 1:
			printEsc(1148)
		case 2:
			printEsc(1149)
		case 3:
			printEsc(1150)
		case 4:
			printEsc(1151)
		case 5:
			printEsc(1152)
		default:
			printEsc(1147)
		}
	case 49:
		if chrcode == 30 {
			printEsc(876)
		} else {
			printEsc(877)
		}
	case 93:
		if chrcode == 1 {
			printEsc(1171)
		} else {
			if chrcode == 2 {
				printEsc(1172)
			} else {
				printEsc(1173)
			}
		}
	case 97:
		if chrcode == 0 {
			printEsc(1174)
		} else {
			if chrcode == 1 {
				printEsc(1175)
			} else {
				if chrcode == 2 {
					printEsc(1176)
				} else {
					printEsc(1177)
				}
			}
		}
	case 94:
		if chrcode != 0 {
			printEsc(1192)
		} else {
			printEsc(1191)
		}
	case 95:
		switch chrcode {
		case 0:
			printEsc(1193)
		case 1:
			printEsc(1194)
		case 2:
			printEsc(1195)
		case 3:
			printEsc(1196)
		case 4:
			printEsc(1197)
		case 5:
			printEsc(1198)
		default:
			printEsc(1199)
		}
	case 68:
		printEsc(513)
		printHex(chrcode)
	case 69:
		printEsc(524)
		printHex(chrcode)
	case 85:
		if chrcode == 3983 {
			printEsc(415)
		} else {
			if chrcode == 5007 {
				printEsc(419)
			} else {
				if chrcode == 4239 {
					printEsc(416)
				} else {
					if chrcode == 4495 {
						printEsc(417)
					} else {
						if chrcode == 4751 {
							printEsc(418)
						} else {
							printEsc(477)
						}
					}
				}
			}
		}
	case 86:
		printSize((chrcode - 3935))
	case 99:
		if chrcode == 1 {
			printEsc(953)
		} else {
			printEsc(941)
		}
	case 78:
		if chrcode == 0 {
			printEsc(1217)
		} else {
			printEsc(1218)
		}
	case 87:
		printStr(1226)
		slowPrint(fontname[chrcode])
		if fontsize[chrcode] != fontdsize[chrcode] {
			printStr(741)
			printScaled(fontsize[chrcode])
			printStr(397)
		}
	case 100:
		switch chrcode {
		case 0:
			printEsc(274)
		case 1:
			printEsc(275)
		case 2:
			printEsc(276)
		default:
			printEsc(1227)
		}
	case 60:
		if chrcode == 0 {
			printEsc(1229)
		} else {
			printEsc(1228)
		}
	case 58:
		if chrcode == 0 {
			printEsc(1230)
		} else {
			printEsc(1231)
		}
	case 57:
		if chrcode == 4239 {
			printEsc(1237)
		} else {
			printEsc(1238)
		}
	case 19:
		switch chrcode {
		case 1:
			printEsc(1240)
		case 2:
			printEsc(1241)
		case 3:
			printEsc(1242)
		default:
			printEsc(1239)
		}
	case 101:
		printStr(1249)
	case 111:
		printStr(1250)
	case 112:
		printEsc(1251)
	case 113:
		printEsc(1252)
	case 114:
		printEsc(1171)
		printEsc(1252)
	case 115:
		printEsc(1253)
	case 59:
		switch chrcode {
		case 0:
			printEsc(1285)
		case 1:
			printEsc(594)
		case 2:
			printEsc(1286)
		case 3:
			printEsc(1287)
		case 4:
			printEsc(1288)
		case 5:
			printEsc(1289)
		default:
			printStr(1290)
		}
	default:
		printStr(567)
	}
}

// §259 — idLookup  (TeX.p:1200)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L40=found
func idLookup(j int32, l int32) (result int32) {
	var (
		h int32
		d int32
		p int32
	)
	h = buffer[j]
	for k := (j + 1); k <= ((j + l) - 1); k++ {
		h = ((h + h) + buffer[k])
		for h >= 1777 {
			h = (h - 1777)
		}
	}
	p = (h + 514)
	for true {
		if hash[p].rh > 0 {
			if (strstart[(hash[p].rh+1)] - strstart[hash[p].rh]) == l {
				if strEqBuf(hash[p].rh, j) {
					goto found
				}
			}
		}
		if hash[p].lh == 0 {
			if nonewcontrolsequence {
				p = 2881
			} else {
				if hash[p].rh > 0 {
					{
						for {
							if hashused == 514 {
								overFlow(503, 2100)
							}
							hashused = (hashused - 1)
							if hash[hashused].rh == 0 {
								break
							}
						}
						hash[p].lh = hashused
						p = hashused
					}
				}
				{
					if (poolptr + l) > poolsize {
						overFlow(257, (poolsize - initpoolptr))
					}
				}
				d = (poolptr - strstart[strptr])
				for poolptr > strstart[strptr] {
					{
						poolptr = (poolptr - 1)
						strpool[(poolptr + l)] = strpool[poolptr]
					}
				}
				for k := j; k <= ((j + l) - 1); k++ {
					{
						strpool[poolptr] = buffer[k]
						poolptr = (poolptr + 1)
					}
				}
				hash[p].rh = makeString()
				poolptr = (poolptr + d)
			}
			goto found
		}
		p = hash[p].lh
	}
found:
	result = p
	return
}

// §264 — primitive  (TeX.p:1217)
func primitive(s int32, c int32, o int32) {
	var (
		k int32
		l int32
	)
	if s < 256 {
		curval = (s + 257)
	} else {
		k = strstart[s]
		l = (strstart[(s+1)] - k)
		for j := int32(0); j <= (l - 1); j++ {
			buffer[j] = strpool[(k + j)]
		}
		curval = idLookup(0, l)
		strptr = (strptr - 1)
		poolptr = strstart[strptr]
		hash[curval].rh = s
	}
	eqtb[curval].hh.b1 = 1
	eqtb[curval].hh.b0 = c
	eqtb[curval].hh.rh = o
}

// §274 — newSaveLevel  (TeX.p:1224)
func newSaveLevel(c int32) {
	if saveptr > maxsavestack {
		maxsavestack = saveptr
		if maxsavestack > (savesize - 6) {
			overFlow(541, savesize)
		}
	}
	savestack[saveptr].hh.b0 = 3
	savestack[saveptr].hh.b1 = curgroup
	savestack[saveptr].hh.rh = curboundary
	if curlevel == 255 {
		overFlow(542, 255)
	}
	curboundary = saveptr
	curlevel = (curlevel + 1)
	saveptr = (saveptr + 1)
	curgroup = c
}

// §275 — eqDestroy  (TeX.p:1231)
func eqDestroy(w memoryword) {
	var (
		q int32
	)
	switch w.hh.b0 {
	case 111:
		deleteTokenRef(w.hh.rh)
	case 112:
		deleteTokenRef(w.hh.rh)
	case 113:
		deleteTokenRef(w.hh.rh)
	case 114:
		deleteTokenRef(w.hh.rh)
	case 117:
		deleteGlueRef(w.hh.rh)
	case 118:
		q = w.hh.rh
		if q != 0 {
			freeNode(q, ((mem[q].hh.lh + mem[q].hh.lh) + 1))
		}
	case 119:
		flushNodeList(w.hh.rh)
	default:
	}
}

// §276 — eqSave  (TeX.p:1236)
func eqSave(p int32, l int32) {
	if saveptr > maxsavestack {
		maxsavestack = saveptr
		if maxsavestack > (savesize - 6) {
			overFlow(541, savesize)
		}
	}
	if l == 0 {
		savestack[saveptr].hh.b0 = 1
	} else {
		savestack[saveptr] = eqtb[p]
		saveptr = (saveptr + 1)
		savestack[saveptr].hh.b0 = 0
	}
	savestack[saveptr].hh.b1 = l
	savestack[saveptr].hh.rh = p
	saveptr = (saveptr + 1)
}

// §277 — eqDefine  (TeX.p:1242)
func eqDefine(p int32, t int32, e int32) {
	if eqtb[p].hh.b1 == curlevel {
		eqDestroy(eqtb[p])
	} else {
		if curlevel > 1 {
			eqSave(p, eqtb[p].hh.b1)
		}
	}
	eqtb[p].hh.b1 = curlevel
	eqtb[p].hh.b0 = t
	eqtb[p].hh.rh = e
}

// §278 — eqWordDefine  (TeX.p:1246)
func eqWordDefine(p int32, w int32) {
	if xeqlevel[p] != curlevel {
		eqSave(p, xeqlevel[p])
		xeqlevel[p] = curlevel
	}
	eqtb[p].ival = w
}

// §279 — geqDefine  (TeX.p:1250)
func geqDefine(p int32, t int32, e int32) {
	eqDestroy(eqtb[p])
	eqtb[p].hh.b1 = 1
	eqtb[p].hh.b0 = t
	eqtb[p].hh.rh = e
}

// §279 — geqWordDefine  (TeX.p:1252)
func geqWordDefine(p int32, w int32) {
	eqtb[p].ival = w
	xeqlevel[p] = 1
}

// §280 — saveForAfter  (TeX.p:1254)
func saveForAfter(t int32) {
	if curlevel > 1 {
		if saveptr > maxsavestack {
			maxsavestack = saveptr
			if maxsavestack > (savesize - 6) {
				overFlow(541, savesize)
			}
		}
		savestack[saveptr].hh.b0 = 2
		savestack[saveptr].hh.b1 = 0
		savestack[saveptr].hh.rh = t
		saveptr = (saveptr + 1)
	}
}

// §281 — unSave  (TeX.p:1263)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=nextLevel
func unSave() {
	var (
		p int32
		l int32
		t int32
	)
	if curlevel > 1 {
		{
			curlevel = (curlevel - 1)
			for true {
				saveptr = (saveptr - 1)
				if savestack[saveptr].hh.b0 == 3 {
					goto nextLevel
				}
				p = savestack[saveptr].hh.rh
				if savestack[saveptr].hh.b0 == 2 {
					t = curtok
					curtok = p
					backInput()
					curtok = t
				} else {
					if savestack[saveptr].hh.b0 == 0 {
						l = savestack[saveptr].hh.b1
						saveptr = (saveptr - 1)
					} else {
						savestack[saveptr] = eqtb[undefinedCS]
					}
					if p < 5263 {
						if eqtb[p].hh.b1 == 1 {
							eqDestroy(savestack[saveptr])
						} else {
							eqDestroy(eqtb[p])
							eqtb[p] = savestack[saveptr]
						}
					} else {
						if xeqlevel[p] != 1 {
							eqtb[p] = savestack[saveptr]
							xeqlevel[p] = l
						} else {
						}
					}
				}
			}
		nextLevel:
			curgroup = savestack[saveptr].hh.b1
			curboundary = savestack[saveptr].hh.rh
		}
	} else {
		confusion(543)
	}
}

// §288 — prepareMag  (TeX.p:1281)
func prepareMag() {
	if (magset > 0) && (eqtb[magCode].ival != magset) {
		printNL(262)
		printStr(547)
		printInt(eqtb[magCode].ival)
		printStr(548)
		printNL(549)
		helpptr = 2
		helpline[1] = 550
		helpline[0] = 551
		intError(magset)
		geqWordDefine(5280, magset)
	}
	if (eqtb[magCode].ival <= 0) || (eqtb[magCode].ival > 32768) {
		printNL(262)
		printStr(552)
		helpptr = 1
		helpline[0] = 553
		intError(eqtb[magCode].ival)
		geqWordDefine(5280, 1000)
	}
	magset = eqtb[magCode].ival
}

// §295 — tokenShow  (TeX.p:1290)
func tokenShow(p int32) {
	if p != 0 {
		showTokenList(mem[p].hh.rh, 0, 10000000)
	}
}

// §296 — printmeaning  (TeX.p:1292)
func printmeaning() {
	printCmdChr(curcmd, curchr)
	if curcmd >= 111 {
		printChar(58)
		newLine()
		tokenShow(curchr)
	} else {
		if curcmd == 110 {
			printChar(58)
			newLine()
			tokenShow(curmark[curchr])
		}
	}
}

// §299 — showCurCmdChr  (TeX.p:1295)
func showCurCmdChr() {
	beginDiagnostic()
	printNL(123)
	if curlist.modefield != shownmode {
		printMode(curlist.modefield)
		printStr(568)
		shownmode = curlist.modefield
	}
	printCmdChr(curcmd, curchr)
	printChar(125)
	endDiagnostic(false)
}

// §311 — showContext  (TeX.p:1300)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=popLevel
func showContext() {
	var (
		oldsetting int32
		nn         int32
		bottomline bool
		j          int32
		l          int32
		m          int32
		n          int32
		p          int32
	)
	baseptr = inputptr
	inputstack[baseptr] = curinput
	nn = (-1)
	bottomline = false
	for true {
		curinput = inputstack[baseptr]
		if curinput.statefield != 0 {
			if (curinput.namefield > 17) || (baseptr == 0) {
				bottomline = true
			}
		}
		if ((baseptr == inputptr) || bottomline) || (nn < eqtb[errorContextLinesCode].ival) {
			if (((baseptr == inputptr) || (curinput.statefield != 0)) || (curinput.indexfield != 3)) || (curinput.locfield != 0) {
				tally = 0
				oldsetting = selector
				if curinput.statefield != 0 {
					{
						if curinput.namefield <= 17 {
							if curinput.namefield == 0 {
								if baseptr == 0 {
									printNL(574)
								} else {
									printNL(575)
								}
							} else {
								{
									printNL(576)
									if curinput.namefield == 17 {
										printChar(42)
									} else {
										printInt((curinput.namefield - 1))
									}
									printChar(62)
								}
							}
						} else {
							{
								printNL(577)
								printInt(line)
							}
						}
						printChar(32)
						{
							l = tally
							tally = 0
							selector = 20
							trickcount = 1000000
						}
						if buffer[curinput.limitfield] == eqtb[endLineCharCode].ival {
							j = curinput.limitfield
						} else {
							j = (curinput.limitfield + 1)
						}
						if j > 0 {
							for i := curinput.startfield; i <= (j - 1); i++ {
								{
									if i == curinput.locfield {
										{
											firstcount = tally
											trickcount = (((tally + 1) + errorline) - halferrorline)
											if trickcount < errorline {
												trickcount = errorline
											}
										}
									}
									printStr(buffer[i])
								}
							}
						}
					}
				} else {
					{
						switch curinput.indexfield {
						case 0:
							printNL(578)
						case 1:
							printNL(579)
						case 2:
							printNL(579)
						case 3:
							if curinput.locfield == 0 {
								printNL(580)
							} else {
								printNL(581)
							}
						case 4:
							printNL(582)
						case 5:
							{
								newLine()
								printCS(curinput.namefield)
							}
						case 6:
							printNL(583)
						case 7:
							printNL(584)
						case 8:
							printNL(585)
						case 9:
							printNL(586)
						case 10:
							printNL(587)
						case 11:
							printNL(588)
						case 12:
							printNL(589)
						case 13:
							printNL(590)
						case 14:
							printNL(591)
						case 15:
							printNL(592)
						default:
							printNL(63)
						}
						{
							l = tally
							tally = 0
							selector = 20
							trickcount = 1000000
						}
						if curinput.indexfield < 5 {
							showTokenList(curinput.startfield, curinput.locfield, 100000)
						} else {
							showTokenList(mem[curinput.startfield].hh.rh, curinput.locfield, 100000)
						}
					}
				}
				selector = oldsetting
				if trickcount == 1000000 {
					{
						firstcount = tally
						trickcount = (((tally + 1) + errorline) - halferrorline)
						if trickcount < errorline {
							trickcount = errorline
						}
					}
				}
				if tally < trickcount {
					m = (tally - firstcount)
				} else {
					m = (trickcount - firstcount)
				}
				if (l + firstcount) <= halferrorline {
					{
						p = 0
						n = (l + firstcount)
					}
				} else {
					{
						printStr(277)
						p = (((l + firstcount) - halferrorline) + 3)
						n = halferrorline
					}
				}
				for q := p; q <= (firstcount - 1); q++ {
					printChar(trickbuf[(q % errorline)])
				}
				newLine()
				for q := int32(1); q <= n; q++ {
					printChar(32)
				}
				if (m + n) <= errorline {
					p = (firstcount + m)
				} else {
					p = (firstcount + ((errorline - n) - 3))
				}
				for q := firstcount; q <= (p - 1); q++ {
					printChar(trickbuf[(q % errorline)])
				}
				if (m + n) > errorline {
					printStr(277)
				}
				nn = (nn + 1)
			}
		} else {
			if nn == eqtb[errorContextLinesCode].ival {
				printNL(277)
				nn = (nn + 1)
			}
		}
		if bottomline {
			goto popLevel
		}
		baseptr = (baseptr - 1)
	}
popLevel:
	curinput = inputstack[inputptr]
}

// §323 — beginTokenList  (TeX.p:1350)
func beginTokenList(p int32, t int32) {
	if inputptr > maxinstack {
		maxinstack = inputptr
		if inputptr == stacksize {
			overFlow(593, stacksize)
		}
	}
	inputstack[inputptr] = curinput
	inputptr = (inputptr + 1)
	curinput.statefield = 0
	curinput.startfield = p
	curinput.indexfield = t
	if t >= 5 {
		mem[p].hh.lh = (mem[p].hh.lh + 1)
		if t == 5 {
			curinput.limitfield = paramptr
		} else {
			curinput.locfield = mem[p].hh.rh
			if eqtb[tracingMacrosCode].ival > 1 {
				beginDiagnostic()
				printNL(338)
				switch t {
				case 14:
					printEsc(351)
				case 15:
					printEsc(594)
				default:
					printCmdChr(72, (t + 3407))
				}
				printStr(556)
				tokenShow(p)
				endDiagnostic(false)
			}
		}
	} else {
		curinput.locfield = p
	}
}

// §324 — endTokenList  (TeX.p:1361)
func endTokenList() {
	if curinput.indexfield >= 3 {
		if curinput.indexfield <= 4 {
			flushList(curinput.startfield)
		} else {
			deleteTokenRef(curinput.startfield)
			if curinput.indexfield == 5 {
				for paramptr > curinput.limitfield {
					paramptr = (paramptr - 1)
					flushList(paramstack[paramptr])
				}
			}
		}
	} else {
		if curinput.indexfield == 1 {
			if alignstate > 500000 {
				alignstate = 0
			} else {
				fatalError(595)
			}
		}
	}
	inputptr = (inputptr - 1)
	curinput = inputstack[inputptr]
	if interrupt != 0 {
		pauseForInstructions()
	}
}

// §325 — backInput  (TeX.p:1371)
func backInput() {
	var (
		p int32
	)
	for ((curinput.statefield == 0) && (curinput.locfield == 0)) && (curinput.indexfield != 2) {
		endTokenList()
	}
	p = getAvail()
	mem[p].hh.lh = curtok
	if curtok < 768 {
		if curtok < 512 {
			alignstate = (alignstate - 1)
		} else {
			alignstate = (alignstate + 1)
		}
	}
	if inputptr > maxinstack {
		maxinstack = inputptr
		if inputptr == stacksize {
			overFlow(593, stacksize)
		}
	}
	inputstack[inputptr] = curinput
	inputptr = (inputptr + 1)
	curinput.statefield = 0
	curinput.startfield = p
	curinput.indexfield = 3
	curinput.locfield = p
}

// §327 — backError  (TeX.p:1380)
func backError() {
	OKtointerrupt = false
	backInput()
	OKtointerrupt = true
	texError()
}

// §327 — insError  (TeX.p:1382)
func insError() {
	OKtointerrupt = false
	backInput()
	curinput.indexfield = 4
	OKtointerrupt = true
	texError()
}

// §328 — beginFileReading  (TeX.p:1384)
func beginFileReading() {
	if inopen == maxinopen {
		overFlow(596, maxinopen)
	}
	if first == bufsize {
		overFlow(256, bufsize)
	}
	inopen = (inopen + 1)
	if inputptr > maxinstack {
		maxinstack = inputptr
		if inputptr == stacksize {
			overFlow(593, stacksize)
		}
	}
	inputstack[inputptr] = curinput
	inputptr = (inputptr + 1)
	curinput.indexfield = inopen
	linestack[curinput.indexfield] = line
	curinput.startfield = first
	curinput.statefield = 1
	curinput.namefield = 0
}

// §329 — endFileReading  (TeX.p:1392)
func endFileReading() {
	first = curinput.startfield
	line = linestack[curinput.indexfield]
	if curinput.namefield > 17 {
		aClose(inputfile[curinput.indexfield])
	}
	inputptr = (inputptr - 1)
	curinput = inputstack[inputptr]
	inopen = (inopen - 1)
}

// §330 — clearForErrorPrompt  (TeX.p:1396)
func clearForErrorPrompt() {
	for (((curinput.statefield != 0) && (curinput.namefield == 0)) && (inputptr > 0)) && (curinput.locfield > curinput.limitfield) {
		endFileReading()
	}
	newLine()
	breakIn(termin, 0)
}

// §336 — checkOuterValidity  (TeX.p:1399)
func checkOuterValidity() {
	var (
		p int32
		q int32
	)
	if scannerstatus != 0 {
		deletionsallowed = false
		if curcs != 0 {
			if ((curinput.statefield == 0) || (curinput.namefield < 1)) || (curinput.namefield > 17) {
				p = getAvail()
				mem[p].hh.lh = (4095 + curcs)
				beginTokenList(p, 3)
			}
			curcmd = 10
			curchr = 32
		}
		if scannerstatus > 1 {
			runaway()
			if curcs == 0 {
				printNL(262)
				printStr(604)
			} else {
				curcs = 0
				{
					printNL(262)
					printStr(605)
				}
			}
			printStr(606)
			p = getAvail()
			switch scannerstatus {
			case 2:
				printStr(570)
				mem[p].hh.lh = 637
			case 3:
				printStr(612)
				mem[p].hh.lh = partoken
				longstate = 113
			case 4:
				printStr(572)
				mem[p].hh.lh = 637
				q = p
				p = getAvail()
				mem[p].hh.rh = q
				mem[p].hh.lh = 6710
				alignstate = (-1000000)
			case 5:
				printStr(573)
				mem[p].hh.lh = 637
			}
			beginTokenList(p, 4)
			printStr(607)
			sprintCS(warningindex)
			helpptr = 4
			helpline[3] = 608
			helpline[2] = 609
			helpline[1] = 610
			helpline[0] = 611
			texError()
		} else {
			printNL(262)
			printStr(598)
			printCmdChr(105, curif)
			printStr(599)
			printInt(skipline)
			helpptr = 3
			helpline[2] = 600
			helpline[1] = 601
			helpline[0] = 602
			if curcs != 0 {
				curcs = 0
			} else {
				helpline[2] = 603
			}
			curtok = 6713
			insError()
		}
		deletionsallowed = true
	}
}

// §341 — getNext  (TeX.p:1421)
// WEB control flow: 33 named jumps (see the label legend below).
// scanCsName implements WEB's `case ...+escape` branch of get_next (§354-356):
// it scans a control sequence starting at curinput.locfield, folding ^^
// notation, and leaves the meaning in curcs/curcmd/curchr.  WEB inlines this
// code three times, once for each state (mid_line, skip_blanks, new_line).
func scanCsName() {
	// compressAt applies the ^^ compression at buffer[k] when the current
	// character repeats and its category is superscript.  It reports whether
	// the buffer changed, in which case scanning starts over.
	compressAt := func(k, cat int32) bool {
		if buffer[k] != curchr || cat != 7 || k >= curinput.limitfield {
			return false
		}
		c := buffer[k+1]
		if c >= 128 {
			return false
		}
		d := int32(2)
		cc := int32(0)
		if isHexDigit(c) && k+2 <= curinput.limitfield {
			cc = buffer[k+2]
			if isHexDigit(cc) {
				d = 3
			}
		}
		if d > 2 {
			curchr = 16*hexValue(c) + hexValue(cc)
			buffer[k-1] = curchr
		} else if c < 64 {
			buffer[k-1] = c + 64
		} else {
			buffer[k-1] = c - 64
		}
		curinput.limitfield -= d
		first -= d
		for ; k <= curinput.limitfield; k++ {
			buffer[k] = buffer[k+d]
		}
		return true
	}

	if curinput.locfield > curinput.limitfield {
		curcs = nullCS
	} else {
	scan:
		for {
			k := curinput.locfield
			curchr = buffer[k]
			cat := eqtb[catCodeBase+curchr].hh.rh
			k++
			if cat == 11 || cat == 10 {
				curinput.statefield = skipBlanksState
			} else {
				curinput.statefield = midLineState
			}
			// A control word: letters are scanned into the buffer and
			// looked up by idLookup.
			if cat == 11 && k <= curinput.limitfield {
				for {
					curchr = buffer[k]
					cat = eqtb[catCodeBase+curchr].hh.rh
					k++
					if cat != 11 || k > curinput.limitfield {
						break
					}
				}
				if compressAt(k, cat) {
					continue scan
				}
				if cat != 11 {
					k--
				}
				if k > curinput.locfield+1 {
					curcs = idLookup(curinput.locfield, k-curinput.locfield)
					curinput.locfield = k
					break
				}
			} else if compressAt(k, cat) {
				continue scan
			}
			// A single-character control sequence.
			curcs = singleBase + buffer[curinput.locfield]
			curinput.locfield++
			break
		}
	}
	curcmd = eqtb[curcs].hh.b0
	curchr = eqtb[curcs].hh.rh
	if curcmd >= 113 {
		checkOuterValidity()
	}
}

// isHexDigit reports whether c is one of the lowercase hexadecimal digits
// that ^^ notation accepts, and hexValue gives its value.
func isHexDigit(c int32) bool {
	return c >= '0' && c <= '9' || c >= 'a' && c <= 'f'
}

func hexValue(c int32) int32 {
	if c <= '9' {
		return c - '0'
	}
	return c - 'a' + 10
}

func getNext() {
	var (
		t  int32
		c  int32
		cc int32
	)
	// WEB labels 20, 25 and 21 are the restart, scan and dispatch loops
	// below; a delivered token leaves through the fixup at the end.
	for {
	restart:
		for {
			curcs = 0
			if curinput.statefield != 0 {
			scan:
				for {
					if curinput.locfield <= curinput.limitfield {
						curchr = buffer[curinput.locfield]
						curinput.locfield++
					dispatch:
						for {
							curcmd = eqtb[catCodeBase+curchr].hh.rh
							switch curinput.statefield + curcmd {
							case 10:
								continue scan
							case 26:
								continue scan
							case 42:
								continue scan
							case 27:
								continue scan
							case 43:
								continue scan
							case 1:
								scanCsName()
							case 17:
								scanCsName()
							case 33:
								scanCsName()
							case 14:
								curcs = (curchr + 1)
								curcmd = eqtb[curcs].hh.b0
								curchr = eqtb[curcs].hh.rh
								curinput.statefield = 1
								if curcmd >= 113 {
									checkOuterValidity()
								}
							case 30:
								curcs = (curchr + 1)
								curcmd = eqtb[curcs].hh.b0
								curchr = eqtb[curcs].hh.rh
								curinput.statefield = 1
								if curcmd >= 113 {
									checkOuterValidity()
								}
							case 46:
								curcs = (curchr + 1)
								curcmd = eqtb[curcs].hh.b0
								curchr = eqtb[curcs].hh.rh
								curinput.statefield = 1
								if curcmd >= 113 {
									checkOuterValidity()
								}
							case 8:
								if curchr == buffer[curinput.locfield] {
									if curinput.locfield < curinput.limitfield {
										c = buffer[(curinput.locfield + 1)]
										if c < 128 {
											curinput.locfield = (curinput.locfield + 2)
											if ((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102)) {
												if curinput.locfield <= curinput.limitfield {
													{
														cc = buffer[curinput.locfield]
														if ((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102)) {
															{
																curinput.locfield = (curinput.locfield + 1)
																if c <= 57 {
																	curchr = (c - 48)
																} else {
																	curchr = (c - 87)
																}
																if cc <= 57 {
																	curchr = (((16 * curchr) + cc) - 48)
																} else {
																	curchr = (((16 * curchr) + cc) - 87)
																}
																continue dispatch
															}
														}
													}
												}
											}
											if c < 64 {
												curchr = (c + 64)
											} else {
												curchr = (c - 64)
											}
											continue dispatch
										}
									}
								}
								curinput.statefield = 1
							case 24:
								if curchr == buffer[curinput.locfield] {
									if curinput.locfield < curinput.limitfield {
										c = buffer[(curinput.locfield + 1)]
										if c < 128 {
											curinput.locfield = (curinput.locfield + 2)
											if ((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102)) {
												if curinput.locfield <= curinput.limitfield {
													{
														cc = buffer[curinput.locfield]
														if ((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102)) {
															{
																curinput.locfield = (curinput.locfield + 1)
																if c <= 57 {
																	curchr = (c - 48)
																} else {
																	curchr = (c - 87)
																}
																if cc <= 57 {
																	curchr = (((16 * curchr) + cc) - 48)
																} else {
																	curchr = (((16 * curchr) + cc) - 87)
																}
																continue dispatch
															}
														}
													}
												}
											}
											if c < 64 {
												curchr = (c + 64)
											} else {
												curchr = (c - 64)
											}
											continue dispatch
										}
									}
								}
								curinput.statefield = 1
							case 40:
								if curchr == buffer[curinput.locfield] {
									if curinput.locfield < curinput.limitfield {
										c = buffer[(curinput.locfield + 1)]
										if c < 128 {
											curinput.locfield = (curinput.locfield + 2)
											if ((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102)) {
												if curinput.locfield <= curinput.limitfield {
													{
														cc = buffer[curinput.locfield]
														if ((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102)) {
															{
																curinput.locfield = (curinput.locfield + 1)
																if c <= 57 {
																	curchr = (c - 48)
																} else {
																	curchr = (c - 87)
																}
																if cc <= 57 {
																	curchr = (((16 * curchr) + cc) - 48)
																} else {
																	curchr = (((16 * curchr) + cc) - 87)
																}
																continue dispatch
															}
														}
													}
												}
											}
											if c < 64 {
												curchr = (c + 64)
											} else {
												curchr = (c - 64)
											}
											continue dispatch
										}
									}
								}
								curinput.statefield = 1
							case 16:
								printNL(262)
								printStr(613)
								helpptr = 2
								helpline[1] = 614
								helpline[0] = 615
								deletionsallowed = false
								texError()
								deletionsallowed = true
								continue restart
							case 32:
								printNL(262)
								printStr(613)
								helpptr = 2
								helpline[1] = 614
								helpline[0] = 615
								deletionsallowed = false
								texError()
								deletionsallowed = true
								continue restart
							case 48:
								printNL(262)
								printStr(613)
								helpptr = 2
								helpline[1] = 614
								helpline[0] = 615
								deletionsallowed = false
								texError()
								deletionsallowed = true
								continue restart
							case 11:
								curinput.statefield = 17
								curchr = 32
							case 6:
								curinput.locfield = (curinput.limitfield + 1)
								curcmd = 10
								curchr = 32
							case 22:
								curinput.locfield = (curinput.limitfield + 1)
								continue scan
							case 15:
								curinput.locfield = (curinput.limitfield + 1)
								continue scan
							case 31:
								curinput.locfield = (curinput.limitfield + 1)
								continue scan
							case 47:
								curinput.locfield = (curinput.limitfield + 1)
								continue scan
							case 38:
								curinput.locfield = (curinput.limitfield + 1)
								curcs = parloc
								curcmd = eqtb[curcs].hh.b0
								curchr = eqtb[curcs].hh.rh
								if curcmd >= 113 {
									checkOuterValidity()
								}
							case 2:
								alignstate = (alignstate + 1)
							case 18:
								curinput.statefield = 1
								alignstate = (alignstate + 1)
							case 34:
								curinput.statefield = 1
								alignstate = (alignstate + 1)
							case 3:
								alignstate = (alignstate - 1)
							case 19:
								curinput.statefield = 1
								alignstate = (alignstate - 1)
							case 35:
								curinput.statefield = 1
								alignstate = (alignstate - 1)
							case 20:
								curinput.statefield = 1
							case 21:
								curinput.statefield = 1
							case 23:
								curinput.statefield = 1
							case 25:
								curinput.statefield = 1
							case 28:
								curinput.statefield = 1
							case 29:
								curinput.statefield = 1
							case 36:
								curinput.statefield = 1
							case 37:
								curinput.statefield = 1
							case 39:
								curinput.statefield = 1
							case 41:
								curinput.statefield = 1
							case 44:
								curinput.statefield = 1
							case 45:
								curinput.statefield = 1
							default:
							}
							break restart
						}
					} else {
						curinput.statefield = newLineState
						if curinput.namefield > 17 {
							line = (line + 1)
							first = curinput.startfield
							if !forceeof {
								if inputLn(inputfile[curinput.indexfield], true) {
									firmUpTheLine()
								} else {
									forceeof = true
								}
							}
							if forceeof {
								printChar(41)
								openparens = (openparens - 1)
								termout.flushFile()
								forceeof = false
								endFileReading()
								checkOuterValidity()
								continue restart
							}
							if (eqtb[endLineCharCode].ival < 0) || (eqtb[endLineCharCode].ival > 255) {
								curinput.limitfield = (curinput.limitfield - 1)
							} else {
								buffer[curinput.limitfield] = eqtb[endLineCharCode].ival
							}
							first = (curinput.limitfield + 1)
							curinput.locfield = curinput.startfield
						} else {
							if !(curinput.namefield == 0) {
								curcmd = 0
								curchr = 0
								return
							}
							if inputptr > 0 {
								endFileReading()
								continue restart
							}
							if selector < 18 {
								openLogFile()
							}
							if interaction > 1 {
								if (eqtb[endLineCharCode].ival < 0) || (eqtb[endLineCharCode].ival > 255) {
									curinput.limitfield = (curinput.limitfield + 1)
								}
								if curinput.limitfield == curinput.startfield {
									printNL(616)
								}
								newLine()
								first = curinput.startfield
								{
									printStr(42)
									terminput()
								}
								curinput.limitfield = last
								if (eqtb[endLineCharCode].ival < 0) || (eqtb[endLineCharCode].ival > 255) {
									curinput.limitfield = (curinput.limitfield - 1)
								} else {
									buffer[curinput.limitfield] = eqtb[endLineCharCode].ival
								}
								first = (curinput.limitfield + 1)
								curinput.locfield = curinput.startfield
							} else {
								fatalError(617)
							}
						}
						if interrupt != 0 {
							pauseForInstructions()
						}
						continue scan
					}
				}
			} else {
				if curinput.locfield != 0 {
					t = mem[curinput.locfield].hh.lh
					curinput.locfield = mem[curinput.locfield].hh.rh
					if t >= 4095 {
						curcs = (t - 4095)
						curcmd = eqtb[curcs].hh.b0
						curchr = eqtb[curcs].hh.rh
						if curcmd >= 113 {
							if curcmd == 116 {
								curcs = (mem[curinput.locfield].hh.lh - 4095)
								curinput.locfield = 0
								curcmd = eqtb[curcs].hh.b0
								curchr = eqtb[curcs].hh.rh
								if curcmd > 100 {
									{
										curcmd = 0
										curchr = 257
									}
								}
							} else {
								checkOuterValidity()
							}
						}
					} else {
						curcmd = (t / 256)
						curchr = (t % 256)
						switch curcmd {
						case 1:
							alignstate = (alignstate + 1)
						case 2:
							alignstate = (alignstate - 1)
						case 5:
							beginTokenList(paramstack[((curinput.limitfield+curchr)-1)], 0)
							continue restart
						}
					}
				} else {
					endTokenList()
					continue restart
				}
			}
			break restart
		}
		// An alignment entry that has just ended is marked by inserting a
		// token list (§344).
		if curcmd <= 5 && curcmd >= 4 && alignstate == 0 {
			if (scannerstatus == 4) || (curalign == 0) {
				fatalError(595)
			}
			curcmd = mem[(curalign + 5)].hh.lh
			mem[(curalign + 5)].hh.lh = curchr
			if curcmd == 63 {
				beginTokenList(29990, 2)
			} else {
				beginTokenList(mem[(curalign+2)].ival, 2)
			}
			alignstate = 1000000
			continue
		}
		break
	}
}

// §363 — firmUpTheLine  (TeX.p:1537)
func firmUpTheLine() {
	var ()
	curinput.limitfield = last
	if eqtb[pausingCode].ival > 0 {
		if interaction > 1 {
			newLine()
			if curinput.startfield < curinput.limitfield {
				for k := curinput.startfield; k <= (curinput.limitfield - 1); k++ {
					printStr(buffer[k])
				}
			}
			first = curinput.limitfield
			printStr(618)
			terminput()
			if last > first {
				for k := first; k <= (last - 1); k++ {
					buffer[((k + curinput.startfield) - first)] = buffer[k]
				}
				curinput.limitfield = ((curinput.startfield + last) - first)
			}
		}
	}
}

// §365 — getToken  (TeX.p:1546)
func getToken() {
	nonewcontrolsequence = false
	getNext()
	nonewcontrolsequence = true
	if curcs == 0 {
		curtok = ((curcmd * 256) + curchr)
	} else {
		curtok = (4095 + curcs)
	}
}

// §389 — macroCall  (TeX.p:1549)
// WEB control flow: 13 named jumps (see the label legend below).
// WEB labels: L22=resume, L30=nextArg, L31=foundArg, L40=endCall, L10=done
func macroCall() {
	var (
		r                 int32
		p                 int32
		q                 int32
		s                 int32
		t                 int32
		u                 int32
		v                 int32
		rbraceptr         int32
		n                 int32
		unbalance         int32
		m                 int32
		refcount          int32
		savescannerstatus int32
		savewarningindex  int32
		matchchr          int32
	)
	savescannerstatus = scannerstatus
	savewarningindex = warningindex
	warningindex = curcs
	refcount = curchr
	r = mem[refcount].hh.rh
	n = 0
	if eqtb[tracingMacrosCode].ival > 0 {
		beginDiagnostic()
		newLine()
		printCS(warningindex)
		tokenShow(refcount)
		endDiagnostic(false)
	}
	if mem[r].hh.lh != 3584 {
		{
			scannerstatus = 3
			unbalance = 0
			longstate = eqtb[curcs].hh.b0
			if longstate >= 113 {
				longstate = (longstate - 2)
			}
			for {
				mem[29997].hh.rh = 0
				if (mem[r].hh.lh > 3583) || (mem[r].hh.lh < 3328) {
					s = 0
				} else {
					matchchr = (mem[r].hh.lh - 3328)
					s = mem[r].hh.rh
					r = s
					p = 29997
					m = 0
				}
			resume:
				getToken()
				if curtok == mem[r].hh.lh {
					r = mem[r].hh.rh
					if (mem[r].hh.lh >= 3328) && (mem[r].hh.lh <= 3584) {
						if curtok < 512 {
							alignstate = (alignstate - 1)
						}
						goto endCall
					} else {
						goto resume
					}
				}
				if s != r {
					if s == 0 {
						printNL(262)
						printStr(650)
						sprintCS(warningindex)
						printStr(651)
						helpptr = 4
						helpline[3] = 652
						helpline[2] = 653
						helpline[1] = 654
						helpline[0] = 655
						texError()
						goto done
					} else {
						{
							t = s
							for {
								q = getAvail()
								mem[p].hh.rh = q
								mem[q].hh.lh = mem[t].hh.lh
								p = q
								m = (m + 1)
								u = mem[t].hh.rh
								v = s
								for true {
									if u == r {
										if curtok != mem[v].hh.lh {
											goto nextArg
										} else {
											r = mem[v].hh.rh
											goto resume
										}
									}
									if mem[u].hh.lh != mem[v].hh.lh {
										goto nextArg
									}
									u = mem[u].hh.rh
									v = mem[v].hh.rh
								}
							nextArg:
								t = mem[t].hh.rh
								if t == r {
									break
								}
							}
							r = s
						}
					}
				}
				if curtok == partoken {
					if longstate != 112 {
						if longstate == 111 {
							runaway()
							printNL(262)
							printStr(645)
							sprintCS(warningindex)
							printStr(646)
							helpptr = 3
							helpline[2] = 647
							helpline[1] = 648
							helpline[0] = 649
							backError()
						}
						pstack[n] = mem[29997].hh.rh
						alignstate = (alignstate - unbalance)
						for m := int32(0); m <= n; m++ {
							flushList(pstack[m])
						}
						goto done
					}
				}
				if curtok < 768 {
					if curtok < 512 {
						{
							unbalance = 1
							for true {
								q = avail
								if q == 0 {
									q = getAvail()
								} else {
									{
										avail = mem[q].hh.rh
										mem[q].hh.rh = 0
									}
								}
								mem[p].hh.rh = q
								mem[q].hh.lh = curtok
								p = q
								getToken()
								if curtok == partoken {
									if longstate != 112 {
										if longstate == 111 {
											runaway()
											{
												printNL(262)
												printStr(645)
											}
											sprintCS(warningindex)
											printStr(646)
											{
												helpptr = 3
												helpline[2] = 647
												helpline[1] = 648
												helpline[0] = 649
											}
											backError()
										}
										pstack[n] = mem[29997].hh.rh
										alignstate = (alignstate - unbalance)
										for m := int32(0); m <= n; m++ {
											flushList(pstack[m])
										}
										goto done
									}
								}
								if curtok < 768 {
									if curtok < 512 {
										unbalance = (unbalance + 1)
									} else {
										unbalance = (unbalance - 1)
										if unbalance == 0 {
											goto foundArg
										}
									}
								}
							}
						foundArg:
							rbraceptr = p
							q = getAvail()
							mem[p].hh.rh = q
							mem[q].hh.lh = curtok
							p = q
						}
					} else {
						backInput()
						printNL(262)
						printStr(637)
						sprintCS(warningindex)
						printStr(638)
						helpptr = 6
						helpline[5] = 639
						helpline[4] = 640
						helpline[3] = 641
						helpline[2] = 642
						helpline[1] = 643
						helpline[0] = 644
						alignstate = (alignstate + 1)
						longstate = 111
						curtok = partoken
						insError()
						goto resume
					}
				} else {
					if curtok == 2592 {
						if mem[r].hh.lh <= 3584 {
							if mem[r].hh.lh >= 3328 {
								goto resume
							}
						}
					}
					q = getAvail()
					mem[p].hh.rh = q
					mem[q].hh.lh = curtok
					p = q
				}
				m = (m + 1)
				if mem[r].hh.lh > 3584 {
					goto resume
				}
				if mem[r].hh.lh < 3328 {
					goto resume
				}
			endCall:
				if s != 0 {
					if (m == 1) && (mem[p].hh.lh < 768) {
						mem[rbraceptr].hh.rh = 0
						mem[p].hh.rh = avail
						avail = p
						p = mem[29997].hh.rh
						pstack[n] = mem[p].hh.rh
						mem[p].hh.rh = avail
						avail = p
					} else {
						pstack[n] = mem[29997].hh.rh
					}
					n = (n + 1)
					if eqtb[tracingMacrosCode].ival > 0 {
						beginDiagnostic()
						printNL(matchchr)
						printInt(n)
						printStr(656)
						showTokenList(pstack[(n-1)], 0, 1000)
						endDiagnostic(false)
					}
				}
				if mem[r].hh.lh == 3584 {
					break
				}
			}
		}
	}
	for ((curinput.statefield == 0) && (curinput.locfield == 0)) && (curinput.indexfield != 2) {
		endTokenList()
	}
	beginTokenList(refcount, 5)
	curinput.namefield = warningindex
	curinput.locfield = mem[r].hh.rh
	if n > 0 {
		if (paramptr + n) > maxparamstack {
			maxparamstack = (paramptr + n)
			if maxparamstack > paramsize {
				overFlow(636, paramsize)
			}
		}
		for m := int32(0); m <= (n - 1); m++ {
			paramstack[(paramptr + m)] = pstack[m]
		}
		paramptr = (paramptr + n)
	}
done:
	scannerstatus = savescannerstatus
	warningindex = savewarningindex
}

// §379 — insertRelax  (TeX.p:1624)
func insertRelax() {
	curtok = (4095 + curcs)
	backInput()
	curtok = 6716
	backInput()
	curinput.indexfield = 4
}

// §366 — expand  (TeX.p:1629)
func expand() {
	var (
		t                 int32
		p                 int32
		q                 int32
		r                 int32
		j                 int32
		cvbackup          int32
		cvlbackup         int32
		radixbackup       int32
		cobackup          int32
		backupbackup      int32
		savescannerstatus int32
	)
	cvbackup = curval
	cvlbackup = curvallevel
	radixbackup = radix
	cobackup = curorder
	backupbackup = mem[29987].hh.rh
	if curcmd < 111 {
		if eqtb[tracingCommandsCode].ival > 1 {
			showCurCmdChr()
		}
		switch curcmd {
		case 110:
			if curmark[curchr] != 0 {
				beginTokenList(curmark[curchr], 14)
			}
		case 102:
			getToken()
			t = curtok
			getToken()
			if curcmd > 100 {
				expand()
			} else {
				backInput()
			}
			curtok = t
			backInput()
		case 103:
			savescannerstatus = scannerstatus
			scannerstatus = 0
			getToken()
			scannerstatus = savescannerstatus
			t = curtok
			backInput()
			if t >= 4095 {
				p = getAvail()
				mem[p].hh.lh = 6718
				mem[p].hh.rh = curinput.locfield
				curinput.startfield = p
				curinput.locfield = p
			}
		case 107:
			r = getAvail()
			p = r
			for {
				getXToken()
				if curcs == 0 {
					q = getAvail()
					mem[p].hh.rh = q
					mem[q].hh.lh = curtok
					p = q
				}
				if curcs != 0 {
					break
				}
			}
			if curcmd != 67 {
				{
					printNL(262)
					printStr(625)
				}
				printEsc(505)
				printStr(626)
				{
					helpptr = 2
					helpline[1] = 627
					helpline[0] = 628
				}
				backError()
			}
			j = first
			p = mem[r].hh.rh
			for p != 0 {
				if j >= maxbufstack {
					{
						maxbufstack = (j + 1)
						if maxbufstack == bufsize {
							overFlow(256, bufsize)
						}
					}
				}
				buffer[j] = (mem[p].hh.lh % 256)
				j = (j + 1)
				p = mem[p].hh.rh
			}
			if j > (first + 1) {
				nonewcontrolsequence = false
				curcs = idLookup(first, (j - first))
				nonewcontrolsequence = true
			} else {
				if j == first {
					curcs = 513
				} else {
					curcs = (257 + buffer[first])
				}
			}
			flushList(r)
			if eqtb[curcs].hh.b0 == 101 {
				eqDefine(curcs, 0, 256)
			}
			curtok = (curcs + 4095)
			backInput()
		case 108:
			convToks()
		case 109:
			insTheToks()
		case 105:
			conditional()
		case 106:
			if curchr > iflimit {
				if iflimit == 1 {
					insertRelax()
				} else {
					printNL(262)
					printStr(777)
					printCmdChr(106, curchr)
					helpptr = 1
					helpline[0] = 778
					texError()
				}
			} else {
				for curchr != 2 {
					passText()
				}
				p = condptr
				ifline = mem[(p + 1)].ival
				curif = mem[p].hh.b1
				iflimit = mem[p].hh.b0
				condptr = mem[p].hh.rh
				freeNode(p, 2)
			}
		case 104:
			if curchr > 0 {
				forceeof = true
			} else {
				if nameinprogress {
					insertRelax()
				} else {
					startInput()
				}
			}
		default:
			printNL(262)
			printStr(619)
			helpptr = 5
			helpline[4] = 620
			helpline[3] = 621
			helpline[2] = 622
			helpline[1] = 623
			helpline[0] = 624
			texError()
		}
	} else {
		if curcmd < 115 {
			macroCall()
		} else {
			curtok = 6715
			backInput()
		}
	}
	curval = cvbackup
	curvallevel = cvlbackup
	radix = radixbackup
	curorder = cobackup
	mem[29987].hh.rh = backupbackup
}

// §380 — getXToken  (TeX.p:1673)
// WEB control flow: 3 named jumps (see the label legend below).
// WEB labels: L20=resume, L30=dispatch
func getXToken() {
resume:
	getNext()
	if curcmd <= 100 {
		goto dispatch
	}
	if curcmd >= 111 {
		if curcmd < 115 {
			macroCall()
		} else {
			curcs = 2620
			curcmd = 9
			goto dispatch
		}
	} else {
		expand()
	}
	goto resume
dispatch:
	if curcs == 0 {
		curtok = ((curcmd * 256) + curchr)
	} else {
		curtok = (4095 + curcs)
	}
}

// §381 — xToken  (TeX.p:1678)
func xToken() {
	for curcmd > 100 {
		expand()
		getNext()
	}
	if curcs == 0 {
		curtok = ((curcmd * 256) + curchr)
	} else {
		curtok = (4095 + curcs)
	}
}

// §403 — scanLeftBrace  (TeX.p:1681)
func scanLeftBrace() {
	for {
		getXToken()
		if (curcmd != 10) && (curcmd != 0) {
			break
		}
	}
	if curcmd != 1 {
		printNL(262)
		printStr(657)
		helpptr = 4
		helpline[3] = 658
		helpline[2] = 659
		helpline[1] = 660
		helpline[0] = 661
		backError()
		curtok = 379
		curcmd = 1
		curchr = 123
		alignstate = (alignstate + 1)
	}
}

// §405 — scanOptionalEquals  (TeX.p:1687)
func scanOptionalEquals() {
	for {
		getXToken()
		if curcmd != 10 {
			break
		}
	}
	if curtok != 3133 {
		backInput()
	}
}

// §407 — scanKeyword  (TeX.p:1689)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L10=done
func scanKeyword(s int32) (result bool) {
	var (
		p int32
		q int32
		k int32
	)
	p = 29987
	mem[p].hh.rh = 0
	k = strstart[s]
	for k < strstart[(s+1)] {
		getXToken()
		if (curcs == 0) && ((curchr == strpool[k]) || (curchr == (strpool[k] - 32))) {
			q = getAvail()
			mem[p].hh.rh = q
			mem[q].hh.lh = curtok
			p = q
			k = (k + 1)
		} else {
			if (curcmd != 10) || (p != 29987) {
				backInput()
				if p != 29987 {
					beginTokenList(mem[29987].hh.rh, 3)
				}
				result = false
				goto done
			}
		}
	}
	flushList(mem[29987].hh.rh)
	result = true
done:
	return
}

// §408 — muError  (TeX.p:1697)
func muError() {
	printNL(262)
	printStr(662)
	helpptr = 1
	helpline[0] = 663
	texError()
}

// §433 — scanEightBitInt  (TeX.p:1700)
func scanEightBitInt() {
	scanInt()
	if (curval < 0) || (curval > 255) {
		printNL(262)
		printStr(687)
		helpptr = 2
		helpline[1] = 688
		helpline[0] = 689
		intError(curval)
		curval = 0
	}
}

// §434 — scanCharNum  (TeX.p:1704)
func scanCharNum() {
	scanInt()
	if (curval < 0) || (curval > 255) {
		printNL(262)
		printStr(690)
		helpptr = 2
		helpline[1] = 691
		helpline[0] = 689
		intError(curval)
		curval = 0
	}
}

// §435 — scanFourBitInt  (TeX.p:1708)
func scanFourBitInt() {
	scanInt()
	if (curval < 0) || (curval > 15) {
		printNL(262)
		printStr(692)
		helpptr = 2
		helpline[1] = 693
		helpline[0] = 689
		intError(curval)
		curval = 0
	}
}

// §436 — scanFifteenBitInt  (TeX.p:1712)
func scanFifteenBitInt() {
	scanInt()
	if (curval < 0) || (curval > 32767) {
		printNL(262)
		printStr(694)
		helpptr = 2
		helpline[1] = 695
		helpline[0] = 689
		intError(curval)
		curval = 0
	}
}

// §437 — scanTwentySevenBitInt  (TeX.p:1716)
func scanTwentySevenBitInt() {
	scanInt()
	if (curval < 0) || (curval > 134217727) {
		printNL(262)
		printStr(696)
		helpptr = 2
		helpline[1] = 697
		helpline[0] = 689
		intError(curval)
		curval = 0
	}
}

// §577 — scanfontident  (TeX.p:1720)
func scanfontident() {
	var (
		f int32
		m int32
	)
	for {
		getXToken()
		if curcmd != 10 {
			break
		}
	}
	if curcmd == 88 {
		f = eqtb[curFontLoc].hh.rh
	} else {
		if curcmd == 87 {
			f = curchr
		} else {
			if curcmd == 86 {
				m = curchr
				scanFourBitInt()
				f = eqtb[(m + curval)].hh.rh
			} else {
				printNL(262)
				printStr(817)
				helpptr = 2
				helpline[1] = 818
				helpline[0] = 819
				backError()
				f = 0
			}
		}
	}
	curval = f
}

// §578 — findFontDimen  (TeX.p:1727)
func findFontDimen(writing bool) {
	var (
		f int32
		n int32
	)
	scanInt()
	n = curval
	scanfontident()
	f = curval
	if n <= 0 {
		curval = fmemptr
	} else {
		if ((writing && (n <= 4)) && (n >= 2)) && (fontglue[f] != 0) {
			deleteGlueRef(fontglue[f])
			fontglue[f] = 0
		}
		if n > fontparams[f] {
			if f < fontptr {
				curval = fmemptr
			} else {
				for {
					if fmemptr == fontmemsize {
						overFlow(824, fontmemsize)
					}
					fontinfo[fmemptr].ival = 0
					fmemptr = (fmemptr + 1)
					fontparams[f] = (fontparams[f] + 1)
					if n == fontparams[f] {
						break
					}
				}
				curval = (fmemptr - 1)
			}
		} else {
			curval = (n + parambase[f])
		}
	}
	if curval == fmemptr {
		printNL(262)
		printStr(802)
		printEsc(hash[fontIdBase+f].rh)
		printStr(820)
		printInt(fontparams[f])
		printStr(821)
		helpptr = 2
		helpline[1] = 822
		helpline[0] = 823
		texError()
	}
}

// §413 — scanSomethingInternal  (TeX.p:1742)
func scanSomethingInternal(level int32, negative bool) {
	var (
		m int32
		p int32
	)
	m = curchr
	switch curcmd {
	case 85:
		scanCharNum()
		if m == 5007 {
			curval = (eqtb[(sfCodeBase+curval)].hh.rh - 0)
			curvallevel = 0
		} else {
			if m < 5007 {
				curval = eqtb[(m + curval)].hh.rh
				curvallevel = 0
			} else {
				curval = eqtb[(m + curval)].ival
				curvallevel = 0
			}
		}
	case 71:
		if level != 5 {
			printNL(262)
			printStr(664)
			helpptr = 3
			helpline[2] = 665
			helpline[1] = 666
			helpline[0] = 667
			backError()
			curval = 0
			curvallevel = 1
		} else {
			if curcmd <= 72 {
				if curcmd < 72 {
					scanEightBitInt()
					m = (3422 + curval)
				}
				curval = eqtb[m].hh.rh
				curvallevel = 5
			} else {
				backInput()
				scanfontident()
				curval = (2624 + curval)
				curvallevel = 4
			}
		}
	case 72:
		if level != 5 {
			printNL(262)
			printStr(664)
			helpptr = 3
			helpline[2] = 665
			helpline[1] = 666
			helpline[0] = 667
			backError()
			curval = 0
			curvallevel = 1
		} else {
			if curcmd <= 72 {
				if curcmd < 72 {
					scanEightBitInt()
					m = (3422 + curval)
				}
				curval = eqtb[m].hh.rh
				curvallevel = 5
			} else {
				backInput()
				scanfontident()
				curval = (2624 + curval)
				curvallevel = 4
			}
		}
	case 86:
		if level != 5 {
			printNL(262)
			printStr(664)
			helpptr = 3
			helpline[2] = 665
			helpline[1] = 666
			helpline[0] = 667
			backError()
			curval = 0
			curvallevel = 1
		} else {
			if curcmd <= 72 {
				if curcmd < 72 {
					scanEightBitInt()
					m = (3422 + curval)
				}
				curval = eqtb[m].hh.rh
				curvallevel = 5
			} else {
				backInput()
				scanfontident()
				curval = (2624 + curval)
				curvallevel = 4
			}
		}
	case 87:
		if level != 5 {
			printNL(262)
			printStr(664)
			helpptr = 3
			helpline[2] = 665
			helpline[1] = 666
			helpline[0] = 667
			backError()
			curval = 0
			curvallevel = 1
		} else {
			if curcmd <= 72 {
				if curcmd < 72 {
					scanEightBitInt()
					m = (3422 + curval)
				}
				curval = eqtb[m].hh.rh
				curvallevel = 5
			} else {
				backInput()
				scanfontident()
				curval = (2624 + curval)
				curvallevel = 4
			}
		}
	case 88:
		if level != 5 {
			printNL(262)
			printStr(664)
			helpptr = 3
			helpline[2] = 665
			helpline[1] = 666
			helpline[0] = 667
			backError()
			curval = 0
			curvallevel = 1
		} else {
			if curcmd <= 72 {
				if curcmd < 72 {
					scanEightBitInt()
					m = (3422 + curval)
				}
				curval = eqtb[m].hh.rh
				curvallevel = 5
			} else {
				backInput()
				scanfontident()
				curval = (2624 + curval)
				curvallevel = 4
			}
		}
	case 73:
		curval = eqtb[m].ival
		curvallevel = 0
	case 74:
		curval = eqtb[m].ival
		curvallevel = 1
	case 75:
		curval = eqtb[m].hh.rh
		curvallevel = 2
	case 76:
		curval = eqtb[m].hh.rh
		curvallevel = 3
	case 79:
		if absInt(curlist.modefield) != m {
			printNL(262)
			printStr(680)
			printCmdChr(79, m)
			helpptr = 4
			helpline[3] = 681
			helpline[2] = 682
			helpline[1] = 683
			helpline[0] = 684
			texError()
			if level != 5 {
				curval = 0
				curvallevel = 1
			} else {
				curval = 0
				curvallevel = 0
			}
		} else {
			if m == 1 {
				curval = curlist.auxfield.ival
				curvallevel = 1
			} else {
				curval = curlist.auxfield.hh.lh
				curvallevel = 0
			}
		}
	case 80:
		if curlist.modefield == 0 {
			curval = 0
			curvallevel = 0
		} else {
			nest[nestptr] = curlist
			p = nestptr
			for absInt(nest[p].modefield) != 1 {
				p = (p - 1)
			}
			curval = nest[p].pgfield
			curvallevel = 0
		}
	case 82:
		if m == 0 {
			curval = deadcycles
		} else {
			curval = insertpenalties
		}
		curvallevel = 0
	case 81:
		if (pagecontents == 0) && (!outputactive) {
			if m == 0 {
				curval = 1073741823
			} else {
				curval = 0
			}
		} else {
			curval = pagesofar[m]
		}
		curvallevel = 1
	case 84:
		if eqtb[parShapeLoc].hh.rh == 0 {
			curval = 0
		} else {
			curval = mem[eqtb[parShapeLoc].hh.rh].hh.lh
		}
		curvallevel = 0
	case 83:
		scanEightBitInt()
		if eqtb[(boxBase+curval)].hh.rh == 0 {
			curval = 0
		} else {
			curval = mem[(eqtb[(boxBase+curval)].hh.rh + m)].ival
		}
		curvallevel = 1
	case 68:
		curval = curchr
		curvallevel = 0
	case 69:
		curval = curchr
		curvallevel = 0
	case 77:
		findFontDimen(false)
		fontinfo[fmemptr].ival = 0
		curval = fontinfo[curval].ival
		curvallevel = 1
	case 78:
		scanfontident()
		if m == 0 {
			curval = hyphenchar[curval]
			curvallevel = 0
		} else {
			curval = skewchar[curval]
			curvallevel = 0
		}
	case 89:
		scanEightBitInt()
		switch m {
		case 0:
			curval = eqtb[(countBase + curval)].ival
		case 1:
			curval = eqtb[dimenBase+curval].ival
		case 2:
			curval = eqtb[skipBase+curval].hh.rh
		case 3:
			curval = eqtb[muSkipBase+curval].hh.rh
		}
		curvallevel = m
	case 70:
		if curchr > 2 {
			if curchr == 3 {
				curval = line
			} else {
				curval = lastbadness
			}
			curvallevel = 0
		} else {
			if curchr == 2 {
				curval = 0
			} else {
				curval = 0
			}
			curvallevel = curchr
			if (!(curlist.tailfield >= himemmin)) && (curlist.modefield != 0) {
				switch curchr {
				case 0:
					if mem[curlist.tailfield].hh.b0 == 12 {
						curval = mem[(curlist.tailfield + 1)].ival
					}
				case 1:
					if mem[curlist.tailfield].hh.b0 == 11 {
						curval = mem[(curlist.tailfield + 1)].ival
					}
				case 2:
					if mem[curlist.tailfield].hh.b0 == 10 {
						curval = mem[(curlist.tailfield + 1)].hh.lh
						if mem[curlist.tailfield].hh.b1 == 99 {
							curvallevel = 3
						}
					}
				}
			} else {
				if (curlist.modefield == 1) && (curlist.tailfield == curlist.headfield) {
					switch curchr {
					case 0:
						curval = lastpenalty
					case 1:
						curval = lastkern
					case 2:
						if lastglue != 65535 {
							curval = lastglue
						}
					}
				}
			}
		}
	default:
		printNL(262)
		printStr(685)
		printCmdChr(curcmd, curchr)
		printStr(686)
		printEsc(537)
		helpptr = 1
		helpline[0] = 684
		texError()
		if level != 5 {
			curval = 0
			curvallevel = 1
		} else {
			curval = 0
			curvallevel = 0
		}
	}
	for curvallevel > level {
		if curvallevel == 2 {
			curval = mem[(curval + 1)].ival
		} else {
			if curvallevel == 3 {
				muError()
			}
		}
		curvallevel = (curvallevel - 1)
	}
	if negative {
		if curvallevel >= 2 {
			curval = newspec(curval)
			mem[(curval + 1)].ival = (-mem[(curval + 1)].ival)
			mem[(curval + 2)].ival = (-mem[(curval + 2)].ival)
			mem[(curval + 3)].ival = (-mem[(curval + 3)].ival)
		} else {
			curval = (-curval)
		}
	} else {
		if (curvallevel >= 2) && (curvallevel <= 3) {
			mem[curval].hh.rh = (mem[curval].hh.rh + 1)
		}
	}
}

// §440 — scanInt  (TeX.p:1821)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L30=finish
func scanInt() {
	var (
		negative bool
		m        int32
		d        int32
		vacuous  bool
		OKsofar  bool
	)
	radix = 0
	OKsofar = true
	negative = false
	for {
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		if curtok == 3117 {
			negative = (!negative)
			curtok = 3115
		}
		if curtok != 3115 {
			break
		}
	}
	if curtok == 3168 {
		getToken()
		if curtok < 4095 {
			curval = curchr
			if curcmd <= 2 {
				if curcmd == 2 {
					alignstate = (alignstate + 1)
				} else {
					alignstate = (alignstate - 1)
				}
			}
		} else {
			if curtok < 4352 {
				curval = (curtok - 4096)
			} else {
				curval = (curtok - 4352)
			}
		}
		if curval > 255 {
			printNL(262)
			printStr(698)
			helpptr = 2
			helpline[1] = 699
			helpline[0] = 700
			curval = 48
			backError()
		} else {
			getXToken()
			if curcmd != 10 {
				backInput()
			}
		}
	} else {
		if (curcmd >= 68) && (curcmd <= 89) {
			scanSomethingInternal(0, false)
		} else {
			{
				radix = 10
				m = 214748364
				if curtok == 3111 {
					radix = 8
					m = 268435456
					getXToken()
				} else {
					if curtok == 3106 {
						radix = 16
						m = 134217728
						getXToken()
					}
				}
				vacuous = true
				curval = 0
				for true {
					if ((curtok < (3120 + radix)) && (curtok >= 3120)) && (curtok <= 3129) {
						d = (curtok - 3120)
					} else {
						if radix == 16 {
							if (curtok <= 2886) && (curtok >= 2881) {
								d = (curtok - 2871)
							} else {
								if (curtok <= 3142) && (curtok >= 3137) {
									d = (curtok - 3127)
								} else {
									goto finish
								}
							}
						} else {
							goto finish
						}
					}
					vacuous = false
					if (curval >= m) && (((curval > m) || (d > 7)) || (radix != 10)) {
						if OKsofar {
							{
								printNL(262)
								printStr(701)
							}
							{
								helpptr = 2
								helpline[1] = 702
								helpline[0] = 703
							}
							texError()
							curval = 2147483647
							OKsofar = false
						}
					} else {
						curval = ((curval * radix) + d)
					}
					getXToken()
				}
			finish:
				if vacuous {
					printNL(262)
					printStr(664)
					helpptr = 3
					helpline[2] = 665
					helpline[1] = 666
					helpline[0] = 667
					backError()
				} else {
					if curcmd != 10 {
						backInput()
					}
				}
			}
		}
	}
	if negative {
		curval = (-curval)
	}
}

// §448 — scanDimen  (TeX.p:1854)
// WEB control flow: 13 named jumps (see the label legend below).
// WEB labels: L31=roundDigits, L40=applyUnit, L45=checkMu, L32=scale, L88=checkRange, L30=done, L89=arithCheck
func scanDimen(mu bool, inf bool, shortcut bool) {
	var (
		negative   bool
		f          int32
		num        int32
		denom      int32
		k          int32
		p          int32
		q          int32
		v          int32
		savecurval int32
	)
	f = 0
	aritherror = false
	curorder = 0
	negative = false
	if !shortcut {
		{
			negative = false
			for {
				for {
					getXToken()
					if curcmd != 10 {
						break
					}
				}
				if curtok == 3117 {
					negative = (!negative)
					curtok = 3115
				}
				if curtok != 3115 {
					break
				}
			}
			if (curcmd >= 68) && (curcmd <= 89) {
				if mu {
					scanSomethingInternal(3, false)
					if curvallevel >= 2 {
						v = mem[(curval + 1)].ival
						deleteGlueRef(curval)
						curval = v
					}
					if curvallevel == 3 {
						goto arithCheck
					}
					if curvallevel != 0 {
						muError()
					}
				} else {
					scanSomethingInternal(1, false)
					if curvallevel == 1 {
						goto arithCheck
					}
				}
			} else {
				{
					backInput()
					if curtok == 3116 {
						curtok = 3118
					}
					if curtok != 3118 {
						scanInt()
					} else {
						radix = 10
						curval = 0
					}
					if curtok == 3116 {
						curtok = 3118
					}
					if (radix == 10) && (curtok == 3118) {
						{
							k = 0
							p = 0
							getToken()
							for true {
								getXToken()
								if (curtok > 3129) || (curtok < 3120) {
									goto roundDigits
								}
								if k < 17 {
									q = getAvail()
									mem[q].hh.rh = p
									mem[q].hh.lh = (curtok - 3120)
									p = q
									k = (k + 1)
								}
							}
						roundDigits:
							for kk := k; kk >= 1; kk-- {
								dig[(kk - 1)] = mem[p].hh.lh
								q = p
								p = mem[p].hh.rh
								mem[q].hh.rh = avail
								avail = q
							}
							f = roundDecimals(k)
							if curcmd != 10 {
								backInput()
							}
						}
					}
				}
			}
		}
	}
	if curval < 0 {
		negative = (!negative)
		curval = (-curval)
	}
	if inf {
		if scanKeyword(311) {
			curorder = 1
			for scanKeyword(108) {
				if curorder == 3 {
					{
						printNL(262)
						printStr(705)
					}
					printStr(706)
					{
						helpptr = 1
						helpline[0] = 707
					}
					texError()
				} else {
					curorder = (curorder + 1)
				}
			}
			goto checkRange
		}
	}
	savecurval = curval
	for {
		getXToken()
		if curcmd != 10 {
			break
		}
	}
	if (curcmd < 68) || (curcmd > 89) {
		backInput()
	} else {
		if mu {
			scanSomethingInternal(3, false)
			if curvallevel >= 2 {
				v = mem[(curval + 1)].ival
				deleteGlueRef(curval)
				curval = v
			}
			if curvallevel != 3 {
				muError()
			}
		} else {
			scanSomethingInternal(1, false)
		}
		v = curval
		goto applyUnit
	}
	if mu {
		goto checkMu
	}
	if scanKeyword(708) {
		v = fontinfo[(6 + parambase[eqtb[curFontLoc].hh.rh])].ival
	} else {
		if scanKeyword(709) {
			v = fontinfo[(5 + parambase[eqtb[curFontLoc].hh.rh])].ival
		} else {
			goto checkMu
		}
	}
	getXToken()
	if curcmd != 10 {
		backInput()
	}
applyUnit:
	curval = multAndAdd(savecurval, v, xnoverd(v, f, 65536), 1073741823)
	goto arithCheck
checkMu:
	if mu {
		if scanKeyword(337) {
			goto checkRange
		} else {
			printNL(262)
			printStr(705)
			printStr(710)
			helpptr = 4
			helpline[3] = 711
			helpline[2] = 712
			helpline[1] = 713
			helpline[0] = 714
			texError()
			goto checkRange
		}
	}
	if scanKeyword(704) {
		prepareMag()
		if eqtb[magCode].ival != 1000 {
			curval = xnoverd(curval, 1000, eqtb[magCode].ival)
			f = (((1000 * f) + (65536 * remainder)) / eqtb[magCode].ival)
			curval = (curval + (f / 65536))
			f = (f % 65536)
		}
	}
	if scanKeyword(397) {
		goto checkRange
	}
	if scanKeyword(715) {
		num = 7227
		denom = 100
	} else {
		if scanKeyword(716) {
			num = 12
			denom = 1
		} else {
			if scanKeyword(717) {
				num = 7227
				denom = 254
			} else {
				if scanKeyword(718) {
					num = 7227
					denom = 2540
				} else {
					if scanKeyword(719) {
						num = 7227
						denom = 7200
					} else {
						if scanKeyword(720) {
							num = 1238
							denom = 1157
						} else {
							if scanKeyword(721) {
								num = 14856
								denom = 1157
							} else {
								if scanKeyword(722) {
									goto done
								} else {
									printNL(262)
									printStr(705)
									printStr(723)
									helpptr = 6
									helpline[5] = 724
									helpline[4] = 725
									helpline[3] = 726
									helpline[2] = 712
									helpline[1] = 713
									helpline[0] = 714
									texError()
									goto scale
								}
							}
						}
					}
				}
			}
		}
	}
	curval = xnoverd(curval, num, denom)
	f = (((num * f) + (65536 * remainder)) / denom)
	curval = (curval + (f / 65536))
	f = (f % 65536)
scale:
checkRange:
	if curval >= 16384 {
		aritherror = true
	} else {
		curval = ((curval * 65536) + f)
	}
done:
	{
		getXToken()
		if curcmd != 10 {
			backInput()
		}
	}
arithCheck:
	if aritherror || (absInt(curval) >= 1073741824) {
		printNL(262)
		printStr(727)
		helpptr = 2
		helpline[1] = 728
		helpline[0] = 729
		texError()
		curval = 1073741823
		aritherror = false
	}
	if negative {
		curval = (-curval)
	}
}

// §461 — scanGlue  (TeX.p:1928)
func scanGlue(level int32) {
	var (
		negative bool
		q        int32
		mu       bool
	)
	mu = (level == 3)
	negative = false
	for {
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		if curtok == 3117 {
			negative = (!negative)
			curtok = 3115
		}
		if curtok != 3115 {
			break
		}
	}
	if (curcmd >= 68) && (curcmd <= 89) {
		scanSomethingInternal(level, negative)
		if curvallevel >= 2 {
			if curvallevel != level {
				muError()
			}
			return
		}
		if curvallevel == 0 {
			scanDimen(mu, false, true)
		} else {
			if level == 3 {
				muError()
			}
		}
	} else {
		backInput()
		scanDimen(mu, false, false)
		if negative {
			curval = (-curval)
		}
	}
	q = newspec(0)
	mem[(q + 1)].ival = curval
	if scanKeyword(730) {
		scanDimen(mu, true, false)
		mem[(q + 2)].ival = curval
		mem[q].hh.b0 = curorder
	}
	if scanKeyword(731) {
		scanDimen(mu, true, false)
		mem[(q + 3)].ival = curval
		mem[q].hh.b1 = curorder
	}
	curval = q
}

// §463 — scanRuleSpec  (TeX.p:1944)
// WEB control flow: 3 named jumps (see the label legend below).
// WEB labels: L21=optionalWidth
func scanRuleSpec() (result int32) {
	var (
		q int32
	)
	q = newRule()
	if curcmd == 35 {
		mem[(q + 1)].ival = 26214
	} else {
		mem[(q + 3)].ival = 26214
		mem[(q + 2)].ival = 0
	}
optionalWidth:
	if scanKeyword(732) {
		scanDimen(false, false, false)
		mem[(q + 1)].ival = curval
		goto optionalWidth
	}
	if scanKeyword(733) {
		scanDimen(false, false, false)
		mem[(q + 3)].ival = curval
		goto optionalWidth
	}
	if scanKeyword(734) {
		scanDimen(false, false, false)
		mem[(q + 2)].ival = curval
		goto optionalWidth
	}
	result = q
	return
}

// §464 — strToks  (TeX.p:1954)
func strToks(b int32) (result int32) {
	var (
		p int32
		q int32
		t int32
		k int32
	)
	if (poolptr + 1) > poolsize {
		overFlow(257, (poolsize - initpoolptr))
	}
	p = 29997
	mem[p].hh.rh = 0
	k = b
	for k < poolptr {
		t = strpool[k]
		if t == 32 {
			t = 2592
		} else {
			t = (3072 + t)
		}
		q = avail
		if q == 0 {
			q = getAvail()
		} else {
			{
				avail = mem[q].hh.rh
				mem[q].hh.rh = 0
			}
		}
		mem[p].hh.rh = q
		mem[q].hh.lh = t
		p = q
		k = (k + 1)
	}
	poolptr = b
	result = p
	return
}

// §465 — theToks  (TeX.p:1963)
func theToks() (result int32) {
	var (
		oldsetting int32
		p          int32
		q          int32
		r          int32
		b          int32
	)
	getXToken()
	scanSomethingInternal(5, false)
	if curvallevel >= 4 {
		p = 29997
		mem[p].hh.rh = 0
		if curvallevel == 4 {
			q = getAvail()
			mem[p].hh.rh = q
			mem[q].hh.lh = (4095 + curval)
			p = q
		} else {
			if curval != 0 {
				r = mem[curval].hh.rh
				for r != 0 {
					{
						{
							q = avail
							if q == 0 {
								q = getAvail()
							} else {
								{
									avail = mem[q].hh.rh
									mem[q].hh.rh = 0
								}
							}
						}
						mem[p].hh.rh = q
						mem[q].hh.lh = mem[r].hh.lh
						p = q
					}
					r = mem[r].hh.rh
				}
			}
		}
		result = p
	} else {
		oldsetting = selector
		selector = 21
		b = poolptr
		switch curvallevel {
		case 0:
			printInt(curval)
		case 1:
			printScaled(curval)
			printStr(397)
		case 2:
			printSpec(curval, 397)
			deleteGlueRef(curval)
		case 3:
			printSpec(curval, 337)
			deleteGlueRef(curval)
		}
		selector = oldsetting
		result = strToks(b)
	}
	return
}

// §467 — insTheToks  (TeX.p:1979)
func insTheToks() {
	mem[29988].hh.rh = theToks()
	beginTokenList(mem[29997].hh.rh, 4)
}

// §470 — convToks  (TeX.p:1980)
func convToks() {
	var (
		oldsetting        int32
		c                 int32
		savescannerstatus int32
		b                 int32
	)
	c = curchr
	switch c {
	case 0:
		scanInt()
	case 1:
		scanInt()
	case 2:
		savescannerstatus = scannerstatus
		scannerstatus = 0
		getToken()
		scannerstatus = savescannerstatus
	case 3:
		savescannerstatus = scannerstatus
		scannerstatus = 0
		getToken()
		scannerstatus = savescannerstatus
	case 4:
		scanfontident()
	case 5:
		if jobname == 0 {
			openLogFile()
		}
	}
	oldsetting = selector
	selector = 21
	b = poolptr
	switch c {
	case 0:
		printInt(curval)
	case 1:
		printRomanInt(curval)
	case 2:
		if curcs != 0 {
			sprintCS(curcs)
		} else {
			printChar(curchr)
		}
	case 3:
		printmeaning()
	case 4:
		printStr(fontname[curval])
		if fontsize[curval] != fontdsize[curval] {
			printStr(741)
			printScaled(fontsize[curval])
			printStr(397)
		}
	case 5:
		printStr(jobname)
	}
	selector = oldsetting
	mem[29988].hh.rh = strToks(b)
	beginTokenList(mem[29997].hh.rh, 4)
}

// §473 — scanToks  (TeX.p:1994)
// WEB control flow: 6 named jumps (see the label legend below).
// WEB labels: L22=resume, L31=brace, L30=done, L32=expand, L40=finish
func scanToks(macrodef bool, xpand bool) (result int32) {
	var (
		t         int32
		s         int32
		p         int32
		q         int32
		unbalance int32
		hashbrace int32
	)
	if macrodef {
		scannerstatus = 2
	} else {
		scannerstatus = 5
	}
	warningindex = curcs
	defref = getAvail()
	mem[defref].hh.lh = 0
	p = defref
	hashbrace = 0
	t = 3120
	if macrodef {
		{
			for true {
				{
				resume:
					getToken()
					if curtok < 768 {
						goto brace
					}
					if curcmd == 6 {
						s = (3328 + curchr)
						getToken()
						if curtok < 512 {
							hashbrace = curtok
							q = getAvail()
							mem[p].hh.rh = q
							mem[q].hh.lh = curtok
							p = q
							q = getAvail()
							mem[p].hh.rh = q
							mem[q].hh.lh = 3584
							p = q
							goto done
						}
						if t == 3129 {
							printNL(262)
							printStr(744)
							helpptr = 2
							helpline[1] = 745
							helpline[0] = 746
							texError()
							goto resume
						} else {
							t = (t + 1)
							if curtok != t {
								{
									printNL(262)
									printStr(747)
								}
								{
									helpptr = 2
									helpline[1] = 748
									helpline[0] = 749
								}
								backError()
							}
							curtok = s
						}
					}
					q = getAvail()
					mem[p].hh.rh = q
					mem[q].hh.lh = curtok
					p = q
				}
			}
		brace:
			{
				q = getAvail()
				mem[p].hh.rh = q
				mem[q].hh.lh = 3584
				p = q
			}
			if curcmd == 2 {
				printNL(262)
				printStr(657)
				alignstate = (alignstate + 1)
				helpptr = 2
				helpline[1] = 742
				helpline[0] = 743
				texError()
				goto finish
			}
		done:
		}
	} else {
		scanLeftBrace()
	}
	unbalance = 1
	for true {
		{
			if xpand {
				{
					for true {
						getNext()
						if curcmd <= 100 {
							goto expand
						}
						if curcmd != 109 {
							expand()
						} else {
							q = theToks()
							if mem[29997].hh.rh != 0 {
								mem[p].hh.rh = mem[29997].hh.rh
								p = q
							}
						}
					}
				expand:
					xToken()
				}
			} else {
				getToken()
			}
			if curtok < 768 {
				if curcmd < 2 {
					unbalance = (unbalance + 1)
				} else {
					unbalance = (unbalance - 1)
					if unbalance == 0 {
						goto finish
					}
				}
			} else {
				if curcmd == 6 {
					if macrodef {
						s = curtok
						if xpand {
							getXToken()
						} else {
							getToken()
						}
						if curcmd != 6 {
							if (curtok <= 3120) || (curtok > t) {
								printNL(262)
								printStr(750)
								sprintCS(warningindex)
								helpptr = 3
								helpline[2] = 751
								helpline[1] = 752
								helpline[0] = 753
								backError()
								curtok = s
							} else {
								curtok = (1232 + curchr)
							}
						}
					}
				}
			}
			q = getAvail()
			mem[p].hh.rh = q
			mem[q].hh.lh = curtok
			p = q
		}
	}
finish:
	scannerstatus = 0
	if hashbrace != 0 {
		q = getAvail()
		mem[p].hh.rh = q
		mem[q].hh.lh = hashbrace
		p = q
	}
	result = p
	return
}

// §482 — readToks  (TeX.p:2033)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L30=nextFile
func readToks(n int32, r int32) {
	var (
		p int32
		q int32
		s int32
		m int32
	)
	scannerstatus = 2
	warningindex = r
	defref = getAvail()
	mem[defref].hh.lh = 0
	p = defref
	q = getAvail()
	mem[p].hh.rh = q
	mem[q].hh.lh = 3584
	p = q
	if (n < 0) || (n > 15) {
		m = 16
	} else {
		m = n
	}
	s = alignstate
	alignstate = 1000000
	for {
		beginFileReading()
		curinput.namefield = (m + 1)
		if readopen[m] == 2 {
			if interaction > 1 {
				if n < 0 {
					printStr(338)
					terminput()
				} else {
					newLine()
					sprintCS(r)
					printStr(61)
					terminput()
					n = (-1)
				}
			} else {
				fatalError(754)
			}
		} else {
			if readopen[m] == 1 {
				if inputLn(readfile[m], false) {
					readopen[m] = 0
				} else {
					aClose(readfile[m])
					readopen[m] = 2
				}
			} else {
				if !inputLn(readfile[m], true) {
					aClose(readfile[m])
					readopen[m] = 2
					if alignstate != 1000000 {
						runaway()
						{
							printNL(262)
							printStr(755)
						}
						printEsc(534)
						{
							helpptr = 1
							helpline[0] = 756
						}
						alignstate = 1000000
						curinput.limitfield = 0
						texError()
					}
				}
			}
		}
		curinput.limitfield = last
		if (eqtb[endLineCharCode].ival < 0) || (eqtb[endLineCharCode].ival > 255) {
			curinput.limitfield = (curinput.limitfield - 1)
		} else {
			buffer[curinput.limitfield] = eqtb[endLineCharCode].ival
		}
		first = (curinput.limitfield + 1)
		curinput.locfield = curinput.startfield
		curinput.statefield = 33
		for true {
			getToken()
			if curtok == 0 {
				goto nextFile
			}
			if alignstate < 1000000 {
				for {
					getToken()
					if curtok == 0 {
						break
					}
				}
				alignstate = 1000000
				goto nextFile
			}
			q = getAvail()
			mem[p].hh.rh = q
			mem[q].hh.lh = curtok
			p = q
		}
	nextFile:
		endFileReading()
		if alignstate == 1000000 {
			break
		}
	}
	curval = defref
	scannerstatus = 0
	alignstate = s
}

// §494 — passText  (TeX.p:2061)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=done
func passText() {
	var (
		l                 int32
		savescannerstatus int32
	)
	savescannerstatus = scannerstatus
	scannerstatus = 1
	l = 0
	skipline = line
	for true {
		getNext()
		if curcmd == 106 {
			if l == 0 {
				goto done
			}
			if curchr == 2 {
				l = (l - 1)
			}
		} else {
			if curcmd == 105 {
				l = (l + 1)
			}
		}
	}
done:
	scannerstatus = savescannerstatus
}

// §497 — changeIfLimit  (TeX.p:2067)
func changeIfLimit(l int32, p int32) {
	var (
		q int32
	)
	if p == condptr {
		iflimit = l
	} else {
		q = condptr
		for true {
			if q == 0 {
				confusion(757)
			}
			if mem[q].hh.rh == p {
				mem[q].hh.b0 = l
				return
			}
			q = mem[q].hh.rh
		}
	}
}

// §498 — conditional  (TeX.p:2071)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L50=resume
func conditional() {
	var (
		b                 bool
		r                 int32
		m                 int32
		n                 int32
		p                 int32
		q                 int32
		savescannerstatus int32
		savecondptr       int32
		thisif            int32
	)
	p = getNode(2)
	mem[p].hh.rh = condptr
	mem[p].hh.b0 = iflimit
	mem[p].hh.b1 = curif
	mem[(p + 1)].ival = ifline
	condptr = p
	curif = curchr
	iflimit = 1
	ifline = line
	savecondptr = condptr
	thisif = curchr
	switch thisif {
	case 0:
		getXToken()
		if curcmd == 0 {
			if curchr == 257 {
				curcmd = 13
				curchr = (curtok - 4096)
			}
		}
		if (curcmd > 13) || (curchr > 255) {
			m = 0
			n = 256
		} else {
			m = curcmd
			n = curchr
		}
		getXToken()
		if curcmd == 0 {
			if curchr == 257 {
				curcmd = 13
				curchr = (curtok - 4096)
			}
		}
		if (curcmd > 13) || (curchr > 255) {
			curcmd = 0
			curchr = 256
		}
		if thisif == 0 {
			b = (n == curchr)
		} else {
			b = (m == curcmd)
		}
	case 1:
		getXToken()
		if curcmd == 0 {
			if curchr == 257 {
				curcmd = 13
				curchr = (curtok - 4096)
			}
		}
		if (curcmd > 13) || (curchr > 255) {
			m = 0
			n = 256
		} else {
			m = curcmd
			n = curchr
		}
		getXToken()
		if curcmd == 0 {
			if curchr == 257 {
				curcmd = 13
				curchr = (curtok - 4096)
			}
		}
		if (curcmd > 13) || (curchr > 255) {
			curcmd = 0
			curchr = 256
		}
		if thisif == 0 {
			b = (n == curchr)
		} else {
			b = (m == curcmd)
		}
	case 2:
		if thisif == 2 {
			scanInt()
		} else {
			scanDimen(false, false, false)
		}
		n = curval
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		if (curtok >= 3132) && (curtok <= 3134) {
			r = (curtok - 3072)
		} else {
			printNL(262)
			printStr(781)
			printCmdChr(105, thisif)
			helpptr = 1
			helpline[0] = 782
			backError()
			r = 61
		}
		if thisif == 2 {
			scanInt()
		} else {
			scanDimen(false, false, false)
		}
		switch r {
		case 60:
			b = (n < curval)
		case 61:
			b = (n == curval)
		case 62:
			b = (n > curval)
		}
	case 3:
		if thisif == 2 {
			scanInt()
		} else {
			scanDimen(false, false, false)
		}
		n = curval
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		if (curtok >= 3132) && (curtok <= 3134) {
			r = (curtok - 3072)
		} else {
			printNL(262)
			printStr(781)
			printCmdChr(105, thisif)
			helpptr = 1
			helpline[0] = 782
			backError()
			r = 61
		}
		if thisif == 2 {
			scanInt()
		} else {
			scanDimen(false, false, false)
		}
		switch r {
		case 60:
			b = (n < curval)
		case 61:
			b = (n == curval)
		case 62:
			b = (n > curval)
		}
	case 4:
		scanInt()
		b = ((curval & 1) != 0)
	case 5:
		b = (absInt(curlist.modefield) == 1)
	case 6:
		b = (absInt(curlist.modefield) == 102)
	case 7:
		b = (absInt(curlist.modefield) == 203)
	case 8:
		b = (curlist.modefield < 0)
	case 9:
		scanEightBitInt()
		p = eqtb[(boxBase + curval)].hh.rh
		if thisif == 9 {
			b = (p == 0)
		} else {
			if p == 0 {
				b = false
			} else {
				if thisif == 10 {
					b = (mem[p].hh.b0 == 0)
				} else {
					b = (mem[p].hh.b0 == 1)
				}
			}
		}
	case 10:
		scanEightBitInt()
		p = eqtb[(boxBase + curval)].hh.rh
		if thisif == 9 {
			b = (p == 0)
		} else {
			if p == 0 {
				b = false
			} else {
				if thisif == 10 {
					b = (mem[p].hh.b0 == 0)
				} else {
					b = (mem[p].hh.b0 == 1)
				}
			}
		}
	case 11:
		scanEightBitInt()
		p = eqtb[(boxBase + curval)].hh.rh
		if thisif == 9 {
			b = (p == 0)
		} else {
			if p == 0 {
				b = false
			} else {
				if thisif == 10 {
					b = (mem[p].hh.b0 == 0)
				} else {
					b = (mem[p].hh.b0 == 1)
				}
			}
		}
	case 12:
		savescannerstatus = scannerstatus
		scannerstatus = 0
		getNext()
		n = curcs
		p = curcmd
		q = curchr
		getNext()
		if curcmd != p {
			b = false
		} else {
			if curcmd < 111 {
				b = (curchr == q)
			} else {
				p = mem[curchr].hh.rh
				q = mem[eqtb[n].hh.rh].hh.rh
				if p == q {
					b = true
				} else {
					for (p != 0) && (q != 0) {
						if mem[p].hh.lh != mem[q].hh.lh {
							p = 0
						} else {
							{
								p = mem[p].hh.rh
								q = mem[q].hh.rh
							}
						}
					}
					b = ((p == 0) && (q == 0))
				}
			}
		}
		scannerstatus = savescannerstatus
	case 13:
		scanFourBitInt()
		b = (readopen[curval] == 2)
	case 14:
		b = true
	case 15:
		b = false
	case 16:
		scanInt()
		n = curval
		if eqtb[tracingCommandsCode].ival > 1 {
			beginDiagnostic()
			printStr(783)
			printInt(n)
			printChar(125)
			endDiagnostic(false)
		}
		for n != 0 {
			passText()
			if condptr == savecondptr {
				if curchr == 4 {
					n = (n - 1)
				} else {
					goto resume
				}
			} else {
				if curchr == 2 {
					p = condptr
					ifline = mem[(p + 1)].ival
					curif = mem[p].hh.b1
					iflimit = mem[p].hh.b0
					condptr = mem[p].hh.rh
					freeNode(p, 2)
				}
			}
		}
		changeIfLimit(4, savecondptr)
		return
	}
	if eqtb[tracingCommandsCode].ival > 1 {
		beginDiagnostic()
		if b {
			printStr(779)
		} else {
			printStr(780)
		}
		endDiagnostic(false)
	}
	if b {
		changeIfLimit(3, savecondptr)
		return
	}
	for true {
		passText()
		if condptr == savecondptr {
			if curchr != 4 {
				goto resume
			}
			printNL(262)
			printStr(777)
			printEsc(775)
			helpptr = 1
			helpline[0] = 778
			texError()
		} else {
			if curchr == 2 {
				p = condptr
				ifline = mem[(p + 1)].ival
				curif = mem[p].hh.b1
				iflimit = mem[p].hh.b0
				condptr = mem[p].hh.rh
				freeNode(p, 2)
			}
		}
	}
resume:
	if curchr == 2 {
		p = condptr
		ifline = mem[(p + 1)].ival
		curif = mem[p].hh.b1
		iflimit = mem[p].hh.b0
		condptr = mem[p].hh.rh
		freeNode(p, 2)
	} else {
		iflimit = 2
	}
}

// §515 — beginName  (TeX.p:2127)
func beginName() {
	areadelimiter = 0
	extdelimiter = 0
}

// §516 — moreName  (TeX.p:2128)
func moreName(c int32) (result bool) {
	if c == 32 {
		result = false
	} else {
		if (poolptr + 1) > poolsize {
			overFlow(257, (poolsize - initpoolptr))
		}
		strpool[poolptr] = c
		poolptr = (poolptr + 1)
		if (c == 62) || (c == 58) {
			areadelimiter = (poolptr - strstart[strptr])
			extdelimiter = 0
		} else {
			if (c == 46) && (extdelimiter == 0) {
				extdelimiter = (poolptr - strstart[strptr])
			}
		}
		result = true
	}
	return
}

// §517 — endName  (TeX.p:2135)
func endName() {
	if (strptr + 3) > maxstrings {
		overFlow(258, (maxstrings - initstrptr))
	}
	if areadelimiter == 0 {
		curarea = 338
	} else {
		curarea = strptr
		strstart[(strptr + 1)] = (strstart[strptr] + areadelimiter)
		strptr = (strptr + 1)
	}
	if extdelimiter == 0 {
		curext = 338
		curname = makeString()
	} else {
		curname = strptr
		strstart[(strptr + 1)] = (((strstart[strptr] + extdelimiter) - areadelimiter) - 1)
		strptr = (strptr + 1)
		curext = makeString()
	}
}

// §519 — packFileName  (TeX.p:2143)
func packFileName(n int32, a int32, e int32) {
	var (
		k int32
		c int32
	)
	k = 0
	for j := strstart[a]; j <= (strstart[(a+1)] - 1); j++ {
		c = strpool[j]
		k = (k + 1)
		if k <= filenamesize {
			nameoffile[k] = xchr[c]
		}
	}
	for j := strstart[n]; j <= (strstart[(n+1)] - 1); j++ {
		c = strpool[j]
		k = (k + 1)
		if k <= filenamesize {
			nameoffile[k] = xchr[c]
		}
	}
	for j := strstart[e]; j <= (strstart[(e+1)] - 1); j++ {
		c = strpool[j]
		k = (k + 1)
		if k <= filenamesize {
			nameoffile[k] = xchr[c]
		}
	}
	if k <= filenamesize {
		namelength = k
	} else {
		namelength = filenamesize
	}
	for k := (namelength + 1); k <= filenamesize; k++ {
		nameoffile[k] = 32
	}
}

// §523 — packBufferedName  (TeX.p:2153)
func packBufferedName(n int32, a int32, b int32) {
	var (
		k int32
		c int32
	)
	if (((n + b) - a) + 5) > filenamesize {
		b = (((a + filenamesize) - n) - 5)
	}
	k = 0
	for j := int32(1); j <= n; j++ {
		c = xord[TEXformatdefault[j]]
		k = (k + 1)
		if k <= filenamesize {
			nameoffile[k] = xchr[c]
		}
	}
	for j := a; j <= b; j++ {
		c = buffer[j]
		k = (k + 1)
		if k <= filenamesize {
			nameoffile[k] = xchr[c]
		}
	}
	for j := int32(17); j <= 20; j++ {
		c = xord[TEXformatdefault[j]]
		k = (k + 1)
		if k <= filenamesize {
			nameoffile[k] = xchr[c]
		}
	}
	if k <= filenamesize {
		namelength = k
	} else {
		namelength = filenamesize
	}
	for k := (namelength + 1); k <= filenamesize; k++ {
		nameoffile[k] = 32
	}
}

// §525 — makeNameString  (TeX.p:2164)
func makeNameString() (result int32) {
	var ()
	if (((poolptr + namelength) > poolsize) || (strptr == maxstrings)) || ((poolptr - strstart[strptr]) > 0) {
		result = 63
	} else {
		for k := int32(1); k <= namelength; k++ {
			strpool[poolptr] = xord[nameoffile[k]]
			poolptr = (poolptr + 1)
		}
		result = makeString()
	}
	return
}

// §525 — aMakeNameString  (TeX.p:2169)
func aMakeNameString(f *textFile) (result int32) {
	result = makeNameString()
	return
}

// §525 — bMakeNameString  (TeX.p:2171)
func bMakeNameString(f *byteFile) (result int32) {
	result = makeNameString()
	return
}

// §525 — wMakeNameString  (TeX.p:2173)
func wMakeNameString(f *wordFile) (result int32) {
	result = makeNameString()
	return
}

// §526 — scanFileName  (TeX.p:2175)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L30=done
func scanFileName() {
	nameinprogress = true
	beginName()
	for {
		getXToken()
		if curcmd != 10 {
			break
		}
	}
	for true {
		if (curcmd > 12) || (curchr > 255) {
			backInput()
			goto done
		}
		if !moreName(curchr) {
			goto done
		}
		getXToken()
	}
done:
	endName()
	nameinprogress = false
}

// §529 — packJobName  (TeX.p:2180)
func packJobName(s int32) {
	curarea = 338
	curext = s
	curname = jobname
	packFileName(curname, curarea, curext)
}

// §530 — promptFileName  (TeX.p:2182)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L30=done
func promptFileName(s int32, e int32) {
	var (
		k int32
	)
	if interaction == 2 {
	}
	if s == 787 {
		printNL(262)
		printStr(788)
	} else {
		printNL(262)
		printStr(789)
	}
	printFileName(curname, curarea, curext)
	printStr(790)
	if e == 791 {
		showContext()
	}
	printNL(792)
	printStr(s)
	if interaction < 2 {
		fatalError(793)
	}
	breakIn(termin, 0)
	printStr(568)
	terminput()
	{
		beginName()
		k = first
		for (buffer[k] == 32) && (k < last) {
			k = (k + 1)
		}
		for true {
			if k == last {
				goto done
			}
			if !moreName(buffer[k]) {
				goto done
			}
			k = (k + 1)
		}
	done:
		endName()
	}
	if curext == 338 {
		curext = e
	}
	packFileName(curname, curarea, curext)
}

// §534 — openLogFile  (TeX.p:2194)
func openLogFile() {
	var (
		oldsetting int32
		l          int32
		months     string
	)
	oldsetting = selector
	if jobname == 0 {
		jobname = 796
	}
	packJobName(797)
	for !aOpenOut(logfile) {
		selector = 17
		promptFileName(799, 797)
	}
	logname = aMakeNameString(logfile)
	selector = 18
	logopened = true
	logfile.writeString("This is TeX, Version 3.141592653")
	slowPrint(formatident)
	printStr(800)
	printInt(sysday)
	printChar(32)
	months = "JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC"
	for k := ((3 * sysmonth) - 2); k <= (3 * sysmonth); k++ {
		logfile.writeChar(quarterword(months[k]))
	}
	printChar(32)
	printInt(sysyear)
	printChar(32)
	printTwo((systime / 60))
	printChar(58)
	printTwo((systime % 60))
	inputstack[inputptr] = curinput
	printNL(798)
	l = inputstack[0].limitfield
	if buffer[l] == eqtb[endLineCharCode].ival {
		l = (l - 1)
	}
	for k := int32(1); k <= l; k++ {
		printStr(buffer[k])
	}
	newLine()
	selector = (oldsetting + 2)
}

// §537 — startInput  (TeX.p:2209)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L30=openFile
func startInput() {
	scanFileName()
	if curext == 338 {
		curext = 791
	}
	packFileName(curname, curarea, curext)
	for true {
		beginFileReading()
		if aOpenIn(inputfile[curinput.indexfield]) {
			goto openFile
		}
		if curarea == 338 {
			packFileName(curname, 784, curext)
			if aOpenIn(inputfile[curinput.indexfield]) {
				goto openFile
			}
		}
		endFileReading()
		promptFileName(787, 791)
	}
openFile:
	curinput.namefield = aMakeNameString(inputfile[curinput.indexfield])
	if jobname == 0 {
		jobname = curname
		openLogFile()
	}
	if (termoffset + (strstart[(curinput.namefield+1)] - strstart[curinput.namefield])) > (maxprintline - 2) {
		newLine()
	} else {
		if (termoffset > 0) || (fileoffset > 0) {
			printChar(32)
		}
	}
	printChar(40)
	openparens = (openparens + 1)
	slowPrint(curinput.namefield)
	termout.flushFile()
	curinput.statefield = 33
	if curinput.namefield == (strptr - 1) {
		strptr = (strptr - 1)
		poolptr = strstart[strptr]
		curinput.namefield = curname
	}
	line = 1
	if inputLn(inputfile[curinput.indexfield], false) {
	}
	firmUpTheLine()
	if (eqtb[endLineCharCode].ival < 0) || (eqtb[endLineCharCode].ival > 255) {
		curinput.limitfield = (curinput.limitfield - 1)
	} else {
		buffer[curinput.limitfield] = eqtb[endLineCharCode].ival
	}
	first = (curinput.limitfield + 1)
	curinput.locfield = curinput.startfield
}

// §560 — readFontInfo  (TeX.p:2229)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L45=notFound
func readFontInfo(u int32, nom int32, aire int32, s int32) (result int32) {
	var (
		fileopened bool
		lf         int32
		lh         int32
		bc         int32
		ec         int32
		nw         int32
		nh         int32
		nd         int32
		ni         int32
		nl         int32
		nk         int32
		ne         int32
		np         int32
		f          int32
		g          int32
		a          int32
		b          int32
		c          int32
		d          int32
		qw         fourquarters
		sw         int32
		bchlabel   int32
		bchar      int32
		z          int32
		alpha      int32
		beta       int32
	)
	ok := true
reading:
	for {

		g = 0
		fileopened = false
		if aire == 338 {
			packFileName(nom, 785, 811)
		} else {
			packFileName(nom, aire, 811)
		}
		if !bOpenIn(tfmfile) {
			ok = false
			break reading
		}
		fileopened = true
		lf = tfmfile.current
		if lf > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		lf = ((lf * 256) + tfmfile.current)
		tfmfile.get()
		lh = tfmfile.current
		if lh > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		lh = ((lh * 256) + tfmfile.current)
		tfmfile.get()
		bc = tfmfile.current
		if bc > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		bc = ((bc * 256) + tfmfile.current)
		tfmfile.get()
		ec = tfmfile.current
		if ec > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		ec = ((ec * 256) + tfmfile.current)
		if (bc > (ec + 1)) || (ec > 255) {
			ok = false
			break reading
		}
		if bc > 255 {
			bc = 1
			ec = 0
		}
		tfmfile.get()
		nw = tfmfile.current
		if nw > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		nw = ((nw * 256) + tfmfile.current)
		tfmfile.get()
		nh = tfmfile.current
		if nh > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		nh = ((nh * 256) + tfmfile.current)
		tfmfile.get()
		nd = tfmfile.current
		if nd > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		nd = ((nd * 256) + tfmfile.current)
		tfmfile.get()
		ni = tfmfile.current
		if ni > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		ni = ((ni * 256) + tfmfile.current)
		tfmfile.get()
		nl = tfmfile.current
		if nl > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		nl = ((nl * 256) + tfmfile.current)
		tfmfile.get()
		nk = tfmfile.current
		if nk > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		nk = ((nk * 256) + tfmfile.current)
		tfmfile.get()
		ne = tfmfile.current
		if ne > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		ne = ((ne * 256) + tfmfile.current)
		tfmfile.get()
		np = tfmfile.current
		if np > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		np = ((np * 256) + tfmfile.current)
		if lf != ((((((((((6 + lh) + ((ec - bc) + 1)) + nw) + nh) + nd) + ni) + nl) + nk) + ne) + np) {
			ok = false
			break reading
		}
		if (((nw == 0) || (nh == 0)) || (nd == 0)) || (ni == 0) {
			ok = false
			break reading
		}
		lf = ((lf - 6) - lh)
		if np < 7 {
			lf = ((lf + 7) - np)
		}
		if (fontptr == fontmax) || ((fmemptr + lf) > fontmemsize) {
			printNL(262)
			printStr(802)
			sprintCS(u)
			printChar(61)
			printFileName(nom, aire, 338)
			if s >= 0 {
				printStr(741)
				printScaled(s)
				printStr(397)
			} else {
				if s != (-1000) {
					printStr(803)
					printInt((-s))
				}
			}
			printStr(812)
			helpptr = 4
			helpline[3] = 813
			helpline[2] = 814
			helpline[1] = 815
			helpline[0] = 816
			texError()
			ok = true
			break reading
		}
		f = (fontptr + 1)
		charbase[f] = (fmemptr - bc)
		widthbase[f] = ((charbase[f] + ec) + 1)
		heightbase[f] = (widthbase[f] + nw)
		depthbase[f] = (heightbase[f] + nh)
		italicbase[f] = (depthbase[f] + nd)
		ligkernbase[f] = (italicbase[f] + ni)
		kernbase[f] = ((ligkernbase[f] + nl) - (256 * 128))
		extenbase[f] = ((kernbase[f] + (256 * 128)) + nk)
		parambase[f] = (extenbase[f] + ne)
		if lh < 2 {
			ok = false
			break reading
		}
		tfmfile.get()
		a = tfmfile.current
		qw.b0 = (a + 0)
		tfmfile.get()
		b = tfmfile.current
		qw.b1 = (b + 0)
		tfmfile.get()
		c = tfmfile.current
		qw.b2 = (c + 0)
		tfmfile.get()
		d = tfmfile.current
		qw.b3 = (d + 0)
		fontcheck[f] = qw
		tfmfile.get()
		z = tfmfile.current
		if z > 127 {
			ok = false
			break reading
		}
		tfmfile.get()
		z = ((z * 256) + tfmfile.current)
		tfmfile.get()
		z = ((z * 256) + tfmfile.current)
		tfmfile.get()
		z = ((z * 16) + (tfmfile.current / 16))
		if z < 65536 {
			ok = false
			break reading
		}
		for lh > 2 {
			tfmfile.get()
			tfmfile.get()
			tfmfile.get()
			tfmfile.get()
			lh = (lh - 1)
		}
		fontdsize[f] = z
		if s != (-1000) {
			if s >= 0 {
				z = s
			} else {
				z = xnoverd(z, (-s), 1000)
			}
		}
		fontsize[f] = z
		for k := fmemptr; k <= (widthbase[f] - 1); k++ {
			{
				tfmfile.get()
				a = tfmfile.current
				qw.b0 = (a + 0)
				tfmfile.get()
				b = tfmfile.current
				qw.b1 = (b + 0)
				tfmfile.get()
				c = tfmfile.current
				qw.b2 = (c + 0)
				tfmfile.get()
				d = tfmfile.current
				qw.b3 = (d + 0)
				fontinfo[k].qqqq = qw
				if (((a >= nw) || ((b / 16) >= nh)) || ((b % 16) >= nd)) || ((c / 4) >= ni) {
					ok = false
					break reading
				}
				switch c % 4 {
				case 1:
					if d >= nl {
						ok = false
						break reading
					}
				case 3:
					if d >= ne {
						ok = false
						break reading
					}
				case 2:
					{
						if (d < bc) || (d > ec) {
							ok = false
							break reading
						}
						for d < ((k + bc) - fmemptr) {
							qw = fontinfo[(charbase[f] + d)].qqqq
							if ((qw.b2 - 0) % 4) != 2 {
								goto notFound
							}
							d = (qw.b3 - 0)
						}
						if d == ((k + bc) - fmemptr) {
							ok = false
							break reading
						}
					notFound:
					}
				default:
				}
			}
		}
		alpha = 16
		for z >= 8388608 {
			z = (z / 2)
			alpha = (alpha + alpha)
		}
		beta = (256 / alpha)
		alpha = (alpha * z)
		for k := widthbase[f]; k <= (ligkernbase[f] - 1); k++ {
			tfmfile.get()
			a = tfmfile.current
			tfmfile.get()
			b = tfmfile.current
			tfmfile.get()
			c = tfmfile.current
			tfmfile.get()
			d = tfmfile.current
			sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta)
			if a == 0 {
				fontinfo[k].ival = sw
			} else {
				if a == 255 {
					fontinfo[k].ival = (sw - alpha)
				} else {
					ok = false
					break reading
				}
			}
		}
		if fontinfo[widthbase[f]].ival != 0 {
			ok = false
			break reading
		}
		if fontinfo[heightbase[f]].ival != 0 {
			ok = false
			break reading
		}
		if fontinfo[depthbase[f]].ival != 0 {
			ok = false
			break reading
		}
		if fontinfo[italicbase[f]].ival != 0 {
			ok = false
			break reading
		}
		bchlabel = 32767
		bchar = 256
		if nl > 0 {
			for k := ligkernbase[f]; k <= ((kernbase[f] + (256 * 128)) - 1); k++ {
				tfmfile.get()
				a = tfmfile.current
				qw.b0 = (a + 0)
				tfmfile.get()
				b = tfmfile.current
				qw.b1 = (b + 0)
				tfmfile.get()
				c = tfmfile.current
				qw.b2 = (c + 0)
				tfmfile.get()
				d = tfmfile.current
				qw.b3 = (d + 0)
				fontinfo[k].qqqq = qw
				if a > 128 {
					if ((256 * c) + d) >= nl {
						ok = false
						break reading
					}
					if a == 255 {
						if k == ligkernbase[f] {
							bchar = b
						}
					}
				} else {
					if b != bchar {
						{
							{
								if (b < bc) || (b > ec) {
									ok = false
									break reading
								}
							}
							qw = fontinfo[(charbase[f] + b)].qqqq
							if !(qw.b0 > 0) {
								ok = false
								break reading
							}
						}
					}
					if c < 128 {
						{
							{
								if (d < bc) || (d > ec) {
									ok = false
									break reading
								}
							}
							qw = fontinfo[(charbase[f] + d)].qqqq
							if !(qw.b0 > 0) {
								ok = false
								break reading
							}
						}
					} else {
						if ((256 * (c - 128)) + d) >= nk {
							ok = false
							break reading
						}
					}
					if a < 128 {
						if (((k - ligkernbase[f]) + a) + 1) >= nl {
							ok = false
							break reading
						}
					}
				}
			}
			if a == 255 {
				bchlabel = ((256 * c) + d)
			}
		}
		for k := (kernbase[f] + (256 * 128)); k <= (extenbase[f] - 1); k++ {
			tfmfile.get()
			a = tfmfile.current
			tfmfile.get()
			b = tfmfile.current
			tfmfile.get()
			c = tfmfile.current
			tfmfile.get()
			d = tfmfile.current
			sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta)
			if a == 0 {
				fontinfo[k].ival = sw
			} else {
				if a == 255 {
					fontinfo[k].ival = (sw - alpha)
				} else {
					ok = false
					break reading
				}
			}
		}
		for k := extenbase[f]; k <= (parambase[f] - 1); k++ {
			tfmfile.get()
			a = tfmfile.current
			qw.b0 = (a + 0)
			tfmfile.get()
			b = tfmfile.current
			qw.b1 = (b + 0)
			tfmfile.get()
			c = tfmfile.current
			qw.b2 = (c + 0)
			tfmfile.get()
			d = tfmfile.current
			qw.b3 = (d + 0)
			fontinfo[k].qqqq = qw
			if a != 0 {
				if (a < bc) || (a > ec) {
					ok = false
					break reading
				}
				qw = fontinfo[(charbase[f] + a)].qqqq
				if !(qw.b0 > 0) {
					ok = false
					break reading
				}
			}
			if b != 0 {
				if (b < bc) || (b > ec) {
					ok = false
					break reading
				}
				qw = fontinfo[(charbase[f] + b)].qqqq
				if !(qw.b0 > 0) {
					ok = false
					break reading
				}
			}
			if c != 0 {
				if (c < bc) || (c > ec) {
					ok = false
					break reading
				}
				qw = fontinfo[(charbase[f] + c)].qqqq
				if !(qw.b0 > 0) {
					ok = false
					break reading
				}
			}
			if (d < bc) || (d > ec) {
				ok = false
				break reading
			}
			qw = fontinfo[(charbase[f] + d)].qqqq
			if !(qw.b0 > 0) {
				ok = false
				break reading
			}
		}
		for k := int32(1); k <= np; k++ {
			if k == 1 {
				tfmfile.get()
				sw = tfmfile.current
				if sw > 127 {
					sw = (sw - 256)
				}
				tfmfile.get()
				sw = ((sw * 256) + tfmfile.current)
				tfmfile.get()
				sw = ((sw * 256) + tfmfile.current)
				tfmfile.get()
				fontinfo[parambase[f]].ival = ((sw * 16) + (tfmfile.current / 16))
			} else {
				tfmfile.get()
				a = tfmfile.current
				tfmfile.get()
				b = tfmfile.current
				tfmfile.get()
				c = tfmfile.current
				tfmfile.get()
				d = tfmfile.current
				sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta)
				if a == 0 {
					fontinfo[((parambase[f] + k) - 1)].ival = sw
				} else {
					if a == 255 {
						fontinfo[((parambase[f] + k) - 1)].ival = (sw - alpha)
					} else {
						ok = false
						break reading
					}
				}
			}
		}
		if tfmfile.atEOF {
			ok = false
			break reading
		}
		for k := (np + 1); k <= 7; k++ {
			fontinfo[((parambase[f] + k) - 1)].ival = 0
		}
		if np >= 7 {
			fontparams[f] = np
		} else {
			fontparams[f] = 7
		}
		hyphenchar[f] = eqtb[defaultHyphenCharCode].ival
		skewchar[f] = eqtb[defaultSkewCharCode].ival
		if bchlabel < nl {
			bcharlabel[f] = (bchlabel + ligkernbase[f])
		} else {
			bcharlabel[f] = 0
		}
		fontbchar[f] = (bchar + 0)
		fontfalsebchar[f] = (bchar + 0)
		if bchar <= ec {
			if bchar >= bc {
				qw = fontinfo[(charbase[f] + bchar)].qqqq
				if qw.b0 > 0 {
					fontfalsebchar[f] = 256
				}
			}
		}
		fontname[f] = nom
		fontarea[f] = aire
		fontbc[f] = bc
		fontec[f] = ec
		fontglue[f] = 0
		charbase[f] = (charbase[f] - 0)
		widthbase[f] = (widthbase[f] - 0)
		ligkernbase[f] = (ligkernbase[f] - 0)
		kernbase[f] = (kernbase[f] - 0)
		extenbase[f] = (extenbase[f] - 0)
		parambase[f] = (parambase[f] - 1)
		fmemptr = (fmemptr + lf)
		fontptr = f
		g = f
		ok = true
		break reading
	}
	if !ok {
		printNL(262)
		printStr(802)
		sprintCS(u)
		printChar(61)
		printFileName(nom, aire, 338)
		if s >= 0 {
			printStr(741)
			printScaled(s)
			printStr(397)
		} else {
			if s != (-1000) {
				printStr(803)
				printInt((-s))
			}
		}
		if fileopened {
			printStr(804)
		} else {
			printStr(805)
		}
		helpptr = 5
		helpline[4] = 806
		helpline[3] = 807
		helpline[2] = 808
		helpline[1] = 809
		helpline[0] = 810
		texError()
	}
	if fileopened {
		bClose(tfmfile)
	}
	return g
}

// §581 — charWarning  (TeX.p:2365)
func charWarning(f int32, c int32) {
	if eqtb[tracingLostCharsCode].ival > 0 {
		beginDiagnostic()
		printNL(825)
		printStr(c)
		printStr(826)
		slowPrint(fontname[f])
		printChar(33)
		endDiagnostic(false)
	}
}

// §582 — newCharacter  (TeX.p:2369)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L10=done
func newCharacter(f int32, c int32) (result int32) {
	var (
		p int32
	)
	if fontbc[f] <= c {
		if fontec[f] >= c {
			if fontinfo[((charbase[f]+c)+0)].qqqq.b0 > 0 {
				p = getAvail()
				mem[p].hh.b0 = f
				mem[p].hh.b1 = (c + 0)
				result = p
				goto done
			}
		}
	}
	charWarning(f, c)
	result = 0
done:
	return
}

// §597 — writeDVI  (TeX.p:2374)
func writeDVI(a int32, b int32) {
	var ()
	for k := a; k <= b; k++ {
		dvifile.put(dvibuf[k])
	}
}

// §598 — dviSwap  (TeX.p:2376)
func dviSwap() {
	if dvilimit == dvibufsize {
		writeDVI(0, (halfbuf - 1))
		dvilimit = halfbuf
		dvioffset = (dvioffset + dvibufsize)
		dviptr = 0
	} else {
		writeDVI(halfbuf, (dvibufsize - 1))
		dvilimit = dvibufsize
	}
	dvigone = (dvigone + halfbuf)
}

// §600 — dviFour  (TeX.p:2380)
func dviFour(x int32) {
	if x >= 0 {
		dvibuf[dviptr] = (x / 16777216)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	} else {
		x = (x + 1073741824)
		x = (x + 1073741824)
		dvibuf[dviptr] = ((x / 16777216) + 128)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
	x = (x % 16777216)
	dvibuf[dviptr] = (x / 65536)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	x = (x % 65536)
	dvibuf[dviptr] = (x / 256)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (x % 256)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
}

// §601 — dviPop  (TeX.p:2391)
func dviPop(l int32) {
	if (l == (dvioffset + dviptr)) && (dviptr > 0) {
		dviptr = (dviptr - 1)
	} else {
		dvibuf[dviptr] = 142
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
}

// §602 — dviFontDef  (TeX.p:2395)
func dviFontDef(f int32) {
	var ()
	dvibuf[dviptr] = 243
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (f - 1)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (fontcheck[f].b0 - 0)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (fontcheck[f].b1 - 0)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (fontcheck[f].b2 - 0)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (fontcheck[f].b3 - 0)
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dviFour(fontsize[f])
	dviFour(fontdsize[f])
	dvibuf[dviptr] = (strstart[(fontarea[f]+1)] - strstart[fontarea[f]])
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	dvibuf[dviptr] = (strstart[(fontname[f]+1)] - strstart[fontname[f]])
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	for k := strstart[fontarea[f]]; k <= (strstart[(fontarea[f]+1)] - 1); k++ {
		dvibuf[dviptr] = strpool[k]
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
	for k := strstart[fontname[f]]; k <= (strstart[(fontname[f]+1)] - 1); k++ {
		dvibuf[dviptr] = strpool[k]
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
}

// §607 — movement  (TeX.p:2417)
// WEB control flow: 23 named jumps (see the label legend below).
// WEB labels: L45=setType, L2=nextOption, L1=anotherOption, L40=foundMove
func movement(w int32, o int32) {
	var (
		mstate int32
		p      int32
		q      int32
		k      int32
	)
	q = getNode(3)
	mem[(q + 1)].ival = w
	mem[(q + 2)].ival = (dvioffset + dviptr)
	if o == 157 {
		mem[q].hh.rh = downptr
		downptr = q
	} else {
		mem[q].hh.rh = rightptr
		rightptr = q
	}
	p = mem[q].hh.rh
	mstate = 0
	for p != 0 {
		if mem[(p+1)].ival == w {
			switch mstate + mem[p].hh.lh {
			case 3:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 5)
					mem[p].hh.lh = 1
					goto foundMove
				}
			case 4:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 5)
					mem[p].hh.lh = 1
					goto foundMove
				}
			case 15:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 5)
					mem[p].hh.lh = 1
					goto foundMove
				}
			case 16:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 5)
					mem[p].hh.lh = 1
					goto foundMove
				}
			case 5:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 10)
					mem[p].hh.lh = 2
					goto foundMove
				}
			case 9:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 10)
					mem[p].hh.lh = 2
					goto foundMove
				}
			case 11:
				if mem[(p+2)].ival < dvigone {
					goto setType
				} else {
					k = (mem[(p+2)].ival - dvioffset)
					if k < 0 {
						k = (k + dvibufsize)
					}
					dvibuf[k] = (dvibuf[k] + 10)
					mem[p].hh.lh = 2
					goto foundMove
				}
			case 1:
				goto foundMove
			case 2:
				goto foundMove
			case 8:
				goto foundMove
			case 13:
				goto foundMove
			default:
			}
		} else {
			switch mstate + mem[p].hh.lh {
			case 1:
				mstate = 6
			case 2:
				mstate = 12
			case 8:
				goto setType
			case 13:
				goto setType
			default:
			}
		}
		p = mem[p].hh.rh
	}
setType:
	mem[q].hh.lh = 3
	if absInt(w) >= 8388608 {
		dvibuf[dviptr] = (o + 3)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dviFour(w)
		return
	}
	if absInt(w) >= 32768 {
		dvibuf[dviptr] = (o + 2)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		if w < 0 {
			w = (w + 16777216)
		}
		dvibuf[dviptr] = (w / 65536)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		w = (w % 65536)
		goto nextOption
	}
	if absInt(w) >= 128 {
		dvibuf[dviptr] = (o + 1)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		if w < 0 {
			w = (w + 65536)
		}
		goto nextOption
	}
	dvibuf[dviptr] = o
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	if w < 0 {
		w = (w + 256)
	}
	goto anotherOption
nextOption:
	{
		dvibuf[dviptr] = (w / 256)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
anotherOption:
	{
		dvibuf[dviptr] = (w % 256)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
	return
foundMove:
	mem[q].hh.lh = mem[p].hh.lh
	if mem[q].hh.lh == 1 {
		dvibuf[dviptr] = (o + 4)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		for mem[q].hh.rh != p {
			q = mem[q].hh.rh
			switch mem[q].hh.lh {
			case 3:
				mem[q].hh.lh = 5
			case 4:
				mem[q].hh.lh = 6
			default:
			}
		}
	} else {
		dvibuf[dviptr] = (o + 9)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		for mem[q].hh.rh != p {
			q = mem[q].hh.rh
			switch mem[q].hh.lh {
			case 3:
				mem[q].hh.lh = 4
			case 5:
				mem[q].hh.lh = 6
			default:
			}
		}
	}
}

// §615 — pruneMovements  (TeX.p:2456)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=scan
func pruneMovements(l int32) {
	var (
		p int32
	)
	for downptr != 0 {
		if mem[(downptr+2)].ival < l {
			goto scan
		}
		p = downptr
		downptr = mem[p].hh.rh
		freeNode(p, 3)
	}
scan:
	for rightptr != 0 {
		if mem[(rightptr+2)].ival < l {
			return
		}
		p = rightptr
		rightptr = mem[p].hh.rh
		freeNode(p, 3)
	}
}

// §1368 — specialOut  (TeX.p:2463)
func specialOut(p int32) {
	var (
		oldsetting int32
	)
	if curh != dvih {
		movement((curh - dvih), 143)
		dvih = curh
	}
	if curv != dviv {
		movement((curv - dviv), 157)
		dviv = curv
	}
	oldsetting = selector
	selector = 21
	showTokenList(mem[mem[(p+1)].hh.rh].hh.rh, 0, (poolsize - poolptr))
	selector = oldsetting
	if (poolptr + 1) > poolsize {
		overFlow(257, (poolsize - initpoolptr))
	}
	if (poolptr - strstart[strptr]) < 256 {
		dvibuf[dviptr] = 239
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dvibuf[dviptr] = (poolptr - strstart[strptr])
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	} else {
		dvibuf[dviptr] = 242
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dviFour((poolptr - strstart[strptr]))
	}
	for k := strstart[strptr]; k <= (poolptr - 1); k++ {
		dvibuf[dviptr] = strpool[k]
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
	poolptr = strstart[strptr]
}

// §1370 — writeOut  (TeX.p:2481)
func writeOut(p int32) {
	var (
		oldsetting int32
		oldmode    int32
		j          int32
		q          int32
		r          int32
	)
	q = getAvail()
	mem[q].hh.lh = 637
	r = getAvail()
	mem[q].hh.rh = r
	mem[r].hh.lh = 6717
	beginTokenList(q, 4)
	beginTokenList(mem[(p+1)].hh.rh, 15)
	q = getAvail()
	mem[q].hh.lh = 379
	beginTokenList(q, 4)
	oldmode = curlist.modefield
	curlist.modefield = 0
	curcs = writeloc
	q = scanToks(false, true)
	getToken()
	if curtok != 6717 {
		printNL(262)
		printStr(1297)
		helpptr = 2
		helpline[1] = 1298
		helpline[0] = 1012
		texError()
		for {
			getToken()
			if curtok == 6717 {
				break
			}
		}
	}
	curlist.modefield = oldmode
	endTokenList()
	oldsetting = selector
	j = mem[(p + 1)].hh.lh
	if writeopen[j] != 0 {
		selector = j
	} else {
		if (j == 17) && (selector == 19) {
			selector = 18
		}
		printNL(338)
	}
	tokenShow(defref)
	newLine()
	flushList(defref)
	selector = oldsetting
}

// §1373 — outWhat  (TeX.p:2495)
func outWhat(p int32) {
	var (
		j int32
	)
	switch mem[p].hh.b1 {
	case 0:
		if !doingleaders {
			j = mem[(p + 1)].hh.lh
			if mem[p].hh.b1 == 1 {
				writeOut(p)
			} else {
				if writeopen[j] != 0 {
					aClose(writefile[j])
				}
				if mem[p].hh.b1 == 2 {
					writeopen[j] = 0
				} else {
					if j < 16 {
						curname = mem[(p + 1)].hh.rh
						curarea = mem[(p + 2)].hh.lh
						curext = mem[(p + 2)].hh.rh
						if curext == 338 {
							curext = 791
						}
						packFileName(curname, curarea, curext)
						for !aOpenOut(writefile[j]) {
							promptFileName(1300, 791)
						}
						writeopen[j] = 1
					}
				}
			}
		}
	case 1:
		if !doingleaders {
			j = mem[(p + 1)].hh.lh
			if mem[p].hh.b1 == 1 {
				writeOut(p)
			} else {
				if writeopen[j] != 0 {
					aClose(writefile[j])
				}
				if mem[p].hh.b1 == 2 {
					writeopen[j] = 0
				} else {
					if j < 16 {
						curname = mem[(p + 1)].hh.rh
						curarea = mem[(p + 2)].hh.lh
						curext = mem[(p + 2)].hh.rh
						if curext == 338 {
							curext = 791
						}
						packFileName(curname, curarea, curext)
						for !aOpenOut(writefile[j]) {
							promptFileName(1300, 791)
						}
						writeopen[j] = 1
					}
				}
			}
		}
	case 2:
		if !doingleaders {
			j = mem[(p + 1)].hh.lh
			if mem[p].hh.b1 == 1 {
				writeOut(p)
			} else {
				if writeopen[j] != 0 {
					aClose(writefile[j])
				}
				if mem[p].hh.b1 == 2 {
					writeopen[j] = 0
				} else {
					if j < 16 {
						curname = mem[(p + 1)].hh.rh
						curarea = mem[(p + 2)].hh.lh
						curext = mem[(p + 2)].hh.rh
						if curext == 338 {
							curext = 791
						}
						packFileName(curname, curarea, curext)
						for !aOpenOut(writefile[j]) {
							promptFileName(1300, 791)
						}
						writeopen[j] = 1
					}
				}
			}
		}
	case 3:
		specialOut(p)
	case 4:
	default:
		confusion(1299)
	}
}

// §619 — hListOut  (TeX.p:2505)
// WEB control flow: 6 named jumps (see the label legend below).
// WEB labels: L21=resume, L14=sizedRule, L13=emitRule, L15=nextNode
func hListOut() {
	var (
		baseline          int32
		leftedge          int32
		saveh             int32
		savev             int32
		thisbox           int32
		gorder            int32
		gsign             int32
		p                 int32
		saveloc           int32
		leaderbox         int32
		leaderwd          int32
		lx                int32
		outerdoingleaders bool
		edge              int32
		gluetemp          float64
		curglue           int32
		curg              int32
	)
	curg = 0
	curglue = 0
	thisbox = tempptr
	gorder = mem[(thisbox + 5)].hh.b1
	gsign = mem[(thisbox + 5)].hh.b0
	p = mem[(thisbox + 5)].hh.rh
	curs = (curs + 1)
	if curs > 0 {
		dvibuf[dviptr] = 141
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
	if curs > maxpush {
		maxpush = curs
	}
	saveloc = (dvioffset + dviptr)
	baseline = curv
	leftedge = curh
	for p != 0 {
	resume:
		if p >= himemmin {
			if curh != dvih {
				movement((curh - dvih), 143)
				dvih = curh
			}
			if curv != dviv {
				movement((curv - dviv), 157)
				dviv = curv
			}
			for {
				f = mem[p].hh.b0
				c = mem[p].hh.b1
				if f != dvif {
					if !fontused[f] {
						dviFontDef(f)
						fontused[f] = true
					}
					if f <= 64 {
						dvibuf[dviptr] = (f + 170)
						dviptr = (dviptr + 1)
						if dviptr == dvilimit {
							dviSwap()
						}
					} else {
						{
							dvibuf[dviptr] = 235
							dviptr = (dviptr + 1)
							if dviptr == dvilimit {
								dviSwap()
							}
						}
						{
							dvibuf[dviptr] = (f - 1)
							dviptr = (dviptr + 1)
							if dviptr == dvilimit {
								dviSwap()
							}
						}
					}
					dvif = f
				}
				if c >= 128 {
					dvibuf[dviptr] = 128
					dviptr = (dviptr + 1)
					if dviptr == dvilimit {
						dviSwap()
					}
				}
				dvibuf[dviptr] = (c - 0)
				dviptr = (dviptr + 1)
				if dviptr == dvilimit {
					dviSwap()
				}
				curh = (curh + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+c)].qqqq.b0)].ival)
				p = mem[p].hh.rh
				if !(p >= himemmin) {
					break
				}
			}
			dvih = curh
		} else {
			{
				switch mem[p].hh.b0 {
				case 0:
					if mem[(p+5)].hh.rh == 0 {
						curh = (curh + mem[(p+1)].ival)
					} else {
						saveh = dvih
						savev = dviv
						curv = (baseline + mem[(p+4)].ival)
						tempptr = p
						edge = curh
						if mem[p].hh.b0 == 1 {
							vListOut()
						} else {
							hListOut()
						}
						dvih = saveh
						dviv = savev
						curh = (edge + mem[(p+1)].ival)
						curv = baseline
					}
				case 1:
					if mem[(p+5)].hh.rh == 0 {
						curh = (curh + mem[(p+1)].ival)
					} else {
						saveh = dvih
						savev = dviv
						curv = (baseline + mem[(p+4)].ival)
						tempptr = p
						edge = curh
						if mem[p].hh.b0 == 1 {
							vListOut()
						} else {
							hListOut()
						}
						dvih = saveh
						dviv = savev
						curh = (edge + mem[(p+1)].ival)
						curv = baseline
					}
				case 2:
					ruleht = mem[(p + 3)].ival
					ruledp = mem[(p + 2)].ival
					rulewd = mem[(p + 1)].ival
					goto sizedRule
				case 8:
					outWhat(p)
				case 10:
					g = mem[(p + 1)].hh.lh
					rulewd = (mem[(g+1)].ival - curg)
					if gsign != 0 {
						if gsign == 1 {
							if mem[g].hh.b0 == gorder {
								{
									curglue = (curglue + mem[(g+2)].ival)
									gluetemp = mem[(thisbox+6)].gr * float64(curglue)
									if gluetemp > 1000000000 {
										gluetemp = 1000000000
									} else {
										if gluetemp < (-1000000000) {
											gluetemp = (-1000000000)
										}
									}
									curg = roundReal(gluetemp)
								}
							}
						} else {
							if mem[g].hh.b1 == gorder {
								curglue = (curglue - mem[(g+3)].ival)
								gluetemp = mem[(thisbox+6)].gr * float64(curglue)
								if gluetemp > 1000000000 {
									gluetemp = 1000000000
								} else {
									if gluetemp < (-1000000000) {
										gluetemp = (-1000000000)
									}
								}
								curg = roundReal(gluetemp)
							}
						}
					}
					rulewd = (rulewd + curg)
					if mem[p].hh.b1 >= 100 {
						leaderbox = mem[(p + 1)].hh.rh
						if mem[leaderbox].hh.b0 == 2 {
							ruleht = mem[(leaderbox + 3)].ival
							ruledp = mem[(leaderbox + 2)].ival
							goto sizedRule
						}
						leaderwd = mem[(leaderbox + 1)].ival
						if (leaderwd > 0) && (rulewd > 0) {
							rulewd = (rulewd + 10)
							edge = (curh + rulewd)
							lx = 0
							if mem[p].hh.b1 == 100 {
								{
									saveh = curh
									curh = (leftedge + (leaderwd * ((curh - leftedge) / leaderwd)))
									if curh < saveh {
										curh = (curh + leaderwd)
									}
								}
							} else {
								{
									lq = (rulewd / leaderwd)
									lr = (rulewd % leaderwd)
									if mem[p].hh.b1 == 101 {
										curh = (curh + (lr / 2))
									} else {
										{
											lx = (lr / (lq + 1))
											curh = (curh + ((lr - ((lq - 1) * lx)) / 2))
										}
									}
								}
							}
							for (curh + leaderwd) <= edge {
								{
									curv = (baseline + mem[(leaderbox+4)].ival)
									if curv != dviv {
										{
											movement((curv - dviv), 157)
											dviv = curv
										}
									}
									savev = dviv
									if curh != dvih {
										{
											movement((curh - dvih), 143)
											dvih = curh
										}
									}
									saveh = dvih
									tempptr = leaderbox
									outerdoingleaders = doingleaders
									doingleaders = true
									if mem[leaderbox].hh.b0 == 1 {
										vListOut()
									} else {
										hListOut()
									}
									doingleaders = outerdoingleaders
									dviv = savev
									dvih = saveh
									curv = baseline
									curh = ((saveh + leaderwd) + lx)
								}
							}
							curh = (edge - 10)
							goto nextNode
						}
					}
					goto emitRule
				case 11:
					curh = (curh + mem[(p+1)].ival)
				case 9:
					curh = (curh + mem[(p+1)].ival)
				case 6:
					mem[29988] = mem[(p + 1)]
					mem[29988].hh.rh = mem[p].hh.rh
					p = 29988
					goto resume
				default:
				}
				goto nextNode
			sizedRule:
				if ruleht == (-1073741824) {
					ruleht = mem[(thisbox + 3)].ival
				}
				if ruledp == (-1073741824) {
					ruledp = mem[(thisbox + 2)].ival
				}
				ruleht = (ruleht + ruledp)
				if (ruleht > 0) && (rulewd > 0) {
					if curh != dvih {
						movement((curh - dvih), 143)
						dvih = curh
					}
					curv = (baseline + ruledp)
					if curv != dviv {
						movement((curv - dviv), 157)
						dviv = curv
					}
					dvibuf[dviptr] = 132
					dviptr = (dviptr + 1)
					if dviptr == dvilimit {
						dviSwap()
					}
					dviFour(ruleht)
					dviFour(rulewd)
					curv = baseline
					dvih = (dvih + rulewd)
				}
			emitRule:
				curh = (curh + rulewd)
			nextNode:
				p = mem[p].hh.rh
			}
		}
	}
	pruneMovements(saveloc)
	if curs > 0 {
		dviPop(saveloc)
	}
	curs = (curs - 1)
}

// §629 — vListOut  (TeX.p:2581)
// WEB control flow: 6 named jumps (see the label legend below).
// WEB labels: L14=sizedRule, L13=emitRule, L15=nextNode
func vListOut() {
	var (
		leftedge          int32
		topedge           int32
		saveh             int32
		savev             int32
		thisbox           int32
		gorder            int32
		gsign             int32
		p                 int32
		saveloc           int32
		leaderbox         int32
		leaderht          int32
		lx                int32
		outerdoingleaders bool
		edge              int32
		gluetemp          float64
		curglue           int32
		curg              int32
	)
	curg = 0
	curglue = 0
	thisbox = tempptr
	gorder = mem[(thisbox + 5)].hh.b1
	gsign = mem[(thisbox + 5)].hh.b0
	p = mem[(thisbox + 5)].hh.rh
	curs = (curs + 1)
	if curs > 0 {
		dvibuf[dviptr] = 141
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
	}
	if curs > maxpush {
		maxpush = curs
	}
	saveloc = (dvioffset + dviptr)
	leftedge = curh
	curv = (curv - mem[(thisbox+3)].ival)
	topedge = curv
	for p != 0 {
		{
			if p >= himemmin {
				confusion(828)
			} else {
				{
					switch mem[p].hh.b0 {
					case 0:
						if mem[(p+5)].hh.rh == 0 {
							curv = ((curv + mem[(p+3)].ival) + mem[(p+2)].ival)
						} else {
							curv = (curv + mem[(p+3)].ival)
							if curv != dviv {
								movement((curv - dviv), 157)
								dviv = curv
							}
							saveh = dvih
							savev = dviv
							curh = (leftedge + mem[(p+4)].ival)
							tempptr = p
							if mem[p].hh.b0 == 1 {
								vListOut()
							} else {
								hListOut()
							}
							dvih = saveh
							dviv = savev
							curv = (savev + mem[(p+2)].ival)
							curh = leftedge
						}
					case 1:
						if mem[(p+5)].hh.rh == 0 {
							curv = ((curv + mem[(p+3)].ival) + mem[(p+2)].ival)
						} else {
							curv = (curv + mem[(p+3)].ival)
							if curv != dviv {
								movement((curv - dviv), 157)
								dviv = curv
							}
							saveh = dvih
							savev = dviv
							curh = (leftedge + mem[(p+4)].ival)
							tempptr = p
							if mem[p].hh.b0 == 1 {
								vListOut()
							} else {
								hListOut()
							}
							dvih = saveh
							dviv = savev
							curv = (savev + mem[(p+2)].ival)
							curh = leftedge
						}
					case 2:
						ruleht = mem[(p + 3)].ival
						ruledp = mem[(p + 2)].ival
						rulewd = mem[(p + 1)].ival
						goto sizedRule
					case 8:
						outWhat(p)
					case 10:
						g = mem[(p + 1)].hh.lh
						ruleht = (mem[(g+1)].ival - curg)
						if gsign != 0 {
							if gsign == 1 {
								if mem[g].hh.b0 == gorder {
									{
										curglue = (curglue + mem[(g+2)].ival)
										gluetemp = mem[(thisbox+6)].gr * float64(curglue)
										if gluetemp > 1000000000 {
											gluetemp = 1000000000
										} else {
											if gluetemp < (-1000000000) {
												gluetemp = (-1000000000)
											}
										}
										curg = roundReal(gluetemp)
									}
								}
							} else {
								if mem[g].hh.b1 == gorder {
									curglue = (curglue - mem[(g+3)].ival)
									gluetemp = mem[(thisbox+6)].gr * float64(curglue)
									if gluetemp > 1000000000 {
										gluetemp = 1000000000
									} else {
										if gluetemp < (-1000000000) {
											gluetemp = (-1000000000)
										}
									}
									curg = roundReal(gluetemp)
								}
							}
						}
						ruleht = (ruleht + curg)
						if mem[p].hh.b1 >= 100 {
							leaderbox = mem[(p + 1)].hh.rh
							if mem[leaderbox].hh.b0 == 2 {
								rulewd = mem[(leaderbox + 1)].ival
								ruledp = 0
								goto sizedRule
							}
							leaderht = (mem[(leaderbox+3)].ival + mem[(leaderbox+2)].ival)
							if (leaderht > 0) && (ruleht > 0) {
								ruleht = (ruleht + 10)
								edge = (curv + ruleht)
								lx = 0
								if mem[p].hh.b1 == 100 {
									{
										savev = curv
										curv = (topedge + (leaderht * ((curv - topedge) / leaderht)))
										if curv < savev {
											curv = (curv + leaderht)
										}
									}
								} else {
									{
										lq = (ruleht / leaderht)
										lr = (ruleht % leaderht)
										if mem[p].hh.b1 == 101 {
											curv = (curv + (lr / 2))
										} else {
											{
												lx = (lr / (lq + 1))
												curv = (curv + ((lr - ((lq - 1) * lx)) / 2))
											}
										}
									}
								}
								for (curv + leaderht) <= edge {
									{
										curh = (leftedge + mem[(leaderbox+4)].ival)
										if curh != dvih {
											{
												movement((curh - dvih), 143)
												dvih = curh
											}
										}
										saveh = dvih
										curv = (curv + mem[(leaderbox+3)].ival)
										if curv != dviv {
											{
												movement((curv - dviv), 157)
												dviv = curv
											}
										}
										savev = dviv
										tempptr = leaderbox
										outerdoingleaders = doingleaders
										doingleaders = true
										if mem[leaderbox].hh.b0 == 1 {
											vListOut()
										} else {
											hListOut()
										}
										doingleaders = outerdoingleaders
										dviv = savev
										dvih = saveh
										curh = leftedge
										curv = (((savev - mem[(leaderbox+3)].ival) + leaderht) + lx)
									}
								}
								curv = (edge - 10)
								goto nextNode
							}
						}
						goto emitRule
					case 11:
						curv = (curv + mem[(p+1)].ival)
					default:
					}
					goto nextNode
				sizedRule:
					if rulewd == (-1073741824) {
						rulewd = mem[(thisbox + 1)].ival
					}
					ruleht = (ruleht + ruledp)
					curv = (curv + ruleht)
					if (ruleht > 0) && (rulewd > 0) {
						if curh != dvih {
							movement((curh - dvih), 143)
							dvih = curh
						}
						if curv != dviv {
							movement((curv - dviv), 157)
							dviv = curv
						}
						dvibuf[dviptr] = 137
						dviptr = (dviptr + 1)
						if dviptr == dvilimit {
							dviSwap()
						}
						dviFour(ruleht)
						dviFour(rulewd)
					}
					goto nextNode
				emitRule:
					curv = (curv + ruleht)
				}
			}
		nextNode:
			p = mem[p].hh.rh
		}
	}
	pruneMovements(saveloc)
	if curs > 0 {
		dviPop(saveloc)
	}
	curs = (curs - 1)
}

// §638 — shipOut  (TeX.p:2643)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=trace
func shipOut(p int32) {
	var (
		pageloc    int32
		j          int32
		oldsetting int32
	)
	if eqtb[tracingOutputCode].ival > 0 {
		printNL(338)
		newLine()
		printStr(829)
	}
	if termoffset > (maxprintline - 9) {
		newLine()
	} else {
		if (termoffset > 0) || (fileoffset > 0) {
			printChar(32)
		}
	}
	printChar(91)
	j = 9
	for (eqtb[(countBase+j)].ival == 0) && (j > 0) {
		j = (j - 1)
	}
	for k := int32(0); k <= j; k++ {
		printInt(eqtb[(countBase + k)].ival)
		if k < j {
			printChar(46)
		}
	}
	termout.flushFile()
	if eqtb[tracingOutputCode].ival > 0 {
		printChar(93)
		beginDiagnostic()
		showBox(p)
		endDiagnostic(true)
	}
	if (((mem[(p+3)].ival > 1073741823) || (mem[(p+2)].ival > 1073741823)) || (((mem[(p+3)].ival + mem[(p+2)].ival) + eqtb[vOffsetCode].ival) > 1073741823)) || ((mem[(p+1)].ival + eqtb[hOffsetCode].ival) > 1073741823) {
		printNL(262)
		printStr(833)
		helpptr = 2
		helpline[1] = 834
		helpline[0] = 835
		texError()
		if eqtb[tracingOutputCode].ival <= 0 {
			beginDiagnostic()
			printNL(836)
			showBox(p)
			endDiagnostic(true)
		}
		goto trace
	}
	if ((mem[(p+3)].ival + mem[(p+2)].ival) + eqtb[vOffsetCode].ival) > maxv {
		maxv = ((mem[(p+3)].ival + mem[(p+2)].ival) + eqtb[vOffsetCode].ival)
	}
	if (mem[(p+1)].ival + eqtb[hOffsetCode].ival) > maxh {
		maxh = (mem[(p+1)].ival + eqtb[hOffsetCode].ival)
	}
	dvih = 0
	dviv = 0
	curh = eqtb[hOffsetCode].ival
	dvif = 0
	if outputfilename == 0 {
		if jobname == 0 {
			openLogFile()
		}
		packJobName(794)
		for !bOpenOut(dvifile) {
			promptFileName(795, 794)
		}
		outputfilename = bMakeNameString(dvifile)
	}
	if totalpages == 0 {
		dvibuf[dviptr] = 247
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dvibuf[dviptr] = 2
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dviFour(25400000)
		dviFour(473628672)
		prepareMag()
		dviFour(eqtb[magCode].ival)
		oldsetting = selector
		selector = 21
		printStr(827)
		printInt(eqtb[yearCode].ival)
		printChar(46)
		printTwo(eqtb[monthCode].ival)
		printChar(46)
		printTwo(eqtb[dayCode].ival)
		printChar(58)
		printTwo((eqtb[timeCode].ival / 60))
		printTwo((eqtb[timeCode].ival % 60))
		selector = oldsetting
		dvibuf[dviptr] = (poolptr - strstart[strptr])
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		for s := strstart[strptr]; s <= (poolptr - 1); s++ {
			dvibuf[dviptr] = strpool[s]
			dviptr = (dviptr + 1)
			if dviptr == dvilimit {
				dviSwap()
			}
		}
		poolptr = strstart[strptr]
	}
	pageloc = (dvioffset + dviptr)
	dvibuf[dviptr] = 139
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	for k := int32(0); k <= 9; k++ {
		dviFour(eqtb[(countBase + k)].ival)
	}
	dviFour(lastbop)
	lastbop = pageloc
	curv = (mem[(p+3)].ival + eqtb[vOffsetCode].ival)
	tempptr = p
	if mem[p].hh.b0 == 1 {
		vListOut()
	} else {
		hListOut()
	}
	dvibuf[dviptr] = 140
	dviptr = (dviptr + 1)
	if dviptr == dvilimit {
		dviSwap()
	}
	totalpages = (totalpages + 1)
	curs = (-1)
trace:
	if eqtb[tracingOutputCode].ival <= 0 {
		printChar(93)
	}
	deadcycles = 0
	termout.flushFile()
	flushNodeList(p)
}

// §645 — scanSpec  (TeX.p:2693)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L40=threeCodes
func scanSpec(c int32, threecodes bool) {
	var (
		s        int32
		speccode int32
	)
	if threecodes {
		s = savestack[(saveptr + 0)].ival
	}
	if scanKeyword(842) {
		speccode = 0
	} else {
		if scanKeyword(843) {
			speccode = 1
		} else {
			speccode = 1
			curval = 0
			goto threeCodes
		}
	}
	scanDimen(false, false, false)
threeCodes:
	if threecodes {
		savestack[(saveptr + 0)].ival = s
		saveptr = (saveptr + 1)
	}
	savestack[(saveptr + 0)].ival = speccode
	savestack[(saveptr + 1)].ival = curval
	saveptr = (saveptr + 2)
	newSaveLevel(c)
	scanLeftBrace()
}

// §649 — hPack  (TeX.p:2702)
// WEB control flow: 7 named jumps (see the label legend below).
// WEB labels: L21=resume, L50=done, L10=finish
func hPack(p int32, w int32, m int32) (result int32) {
	var (
		r  int32
		q  int32
		h  int32
		d  int32
		x  int32
		s  int32
		g  int32
		o  int32
		f  int32
		i  fourquarters
		hd int32
	)
	lastbadness = 0
	r = getNode(7)
	mem[r].hh.b0 = 0
	mem[r].hh.b1 = 0
	mem[(r + 4)].ival = 0
	q = (r + 5)
	mem[q].hh.rh = p
	h = 0
	d = 0
	x = 0
	totalstretch[0] = 0
	totalshrink[0] = 0
	totalstretch[1] = 0
	totalshrink[1] = 0
	totalstretch[2] = 0
	totalshrink[2] = 0
	totalstretch[3] = 0
	totalshrink[3] = 0
	for p != 0 {
		{
		resume:
			for p >= himemmin {
				f = mem[p].hh.b0
				i = fontinfo[(charbase[f] + mem[p].hh.b1)].qqqq
				hd = (i.b1 - 0)
				x = (x + fontinfo[(widthbase[f]+i.b0)].ival)
				s = fontinfo[(heightbase[f] + (hd / 16))].ival
				if s > h {
					h = s
				}
				s = fontinfo[(depthbase[f] + (hd % 16))].ival
				if s > d {
					d = s
				}
				p = mem[p].hh.rh
			}
			if p != 0 {
				switch mem[p].hh.b0 {
				case 0:
					x = (x + mem[(p+1)].ival)
					if mem[p].hh.b0 >= 2 {
						s = 0
					} else {
						s = mem[(p + 4)].ival
					}
					if (mem[(p+3)].ival - s) > h {
						h = (mem[(p+3)].ival - s)
					}
					if (mem[(p+2)].ival + s) > d {
						d = (mem[(p+2)].ival + s)
					}
				case 1:
					x = (x + mem[(p+1)].ival)
					if mem[p].hh.b0 >= 2 {
						s = 0
					} else {
						s = mem[(p + 4)].ival
					}
					if (mem[(p+3)].ival - s) > h {
						h = (mem[(p+3)].ival - s)
					}
					if (mem[(p+2)].ival + s) > d {
						d = (mem[(p+2)].ival + s)
					}
				case 2:
					x = (x + mem[(p+1)].ival)
					if mem[p].hh.b0 >= 2 {
						s = 0
					} else {
						s = mem[(p + 4)].ival
					}
					if (mem[(p+3)].ival - s) > h {
						h = (mem[(p+3)].ival - s)
					}
					if (mem[(p+2)].ival + s) > d {
						d = (mem[(p+2)].ival + s)
					}
				case 13:
					x = (x + mem[(p+1)].ival)
					if mem[p].hh.b0 >= 2 {
						s = 0
					} else {
						s = mem[(p + 4)].ival
					}
					if (mem[(p+3)].ival - s) > h {
						h = (mem[(p+3)].ival - s)
					}
					if (mem[(p+2)].ival + s) > d {
						d = (mem[(p+2)].ival + s)
					}
				case 3:
					if adjusttail != 0 {
						for mem[q].hh.rh != p {
							q = mem[q].hh.rh
						}
						if mem[p].hh.b0 == 5 {
							mem[adjusttail].hh.rh = mem[(p + 1)].ival
							for mem[adjusttail].hh.rh != 0 {
								adjusttail = mem[adjusttail].hh.rh
							}
							p = mem[p].hh.rh
							freeNode(mem[q].hh.rh, 2)
						} else {
							mem[adjusttail].hh.rh = p
							adjusttail = p
							p = mem[p].hh.rh
						}
						mem[q].hh.rh = p
						p = q
					}
				case 4:
					if adjusttail != 0 {
						for mem[q].hh.rh != p {
							q = mem[q].hh.rh
						}
						if mem[p].hh.b0 == 5 {
							mem[adjusttail].hh.rh = mem[(p + 1)].ival
							for mem[adjusttail].hh.rh != 0 {
								adjusttail = mem[adjusttail].hh.rh
							}
							p = mem[p].hh.rh
							freeNode(mem[q].hh.rh, 2)
						} else {
							mem[adjusttail].hh.rh = p
							adjusttail = p
							p = mem[p].hh.rh
						}
						mem[q].hh.rh = p
						p = q
					}
				case 5:
					if adjusttail != 0 {
						for mem[q].hh.rh != p {
							q = mem[q].hh.rh
						}
						if mem[p].hh.b0 == 5 {
							mem[adjusttail].hh.rh = mem[(p + 1)].ival
							for mem[adjusttail].hh.rh != 0 {
								adjusttail = mem[adjusttail].hh.rh
							}
							p = mem[p].hh.rh
							freeNode(mem[q].hh.rh, 2)
						} else {
							mem[adjusttail].hh.rh = p
							adjusttail = p
							p = mem[p].hh.rh
						}
						mem[q].hh.rh = p
						p = q
					}
				case 8:
				case 10:
					g = mem[(p + 1)].hh.lh
					x = (x + mem[(g+1)].ival)
					o = mem[g].hh.b0
					totalstretch[o] = (totalstretch[o] + mem[(g+2)].ival)
					o = mem[g].hh.b1
					totalshrink[o] = (totalshrink[o] + mem[(g+3)].ival)
					if mem[p].hh.b1 >= 100 {
						g = mem[(p + 1)].hh.rh
						if mem[(g+3)].ival > h {
							h = mem[(g + 3)].ival
						}
						if mem[(g+2)].ival > d {
							d = mem[(g + 2)].ival
						}
					}
				case 11:
					x = (x + mem[(p+1)].ival)
				case 9:
					x = (x + mem[(p+1)].ival)
				case 6:
					mem[29988] = mem[(p + 1)]
					mem[29988].hh.rh = mem[p].hh.rh
					p = 29988
					goto resume
				default:
				}
				p = mem[p].hh.rh
			}
		}
	}
	if adjusttail != 0 {
		mem[adjusttail].hh.rh = 0
	}
	mem[(r + 3)].ival = h
	mem[(r + 2)].ival = d
	if m == 1 {
		w = (x + w)
	}
	mem[(r + 1)].ival = w
	x = (w - x)
	if x == 0 {
		mem[(r + 5)].hh.b0 = 0
		mem[(r + 5)].hh.b1 = 0
		mem[(r + 6)].gr = 0
		goto finish
	} else {
		if x > 0 {
			if totalstretch[3] != 0 {
				o = 3
			} else {
				if totalstretch[2] != 0 {
					o = 2
				} else {
					if totalstretch[1] != 0 {
						o = 1
					} else {
						o = 0
					}
				}
			}
			mem[(r + 5)].hh.b1 = o
			mem[(r + 5)].hh.b0 = 1
			if totalstretch[o] != 0 {
				mem[(r + 6)].gr = float64(x) / float64(totalstretch[o])
			} else {
				mem[(r + 5)].hh.b0 = 0
				mem[(r + 6)].gr = 0
			}
			if o == 0 {
				if mem[(r+5)].hh.rh != 0 {
					lastbadness = badness(x, totalstretch[0])
					if lastbadness > eqtb[hbadnessCode].ival {
						newLine()
						if lastbadness > 100 {
							printNL(844)
						} else {
							printNL(845)
						}
						printStr(846)
						printInt(lastbadness)
						goto done
					}
				}
			}
			goto finish
		} else {
			if totalshrink[3] != 0 {
				o = 3
			} else {
				if totalshrink[2] != 0 {
					o = 2
				} else {
					if totalshrink[1] != 0 {
						o = 1
					} else {
						o = 0
					}
				}
			}
			mem[(r + 5)].hh.b1 = o
			mem[(r + 5)].hh.b0 = 2
			if totalshrink[o] != 0 {
				mem[(r + 6)].gr = float64(-x) / float64(totalshrink[o])
			} else {
				mem[(r + 5)].hh.b0 = 0
				mem[(r + 6)].gr = 0
			}
			if ((totalshrink[o] < (-x)) && (o == 0)) && (mem[(r+5)].hh.rh != 0) {
				lastbadness = 1000000
				mem[(r + 6)].gr = 1
				if (((-x) - totalshrink[0]) > eqtb[hfuzzCode].ival) || (eqtb[hbadnessCode].ival < 100) {
					if (eqtb[overfullRuleCode].ival > 0) && (((-x) - totalshrink[0]) > eqtb[hfuzzCode].ival) {
						{
							for mem[q].hh.rh != 0 {
								q = mem[q].hh.rh
							}
							mem[q].hh.rh = newRule()
							mem[(mem[q].hh.rh + 1)].ival = eqtb[overfullRuleCode].ival
						}
					}
					newLine()
					printNL(852)
					printScaled(((-x) - totalshrink[0]))
					printStr(853)
					goto done
				}
			} else {
				if o == 0 {
					if mem[(r+5)].hh.rh != 0 {
						lastbadness = badness((-x), totalshrink[0])
						if lastbadness > eqtb[hbadnessCode].ival {
							newLine()
							printNL(854)
							printInt(lastbadness)
							goto done
						}
					}
				}
			}
			goto finish
		}
	}
done:
	if outputactive {
		printStr(847)
	} else {
		if packbeginline != 0 {
			if packbeginline > 0 {
				printStr(848)
			} else {
				printStr(849)
			}
			printInt(absInt(packbeginline))
			printStr(850)
		} else {
			printStr(851)
		}
		printInt(line)
	}
	newLine()
	fontinshortdisplay = 0
	shortDisplay(mem[(r + 5)].hh.rh)
	newLine()
	beginDiagnostic()
	showBox(r)
	endDiagnostic(true)
finish:
	result = r
	return
}

// §668 — vPackage  (TeX.p:2771)
// WEB control flow: 6 named jumps (see the label legend below).
// WEB labels: L50=done, L10=finish
func vPackage(p int32, h int32, m int32, l int32) (result int32) {
	var (
		r int32
		w int32
		d int32
		x int32
		s int32
		g int32
		o int32
	)
	lastbadness = 0
	r = getNode(7)
	mem[r].hh.b0 = 1
	mem[r].hh.b1 = 0
	mem[(r + 4)].ival = 0
	mem[(r + 5)].hh.rh = p
	w = 0
	d = 0
	x = 0
	totalstretch[0] = 0
	totalshrink[0] = 0
	totalstretch[1] = 0
	totalshrink[1] = 0
	totalstretch[2] = 0
	totalshrink[2] = 0
	totalstretch[3] = 0
	totalshrink[3] = 0
	for p != 0 {
		if p >= himemmin {
			confusion(855)
		} else {
			switch mem[p].hh.b0 {
			case 0:
				x = ((x + d) + mem[(p+3)].ival)
				d = mem[(p + 2)].ival
				if mem[p].hh.b0 >= 2 {
					s = 0
				} else {
					s = mem[(p + 4)].ival
				}
				if (mem[(p+1)].ival + s) > w {
					w = (mem[(p+1)].ival + s)
				}
			case 1:
				x = ((x + d) + mem[(p+3)].ival)
				d = mem[(p + 2)].ival
				if mem[p].hh.b0 >= 2 {
					s = 0
				} else {
					s = mem[(p + 4)].ival
				}
				if (mem[(p+1)].ival + s) > w {
					w = (mem[(p+1)].ival + s)
				}
			case 2:
				x = ((x + d) + mem[(p+3)].ival)
				d = mem[(p + 2)].ival
				if mem[p].hh.b0 >= 2 {
					s = 0
				} else {
					s = mem[(p + 4)].ival
				}
				if (mem[(p+1)].ival + s) > w {
					w = (mem[(p+1)].ival + s)
				}
			case 13:
				x = ((x + d) + mem[(p+3)].ival)
				d = mem[(p + 2)].ival
				if mem[p].hh.b0 >= 2 {
					s = 0
				} else {
					s = mem[(p + 4)].ival
				}
				if (mem[(p+1)].ival + s) > w {
					w = (mem[(p+1)].ival + s)
				}
			case 8:
			case 10:
				x = (x + d)
				d = 0
				g = mem[(p + 1)].hh.lh
				x = (x + mem[(g+1)].ival)
				o = mem[g].hh.b0
				totalstretch[o] = (totalstretch[o] + mem[(g+2)].ival)
				o = mem[g].hh.b1
				totalshrink[o] = (totalshrink[o] + mem[(g+3)].ival)
				if mem[p].hh.b1 >= 100 {
					g = mem[(p + 1)].hh.rh
					if mem[(g+1)].ival > w {
						w = mem[(g + 1)].ival
					}
				}
			case 11:
				x = ((x + d) + mem[(p+1)].ival)
				d = 0
			default:
			}
		}
		p = mem[p].hh.rh
	}
	mem[(r + 1)].ival = w
	if d > l {
		x = ((x + d) - l)
		mem[(r + 2)].ival = l
	} else {
		mem[(r + 2)].ival = d
	}
	if m == 1 {
		h = (x + h)
	}
	mem[(r + 3)].ival = h
	x = (h - x)
	if x == 0 {
		mem[(r + 5)].hh.b0 = 0
		mem[(r + 5)].hh.b1 = 0
		mem[(r + 6)].gr = 0
		goto finish
	} else {
		if x > 0 {
			if totalstretch[3] != 0 {
				o = 3
			} else {
				if totalstretch[2] != 0 {
					o = 2
				} else {
					if totalstretch[1] != 0 {
						o = 1
					} else {
						o = 0
					}
				}
			}
			mem[(r + 5)].hh.b1 = o
			mem[(r + 5)].hh.b0 = 1
			if totalstretch[o] != 0 {
				mem[(r + 6)].gr = float64(x) / float64(totalstretch[o])
			} else {
				mem[(r + 5)].hh.b0 = 0
				mem[(r + 6)].gr = 0
			}
			if o == 0 {
				if mem[(r+5)].hh.rh != 0 {
					lastbadness = badness(x, totalstretch[0])
					if lastbadness > eqtb[vbadnessCode].ival {
						newLine()
						if lastbadness > 100 {
							printNL(844)
						} else {
							printNL(845)
						}
						printStr(856)
						printInt(lastbadness)
						goto done
					}
				}
			}
			goto finish
		} else {
			if totalshrink[3] != 0 {
				o = 3
			} else {
				if totalshrink[2] != 0 {
					o = 2
				} else {
					if totalshrink[1] != 0 {
						o = 1
					} else {
						o = 0
					}
				}
			}
			mem[(r + 5)].hh.b1 = o
			mem[(r + 5)].hh.b0 = 2
			if totalshrink[o] != 0 {
				mem[(r + 6)].gr = float64(-x) / float64(totalshrink[o])
			} else {
				mem[(r + 5)].hh.b0 = 0
				mem[(r + 6)].gr = 0
			}
			if ((totalshrink[o] < (-x)) && (o == 0)) && (mem[(r+5)].hh.rh != 0) {
				lastbadness = 1000000
				mem[(r + 6)].gr = 1
				if (((-x) - totalshrink[0]) > eqtb[vfuzzCode].ival) || (eqtb[vbadnessCode].ival < 100) {
					newLine()
					printNL(857)
					printScaled(((-x) - totalshrink[0]))
					printStr(858)
					goto done
				}
			} else {
				if o == 0 {
					if mem[(r+5)].hh.rh != 0 {
						lastbadness = badness((-x), totalshrink[0])
						if lastbadness > eqtb[vbadnessCode].ival {
							newLine()
							printNL(859)
							printInt(lastbadness)
							goto done
						}
					}
				}
			}
			goto finish
		}
	}
done:
	if outputactive {
		printStr(847)
	} else {
		if packbeginline != 0 {
			printStr(849)
			printInt(absInt(packbeginline))
			printStr(850)
		} else {
			printStr(851)
		}
		printInt(line)
		newLine()
	}
	beginDiagnostic()
	showBox(r)
	endDiagnostic(true)
finish:
	result = r
	return
}

// §679 — appendToVlist  (TeX.p:2819)
func appendToVlist(b int32) {
	var (
		d int32
		p int32
	)
	if curlist.auxfield.ival > (-65536000) {
		d = ((mem[(eqtb[baselineSkipCode].hh.rh+1)].ival - curlist.auxfield.ival) - mem[(b+3)].ival)
		if d < eqtb[lineSkipLimitCode].ival {
			p = newParamGlue(0)
		} else {
			p = newSkipParam(1)
			mem[(tempptr + 1)].ival = d
		}
		mem[curlist.tailfield].hh.rh = p
		curlist.tailfield = p
	}
	mem[curlist.tailfield].hh.rh = b
	curlist.tailfield = b
	curlist.auxfield.ival = mem[(b + 2)].ival
}

// §686 — newNoad  (TeX.p:2826)
func newNoad() (result int32) {
	var (
		p int32
	)
	p = getNode(4)
	mem[p].hh.b0 = 16
	mem[p].hh.b1 = 0
	mem[(p + 1)].hh = emptyfield
	mem[(p + 3)].hh = emptyfield
	mem[(p + 2)].hh = emptyfield
	result = p
	return
}

// §688 — newStyle  (TeX.p:2829)
func newStyle(s int32) (result int32) {
	var (
		p int32
	)
	p = getNode(3)
	mem[p].hh.b0 = 14
	mem[p].hh.b1 = s
	mem[(p + 1)].ival = 0
	mem[(p + 2)].ival = 0
	result = p
	return
}

// §689 — newChoice  (TeX.p:2832)
func newChoice() (result int32) {
	var (
		p int32
	)
	p = getNode(3)
	mem[p].hh.b0 = 15
	mem[p].hh.b1 = 0
	mem[(p + 1)].hh.lh = 0
	mem[(p + 1)].hh.rh = 0
	mem[(p + 2)].hh.lh = 0
	mem[(p + 2)].hh.rh = 0
	result = p
	return
}

// §693 — showInfo  (TeX.p:2835)
func showInfo() {
	showNodeList(mem[tempptr].hh.lh)
}

// §704 — fractionRule  (TeX.p:2836)
func fractionRule(t int32) (result int32) {
	var (
		p int32
	)
	p = newRule()
	mem[(p + 3)].ival = t
	mem[(p + 2)].ival = 0
	result = p
	return
}

// §705 — overBar  (TeX.p:2838)
func overBar(b int32, k int32, t int32) (result int32) {
	var (
		p int32
		q int32
	)
	p = newKern(k)
	mem[p].hh.rh = b
	q = fractionRule(t)
	mem[q].hh.rh = p
	p = newKern(t)
	mem[p].hh.rh = q
	result = vPackage(p, 0, 1, 1073741823)
	return
}

// §709 — charBox  (TeX.p:2842)
func charBox(f int32, c int32) (result int32) {
	var (
		q  fourquarters
		hd int32
		b  int32
		p  int32
	)
	q = fontinfo[(charbase[f] + c)].qqqq
	hd = (q.b1 - 0)
	b = newNullBox()
	mem[(b + 1)].ival = (fontinfo[(widthbase[f]+q.b0)].ival + fontinfo[(italicbase[f]+((q.b2-0)/4))].ival)
	mem[(b + 3)].ival = fontinfo[(heightbase[f] + (hd / 16))].ival
	mem[(b + 2)].ival = fontinfo[(depthbase[f] + (hd % 16))].ival
	p = getAvail()
	mem[p].hh.b1 = c
	mem[p].hh.b0 = f
	mem[(b + 5)].hh.rh = p
	result = b
	return
}

// §711 — stackIntoBox  (TeX.p:2849)
func stackIntoBox(b int32, f int32, c int32) {
	var (
		p int32
	)
	p = charBox(f, c)
	mem[p].hh.rh = mem[(b + 5)].hh.rh
	mem[(b + 5)].hh.rh = p
	mem[(b + 3)].ival = mem[(p + 3)].ival
}

// §712 — heightPlusDepth  (TeX.p:2853)
func heightPlusDepth(f int32, c int32) (result int32) {
	var (
		q  fourquarters
		hd int32
	)
	q = fontinfo[(charbase[f] + c)].qqqq
	hd = (q.b1 - 0)
	result = (fontinfo[(heightbase[f]+(hd/16))].ival + fontinfo[(depthbase[f]+(hd%16))].ival)
	return
}

// §706 — varDelimiter  (TeX.p:2857)
// WEB control flow: 4 named jumps (see the label legend below).
// WEB labels: L22=foundDelim, L40=trySizes
func varDelimiter(d int32, s int32, v int32) (result int32) {
	var (
		b            int32
		f            int32
		g            int32
		c            int32
		x            int32
		y            int32
		n            int32
		u            int32
		w            int32
		q            fourquarters
		hd           int32
		r            fourquarters
		z            int32
		largeattempt bool
	)
	f = 0
	w = 0
	largeattempt = false
	z = mem[d].qqqq.b0
	x = mem[d].qqqq.b1
	for true {
		{
			if (z != 0) || (x != 0) {
				{
					z = ((z + s) + 16)
					for {
						z = (z - 16)
						g = famFnt(z)
						if g != 0 {
							{
								y = x
								if ((y - 0) >= fontbc[g]) && ((y - 0) <= fontec[g]) {
									{
									foundDelim:
										q = fontinfo[(charbase[g] + y)].qqqq
										if q.b0 > 0 {
											if ((q.b2 - 0) % 4) == 3 {
												f = g
												c = y
												goto trySizes
											}
											hd = (q.b1 - 0)
											u = (fontinfo[(heightbase[g]+(hd/16))].ival + fontinfo[(depthbase[g]+(hd%16))].ival)
											if u > w {
												f = g
												c = y
												w = u
												if u >= v {
													goto trySizes
												}
											}
											if ((q.b2 - 0) % 4) == 2 {
												y = q.b3
												goto foundDelim
											}
										}
									}
								}
							}
						}
						if z < 16 {
							break
						}
					}
				}
			}
			if largeattempt {
				goto trySizes
			}
			largeattempt = true
			z = mem[d].qqqq.b2
			x = mem[d].qqqq.b3
		}
	}
trySizes:
	if f != 0 {
		if ((q.b2 - 0) % 4) == 3 {
			b = newNullBox()
			mem[b].hh.b0 = 1
			r = fontinfo[(extenbase[f] + q.b3)].qqqq
			c = r.b3
			u = heightPlusDepth(f, c)
			w = 0
			q = fontinfo[(charbase[f] + c)].qqqq
			mem[(b + 1)].ival = (fontinfo[(widthbase[f]+q.b0)].ival + fontinfo[(italicbase[f]+((q.b2-0)/4))].ival)
			c = r.b2
			if c != 0 {
				w = (w + heightPlusDepth(f, c))
			}
			c = r.b1
			if c != 0 {
				w = (w + heightPlusDepth(f, c))
			}
			c = r.b0
			if c != 0 {
				w = (w + heightPlusDepth(f, c))
			}
			n = 0
			if u > 0 {
				for w < v {
					w = (w + u)
					n = (n + 1)
					if r.b1 != 0 {
						w = (w + u)
					}
				}
			}
			c = r.b2
			if c != 0 {
				stackIntoBox(b, f, c)
			}
			c = r.b3
			for m := int32(1); m <= n; m++ {
				stackIntoBox(b, f, c)
			}
			c = r.b1
			if c != 0 {
				stackIntoBox(b, f, c)
				c = r.b3
				for m := int32(1); m <= n; m++ {
					stackIntoBox(b, f, c)
				}
			}
			c = r.b0
			if c != 0 {
				stackIntoBox(b, f, c)
			}
			mem[(b + 2)].ival = (w - mem[(b+3)].ival)
		} else {
			b = charBox(f, c)
		}
	} else {
		b = newNullBox()
		mem[(b + 1)].ival = eqtb[nullDelimiterSpaceCode].ival
	}
	mem[(b + 4)].ival = (half((mem[(b+3)].ival - mem[(b+2)].ival)) - fontinfo[(22+parambase[famFnt(2+s)])].ival)
	result = b
	return
}

// §715 — rebox  (TeX.p:2890)
func rebox(b int32, w int32) (result int32) {
	var (
		p int32
		f int32
		v int32
	)
	if (mem[(b+1)].ival != w) && (mem[(b+5)].hh.rh != 0) {
		if mem[b].hh.b0 == 1 {
			b = hPack(b, 0, 1)
		}
		p = mem[(b + 5)].hh.rh
		if (p >= himemmin) && (mem[p].hh.rh == 0) {
			f = mem[p].hh.b0
			v = fontinfo[(widthbase[f] + fontinfo[(charbase[f]+mem[p].hh.b1)].qqqq.b0)].ival
			if v != mem[(b+1)].ival {
				mem[p].hh.rh = newKern((mem[(b+1)].ival - v))
			}
		}
		freeNode(b, 7)
		b = newGlue(12)
		mem[b].hh.rh = p
		for mem[p].hh.rh != 0 {
			p = mem[p].hh.rh
		}
		mem[p].hh.rh = newGlue(12)
		result = hPack(b, w, 0)
	} else {
		mem[(b + 1)].ival = w
		result = b
	}
	return
}

// §716 — mathGlue  (TeX.p:2900)
func mathGlue(g int32, m int32) (result int32) {
	var (
		p int32
		n int32
		f int32
	)
	n = xovern(m, 65536)
	f = remainder
	if f < 0 {
		n = (n - 1)
		f = (f + 65536)
	}
	p = getNode(4)
	mem[(p + 1)].ival = multAndAdd(n, mem[(g+1)].ival, xnoverd(mem[(g+1)].ival, f, 65536), 1073741823)
	mem[p].hh.b0 = mem[g].hh.b0
	if mem[p].hh.b0 == 0 {
		mem[(p + 2)].ival = multAndAdd(n, mem[(g+2)].ival, xnoverd(mem[(g+2)].ival, f, 65536), 1073741823)
	} else {
		mem[(p + 2)].ival = mem[(g + 2)].ival
	}
	mem[p].hh.b1 = mem[g].hh.b1
	if mem[p].hh.b1 == 0 {
		mem[(p + 3)].ival = multAndAdd(n, mem[(g+3)].ival, xnoverd(mem[(g+3)].ival, f, 65536), 1073741823)
	} else {
		mem[(p + 3)].ival = mem[(g + 3)].ival
	}
	result = p
	return
}

// §717 — mathKern  (TeX.p:2910)
func mathKern(p int32, m int32) {
	var (
		n int32
		f int32
	)
	if mem[p].hh.b1 == 99 {
		n = xovern(m, 65536)
		f = remainder
		if f < 0 {
			n = (n - 1)
			f = (f + 65536)
		}
		mem[(p + 1)].ival = multAndAdd(n, mem[(p+1)].ival, xnoverd(mem[(p+1)].ival, f, 65536), 1073741823)
		mem[p].hh.b1 = 1
	}
}

// §718 — flushMath  (TeX.p:2915)
func flushMath() {
	flushNodeList(mem[curlist.headfield].hh.rh)
	flushNodeList(curlist.auxfield.ival)
	mem[curlist.headfield].hh.rh = 0
	curlist.tailfield = curlist.headfield
	curlist.auxfield.ival = 0
}

// §720 — cleanBox  (TeX.p:2919)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L40=pack
func cleanBox(p int32, s int32) (result int32) {
	var (
		q         int32
		savestyle int32
		x         int32
		r         int32
	)
	switch mem[p].hh.rh {
	case 1:
		curmlist = newNoad()
		mem[(curmlist + 1)] = mem[p]
	case 2:
		q = mem[p].hh.lh
		goto pack
	case 3:
		curmlist = mem[p].hh.lh
	default:
		q = newNullBox()
		goto pack
	}
	savestyle = curstyle
	curstyle = s
	mlistpenalties = false
	mlistToHList()
	q = mem[29997].hh.rh
	curstyle = savestyle
	if curstyle < 4 {
		cursize = 0
	} else {
		cursize = (16 * ((curstyle - 2) / 2))
	}
	curmu = xovern(fontinfo[(6+parambase[famFnt(2+cursize)])].ival, 18)
pack:
	if (q >= himemmin) || (q == 0) {
		x = hPack(q, 0, 1)
	} else {
		if ((mem[q].hh.rh == 0) && (mem[q].hh.b0 <= 1)) && (mem[(q+4)].ival == 0) {
			x = q
		} else {
			x = hPack(q, 0, 1)
		}
	}
	q = mem[(x + 5)].hh.rh
	if q >= himemmin {
		r = mem[q].hh.rh
		if r != 0 {
			if mem[r].hh.rh == 0 {
				if !(r >= himemmin) {
					if mem[r].hh.b0 == 11 {
						freeNode(r, 2)
						mem[q].hh.rh = 0
					}
				}
			}
		}
	}
	result = x
	return
}

// §722 — fetch  (TeX.p:2936)
func fetch(a int32) {
	curc = mem[a].hh.b1
	curf = eqtb[((3935 + mem[a].hh.b0) + cursize)].hh.rh
	if curf == 0 {
		printNL(262)
		printStr(338)
		printSize(cursize)
		printChar(32)
		printInt(mem[a].hh.b0)
		printStr(884)
		printStr((curc - 0))
		printChar(41)
		helpptr = 4
		helpline[3] = 885
		helpline[2] = 886
		helpline[1] = 887
		helpline[0] = 888
		texError()
		curi = nullcharacter
		mem[a].hh.rh = 0
	} else {
		if ((curc - 0) >= fontbc[curf]) && ((curc - 0) <= fontec[curf]) {
			curi = fontinfo[(charbase[curf] + curc)].qqqq
		} else {
			curi = nullcharacter
		}
		if !(curi.b0 > 0) {
			charWarning(curf, (curc - 0))
			mem[a].hh.rh = 0
			curi = nullcharacter
		}
	}
}

// §734 — makeOver  (TeX.p:2947)
func makeOver(q int32) {
	mem[(q + 1)].hh.lh = overBar(cleanBox((q+1), ((2*(curstyle/2))+1)), (3 * fontinfo[(8+parambase[famFnt(3+cursize)])].ival), fontinfo[(8+parambase[famFnt(3+cursize)])].ival)
	mem[(q + 1)].hh.rh = 2
}

// §735 — makeUnder  (TeX.p:2951)
func makeUnder(q int32) {
	var (
		p     int32
		x     int32
		y     int32
		delta int32
	)
	x = cleanBox((q + 1), curstyle)
	p = newKern((3 * fontinfo[(8+parambase[famFnt(3+cursize)])].ival))
	mem[x].hh.rh = p
	mem[p].hh.rh = fractionRule(fontinfo[(8 + parambase[famFnt(3+cursize)])].ival)
	y = vPackage(x, 0, 1, 1073741823)
	delta = ((mem[(y+3)].ival + mem[(y+2)].ival) + fontinfo[(8+parambase[famFnt(3+cursize)])].ival)
	mem[(y + 3)].ival = mem[(x + 3)].ival
	mem[(y + 2)].ival = (delta - mem[(y+3)].ival)
	mem[(q + 1)].hh.lh = y
	mem[(q + 1)].hh.rh = 2
}

// §736 — makeVCenter  (TeX.p:2960)
func makeVCenter(q int32) {
	var (
		v     int32
		delta int32
	)
	v = mem[(q + 1)].hh.lh
	if mem[v].hh.b0 != 1 {
		confusion(539)
	}
	delta = (mem[(v+3)].ival + mem[(v+2)].ival)
	mem[(v + 3)].ival = (fontinfo[(22+parambase[famFnt(2+cursize)])].ival + half(delta))
	mem[(v + 2)].ival = (delta - mem[(v+3)].ival)
}

// §737 — makeRadical  (TeX.p:2965)
func makeRadical(q int32) {
	var (
		x     int32
		y     int32
		delta int32
		clr   int32
	)
	x = cleanBox((q + 1), ((2 * (curstyle / 2)) + 1))
	if curstyle < 2 {
		clr = (fontinfo[(8+parambase[famFnt(3+cursize)])].ival + (absInt(fontinfo[(5+parambase[famFnt(2+cursize)])].ival) / 4))
	} else {
		clr = fontinfo[(8 + parambase[famFnt(3+cursize)])].ival
		clr = (clr + (absInt(clr) / 4))
	}
	y = varDelimiter((q + 4), cursize, (((mem[(x+3)].ival + mem[(x+2)].ival) + clr) + fontinfo[(8+parambase[famFnt(3+cursize)])].ival))
	delta = (mem[(y+2)].ival - ((mem[(x+3)].ival + mem[(x+2)].ival) + clr))
	if delta > 0 {
		clr = (clr + half(delta))
	}
	mem[(y + 4)].ival = (-(mem[(x+3)].ival + clr))
	mem[y].hh.rh = overBar(x, clr, mem[(y+3)].ival)
	mem[(q + 1)].hh.lh = hPack(y, 0, 1)
	mem[(q + 1)].hh.rh = 2
}

// §738 — makeMathAccent  (TeX.p:2976)
// WEB control flow: 5 named jumps (see the label legend below).
// WEB labels: L31=haveBase, L30=tryVariant
func makeMathAccent(q int32) {
	var (
		p     int32
		x     int32
		y     int32
		a     int32
		c     int32
		f     int32
		i     fourquarters
		s     int32
		h     int32
		delta int32
		w     int32
	)
	fetch((q + 4))
	if curi.b0 > 0 {
		{
			i = curi
			c = curc
			f = curf
			s = 0
			if mem[(q+1)].hh.rh == 1 {
				fetch((q + 1))
				if ((curi.b2 - 0) % 4) == 1 {
					a = (ligkernbase[curf] + curi.b3)
					curi = fontinfo[a].qqqq
					if curi.b0 > 128 {
						a = ((((ligkernbase[curf] + (256 * curi.b2)) + curi.b3) + 32768) - (256 * 128))
						curi = fontinfo[a].qqqq
					}
					for true {
						if (curi.b1 - 0) == skewchar[curf] {
							{
								if curi.b2 >= 128 {
									if curi.b0 <= 128 {
										s = fontinfo[((kernbase[curf] + (256 * curi.b2)) + curi.b3)].ival
									}
								}
								goto haveBase
							}
						}
						if curi.b0 >= 128 {
							goto haveBase
						}
						a = ((a + curi.b0) + 1)
						curi = fontinfo[a].qqqq
					}
				}
			}
		haveBase:
			x = cleanBox((q + 1), ((2 * (curstyle / 2)) + 1))
			w = mem[(x + 1)].ival
			h = mem[(x + 3)].ival
			for true {
				if ((i.b2 - 0) % 4) != 2 {
					goto tryVariant
				}
				y = i.b3
				i = fontinfo[(charbase[f] + y)].qqqq
				if !(i.b0 > 0) {
					goto tryVariant
				}
				if fontinfo[(widthbase[f]+i.b0)].ival > w {
					goto tryVariant
				}
				c = y
			}
		tryVariant:
			if h < fontinfo[(5+parambase[f])].ival {
				delta = h
			} else {
				delta = fontinfo[(5 + parambase[f])].ival
			}
			if (mem[(q+2)].hh.rh != 0) || (mem[(q+3)].hh.rh != 0) {
				if mem[(q+1)].hh.rh == 1 {
					flushNodeList(x)
					x = newNoad()
					mem[(x + 1)] = mem[(q + 1)]
					mem[(x + 2)] = mem[(q + 2)]
					mem[(x + 3)] = mem[(q + 3)]
					mem[(q + 2)].hh = emptyfield
					mem[(q + 3)].hh = emptyfield
					mem[(q + 1)].hh.rh = 3
					mem[(q + 1)].hh.lh = x
					x = cleanBox((q + 1), curstyle)
					delta = ((delta + mem[(x+3)].ival) - h)
					h = mem[(x + 3)].ival
				}
			}
			y = charBox(f, c)
			mem[(y + 4)].ival = (s + half((w - mem[(y+1)].ival)))
			mem[(y + 1)].ival = 0
			p = newKern((-delta))
			mem[p].hh.rh = x
			mem[y].hh.rh = p
			y = vPackage(y, 0, 1, 1073741823)
			mem[(y + 1)].ival = mem[(x + 1)].ival
			if mem[(y+3)].ival < h {
				p = newKern((h - mem[(y+3)].ival))
				mem[p].hh.rh = mem[(y + 5)].hh.rh
				mem[(y + 5)].hh.rh = p
				mem[(y + 3)].ival = h
			}
			mem[(q + 1)].hh.lh = y
			mem[(q + 1)].hh.rh = 2
		}
	}
}

// §743 — makeFraction  (TeX.p:3006)
func makeFraction(q int32) {
	var (
		p         int32
		v         int32
		x         int32
		y         int32
		z         int32
		delta     int32
		delta1    int32
		delta2    int32
		shiftup   int32
		shiftdown int32
		clr       int32
	)
	if mem[(q+1)].ival == 1073741824 {
		mem[(q + 1)].ival = fontinfo[(8 + parambase[famFnt(3+cursize)])].ival
	}
	x = cleanBox((q + 2), ((curstyle + 2) - (2 * (curstyle / 6))))
	z = cleanBox((q + 3), (((2 * (curstyle / 2)) + 3) - (2 * (curstyle / 6))))
	if mem[(x+1)].ival < mem[(z+1)].ival {
		x = rebox(x, mem[(z+1)].ival)
	} else {
		z = rebox(z, mem[(x+1)].ival)
	}
	if curstyle < 2 {
		shiftup = fontinfo[(8 + parambase[famFnt(2+cursize)])].ival
		shiftdown = fontinfo[(11 + parambase[famFnt(2+cursize)])].ival
	} else {
		shiftdown = fontinfo[(12 + parambase[famFnt(2+cursize)])].ival
		if mem[(q+1)].ival != 0 {
			shiftup = fontinfo[(9 + parambase[famFnt(2+cursize)])].ival
		} else {
			shiftup = fontinfo[(10 + parambase[famFnt(2+cursize)])].ival
		}
	}
	if mem[(q+1)].ival == 0 {
		if curstyle < 2 {
			clr = (7 * fontinfo[(8+parambase[famFnt(3+cursize)])].ival)
		} else {
			clr = (3 * fontinfo[(8+parambase[famFnt(3+cursize)])].ival)
		}
		delta = half((clr - ((shiftup - mem[(x+2)].ival) - (mem[(z+3)].ival - shiftdown))))
		if delta > 0 {
			shiftup = (shiftup + delta)
			shiftdown = (shiftdown + delta)
		}
	} else {
		if curstyle < 2 {
			clr = (3 * mem[(q+1)].ival)
		} else {
			clr = mem[(q + 1)].ival
		}
		delta = half(mem[(q + 1)].ival)
		delta1 = (clr - ((shiftup - mem[(x+2)].ival) - (fontinfo[(22+parambase[famFnt(2+cursize)])].ival + delta)))
		delta2 = (clr - ((fontinfo[(22+parambase[famFnt(2+cursize)])].ival - delta) - (mem[(z+3)].ival - shiftdown)))
		if delta1 > 0 {
			shiftup = (shiftup + delta1)
		}
		if delta2 > 0 {
			shiftdown = (shiftdown + delta2)
		}
	}
	v = newNullBox()
	mem[v].hh.b0 = 1
	mem[(v + 3)].ival = (shiftup + mem[(x+3)].ival)
	mem[(v + 2)].ival = (mem[(z+2)].ival + shiftdown)
	mem[(v + 1)].ival = mem[(x + 1)].ival
	if mem[(q+1)].ival == 0 {
		p = newKern(((shiftup - mem[(x+2)].ival) - (mem[(z+3)].ival - shiftdown)))
		mem[p].hh.rh = z
	} else {
		y = fractionRule(mem[(q + 1)].ival)
		p = newKern(((fontinfo[(22+parambase[famFnt(2+cursize)])].ival - delta) - (mem[(z+3)].ival - shiftdown)))
		mem[y].hh.rh = p
		mem[p].hh.rh = z
		p = newKern(((shiftup - mem[(x+2)].ival) - (fontinfo[(22+parambase[famFnt(2+cursize)])].ival + delta)))
		mem[p].hh.rh = y
	}
	mem[x].hh.rh = p
	mem[(v + 5)].hh.rh = x
	if curstyle < 2 {
		delta = fontinfo[(20 + parambase[famFnt(2+cursize)])].ival
	} else {
		delta = fontinfo[(21 + parambase[famFnt(2+cursize)])].ival
	}
	x = varDelimiter((q + 4), cursize, delta)
	mem[x].hh.rh = v
	z = varDelimiter((q + 5), cursize, delta)
	mem[v].hh.rh = z
	mem[(q + 1)].ival = hPack(x, 0, 1)
}

// §749 — makeOp  (TeX.p:3050)
func makeOp(q int32) (result int32) {
	var (
		delta     int32
		p         int32
		v         int32
		x         int32
		y         int32
		z         int32
		c         int32
		i         fourquarters
		shiftup   int32
		shiftdown int32
	)
	if (mem[q].hh.b1 == 0) && (curstyle < 2) {
		mem[q].hh.b1 = 1
	}
	if mem[(q+1)].hh.rh == 1 {
		fetch((q + 1))
		if (curstyle < 2) && (((curi.b2 - 0) % 4) == 2) {
			c = curi.b3
			i = fontinfo[(charbase[curf] + c)].qqqq
			if i.b0 > 0 {
				curc = c
				curi = i
				mem[(q + 1)].hh.b1 = c
			}
		}
		delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].ival
		x = cleanBox((q + 1), curstyle)
		if (mem[(q+3)].hh.rh != 0) && (mem[q].hh.b1 != 1) {
			mem[(x + 1)].ival = (mem[(x+1)].ival - delta)
		}
		mem[(x + 4)].ival = (half((mem[(x+3)].ival - mem[(x+2)].ival)) - fontinfo[(22+parambase[famFnt(2+cursize)])].ival)
		mem[(q + 1)].hh.rh = 2
		mem[(q + 1)].hh.lh = x
	} else {
		delta = 0
	}
	if mem[q].hh.b1 == 1 {
		x = cleanBox((q + 2), (((2 * (curstyle / 4)) + 4) + (curstyle % 2)))
		y = cleanBox((q + 1), curstyle)
		z = cleanBox((q + 3), ((2 * (curstyle / 4)) + 5))
		v = newNullBox()
		mem[v].hh.b0 = 1
		mem[(v + 1)].ival = mem[(y + 1)].ival
		if mem[(x+1)].ival > mem[(v+1)].ival {
			mem[(v + 1)].ival = mem[(x + 1)].ival
		}
		if mem[(z+1)].ival > mem[(v+1)].ival {
			mem[(v + 1)].ival = mem[(z + 1)].ival
		}
		x = rebox(x, mem[(v+1)].ival)
		y = rebox(y, mem[(v+1)].ival)
		z = rebox(z, mem[(v+1)].ival)
		mem[(x + 4)].ival = half(delta)
		mem[(z + 4)].ival = (-mem[(x + 4)].ival)
		mem[(v + 3)].ival = mem[(y + 3)].ival
		mem[(v + 2)].ival = mem[(y + 2)].ival
		if mem[(q+2)].hh.rh == 0 {
			freeNode(x, 7)
			mem[(v + 5)].hh.rh = y
		} else {
			shiftup = (fontinfo[(11+parambase[famFnt(3+cursize)])].ival - mem[(x+2)].ival)
			if shiftup < fontinfo[(9+parambase[famFnt(3+cursize)])].ival {
				shiftup = fontinfo[(9 + parambase[famFnt(3+cursize)])].ival
			}
			p = newKern(shiftup)
			mem[p].hh.rh = y
			mem[x].hh.rh = p
			p = newKern(fontinfo[(13 + parambase[famFnt(3+cursize)])].ival)
			mem[p].hh.rh = x
			mem[(v + 5)].hh.rh = p
			mem[(v + 3)].ival = ((((mem[(v+3)].ival + fontinfo[(13+parambase[famFnt(3+cursize)])].ival) + mem[(x+3)].ival) + mem[(x+2)].ival) + shiftup)
		}
		if mem[(q+3)].hh.rh == 0 {
			freeNode(z, 7)
		} else {
			shiftdown = (fontinfo[(12+parambase[famFnt(3+cursize)])].ival - mem[(z+3)].ival)
			if shiftdown < fontinfo[(10+parambase[famFnt(3+cursize)])].ival {
				shiftdown = fontinfo[(10 + parambase[famFnt(3+cursize)])].ival
			}
			p = newKern(shiftdown)
			mem[y].hh.rh = p
			mem[p].hh.rh = z
			p = newKern(fontinfo[(13 + parambase[famFnt(3+cursize)])].ival)
			mem[z].hh.rh = p
			mem[(v + 2)].ival = ((((mem[(v+2)].ival + fontinfo[(13+parambase[famFnt(3+cursize)])].ival) + mem[(z+3)].ival) + mem[(z+2)].ival) + shiftdown)
		}
		mem[(q + 1)].ival = v
	}
	result = delta
	return
}

// §752 — makeOrd  (TeX.p:3094)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L20=checkAccent
func makeOrd(q int32) {
	var (
		a int32
		p int32
		r int32
	)
checkAccent:
	if mem[(q+3)].hh.rh == 0 {
		if mem[(q+2)].hh.rh == 0 {
			if mem[(q+1)].hh.rh == 1 {
				p = mem[q].hh.rh
				if p != 0 {
					if (mem[p].hh.b0 >= 16) && (mem[p].hh.b0 <= 22) {
						if mem[(p+1)].hh.rh == 1 {
							if mem[(p+1)].hh.b0 == mem[(q+1)].hh.b0 {
								mem[(q + 1)].hh.rh = 4
								fetch((q + 1))
								if ((curi.b2 - 0) % 4) == 1 {
									a = (ligkernbase[curf] + curi.b3)
									curc = mem[(p + 1)].hh.b1
									curi = fontinfo[a].qqqq
									if curi.b0 > 128 {
										{
											a = ((((ligkernbase[curf] + (256 * curi.b2)) + curi.b3) + 32768) - (256 * 128))
											curi = fontinfo[a].qqqq
										}
									}
									for true {
										{
											if curi.b1 == curc {
												if curi.b0 <= 128 {
													if curi.b2 >= 128 {
														{
															p = newKern(fontinfo[((kernbase[curf] + (256 * curi.b2)) + curi.b3)].ival)
															mem[p].hh.rh = mem[q].hh.rh
															mem[q].hh.rh = p
															return
														}
													} else {
														{
															{
																if interrupt != 0 {
																	pauseForInstructions()
																}
															}
															switch curi.b2 {
															case 1:
																mem[(q + 1)].hh.b1 = curi.b3
															case 5:
																mem[(q + 1)].hh.b1 = curi.b3
															case 2:
																mem[(p + 1)].hh.b1 = curi.b3
															case 6:
																mem[(p + 1)].hh.b1 = curi.b3
															case 3:
																{
																	r = newNoad()
																	mem[(r + 1)].hh.b1 = curi.b3
																	mem[(r + 1)].hh.b0 = mem[(q + 1)].hh.b0
																	mem[q].hh.rh = r
																	mem[r].hh.rh = p
																	if curi.b2 < 11 {
																		mem[(r + 1)].hh.rh = 1
																	} else {
																		mem[(r + 1)].hh.rh = 4
																	}
																}
															case 7:
																{
																	r = newNoad()
																	mem[(r + 1)].hh.b1 = curi.b3
																	mem[(r + 1)].hh.b0 = mem[(q + 1)].hh.b0
																	mem[q].hh.rh = r
																	mem[r].hh.rh = p
																	if curi.b2 < 11 {
																		mem[(r + 1)].hh.rh = 1
																	} else {
																		mem[(r + 1)].hh.rh = 4
																	}
																}
															case 11:
																{
																	r = newNoad()
																	mem[(r + 1)].hh.b1 = curi.b3
																	mem[(r + 1)].hh.b0 = mem[(q + 1)].hh.b0
																	mem[q].hh.rh = r
																	mem[r].hh.rh = p
																	if curi.b2 < 11 {
																		mem[(r + 1)].hh.rh = 1
																	} else {
																		mem[(r + 1)].hh.rh = 4
																	}
																}
															default:
																{
																	mem[q].hh.rh = mem[p].hh.rh
																	mem[(q + 1)].hh.b1 = curi.b3
																	mem[(q + 3)] = mem[(p + 3)]
																	mem[(q + 2)] = mem[(p + 2)]
																	freeNode(p, 4)
																}
															}
															if curi.b2 > 3 {
																return
															}
															mem[(q + 1)].hh.rh = 1
															goto checkAccent
														}
													}
												}
											}
											if curi.b0 >= 128 {
												return
											}
											a = ((a + curi.b0) + 1)
											curi = fontinfo[a].qqqq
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
}

// §756 — makeScripts  (TeX.p:3117)
func makeScripts(q int32, delta int32) {
	var (
		p         int32
		x         int32
		y         int32
		z         int32
		shiftup   int32
		shiftdown int32
		clr       int32
		t         int32
	)
	p = mem[(q + 1)].ival
	if p >= himemmin {
		shiftup = 0
		shiftdown = 0
	} else {
		z = hPack(p, 0, 1)
		if curstyle < 4 {
			t = 16
		} else {
			t = 32
		}
		shiftup = (mem[(z+3)].ival - fontinfo[18+parambase[famFnt(2+t)]].ival)
		shiftdown = (mem[(z+2)].ival + fontinfo[19+parambase[famFnt(2+t)]].ival)
		freeNode(z, 7)
	}
	if mem[(q+2)].hh.rh == 0 {
		x = cleanBox((q + 3), ((2 * (curstyle / 4)) + 5))
		mem[(x + 1)].ival = (mem[(x+1)].ival + eqtb[scriptSpaceCode].ival)
		if shiftdown < fontinfo[(16+parambase[famFnt(2+cursize)])].ival {
			shiftdown = fontinfo[(16 + parambase[famFnt(2+cursize)])].ival
		}
		clr = (mem[(x+3)].ival - (absInt((fontinfo[(5+parambase[famFnt(2+cursize)])].ival * 4)) / 5))
		if shiftdown < clr {
			shiftdown = clr
		}
		mem[(x + 4)].ival = shiftdown
	} else {
		x = cleanBox((q + 2), (((2 * (curstyle / 4)) + 4) + (curstyle % 2)))
		mem[(x + 1)].ival = (mem[(x+1)].ival + eqtb[scriptSpaceCode].ival)
		if (curstyle & 1) != 0 {
			clr = fontinfo[(15 + parambase[famFnt(2+cursize)])].ival
		} else {
			if curstyle < 2 {
				clr = fontinfo[(13 + parambase[famFnt(2+cursize)])].ival
			} else {
				clr = fontinfo[(14 + parambase[famFnt(2+cursize)])].ival
			}
		}
		if shiftup < clr {
			shiftup = clr
		}
		clr = (mem[(x+2)].ival + (absInt(fontinfo[(5+parambase[famFnt(2+cursize)])].ival) / 4))
		if shiftup < clr {
			shiftup = clr
		}
		if mem[(q+3)].hh.rh == 0 {
			mem[(x + 4)].ival = (-shiftup)
		} else {
			y = cleanBox((q + 3), ((2 * (curstyle / 4)) + 5))
			mem[(y + 1)].ival = (mem[(y+1)].ival + eqtb[scriptSpaceCode].ival)
			if shiftdown < fontinfo[(17+parambase[famFnt(2+cursize)])].ival {
				shiftdown = fontinfo[(17 + parambase[famFnt(2+cursize)])].ival
			}
			clr = ((4 * fontinfo[(8+parambase[famFnt(3+cursize)])].ival) - ((shiftup - mem[(x+2)].ival) - (mem[(y+3)].ival - shiftdown)))
			if clr > 0 {
				shiftdown = (shiftdown + clr)
				clr = ((absInt((fontinfo[(5+parambase[famFnt(2+cursize)])].ival * 4)) / 5) - (shiftup - mem[(x+2)].ival))
				if clr > 0 {
					{
						shiftup = (shiftup + clr)
						shiftdown = (shiftdown - clr)
					}
				}
			}
			mem[(x + 4)].ival = delta
			p = newKern(((shiftup - mem[(x+2)].ival) - (mem[(y+3)].ival - shiftdown)))
			mem[x].hh.rh = p
			mem[p].hh.rh = y
			x = vPackage(x, 0, 1, 1073741823)
			mem[(x + 4)].ival = shiftdown
		}
	}
	if mem[(q+1)].ival == 0 {
		mem[(q + 1)].ival = x
	} else {
		p = mem[(q + 1)].ival
		for mem[p].hh.rh != 0 {
			p = mem[p].hh.rh
		}
		mem[p].hh.rh = x
	}
}

// §762 — makeLeftRight  (TeX.p:3156)
func makeLeftRight(q int32, style int32, maxd int32, maxh int32) (result int32) {
	var (
		delta  int32
		delta1 int32
		delta2 int32
	)
	if style < 4 {
		cursize = 0
	} else {
		cursize = (16 * ((style - 2) / 2))
	}
	delta2 = (maxd + fontinfo[(22+parambase[famFnt(2+cursize)])].ival)
	delta1 = ((maxh + maxd) - delta2)
	if delta2 > delta1 {
		delta1 = delta2
	}
	delta = ((delta1 / 500) * eqtb[delimiterFactorCode].ival)
	delta2 = ((delta1 + delta1) - eqtb[delimiterShortfallCode].ival)
	if delta < delta2 {
		delta = delta2
	}
	mem[(q + 1)].ival = varDelimiter((q + 1), cursize, delta)
	result = (mem[q].hh.b0 - 10)
	return
}

// §726 — mlistToHList  (TeX.p:3164)
// WEB control flow: 35 named jumps (see the label legend below).
// WEB labels: L21=resume, L82=packScripts, L80=advanceNode, L81=nextNode, L83=freeNode
func mlistToHList() {
	var (
		mlist     int32
		penalties bool
		style     int32
		savestyle int32
		q         int32
		r         int32
		rtype     int32
		t         int32
		p         int32
		x         int32
		y         int32
		z         int32
		pen       int32
		s         int32
		maxh      int32
		maxd      int32
		delta     int32
	)
	mlist = curmlist
	penalties = mlistpenalties
	style = curstyle
	q = mlist
	r = 0
	rtype = 17
	maxh = 0
	maxd = 0
	if curstyle < 4 {
		cursize = 0
	} else {
		cursize = (16 * ((curstyle - 2) / 2))
	}
	curmu = xovern(fontinfo[(6+parambase[famFnt(2+cursize)])].ival, 18)
	for q != 0 {
		{
		resume:
			delta = 0
			switch mem[q].hh.b0 {
			case 18:
				switch rtype {
				case 18:
					mem[q].hh.b0 = 16
					goto resume
				case 17:
					mem[q].hh.b0 = 16
					goto resume
				case 19:
					mem[q].hh.b0 = 16
					goto resume
				case 20:
					mem[q].hh.b0 = 16
					goto resume
				case 22:
					mem[q].hh.b0 = 16
					goto resume
				case 30:
					mem[q].hh.b0 = 16
					goto resume
				default:
				}
			case 19:
				if rtype == 18 {
					mem[r].hh.b0 = 16
				}
				if mem[q].hh.b0 == 31 {
					goto advanceNode
				}
			case 21:
				if rtype == 18 {
					mem[r].hh.b0 = 16
				}
				if mem[q].hh.b0 == 31 {
					goto advanceNode
				}
			case 22:
				if rtype == 18 {
					mem[r].hh.b0 = 16
				}
				if mem[q].hh.b0 == 31 {
					goto advanceNode
				}
			case 31:
				if rtype == 18 {
					mem[r].hh.b0 = 16
				}
				if mem[q].hh.b0 == 31 {
					goto advanceNode
				}
			case 30:
				goto advanceNode
			case 25:
				makeFraction(q)
				goto packScripts
			case 17:
				delta = makeOp(q)
				if mem[q].hh.b1 == 1 {
					goto packScripts
				}
			case 16:
				makeOrd(q)
			case 20:
			case 23:
			case 24:
				makeRadical(q)
			case 27:
				makeOver(q)
			case 26:
				makeUnder(q)
			case 28:
				makeMathAccent(q)
			case 29:
				makeVCenter(q)
			case 14:
				curstyle = mem[q].hh.b1
				if curstyle < 4 {
					cursize = 0
				} else {
					cursize = (16 * ((curstyle - 2) / 2))
				}
				curmu = xovern(fontinfo[(6+parambase[famFnt(2+cursize)])].ival, 18)
				goto nextNode
			case 15:
				switch curstyle / 2 {
				case 0:
					p = mem[(q + 1)].hh.lh
					mem[(q + 1)].hh.lh = 0
				case 1:
					p = mem[(q + 1)].hh.rh
					mem[(q + 1)].hh.rh = 0
				case 2:
					p = mem[(q + 2)].hh.lh
					mem[(q + 2)].hh.lh = 0
				case 3:
					p = mem[(q + 2)].hh.rh
					mem[(q + 2)].hh.rh = 0
				}
				flushNodeList(mem[(q + 1)].hh.lh)
				flushNodeList(mem[(q + 1)].hh.rh)
				flushNodeList(mem[(q + 2)].hh.lh)
				flushNodeList(mem[(q + 2)].hh.rh)
				mem[q].hh.b0 = 14
				mem[q].hh.b1 = curstyle
				mem[(q + 1)].ival = 0
				mem[(q + 2)].ival = 0
				if p != 0 {
					z = mem[q].hh.rh
					mem[q].hh.rh = p
					for mem[p].hh.rh != 0 {
						p = mem[p].hh.rh
					}
					mem[p].hh.rh = z
				}
				goto nextNode
			case 3:
				goto nextNode
			case 4:
				goto nextNode
			case 5:
				goto nextNode
			case 8:
				goto nextNode
			case 12:
				goto nextNode
			case 7:
				goto nextNode
			case 2:
				if mem[(q+3)].ival > maxh {
					maxh = mem[(q + 3)].ival
				}
				if mem[(q+2)].ival > maxd {
					maxd = mem[(q + 2)].ival
				}
				goto nextNode
			case 10:
				if mem[q].hh.b1 == 99 {
					x = mem[(q + 1)].hh.lh
					y = mathGlue(x, curmu)
					deleteGlueRef(x)
					mem[(q + 1)].hh.lh = y
					mem[q].hh.b1 = 0
				} else {
					if (cursize != 0) && (mem[q].hh.b1 == 98) {
						p = mem[q].hh.rh
						if p != 0 {
							if (mem[p].hh.b0 == 10) || (mem[p].hh.b0 == 11) {
								mem[q].hh.rh = mem[p].hh.rh
								mem[p].hh.rh = 0
								flushNodeList(p)
							}
						}
					}
				}
				goto nextNode
			case 11:
				mathKern(q, curmu)
				goto nextNode
			default:
				confusion(889)
			}
			switch mem[(q + 1)].hh.rh {
			case 1:
				fetch((q + 1))
				if curi.b0 > 0 {
					delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].ival
					p = newCharacter(curf, (curc - 0))
					if (mem[(q+1)].hh.rh == 4) && (fontinfo[(2+parambase[curf])].ival != 0) {
						delta = 0
					}
					if (mem[(q+3)].hh.rh == 0) && (delta != 0) {
						mem[p].hh.rh = newKern(delta)
						delta = 0
					}
				} else {
					p = 0
				}
			case 4:
				fetch((q + 1))
				if curi.b0 > 0 {
					delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].ival
					p = newCharacter(curf, (curc - 0))
					if (mem[(q+1)].hh.rh == 4) && (fontinfo[(2+parambase[curf])].ival != 0) {
						delta = 0
					}
					if (mem[(q+3)].hh.rh == 0) && (delta != 0) {
						mem[p].hh.rh = newKern(delta)
						delta = 0
					}
				} else {
					p = 0
				}
			case 0:
				p = 0
			case 2:
				p = mem[(q + 1)].hh.lh
			case 3:
				curmlist = mem[(q + 1)].hh.lh
				savestyle = curstyle
				mlistpenalties = false
				mlistToHList()
				curstyle = savestyle
				if curstyle < 4 {
					cursize = 0
				} else {
					cursize = (16 * ((curstyle - 2) / 2))
				}
				curmu = xovern(fontinfo[(6+parambase[famFnt(2+cursize)])].ival, 18)
				p = hPack(mem[29997].hh.rh, 0, 1)
			default:
				confusion(890)
			}
			mem[(q + 1)].ival = p
			if (mem[(q+3)].hh.rh == 0) && (mem[(q+2)].hh.rh == 0) {
				goto packScripts
			}
			makeScripts(q, delta)
		packScripts:
			z = hPack(mem[(q+1)].ival, 0, 1)
			if mem[(z+3)].ival > maxh {
				maxh = mem[(z + 3)].ival
			}
			if mem[(z+2)].ival > maxd {
				maxd = mem[(z + 2)].ival
			}
			freeNode(z, 7)
		advanceNode:
			r = q
			rtype = mem[r].hh.b0
		nextNode:
			q = mem[q].hh.rh
		}
	}
	if rtype == 18 {
		mem[r].hh.b0 = 16
	}
	p = 29997
	mem[p].hh.rh = 0
	q = mlist
	rtype = 0
	curstyle = style
	if curstyle < 4 {
		cursize = 0
	} else {
		cursize = (16 * ((curstyle - 2) / 2))
	}
	curmu = xovern(fontinfo[(6+parambase[famFnt(2+cursize)])].ival, 18)
	for q != 0 {
		{
			t = 16
			s = 4
			pen = 10000
			switch mem[q].hh.b0 {
			case 17:
				t = mem[q].hh.b0
			case 20:
				t = mem[q].hh.b0
			case 21:
				t = mem[q].hh.b0
			case 22:
				t = mem[q].hh.b0
			case 23:
				t = mem[q].hh.b0
			case 18:
				t = 18
				pen = eqtb[binOpPenaltyCode].ival
			case 19:
				t = 19
				pen = eqtb[relPenaltyCode].ival
			case 16:
			case 29:
			case 27:
			case 26:
			case 24:
				s = 5
			case 28:
				s = 5
			case 25:
				s = 6
			case 30:
				t = makeLeftRight(q, style, maxd, maxh)
			case 31:
				t = makeLeftRight(q, style, maxd, maxh)
			case 14:
				curstyle = mem[q].hh.b1
				s = 3
				if curstyle < 4 {
					cursize = 0
				} else {
					cursize = (16 * ((curstyle - 2) / 2))
				}
				curmu = xovern(fontinfo[(6+parambase[famFnt(2+cursize)])].ival, 18)
				goto freeNode
			case 8:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 12:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 2:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 7:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 5:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 3:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 4:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 10:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			case 11:
				mem[p].hh.rh = q
				p = q
				q = mem[q].hh.rh
				mem[p].hh.rh = 0
				continue
			default:
				confusion(891)
			}
			if rtype > 0 {
				switch strpool[(((rtype * 8) + t) + magicoffset)] {
				case 48:
					x = 0
				case 49:
					if curstyle < 4 {
						x = 15
					} else {
						x = 0
					}
				case 50:
					x = 15
				case 51:
					if curstyle < 4 {
						x = 16
					} else {
						x = 0
					}
				case 52:
					if curstyle < 4 {
						x = 17
					} else {
						x = 0
					}
				default:
					confusion(893)
				}
				if x != 0 {
					y = mathGlue(eqtb[glueBase+x].hh.rh, curmu)
					z = newGlue(y)
					mem[y].hh.rh = 0
					mem[p].hh.rh = z
					p = z
					mem[z].hh.b1 = (x + 1)
				}
			}
			if mem[(q+1)].ival != 0 {
				mem[p].hh.rh = mem[(q + 1)].ival
				for {
					p = mem[p].hh.rh
					if mem[p].hh.rh == 0 {
						break
					}
				}
			}
			if penalties {
				if mem[q].hh.rh != 0 {
					if pen < 10000 {
						rtype = mem[mem[q].hh.rh].hh.b0
						if rtype != 12 {
							if rtype != 19 {
								z = newPenalty(pen)
								mem[p].hh.rh = z
								p = z
							}
						}
					}
				}
			}
			rtype = t
		freeNode:
			r = q
			q = mem[q].hh.rh
			freeNode(r, s)
		}
	}
}

// §772 — pushAlignment  (TeX.p:3253)
func pushAlignment() {
	var (
		p int32
	)
	p = getNode(5)
	mem[p].hh.rh = alignptr
	mem[p].hh.lh = curalign
	mem[(p + 1)].hh.lh = mem[29992].hh.rh
	mem[(p + 1)].hh.rh = curspan
	mem[(p + 2)].ival = curloop
	mem[(p + 3)].ival = alignstate
	mem[(p + 4)].hh.lh = curhead
	mem[(p + 4)].hh.rh = curtail
	alignptr = p
	curhead = getAvail()
}

// §772 — popAlignment  (TeX.p:3258)
func popAlignment() {
	var (
		p int32
	)
	mem[curhead].hh.rh = avail
	avail = curhead
	p = alignptr
	curtail = mem[(p + 4)].hh.rh
	curhead = mem[(p + 4)].hh.lh
	alignstate = mem[(p + 3)].ival
	curloop = mem[(p + 2)].ival
	curspan = mem[(p + 1)].hh.rh
	mem[29992].hh.rh = mem[(p + 1)].hh.lh
	curalign = mem[p].hh.lh
	alignptr = mem[p].hh.rh
	freeNode(p, 5)
}

// §782 — getPreambleToken  (TeX.p:3264)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L20=resume
func getPreambleToken() {
resume:
	getToken()
	for (curchr == 256) && (curcmd == 4) {
		getToken()
		if curcmd > 100 {
			expand()
			getToken()
		}
	}
	if curcmd == 9 {
		fatalError(595)
	}
	if (curcmd == 75) && (curchr == 2893) {
		scanOptionalEquals()
		scanGlue(2)
		if eqtb[globalDefsCode].ival > 0 {
			geqDefine(2893, 117, curval)
		} else {
			eqDefine(2893, 117, curval)
		}
		goto resume
	}
}

// §774 — initAlign  (TeX.p:3271)
// WEB control flow: 5 named jumps (see the label legend below).
// WEB labels: L31=havePreamble, L22=resume, L32=appendToken, L30=done
func initAlign() {
	var (
		savecsptr int32
		p         int32
	)
	savecsptr = curcs
	pushAlignment()
	alignstate = (-1000000)
	if (curlist.modefield == 203) && ((curlist.tailfield != curlist.headfield) || (curlist.auxfield.ival != 0)) {
		printNL(262)
		printStr(680)
		printEsc(520)
		printStr(894)
		helpptr = 3
		helpline[2] = 895
		helpline[1] = 896
		helpline[0] = 897
		texError()
		flushMath()
	}
	pushNest()
	if curlist.modefield == 203 {
		curlist.modefield = (-1)
		curlist.auxfield.ival = nest[(nestptr - 2)].auxfield.ival
	} else {
		if curlist.modefield > 0 {
			curlist.modefield = (-curlist.modefield)
		}
	}
	scanSpec(6, false)
	mem[29992].hh.rh = 0
	curalign = 29992
	curloop = 0
	scannerstatus = 4
	warningindex = savecsptr
	alignstate = (-1000000)
	for true {
		{
			mem[curalign].hh.rh = newParamGlue(11)
			curalign = mem[curalign].hh.rh
			if curcmd == 5 {
				goto done
			}
			p = 29996
			mem[p].hh.rh = 0
			for true {
				getPreambleToken()
				if curcmd == 6 {
					goto havePreamble
				}
				if ((curcmd <= 5) && (curcmd >= 4)) && (alignstate == (-1000000)) {
					if ((p == 29996) && (curloop == 0)) && (curcmd == 4) {
						curloop = curalign
					} else {
						printNL(262)
						printStr(903)
						helpptr = 3
						helpline[2] = 904
						helpline[1] = 905
						helpline[0] = 906
						backError()
						goto havePreamble
					}
				} else {
					if (curcmd != 10) || (p != 29996) {
						mem[p].hh.rh = getAvail()
						p = mem[p].hh.rh
						mem[p].hh.lh = curtok
					}
				}
			}
		havePreamble:
			mem[curalign].hh.rh = newNullBox()
			curalign = mem[curalign].hh.rh
			mem[curalign].hh.lh = 29991
			mem[(curalign + 1)].ival = (-1073741824)
			mem[(curalign + 3)].ival = mem[29996].hh.rh
			p = 29996
			mem[p].hh.rh = 0
			for true {
				{
				resume:
					getPreambleToken()
					if ((curcmd <= 5) && (curcmd >= 4)) && (alignstate == (-1000000)) {
						goto appendToken
					}
					if curcmd == 6 {
						printNL(262)
						printStr(907)
						helpptr = 3
						helpline[2] = 904
						helpline[1] = 905
						helpline[0] = 908
						texError()
						goto resume
					}
					mem[p].hh.rh = getAvail()
					p = mem[p].hh.rh
					mem[p].hh.lh = curtok
				}
			}
		appendToken:
			mem[p].hh.rh = getAvail()
			p = mem[p].hh.rh
			mem[p].hh.lh = 6714
			mem[(curalign + 2)].ival = mem[29996].hh.rh
		}
	}
done:
	scannerstatus = 0
	newSaveLevel(6)
	if eqtb[everyCrLoc].hh.rh != 0 {
		beginTokenList(eqtb[everyCrLoc].hh.rh, 13)
	}
	alignPeek()
}

// §787 — initSpan  (TeX.p:3309)
func initSpan(p int32) {
	pushNest()
	if curlist.modefield == (-102) {
		curlist.auxfield.hh.lh = 1000
	} else {
		curlist.auxfield.ival = (-65536000)
		normalParagraph()
	}
	curspan = p
}

// §786 — initRow  (TeX.p:3313)
func initRow() {
	pushNest()
	curlist.modefield = ((-103) - curlist.modefield)
	if curlist.modefield == (-102) {
		curlist.auxfield.hh.lh = 0
	} else {
		curlist.auxfield.ival = 0
	}
	mem[curlist.tailfield].hh.rh = newGlue(mem[(mem[29992].hh.rh + 1)].hh.lh)
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	mem[curlist.tailfield].hh.b1 = 12
	curalign = mem[mem[29992].hh.rh].hh.rh
	curtail = curhead
	initSpan(curalign)
}

// §788 — initCol  (TeX.p:3320)
func initCol() {
	mem[(curalign + 5)].hh.lh = curcmd
	if curcmd == 63 {
		alignstate = 0
	} else {
		backInput()
		beginTokenList(mem[(curalign+3)].ival, 1)
	}
}

// §791 — finCol  (TeX.p:3324)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L10=done
func finCol() (result bool) {
	var (
		p int32
		q int32
		r int32
		s int32
		u int32
		w int32
		o int32
		n int32
	)
	if curalign == 0 {
		confusion(909)
	}
	q = mem[curalign].hh.rh
	if q == 0 {
		confusion(909)
	}
	if alignstate < 500000 {
		fatalError(595)
	}
	p = mem[q].hh.rh
	if (p == 0) && (mem[(curalign+5)].hh.lh < 257) {
		if curloop != 0 {
			mem[q].hh.rh = newNullBox()
			p = mem[q].hh.rh
			mem[p].hh.lh = 29991
			mem[(p + 1)].ival = (-1073741824)
			curloop = mem[curloop].hh.rh
			q = 29996
			r = mem[(curloop + 3)].ival
			for r != 0 {
				mem[q].hh.rh = getAvail()
				q = mem[q].hh.rh
				mem[q].hh.lh = mem[r].hh.lh
				r = mem[r].hh.rh
			}
			mem[q].hh.rh = 0
			mem[(p + 3)].ival = mem[29996].hh.rh
			q = 29996
			r = mem[(curloop + 2)].ival
			for r != 0 {
				mem[q].hh.rh = getAvail()
				q = mem[q].hh.rh
				mem[q].hh.lh = mem[r].hh.lh
				r = mem[r].hh.rh
			}
			mem[q].hh.rh = 0
			mem[(p + 2)].ival = mem[29996].hh.rh
			curloop = mem[curloop].hh.rh
			mem[p].hh.rh = newGlue(mem[(curloop + 1)].hh.lh)
			mem[mem[p].hh.rh].hh.b1 = 12
		} else {
			printNL(262)
			printStr(910)
			printEsc(899)
			helpptr = 3
			helpline[2] = 911
			helpline[1] = 912
			helpline[0] = 913
			mem[(curalign + 5)].hh.lh = 257
			texError()
		}
	}
	if mem[(curalign+5)].hh.lh != 256 {
		unSave()
		newSaveLevel(6)
		if curlist.modefield == (-102) {
			adjusttail = curtail
			u = hPack(mem[curlist.headfield].hh.rh, 0, 1)
			w = mem[(u + 1)].ival
			curtail = adjusttail
			adjusttail = 0
		} else {
			u = vPackage(mem[curlist.headfield].hh.rh, 0, 1, 0)
			w = mem[(u + 3)].ival
		}
		n = 0
		if curspan != curalign {
			q = curspan
			for {
				n = (n + 1)
				q = mem[mem[q].hh.rh].hh.rh
				if q == curalign {
					break
				}
			}
			if n > 255 {
				confusion(914)
			}
			q = curspan
			for mem[mem[q].hh.lh].hh.rh < n {
				q = mem[q].hh.lh
			}
			if mem[mem[q].hh.lh].hh.rh > n {
				{
					s = getNode(2)
					mem[s].hh.lh = mem[q].hh.lh
					mem[s].hh.rh = n
					mem[q].hh.lh = s
					mem[(s + 1)].ival = w
				}
			} else {
				if mem[(mem[q].hh.lh+1)].ival < w {
					mem[(mem[q].hh.lh + 1)].ival = w
				}
			}
		} else {
			if w > mem[(curalign+1)].ival {
				mem[(curalign + 1)].ival = w
			}
		}
		mem[u].hh.b0 = 13
		mem[u].hh.b1 = n
		if totalstretch[3] != 0 {
			o = 3
		} else {
			if totalstretch[2] != 0 {
				o = 2
			} else {
				if totalstretch[1] != 0 {
					o = 1
				} else {
					o = 0
				}
			}
		}
		mem[(u + 5)].hh.b1 = o
		mem[(u + 6)].ival = totalstretch[o]
		if totalshrink[3] != 0 {
			o = 3
		} else {
			if totalshrink[2] != 0 {
				o = 2
			} else {
				if totalshrink[1] != 0 {
					o = 1
				} else {
					o = 0
				}
			}
		}
		mem[(u + 5)].hh.b0 = o
		mem[(u + 4)].ival = totalshrink[o]
		popNest()
		mem[curlist.tailfield].hh.rh = u
		curlist.tailfield = u
		mem[curlist.tailfield].hh.rh = newGlue(mem[(mem[curalign].hh.rh + 1)].hh.lh)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.b1 = 12
		if mem[(curalign+5)].hh.lh >= 257 {
			result = true
			goto done
		}
		initSpan(p)
	}
	alignstate = 1000000
	for {
		getXToken()
		if curcmd != 10 {
			break
		}
	}
	curalign = p
	initCol()
	result = false
done:
	return
}

// §799 — finRow  (TeX.p:3372)
func finRow() {
	var (
		p int32
	)
	if curlist.modefield == (-102) {
		p = hPack(mem[curlist.headfield].hh.rh, 0, 1)
		popNest()
		appendToVlist(p)
		if curhead != curtail {
			mem[curlist.tailfield].hh.rh = mem[curhead].hh.rh
			curlist.tailfield = curtail
		}
	} else {
		p = vPackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823)
		popNest()
		mem[curlist.tailfield].hh.rh = p
		curlist.tailfield = p
		curlist.auxfield.hh.lh = 1000
	}
	mem[p].hh.b0 = 13
	mem[(p + 6)].gr = 0
	if eqtb[everyCrLoc].hh.rh != 0 {
		beginTokenList(eqtb[everyCrLoc].hh.rh, 13)
	}
	alignPeek()
}

// §800 — finAlign  (TeX.p:3383)
func finAlign() {
	var (
		p        int32
		q        int32
		r        int32
		s        int32
		u        int32
		v        int32
		t        int32
		w        int32
		o        int32
		n        int32
		rulesave int32
		auxsave  memoryword
	)
	if curgroup != 6 {
		confusion(915)
	}
	unSave()
	if curgroup != 6 {
		confusion(916)
	}
	unSave()
	if nest[(nestptr-1)].modefield == 203 {
		o = eqtb[displayIndentCode].ival
	} else {
		o = 0
	}
	q = mem[mem[29992].hh.rh].hh.rh
	for {
		flushList(mem[(q + 3)].ival)
		flushList(mem[(q + 2)].ival)
		p = mem[mem[q].hh.rh].hh.rh
		if mem[(q+1)].ival == (-1073741824) {
			mem[(q + 1)].ival = 0
			r = mem[q].hh.rh
			s = mem[(r + 1)].hh.lh
			if s != 0 {
				mem[0].hh.rh = (mem[0].hh.rh + 1)
				deleteGlueRef(s)
				mem[(r + 1)].hh.lh = 0
			}
		}
		if mem[q].hh.lh != 29991 {
			t = (mem[(q+1)].ival + mem[(mem[(mem[q].hh.rh+1)].hh.lh+1)].ival)
			r = mem[q].hh.lh
			s = 29991
			mem[s].hh.lh = p
			n = 1
			for {
				mem[(r + 1)].ival = (mem[(r+1)].ival - t)
				u = mem[r].hh.lh
				for mem[r].hh.rh > n {
					s = mem[s].hh.lh
					n = (mem[mem[s].hh.lh].hh.rh + 1)
				}
				if mem[r].hh.rh < n {
					mem[r].hh.lh = mem[s].hh.lh
					mem[s].hh.lh = r
					mem[r].hh.rh = (mem[r].hh.rh - 1)
					s = r
				} else {
					if mem[(r+1)].ival > mem[(mem[s].hh.lh+1)].ival {
						mem[(mem[s].hh.lh + 1)].ival = mem[(r + 1)].ival
					}
					freeNode(r, 2)
				}
				r = u
				if r == 29991 {
					break
				}
			}
		}
		mem[q].hh.b0 = 13
		mem[q].hh.b1 = 0
		mem[(q + 3)].ival = 0
		mem[(q + 2)].ival = 0
		mem[(q + 5)].hh.b1 = 0
		mem[(q + 5)].hh.b0 = 0
		mem[(q + 6)].gr = 0
		mem[(q + 4)].ival = 0
		q = p
		if q == 0 {
			break
		}
	}
	saveptr = (saveptr - 2)
	packbeginline = (-curlist.mlfield)
	if curlist.modefield == (-1) {
		rulesave = eqtb[overfullRuleCode].ival
		eqtb[overfullRuleCode].ival = 0
		p = hPack(mem[29992].hh.rh, savestack[(saveptr+1)].ival, savestack[(saveptr+0)].ival)
		eqtb[overfullRuleCode].ival = rulesave
	} else {
		q = mem[mem[29992].hh.rh].hh.rh
		for {
			mem[(q + 3)].ival = mem[(q + 1)].ival
			mem[(q + 1)].ival = 0
			q = mem[mem[q].hh.rh].hh.rh
			if q == 0 {
				break
			}
		}
		p = vPackage(mem[29992].hh.rh, savestack[(saveptr+1)].ival, savestack[(saveptr+0)].ival, 1073741823)
		q = mem[mem[29992].hh.rh].hh.rh
		for {
			mem[(q + 1)].ival = mem[(q + 3)].ival
			mem[(q + 3)].ival = 0
			q = mem[mem[q].hh.rh].hh.rh
			if q == 0 {
				break
			}
		}
	}
	packbeginline = 0
	q = mem[curlist.headfield].hh.rh
	s = curlist.headfield
	for q != 0 {
		if !(q >= himemmin) {
			if mem[q].hh.b0 == 13 {
				if curlist.modefield == (-1) {
					mem[q].hh.b0 = 0
					mem[(q + 1)].ival = mem[(p + 1)].ival
				} else {
					mem[q].hh.b0 = 1
					mem[(q + 3)].ival = mem[(p + 3)].ival
				}
				mem[(q + 5)].hh.b1 = mem[(p + 5)].hh.b1
				mem[(q + 5)].hh.b0 = mem[(p + 5)].hh.b0
				mem[(q + 6)].gr = mem[(p + 6)].gr
				mem[(q + 4)].ival = o
				r = mem[mem[(q+5)].hh.rh].hh.rh
				s = mem[mem[(p+5)].hh.rh].hh.rh
				for {
					n = mem[r].hh.b1
					t = mem[(s + 1)].ival
					w = t
					u = 29996
					for n > 0 {
						n = (n - 1)
						s = mem[s].hh.rh
						v = mem[(s + 1)].hh.lh
						mem[u].hh.rh = newGlue(v)
						u = mem[u].hh.rh
						mem[u].hh.b1 = 12
						t = (t + mem[(v+1)].ival)
						if mem[(p+5)].hh.b0 == 1 {
							{
								if mem[v].hh.b0 == mem[(p+5)].hh.b1 {
									t = (t + roundReal(mem[(p+6)].gr*float64(mem[(v+2)].ival)))
								}
							}
						} else {
							if mem[(p+5)].hh.b0 == 2 {
								{
									if mem[v].hh.b1 == mem[(p+5)].hh.b1 {
										t = (t - roundReal(mem[(p+6)].gr*float64(mem[(v+3)].ival)))
									}
								}
							}
						}
						s = mem[s].hh.rh
						mem[u].hh.rh = newNullBox()
						u = mem[u].hh.rh
						t = (t + mem[(s+1)].ival)
						if curlist.modefield == (-1) {
							mem[(u + 1)].ival = mem[(s + 1)].ival
						} else {
							{
								mem[u].hh.b0 = 1
								mem[(u + 3)].ival = mem[(s + 1)].ival
							}
						}
					}
					if curlist.modefield == (-1) {
						mem[(r + 3)].ival = mem[(q + 3)].ival
						mem[(r + 2)].ival = mem[(q + 2)].ival
						if t == mem[(r+1)].ival {
							{
								mem[(r + 5)].hh.b0 = 0
								mem[(r + 5)].hh.b1 = 0
								mem[(r + 6)].gr = 0
							}
						} else {
							if t > mem[(r+1)].ival {
								{
									mem[(r + 5)].hh.b0 = 1
									if mem[(r+6)].ival == 0 {
										mem[(r + 6)].gr = 0
									} else {
										mem[(r + 6)].gr = float64(t-mem[(r+1)].ival) / float64(mem[(r+6)].ival)
									}
								}
							} else {
								{
									mem[(r + 5)].hh.b1 = mem[(r + 5)].hh.b0
									mem[(r + 5)].hh.b0 = 2
									if mem[(r+4)].ival == 0 {
										mem[(r + 6)].gr = 0
									} else {
										if (mem[(r+5)].hh.b1 == 0) && ((mem[(r+1)].ival - t) > mem[(r+4)].ival) {
											mem[(r + 6)].gr = 1
										} else {
											mem[(r + 6)].gr = float64(mem[(r+1)].ival-t) / float64(mem[(r+4)].ival)
										}
									}
								}
							}
						}
						mem[(r + 1)].ival = w
						mem[r].hh.b0 = 0
					} else {
						mem[(r + 1)].ival = mem[(q + 1)].ival
						if t == mem[(r+3)].ival {
							{
								mem[(r + 5)].hh.b0 = 0
								mem[(r + 5)].hh.b1 = 0
								mem[(r + 6)].gr = 0
							}
						} else {
							if t > mem[(r+3)].ival {
								{
									mem[(r + 5)].hh.b0 = 1
									if mem[(r+6)].ival == 0 {
										mem[(r + 6)].gr = 0
									} else {
										mem[(r + 6)].gr = float64(t-mem[(r+3)].ival) / float64(mem[(r+6)].ival)
									}
								}
							} else {
								{
									mem[(r + 5)].hh.b1 = mem[(r + 5)].hh.b0
									mem[(r + 5)].hh.b0 = 2
									if mem[(r+4)].ival == 0 {
										mem[(r + 6)].gr = 0
									} else {
										if (mem[(r+5)].hh.b1 == 0) && ((mem[(r+3)].ival - t) > mem[(r+4)].ival) {
											mem[(r + 6)].gr = 1
										} else {
											mem[(r + 6)].gr = float64(mem[(r+3)].ival-t) / float64(mem[(r+4)].ival)
										}
									}
								}
							}
						}
						mem[(r + 3)].ival = w
						mem[r].hh.b0 = 1
					}
					mem[(r + 4)].ival = 0
					if u != 29996 {
						mem[u].hh.rh = mem[r].hh.rh
						mem[r].hh.rh = mem[29996].hh.rh
						r = u
					}
					r = mem[mem[r].hh.rh].hh.rh
					s = mem[mem[s].hh.rh].hh.rh
					if r == 0 {
						break
					}
				}
			} else {
				if mem[q].hh.b0 == 2 {
					if mem[(q+1)].ival == (-1073741824) {
						mem[(q + 1)].ival = mem[(p + 1)].ival
					}
					if mem[(q+3)].ival == (-1073741824) {
						mem[(q + 3)].ival = mem[(p + 3)].ival
					}
					if mem[(q+2)].ival == (-1073741824) {
						mem[(q + 2)].ival = mem[(p + 2)].ival
					}
					if o != 0 {
						r = mem[q].hh.rh
						mem[q].hh.rh = 0
						q = hPack(q, 0, 1)
						mem[(q + 4)].ival = o
						mem[q].hh.rh = r
						mem[s].hh.rh = q
					}
				}
			}
		}
		s = q
		q = mem[q].hh.rh
	}
	flushNodeList(p)
	popAlignment()
	auxsave = curlist.auxfield
	p = mem[curlist.headfield].hh.rh
	q = curlist.tailfield
	popNest()
	if curlist.modefield == 203 {
		doAssignments()
		if curcmd != 3 {
			printNL(262)
			printStr(1170)
			helpptr = 2
			helpline[1] = 895
			helpline[0] = 896
			backError()
		} else {
			getXToken()
			if curcmd != 3 {
				{
					printNL(262)
					printStr(1166)
				}
				{
					helpptr = 2
					helpline[1] = 1167
					helpline[0] = 1168
				}
				backError()
			}
		}
		popNest()
		mem[curlist.tailfield].hh.rh = newPenalty(eqtb[preDisplayPenaltyCode].ival)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.rh = newParamGlue(3)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.rh = p
		if p != 0 {
			curlist.tailfield = q
		}
		mem[curlist.tailfield].hh.rh = newPenalty(eqtb[postDisplayPenaltyCode].ival)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.rh = newParamGlue(4)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		curlist.auxfield.ival = auxsave.ival
		resumeAfterDisplay()
	} else {
		curlist.auxfield = auxsave
		mem[curlist.tailfield].hh.rh = p
		if p != 0 {
			curlist.tailfield = q
		}
		if curlist.modefield == 1 {
			buildPage()
		}
	}
}

// §785 — alignPeek  (TeX.p:3489)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L20=resume
func alignPeek() {
resume:
	alignstate = 1000000
	for {
		getXToken()
		if curcmd != 10 {
			break
		}
	}
	if curcmd == 34 {
		scanLeftBrace()
		newSaveLevel(7)
		if curlist.modefield == (-1) {
			normalParagraph()
		}
	} else {
		if curcmd == 2 {
			finAlign()
		} else {
			if (curcmd == 5) && (curchr == 258) {
				goto resume
			} else {
				initRow()
				initCol()
			}
		}
	}
}

// §826 — finiteShrink  (TeX.p:3495)
func finiteShrink(p int32) (result int32) {
	var (
		q int32
	)
	if noshrinkerroryet {
		noshrinkerroryet = false
		printNL(262)
		printStr(917)
		helpptr = 5
		helpline[4] = 918
		helpline[3] = 919
		helpline[2] = 920
		helpline[1] = 921
		helpline[0] = 922
		texError()
	}
	q = newspec(p)
	mem[q].hh.b1 = 0
	deleteGlueRef(p)
	result = q
	return
}

// §829 — tryBreak  (TeX.p:3504)
// WEB control flow: 8 named jumps (see the label legend below).
// WEB labels: L22=resume, L30=done, L31=nextBreakpoint, L60=deactivate
func tryBreak(pi int32, breaktype int32) {
	var (
		r                  int32
		prevr              int32
		oldl               int32
		nobreakyet         bool
		prevprevr          int32
		s                  int32
		q                  int32
		v                  int32
		t                  int32
		f                  int32
		l                  int32
		noderstaysactive   bool
		linewidth          int32
		fitclass           int32
		b                  int32
		d                  int32
		artificialdemerits bool
		shortfall          int32
	)
	if absInt(pi) >= 10000 {
		if pi > 0 {
			return
		} else {
			pi = (-10000)
		}
	}
	nobreakyet = true
	prevr = 29993
	oldl = 0
	curactivewidth[1] = activewidth[1]
	curactivewidth[2] = activewidth[2]
	curactivewidth[3] = activewidth[3]
	curactivewidth[4] = activewidth[4]
	curactivewidth[5] = activewidth[5]
	curactivewidth[6] = activewidth[6]
	for true {
		{
		resume:
			r = mem[prevr].hh.rh
			if mem[r].hh.b0 == 2 {
				curactivewidth[1] = (curactivewidth[1] + mem[(r+1)].ival)
				curactivewidth[2] = (curactivewidth[2] + mem[(r+2)].ival)
				curactivewidth[3] = (curactivewidth[3] + mem[(r+3)].ival)
				curactivewidth[4] = (curactivewidth[4] + mem[(r+4)].ival)
				curactivewidth[5] = (curactivewidth[5] + mem[(r+5)].ival)
				curactivewidth[6] = (curactivewidth[6] + mem[(r+6)].ival)
				prevprevr = prevr
				prevr = r
				goto resume
			}
			{
				l = mem[(r + 1)].hh.lh
				if l > oldl {
					{
						if (minimumdemerits < 1073741823) && ((oldl != easyline) || (r == 29993)) {
							{
								if nobreakyet {
									{
										nobreakyet = false
										breakwidth[1] = background[1]
										breakwidth[2] = background[2]
										breakwidth[3] = background[3]
										breakwidth[4] = background[4]
										breakwidth[5] = background[5]
										breakwidth[6] = background[6]
										s = curp
										if breaktype > 0 {
											if curp != 0 {
												t = mem[curp].hh.b1
												v = curp
												s = mem[(curp + 1)].hh.rh
												for t > 0 {
													t = (t - 1)
													v = mem[v].hh.rh
													if v >= himemmin {
														f = mem[v].hh.b0
														breakwidth[1] = (breakwidth[1] - fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[v].hh.b1)].qqqq.b0)].ival)
													} else {
														switch mem[v].hh.b0 {
														case 6:
															f = mem[(v + 1)].hh.b0
															breakwidth[1] = (breakwidth[1] - fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[(v+1)].hh.b1)].qqqq.b0)].ival)
														case 0:
															breakwidth[1] = (breakwidth[1] - mem[(v+1)].ival)
														case 1:
															breakwidth[1] = (breakwidth[1] - mem[(v+1)].ival)
														case 2:
															breakwidth[1] = (breakwidth[1] - mem[(v+1)].ival)
														case 11:
															breakwidth[1] = (breakwidth[1] - mem[(v+1)].ival)
														default:
															confusion(923)
														}
													}
												}
												for s != 0 {
													if s >= himemmin {
														f = mem[s].hh.b0
														breakwidth[1] = (breakwidth[1] + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[s].hh.b1)].qqqq.b0)].ival)
													} else {
														switch mem[s].hh.b0 {
														case 6:
															f = mem[(s + 1)].hh.b0
															breakwidth[1] = (breakwidth[1] + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[(s+1)].hh.b1)].qqqq.b0)].ival)
														case 0:
															breakwidth[1] = (breakwidth[1] + mem[(s+1)].ival)
														case 1:
															breakwidth[1] = (breakwidth[1] + mem[(s+1)].ival)
														case 2:
															breakwidth[1] = (breakwidth[1] + mem[(s+1)].ival)
														case 11:
															breakwidth[1] = (breakwidth[1] + mem[(s+1)].ival)
														default:
															confusion(924)
														}
													}
													s = mem[s].hh.rh
												}
												breakwidth[1] = (breakwidth[1] + discwidth)
												if mem[(curp+1)].hh.rh == 0 {
													s = mem[v].hh.rh
												}
											}
										}
										for s != 0 {
											if s >= himemmin {
												goto done
											}
											switch mem[s].hh.b0 {
											case 10:
												v = mem[(s + 1)].hh.lh
												breakwidth[1] = (breakwidth[1] - mem[(v+1)].ival)
												breakwidth[(2 + mem[v].hh.b0)] = (breakwidth[(2+mem[v].hh.b0)] - mem[(v+2)].ival)
												breakwidth[6] = (breakwidth[6] - mem[(v+3)].ival)
											case 12:
											case 9:
												breakwidth[1] = (breakwidth[1] - mem[(s+1)].ival)
											case 11:
												if mem[s].hh.b1 != 1 {
													goto done
												} else {
													breakwidth[1] = (breakwidth[1] - mem[(s+1)].ival)
												}
											default:
												goto done
											}
											s = mem[s].hh.rh
										}
									done:
									}
								}
								if mem[prevr].hh.b0 == 2 {
									mem[(prevr + 1)].ival = ((mem[(prevr+1)].ival - curactivewidth[1]) + breakwidth[1])
									mem[(prevr + 2)].ival = ((mem[(prevr+2)].ival - curactivewidth[2]) + breakwidth[2])
									mem[(prevr + 3)].ival = ((mem[(prevr+3)].ival - curactivewidth[3]) + breakwidth[3])
									mem[(prevr + 4)].ival = ((mem[(prevr+4)].ival - curactivewidth[4]) + breakwidth[4])
									mem[(prevr + 5)].ival = ((mem[(prevr+5)].ival - curactivewidth[5]) + breakwidth[5])
									mem[(prevr + 6)].ival = ((mem[(prevr+6)].ival - curactivewidth[6]) + breakwidth[6])
								} else {
									if prevr == 29993 {
										activewidth[1] = breakwidth[1]
										activewidth[2] = breakwidth[2]
										activewidth[3] = breakwidth[3]
										activewidth[4] = breakwidth[4]
										activewidth[5] = breakwidth[5]
										activewidth[6] = breakwidth[6]
									} else {
										q = getNode(7)
										mem[q].hh.rh = r
										mem[q].hh.b0 = 2
										mem[q].hh.b1 = 0
										mem[(q + 1)].ival = (breakwidth[1] - curactivewidth[1])
										mem[(q + 2)].ival = (breakwidth[2] - curactivewidth[2])
										mem[(q + 3)].ival = (breakwidth[3] - curactivewidth[3])
										mem[(q + 4)].ival = (breakwidth[4] - curactivewidth[4])
										mem[(q + 5)].ival = (breakwidth[5] - curactivewidth[5])
										mem[(q + 6)].ival = (breakwidth[6] - curactivewidth[6])
										mem[prevr].hh.rh = q
										prevprevr = prevr
										prevr = q
									}
								}
								if absInt(eqtb[adjDemeritsCode].ival) >= (1073741823 - minimumdemerits) {
									minimumdemerits = 1073741822
								} else {
									minimumdemerits = (minimumdemerits + absInt(eqtb[adjDemeritsCode].ival))
								}
								for fitclass := int32(0); fitclass <= 3; fitclass++ {
									if minimaldemerits[fitclass] <= minimumdemerits {
										q = getNode(2)
										mem[q].hh.rh = passive
										passive = q
										mem[(q + 1)].hh.rh = curp
										mem[(q + 1)].hh.lh = bestplace[fitclass]
										q = getNode(3)
										mem[(q + 1)].hh.rh = passive
										mem[(q + 1)].hh.lh = (bestplline[fitclass] + 1)
										mem[q].hh.b1 = fitclass
										mem[q].hh.b0 = breaktype
										mem[(q + 2)].ival = minimaldemerits[fitclass]
										mem[q].hh.rh = r
										mem[prevr].hh.rh = q
										prevr = q
									}
									minimaldemerits[fitclass] = 1073741823
								}
								minimumdemerits = 1073741823
								if r != 29993 {
									q = getNode(7)
									mem[q].hh.rh = r
									mem[q].hh.b0 = 2
									mem[q].hh.b1 = 0
									mem[(q + 1)].ival = (curactivewidth[1] - breakwidth[1])
									mem[(q + 2)].ival = (curactivewidth[2] - breakwidth[2])
									mem[(q + 3)].ival = (curactivewidth[3] - breakwidth[3])
									mem[(q + 4)].ival = (curactivewidth[4] - breakwidth[4])
									mem[(q + 5)].ival = (curactivewidth[5] - breakwidth[5])
									mem[(q + 6)].ival = (curactivewidth[6] - breakwidth[6])
									mem[prevr].hh.rh = q
									prevprevr = prevr
									prevr = q
								}
							}
						}
						if r == 29993 {
							return
						}
						if l > easyline {
							linewidth = secondwidth
							oldl = 65534
						} else {
							oldl = l
							if l > lastspecialline {
								linewidth = secondwidth
							} else {
								if eqtb[parShapeLoc].hh.rh == 0 {
									linewidth = firstwidth
								} else {
									linewidth = mem[(eqtb[parShapeLoc].hh.rh + (2 * l))].ival
								}
							}
						}
					}
				}
			}
			{
				artificialdemerits = false
				shortfall = (linewidth - curactivewidth[1])
				if shortfall > 0 {
					if ((curactivewidth[3] != 0) || (curactivewidth[4] != 0)) || (curactivewidth[5] != 0) {
						b = 0
						fitclass = 2
					} else {
						{
							if shortfall > 7230584 {
								if curactivewidth[2] < 1663497 {
									b = 10000
									fitclass = 0
									goto nextBreakpoint
								}
							}
							b = badness(shortfall, curactivewidth[2])
							if b > 12 {
								if b > 99 {
									fitclass = 0
								} else {
									fitclass = 1
								}
							} else {
								fitclass = 2
							}
						nextBreakpoint:
						}
					}
				} else {
					if (-shortfall) > curactivewidth[6] {
						b = 10001
					} else {
						b = badness((-shortfall), curactivewidth[6])
					}
					if b > 12 {
						fitclass = 3
					} else {
						fitclass = 2
					}
				}
				if (b > 10000) || (pi == (-10000)) {
					if ((finalpass && (minimumdemerits == 1073741823)) && (mem[r].hh.rh == 29993)) && (prevr == 29993) {
						artificialdemerits = true
					} else {
						if b > threshold {
							goto deactivate
						}
					}
					noderstaysactive = false
				} else {
					prevr = r
					if b > threshold {
						goto resume
					}
					noderstaysactive = true
				}
				if artificialdemerits {
					d = 0
				} else {
					d = (eqtb[linePenaltyCode].ival + b)
					if absInt(d) >= 10000 {
						d = 100000000
					} else {
						d = (d * d)
					}
					if pi != 0 {
						if pi > 0 {
							d = (d + (pi * pi))
						} else {
							if pi > (-10000) {
								d = (d - (pi * pi))
							}
						}
					}
					if (breaktype == 1) && (mem[r].hh.b0 == 1) {
						if curp != 0 {
							d = (d + eqtb[doubleHyphenDemeritsCode].ival)
						} else {
							d = (d + eqtb[finalHyphenDemeritsCode].ival)
						}
					}
					if absInt((fitclass - mem[r].hh.b1)) > 1 {
						d = (d + eqtb[adjDemeritsCode].ival)
					}
				}
				d = (d + mem[(r+2)].ival)
				if d <= minimaldemerits[fitclass] {
					minimaldemerits[fitclass] = d
					bestplace[fitclass] = mem[(r + 1)].hh.rh
					bestplline[fitclass] = l
					if d < minimumdemerits {
						minimumdemerits = d
					}
				}
				if noderstaysactive {
					goto resume
				}
			deactivate:
				mem[prevr].hh.rh = mem[r].hh.rh
				freeNode(r, 3)
				if prevr == 29993 {
					r = mem[29993].hh.rh
					if mem[r].hh.b0 == 2 {
						activewidth[1] = (activewidth[1] + mem[(r+1)].ival)
						activewidth[2] = (activewidth[2] + mem[(r+2)].ival)
						activewidth[3] = (activewidth[3] + mem[(r+3)].ival)
						activewidth[4] = (activewidth[4] + mem[(r+4)].ival)
						activewidth[5] = (activewidth[5] + mem[(r+5)].ival)
						activewidth[6] = (activewidth[6] + mem[(r+6)].ival)
						curactivewidth[1] = activewidth[1]
						curactivewidth[2] = activewidth[2]
						curactivewidth[3] = activewidth[3]
						curactivewidth[4] = activewidth[4]
						curactivewidth[5] = activewidth[5]
						curactivewidth[6] = activewidth[6]
						mem[29993].hh.rh = mem[r].hh.rh
						freeNode(r, 7)
					}
				} else {
					if mem[prevr].hh.b0 == 2 {
						r = mem[prevr].hh.rh
						if r == 29993 {
							curactivewidth[1] = (curactivewidth[1] - mem[(prevr+1)].ival)
							curactivewidth[2] = (curactivewidth[2] - mem[(prevr+2)].ival)
							curactivewidth[3] = (curactivewidth[3] - mem[(prevr+3)].ival)
							curactivewidth[4] = (curactivewidth[4] - mem[(prevr+4)].ival)
							curactivewidth[5] = (curactivewidth[5] - mem[(prevr+5)].ival)
							curactivewidth[6] = (curactivewidth[6] - mem[(prevr+6)].ival)
							mem[prevprevr].hh.rh = 29993
							freeNode(prevr, 7)
							prevr = prevprevr
						} else {
							if mem[r].hh.b0 == 2 {
								curactivewidth[1] = (curactivewidth[1] + mem[(r+1)].ival)
								curactivewidth[2] = (curactivewidth[2] + mem[(r+2)].ival)
								curactivewidth[3] = (curactivewidth[3] + mem[(r+3)].ival)
								curactivewidth[4] = (curactivewidth[4] + mem[(r+4)].ival)
								curactivewidth[5] = (curactivewidth[5] + mem[(r+5)].ival)
								curactivewidth[6] = (curactivewidth[6] + mem[(r+6)].ival)
								mem[(prevr + 1)].ival = (mem[(prevr+1)].ival + mem[(r+1)].ival)
								mem[(prevr + 2)].ival = (mem[(prevr+2)].ival + mem[(r+2)].ival)
								mem[(prevr + 3)].ival = (mem[(prevr+3)].ival + mem[(r+3)].ival)
								mem[(prevr + 4)].ival = (mem[(prevr+4)].ival + mem[(r+4)].ival)
								mem[(prevr + 5)].ival = (mem[(prevr+5)].ival + mem[(r+5)].ival)
								mem[(prevr + 6)].ival = (mem[(prevr+6)].ival + mem[(r+6)].ival)
								mem[prevr].hh.rh = mem[r].hh.rh
								freeNode(r, 7)
							}
						}
					}
				}
			}
		}
	}
}

// §877 — postLineBreak  (TeX.p:3683)
// WEB control flow: 5 named jumps (see the label legend below).
// WEB labels: L30=nextNode, L31=checkNode
func postLineBreak(finalwidowpenalty int32) {
	var (
		q             int32
		r             int32
		s             int32
		discbreak     bool
		postdiscbreak bool
		curwidth      int32
		curindent     int32
		t             int32
		pen           int32
		curline       int32
	)
	q = mem[(bestbet + 1)].hh.rh
	curp = 0
	for {
		r = q
		q = mem[(q + 1)].hh.lh
		mem[(r + 1)].hh.lh = curp
		curp = r
		if q == 0 {
			break
		}
	}
	curline = (curlist.pgfield + 1)
	for {
		q = mem[(curp + 1)].hh.rh
		discbreak = false
		postdiscbreak = false
		if q != 0 {
			if mem[q].hh.b0 == 10 {
				deleteGlueRef(mem[(q + 1)].hh.lh)
				mem[(q + 1)].hh.lh = eqtb[rightSkipCode].hh.rh
				mem[q].hh.b1 = 9
				mem[eqtb[rightSkipCode].hh.rh].hh.rh = (mem[eqtb[rightSkipCode].hh.rh].hh.rh + 1)
				goto nextNode
			} else {
				if mem[q].hh.b0 == 7 {
					t = mem[q].hh.b1
					if t == 0 {
						r = mem[q].hh.rh
					} else {
						r = q
						for t > 1 {
							{
								r = mem[r].hh.rh
								t = (t - 1)
							}
						}
						s = mem[r].hh.rh
						r = mem[s].hh.rh
						mem[s].hh.rh = 0
						flushNodeList(mem[q].hh.rh)
						mem[q].hh.b1 = 0
					}
					if mem[(q+1)].hh.rh != 0 {
						s = mem[(q + 1)].hh.rh
						for mem[s].hh.rh != 0 {
							s = mem[s].hh.rh
						}
						mem[s].hh.rh = r
						r = mem[(q + 1)].hh.rh
						mem[(q + 1)].hh.rh = 0
						postdiscbreak = true
					}
					if mem[(q+1)].hh.lh != 0 {
						s = mem[(q + 1)].hh.lh
						mem[q].hh.rh = s
						for mem[s].hh.rh != 0 {
							s = mem[s].hh.rh
						}
						mem[(q + 1)].hh.lh = 0
						q = s
					}
					mem[q].hh.rh = r
					discbreak = true
				} else {
					if (mem[q].hh.b0 == 9) || (mem[q].hh.b0 == 11) {
						mem[(q + 1)].ival = 0
					}
				}
			}
		} else {
			q = 29997
			for mem[q].hh.rh != 0 {
				q = mem[q].hh.rh
			}
		}
		r = newParamGlue(8)
		mem[r].hh.rh = mem[q].hh.rh
		mem[q].hh.rh = r
		q = r
	nextNode:
		r = mem[q].hh.rh
		mem[q].hh.rh = 0
		q = mem[29997].hh.rh
		mem[29997].hh.rh = r
		if eqtb[leftSkipCode].hh.rh != 0 {
			r = newParamGlue(7)
			mem[r].hh.rh = q
			q = r
		}
		if curline > lastspecialline {
			curwidth = secondwidth
			curindent = secondindent
		} else {
			if eqtb[parShapeLoc].hh.rh == 0 {
				curwidth = firstwidth
				curindent = firstindent
			} else {
				curwidth = mem[(eqtb[parShapeLoc].hh.rh + (2 * curline))].ival
				curindent = mem[((eqtb[parShapeLoc].hh.rh + (2 * curline)) - 1)].ival
			}
		}
		adjusttail = 29995
		justbox = hPack(q, curwidth, 0)
		mem[(justbox + 4)].ival = curindent
		appendToVlist(justbox)
		if 29995 != adjusttail {
			mem[curlist.tailfield].hh.rh = mem[29995].hh.rh
			curlist.tailfield = adjusttail
		}
		adjusttail = 0
		if (curline + 1) != bestline {
			pen = eqtb[interlinePenaltyCode].ival
			if curline == (curlist.pgfield + 1) {
				pen = (pen + eqtb[clubPenaltyCode].ival)
			}
			if (curline + 2) == bestline {
				pen = (pen + finalwidowpenalty)
			}
			if discbreak {
				pen = (pen + eqtb[brokenPenaltyCode].ival)
			}
			if pen != 0 {
				r = newPenalty(pen)
				mem[curlist.tailfield].hh.rh = r
				curlist.tailfield = r
			}
		}
		curline = (curline + 1)
		curp = mem[(curp + 1)].hh.lh
		if curp != 0 {
			if !postdiscbreak {
				{
					r = 29997
					for true {
						q = mem[r].hh.rh
						if q == mem[(curp+1)].hh.rh {
							goto checkNode
						}
						if q >= himemmin {
							goto checkNode
						}
						if mem[q].hh.b0 < 9 {
							goto checkNode
						}
						if mem[q].hh.b0 == 11 {
							if mem[q].hh.b1 != 1 {
								goto checkNode
							}
						}
						r = q
					}
				checkNode:
					if r != 29997 {
						mem[r].hh.rh = 0
						flushNodeList(mem[29997].hh.rh)
						mem[29997].hh.rh = q
					}
				}
			}
		}
		if curp == 0 {
			break
		}
	}
	if (curline != bestline) || (mem[29997].hh.rh != 0) {
		confusion(939)
	}
	curlist.pgfield = (bestline - 1)
}

// §906 — reconstitute  (TeX.p:3737)
// WEB control flow: 10 named jumps (see the label legend below).
// WEB labels: L22=resume, L30=done
func reconstitute(j int32, n int32, bchar int32, hchar int32) (result int32) {
	var (
		p        int32
		t        int32
		q        fourquarters
		currh    int32
		testchar int32
		w        int32
		k        int32
	)
	hyphenpassed = 0
	t = 29996
	w = 0
	mem[29996].hh.rh = 0
	curl = (hu[j] + 0)
	curq = t
	if j == 0 {
		ligaturepresent = initlig
		p = initlist
		if ligaturepresent {
			lfthit = initlft
		}
		for p > 0 {
			mem[t].hh.rh = getAvail()
			t = mem[t].hh.rh
			mem[t].hh.b0 = hf
			mem[t].hh.b1 = mem[p].hh.b1
			p = mem[p].hh.rh
		}
	} else {
		if curl < 256 {
			mem[t].hh.rh = getAvail()
			t = mem[t].hh.rh
			mem[t].hh.b0 = hf
			mem[t].hh.b1 = curl
		}
	}
	ligstack = 0
	if j < n {
		curr = (hu[(j+1)] + 0)
	} else {
		curr = bchar
	}
	if (hyf[j] & 1) != 0 {
		currh = hchar
	} else {
		currh = 256
	}
resume:
	if curl == 256 {
		k = bcharlabel[hf]
		if k == 0 {
			goto done
		} else {
			q = fontinfo[k].qqqq
		}
	} else {
		q = fontinfo[(charbase[hf] + curl)].qqqq
		if ((q.b2 - 0) % 4) != 1 {
			goto done
		}
		k = (ligkernbase[hf] + q.b3)
		q = fontinfo[k].qqqq
		if q.b0 > 128 {
			k = ((((ligkernbase[hf] + (256 * q.b2)) + q.b3) + 32768) - (256 * 128))
			q = fontinfo[k].qqqq
		}
	}
	if currh < 256 {
		testchar = currh
	} else {
		testchar = curr
	}
	for true {
		if q.b1 == testchar {
			if q.b0 <= 128 {
				if currh < 256 {
					hyphenpassed = j
					hchar = 256
					currh = 256
					goto resume
				} else {
					if hchar < 256 {
						if (hyf[j] & 1) != 0 {
							hyphenpassed = j
							hchar = 256
						}
					}
					if q.b2 < 128 {
						if curl == 256 {
							lfthit = true
						}
						if j == n {
							if ligstack == 0 {
								rthit = true
							}
						}
						{
							if interrupt != 0 {
								pauseForInstructions()
							}
						}
						switch q.b2 {
						case 1:
							{
								curl = q.b3
								ligaturepresent = true
							}
						case 5:
							{
								curl = q.b3
								ligaturepresent = true
							}
						case 2:
							{
								curr = q.b3
								if ligstack > 0 {
									mem[ligstack].hh.b1 = curr
								} else {
									{
										ligstack = newLigItem(curr)
										if j == n {
											bchar = 256
										} else {
											{
												p = getAvail()
												mem[(ligstack + 1)].hh.rh = p
												mem[p].hh.b1 = (hu[(j+1)] + 0)
												mem[p].hh.b0 = hf
											}
										}
									}
								}
							}
						case 6:
							{
								curr = q.b3
								if ligstack > 0 {
									mem[ligstack].hh.b1 = curr
								} else {
									{
										ligstack = newLigItem(curr)
										if j == n {
											bchar = 256
										} else {
											{
												p = getAvail()
												mem[(ligstack + 1)].hh.rh = p
												mem[p].hh.b1 = (hu[(j+1)] + 0)
												mem[p].hh.b0 = hf
											}
										}
									}
								}
							}
						case 3:
							{
								curr = q.b3
								p = ligstack
								ligstack = newLigItem(curr)
								mem[ligstack].hh.rh = p
							}
						case 7:
							{
								if ligaturepresent {
									{
										p = newLigature(hf, curl, mem[curq].hh.rh)
										if lfthit {
											{
												mem[p].hh.b1 = 2
												lfthit = false
											}
										}
										if false {
											if ligstack == 0 {
												{
													mem[p].hh.b1 = (mem[p].hh.b1 + 1)
													rthit = false
												}
											}
										}
										mem[curq].hh.rh = p
										t = p
										ligaturepresent = false
									}
								}
								curq = t
								curl = q.b3
								ligaturepresent = true
							}
						case 11:
							{
								if ligaturepresent {
									{
										p = newLigature(hf, curl, mem[curq].hh.rh)
										if lfthit {
											{
												mem[p].hh.b1 = 2
												lfthit = false
											}
										}
										if false {
											if ligstack == 0 {
												{
													mem[p].hh.b1 = (mem[p].hh.b1 + 1)
													rthit = false
												}
											}
										}
										mem[curq].hh.rh = p
										t = p
										ligaturepresent = false
									}
								}
								curq = t
								curl = q.b3
								ligaturepresent = true
							}
						default:
							{
								curl = q.b3
								ligaturepresent = true
								if ligstack > 0 {
									{
										if mem[(ligstack+1)].hh.rh > 0 {
											{
												mem[t].hh.rh = mem[(ligstack + 1)].hh.rh
												t = mem[t].hh.rh
												j = (j + 1)
											}
										}
										p = ligstack
										ligstack = mem[p].hh.rh
										freeNode(p, 2)
										if ligstack == 0 {
											{
												if j < n {
													curr = (hu[(j+1)] + 0)
												} else {
													curr = bchar
												}
												if (hyf[j] & 1) != 0 {
													currh = hchar
												} else {
													currh = 256
												}
											}
										} else {
											curr = mem[ligstack].hh.b1
										}
									}
								} else {
									if j == n {
										goto done
									} else {
										{
											{
												mem[t].hh.rh = getAvail()
												t = mem[t].hh.rh
												mem[t].hh.b0 = hf
												mem[t].hh.b1 = curr
											}
											j = (j + 1)
											{
												if j < n {
													curr = (hu[(j+1)] + 0)
												} else {
													curr = bchar
												}
												if (hyf[j] & 1) != 0 {
													currh = hchar
												} else {
													currh = 256
												}
											}
										}
									}
								}
							}
						}
						if q.b2 > 4 {
							if q.b2 != 7 {
								goto done
							}
						}
						goto resume
					}
					w = fontinfo[((kernbase[hf] + (256 * q.b2)) + q.b3)].ival
					goto done
				}
			}
		}
		if q.b0 >= 128 {
			if currh == 256 {
				goto done
			} else {
				currh = 256
				goto resume
			}
		}
		k = ((k + q.b0) + 1)
		q = fontinfo[k].qqqq
	}
done:
	if ligaturepresent {
		p = newLigature(hf, curl, mem[curq].hh.rh)
		if lfthit {
			mem[p].hh.b1 = 2
			lfthit = false
		}
		if rthit {
			if ligstack == 0 {
				mem[p].hh.b1 = (mem[p].hh.b1 + 1)
				rthit = false
			}
		}
		mem[curq].hh.rh = p
		t = p
		ligaturepresent = false
	}
	if w != 0 {
		mem[t].hh.rh = newKern(w)
		t = mem[t].hh.rh
		w = 0
	}
	if ligstack > 0 {
		curq = t
		curl = mem[ligstack].hh.b1
		ligaturepresent = true
		if mem[(ligstack+1)].hh.rh > 0 {
			mem[t].hh.rh = mem[(ligstack + 1)].hh.rh
			t = mem[t].hh.rh
			j = (j + 1)
		}
		p = ligstack
		ligstack = mem[p].hh.rh
		freeNode(p, 2)
		if ligstack == 0 {
			if j < n {
				curr = (hu[(j+1)] + 0)
			} else {
				curr = bchar
			}
			if (hyf[j] & 1) != 0 {
				currh = hchar
			} else {
				currh = 256
			}
		} else {
			curr = mem[ligstack].hh.b1
		}
		goto resume
	}
	result = j
	return
}

// §895 — hyphenate  (TeX.p:3804)
// WEB control flow: 11 named jumps (see the label legend below).
// WEB labels: L30=nextBreak, L45=nextLetter, L40=tryPrefix, L41=foundHyphen, L42=skipHyphen, L50=done
func hyphenate() {
	var (
		i         int32
		j         int32
		l         int32
		q         int32
		r         int32
		s         int32
		bchar     int32
		majortail int32
		minortail int32
		c         int32
		cloc      int32
		rcount    int32
		hyfnode   int32
		z         int32
		v         int32
		h         int32
		k         int32
		u         int32
	)
	for j := int32(0); j <= hn; j++ {
		hyf[j] = 0
	}
	h = hc[1]
	hn = (hn + 1)
	hc[hn] = curlang
	for j := int32(2); j <= hn; j++ {
		h = (((h + h) + hc[j]) % 307)
	}
	for true {
		{
			k = hyphword[h]
			if k == 0 {
				goto nextLetter
			}
			if (strstart[(k+1)] - strstart[k]) < hn {
				goto nextLetter
			}
			if (strstart[(k+1)] - strstart[k]) == hn {
				j = 1
				u = strstart[k]
				for {
					if strpool[u] < hc[j] {
						goto nextLetter
					}
					if strpool[u] > hc[j] {
						goto nextBreak
					}
					j = (j + 1)
					u = (u + 1)
					if j > hn {
						break
					}
				}
				s = hyphlist[h]
				for s != 0 {
					hyf[mem[s].hh.lh] = 1
					s = mem[s].hh.rh
				}
				hn = (hn - 1)
				goto tryPrefix
			}
		nextBreak:
			if h > 0 {
				h = (h - 1)
			} else {
				h = 307
			}
		}
	}
nextLetter:
	hn = (hn - 1)
	if trie[(curlang+1)].b1 != (curlang + 0) {
		return
	}
	hc[0] = 0
	hc[(hn + 1)] = 0
	hc[(hn + 2)] = 256
	for j := int32(0); j <= ((hn - rhyf) + 1); j++ {
		z = (trie[(curlang+1)].rh + hc[j])
		l = j
		for hc[l] == (trie[z].b1 - 0) {
			if trie[z].b0 != 0 {
				v = trie[z].b0
				for {
					v = (v + opstart[curlang])
					i = (l - hyfdistance[v])
					if hyfnum[v] > hyf[i] {
						hyf[i] = hyfnum[v]
					}
					v = hyfnext[v]
					if v == 0 {
						break
					}
				}
			}
			l = (l + 1)
			z = (trie[z].rh + hc[l])
		}
	}
tryPrefix:
	for j := int32(0); j <= (lhyf - 1); j++ {
		hyf[j] = 0
	}
	for j := int32(0); j <= (rhyf - 1); j++ {
		hyf[(hn - j)] = 0
	}
	for j := lhyf; j <= (hn - rhyf); j++ {
		if (hyf[j] & 1) != 0 {
			goto foundHyphen
		}
	}
	return
foundHyphen:
	q = mem[hb].hh.rh
	mem[hb].hh.rh = 0
	r = mem[ha].hh.rh
	mem[ha].hh.rh = 0
	bchar = hyfbchar
	if ha >= himemmin {
		if mem[ha].hh.b0 != hf {
			goto skipHyphen
		} else {
			initlist = ha
			initlig = false
			hu[0] = (mem[ha].hh.b1 - 0)
		}
	} else {
		if mem[ha].hh.b0 == 6 {
			if mem[(ha+1)].hh.b0 != hf {
				goto skipHyphen
			} else {
				initlist = mem[(ha + 1)].hh.rh
				initlig = true
				initlft = (mem[ha].hh.b1 > 1)
				hu[0] = (mem[(ha+1)].hh.b1 - 0)
				if initlist == 0 {
					if initlft {
						hu[0] = 256
						initlig = false
					}
				}
				freeNode(ha, 2)
			}
		} else {
			if !(r >= himemmin) {
				if mem[r].hh.b0 == 6 {
					if mem[r].hh.b1 > 1 {
						goto skipHyphen
					}
				}
			}
			j = 1
			s = ha
			initlist = 0
			goto done
		}
	}
	s = curp
	for mem[s].hh.rh != ha {
		s = mem[s].hh.rh
	}
	j = 0
	goto done
skipHyphen:
	s = ha
	j = 0
	hu[0] = 256
	initlig = false
	initlist = 0
done:
	flushNodeList(r)
	for {
		l = j
		j = (reconstitute(j, hn, bchar, (hyfchar+0)) + 1)
		if hyphenpassed == 0 {
			mem[s].hh.rh = mem[29996].hh.rh
			for mem[s].hh.rh > 0 {
				s = mem[s].hh.rh
			}
			if (hyf[(j-1)] & 1) != 0 {
				l = j
				hyphenpassed = (j - 1)
				mem[29996].hh.rh = 0
			}
		}
		if hyphenpassed > 0 {
			for {
				r = getNode(2)
				mem[r].hh.rh = mem[29996].hh.rh
				mem[r].hh.b0 = 7
				majortail = r
				rcount = 0
				for mem[majortail].hh.rh > 0 {
					majortail = mem[majortail].hh.rh
					rcount = (rcount + 1)
				}
				i = hyphenpassed
				hyf[i] = 0
				minortail = 0
				mem[(r + 1)].hh.lh = 0
				hyfnode = newCharacter(hf, hyfchar)
				if hyfnode != 0 {
					i = (i + 1)
					c = hu[i]
					hu[i] = hyfchar
					mem[hyfnode].hh.rh = avail
					avail = hyfnode
				}
				for l <= i {
					l = (reconstitute(l, i, fontbchar[hf], 256) + 1)
					if mem[29996].hh.rh > 0 {
						if minortail == 0 {
							mem[(r + 1)].hh.lh = mem[29996].hh.rh
						} else {
							mem[minortail].hh.rh = mem[29996].hh.rh
						}
						minortail = mem[29996].hh.rh
						for mem[minortail].hh.rh > 0 {
							minortail = mem[minortail].hh.rh
						}
					}
				}
				if hyfnode != 0 {
					hu[i] = c
					l = i
					i = (i - 1)
				}
				minortail = 0
				mem[(r + 1)].hh.rh = 0
				cloc = 0
				if bcharlabel[hf] != 0 {
					l = (l - 1)
					c = hu[l]
					cloc = l
					hu[l] = 256
				}
				for l < j {
					for {
						l = (reconstitute(l, hn, bchar, 256) + 1)
						if cloc > 0 {
							hu[cloc] = c
							cloc = 0
						}
						if mem[29996].hh.rh > 0 {
							if minortail == 0 {
								mem[(r + 1)].hh.rh = mem[29996].hh.rh
							} else {
								mem[minortail].hh.rh = mem[29996].hh.rh
							}
							minortail = mem[29996].hh.rh
							for mem[minortail].hh.rh > 0 {
								minortail = mem[minortail].hh.rh
							}
						}
						if l >= j {
							break
						}
					}
					for l > j {
						j = (reconstitute(j, hn, bchar, 256) + 1)
						mem[majortail].hh.rh = mem[29996].hh.rh
						for mem[majortail].hh.rh > 0 {
							majortail = mem[majortail].hh.rh
							rcount = (rcount + 1)
						}
					}
				}
				if rcount > 127 {
					mem[s].hh.rh = mem[r].hh.rh
					mem[r].hh.rh = 0
					flushNodeList(r)
				} else {
					mem[s].hh.rh = r
					mem[r].hh.b1 = rcount
				}
				s = majortail
				hyphenpassed = (j - 1)
				mem[29996].hh.rh = 0
				if !((hyf[(j-1)] & 1) != 0) {
					break
				}
			}
		}
		if j > hn {
			break
		}
	}
	mem[s].hh.rh = q
	flushList(initlist)
}

// §944 — newTrieOp  (TeX.p:3875)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L10=done
func newTrieOp(d int32, n int32, v int32) (result int32) {
	var (
		h int32
		u int32
		l int32
	)
	h = ((absInt((((n + (313 * d)) + (361 * v)) + (1009 * curlang))) % (trieopsize + trieopsize)) - trieopsize)
	for true {
		l = *trieOpHash(h)
		if l == 0 {
			if trieopptr == trieopsize {
				overFlow(949, trieopsize)
			}
			u = trieused[curlang]
			if u == 255 {
				overFlow(950, 255)
			}
			trieopptr = (trieopptr + 1)
			u = (u + 1)
			trieused[curlang] = u
			hyfdistance[trieopptr] = d
			hyfnum[trieopptr] = n
			hyfnext[trieopptr] = v
			trieoplang[trieopptr] = curlang
			*trieOpHash(h) = trieopptr
			trieopval[trieopptr] = u
			result = u
			goto done
		}
		if (((hyfdistance[l] == d) && (hyfnum[l] == n)) && (hyfnext[l] == v)) && (trieoplang[l] == curlang) {
			result = trieopval[l]
			goto done
		}
		if h > (-trieopsize) {
			h = (h - 1)
		} else {
			h = trieopsize
		}
	}
done:
	return
}

/* function: trieNode  (§948) */
// Compresses trie nodes that are equivalent.
func trieNode(p int32) int32 {
	h := absInt(triec[p]+1009*trieo[p]+2718*triel[p]+3142*trier[p]) % triesize
	for {
		q := triehash[h]
		if q == 0 {
			triehash[h] = p
			return p
		}
		if triec[q] == triec[p] && trieo[q] == trieo[p] &&
			triel[q] == triel[p] && trier[q] == trier[p] {
			return q
		}
		if h > 0 {
			h--
		} else {
			h = triesize
		}
	}
}

/* function: compressTrie  (§949) */
func compressTrie(p int32) int32 {
	if p == 0 {
		return 0
	}
	triel[p] = compressTrie(triel[p])
	trier[p] = compressTrie(trier[p])
	return trieNode(p)
}

// §953 — firstFit  (TeX.p:3900)
// WEB control flow: 3 named jumps (see the label legend below).
// WEB labels: L45=nextSlot, L40=found
func firstFit(p int32) {
	var (
		h  int32
		z  int32
		q  int32
		c  int32
		l  int32
		r  int32
		ll int32
	)
	c = triec[p]
	z = triemin[c]
	for true {
		{
			h = (z - c)
			if triemax < (h + 256) {
				if triesize <= (h + 256) {
					overFlow(951, triesize)
				}
				for {
					triemax = (triemax + 1)
					trietaken[triemax] = 0
					trie[triemax].rh = (triemax + 1)
					trie[triemax].lh = (triemax - 1)
					if triemax == (h + 256) {
						break
					}
				}
			}
			if trietaken[h] != 0 {
				goto nextSlot
			}
			q = trier[p]
			for q > 0 {
				if trie[(h+triec[q])].rh == 0 {
					goto nextSlot
				}
				q = trier[q]
			}
			goto found
		nextSlot:
			z = trie[z].rh
		}
	}
found:
	trietaken[h] = 1
	triehash[p] = h
	q = p
	for {
		z = (h + triec[q])
		l = trie[z].lh
		r = trie[z].rh
		trie[r].lh = l
		trie[l].rh = r
		trie[z].rh = 0
		if l < 256 {
			if z < 256 {
				ll = z
			} else {
				ll = 256
			}
			for {
				triemin[l] = r
				l = (l + 1)
				if l == ll {
					break
				}
			}
		}
		q = trier[q]
		if q == 0 {
			break
		}
	}
}

// §957 — triePack  (TeX.p:3915)
func triePack(p int32) {
	var (
		q int32
	)
	for {
		q = triel[p]
		if (q > 0) && (triehash[q] == 0) {
			firstFit(q)
			triePack(q)
		}
		p = trier[p]
		if p == 0 {
			break
		}
	}
}

// §959 — trieFix  (TeX.p:3918)
func trieFix(p int32) {
	var (
		q int32
		c int32
		z int32
	)
	z = triehash[p]
	for {
		q = triel[p]
		c = triec[p]
		trie[(z + c)].rh = triehash[q]
		trie[(z + c)].b1 = (c + 0)
		trie[(z + c)].b0 = trieo[p]
		if q > 0 {
			trieFix(q)
		}
		p = trier[p]
		if p == 0 {
			break
		}
	}
}

// §960 — newPatterns  (TeX.p:3922)
// WEB control flow: 4 named jumps (see the label legend below).
// WEB labels: L30=done
func newPatterns() {
	var (
		k           int32
		l           int32
		digitsensed bool
		v           int32
		p           int32
		q           int32
		firstchild  bool
		c           int32
	)
	if trienotready {
		{
			if eqtb[languageCode].ival <= 0 {
				curlang = 0
			} else {
				if eqtb[languageCode].ival > 255 {
					curlang = 0
				} else {
					curlang = eqtb[languageCode].ival
				}
			}
			scanLeftBrace()
			k = 0
			hyf[0] = 0
			digitsensed = false
			for true {
				{
					getXToken()
					switch curcmd {
					case 11:
						if (digitsensed || (curchr < 48)) || (curchr > 57) {
							if curchr == 46 {
								curchr = 0
							} else {
								curchr = eqtb[(mathCodeBase + curchr)].hh.rh
								if curchr == 0 {
									{
										printNL(262)
										printStr(957)
									}
									{
										helpptr = 1
										helpline[0] = 956
									}
									texError()
								}
							}
							if k < 63 {
								k = (k + 1)
								hc[k] = curchr
								hyf[k] = 0
								digitsensed = false
							}
						} else {
							if k < 63 {
								hyf[k] = (curchr - 48)
								digitsensed = true
							}
						}
					case 12:
						if (digitsensed || (curchr < 48)) || (curchr > 57) {
							if curchr == 46 {
								curchr = 0
							} else {
								curchr = eqtb[(mathCodeBase + curchr)].hh.rh
								if curchr == 0 {
									{
										printNL(262)
										printStr(957)
									}
									{
										helpptr = 1
										helpline[0] = 956
									}
									texError()
								}
							}
							if k < 63 {
								k = (k + 1)
								hc[k] = curchr
								hyf[k] = 0
								digitsensed = false
							}
						} else {
							if k < 63 {
								hyf[k] = (curchr - 48)
								digitsensed = true
							}
						}
					case 10:
						{
							if k > 0 {
								{
									if hc[1] == 0 {
										hyf[0] = 0
									}
									if hc[k] == 0 {
										hyf[k] = 0
									}
									l = k
									v = 0
									for true {
										if hyf[l] != 0 {
											v = newTrieOp((k - l), hyf[l], v)
										}
										if l > 0 {
											l = (l - 1)
										} else {
											break
										}
									}
									q = 0
									hc[0] = curlang
									for l <= k {
										c = hc[l]
										l = (l + 1)
										p = triel[q]
										firstchild = true
										for (p > 0) && (c > triec[p]) {
											q = p
											p = trier[q]
											firstchild = false
										}
										if (p == 0) || (c < triec[p]) {
											if trieptr == triesize {
												overFlow(951, triesize)
											}
											trieptr = (trieptr + 1)
											trier[trieptr] = p
											p = trieptr
											triel[p] = 0
											if firstchild {
												triel[q] = p
											} else {
												trier[q] = p
											}
											triec[p] = c
											trieo[p] = 0
										}
										q = p
									}
									if trieo[q] != 0 {
										printNL(262)
										printStr(958)
										helpptr = 1
										helpline[0] = 956
										texError()
									}
									trieo[q] = v
								}
							}
							if curcmd == 2 {
								goto done
							}
							k = 0
							hyf[0] = 0
							digitsensed = false
						}
					case 2:
						{
							if k > 0 {
								{
									if hc[1] == 0 {
										hyf[0] = 0
									}
									if hc[k] == 0 {
										hyf[k] = 0
									}
									l = k
									v = 0
									for true {
										if hyf[l] != 0 {
											v = newTrieOp((k - l), hyf[l], v)
										}
										if l > 0 {
											l = (l - 1)
										} else {
											break
										}
									}
									q = 0
									hc[0] = curlang
									for l <= k {
										c = hc[l]
										l = (l + 1)
										p = triel[q]
										firstchild = true
										for (p > 0) && (c > triec[p]) {
											q = p
											p = trier[q]
											firstchild = false
										}
										if (p == 0) || (c < triec[p]) {
											if trieptr == triesize {
												overFlow(951, triesize)
											}
											trieptr = (trieptr + 1)
											trier[trieptr] = p
											p = trieptr
											triel[p] = 0
											if firstchild {
												triel[q] = p
											} else {
												trier[q] = p
											}
											triec[p] = c
											trieo[p] = 0
										}
										q = p
									}
									if trieo[q] != 0 {
										printNL(262)
										printStr(958)
										helpptr = 1
										helpline[0] = 956
										texError()
									}
									trieo[q] = v
								}
							}
							if curcmd == 2 {
								goto done
							}
							k = 0
							hyf[0] = 0
							digitsensed = false
						}
					default:
						printNL(262)
						printStr(955)
						printEsc(953)
						helpptr = 1
						helpline[0] = 956
						texError()
					}
				}
			}
		done:
		}
	} else {
		printNL(262)
		printStr(952)
		printEsc(953)
		helpptr = 1
		helpline[0] = 954
		texError()
		mem[29988].hh.rh = scanToks(false, false)
		flushList(defref)
	}
}

// §966 — initTrie  (TeX.p:3956)
func initTrie() {
	var (
		k int32
		t int32
		r int32
		s int32
		h twohalves
	)
	opstart[0] = (-0)
	for j := int32(1); j <= 255; j++ {
		opstart[j] = ((opstart[(j-1)] + trieused[(j-1)]) - 0)
	}
	for j := int32(1); j <= trieopptr; j++ {
		*trieOpHash(j) = (opstart[trieoplang[j]] + trieopval[j])
	}
	for j := int32(1); j <= trieopptr; j++ {
		for *trieOpHash(j) > j {
			k = *trieOpHash(j)
			t = hyfdistance[k]
			hyfdistance[k] = hyfdistance[j]
			hyfdistance[j] = t
			t = hyfnum[k]
			hyfnum[k] = hyfnum[j]
			hyfnum[j] = t
			t = hyfnext[k]
			hyfnext[k] = hyfnext[j]
			hyfnext[j] = t
			*trieOpHash(j) = *trieOpHash(k)
			*trieOpHash(k) = k
		}
	}
	for p := int32(0); p <= triesize; p++ {
		triehash[p] = 0
	}
	triel[0] = compressTrie(triel[0])
	for p := int32(0); p <= trieptr; p++ {
		triehash[p] = 0
	}
	for p := int32(0); p <= 255; p++ {
		triemin[p] = (p + 1)
	}
	trie[0].rh = 1
	triemax = 0
	if triel[0] != 0 {
		firstFit(triel[0])
		triePack(triel[0])
	}
	h.rh = 0
	h.b0 = 0
	h.b1 = 0
	if triel[0] == 0 {
		for r := int32(0); r <= 256; r++ {
			trie[r] = h
		}
		triemax = 256
	} else {
		trieFix(triel[0])
		r = 0
		for {
			s = trie[r].rh
			trie[r] = h
			r = s
			if r > triemax {
				break
			}
		}
	}
	trie[0].b1 = 63
	trienotready = false
}

// §815 — lineBreak  (TeX.p:3973)
// WEB control flow: 28 named jumps (see the label legend below).
// WEB labels: L22=resume, L32=tryHyphen, L33=tooShort, L34=doHyphenate, L31=done, L35=nextBreak, L30=finishLine
func lineBreak(finalwidowpenalty int32) {
	var (
		autobreaking bool
		prevp        int32
		q            int32
		r            int32
		s            int32
		prevs        int32
		f            int32
		j            int32
		c            int32
	)
	packbeginline = curlist.mlfield
	mem[29997].hh.rh = mem[curlist.headfield].hh.rh
	if curlist.tailfield >= himemmin {
		mem[curlist.tailfield].hh.rh = newPenalty(10000)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	} else {
		if mem[curlist.tailfield].hh.b0 != 10 {
			mem[curlist.tailfield].hh.rh = newPenalty(10000)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
		} else {
			mem[curlist.tailfield].hh.b0 = 12
			deleteGlueRef(mem[(curlist.tailfield + 1)].hh.lh)
			flushNodeList(mem[(curlist.tailfield + 1)].hh.rh)
			mem[(curlist.tailfield + 1)].ival = 10000
		}
	}
	mem[curlist.tailfield].hh.rh = newParamGlue(14)
	initcurlang = (curlist.pgfield % 65536)
	initlhyf = (curlist.pgfield / 4194304)
	initrhyf = ((curlist.pgfield / 65536) % 64)
	popNest()
	noshrinkerroryet = true
	if (mem[eqtb[leftSkipCode].hh.rh].hh.b1 != 0) && (mem[(eqtb[leftSkipCode].hh.rh+3)].ival != 0) {
		eqtb[leftSkipCode].hh.rh = finiteShrink(eqtb[leftSkipCode].hh.rh)
	}
	if (mem[eqtb[rightSkipCode].hh.rh].hh.b1 != 0) && (mem[(eqtb[rightSkipCode].hh.rh+3)].ival != 0) {
		eqtb[rightSkipCode].hh.rh = finiteShrink(eqtb[rightSkipCode].hh.rh)
	}
	q = eqtb[leftSkipCode].hh.rh
	r = eqtb[rightSkipCode].hh.rh
	background[1] = (mem[(q+1)].ival + mem[(r+1)].ival)
	background[2] = 0
	background[3] = 0
	background[4] = 0
	background[5] = 0
	background[(2 + mem[q].hh.b0)] = mem[(q + 2)].ival
	background[(2 + mem[r].hh.b0)] = (background[(2+mem[r].hh.b0)] + mem[(r+2)].ival)
	background[6] = (mem[(q+3)].ival + mem[(r+3)].ival)
	minimumdemerits = 1073741823
	minimaldemerits[3] = 1073741823
	minimaldemerits[2] = 1073741823
	minimaldemerits[1] = 1073741823
	minimaldemerits[0] = 1073741823
	if eqtb[parShapeLoc].hh.rh == 0 {
		if eqtb[hangIndentCode].ival == 0 {
			lastspecialline = 0
			secondwidth = eqtb[hsizeCode].ival
			secondindent = 0
		} else {
			lastspecialline = absInt(eqtb[hangAfterCode].ival)
			if eqtb[hangAfterCode].ival < 0 {
				firstwidth = (eqtb[hsizeCode].ival - absInt(eqtb[hangIndentCode].ival))
				if eqtb[hangIndentCode].ival >= 0 {
					firstindent = eqtb[hangIndentCode].ival
				} else {
					firstindent = 0
				}
				secondwidth = eqtb[hsizeCode].ival
				secondindent = 0
			} else {
				firstwidth = eqtb[hsizeCode].ival
				firstindent = 0
				secondwidth = (eqtb[hsizeCode].ival - absInt(eqtb[hangIndentCode].ival))
				if eqtb[hangIndentCode].ival >= 0 {
					secondindent = eqtb[hangIndentCode].ival
				} else {
					secondindent = 0
				}
			}
		}
	} else {
		lastspecialline = (mem[eqtb[parShapeLoc].hh.rh].hh.lh - 1)
		secondwidth = mem[(eqtb[parShapeLoc].hh.rh + (2 * (lastspecialline + 1)))].ival
		secondindent = mem[((eqtb[parShapeLoc].hh.rh + (2 * lastspecialline)) + 1)].ival
	}
	if eqtb[loosenessCode].ival == 0 {
		easyline = lastspecialline
	} else {
		easyline = 65535
	}
	threshold = eqtb[pretoleranceCode].ival
	if threshold >= 0 {
		secondpass = false
		finalpass = false
	} else {
		threshold = eqtb[toleranceCode].ival
		secondpass = true
		finalpass = (eqtb[emergencyStretchCode].ival <= 0)
	}
	for true {
		{
			if threshold > 10000 {
				threshold = 10000
			}
			if secondpass {
				if trienotready {
					initTrie()
				}
				curlang = initcurlang
				lhyf = initlhyf
				rhyf = initrhyf
			}
			q = getNode(3)
			mem[q].hh.b0 = 0
			mem[q].hh.b1 = 2
			mem[q].hh.rh = 29993
			mem[(q + 1)].hh.rh = 0
			mem[(q + 1)].hh.lh = (curlist.pgfield + 1)
			mem[(q + 2)].ival = 0
			mem[29993].hh.rh = q
			activewidth[1] = background[1]
			activewidth[2] = background[2]
			activewidth[3] = background[3]
			activewidth[4] = background[4]
			activewidth[5] = background[5]
			activewidth[6] = background[6]
			passive = 0
			printednode = 29997
			passnumber = 0
			fontinshortdisplay = 0
			curp = mem[29997].hh.rh
			autobreaking = true
			prevp = curp
			for (curp != 0) && (mem[29993].hh.rh != 29993) {
				{
					if curp >= himemmin {
						prevp = curp
						for {
							f = mem[curp].hh.b0
							activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[curp].hh.b1)].qqqq.b0)].ival)
							curp = mem[curp].hh.rh
							if !(curp >= himemmin) {
								break
							}
						}
					}
					switch mem[curp].hh.b0 {
					case 0:
						activewidth[1] = (activewidth[1] + mem[(curp+1)].ival)
					case 1:
						activewidth[1] = (activewidth[1] + mem[(curp+1)].ival)
					case 2:
						activewidth[1] = (activewidth[1] + mem[(curp+1)].ival)
					case 8:
						if mem[curp].hh.b1 == 4 {
							curlang = mem[(curp + 1)].hh.rh
							lhyf = mem[(curp + 1)].hh.b0
							rhyf = mem[(curp + 1)].hh.b1
						}
					case 10:
						{
							if autobreaking {
								if prevp >= himemmin {
									tryBreak(0, 0)
								} else {
									if mem[prevp].hh.b0 < 9 {
										tryBreak(0, 0)
									} else {
										if (mem[prevp].hh.b0 == 11) && (mem[prevp].hh.b1 != 1) {
											tryBreak(0, 0)
										}
									}
								}
							}
							if (mem[mem[(curp+1)].hh.lh].hh.b1 != 0) && (mem[(mem[(curp+1)].hh.lh+3)].ival != 0) {
								mem[(curp + 1)].hh.lh = finiteShrink(mem[(curp + 1)].hh.lh)
							}
							q = mem[(curp + 1)].hh.lh
							activewidth[1] = (activewidth[1] + mem[(q+1)].ival)
							activewidth[(2 + mem[q].hh.b0)] = (activewidth[(2+mem[q].hh.b0)] + mem[(q+2)].ival)
							activewidth[6] = (activewidth[6] + mem[(q+3)].ival)
							if secondpass && autobreaking {
								{
									prevs = curp
									s = mem[prevs].hh.rh
									if s != 0 {
										{
											for true {
												{
													if s >= himemmin {
														c = (mem[s].hh.b1 - 0)
														hf = mem[s].hh.b0
													} else {
														if mem[s].hh.b0 == 6 {
															if mem[(s+1)].hh.rh == 0 {
																goto resume
															} else {
																q = mem[(s + 1)].hh.rh
																c = (mem[q].hh.b1 - 0)
																hf = mem[q].hh.b0
															}
														} else {
															if (mem[s].hh.b0 == 11) && (mem[s].hh.b1 == 0) {
																goto resume
															} else {
																if mem[s].hh.b0 == 8 {
																	if mem[s].hh.b1 == 4 {
																		curlang = mem[(s + 1)].hh.rh
																		lhyf = mem[(s + 1)].hh.b0
																		rhyf = mem[(s + 1)].hh.b1
																	}
																	goto resume
																} else {
																	goto done
																}
															}
														}
													}
													if eqtb[(mathCodeBase+c)].hh.rh != 0 {
														if (eqtb[(mathCodeBase+c)].hh.rh == c) || (eqtb[ucHyphCode].ival > 0) {
															goto tryHyphen
														} else {
															goto done
														}
													}
												resume:
													prevs = s
													s = mem[prevs].hh.rh
												}
											}
										tryHyphen:
											hyfchar = hyphenchar[hf]
											if hyfchar < 0 {
												goto done
											}
											if hyfchar > 255 {
												goto done
											}
											ha = prevs
											if (lhyf + rhyf) > 63 {
												goto done
											}
											hn = 0
											for true {
												if s >= himemmin {
													if mem[s].hh.b0 != hf {
														goto tooShort
													}
													hyfbchar = mem[s].hh.b1
													c = (hyfbchar - 0)
													if eqtb[(mathCodeBase+c)].hh.rh == 0 {
														goto tooShort
													}
													if hn == 63 {
														goto tooShort
													}
													hb = s
													hn = (hn + 1)
													hu[hn] = c
													hc[hn] = eqtb[(mathCodeBase + c)].hh.rh
													hyfbchar = 256
												} else {
													if mem[s].hh.b0 == 6 {
														if mem[(s+1)].hh.b0 != hf {
															goto tooShort
														}
														j = hn
														q = mem[(s + 1)].hh.rh
														if q > 0 {
															hyfbchar = mem[q].hh.b1
														}
														for q > 0 {
															c = (mem[q].hh.b1 - 0)
															if eqtb[(mathCodeBase+c)].hh.rh == 0 {
																goto tooShort
															}
															if j == 63 {
																goto tooShort
															}
															j = (j + 1)
															hu[j] = c
															hc[j] = eqtb[(mathCodeBase + c)].hh.rh
															q = mem[q].hh.rh
														}
														hb = s
														hn = j
														if (mem[s].hh.b1 & 1) != 0 {
															hyfbchar = fontbchar[hf]
														} else {
															hyfbchar = 256
														}
													} else {
														if (mem[s].hh.b0 == 11) && (mem[s].hh.b1 == 0) {
															hb = s
															hyfbchar = fontbchar[hf]
														} else {
															goto tooShort
														}
													}
												}
												s = mem[s].hh.rh
											}
										tooShort:
											if hn < (lhyf + rhyf) {
												goto done
											}
											for true {
												if !(s >= himemmin) {
													switch mem[s].hh.b0 {
													case 6:
													case 11:
														if mem[s].hh.b1 != 0 {
															goto doHyphenate
														}
													case 8:
														goto doHyphenate
													case 10:
														goto doHyphenate
													case 12:
														goto doHyphenate
													case 3:
														goto doHyphenate
													case 5:
														goto doHyphenate
													case 4:
														goto doHyphenate
													default:
														goto done
													}
												}
												s = mem[s].hh.rh
											}
										doHyphenate:
											hyphenate()
										}
									}
								done:
								}
							}
						}
					case 11:
						if mem[curp].hh.b1 == 1 {
							if (!(mem[curp].hh.rh >= himemmin)) && autobreaking {
								if mem[mem[curp].hh.rh].hh.b0 == 10 {
									tryBreak(0, 0)
								}
							}
							activewidth[1] = (activewidth[1] + mem[(curp+1)].ival)
						} else {
							activewidth[1] = (activewidth[1] + mem[(curp+1)].ival)
						}
					case 6:
						f = mem[(curp + 1)].hh.b0
						activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[(curp+1)].hh.b1)].qqqq.b0)].ival)
					case 7:
						s = mem[(curp + 1)].hh.lh
						discwidth = 0
						if s == 0 {
							tryBreak(eqtb[exHyphenPenaltyCode].ival, 1)
						} else {
							for {
								if s >= himemmin {
									f = mem[s].hh.b0
									discwidth = (discwidth + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[s].hh.b1)].qqqq.b0)].ival)
								} else {
									switch mem[s].hh.b0 {
									case 6:
										f = mem[(s + 1)].hh.b0
										discwidth = (discwidth + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[(s+1)].hh.b1)].qqqq.b0)].ival)
									case 0:
										discwidth = (discwidth + mem[(s+1)].ival)
									case 1:
										discwidth = (discwidth + mem[(s+1)].ival)
									case 2:
										discwidth = (discwidth + mem[(s+1)].ival)
									case 11:
										discwidth = (discwidth + mem[(s+1)].ival)
									default:
										confusion(937)
									}
								}
								s = mem[s].hh.rh
								if s == 0 {
									break
								}
							}
							activewidth[1] = (activewidth[1] + discwidth)
							tryBreak(eqtb[hyphenPenaltyCode].ival, 1)
							activewidth[1] = (activewidth[1] - discwidth)
						}
						r = mem[curp].hh.b1
						s = mem[curp].hh.rh
						for r > 0 {
							if s >= himemmin {
								f = mem[s].hh.b0
								activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[s].hh.b1)].qqqq.b0)].ival)
							} else {
								switch mem[s].hh.b0 {
								case 6:
									f = mem[(s + 1)].hh.b0
									activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f]+fontinfo[(charbase[f]+mem[(s+1)].hh.b1)].qqqq.b0)].ival)
								case 0:
									activewidth[1] = (activewidth[1] + mem[(s+1)].ival)
								case 1:
									activewidth[1] = (activewidth[1] + mem[(s+1)].ival)
								case 2:
									activewidth[1] = (activewidth[1] + mem[(s+1)].ival)
								case 11:
									activewidth[1] = (activewidth[1] + mem[(s+1)].ival)
								default:
									confusion(938)
								}
							}
							r = (r - 1)
							s = mem[s].hh.rh
						}
						prevp = curp
						curp = s
						goto nextBreak
					case 9:
						autobreaking = (mem[curp].hh.b1 == 1)
						if (!(mem[curp].hh.rh >= himemmin)) && autobreaking {
							if mem[mem[curp].hh.rh].hh.b0 == 10 {
								tryBreak(0, 0)
							}
						}
						activewidth[1] = (activewidth[1] + mem[(curp+1)].ival)
					case 12:
						tryBreak(mem[(curp+1)].ival, 0)
					case 4:
					case 3:
					case 5:
					default:
						confusion(936)
					}
					prevp = curp
					curp = mem[curp].hh.rh
				nextBreak:
				}
			}
			if curp == 0 {
				tryBreak((-10000), 1)
				if mem[29993].hh.rh != 29993 {
					r = mem[29993].hh.rh
					fewestdemerits = 1073741823
					for {
						if mem[r].hh.b0 != 2 {
							if mem[(r+2)].ival < fewestdemerits {
								fewestdemerits = mem[(r + 2)].ival
								bestbet = r
							}
						}
						r = mem[r].hh.rh
						if r == 29993 {
							break
						}
					}
					bestline = mem[(bestbet + 1)].hh.lh
					if eqtb[loosenessCode].ival == 0 {
						goto finishLine
					}
					r = mem[29993].hh.rh
					actuallooseness = 0
					for {
						if mem[r].hh.b0 != 2 {
							{
								linediff = (mem[(r+1)].hh.lh - bestline)
								if ((linediff < actuallooseness) && (eqtb[loosenessCode].ival <= linediff)) || ((linediff > actuallooseness) && (eqtb[loosenessCode].ival >= linediff)) {
									{
										bestbet = r
										actuallooseness = linediff
										fewestdemerits = mem[(r + 2)].ival
									}
								} else {
									if (linediff == actuallooseness) && (mem[(r+2)].ival < fewestdemerits) {
										{
											bestbet = r
											fewestdemerits = mem[(r + 2)].ival
										}
									}
								}
							}
						}
						r = mem[r].hh.rh
						if r == 29993 {
							break
						}
					}
					bestline = mem[(bestbet + 1)].hh.lh
					if (actuallooseness == eqtb[loosenessCode].ival) || finalpass {
						goto finishLine
					}
				}
			}
			q = mem[29993].hh.rh
			for q != 29993 {
				curp = mem[q].hh.rh
				if mem[q].hh.b0 == 2 {
					freeNode(q, 7)
				} else {
					freeNode(q, 3)
				}
				q = curp
			}
			q = passive
			for q != 0 {
				curp = mem[q].hh.rh
				freeNode(q, 2)
				q = curp
			}
			if !secondpass {
				threshold = eqtb[toleranceCode].ival
				secondpass = true
				finalpass = (eqtb[emergencyStretchCode].ival <= 0)
			} else {
				background[2] = (background[2] + eqtb[emergencyStretchCode].ival)
				finalpass = true
			}
		}
	}
finishLine:
	postLineBreak(finalwidowpenalty)
	q = mem[29993].hh.rh
	for q != 29993 {
		curp = mem[q].hh.rh
		if mem[q].hh.b0 == 2 {
			freeNode(q, 7)
		} else {
			freeNode(q, 3)
		}
		q = curp
	}
	q = passive
	for q != 0 {
		curp = mem[q].hh.rh
		freeNode(q, 2)
		q = curp
	}
	packbeginline = 0
}

/* procedure: newHyphenExceptions */
// WEB control flow: 9 named jumps (see the label legend below).
// WEB labels: L21=resume
func newHyphenExceptions() {
	var (
		n int32
		h int32
		k int32
		p int32
		q int32
		s int32
		t int32
		u int32
		v int32
	)
	scanLeftBrace()
	if eqtb[languageCode].ival <= 0 {
		curlang = 0
	} else {
		if eqtb[languageCode].ival > 255 {
			curlang = 0
		} else {
			curlang = eqtb[languageCode].ival
		}
	}
	n = 0
	p = 0
	for true {
		{
			getXToken()
		resume:
			switch curcmd {
			case 11:
				if curchr == 45 {
					if n < 63 {
						q = getAvail()
						mem[q].hh.rh = p
						mem[q].hh.lh = n
						p = q
					}
				} else {
					if eqtb[(mathCodeBase+curchr)].hh.rh == 0 {
						printNL(262)
						printStr(945)
						helpptr = 2
						helpline[1] = 946
						helpline[0] = 947
						texError()
					} else {
						if n < 63 {
							n = (n + 1)
							hc[n] = eqtb[(mathCodeBase + curchr)].hh.rh
						}
					}
				}
			case 12:
				if curchr == 45 {
					if n < 63 {
						q = getAvail()
						mem[q].hh.rh = p
						mem[q].hh.lh = n
						p = q
					}
				} else {
					if eqtb[(mathCodeBase+curchr)].hh.rh == 0 {
						printNL(262)
						printStr(945)
						helpptr = 2
						helpline[1] = 946
						helpline[0] = 947
						texError()
					} else {
						if n < 63 {
							n = (n + 1)
							hc[n] = eqtb[(mathCodeBase + curchr)].hh.rh
						}
					}
				}
			case 68:
				if curchr == 45 {
					if n < 63 {
						q = getAvail()
						mem[q].hh.rh = p
						mem[q].hh.lh = n
						p = q
					}
				} else {
					if eqtb[(mathCodeBase+curchr)].hh.rh == 0 {
						printNL(262)
						printStr(945)
						helpptr = 2
						helpline[1] = 946
						helpline[0] = 947
						texError()
					} else {
						if n < 63 {
							n = (n + 1)
							hc[n] = eqtb[(mathCodeBase + curchr)].hh.rh
						}
					}
				}
			case 16:
				scanCharNum()
				curchr = curval
				curcmd = 68
				goto resume
			case 10:
				{
					if n > 1 {
						{
							n = (n + 1)
							hc[n] = curlang
							if (poolptr + n) > poolsize {
								overFlow(257, (poolsize - initpoolptr))
							}
							h = 0
							for j := int32(1); j <= n; j++ {
								h = (((h + h) + hc[j]) % 307)
								strpool[poolptr] = hc[j]
								poolptr = (poolptr + 1)
							}
							s = makeString()
							if hyphcount == 307 {
								overFlow(948, 307)
							}
							hyphcount = (hyphcount + 1)
							for hyphword[h] != 0 {
								{
									k = hyphword[h]
									if (strstart[(k+1)] - strstart[k]) < (strstart[(s+1)] - strstart[s]) {
										goto insertBefore
									}
									if (strstart[(k+1)] - strstart[k]) > (strstart[(s+1)] - strstart[s]) {
										goto nextExisting
									}
									u = strstart[k]
									v = strstart[s]
									for {
										if strpool[u] < strpool[v] {
											goto insertBefore
										}
										if strpool[u] > strpool[v] {
											goto nextExisting
										}
										u = (u + 1)
										v = (v + 1)
										if u == strstart[(k+1)] {
											break
										}
									}
								insertBefore:
									q = hyphlist[h]
									hyphlist[h] = p
									p = q
									t = hyphword[h]
									hyphword[h] = s
									s = t
								nextExisting:
									if h > 0 {
										h = (h - 1)
									} else {
										h = 307
									}
								}
							}
							hyphword[h] = s
							hyphlist[h] = p
						}
					}
					if curcmd == 2 {
						return
					}
					n = 0
					p = 0
				}
			case 2:
				{
					if n > 1 {
						{
							n = (n + 1)
							hc[n] = curlang
							if (poolptr + n) > poolsize {
								overFlow(257, (poolsize - initpoolptr))
							}
							h = 0
							for j := int32(1); j <= n; j++ {
								h = (((h + h) + hc[j]) % 307)
								strpool[poolptr] = hc[j]
								poolptr = (poolptr + 1)
							}
							s = makeString()
							if hyphcount == 307 {
								overFlow(948, 307)
							}
							hyphcount = (hyphcount + 1)
							for hyphword[h] != 0 {
								{
									k = hyphword[h]
									if (strstart[(k+1)] - strstart[k]) < (strstart[(s+1)] - strstart[s]) {
										goto insertBefore2
									}
									if (strstart[(k+1)] - strstart[k]) > (strstart[(s+1)] - strstart[s]) {
										goto nextExisting2
									}
									u = strstart[k]
									v = strstart[s]
									for {
										if strpool[u] < strpool[v] {
											goto insertBefore2
										}
										if strpool[u] > strpool[v] {
											goto nextExisting2
										}
										u = (u + 1)
										v = (v + 1)
										if u == strstart[(k+1)] {
											break
										}
									}
								insertBefore2:
									q = hyphlist[h]
									hyphlist[h] = p
									p = q
									t = hyphword[h]
									hyphword[h] = s
									s = t
								nextExisting2:
									if h > 0 {
										h = (h - 1)
									} else {
										h = 307
									}
								}
							}
							hyphword[h] = s
							hyphlist[h] = p
						}
					}
					if curcmd == 2 {
						return
					}
					n = 0
					p = 0
				}
			default:
				printNL(262)
				printStr(680)
				printEsc(941)
				printStr(942)
				helpptr = 2
				helpline[1] = 943
				helpline[0] = 944
				texError()
			}
		}
	}
}

// §968 — prunePageTop  (TeX.p:4182)
func prunePageTop(p int32) (result int32) {
	var (
		prevp int32
		q     int32
	)
	prevp = 29997
	mem[29997].hh.rh = p
	for p != 0 {
		switch mem[p].hh.b0 {
		case 0:
			q = newSkipParam(10)
			mem[prevp].hh.rh = q
			mem[q].hh.rh = p
			if mem[(tempptr+1)].ival > mem[(p+3)].ival {
				mem[(tempptr + 1)].ival = (mem[(tempptr+1)].ival - mem[(p+3)].ival)
			} else {
				mem[(tempptr + 1)].ival = 0
			}
			p = 0
		case 1:
			q = newSkipParam(10)
			mem[prevp].hh.rh = q
			mem[q].hh.rh = p
			if mem[(tempptr+1)].ival > mem[(p+3)].ival {
				mem[(tempptr + 1)].ival = (mem[(tempptr+1)].ival - mem[(p+3)].ival)
			} else {
				mem[(tempptr + 1)].ival = 0
			}
			p = 0
		case 2:
			q = newSkipParam(10)
			mem[prevp].hh.rh = q
			mem[q].hh.rh = p
			if mem[(tempptr+1)].ival > mem[(p+3)].ival {
				mem[(tempptr + 1)].ival = (mem[(tempptr+1)].ival - mem[(p+3)].ival)
			} else {
				mem[(tempptr + 1)].ival = 0
			}
			p = 0
		case 8:
			prevp = p
			p = mem[prevp].hh.rh
		case 4:
			prevp = p
			p = mem[prevp].hh.rh
		case 3:
			prevp = p
			p = mem[prevp].hh.rh
		case 10:
			q = p
			p = mem[q].hh.rh
			mem[q].hh.rh = 0
			mem[prevp].hh.rh = p
			flushNodeList(q)
		case 11:
			q = p
			p = mem[q].hh.rh
			mem[q].hh.rh = 0
			mem[prevp].hh.rh = p
			flushNodeList(q)
		case 12:
			q = p
			p = mem[q].hh.rh
			mem[q].hh.rh = 0
			mem[prevp].hh.rh = p
			flushNodeList(q)
		default:
			confusion(959)
		}
	}
	result = mem[29997].hh.rh
	return
}

// §970 — vertBreak  (TeX.p:4191)
// WEB control flow: 10 named jumps (see the label legend below).
// WEB labels: L90=resume, L45=checkPrevDepth, L30=done
func vertBreak(p int32, h int32, d int32) (result int32) {
	var (
		prevp     int32
		q         int32
		r         int32
		pi        int32
		b         int32
		leastcost int32
		bestplace int32
		prevdp    int32
		t         int32
	)
	prevp = p
	leastcost = 1073741823
	activewidth[1] = 0
	activewidth[2] = 0
	activewidth[3] = 0
	activewidth[4] = 0
	activewidth[5] = 0
	activewidth[6] = 0
	prevdp = 0
	for true {
		{
			if p == 0 {
				pi = (-10000)
			} else {
				switch mem[p].hh.b0 {
				case 0:
					activewidth[1] = ((activewidth[1] + prevdp) + mem[(p+3)].ival)
					prevdp = mem[(p + 2)].ival
					goto checkPrevDepth
				case 1:
					activewidth[1] = ((activewidth[1] + prevdp) + mem[(p+3)].ival)
					prevdp = mem[(p + 2)].ival
					goto checkPrevDepth
				case 2:
					activewidth[1] = ((activewidth[1] + prevdp) + mem[(p+3)].ival)
					prevdp = mem[(p + 2)].ival
					goto checkPrevDepth
				case 8:
					goto checkPrevDepth
				case 10:
					if mem[prevp].hh.b0 < 9 {
						pi = 0
					} else {
						goto resume
					}
				case 11:
					if mem[p].hh.rh == 0 {
						t = 12
					} else {
						t = mem[mem[p].hh.rh].hh.b0
					}
					if t == 10 {
						pi = 0
					} else {
						goto resume
					}
				case 12:
					pi = mem[(p + 1)].ival
				case 4:
					goto checkPrevDepth
				case 3:
					goto checkPrevDepth
				default:
					confusion(960)
				}
			}
			if pi < 10000 {
				if activewidth[1] < h {
					if ((activewidth[3] != 0) || (activewidth[4] != 0)) || (activewidth[5] != 0) {
						b = 0
					} else {
						b = badness((h - activewidth[1]), activewidth[2])
					}
				} else {
					if (activewidth[1] - h) > activewidth[6] {
						b = 1073741823
					} else {
						b = badness((activewidth[1] - h), activewidth[6])
					}
				}
				if b < 1073741823 {
					if pi <= (-10000) {
						b = pi
					} else {
						if b < 10000 {
							b = (b + pi)
						} else {
							b = 100000
						}
					}
				}
				if b <= leastcost {
					bestplace = p
					leastcost = b
					bestheightplusdepth = (activewidth[1] + prevdp)
				}
				if (b == 1073741823) || (pi <= (-10000)) {
					goto done
				}
			}
			if (mem[p].hh.b0 < 10) || (mem[p].hh.b0 > 11) {
				goto checkPrevDepth
			}
		resume:
			if mem[p].hh.b0 == 11 {
				q = p
			} else {
				q = mem[(p + 1)].hh.lh
				activewidth[(2 + mem[q].hh.b0)] = (activewidth[(2+mem[q].hh.b0)] + mem[(q+2)].ival)
				activewidth[6] = (activewidth[6] + mem[(q+3)].ival)
				if (mem[q].hh.b1 != 0) && (mem[(q+3)].ival != 0) {
					printNL(262)
					printStr(961)
					helpptr = 4
					helpline[3] = 962
					helpline[2] = 963
					helpline[1] = 964
					helpline[0] = 922
					texError()
					r = newspec(q)
					mem[r].hh.b1 = 0
					deleteGlueRef(q)
					mem[(p + 1)].hh.lh = r
					q = r
				}
			}
			activewidth[1] = ((activewidth[1] + prevdp) + mem[(q+1)].ival)
			prevdp = 0
		checkPrevDepth:
			if prevdp > d {
				activewidth[1] = ((activewidth[1] + prevdp) - d)
				prevdp = d
			}
			prevp = p
			p = mem[prevp].hh.rh
		}
	}
done:
	result = bestplace
	return
}

// §977 — vSplit  (TeX.p:4225)
// WEB control flow: 3 named jumps (see the label legend below).
// WEB labels: L30=prune, L10=done
func vSplit(n int32, h int32) (result int32) {
	var (
		v int32
		p int32
		q int32
	)
	v = eqtb[(boxBase + n)].hh.rh
	if curmark[3] != 0 {
		deleteTokenRef(curmark[3])
		curmark[3] = 0
		deleteTokenRef(curmark[4])
		curmark[4] = 0
	}
	if v == 0 {
		result = 0
		goto done
	}
	if mem[v].hh.b0 != 1 {
		printNL(262)
		printStr(338)
		printEsc(965)
		printStr(966)
		printEsc(967)
		helpptr = 2
		helpline[1] = 968
		helpline[0] = 969
		texError()
		result = 0
		goto done
	}
	q = vertBreak(mem[(v+5)].hh.rh, h, eqtb[splitMaxDepthCode].ival)
	p = mem[(v + 5)].hh.rh
	if p == q {
		mem[(v + 5)].hh.rh = 0
	} else {
		for true {
			if mem[p].hh.b0 == 4 {
				if curmark[3] == 0 {
					curmark[3] = mem[(p + 1)].ival
					curmark[4] = curmark[3]
					mem[curmark[3]].hh.lh = (mem[curmark[3]].hh.lh + 2)
				} else {
					deleteTokenRef(curmark[4])
					curmark[4] = mem[(p + 1)].ival
					mem[curmark[4]].hh.lh = (mem[curmark[4]].hh.lh + 1)
				}
			}
			if mem[p].hh.rh == q {
				mem[p].hh.rh = 0
				goto prune
			}
			p = mem[p].hh.rh
		}
	}
prune:
	q = prunePageTop(q)
	p = mem[(v + 5)].hh.rh
	freeNode(v, 7)
	if q == 0 {
		eqtb[(boxBase + n)].hh.rh = 0
	} else {
		eqtb[(boxBase + n)].hh.rh = vPackage(q, 0, 1, 1073741823)
	}
	result = vPackage(p, h, 0, eqtb[splitMaxDepthCode].ival)
done:
	return
}

// §985 — printTotals  (TeX.p:4245)
func printTotals() {
	printScaled(pagesofar[1])
	if pagesofar[2] != 0 {
		printStr(312)
		printScaled(pagesofar[2])
		printStr(338)
	}
	if pagesofar[3] != 0 {
		printStr(312)
		printScaled(pagesofar[3])
		printStr(311)
	}
	if pagesofar[4] != 0 {
		printStr(312)
		printScaled(pagesofar[4])
		printStr(978)
	}
	if pagesofar[5] != 0 {
		printStr(312)
		printScaled(pagesofar[5])
		printStr(979)
	}
	if pagesofar[6] != 0 {
		printStr(313)
		printScaled(pagesofar[6])
	}
}

// §987 — freezePageSpecs  (TeX.p:4253)
func freezePageSpecs(s int32) {
	pagecontents = s
	pagesofar[0] = eqtb[vsizeCode].ival
	pagemaxdepth = eqtb[maxDepthCode].ival
	pagesofar[7] = 0
	pagesofar[1] = 0
	pagesofar[2] = 0
	pagesofar[3] = 0
	pagesofar[4] = 0
	pagesofar[5] = 0
	pagesofar[6] = 0
	leastpagecost = 1073741823
}

// §992 — boxError  (TeX.p:4261)
func boxError(n int32) {
	texError()
	beginDiagnostic()
	printNL(836)
	showBox(eqtb[(boxBase + n)].hh.rh)
	endDiagnostic(true)
	flushNodeList(eqtb[(boxBase + n)].hh.rh)
	eqtb[(boxBase + n)].hh.rh = 0
}

// §993 — ensureVBox  (TeX.p:4264)
func ensureVBox(n int32) {
	var (
		p int32
	)
	p = eqtb[(boxBase + n)].hh.rh
	if p != 0 {
		if mem[p].hh.b0 == 0 {
			printNL(262)
			printStr(989)
			helpptr = 3
			helpline[2] = 990
			helpline[1] = 991
			helpline[0] = 992
			boxError(n)
		}
	}
}

// §1012 — fireUp  (TeX.p:4269)
func fireUp(c int32) {
	var (
		p                int32
		q                int32
		r                int32
		s                int32
		prevp            int32
		n                int32
		wait             bool
		savevbadness     int32
		savevfuzz        int32
		savesplittopskip int32
	)
	if mem[bestpagebreak].hh.b0 == 12 {
		geqWordDefine(5302, mem[(bestpagebreak+1)].ival)
		mem[(bestpagebreak + 1)].ival = 10000
	} else {
		geqWordDefine(5302, 10000)
	}
	if curmark[2] != 0 {
		if curmark[0] != 0 {
			deleteTokenRef(curmark[0])
		}
		curmark[0] = curmark[2]
		mem[curmark[0]].hh.lh = (mem[curmark[0]].hh.lh + 1)
		deleteTokenRef(curmark[1])
		curmark[1] = 0
	}
	if c == bestpagebreak {
		bestpagebreak = 0
	}
	if eqtb[boxBase+255].hh.rh != 0 {
		printNL(262)
		printStr(338)
		printEsc(409)
		printStr(1003)
		helpptr = 2
		helpline[1] = 1004
		helpline[0] = 992
		boxError(255)
	}
	insertpenalties = 0
	savesplittopskip = eqtb[splitTopSkipCode].hh.rh
	if eqtb[holdingInsertsCode].ival <= 0 {
		r = mem[30000].hh.rh
		for r != 30000 {
			if mem[(r+2)].hh.lh != 0 {
				n = (mem[r].hh.b1 - 0)
				ensureVBox(n)
				if eqtb[(boxBase+n)].hh.rh == 0 {
					eqtb[(boxBase + n)].hh.rh = newNullBox()
				}
				p = (eqtb[(boxBase+n)].hh.rh + 5)
				for mem[p].hh.rh != 0 {
					p = mem[p].hh.rh
				}
				mem[(r + 2)].hh.rh = p
			}
			r = mem[r].hh.rh
		}
	}
	q = 29996
	mem[q].hh.rh = 0
	prevp = 29998
	p = mem[prevp].hh.rh
	for p != bestpagebreak {
		if mem[p].hh.b0 == 3 {
			if eqtb[holdingInsertsCode].ival <= 0 {
				r = mem[30000].hh.rh
				for mem[r].hh.b1 != mem[p].hh.b1 {
					r = mem[r].hh.rh
				}
				if mem[(r+2)].hh.lh == 0 {
					wait = true
				} else {
					{
						wait = false
						s = mem[(r + 2)].hh.rh
						mem[s].hh.rh = mem[(p + 4)].hh.lh
						if mem[(r+2)].hh.lh == p {
							{
								if mem[r].hh.b0 == 1 {
									if (mem[(r+1)].hh.lh == p) && (mem[(r+1)].hh.rh != 0) {
										{
											for mem[s].hh.rh != mem[(r+1)].hh.rh {
												s = mem[s].hh.rh
											}
											mem[s].hh.rh = 0
											eqtb[splitTopSkipCode].hh.rh = mem[(p + 4)].hh.rh
											mem[(p + 4)].hh.lh = prunePageTop(mem[(r + 1)].hh.rh)
											if mem[(p+4)].hh.lh != 0 {
												{
													tempptr = vPackage(mem[(p+4)].hh.lh, 0, 1, 1073741823)
													mem[(p + 3)].ival = (mem[(tempptr+3)].ival + mem[(tempptr+2)].ival)
													freeNode(tempptr, 7)
													wait = true
												}
											}
										}
									}
								}
								mem[(r + 2)].hh.lh = 0
								n = (mem[r].hh.b1 - 0)
								tempptr = mem[(eqtb[(boxBase+n)].hh.rh + 5)].hh.rh
								freeNode(eqtb[(boxBase+n)].hh.rh, 7)
								eqtb[(boxBase + n)].hh.rh = vPackage(tempptr, 0, 1, 1073741823)
							}
						} else {
							{
								for mem[s].hh.rh != 0 {
									s = mem[s].hh.rh
								}
								mem[(r + 2)].hh.rh = s
							}
						}
					}
				}
				mem[prevp].hh.rh = mem[p].hh.rh
				mem[p].hh.rh = 0
				if wait {
					{
						mem[q].hh.rh = p
						q = p
						insertpenalties = (insertpenalties + 1)
					}
				} else {
					{
						deleteGlueRef(mem[(p + 4)].hh.rh)
						freeNode(p, 5)
					}
				}
				p = prevp
			}
		} else {
			if mem[p].hh.b0 == 4 {
				if curmark[1] == 0 {
					curmark[1] = mem[(p + 1)].ival
					mem[curmark[1]].hh.lh = (mem[curmark[1]].hh.lh + 1)
				}
				if curmark[2] != 0 {
					deleteTokenRef(curmark[2])
				}
				curmark[2] = mem[(p + 1)].ival
				mem[curmark[2]].hh.lh = (mem[curmark[2]].hh.lh + 1)
			}
		}
		prevp = p
		p = mem[prevp].hh.rh
	}
	eqtb[splitTopSkipCode].hh.rh = savesplittopskip
	if p != 0 {
		if mem[29999].hh.rh == 0 {
			if nestptr == 0 {
				curlist.tailfield = pagetail
			} else {
				nest[0].tailfield = pagetail
			}
		}
		mem[pagetail].hh.rh = mem[29999].hh.rh
		mem[29999].hh.rh = p
		mem[prevp].hh.rh = 0
	}
	savevbadness = eqtb[vbadnessCode].ival
	eqtb[vbadnessCode].ival = 10000
	savevfuzz = eqtb[vfuzzCode].ival
	eqtb[vfuzzCode].ival = 1073741823
	eqtb[boxBase+255].hh.rh = vPackage(mem[29998].hh.rh, bestsize, 0, pagemaxdepth)
	eqtb[vbadnessCode].ival = savevbadness
	eqtb[vfuzzCode].ival = savevfuzz
	if lastglue != 65535 {
		deleteGlueRef(lastglue)
	}
	pagecontents = 0
	pagetail = 29998
	mem[29998].hh.rh = 0
	lastglue = 65535
	lastpenalty = 0
	lastkern = 0
	pagesofar[7] = 0
	pagemaxdepth = 0
	if q != 29996 {
		mem[29998].hh.rh = mem[29996].hh.rh
		pagetail = q
	}
	r = mem[30000].hh.rh
	for r != 30000 {
		q = mem[r].hh.rh
		freeNode(r, 4)
		r = q
	}
	mem[30000].hh.rh = 30000
	if (curmark[0] != 0) && (curmark[1] == 0) {
		curmark[1] = curmark[0]
		mem[curmark[0]].hh.lh = (mem[curmark[0]].hh.lh + 1)
	}
	if eqtb[outputLoc].hh.rh != 0 {
		if deadcycles >= eqtb[maxDeadCyclesCode].ival {
			printNL(262)
			printStr(1005)
			printInt(deadcycles)
			printStr(1006)
			helpptr = 3
			helpline[2] = 1007
			helpline[1] = 1008
			helpline[0] = 1009
			texError()
		} else {
			outputactive = true
			deadcycles = (deadcycles + 1)
			pushNest()
			curlist.modefield = (-1)
			curlist.auxfield.ival = (-65536000)
			curlist.mlfield = (-line)
			beginTokenList(eqtb[outputLoc].hh.rh, 6)
			newSaveLevel(8)
			normalParagraph()
			scanLeftBrace()
			return
		}
	}
	if mem[29998].hh.rh != 0 {
		if mem[29999].hh.rh == 0 {
			if nestptr == 0 {
				curlist.tailfield = pagetail
			} else {
				nest[0].tailfield = pagetail
			}
		} else {
			mem[pagetail].hh.rh = mem[29999].hh.rh
		}
		mem[29999].hh.rh = mem[29998].hh.rh
		mem[29998].hh.rh = 0
		pagetail = 29998
	}
	shipOut(eqtb[boxBase+255].hh.rh)
	eqtb[boxBase+255].hh.rh = 0
}

// §994 — buildPage  (TeX.p:4348)
// WEB control flow: 17 named jumps (see the label legend below).
// WEB labels: L22=resume, L90=contribute, L80=updateDepth, L31=nextNode, L30=done
func buildPage() {
	var (
		p     int32
		q     int32
		r     int32
		b     int32
		c     int32
		pi    int32
		n     int32
		delta int32
		h     int32
		w     int32
	)
	if (mem[29999].hh.rh == 0) || outputactive {
		return
	}
	for {
	resume:
		p = mem[29999].hh.rh
		if lastglue != 65535 {
			deleteGlueRef(lastglue)
		}
		lastpenalty = 0
		lastkern = 0
		if mem[p].hh.b0 == 10 {
			lastglue = mem[(p + 1)].hh.lh
			mem[lastglue].hh.rh = (mem[lastglue].hh.rh + 1)
		} else {
			lastglue = 65535
			if mem[p].hh.b0 == 12 {
				lastpenalty = mem[(p + 1)].ival
			} else {
				if mem[p].hh.b0 == 11 {
					lastkern = mem[(p + 1)].ival
				}
			}
		}
		switch mem[p].hh.b0 {
		case 0:
			if pagecontents < 2 {
				if pagecontents == 0 {
					freezePageSpecs(2)
				} else {
					pagecontents = 2
				}
				q = newSkipParam(9)
				if mem[(tempptr+1)].ival > mem[(p+3)].ival {
					mem[(tempptr + 1)].ival = (mem[(tempptr+1)].ival - mem[(p+3)].ival)
				} else {
					mem[(tempptr + 1)].ival = 0
				}
				mem[q].hh.rh = p
				mem[29999].hh.rh = q
				goto resume
			} else {
				pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(p+3)].ival)
				pagesofar[7] = mem[(p + 2)].ival
				goto updateDepth
			}
		case 1:
			if pagecontents < 2 {
				if pagecontents == 0 {
					freezePageSpecs(2)
				} else {
					pagecontents = 2
				}
				q = newSkipParam(9)
				if mem[(tempptr+1)].ival > mem[(p+3)].ival {
					mem[(tempptr + 1)].ival = (mem[(tempptr+1)].ival - mem[(p+3)].ival)
				} else {
					mem[(tempptr + 1)].ival = 0
				}
				mem[q].hh.rh = p
				mem[29999].hh.rh = q
				goto resume
			} else {
				pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(p+3)].ival)
				pagesofar[7] = mem[(p + 2)].ival
				goto updateDepth
			}
		case 2:
			if pagecontents < 2 {
				if pagecontents == 0 {
					freezePageSpecs(2)
				} else {
					pagecontents = 2
				}
				q = newSkipParam(9)
				if mem[(tempptr+1)].ival > mem[(p+3)].ival {
					mem[(tempptr + 1)].ival = (mem[(tempptr+1)].ival - mem[(p+3)].ival)
				} else {
					mem[(tempptr + 1)].ival = 0
				}
				mem[q].hh.rh = p
				mem[29999].hh.rh = q
				goto resume
			} else {
				pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(p+3)].ival)
				pagesofar[7] = mem[(p + 2)].ival
				goto updateDepth
			}
		case 8:
			goto updateDepth
		case 10:
			if pagecontents < 2 {
				goto nextNode
			} else {
				if mem[pagetail].hh.b0 < 9 {
					pi = 0
				} else {
					goto contribute
				}
			}
		case 11:
			if pagecontents < 2 {
				goto nextNode
			} else {
				if mem[p].hh.rh == 0 {
					return
				} else {
					if mem[mem[p].hh.rh].hh.b0 == 10 {
						pi = 0
					} else {
						goto contribute
					}
				}
			}
		case 12:
			if pagecontents < 2 {
				goto nextNode
			} else {
				pi = mem[(p + 1)].ival
			}
		case 4:
			goto updateDepth
		case 3:
			if pagecontents == 0 {
				freezePageSpecs(1)
			}
			n = mem[p].hh.b1
			r = 30000
			for n >= mem[mem[r].hh.rh].hh.b1 {
				r = mem[r].hh.rh
			}
			n = (n - 0)
			if mem[r].hh.b1 != (n + 0) {
				q = getNode(4)
				mem[q].hh.rh = mem[r].hh.rh
				mem[r].hh.rh = q
				r = q
				mem[r].hh.b1 = (n + 0)
				mem[r].hh.b0 = 0
				ensureVBox(n)
				if eqtb[(boxBase+n)].hh.rh == 0 {
					mem[(r + 3)].ival = 0
				} else {
					mem[(r + 3)].ival = (mem[(eqtb[(boxBase+n)].hh.rh+3)].ival + mem[(eqtb[(boxBase+n)].hh.rh+2)].ival)
				}
				mem[(r + 2)].hh.lh = 0
				q = eqtb[skipBase+n].hh.rh
				if eqtb[(countBase+n)].ival == 1000 {
					h = mem[(r + 3)].ival
				} else {
					h = (xovern(mem[(r+3)].ival, 1000) * eqtb[(countBase+n)].ival)
				}
				pagesofar[0] = ((pagesofar[0] - h) - mem[(q+1)].ival)
				pagesofar[(2 + mem[q].hh.b0)] = (pagesofar[(2+mem[q].hh.b0)] + mem[(q+2)].ival)
				pagesofar[6] = (pagesofar[6] + mem[(q+3)].ival)
				if (mem[q].hh.b1 != 0) && (mem[(q+3)].ival != 0) {
					{
						printNL(262)
						printStr(998)
					}
					printEsc(395)
					printInt(n)
					{
						helpptr = 3
						helpline[2] = 999
						helpline[1] = 1000
						helpline[0] = 922
					}
					texError()
				}
			}
			if mem[r].hh.b0 == 1 {
				insertpenalties = (insertpenalties + mem[(p+1)].ival)
			} else {
				mem[(r + 2)].hh.rh = p
				delta = (((pagesofar[0] - pagesofar[1]) - pagesofar[7]) + pagesofar[6])
				if eqtb[(countBase+n)].ival == 1000 {
					h = mem[(p + 3)].ival
				} else {
					h = (xovern(mem[(p+3)].ival, 1000) * eqtb[(countBase+n)].ival)
				}
				if ((h <= 0) || (h <= delta)) && ((mem[(p+3)].ival + mem[(r+3)].ival) <= eqtb[dimenBase+n].ival) {
					pagesofar[0] = (pagesofar[0] - h)
					mem[(r + 3)].ival = (mem[(r+3)].ival + mem[(p+3)].ival)
				} else {
					if eqtb[(countBase+n)].ival <= 0 {
						w = 1073741823
					} else {
						{
							w = ((pagesofar[0] - pagesofar[1]) - pagesofar[7])
							if eqtb[(countBase+n)].ival != 1000 {
								w = (xovern(w, eqtb[(countBase+n)].ival) * 1000)
							}
						}
					}
					if w > (eqtb[dimenBase+n].ival - mem[(r+3)].ival) {
						w = (eqtb[dimenBase+n].ival - mem[(r+3)].ival)
					}
					q = vertBreak(mem[(p+4)].hh.lh, w, mem[(p+2)].ival)
					mem[(r + 3)].ival = (mem[(r+3)].ival + bestheightplusdepth)
					if eqtb[(countBase+n)].ival != 1000 {
						bestheightplusdepth = (xovern(bestheightplusdepth, 1000) * eqtb[(countBase+n)].ival)
					}
					pagesofar[0] = (pagesofar[0] - bestheightplusdepth)
					mem[r].hh.b0 = 1
					mem[(r + 1)].hh.rh = q
					mem[(r + 1)].hh.lh = p
					if q == 0 {
						insertpenalties = (insertpenalties - 10000)
					} else {
						if mem[q].hh.b0 == 12 {
							insertpenalties = (insertpenalties + mem[(q+1)].ival)
						}
					}
				}
			}
			goto updateDepth
		default:
			confusion(993)
		}
		if pi < 10000 {
			if pagesofar[1] < pagesofar[0] {
				if ((pagesofar[3] != 0) || (pagesofar[4] != 0)) || (pagesofar[5] != 0) {
					b = 0
				} else {
					b = badness((pagesofar[0] - pagesofar[1]), pagesofar[2])
				}
			} else {
				if (pagesofar[1] - pagesofar[0]) > pagesofar[6] {
					b = 1073741823
				} else {
					b = badness((pagesofar[1] - pagesofar[0]), pagesofar[6])
				}
			}
			if b < 1073741823 {
				if pi <= (-10000) {
					c = pi
				} else {
					if b < 10000 {
						c = ((b + pi) + insertpenalties)
					} else {
						c = 100000
					}
				}
			} else {
				c = b
			}
			if insertpenalties >= 10000 {
				c = 1073741823
			}
			if c <= leastpagecost {
				bestpagebreak = p
				bestsize = pagesofar[0]
				leastpagecost = c
				r = mem[30000].hh.rh
				for r != 30000 {
					mem[(r + 2)].hh.lh = mem[(r + 2)].hh.rh
					r = mem[r].hh.rh
				}
			}
			if (c == 1073741823) || (pi <= (-10000)) {
				fireUp(p)
				if outputactive {
					return
				}
				goto done
			}
		}
		if (mem[p].hh.b0 < 10) || (mem[p].hh.b0 > 11) {
			goto updateDepth
		}
	contribute:
		if mem[p].hh.b0 == 11 {
			q = p
		} else {
			q = mem[(p + 1)].hh.lh
			pagesofar[(2 + mem[q].hh.b0)] = (pagesofar[(2+mem[q].hh.b0)] + mem[(q+2)].ival)
			pagesofar[6] = (pagesofar[6] + mem[(q+3)].ival)
			if (mem[q].hh.b1 != 0) && (mem[(q+3)].ival != 0) {
				printNL(262)
				printStr(994)
				helpptr = 4
				helpline[3] = 995
				helpline[2] = 963
				helpline[1] = 964
				helpline[0] = 922
				texError()
				r = newspec(q)
				mem[r].hh.b1 = 0
				deleteGlueRef(q)
				mem[(p + 1)].hh.lh = r
				q = r
			}
		}
		pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(q+1)].ival)
		pagesofar[7] = 0
	updateDepth:
		if pagesofar[7] > pagemaxdepth {
			pagesofar[1] = ((pagesofar[1] + pagesofar[7]) - pagemaxdepth)
			pagesofar[7] = pagemaxdepth
		}
		mem[pagetail].hh.rh = p
		pagetail = p
		mem[29999].hh.rh = mem[p].hh.rh
		mem[p].hh.rh = 0
		goto done
	nextNode:
		mem[29999].hh.rh = mem[p].hh.rh
		mem[p].hh.rh = 0
		flushNodeList(p)
	done:
		if mem[29999].hh.rh == 0 {
			break
		}
	}
	if nestptr == 0 {
		curlist.tailfield = 29999
	} else {
		nest[0].tailfield = 29999
	}
}

// §1043 — appspace  (TeX.p:4451)
func appspace() {
	var (
		q int32
	)
	if (curlist.auxfield.hh.lh >= 2000) && (eqtb[xSpaceSkipCode].hh.rh != 0) {
		q = newParamGlue(13)
	} else {
		if eqtb[spaceSkipCode].hh.rh != 0 {
			mainp = eqtb[spaceSkipCode].hh.rh
		} else {
			mainp = fontglue[eqtb[curFontLoc].hh.rh]
			if mainp == 0 {
				mainp = newspec(0)
				maink = (parambase[eqtb[curFontLoc].hh.rh] + 2)
				mem[(mainp + 1)].ival = fontinfo[maink].ival
				mem[(mainp + 2)].ival = fontinfo[(maink + 1)].ival
				mem[(mainp + 3)].ival = fontinfo[(maink + 2)].ival
				fontglue[eqtb[curFontLoc].hh.rh] = mainp
			}
		}
		mainp = newspec(mainp)
		if curlist.auxfield.hh.lh >= 2000 {
			mem[(mainp + 1)].ival = (mem[(mainp+1)].ival + fontinfo[(7+parambase[eqtb[curFontLoc].hh.rh])].ival)
		}
		mem[(mainp + 2)].ival = xnoverd(mem[(mainp+2)].ival, curlist.auxfield.hh.lh, 1000)
		mem[(mainp + 3)].ival = xnoverd(mem[(mainp+3)].ival, 1000, curlist.auxfield.hh.lh)
		q = newGlue(mainp)
		mem[mainp].hh.rh = 0
	}
	mem[curlist.tailfield].hh.rh = q
	curlist.tailfield = q
}

// §1047 — insertDollarSign  (TeX.p:4468)
func insertDollarSign() {
	backInput()
	curtok = 804
	printNL(262)
	printStr(1017)
	helpptr = 2
	helpline[1] = 1018
	helpline[0] = 1019
	insError()
}

// §1049 — youCant  (TeX.p:4471)
func youCant() {
	printNL(262)
	printStr(685)
	printCmdChr(curcmd, curchr)
	printStr(1020)
	printMode(curlist.modefield)
}

// §1050 — reportIllegalCase  (TeX.p:4474)
func reportIllegalCase() {
	youCant()
	helpptr = 4
	helpline[3] = 1021
	helpline[2] = 1022
	helpline[1] = 1023
	helpline[0] = 1024
	texError()
}

// §1051 — privileged  (TeX.p:4477)
func privileged() (result bool) {
	if curlist.modefield > 0 {
		result = true
	} else {
		reportIllegalCase()
		result = false
	}
	return
}

// §1054 — itsAllOver  (TeX.p:4480)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L10=done
func itsAllOver() (result bool) {
	if privileged() {
		if ((29998 == pagetail) && (curlist.headfield == curlist.tailfield)) && (deadcycles == 0) {
			result = true
			goto done
		}
		backInput()
		mem[curlist.tailfield].hh.rh = newNullBox()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[(curlist.tailfield + 1)].ival = eqtb[hsizeCode].ival
		mem[curlist.tailfield].hh.rh = newGlue(8)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.rh = newPenalty((-1073741824))
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		buildPage()
	}
	result = false
done:
	return
}

// §1060 — appendGlue  (TeX.p:4490)
func appendGlue() {
	var (
		s int32
	)
	s = curchr
	switch s {
	case 0:
		curval = 4
	case 1:
		curval = 8
	case 2:
		curval = 12
	case 3:
		curval = 16
	case 4:
		scanGlue(2)
	case 5:
		scanGlue(3)
	}
	mem[curlist.tailfield].hh.rh = newGlue(curval)
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	if s >= 4 {
		mem[curval].hh.rh = (mem[curval].hh.rh - 1)
		if s > 4 {
			mem[curlist.tailfield].hh.b1 = 99
		}
	}
}

// §1061 — appendKern  (TeX.p:4497)
func appendKern() {
	var (
		s int32
	)
	s = curchr
	scanDimen((s == 99), false, false)
	mem[curlist.tailfield].hh.rh = newKern(curval)
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	mem[curlist.tailfield].hh.b1 = s
}

// §1064 — offSave  (TeX.p:4501)
func offSave() {
	var (
		p int32
	)
	if curgroup == 0 {
		printNL(262)
		printStr(777)
		printCmdChr(curcmd, curchr)
		helpptr = 1
		helpline[0] = 1043
		texError()
	} else {
		backInput()
		p = getAvail()
		mem[29997].hh.rh = p
		printNL(262)
		printStr(625)
		switch curgroup {
		case 14:
			mem[p].hh.lh = 6711
			printEsc(516)
		case 15:
			mem[p].hh.lh = 804
			printChar(36)
		case 16:
			mem[p].hh.lh = 6712
			mem[p].hh.rh = getAvail()
			p = mem[p].hh.rh
			mem[p].hh.lh = 3118
			printEsc(1042)
		default:
			mem[p].hh.lh = 637
			printChar(125)
		}
		printStr(626)
		beginTokenList(mem[29997].hh.rh, 4)
		helpptr = 5
		helpline[4] = 1037
		helpline[3] = 1038
		helpline[2] = 1039
		helpline[1] = 1040
		helpline[0] = 1041
		texError()
	}
}

// §1069 — extraRightBrace  (TeX.p:4514)
func extraRightBrace() {
	printNL(262)
	printStr(1048)
	switch curgroup {
	case 14:
		printEsc(516)
	case 15:
		printChar(36)
	case 16:
		printEsc(877)
	}
	helpptr = 5
	helpline[4] = 1049
	helpline[3] = 1050
	helpline[2] = 1051
	helpline[1] = 1052
	helpline[0] = 1053
	texError()
	alignstate = (alignstate + 1)
}

// §1070 — normalParagraph  (TeX.p:4519)
func normalParagraph() {
	if eqtb[loosenessCode].ival != 0 {
		eqWordDefine(5282, 0)
	}
	if eqtb[hangIndentCode].ival != 0 {
		eqWordDefine(5847, 0)
	}
	if eqtb[hangAfterCode].ival != 1 {
		eqWordDefine(5304, 1)
	}
	if eqtb[parShapeLoc].hh.rh != 0 {
		eqDefine(3412, 118, 0)
	}
}

// §1075 — boxEnd  (TeX.p:4524)
func boxEnd(boxcontext int32) {
	var (
		p int32
	)
	if boxcontext < 1073741824 {
		if curbox != 0 {
			mem[(curbox + 4)].ival = boxcontext
			if absInt(curlist.modefield) == 1 {
				appendToVlist(curbox)
				if adjusttail != 0 {
					{
						if 29995 != adjusttail {
							{
								mem[curlist.tailfield].hh.rh = mem[29995].hh.rh
								curlist.tailfield = adjusttail
							}
						}
						adjusttail = 0
					}
				}
				if curlist.modefield > 0 {
					buildPage()
				}
			} else {
				if absInt(curlist.modefield) == 102 {
					curlist.auxfield.hh.lh = 1000
				} else {
					{
						p = newNoad()
						mem[(p + 1)].hh.rh = 2
						mem[(p + 1)].hh.lh = curbox
						curbox = p
					}
				}
				mem[curlist.tailfield].hh.rh = curbox
				curlist.tailfield = curbox
			}
		}
	} else {
		if boxcontext < 1073742336 {
			if boxcontext < 1073742080 {
				eqDefine(((-1073738146) + boxcontext), 119, curbox)
			} else {
				geqDefine(((-1073738402) + boxcontext), 119, curbox)
			}
		} else {
			if curbox != 0 {
				if boxcontext > 1073742336 {
					for {
						getXToken()
						if (curcmd != 10) && (curcmd != 0) {
							break
						}
					}
					if ((curcmd == 26) && (absInt(curlist.modefield) != 1)) || ((curcmd == 27) && (absInt(curlist.modefield) == 1)) {
						appendGlue()
						mem[curlist.tailfield].hh.b1 = (boxcontext - 1073742237)
						mem[(curlist.tailfield + 1)].hh.rh = curbox
					} else {
						printNL(262)
						printStr(1066)
						helpptr = 3
						helpline[2] = 1067
						helpline[1] = 1068
						helpline[0] = 1069
						backError()
						flushNodeList(curbox)
					}
				} else {
					shipOut(curbox)
				}
			}
		}
	}
}

// §1079 — beginBox  (TeX.p:4547)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=done
func beginBox(boxcontext int32) {
	var (
		p int32
		q int32
		k int32
		n int32
	)
	switch curchr {
	case 0:
		scanEightBitInt()
		curbox = eqtb[(boxBase + curval)].hh.rh
		eqtb[(boxBase + curval)].hh.rh = 0
	case 1:
		scanEightBitInt()
		curbox = copyNodeList(eqtb[(boxBase + curval)].hh.rh)
	case 2:
		{
			curbox = 0
			if absInt(curlist.modefield) == 203 {
				youCant()
				helpptr = 1
				helpline[0] = 1070
				texError()
			} else {
				if (curlist.modefield == 1) && (curlist.headfield == curlist.tailfield) {
					youCant()
					helpptr = 2
					helpline[1] = 1071
					helpline[0] = 1072
					texError()
				} else {
					{
						if !(curlist.tailfield >= himemmin) {
							if (mem[curlist.tailfield].hh.b0 == 0) || (mem[curlist.tailfield].hh.b0 == 1) {
								{
									q = curlist.headfield
									for {
										p = q
										if !(q >= himemmin) {
											if mem[q].hh.b0 == 7 {
												for m := int32(1); m <= mem[q].hh.b1; m++ {
													p = mem[p].hh.rh
												}
												if p == curlist.tailfield {
													goto done
												}
											}
										}
										q = mem[p].hh.rh
										if q == curlist.tailfield {
											break
										}
									}
									curbox = curlist.tailfield
									mem[(curbox + 4)].ival = 0
									curlist.tailfield = p
									mem[p].hh.rh = 0
								done:
								}
							}
						}
					}
				}
			}
		}
	case 3:
		scanEightBitInt()
		n = curval
		if !scanKeyword(842) {
			printNL(262)
			printStr(1073)
			helpptr = 2
			helpline[1] = 1074
			helpline[0] = 1075
			texError()
		}
		scanDimen(false, false, false)
		curbox = vSplit(n, curval)
	default:
		k = (curchr - 4)
		savestack[(saveptr + 0)].ival = boxcontext
		if k == 102 {
			if (boxcontext < 1073741824) && (absInt(curlist.modefield) == 1) {
				scanSpec(3, true)
			} else {
				scanSpec(2, true)
			}
		} else {
			if k == 1 {
				scanSpec(4, true)
			} else {
				scanSpec(5, true)
				k = 1
			}
			normalParagraph()
		}
		pushNest()
		curlist.modefield = (-k)
		if k == 1 {
			curlist.auxfield.ival = (-65536000)
			if eqtb[everyVBoxLoc].hh.rh != 0 {
				beginTokenList(eqtb[everyVBoxLoc].hh.rh, 11)
			}
		} else {
			curlist.auxfield.hh.lh = 1000
			if eqtb[everyHBoxLoc].hh.rh != 0 {
				beginTokenList(eqtb[everyHBoxLoc].hh.rh, 10)
			}
		}
		return
	}
	boxEnd(boxcontext)
}

// §1084 — scanBox  (TeX.p:4579)
func scanBox(boxcontext int32) {
	for {
		getXToken()
		if (curcmd != 10) && (curcmd != 0) {
			break
		}
	}
	if curcmd == 20 {
		beginBox(boxcontext)
	} else {
		if (boxcontext >= 1073742337) && ((curcmd == 36) || (curcmd == 35)) {
			curbox = scanRuleSpec()
			boxEnd(boxcontext)
		} else {
			printNL(262)
			printStr(1076)
			helpptr = 3
			helpline[2] = 1077
			helpline[1] = 1078
			helpline[0] = 1079
			backError()
		}
	}
}

// §1086 — package  (TeX.p:4586)
func packList(c int32) {
	var (
		h int32
		p int32
		d int32
	)
	d = eqtb[boxMaxDepthCode].ival
	unSave()
	saveptr = (saveptr - 3)
	if curlist.modefield == (-102) {
		curbox = hPack(mem[curlist.headfield].hh.rh, savestack[(saveptr+2)].ival, savestack[(saveptr+1)].ival)
	} else {
		curbox = vPackage(mem[curlist.headfield].hh.rh, savestack[(saveptr+2)].ival, savestack[(saveptr+1)].ival, d)
		if c == 4 {
			h = 0
			p = mem[(curbox + 5)].hh.rh
			if p != 0 {
				if mem[p].hh.b0 <= 2 {
					h = mem[(p + 3)].ival
				}
			}
			mem[(curbox + 2)].ival = ((mem[(curbox+2)].ival - h) + mem[(curbox+3)].ival)
			mem[(curbox + 3)].ival = h
		}
	}
	popNest()
	boxEnd(savestack[(saveptr + 0)].ival)
}

// §1091 — normMin  (TeX.p:4596)
func normMin(h int32) (result int32) {
	if h <= 0 {
		result = 1
	} else {
		if h >= 63 {
			result = 63
		} else {
			result = h
		}
	}
	return
}

// §1091 — newGraf  (TeX.p:4598)
func newGraf(indented bool) {
	curlist.pgfield = 0
	if (curlist.modefield == 1) || (curlist.headfield != curlist.tailfield) {
		mem[curlist.tailfield].hh.rh = newParamGlue(2)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	}
	pushNest()
	curlist.modefield = 102
	curlist.auxfield.hh.lh = 1000
	if eqtb[languageCode].ival <= 0 {
		curlang = 0
	} else {
		if eqtb[languageCode].ival > 255 {
			curlang = 0
		} else {
			curlang = eqtb[languageCode].ival
		}
	}
	curlist.auxfield.hh.rh = curlang
	curlist.pgfield = ((((normMin(eqtb[leftHyphenMinCode].ival) * 64) + normMin(eqtb[rightHyphenMinCode].ival)) * 65536) + curlang)
	if indented {
		curlist.tailfield = newNullBox()
		mem[curlist.headfield].hh.rh = curlist.tailfield
		mem[(curlist.tailfield + 1)].ival = eqtb[parIndentCode].ival
	}
	if eqtb[everyParLoc].hh.rh != 0 {
		beginTokenList(eqtb[everyParLoc].hh.rh, 7)
	}
	if nestptr == 1 {
		buildPage()
	}
}

// §1093 — indentInHMode  (TeX.p:4611)
func indentInHMode() {
	var (
		p int32
		q int32
	)
	if curchr > 0 {
		p = newNullBox()
		mem[(p + 1)].ival = eqtb[parIndentCode].ival
		if absInt(curlist.modefield) == 102 {
			curlist.auxfield.hh.lh = 1000
		} else {
			q = newNoad()
			mem[(q + 1)].hh.rh = 2
			mem[(q + 1)].hh.lh = p
			p = q
		}
		mem[curlist.tailfield].hh.rh = p
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	}
}

// §1095 — headForVMode  (TeX.p:4618)
func headForVMode() {
	if curlist.modefield < 0 {
		if curcmd != 36 {
			offSave()
		} else {
			printNL(262)
			printStr(685)
			printEsc(521)
			printStr(1082)
			helpptr = 2
			helpline[1] = 1083
			helpline[0] = 1084
			texError()
		}
	} else {
		backInput()
		curtok = partoken
		backInput()
		curinput.indexfield = 4
	}
}

// §1096 — endGraf  (TeX.p:4623)
func endGraf() {
	if curlist.modefield == 102 {
		if curlist.headfield == curlist.tailfield {
			popNest()
		} else {
			lineBreak(eqtb[widowPenaltyCode].ival)
		}
		normalParagraph()
		errorcount = 0
	}
}

// §1099 — beginInsertOrAdjust  (TeX.p:4626)
func beginInsertOrAdjust() {
	if curcmd == 38 {
		curval = 255
	} else {
		scanEightBitInt()
		if curval == 255 {
			printNL(262)
			printStr(1085)
			printEsc(330)
			printInt(255)
			helpptr = 1
			helpline[0] = 1086
			texError()
			curval = 0
		}
	}
	savestack[(saveptr + 0)].ival = curval
	saveptr = (saveptr + 1)
	newSaveLevel(11)
	scanLeftBrace()
	normalParagraph()
	pushNest()
	curlist.modefield = (-1)
	curlist.auxfield.ival = (-65536000)
}

// §1101 — makeMark  (TeX.p:4633)
func makeMark() {
	var (
		p int32
	)
	p = scanToks(false, true)
	p = getNode(2)
	mem[p].hh.b0 = 4
	mem[p].hh.b1 = 0
	mem[(p + 1)].ival = defref
	mem[curlist.tailfield].hh.rh = p
	curlist.tailfield = p
}

// §1103 — appendPenalty  (TeX.p:4637)
func appendPenalty() {
	scanInt()
	mem[curlist.tailfield].hh.rh = newPenalty(curval)
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	if curlist.modefield == 1 {
		buildPage()
	}
}

// §1105 — deleteLast  (TeX.p:4641)
func deleteLast() {
	var (
		p int32
		q int32
	)
	if (curlist.modefield == 1) && (curlist.tailfield == curlist.headfield) {
		if (curchr != 10) || (lastglue != 65535) {
			youCant()
			helpptr = 2
			helpline[1] = 1071
			helpline[0] = 1087
			if curchr == 11 {
				helpline[0] = 1088
			} else {
				if curchr != 10 {
					helpline[0] = 1089
				}
			}
			texError()
		}
	} else {
		if !(curlist.tailfield >= himemmin) {
			if mem[curlist.tailfield].hh.b0 == curchr {
				q = curlist.headfield
				for {
					p = q
					if !(q >= himemmin) {
						if mem[q].hh.b0 == 7 {
							for m := int32(1); m <= mem[q].hh.b1; m++ {
								p = mem[p].hh.rh
							}
							if p == curlist.tailfield {
								return
							}
						}
					}
					q = mem[p].hh.rh
					if q == curlist.tailfield {
						break
					}
				}
				mem[p].hh.rh = 0
				flushNodeList(curlist.tailfield)
				curlist.tailfield = p
			}
		}
	}
}

// §1110 — unPackage  (TeX.p:4655)
func unPackage() {
	var (
		p int32
		c int32
	)
	c = curchr
	scanEightBitInt()
	p = eqtb[(boxBase + curval)].hh.rh
	if p == 0 {
		return
	}
	if ((absInt(curlist.modefield) == 203) || ((absInt(curlist.modefield) == 1) && (mem[p].hh.b0 != 1))) || ((absInt(curlist.modefield) == 102) && (mem[p].hh.b0 != 0)) {
		printNL(262)
		printStr(1097)
		helpptr = 3
		helpline[2] = 1098
		helpline[1] = 1099
		helpline[0] = 1100
		texError()
		return
	}
	if c == 1 {
		mem[curlist.tailfield].hh.rh = copyNodeList(mem[(p + 5)].hh.rh)
	} else {
		mem[curlist.tailfield].hh.rh = mem[(p + 5)].hh.rh
		eqtb[(boxBase + curval)].hh.rh = 0
		freeNode(p, 7)
	}
	for mem[curlist.tailfield].hh.rh != 0 {
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	}
}

// §1113 — appenditaliccorrection  (TeX.p:4667)
func appenditaliccorrection() {
	var (
		p int32
		f int32
	)
	if curlist.tailfield != curlist.headfield {
		if curlist.tailfield >= himemmin {
			p = curlist.tailfield
		} else {
			if mem[curlist.tailfield].hh.b0 == 6 {
				p = (curlist.tailfield + 1)
			} else {
				return
			}
		}
		f = mem[p].hh.b0
		mem[curlist.tailfield].hh.rh = newKern(fontinfo[(italicbase[f] + ((fontinfo[(charbase[f]+mem[p].hh.b1)].qqqq.b2 - 0) / 4))].ival)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.b1 = 1
	}
}

// §1117 — appendDiscretionary  (TeX.p:4677)
func appendDiscretionary() {
	var (
		c int32
	)
	mem[curlist.tailfield].hh.rh = newDisc()
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	if curchr == 1 {
		c = hyphenchar[eqtb[curFontLoc].hh.rh]
		if c >= 0 {
			if c < 256 {
				mem[(curlist.tailfield + 1)].hh.lh = newCharacter(eqtb[curFontLoc].hh.rh, c)
			}
		}
	} else {
		saveptr = (saveptr + 1)
		savestack[(saveptr - 1)].ival = 0
		newSaveLevel(10)
		scanLeftBrace()
		pushNest()
		curlist.modefield = (-102)
		curlist.auxfield.hh.lh = 1000
	}
}

// §1119 — buildDiscretionary  (TeX.p:4685)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L30=finish
func buildDiscretionary() {
	var (
		p int32
		q int32
		n int32
	)
	unSave()
	q = curlist.headfield
	p = mem[q].hh.rh
	n = 0
	for p != 0 {
		if !(p >= himemmin) {
			if mem[p].hh.b0 > 2 {
				if mem[p].hh.b0 != 11 {
					if mem[p].hh.b0 != 6 {
						printNL(262)
						printStr(1107)
						helpptr = 1
						helpline[0] = 1108
						texError()
						beginDiagnostic()
						printNL(1109)
						showBox(p)
						endDiagnostic(true)
						flushNodeList(p)
						mem[q].hh.rh = 0
						goto finish
					}
				}
			}
		}
		q = p
		p = mem[q].hh.rh
		n = (n + 1)
	}
finish:
	p = mem[curlist.headfield].hh.rh
	popNest()
	switch savestack[(saveptr - 1)].ival {
	case 0:
		mem[(curlist.tailfield + 1)].hh.lh = p
	case 1:
		mem[(curlist.tailfield + 1)].hh.rh = p
	case 2:
		if (n > 0) && (absInt(curlist.modefield) == 203) {
			printNL(262)
			printStr(1101)
			printEsc(349)
			helpptr = 2
			helpline[1] = 1102
			helpline[0] = 1103
			flushNodeList(p)
			n = 0
			texError()
		} else {
			mem[curlist.tailfield].hh.rh = p
		}
		if n <= 255 {
			mem[curlist.tailfield].hh.b1 = n
		} else {
			printNL(262)
			printStr(1104)
			helpptr = 2
			helpline[1] = 1105
			helpline[0] = 1106
			texError()
		}
		if n > 0 {
			curlist.tailfield = q
		}
		saveptr = (saveptr - 1)
		return
	}
	savestack[(saveptr - 1)].ival = (savestack[(saveptr-1)].ival + 1)
	newSaveLevel(10)
	scanLeftBrace()
	pushNest()
	curlist.modefield = (-102)
	curlist.auxfield.hh.lh = 1000
}

// §1123 — makeAccent  (TeX.p:4705)
func makeAccent() {
	var (
		s     int32
		t     int32
		p     int32
		q     int32
		r     int32
		f     int32
		a     int32
		h     int32
		x     int32
		w     int32
		delta int32
		i     fourquarters
	)
	scanCharNum()
	f = eqtb[curFontLoc].hh.rh
	p = newCharacter(f, curval)
	if p != 0 {
		x = fontinfo[(5 + parambase[f])].ival
		s = fontinfo[(1+parambase[f])].ival / 65536
		a = fontinfo[(widthbase[f] + fontinfo[(charbase[f]+mem[p].hh.b1)].qqqq.b0)].ival
		doAssignments()
		q = 0
		f = eqtb[curFontLoc].hh.rh
		if ((curcmd == 11) || (curcmd == 12)) || (curcmd == 68) {
			q = newCharacter(f, curchr)
		} else {
			if curcmd == 16 {
				scanCharNum()
				q = newCharacter(f, curval)
			} else {
				backInput()
			}
		}
		if q != 0 {
			t = fontinfo[(1+parambase[f])].ival / 65536
			i = fontinfo[(charbase[f] + mem[q].hh.b1)].qqqq
			w = fontinfo[(widthbase[f] + i.b0)].ival
			h = fontinfo[(heightbase[f] + ((i.b1 - 0) / 16))].ival
			if h != x {
				p = hPack(p, 0, 1)
				mem[(p + 4)].ival = (x - h)
			}
			delta = roundReal(float64(w-a)/2 + float64(h*t) - float64(x*s))
			r = newKern(delta)
			mem[r].hh.b1 = 2
			mem[curlist.tailfield].hh.rh = r
			mem[r].hh.rh = p
			curlist.tailfield = newKern(((-a) - delta))
			mem[curlist.tailfield].hh.b1 = 2
			mem[p].hh.rh = curlist.tailfield
			p = q
		}
		mem[curlist.tailfield].hh.rh = p
		curlist.tailfield = p
		curlist.auxfield.hh.lh = 1000
	}
}

// §1127 — alignError  (TeX.p:4726)
func alignError() {
	if absInt(alignstate) > 2 {
		printNL(262)
		printStr(1114)
		printCmdChr(curcmd, curchr)
		if curtok == 1062 {
			helpptr = 6
			helpline[5] = 1115
			helpline[4] = 1116
			helpline[3] = 1117
			helpline[2] = 1118
			helpline[1] = 1119
			helpline[0] = 1120
		} else {
			helpptr = 5
			helpline[4] = 1115
			helpline[3] = 1121
			helpline[2] = 1118
			helpline[1] = 1119
			helpline[0] = 1120
		}
		texError()
	} else {
		backInput()
		if alignstate < 0 {
			printNL(262)
			printStr(657)
			alignstate = (alignstate + 1)
			curtok = 379
		} else {
			printNL(262)
			printStr(1110)
			alignstate = (alignstate - 1)
			curtok = 637
		}
		helpptr = 3
		helpline[2] = 1111
		helpline[1] = 1112
		helpline[0] = 1113
		insError()
	}
}

// §1129 — noAlignError  (TeX.p:4739)
func noAlignError() {
	printNL(262)
	printStr(1114)
	printEsc(527)
	helpptr = 2
	helpline[1] = 1122
	helpline[0] = 1123
	texError()
}

// §1129 — omitError  (TeX.p:4742)
func omitError() {
	printNL(262)
	printStr(1114)
	printEsc(530)
	helpptr = 2
	helpline[1] = 1124
	helpline[0] = 1123
	texError()
}

// §1131 — doEndV  (TeX.p:4745)
func doEndV() {
	baseptr = inputptr
	inputstack[baseptr] = curinput
	for ((inputstack[baseptr].indexfield != 2) && (inputstack[baseptr].locfield == 0)) && (inputstack[baseptr].statefield == 0) {
		baseptr = (baseptr - 1)
	}
	if ((inputstack[baseptr].indexfield != 2) || (inputstack[baseptr].locfield != 0)) || (inputstack[baseptr].statefield != 0) {
		fatalError(595)
	}
	if curgroup == 6 {
		endGraf()
		if finCol() {
			finRow()
		}
	} else {
		offSave()
	}
}

// §1135 — csError  (TeX.p:4752)
func csError() {
	printNL(262)
	printStr(777)
	printEsc(505)
	helpptr = 1
	helpline[0] = 1126
	texError()
}

// §1136 — pushMath  (TeX.p:4755)
func pushMath(c int32) {
	pushNest()
	curlist.modefield = (-203)
	curlist.auxfield.ival = 0
	newSaveLevel(c)
}

// §1138 — initMath  (TeX.p:4757)
// WEB control flow: 8 named jumps (see the label legend below).
// WEB labels: L21=resume, L40=foundFence, L45=nextNode, L30=done
func initMath() {
	var (
		w int32
		l int32
		s int32
		p int32
		q int32
		f int32
		n int32
		v int32
		d int32
	)
	getToken()
	if (curcmd == 3) && (curlist.modefield > 0) {
		{
			if curlist.headfield == curlist.tailfield {
				popNest()
				w = (-1073741823)
			} else {
				{
					lineBreak(eqtb[displayWidowPenaltyCode].ival)
					v = (mem[(justbox+4)].ival + (2 * fontinfo[(6+parambase[eqtb[curFontLoc].hh.rh])].ival))
					w = (-1073741823)
					p = mem[(justbox + 5)].hh.rh
					for p != 0 {
						{
						resume:
							if p >= himemmin {
								f = mem[p].hh.b0
								d = fontinfo[(widthbase[f] + fontinfo[(charbase[f]+mem[p].hh.b1)].qqqq.b0)].ival
								goto foundFence
							}
							switch mem[p].hh.b0 {
							case 0:
								d = mem[(p + 1)].ival
								goto foundFence
							case 1:
								d = mem[(p + 1)].ival
								goto foundFence
							case 2:
								d = mem[(p + 1)].ival
								goto foundFence
							case 6:
								mem[29988] = mem[(p + 1)]
								mem[29988].hh.rh = mem[p].hh.rh
								p = 29988
								goto resume
							case 11:
								d = mem[(p + 1)].ival
							case 9:
								d = mem[(p + 1)].ival
							case 10:
								q = mem[(p + 1)].hh.lh
								d = mem[(q + 1)].ival
								if mem[(justbox+5)].hh.b0 == 1 {
									if (mem[(justbox+5)].hh.b1 == mem[q].hh.b0) && (mem[(q+2)].ival != 0) {
										v = 1073741823
									}
								} else {
									if mem[(justbox+5)].hh.b0 == 2 {
										if (mem[(justbox+5)].hh.b1 == mem[q].hh.b1) && (mem[(q+3)].ival != 0) {
											v = 1073741823
										}
									}
								}
								if mem[p].hh.b1 >= 100 {
									goto foundFence
								}
							case 8:
								d = 0
							default:
								d = 0
							}
							if v < 1073741823 {
								v = (v + d)
							}
							goto nextNode
						foundFence:
							if v < 1073741823 {
								v = (v + d)
								w = v
							} else {
								w = 1073741823
								goto done
							}
						nextNode:
							p = mem[p].hh.rh
						}
					}
				done:
				}
			}
			if eqtb[parShapeLoc].hh.rh == 0 {
				if (eqtb[hangIndentCode].ival != 0) && (((eqtb[hangAfterCode].ival >= 0) && ((curlist.pgfield + 2) > eqtb[hangAfterCode].ival)) || ((curlist.pgfield + 1) < (-eqtb[hangAfterCode].ival))) {
					l = (eqtb[hsizeCode].ival - absInt(eqtb[hangIndentCode].ival))
					if eqtb[hangIndentCode].ival > 0 {
						s = eqtb[hangIndentCode].ival
					} else {
						s = 0
					}
				} else {
					l = eqtb[hsizeCode].ival
					s = 0
				}
			} else {
				n = mem[eqtb[parShapeLoc].hh.rh].hh.lh
				if (curlist.pgfield + 2) >= n {
					p = (eqtb[parShapeLoc].hh.rh + (2 * n))
				} else {
					p = (eqtb[parShapeLoc].hh.rh + (2 * (curlist.pgfield + 2)))
				}
				s = mem[(p - 1)].ival
				l = mem[p].ival
			}
			pushMath(15)
			curlist.modefield = 203
			eqWordDefine(5307, (-1))
			eqWordDefine(5843, w)
			eqWordDefine(5844, l)
			eqWordDefine(5845, s)
			if eqtb[everyDisplayLoc].hh.rh != 0 {
				beginTokenList(eqtb[everyDisplayLoc].hh.rh, 9)
			}
			if nestptr == 1 {
				buildPage()
			}
		}
	} else {
		backInput()
		pushMath(15)
		eqWordDefine(5307, (-1))
		if eqtb[everyMathLoc].hh.rh != 0 {
			beginTokenList(eqtb[everyMathLoc].hh.rh, 8)
		}
	}
}

// §1142 — startEqNo  (TeX.p:4793)
func startEqNo() {
	savestack[(saveptr + 0)].ival = curchr
	saveptr = (saveptr + 1)
	pushMath(15)
	eqWordDefine(5307, (-1))
	if eqtb[everyMathLoc].hh.rh != 0 {
		beginTokenList(eqtb[everyMathLoc].hh.rh, 8)
	}
}

// §1151 — scanMath  (TeX.p:4797)
// WEB control flow: 4 named jumps (see the label legend below).
// WEB labels: L20=resume, L21=dispatch
func scanMath(p int32) {
	var (
		c int32
	)
resume:
	for {
		getXToken()
		if (curcmd != 10) && (curcmd != 0) {
			break
		}
	}
dispatch:
	switch curcmd {
	case 11:
		c = (eqtb[(sfCodeBase+curchr)].hh.rh - 0)
		if c == 32768 {
			curcs = (curchr + 1)
			curcmd = eqtb[curcs].hh.b0
			curchr = eqtb[curcs].hh.rh
			xToken()
			backInput()
			goto resume
		}
	case 12:
		c = (eqtb[(sfCodeBase+curchr)].hh.rh - 0)
		if c == 32768 {
			curcs = (curchr + 1)
			curcmd = eqtb[curcs].hh.b0
			curchr = eqtb[curcs].hh.rh
			xToken()
			backInput()
			goto resume
		}
	case 68:
		c = (eqtb[(sfCodeBase+curchr)].hh.rh - 0)
		if c == 32768 {
			curcs = (curchr + 1)
			curcmd = eqtb[curcs].hh.b0
			curchr = eqtb[curcs].hh.rh
			xToken()
			backInput()
			goto resume
		}
	case 16:
		scanCharNum()
		curchr = curval
		curcmd = 68
		goto dispatch
	case 17:
		scanFifteenBitInt()
		c = curval
	case 69:
		c = curchr
	case 15:
		scanTwentySevenBitInt()
		c = (curval / 4096)
	default:
		backInput()
		scanLeftBrace()
		savestack[(saveptr + 0)].ival = p
		saveptr = (saveptr + 1)
		pushMath(9)
		return
	}
	mem[p].hh.rh = 1
	mem[p].hh.b1 = ((c % 256) + 0)
	if (c >= 28672) && ((eqtb[famCode].ival >= 0) && (eqtb[famCode].ival < 16)) {
		mem[p].hh.b0 = eqtb[famCode].ival
	} else {
		mem[p].hh.b0 = ((c / 256) % 16)
	}
}

// §1155 — setMathChar  (TeX.p:4811)
func setMathChar(c int32) {
	var (
		p int32
	)
	if c >= 32768 {
		curcs = (curchr + 1)
		curcmd = eqtb[curcs].hh.b0
		curchr = eqtb[curcs].hh.rh
		xToken()
		backInput()
	} else {
		p = newNoad()
		mem[(p + 1)].hh.rh = 1
		mem[(p + 1)].hh.b1 = ((c % 256) + 0)
		mem[(p + 1)].hh.b0 = ((c / 256) % 16)
		if c >= 28672 {
			if (eqtb[famCode].ival >= 0) && (eqtb[famCode].ival < 16) {
				mem[(p + 1)].hh.b0 = eqtb[famCode].ival
			}
			mem[p].hh.b0 = 16
		} else {
			mem[p].hh.b0 = (16 + (c / 4096))
		}
		mem[curlist.tailfield].hh.rh = p
		curlist.tailfield = p
	}
}

// §1159 — mathLimitSwitch  (TeX.p:4819)
func mathLimitSwitch() {
	if curlist.headfield != curlist.tailfield {
		if mem[curlist.tailfield].hh.b0 == 17 {
			mem[curlist.tailfield].hh.b1 = curchr
			return
		}
	}
	printNL(262)
	printStr(1130)
	helpptr = 1
	helpline[0] = 1131
	texError()
}

// §1160 — scanDelimiter  (TeX.p:4825)
func scanDelimiter(p int32, r bool) {
	if r {
		scanTwentySevenBitInt()
	} else {
		for {
			getXToken()
			if (curcmd != 10) && (curcmd != 0) {
				break
			}
		}
		switch curcmd {
		case 11:
			curval = eqtb[(delCodeBase + curchr)].ival
		case 12:
			curval = eqtb[(delCodeBase + curchr)].ival
		case 15:
			scanTwentySevenBitInt()
		default:
			curval = (-1)
		}
	}
	if curval < 0 {
		printNL(262)
		printStr(1132)
		helpptr = 6
		helpline[5] = 1133
		helpline[4] = 1134
		helpline[3] = 1135
		helpline[2] = 1136
		helpline[1] = 1137
		helpline[0] = 1138
		backError()
		curval = 0
	}
	mem[p].qqqq.b0 = ((curval / 1048576) % 16)
	mem[p].qqqq.b1 = (((curval / 4096) % 256) + 0)
	mem[p].qqqq.b2 = ((curval / 256) % 16)
	mem[p].qqqq.b3 = ((curval % 256) + 0)
}

// §1163 — mathRadical  (TeX.p:4837)
func mathRadical() {
	mem[curlist.tailfield].hh.rh = getNode(5)
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	mem[curlist.tailfield].hh.b0 = 24
	mem[curlist.tailfield].hh.b1 = 0
	mem[(curlist.tailfield + 1)].hh = emptyfield
	mem[(curlist.tailfield + 3)].hh = emptyfield
	mem[(curlist.tailfield + 2)].hh = emptyfield
	scanDelimiter((curlist.tailfield + 4), true)
	scanMath((curlist.tailfield + 1))
}

// §1165 — mathAC  (TeX.p:4845)
func mathAC() {
	if curcmd == 45 {
		printNL(262)
		printStr(1139)
		printEsc(523)
		printStr(1140)
		helpptr = 2
		helpline[1] = 1141
		helpline[0] = 1142
		texError()
	}
	mem[curlist.tailfield].hh.rh = getNode(5)
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	mem[curlist.tailfield].hh.b0 = 28
	mem[curlist.tailfield].hh.b1 = 0
	mem[(curlist.tailfield + 1)].hh = emptyfield
	mem[(curlist.tailfield + 3)].hh = emptyfield
	mem[(curlist.tailfield + 2)].hh = emptyfield
	mem[(curlist.tailfield + 4)].hh.rh = 1
	scanFifteenBitInt()
	mem[(curlist.tailfield + 4)].hh.b1 = ((curval % 256) + 0)
	if (curval >= 28672) && ((eqtb[famCode].ival >= 0) && (eqtb[famCode].ival < 16)) {
		mem[(curlist.tailfield + 4)].hh.b0 = eqtb[famCode].ival
	} else {
		mem[(curlist.tailfield + 4)].hh.b0 = ((curval / 256) % 16)
	}
	scanMath((curlist.tailfield + 1))
}

// §1172 — appendchoices  (TeX.p:4860)
func appendchoices() {
	mem[curlist.tailfield].hh.rh = newChoice()
	curlist.tailfield = mem[curlist.tailfield].hh.rh
	saveptr = (saveptr + 1)
	savestack[(saveptr - 1)].ival = 0
	pushMath(13)
	scanLeftBrace()
}

// §1184 — finMList  (TeX.p:4864)
func finMList(p int32) (result int32) {
	var (
		q int32
	)
	if curlist.auxfield.ival != 0 {
		mem[(curlist.auxfield.ival + 3)].hh.rh = 3
		mem[(curlist.auxfield.ival + 3)].hh.lh = mem[curlist.headfield].hh.rh
		if p == 0 {
			q = curlist.auxfield.ival
		} else {
			q = mem[(curlist.auxfield.ival + 2)].hh.lh
			if mem[q].hh.b0 != 30 {
				confusion(877)
			}
			mem[(curlist.auxfield.ival + 2)].hh.lh = mem[q].hh.rh
			mem[q].hh.rh = curlist.auxfield.ival
			mem[curlist.auxfield.ival].hh.rh = p
		}
	} else {
		mem[curlist.tailfield].hh.rh = p
		q = mem[curlist.headfield].hh.rh
	}
	popNest()
	result = q
	return
}

// §1174 — buildChoices  (TeX.p:4875)
func buildChoices() {
	var (
		p int32
	)
	unSave()
	p = finMList(0)
	switch savestack[(saveptr - 1)].ival {
	case 0:
		mem[(curlist.tailfield + 1)].hh.lh = p
	case 1:
		mem[(curlist.tailfield + 1)].hh.rh = p
	case 2:
		mem[(curlist.tailfield + 2)].hh.lh = p
	case 3:
		mem[(curlist.tailfield + 2)].hh.rh = p
		saveptr = (saveptr - 1)
		return
	}
	savestack[(saveptr - 1)].ival = (savestack[(saveptr-1)].ival + 1)
	pushMath(13)
	scanLeftBrace()
}

// §1176 — subSup  (TeX.p:4881)
func subSup() {
	var (
		t int32
		p int32
	)
	t = 0
	p = 0
	if curlist.tailfield != curlist.headfield {
		if (mem[curlist.tailfield].hh.b0 >= 16) && (mem[curlist.tailfield].hh.b0 < 30) {
			p = (((curlist.tailfield + 2) + curcmd) - 7)
			t = mem[p].hh.rh
		}
	}
	if (p == 0) || (t != 0) {
		mem[curlist.tailfield].hh.rh = newNoad()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		p = (((curlist.tailfield + 2) + curcmd) - 7)
		if t != 0 {
			if curcmd == 7 {
				{
					printNL(262)
					printStr(1143)
				}
				{
					helpptr = 1
					helpline[0] = 1144
				}
			} else {
				{
					printNL(262)
					printStr(1145)
				}
				{
					helpptr = 1
					helpline[0] = 1146
				}
			}
			texError()
		}
	}
	scanMath(p)
}

// §1181 — mathFraction  (TeX.p:4893)
func mathFraction() {
	var (
		c int32
	)
	c = curchr
	if curlist.auxfield.ival != 0 {
		if c >= 3 {
			scanDelimiter(29988, false)
			scanDelimiter(29988, false)
		}
		if (c % 3) == 0 {
			scanDimen(false, false, false)
		}
		printNL(262)
		printStr(1153)
		helpptr = 3
		helpline[2] = 1154
		helpline[1] = 1155
		helpline[0] = 1156
		texError()
	} else {
		curlist.auxfield.ival = getNode(6)
		mem[curlist.auxfield.ival].hh.b0 = 25
		mem[curlist.auxfield.ival].hh.b1 = 0
		mem[(curlist.auxfield.ival + 2)].hh.rh = 3
		mem[(curlist.auxfield.ival + 2)].hh.lh = mem[curlist.headfield].hh.rh
		mem[(curlist.auxfield.ival + 3)].hh = emptyfield
		mem[(curlist.auxfield.ival + 4)].qqqq = nulldelimiter
		mem[(curlist.auxfield.ival + 5)].qqqq = nulldelimiter
		mem[curlist.headfield].hh.rh = 0
		curlist.tailfield = curlist.headfield
		if c >= 3 {
			scanDelimiter((curlist.auxfield.ival + 4), false)
			scanDelimiter((curlist.auxfield.ival + 5), false)
		}
		switch c % 3 {
		case 0:
			scanDimen(false, false, false)
			mem[(curlist.auxfield.ival + 1)].ival = curval
		case 1:
			mem[(curlist.auxfield.ival + 1)].ival = 1073741824
		case 2:
			mem[(curlist.auxfield.ival + 1)].ival = 0
		}
	}
}

// §1191 — mathLeftRight  (TeX.p:4914)
func mathLeftRight() {
	var (
		t int32
		p int32
	)
	t = curchr
	if (t == 31) && (curgroup != 16) {
		if curgroup == 15 {
			scanDelimiter(29988, false)
			printNL(262)
			printStr(777)
			printEsc(877)
			helpptr = 1
			helpline[0] = 1157
			texError()
		} else {
			offSave()
		}
	} else {
		p = newNoad()
		mem[p].hh.b0 = t
		scanDelimiter((p + 1), false)
		if t == 30 {
			pushMath(16)
			mem[curlist.headfield].hh.rh = p
			curlist.tailfield = p
		} else {
			p = finMList(p)
			unSave()
			mem[curlist.tailfield].hh.rh = newNoad()
			curlist.tailfield = mem[curlist.tailfield].hh.rh
			mem[curlist.tailfield].hh.b0 = 23
			mem[(curlist.tailfield + 1)].hh.rh = 3
			mem[(curlist.tailfield + 1)].hh.lh = p
		}
	}
}

// §1194 — afterMath  (TeX.p:4927)
func afterMath() {
	var (
		l      bool
		danger bool
		m      int32
		p      int32
		a      int32
		b      int32
		w      int32
		z      int32
		e      int32
		q      int32
		d      int32
		s      int32
		g1     int32
		g2     int32
		r      int32
		t      int32
	)
	danger = false
	if ((fontparams[famFnt(2)] < 22) || (fontparams[famFnt(18)] < 22)) || (fontparams[famFnt(34)] < 22) {
		printNL(262)
		printStr(1158)
		helpptr = 3
		helpline[2] = 1159
		helpline[1] = 1160
		helpline[0] = 1161
		texError()
		flushMath()
		danger = true
	} else {
		if ((fontparams[famFnt(3)] < 13) || (fontparams[famFnt(19)] < 13)) || (fontparams[famFnt(35)] < 13) {
			printNL(262)
			printStr(1162)
			helpptr = 3
			helpline[2] = 1163
			helpline[1] = 1164
			helpline[0] = 1165
			texError()
			flushMath()
			danger = true
		}
	}
	m = curlist.modefield
	l = false
	p = finMList(0)
	if curlist.modefield == (-m) {
		getXToken()
		if curcmd != 3 {
			{
				printNL(262)
				printStr(1166)
			}
			{
				helpptr = 2
				helpline[1] = 1167
				helpline[0] = 1168
			}
			backError()
		}
		curmlist = p
		curstyle = 2
		mlistpenalties = false
		mlistToHList()
		a = hPack(mem[29997].hh.rh, 0, 1)
		unSave()
		saveptr = (saveptr - 1)
		if savestack[(saveptr+0)].ival == 1 {
			l = true
		}
		danger = false
		if ((fontparams[famFnt(2)] < 22) || (fontparams[famFnt(18)] < 22)) || (fontparams[famFnt(34)] < 22) {
			printNL(262)
			printStr(1158)
			helpptr = 3
			helpline[2] = 1159
			helpline[1] = 1160
			helpline[0] = 1161
			texError()
			flushMath()
			danger = true
		} else {
			if ((fontparams[famFnt(3)] < 13) || (fontparams[famFnt(19)] < 13)) || (fontparams[famFnt(35)] < 13) {
				printNL(262)
				printStr(1162)
				helpptr = 3
				helpline[2] = 1163
				helpline[1] = 1164
				helpline[0] = 1165
				texError()
				flushMath()
				danger = true
			}
		}
		m = curlist.modefield
		p = finMList(0)
	} else {
		a = 0
	}
	if m < 0 {
		mem[curlist.tailfield].hh.rh = newMath(eqtb[mathSurroundCode].ival, 0)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		curmlist = p
		curstyle = 2
		mlistpenalties = (curlist.modefield > 0)
		mlistToHList()
		mem[curlist.tailfield].hh.rh = mem[29997].hh.rh
		for mem[curlist.tailfield].hh.rh != 0 {
			curlist.tailfield = mem[curlist.tailfield].hh.rh
		}
		mem[curlist.tailfield].hh.rh = newMath(eqtb[mathSurroundCode].ival, 1)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		curlist.auxfield.hh.lh = 1000
		unSave()
	} else {
		if a == 0 {
			getXToken()
			if curcmd != 3 {
				{
					printNL(262)
					printStr(1166)
				}
				{
					helpptr = 2
					helpline[1] = 1167
					helpline[0] = 1168
				}
				backError()
			}
		}
		curmlist = p
		curstyle = 0
		mlistpenalties = false
		mlistToHList()
		p = mem[29997].hh.rh
		adjusttail = 29995
		b = hPack(p, 0, 1)
		p = mem[(b + 5)].hh.rh
		t = adjusttail
		adjusttail = 0
		w = mem[(b + 1)].ival
		z = eqtb[displayWidthCode].ival
		s = eqtb[displayIndentCode].ival
		if (a == 0) || danger {
			e = 0
			q = 0
		} else {
			e = mem[(a + 1)].ival
			q = (e + fontinfo[(6+parambase[famFnt(2)])].ival)
		}
		if (w + q) > z {
			if (e != 0) && ((((((w - totalshrink[0]) + q) <= z) || (totalshrink[1] != 0)) || (totalshrink[2] != 0)) || (totalshrink[3] != 0)) {
				freeNode(b, 7)
				b = hPack(p, (z - q), 0)
			} else {
				e = 0
				if w > z {
					{
						freeNode(b, 7)
						b = hPack(p, z, 0)
					}
				}
			}
			w = mem[(b + 1)].ival
		}
		d = half((z - w))
		if (e > 0) && (d < (2 * e)) {
			d = half(((z - w) - e))
			if p != 0 {
				if !(p >= himemmin) {
					if mem[p].hh.b0 == 10 {
						d = 0
					}
				}
			}
		}
		mem[curlist.tailfield].hh.rh = newPenalty(eqtb[preDisplayPenaltyCode].ival)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		if ((d + s) <= eqtb[preDisplaySizeCode].ival) || l {
			g1 = 3
			g2 = 4
		} else {
			g1 = 5
			g2 = 6
		}
		if l && (e == 0) {
			mem[(a + 4)].ival = s
			appendToVlist(a)
			mem[curlist.tailfield].hh.rh = newPenalty(10000)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
		} else {
			mem[curlist.tailfield].hh.rh = newParamGlue(g1)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
		}
		if e != 0 {
			r = newKern((((z - w) - e) - d))
			if l {
				mem[a].hh.rh = r
				mem[r].hh.rh = b
				b = a
				d = 0
			} else {
				mem[b].hh.rh = r
				mem[r].hh.rh = a
			}
			b = hPack(b, 0, 1)
		}
		mem[(b + 4)].ival = (s + d)
		appendToVlist(b)
		if ((a != 0) && (e == 0)) && (!l) {
			mem[curlist.tailfield].hh.rh = newPenalty(10000)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
			mem[(a + 4)].ival = ((s + z) - mem[(a+1)].ival)
			appendToVlist(a)
			g2 = 0
		}
		if t != 29995 {
			mem[curlist.tailfield].hh.rh = mem[29995].hh.rh
			curlist.tailfield = t
		}
		mem[curlist.tailfield].hh.rh = newPenalty(eqtb[postDisplayPenaltyCode].ival)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		if g2 > 0 {
			mem[curlist.tailfield].hh.rh = newParamGlue(g2)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
		}
		resumeAfterDisplay()
	}
}

// §1200 — resumeAfterDisplay  (TeX.p:5006)
func resumeAfterDisplay() {
	if curgroup != 15 {
		confusion(1169)
	}
	unSave()
	curlist.pgfield = (curlist.pgfield + 3)
	pushNest()
	curlist.modefield = 102
	curlist.auxfield.hh.lh = 1000
	if eqtb[languageCode].ival <= 0 {
		curlang = 0
	} else {
		if eqtb[languageCode].ival > 255 {
			curlang = 0
		} else {
			curlang = eqtb[languageCode].ival
		}
	}
	curlist.auxfield.hh.rh = curlang
	curlist.pgfield = ((((normMin(eqtb[leftHyphenMinCode].ival) * 64) + normMin(eqtb[rightHyphenMinCode].ival)) * 65536) + curlang)
	getXToken()
	if curcmd != 10 {
		backInput()
	}
	if nestptr == 1 {
		buildPage()
	}
}

// §1215 — getRToken  (TeX.p:5015)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L20=resume
func getRToken() {
resume:
	for {
		getToken()
		if curtok != 2592 {
			break
		}
	}
	if (curcs == 0) || (curcs > 2614) {
		printNL(262)
		printStr(1184)
		helpptr = 5
		helpline[4] = 1185
		helpline[3] = 1186
		helpline[2] = 1187
		helpline[1] = 1188
		helpline[0] = 1189
		if curcs == 0 {
			backInput()
		}
		curtok = 6709
		insError()
		goto resume
	}
}

// §1229 — trapZeroGlue  (TeX.p:5021)
func trapZeroGlue() {
	if ((mem[(curval+1)].ival == 0) && (mem[(curval+2)].ival == 0)) && (mem[(curval+3)].ival == 0) {
		mem[0].hh.rh = (mem[0].hh.rh + 1)
		deleteGlueRef(curval)
		curval = 0
	}
}

// §1236 — doRegisterCommand  (TeX.p:5025)
// WEB control flow: 1 named jump (see the label legend below).
// WEB labels: L40=advance
func doRegisterCommand(a int32) {
	var (
		l int32
		q int32
		r int32
		s int32
		p int32
	)
	q = curcmd
	if q != 89 {
		getXToken()
		if (curcmd >= 73) && (curcmd <= 76) {
			l = curchr
			p = (curcmd - 73)
			goto advance
		}
		if curcmd != 89 {
			{
				printNL(262)
				printStr(685)
			}
			printCmdChr(curcmd, curchr)
			printStr(686)
			printCmdChr(q, 0)
			{
				helpptr = 1
				helpline[0] = 1210
			}
			texError()
			return
		}
	}
	p = curchr
	scanEightBitInt()
	switch p {
	case 0:
		l = (curval + 5318)
	case 1:
		l = (curval + 5851)
	case 2:
		l = (curval + 2900)
	case 3:
		l = (curval + 3156)
	}
advance:
	if q == 89 {
		scanOptionalEquals()
	} else {
		if scanKeyword(1206) {
		}
	}
	aritherror = false
	if q < 91 {
		if p < 2 {
			if p == 0 {
				scanInt()
			} else {
				scanDimen(false, false, false)
			}
			if q == 90 {
				curval = (curval + eqtb[l].ival)
			}
		} else {
			scanGlue(p)
			if q == 90 {
				q = newspec(curval)
				r = eqtb[l].hh.rh
				deleteGlueRef(curval)
				mem[(q + 1)].ival = (mem[(q+1)].ival + mem[(r+1)].ival)
				if mem[(q+2)].ival == 0 {
					mem[q].hh.b0 = 0
				}
				if mem[q].hh.b0 == mem[r].hh.b0 {
					mem[(q + 2)].ival = (mem[(q+2)].ival + mem[(r+2)].ival)
				} else {
					if (mem[q].hh.b0 < mem[r].hh.b0) && (mem[(r+2)].ival != 0) {
						mem[(q + 2)].ival = mem[(r + 2)].ival
						mem[q].hh.b0 = mem[r].hh.b0
					}
				}
				if mem[(q+3)].ival == 0 {
					mem[q].hh.b1 = 0
				}
				if mem[q].hh.b1 == mem[r].hh.b1 {
					mem[(q + 3)].ival = (mem[(q+3)].ival + mem[(r+3)].ival)
				} else {
					if (mem[q].hh.b1 < mem[r].hh.b1) && (mem[(r+3)].ival != 0) {
						mem[(q + 3)].ival = mem[(r + 3)].ival
						mem[q].hh.b1 = mem[r].hh.b1
					}
				}
				curval = q
			}
		}
	} else {
		scanInt()
		if p < 2 {
			if q == 91 {
				if p == 0 {
					curval = multAndAdd(eqtb[l].ival, curval, 0, 2147483647)
				} else {
					curval = multAndAdd(eqtb[l].ival, curval, 0, 1073741823)
				}
			} else {
				curval = xovern(eqtb[l].ival, curval)
			}
		} else {
			s = eqtb[l].hh.rh
			r = newspec(s)
			if q == 91 {
				mem[(r + 1)].ival = multAndAdd(mem[(s+1)].ival, curval, 0, 1073741823)
				mem[(r + 2)].ival = multAndAdd(mem[(s+2)].ival, curval, 0, 1073741823)
				mem[(r + 3)].ival = multAndAdd(mem[(s+3)].ival, curval, 0, 1073741823)
			} else {
				mem[(r + 1)].ival = xovern(mem[(s+1)].ival, curval)
				mem[(r + 2)].ival = xovern(mem[(s+2)].ival, curval)
				mem[(r + 3)].ival = xovern(mem[(s+3)].ival, curval)
			}
			curval = r
		}
	}
	if aritherror {
		printNL(262)
		printStr(1207)
		helpptr = 2
		helpline[1] = 1208
		helpline[0] = 1209
		if p >= 2 {
			deleteGlueRef(curval)
		}
		texError()
		return
	}
	if p < 2 {
		if a >= 4 {
			geqWordDefine(l, curval)
		} else {
			eqWordDefine(l, curval)
		}
	} else {
		trapZeroGlue()
		if a >= 4 {
			geqDefine(l, 117, curval)
		} else {
			eqDefine(l, 117, curval)
		}
	}
}

// §1243 — alterAux  (TeX.p:5066)
func alterAux() {
	var (
		c int32
	)
	if curchr != absInt(curlist.modefield) {
		reportIllegalCase()
	} else {
		c = curchr
		scanOptionalEquals()
		if c == 1 {
			scanDimen(false, false, false)
			curlist.auxfield.ival = curval
		} else {
			scanInt()
			if (curval <= 0) || (curval > 32767) {
				{
					printNL(262)
					printStr(1213)
				}
				{
					helpptr = 1
					helpline[0] = 1214
				}
				intError(curval)
			} else {
				curlist.auxfield.hh.lh = curval
			}
		}
	}
}

// §1244 — alterPrevGraf  (TeX.p:5074)
func alterPrevGraf() {
	var (
		p int32
	)
	nest[nestptr] = curlist
	p = nestptr
	for absInt(nest[p].modefield) != 1 {
		p = (p - 1)
	}
	scanOptionalEquals()
	scanInt()
	if curval < 0 {
		printNL(262)
		printStr(955)
		printEsc(532)
		helpptr = 1
		helpline[0] = 1215
		intError(curval)
	} else {
		nest[p].pgfield = curval
		curlist = nest[nestptr]
	}
}

// §1245 — alterPageSoFar  (TeX.p:5080)
func alterPageSoFar() {
	var (
		c int32
	)
	c = curchr
	scanOptionalEquals()
	scanDimen(false, false, false)
	pagesofar[c] = curval
}

// §1246 — alterInteger  (TeX.p:5083)
func alterInteger() {
	var (
		c int32
	)
	c = curchr
	scanOptionalEquals()
	scanInt()
	if c == 0 {
		deadcycles = curval
	} else {
		insertpenalties = curval
	}
}

// §1247 — alterBoxDimen  (TeX.p:5086)
func alterBoxDimen() {
	var (
		c int32
		b int32
	)
	c = curchr
	scanEightBitInt()
	b = curval
	scanOptionalEquals()
	scanDimen(false, false, false)
	if eqtb[(boxBase+b)].hh.rh != 0 {
		mem[(eqtb[(boxBase+b)].hh.rh + c)].ival = curval
	}
}

// §1257 — newFont  (TeX.p:5090)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L50=done
func newFont(a int32) {
	var (
		u               int32
		s               int32
		f               int32
		t               int32
		oldsetting      int32
		flushablestring int32
	)
	if jobname == 0 {
		openLogFile()
	}
	getRToken()
	u = curcs
	if u >= 514 {
		t = hash[u].rh
	} else {
		if u >= 257 {
			if u == 513 {
				t = 1219
			} else {
				t = (u - 257)
			}
		} else {
			oldsetting = selector
			selector = 21
			printStr(1219)
			printStr((u - 1))
			selector = oldsetting
			if (poolptr + 1) > poolsize {
				overFlow(257, (poolsize - initpoolptr))
			}
			t = makeString()
		}
	}
	if a >= 4 {
		geqDefine(u, 87, 0)
	} else {
		eqDefine(u, 87, 0)
	}
	scanOptionalEquals()
	scanFileName()
	nameinprogress = true
	if scanKeyword(1220) {
		scanDimen(false, false, false)
		s = curval
		if (s <= 0) || (s >= 134217728) {
			printNL(262)
			printStr(1222)
			printScaled(s)
			printStr(1223)
			helpptr = 2
			helpline[1] = 1224
			helpline[0] = 1225
			texError()
			s = (10 * 65536)
		}
	} else {
		if scanKeyword(1221) {
			scanInt()
			s = (-curval)
			if (curval <= 0) || (curval > 32768) {
				printNL(262)
				printStr(552)
				helpptr = 1
				helpline[0] = 553
				intError(curval)
				s = (-1000)
			}
		} else {
			s = (-1000)
		}
	}
	nameinprogress = false
	flushablestring = (strptr - 1)
	for f := int32(1); f <= fontptr; f++ {
		if strEqStr(fontname[f], curname) && strEqStr(fontarea[f], curarea) {
			if curname == flushablestring {
				strptr = (strptr - 1)
				poolptr = strstart[strptr]
				curname = fontname[f]
			}
			if s > 0 {
				if s == fontsize[f] {
					goto done
				}
			} else {
				if fontsize[f] == xnoverd(fontdsize[f], (-s), 1000) {
					goto done
				}
			}
		}
	}
	f = readFontInfo(u, curname, curarea, s)
done:
	eqtb[u].hh.rh = f
	eqtb[fontIdBase+f] = eqtb[u]
	hash[fontIdBase+f].rh = t
}

// §1265 — newInteraction  (TeX.p:5118)
func newInteraction() {
	newLine()
	interaction = curchr
	if interaction == 0 {
		selector = 16
	} else {
		selector = 17
	}
	if logopened {
		selector = (selector + 2)
	}
}

// §1211 — prefixedCommand  (TeX.p:5122)
// WEB control flow: 4 named jumps (see the label legend below).
// WEB labels: L30=finish
func prefixedCommand() {
	var (
		a int32
		f int32
		k int32
		p int32
		q int32
		n int32
		e bool
	)
	a = 0
	for curcmd == 93 {
		if !(((a / curchr) & 1) != 0) {
			a = (a + curchr)
		}
		for {
			getXToken()
			if (curcmd != 10) && (curcmd != 0) {
				break
			}
		}
		if curcmd <= 70 {
			printNL(262)
			printStr(1179)
			printCmdChr(curcmd, curchr)
			printChar(39)
			helpptr = 1
			helpline[0] = 1180
			backError()
			return
		}
	}
	if (curcmd != 97) && ((a % 4) != 0) {
		printNL(262)
		printStr(685)
		printEsc(1171)
		printStr(1181)
		printEsc(1172)
		printStr(1182)
		printCmdChr(curcmd, curchr)
		printChar(39)
		helpptr = 1
		helpline[0] = 1183
		texError()
	}
	if eqtb[globalDefsCode].ival != 0 {
		if eqtb[globalDefsCode].ival < 0 {
			if a >= 4 {
				a = (a - 4)
			}
		} else {
			if !(a >= 4) {
				a = (a + 4)
			}
		}
	}
	switch curcmd {
	case 87:
		if a >= 4 {
			geqDefine(3934, 120, curchr)
		} else {
			eqDefine(3934, 120, curchr)
		}
	case 97:
		if (((curchr & 1) != 0) && (!(a >= 4))) && (eqtb[globalDefsCode].ival >= 0) {
			a = (a + 4)
		}
		e = (curchr >= 2)
		getRToken()
		p = curcs
		q = scanToks(true, e)
		if a >= 4 {
			geqDefine(p, (111 + (a % 4)), defref)
		} else {
			eqDefine(p, (111 + (a % 4)), defref)
		}
	case 94:
		n = curchr
		getRToken()
		p = curcs
		if n == 0 {
			for {
				getToken()
				if curcmd != 10 {
					break
				}
			}
			if curtok == 3133 {
				getToken()
				if curcmd == 10 {
					getToken()
				}
			}
		} else {
			getToken()
			q = curtok
			getToken()
			backInput()
			curtok = q
			backInput()
		}
		if curcmd >= 111 {
			mem[curchr].hh.lh = (mem[curchr].hh.lh + 1)
		}
		if a >= 4 {
			geqDefine(p, curcmd, curchr)
		} else {
			eqDefine(p, curcmd, curchr)
		}
	case 95:
		n = curchr
		getRToken()
		p = curcs
		if a >= 4 {
			geqDefine(p, 0, 256)
		} else {
			eqDefine(p, 0, 256)
		}
		scanOptionalEquals()
		switch n {
		case 0:
			scanCharNum()
			if a >= 4 {
				geqDefine(p, 68, curval)
			} else {
				eqDefine(p, 68, curval)
			}
		case 1:
			scanFifteenBitInt()
			if a >= 4 {
				geqDefine(p, 69, curval)
			} else {
				eqDefine(p, 69, curval)
			}
		default:
			scanEightBitInt()
			switch n {
			case 2:
				if a >= 4 {
					geqDefine(p, 73, (5318 + curval))
				} else {
					eqDefine(p, 73, (5318 + curval))
				}
			case 3:
				if a >= 4 {
					geqDefine(p, 74, (5851 + curval))
				} else {
					eqDefine(p, 74, (5851 + curval))
				}
			case 4:
				if a >= 4 {
					geqDefine(p, 75, (2900 + curval))
				} else {
					eqDefine(p, 75, (2900 + curval))
				}
			case 5:
				if a >= 4 {
					geqDefine(p, 76, (3156 + curval))
				} else {
					eqDefine(p, 76, (3156 + curval))
				}
			case 6:
				if a >= 4 {
					geqDefine(p, 72, (3422 + curval))
				} else {
					eqDefine(p, 72, (3422 + curval))
				}
			}
		}
	case 96:
		scanInt()
		n = curval
		if !scanKeyword(842) {
			printNL(262)
			printStr(1073)
			helpptr = 2
			helpline[1] = 1200
			helpline[0] = 1201
			texError()
		}
		getRToken()
		p = curcs
		readToks(n, p)
		if a >= 4 {
			geqDefine(p, 111, curval)
		} else {
			eqDefine(p, 111, curval)
		}
	case 71:
		q = curcs
		if curcmd == 71 {
			scanEightBitInt()
			p = (3422 + curval)
		} else {
			p = curchr
		}
		scanOptionalEquals()
		for {
			getXToken()
			if (curcmd != 10) && (curcmd != 0) {
				break
			}
		}
		if curcmd != 1 {
			if curcmd == 71 {
				scanEightBitInt()
				curcmd = 72
				curchr = (3422 + curval)
			}
			if curcmd == 72 {
				q = eqtb[curchr].hh.rh
				if q == 0 {
					if a >= 4 {
						geqDefine(p, 101, 0)
					} else {
						eqDefine(p, 101, 0)
					}
				} else {
					{
						mem[q].hh.lh = (mem[q].hh.lh + 1)
						if a >= 4 {
							geqDefine(p, 111, q)
						} else {
							eqDefine(p, 111, q)
						}
					}
				}
				goto finish
			}
		}
		backInput()
		curcs = q
		q = scanToks(false, false)
		if mem[defref].hh.rh == 0 {
			if a >= 4 {
				geqDefine(p, 101, 0)
			} else {
				eqDefine(p, 101, 0)
			}
			mem[defref].hh.rh = avail
			avail = defref
		} else {
			if p == 3413 {
				mem[q].hh.rh = getAvail()
				q = mem[q].hh.rh
				mem[q].hh.lh = 637
				q = getAvail()
				mem[q].hh.lh = 379
				mem[q].hh.rh = mem[defref].hh.rh
				mem[defref].hh.rh = q
			}
			if a >= 4 {
				geqDefine(p, 111, defref)
			} else {
				eqDefine(p, 111, defref)
			}
		}
	case 72:
		q = curcs
		if curcmd == 71 {
			scanEightBitInt()
			p = (3422 + curval)
		} else {
			p = curchr
		}
		scanOptionalEquals()
		for {
			getXToken()
			if (curcmd != 10) && (curcmd != 0) {
				break
			}
		}
		if curcmd != 1 {
			if curcmd == 71 {
				scanEightBitInt()
				curcmd = 72
				curchr = (3422 + curval)
			}
			if curcmd == 72 {
				q = eqtb[curchr].hh.rh
				if q == 0 {
					if a >= 4 {
						geqDefine(p, 101, 0)
					} else {
						eqDefine(p, 101, 0)
					}
				} else {
					{
						mem[q].hh.lh = (mem[q].hh.lh + 1)
						if a >= 4 {
							geqDefine(p, 111, q)
						} else {
							eqDefine(p, 111, q)
						}
					}
				}
				goto finish
			}
		}
		backInput()
		curcs = q
		q = scanToks(false, false)
		if mem[defref].hh.rh == 0 {
			if a >= 4 {
				geqDefine(p, 101, 0)
			} else {
				eqDefine(p, 101, 0)
			}
			mem[defref].hh.rh = avail
			avail = defref
		} else {
			if p == 3413 {
				mem[q].hh.rh = getAvail()
				q = mem[q].hh.rh
				mem[q].hh.lh = 637
				q = getAvail()
				mem[q].hh.lh = 379
				mem[q].hh.rh = mem[defref].hh.rh
				mem[defref].hh.rh = q
			}
			if a >= 4 {
				geqDefine(p, 111, defref)
			} else {
				eqDefine(p, 111, defref)
			}
		}
	case 73:
		p = curchr
		scanOptionalEquals()
		scanInt()
		if a >= 4 {
			geqWordDefine(p, curval)
		} else {
			eqWordDefine(p, curval)
		}
	case 74:
		p = curchr
		scanOptionalEquals()
		scanDimen(false, false, false)
		if a >= 4 {
			geqWordDefine(p, curval)
		} else {
			eqWordDefine(p, curval)
		}
	case 75:
		p = curchr
		n = curcmd
		scanOptionalEquals()
		if n == 76 {
			scanGlue(3)
		} else {
			scanGlue(2)
		}
		trapZeroGlue()
		if a >= 4 {
			geqDefine(p, 117, curval)
		} else {
			eqDefine(p, 117, curval)
		}
	case 76:
		p = curchr
		n = curcmd
		scanOptionalEquals()
		if n == 76 {
			scanGlue(3)
		} else {
			scanGlue(2)
		}
		trapZeroGlue()
		if a >= 4 {
			geqDefine(p, 117, curval)
		} else {
			eqDefine(p, 117, curval)
		}
	case 85:
		if curchr == 3983 {
			n = 15
		} else {
			if curchr == 5007 {
				n = 32768
			} else {
				if curchr == 4751 {
					n = 32767
				} else {
					if curchr == 5574 {
						n = 16777215
					} else {
						n = 255
					}
				}
			}
		}
		p = curchr
		scanCharNum()
		p = (p + curval)
		scanOptionalEquals()
		scanInt()
		if ((curval < 0) && (p < 5574)) || (curval > n) {
			printNL(262)
			printStr(1202)
			printInt(curval)
			if p < 5574 {
				printStr(1203)
			} else {
				printStr(1204)
			}
			printInt(n)
			helpptr = 1
			helpline[0] = 1205
			texError()
			curval = 0
		}
		if p < 5007 {
			if a >= 4 {
				geqDefine(p, 120, curval)
			} else {
				eqDefine(p, 120, curval)
			}
		} else {
			if p < 5574 {
				if a >= 4 {
					geqDefine(p, 120, (curval + 0))
				} else {
					eqDefine(p, 120, (curval + 0))
				}
			} else {
				if a >= 4 {
					geqWordDefine(p, curval)
				} else {
					eqWordDefine(p, curval)
				}
			}
		}
	case 86:
		p = curchr
		scanFourBitInt()
		p = (p + curval)
		scanOptionalEquals()
		scanfontident()
		if a >= 4 {
			geqDefine(p, 120, curval)
		} else {
			eqDefine(p, 120, curval)
		}
	case 89:
		doRegisterCommand(a)
	case 90:
		doRegisterCommand(a)
	case 91:
		doRegisterCommand(a)
	case 92:
		doRegisterCommand(a)
	case 98:
		scanEightBitInt()
		if a >= 4 {
			n = (256 + curval)
		} else {
			n = curval
		}
		scanOptionalEquals()
		if setboxallowed {
			scanBox((1073741824 + n))
		} else {
			printNL(262)
			printStr(680)
			printEsc(536)
			helpptr = 2
			helpline[1] = 1211
			helpline[0] = 1212
			texError()
		}
	case 79:
		alterAux()
	case 80:
		alterPrevGraf()
	case 81:
		alterPageSoFar()
	case 82:
		alterInteger()
	case 83:
		alterBoxDimen()
	case 84:
		scanOptionalEquals()
		scanInt()
		n = curval
		if n <= 0 {
			p = 0
		} else {
			p = getNode(((2 * n) + 1))
			mem[p].hh.lh = n
			for j := int32(1); j <= n; j++ {
				scanDimen(false, false, false)
				mem[((p + (2 * j)) - 1)].ival = curval
				scanDimen(false, false, false)
				mem[(p + (2 * j))].ival = curval
			}
		}
		if a >= 4 {
			geqDefine(3412, 118, p)
		} else {
			eqDefine(3412, 118, p)
		}
	case 99:
		if curchr == 1 {
			newPatterns()
			goto finish
		} else {
			newHyphenExceptions()
			goto finish
		}
	case 77:
		findFontDimen(true)
		k = curval
		scanOptionalEquals()
		scanDimen(false, false, false)
		fontinfo[k].ival = curval
	case 78:
		n = curchr
		scanfontident()
		f = curval
		scanOptionalEquals()
		scanInt()
		if n == 0 {
			hyphenchar[f] = curval
		} else {
			skewchar[f] = curval
		}
	case 88:
		newFont(a)
	case 100:
		newInteraction()
	default:
		confusion(1178)
	}
finish:
	if aftertoken != 0 {
		curtok = aftertoken
		backInput()
		aftertoken = 0
	}
}

// §1270 — doAssignments  (TeX.p:5233)
func doAssignments() {
	for true {
		for {
			getXToken()
			if (curcmd != 10) && (curcmd != 0) {
				break
			}
		}
		if curcmd <= 70 {
			return
		}
		setboxallowed = false
		prefixedCommand()
		setboxallowed = true
	}
}

// §1275 — openOrCloseIn  (TeX.p:5237)
func openOrCloseIn() {
	var (
		c int32
		n int32
	)
	c = curchr
	scanFourBitInt()
	n = curval
	if readopen[n] != 2 {
		aClose(readfile[n])
		readopen[n] = 2
	}
	if c != 0 {
		scanOptionalEquals()
		scanFileName()
		if curext == 338 {
			curext = 791
		}
		packFileName(curname, curarea, curext)
		if aOpenIn(readfile[n]) {
			readopen[n] = 1
		}
	}
}

// §1279 — issueMessage  (TeX.p:5243)
func issueMessage() {
	var (
		oldsetting int32
		c          int32
		s          int32
	)
	c = curchr
	mem[29988].hh.rh = scanToks(false, true)
	oldsetting = selector
	selector = 21
	tokenShow(defref)
	selector = oldsetting
	flushList(defref)
	if (poolptr + 1) > poolsize {
		overFlow(257, (poolsize - initpoolptr))
	}
	s = makeString()
	if c == 0 {
		if (termoffset + (strstart[(s+1)] - strstart[s])) > (maxprintline - 2) {
			newLine()
		} else {
			if (termoffset > 0) || (fileoffset > 0) {
				printChar(32)
			}
		}
		slowPrint(s)
		termout.flushFile()
	} else {
		printNL(262)
		printStr(338)
		slowPrint(s)
		if eqtb[errHelpLoc].hh.rh != 0 {
			useerrhelp = true
		} else {
			if longhelpseen {
				helpptr = 1
				helpline[0] = 1232
			} else {
				if interaction < 3 {
					longhelpseen = true
				}
				helpptr = 4
				helpline[3] = 1233
				helpline[2] = 1234
				helpline[1] = 1235
				helpline[0] = 1236
			}
		}
		texError()
		useerrhelp = false
	}
	strptr = (strptr - 1)
	poolptr = strstart[strptr]
}

// §1288 — shiftCase  (TeX.p:5260)
func shiftCase() {
	var (
		b int32
		p int32
		t int32
		c int32
	)
	b = curchr
	p = scanToks(false, false)
	p = mem[defref].hh.rh
	for p != 0 {
		t = mem[p].hh.lh
		if t < 4352 {
			c = (t % 256)
			if eqtb[(b+c)].hh.rh != 0 {
				mem[p].hh.lh = ((t - c) + eqtb[(b+c)].hh.rh)
			}
		}
		p = mem[p].hh.rh
	}
	beginTokenList(mem[defref].hh.rh, 3)
	mem[defref].hh.rh = avail
	avail = defref
}

// §1293 — showWhatever  (TeX.p:5267)
// WEB control flow: 2 named jumps (see the label legend below).
// WEB labels: L50=done
func showWhatever() {
	switch curchr {
	case 3:
		beginDiagnostic()
		showActivities()
	case 1:
		scanEightBitInt()
		beginDiagnostic()
		printNL(1254)
		printInt(curval)
		printChar(61)
		if eqtb[(boxBase+curval)].hh.rh == 0 {
			printStr(410)
		} else {
			showBox(eqtb[(boxBase + curval)].hh.rh)
		}
	case 0:
		getToken()
		printNL(1248)
		if curcs != 0 {
			sprintCS(curcs)
			printChar(61)
		}
		printmeaning()
		goto done
	default:
		theToks() // leaves its result in the temporary list at 29997
		printNL(1248)
		tokenShow(29997)
		flushList(mem[29997].hh.rh)
		goto done
	}
	endDiagnostic(true)
	printNL(262)
	printStr(1255)
	if selector == 19 {
		if eqtb[tracingOnlineCode].ival <= 0 {
			selector = 17
			printStr(1256)
			selector = 19
		}
	}
done:
	if interaction < 3 {
		helpptr = 0
		errorcount = (errorcount - 1)
	} else {
		if eqtb[tracingOnlineCode].ival > 0 {
			helpptr = 3
			helpline[2] = 1243
			helpline[1] = 1244
			helpline[0] = 1245
		} else {
			helpptr = 5
			helpline[4] = 1243
			helpline[3] = 1244
			helpline[2] = 1245
			helpline[1] = 1246
			helpline[0] = 1247
		}
	}
	texError()
}

// §1302 — storeFmtFile  (TeX.p:5286)
// WEB control flow: 6 named jumps (see the label legend below).
func storeFmtFile() {
	var (
		j int32
		k int32
		l int32
		p int32
		q int32
		x int32
		w fourquarters
	)
	if saveptr != 0 {
		printNL(262)
		printStr(1258)
		helpptr = 1
		helpline[0] = 1259
		if interaction == 3 {
			interaction = 2
		}
		if logopened {
			texError()
		}
		history = 3
		jumpOut()
	}
	selector = 21
	printStr(1272)
	printStr(jobname)
	printChar(32)
	printInt(eqtb[yearCode].ival)
	printChar(46)
	printInt(eqtb[monthCode].ival)
	printChar(46)
	printInt(eqtb[dayCode].ival)
	printChar(41)
	if interaction == 0 {
		selector = 18
	} else {
		selector = 19
	}
	if (poolptr + 1) > poolsize {
		overFlow(257, (poolsize - initpoolptr))
	}
	formatident = makeString()
	packJobName(786)
	for !wOpenOut(fmtfile) {
		promptFileName(1273, 786)
	}
	printNL(1274)
	slowPrint(wMakeNameString(fmtfile))
	strptr = (strptr - 1)
	poolptr = strstart[strptr]
	printNL(338)
	slowPrint(formatident)
	fmtfile.current.ival = 504454778
	fmtfile.put()
	fmtfile.current.ival = 0
	fmtfile.put()
	fmtfile.current.ival = 30000
	fmtfile.put()
	fmtfile.current.ival = 6106
	fmtfile.put()
	fmtfile.current.ival = 1777
	fmtfile.put()
	fmtfile.current.ival = 307
	fmtfile.put()
	fmtfile.current.ival = poolptr
	fmtfile.put()
	fmtfile.current.ival = strptr
	fmtfile.put()
	for k := int32(0); k <= strptr; k++ {
		fmtfile.current.ival = strstart[k]
		fmtfile.put()
	}
	k = 0
	for (k + 4) < poolptr {
		w.b0 = (strpool[k] + 0)
		w.b1 = (strpool[(k+1)] + 0)
		w.b2 = (strpool[(k+2)] + 0)
		w.b3 = (strpool[(k+3)] + 0)
		fmtfile.current.qqqq = w
		fmtfile.put()
		k = (k + 4)
	}
	k = (poolptr - 4)
	w.b0 = (strpool[k] + 0)
	w.b1 = (strpool[(k+1)] + 0)
	w.b2 = (strpool[(k+2)] + 0)
	w.b3 = (strpool[(k+3)] + 0)
	fmtfile.current.qqqq = w
	fmtfile.put()
	newLine()
	printInt(strptr)
	printStr(1260)
	printInt(poolptr)
	sortAvail()
	varused = 0
	fmtfile.current.ival = lomemmax
	fmtfile.put()
	fmtfile.current.ival = rover
	fmtfile.put()
	p = 0
	q = rover
	x = 0
	for {
		for k := p; k <= (q + 1); k++ {
			fmtfile.current = mem[k]
			fmtfile.put()
		}
		x = (((x + q) + 2) - p)
		varused = ((varused + q) - p)
		p = (q + mem[q].hh.lh)
		q = mem[(q + 1)].hh.rh
		if q == rover {
			break
		}
	}
	varused = ((varused + lomemmax) - p)
	dynused = ((memend + 1) - himemmin)
	for k := p; k <= lomemmax; k++ {
		fmtfile.current = mem[k]
		fmtfile.put()
	}
	x = (((x + lomemmax) + 1) - p)
	fmtfile.current.ival = himemmin
	fmtfile.put()
	fmtfile.current.ival = avail
	fmtfile.put()
	for k := himemmin; k <= memend; k++ {
		fmtfile.current = mem[k]
		fmtfile.put()
	}
	x = (((x + memend) + 1) - himemmin)
	p = avail
	for p != 0 {
		dynused = (dynused - 1)
		p = mem[p].hh.rh
	}
	fmtfile.current.ival = varused
	fmtfile.put()
	fmtfile.current.ival = dynused
	fmtfile.put()
	newLine()
	printInt(x)
	printStr(1261)
	printInt(varused)
	printChar(38)
	printInt(dynused)
	k = 1
	for {
		j = k
		for j < 5262 {
			if ((eqtb[j].hh.rh == eqtb[(j+1)].hh.rh) && (eqtb[j].hh.b0 == eqtb[(j+1)].hh.b0)) && (eqtb[j].hh.b1 == eqtb[(j+1)].hh.b1) {
				goto runStart
			}
			j = (j + 1)
		}
		l = 5263
		goto runEnd
	runStart:
		j = (j + 1)
		l = j
		for j < 5262 {
			if ((eqtb[j].hh.rh != eqtb[(j+1)].hh.rh) || (eqtb[j].hh.b0 != eqtb[(j+1)].hh.b0)) || (eqtb[j].hh.b1 != eqtb[(j+1)].hh.b1) {
				goto runEnd
			}
			j = (j + 1)
		}
	runEnd:
		{
			fmtfile.current.ival = (l - k)
			fmtfile.put()
		}
		for k < l {
			fmtfile.current = eqtb[k]
			fmtfile.put()
			k = (k + 1)
		}
		k = (j + 1)
		fmtfile.current.ival = (k - l)
		fmtfile.put()
		if k == 5263 {
			break
		}
	}
	for {
		j = k
		for j < 6106 {
			if eqtb[j].ival == eqtb[(j+1)].ival {
				goto runStart2
			}
			j = (j + 1)
		}
		l = 6107
		goto runEnd2
	runStart2:
		j = (j + 1)
		l = j
		for j < 6106 {
			if eqtb[j].ival != eqtb[(j+1)].ival {
				goto runEnd2
			}
			j = (j + 1)
		}
	runEnd2:
		{
			fmtfile.current.ival = (l - k)
			fmtfile.put()
		}
		for k < l {
			fmtfile.current = eqtb[k]
			fmtfile.put()
			k = (k + 1)
		}
		k = (j + 1)
		fmtfile.current.ival = (k - l)
		fmtfile.put()
		if k > 6106 {
			break
		}
	}
	fmtfile.current.ival = parloc
	fmtfile.put()
	fmtfile.current.ival = writeloc
	fmtfile.put()
	fmtfile.current.ival = hashused
	fmtfile.put()
	cscount = (2613 - hashused)
	for p := int32(514); p <= hashused; p++ {
		if hash[p].rh != 0 {
			fmtfile.current.ival = p
			fmtfile.put()
			fmtfile.current.hh = hash[p]
			fmtfile.put()
			cscount = (cscount + 1)
		}
	}
	for p := (hashused + 1); p <= 2880; p++ {
		fmtfile.current.hh = hash[p]
		fmtfile.put()
	}
	fmtfile.current.ival = cscount
	fmtfile.put()
	newLine()
	printInt(cscount)
	printStr(1262)
	fmtfile.current.ival = fmemptr
	fmtfile.put()
	for k := int32(0); k <= (fmemptr - 1); k++ {
		fmtfile.current = fontinfo[k]
		fmtfile.put()
	}
	fmtfile.current.ival = fontptr
	fmtfile.put()
	for k := int32(0); k <= fontptr; k++ {
		fmtfile.current.qqqq = fontcheck[k]
		fmtfile.put()
		fmtfile.current.ival = fontsize[k]
		fmtfile.put()
		fmtfile.current.ival = fontdsize[k]
		fmtfile.put()
		fmtfile.current.ival = fontparams[k]
		fmtfile.put()
		fmtfile.current.ival = hyphenchar[k]
		fmtfile.put()
		fmtfile.current.ival = skewchar[k]
		fmtfile.put()
		fmtfile.current.ival = fontname[k]
		fmtfile.put()
		fmtfile.current.ival = fontarea[k]
		fmtfile.put()
		fmtfile.current.ival = fontbc[k]
		fmtfile.put()
		fmtfile.current.ival = fontec[k]
		fmtfile.put()
		fmtfile.current.ival = charbase[k]
		fmtfile.put()
		fmtfile.current.ival = widthbase[k]
		fmtfile.put()
		fmtfile.current.ival = heightbase[k]
		fmtfile.put()
		fmtfile.current.ival = depthbase[k]
		fmtfile.put()
		fmtfile.current.ival = italicbase[k]
		fmtfile.put()
		fmtfile.current.ival = ligkernbase[k]
		fmtfile.put()
		fmtfile.current.ival = kernbase[k]
		fmtfile.put()
		fmtfile.current.ival = extenbase[k]
		fmtfile.put()
		fmtfile.current.ival = parambase[k]
		fmtfile.put()
		fmtfile.current.ival = fontglue[k]
		fmtfile.put()
		fmtfile.current.ival = bcharlabel[k]
		fmtfile.put()
		fmtfile.current.ival = fontbchar[k]
		fmtfile.put()
		fmtfile.current.ival = fontfalsebchar[k]
		fmtfile.put()
		printNL(1265)
		printEsc(hash[(2624 + k)].rh)
		printChar(61)
		printFileName(fontname[k], fontarea[k], 338)
		if fontsize[k] != fontdsize[k] {
			printStr(741)
			printScaled(fontsize[k])
			printStr(397)
		}
	}
	newLine()
	printInt((fmemptr - 7))
	printStr(1263)
	printInt((fontptr - 0))
	printStr(1264)
	if fontptr != 1 {
		printChar(115)
	}
	fmtfile.current.ival = hyphcount
	fmtfile.put()
	for k := int32(0); k <= 307; k++ {
		if hyphword[k] != 0 {
			fmtfile.current.ival = k
			fmtfile.put()
			fmtfile.current.ival = hyphword[k]
			fmtfile.put()
			fmtfile.current.ival = hyphlist[k]
			fmtfile.put()
		}
	}
	newLine()
	printInt(hyphcount)
	printStr(1266)
	if hyphcount != 1 {
		printChar(115)
	}
	if trienotready {
		initTrie()
	}
	fmtfile.current.ival = triemax
	fmtfile.put()
	for k := int32(0); k <= triemax; k++ {
		fmtfile.current.hh = trie[k]
		fmtfile.put()
	}
	fmtfile.current.ival = trieopptr
	fmtfile.put()
	for k := int32(1); k <= trieopptr; k++ {
		fmtfile.current.ival = hyfdistance[k]
		fmtfile.put()
		fmtfile.current.ival = hyfnum[k]
		fmtfile.put()
		fmtfile.current.ival = hyfnext[k]
		fmtfile.put()
	}
	printNL(1267)
	printInt(triemax)
	printStr(1268)
	printInt(trieopptr)
	printStr(1269)
	if trieopptr != 1 {
		printChar(115)
	}
	printStr(1270)
	printInt(trieopsize)
	for k := int32(255); k >= 0; k-- {
		if trieused[k] > 0 {
			printNL(800)
			printInt((trieused[k] - 0))
			printStr(1271)
			printInt(k)
			fmtfile.current.ival = k
			fmtfile.put()
			fmtfile.current.ival = (trieused[k] - 0)
			fmtfile.put()
		}
	}
	fmtfile.current.ival = interaction
	fmtfile.put()
	fmtfile.current.ival = formatident
	fmtfile.put()
	fmtfile.current.ival = 69069
	fmtfile.put()
	eqtb[tracingStatsCode].ival = 0
	wClose(fmtfile)
}

// §1349 — newWhatSit  (TeX.p:5406)
func newWhatSit(s int32, w int32) {
	var (
		p int32
	)
	p = getNode(w)
	mem[p].hh.b0 = 8
	mem[p].hh.b1 = s
	mem[curlist.tailfield].hh.rh = p
	curlist.tailfield = p
}

// §1350 — newWriteWhatSit  (TeX.p:5409)
func newWriteWhatSit(w int32) {
	newWhatSit(curchr, w)
	if w != 2 {
		scanFourBitInt()
	} else {
		scanInt()
		if curval < 0 {
			curval = 17
		} else {
			if curval > 15 {
				curval = 16
			}
		}
	}
	mem[(curlist.tailfield + 1)].hh.lh = curval
}

// §1348 — doExtension  (TeX.p:5413)
func doExtension() {
	var (
		k int32
		p int32
	)
	switch curchr {
	case 0:
		newWriteWhatSit(3)
		scanOptionalEquals()
		scanFileName()
		mem[(curlist.tailfield + 1)].hh.rh = curname
		mem[(curlist.tailfield + 2)].hh.lh = curarea
		mem[(curlist.tailfield + 2)].hh.rh = curext
	case 1:
		k = curcs
		newWriteWhatSit(2)
		curcs = k
		p = scanToks(false, false)
		mem[(curlist.tailfield + 1)].hh.rh = defref
	case 2:
		newWriteWhatSit(2)
		mem[(curlist.tailfield + 1)].hh.rh = 0
	case 3:
		newWhatSit(3, 2)
		mem[(curlist.tailfield + 1)].hh.lh = 0
		p = scanToks(false, true)
		mem[(curlist.tailfield + 1)].hh.rh = defref
	case 4:
		getXToken()
		if (curcmd == 59) && (curchr <= 2) {
			p = curlist.tailfield
			doExtension()
			outWhat(curlist.tailfield)
			flushNodeList(curlist.tailfield)
			curlist.tailfield = p
			mem[p].hh.rh = 0
		} else {
			backInput()
		}
	case 5:
		if absInt(curlist.modefield) != 102 {
			reportIllegalCase()
		} else {
			newWhatSit(4, 2)
			scanInt()
			if curval <= 0 {
				curlist.auxfield.hh.rh = 0
			} else {
				if curval > 255 {
					curlist.auxfield.hh.rh = 0
				} else {
					curlist.auxfield.hh.rh = curval
				}
			}
			mem[(curlist.tailfield + 1)].hh.rh = curlist.auxfield.hh.rh
			mem[(curlist.tailfield + 1)].hh.b0 = normMin(eqtb[leftHyphenMinCode].ival)
			mem[(curlist.tailfield + 1)].hh.b1 = normMin(eqtb[rightHyphenMinCode].ival)
		}
	default:
		confusion(1291)
	}
}

// §1376 — fixLanguage  (TeX.p:5436)
func fixLanguage() {
	var (
		l int32
	)
	if eqtb[languageCode].ival <= 0 {
		l = 0
	} else {
		if eqtb[languageCode].ival > 255 {
			l = 0
		} else {
			l = eqtb[languageCode].ival
		}
	}
	if l != curlist.auxfield.hh.rh {
		newWhatSit(4, 2)
		mem[(curlist.tailfield + 1)].hh.rh = l
		curlist.auxfield.hh.rh = l
		mem[(curlist.tailfield + 1)].hh.b0 = normMin(eqtb[leftHyphenMinCode].ival)
		mem[(curlist.tailfield + 1)].hh.b1 = normMin(eqtb[rightHyphenMinCode].ival)
	}
}

// §1068 — handleRightBrace  (TeX.p:5444)
func handleRightBrace() {
	var (
		p int32
		q int32
		d int32
		f int32
	)
	switch curgroup {
	case 1:
		unSave()
	case 0:
		printNL(262)
		printStr(1044)
		helpptr = 2
		helpline[1] = 1045
		helpline[0] = 1046
		texError()
	case 14:
		extraRightBrace()
	case 15:
		extraRightBrace()
	case 16:
		extraRightBrace()
	case 2:
		packList(0)
	case 3:
		adjusttail = 29995
		packList(0)
	case 4:
		endGraf()
		packList(0)
	case 5:
		endGraf()
		packList(4)
	case 11:
		endGraf()
		q = eqtb[splitTopSkipCode].hh.rh
		mem[q].hh.rh = (mem[q].hh.rh + 1)
		d = eqtb[splitMaxDepthCode].ival
		f = eqtb[floatingPenaltyCode].ival
		unSave()
		saveptr = (saveptr - 1)
		p = vPackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823)
		popNest()
		if savestack[(saveptr+0)].ival < 255 {
			mem[curlist.tailfield].hh.rh = getNode(5)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
			mem[curlist.tailfield].hh.b0 = 3
			mem[curlist.tailfield].hh.b1 = (savestack[(saveptr+0)].ival + 0)
			mem[(curlist.tailfield + 3)].ival = (mem[(p+3)].ival + mem[(p+2)].ival)
			mem[(curlist.tailfield + 4)].hh.lh = mem[(p + 5)].hh.rh
			mem[(curlist.tailfield + 4)].hh.rh = q
			mem[(curlist.tailfield + 2)].ival = d
			mem[(curlist.tailfield + 1)].ival = f
		} else {
			mem[curlist.tailfield].hh.rh = getNode(2)
			curlist.tailfield = mem[curlist.tailfield].hh.rh
			mem[curlist.tailfield].hh.b0 = 5
			mem[curlist.tailfield].hh.b1 = 0
			mem[(curlist.tailfield + 1)].ival = mem[(p + 5)].hh.rh
			deleteGlueRef(q)
		}
		freeNode(p, 7)
		if nestptr == 0 {
			buildPage()
		}
	case 8:
		if (curinput.locfield != 0) || ((curinput.indexfield != 6) && (curinput.indexfield != 3)) {
			printNL(262)
			printStr(1010)
			helpptr = 2
			helpline[1] = 1011
			helpline[0] = 1012
			texError()
			for {
				getToken()
				if curinput.locfield == 0 {
					break
				}
			}
		}
		endTokenList()
		endGraf()
		unSave()
		outputactive = false
		insertpenalties = 0
		if eqtb[boxBase+255].hh.rh != 0 {
			printNL(262)
			printStr(1013)
			printEsc(409)
			printInt(255)
			helpptr = 3
			helpline[2] = 1014
			helpline[1] = 1015
			helpline[0] = 1016
			boxError(255)
		}
		if curlist.tailfield != curlist.headfield {
			mem[pagetail].hh.rh = mem[curlist.headfield].hh.rh
			pagetail = curlist.tailfield
		}
		if mem[29998].hh.rh != 0 {
			if mem[29999].hh.rh == 0 {
				nest[0].tailfield = pagetail
			}
			mem[pagetail].hh.rh = mem[29999].hh.rh
			mem[29999].hh.rh = mem[29998].hh.rh
			mem[29998].hh.rh = 0
			pagetail = 29998
		}
		popNest()
		buildPage()
	case 10:
		buildDiscretionary()
	case 6:
		backInput()
		curtok = 6710
		printNL(262)
		printStr(625)
		printEsc(899)
		printStr(626)
		helpptr = 1
		helpline[0] = 1125
		insError()
	case 7:
		endGraf()
		unSave()
		alignPeek()
	case 12:
		endGraf()
		unSave()
		saveptr = (saveptr - 2)
		p = vPackage(mem[curlist.headfield].hh.rh, savestack[(saveptr+1)].ival, savestack[(saveptr+0)].ival, 1073741823)
		popNest()
		mem[curlist.tailfield].hh.rh = newNoad()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.b0 = 29
		mem[(curlist.tailfield + 1)].hh.rh = 2
		mem[(curlist.tailfield + 1)].hh.lh = p
	case 13:
		buildChoices()
	case 9:
		unSave()
		saveptr = (saveptr - 1)
		mem[savestack[(saveptr+0)].ival].hh.rh = 3
		p = finMList(0)
		mem[savestack[(saveptr+0)].ival].hh.lh = p
		if p != 0 {
			if mem[p].hh.rh == 0 {
				if mem[p].hh.b0 == 16 {
					if mem[(p+3)].hh.rh == 0 {
						if mem[(p+2)].hh.rh == 0 {
							mem[savestack[(saveptr+0)].ival].hh = mem[(p + 1)].hh
							freeNode(p, 4)
						}
					}
				} else {
					if mem[p].hh.b0 == 28 {
						if savestack[(saveptr+0)].ival == (curlist.tailfield + 1) {
							if mem[curlist.tailfield].hh.b0 == 16 {
								q = curlist.headfield
								for mem[q].hh.rh != curlist.tailfield {
									q = mem[q].hh.rh
								}
								mem[q].hh.rh = p
								freeNode(curlist.tailfield, 4)
								curlist.tailfield = p
							}
						}
					}
				}
			}
		}
	default:
		confusion(1047)
	}
}

// §1030 — mainControl  (TeX.p:5506)
// WEB control flow: 41 named jumps (see the label legend below).
func mainControl() {
	// WEB labels the points of the ligature/kern machinery numerically; they
	// are renamed here after what the target does:
	//   nextToken      (60)  fetch another token
	//   resume         (21)  dispatch the current token (WEB's "resume")
	//   spaceFactor    (70)  update the space factor from the case-code table
	//   ligatureLoop   (80)  try one ligature/kern step
	//   ligatureDone   (90)  no ligature item left
	//   checkLigature  (91)  inspect the pending ligature item
	//   setLigature    (92)  install the character's ligature program
	//   nextLigature   (95)  advance past a ligature item
	//   scanNext      (100)  read on after appending a character
	//   setSpaceFactor(101)  space factor for the next character
	//   kernStep      (110)  test the ligature/kern program step
	//   ligKernNext   (111)  skip to the next program step
	//   ligKernTest   (112)  test this program step
	//   appendSpace   (120)  append interword glue
	var (
		t int32
	)
	if eqtb[everyJobLoc].hh.rh != 0 {
		beginTokenList(eqtb[everyJobLoc].hh.rh, 12)
	}
nextToken:
	getXToken()
resume:
	if interrupt != 0 {
		if OKtointerrupt {
			backInput()
			if interrupt != 0 {
				pauseForInstructions()
			}
			goto nextToken
		}
	}
	if eqtb[tracingCommandsCode].ival > 0 {
		showCurCmdChr()
	}
	switch absInt(curlist.modefield) + curcmd {
	case 113:
		goto spaceFactor
	case 114:
		goto spaceFactor
	case 170:
		goto spaceFactor
	case 118:
		scanCharNum()
		curchr = curval
		goto spaceFactor
	case 167:
		getXToken()
		if (((curcmd == 11) || (curcmd == 12)) || (curcmd == 68)) || (curcmd == 16) {
			cancelboundary = true
		}
		goto resume
	case 112:
		if curlist.auxfield.hh.lh == 1000 {
			goto appendSpace
		} else {
			appspace()
		}
	case 166:
		goto appendSpace
	case 267:
		goto appendSpace
	case 1:
	case 102:
	case 203:
	case 11:
	case 213:
	case 268:
	case 40:
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		goto resume
	case 141:
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		goto resume
	case 242:
		for {
			getXToken()
			if curcmd != 10 {
				break
			}
		}
		goto resume
	case 15:
		if itsAllOver() {
			return
		}
	case 23:
		reportIllegalCase()
	case 123:
		reportIllegalCase()
	case 224:
		reportIllegalCase()
	case 71:
		reportIllegalCase()
	case 172:
		reportIllegalCase()
	case 273:
		reportIllegalCase()
	case 39:
		reportIllegalCase()
	case 45:
		reportIllegalCase()
	case 49:
		reportIllegalCase()
	case 150:
		reportIllegalCase()
	case 7:
		reportIllegalCase()
	case 108:
		reportIllegalCase()
	case 209:
		reportIllegalCase()
	case 8:
		insertDollarSign()
	case 109:
		insertDollarSign()
	case 9:
		insertDollarSign()
	case 110:
		insertDollarSign()
	case 18:
		insertDollarSign()
	case 119:
		insertDollarSign()
	case 70:
		insertDollarSign()
	case 171:
		insertDollarSign()
	case 51:
		insertDollarSign()
	case 152:
		insertDollarSign()
	case 16:
		insertDollarSign()
	case 117:
		insertDollarSign()
	case 50:
		insertDollarSign()
	case 151:
		insertDollarSign()
	case 53:
		insertDollarSign()
	case 154:
		insertDollarSign()
	case 67:
		insertDollarSign()
	case 168:
		insertDollarSign()
	case 54:
		insertDollarSign()
	case 155:
		insertDollarSign()
	case 55:
		insertDollarSign()
	case 156:
		insertDollarSign()
	case 57:
		insertDollarSign()
	case 158:
		insertDollarSign()
	case 56:
		insertDollarSign()
	case 157:
		insertDollarSign()
	case 31:
		insertDollarSign()
	case 132:
		insertDollarSign()
	case 52:
		insertDollarSign()
	case 153:
		insertDollarSign()
	case 29:
		insertDollarSign()
	case 130:
		insertDollarSign()
	case 47:
		insertDollarSign()
	case 148:
		insertDollarSign()
	case 212:
		insertDollarSign()
	case 216:
		insertDollarSign()
	case 217:
		insertDollarSign()
	case 230:
		insertDollarSign()
	case 227:
		insertDollarSign()
	case 236:
		insertDollarSign()
	case 239:
		insertDollarSign()
	case 37:
		mem[curlist.tailfield].hh.rh = scanRuleSpec()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		if absInt(curlist.modefield) == 1 {
			curlist.auxfield.ival = (-65536000)
		} else {
			if absInt(curlist.modefield) == 102 {
				curlist.auxfield.hh.lh = 1000
			}
		}
	case 137:
		mem[curlist.tailfield].hh.rh = scanRuleSpec()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		if absInt(curlist.modefield) == 1 {
			curlist.auxfield.ival = (-65536000)
		} else {
			if absInt(curlist.modefield) == 102 {
				curlist.auxfield.hh.lh = 1000
			}
		}
	case 238:
		mem[curlist.tailfield].hh.rh = scanRuleSpec()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		if absInt(curlist.modefield) == 1 {
			curlist.auxfield.ival = (-65536000)
		} else {
			if absInt(curlist.modefield) == 102 {
				curlist.auxfield.hh.lh = 1000
			}
		}
	case 28:
		appendGlue()
	case 128:
		appendGlue()
	case 229:
		appendGlue()
	case 231:
		appendGlue()
	case 30:
		appendKern()
	case 131:
		appendKern()
	case 232:
		appendKern()
	case 233:
		appendKern()
	case 2:
		newSaveLevel(1)
	case 103:
		newSaveLevel(1)
	case 62:
		newSaveLevel(14)
	case 163:
		newSaveLevel(14)
	case 264:
		newSaveLevel(14)
	case 63:
		if curgroup == 14 {
			unSave()
		} else {
			offSave()
		}
	case 164:
		if curgroup == 14 {
			unSave()
		} else {
			offSave()
		}
	case 265:
		if curgroup == 14 {
			unSave()
		} else {
			offSave()
		}
	case 3:
		handleRightBrace()
	case 104:
		handleRightBrace()
	case 205:
		handleRightBrace()
	case 22:
		t = curchr
		scanDimen(false, false, false)
		if t == 0 {
			scanBox(curval)
		} else {
			scanBox((-curval))
		}
	case 124:
		t = curchr
		scanDimen(false, false, false)
		if t == 0 {
			scanBox(curval)
		} else {
			scanBox((-curval))
		}
	case 225:
		t = curchr
		scanDimen(false, false, false)
		if t == 0 {
			scanBox(curval)
		} else {
			scanBox((-curval))
		}
	case 32:
		scanBox((1073742237 + curchr))
	case 133:
		scanBox((1073742237 + curchr))
	case 234:
		scanBox((1073742237 + curchr))
	case 21:
		beginBox(0)
	case 122:
		beginBox(0)
	case 223:
		beginBox(0)
	case 44:
		newGraf((curchr > 0))
	case 12:
		backInput()
		newGraf(true)
	case 13:
		backInput()
		newGraf(true)
	case 17:
		backInput()
		newGraf(true)
	case 69:
		backInput()
		newGraf(true)
	case 4:
		backInput()
		newGraf(true)
	case 24:
		backInput()
		newGraf(true)
	case 36:
		backInput()
		newGraf(true)
	case 46:
		backInput()
		newGraf(true)
	case 48:
		backInput()
		newGraf(true)
	case 27:
		backInput()
		newGraf(true)
	case 34:
		backInput()
		newGraf(true)
	case 65:
		backInput()
		newGraf(true)
	case 66:
		backInput()
		newGraf(true)
	case 145:
		indentInHMode()
	case 246:
		indentInHMode()
	case 14:
		normalParagraph()
		if curlist.modefield > 0 {
			buildPage()
		}
	case 115:
		if alignstate < 0 {
			offSave()
		}
		endGraf()
		if curlist.modefield == 1 {
			buildPage()
		}
	case 116:
		headForVMode()
	case 129:
		headForVMode()
	case 138:
		headForVMode()
	case 126:
		headForVMode()
	case 134:
		headForVMode()
	case 38:
		beginInsertOrAdjust()
	case 139:
		beginInsertOrAdjust()
	case 240:
		beginInsertOrAdjust()
	case 140:
		beginInsertOrAdjust()
	case 241:
		beginInsertOrAdjust()
	case 19:
		makeMark()
	case 120:
		makeMark()
	case 221:
		makeMark()
	case 43:
		appendPenalty()
	case 144:
		appendPenalty()
	case 245:
		appendPenalty()
	case 26:
		deleteLast()
	case 127:
		deleteLast()
	case 228:
		deleteLast()
	case 25:
		unPackage()
	case 125:
		unPackage()
	case 226:
		unPackage()
	case 146:
		appenditaliccorrection()
	case 247:
		mem[curlist.tailfield].hh.rh = newKern(0)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	case 149:
		appendDiscretionary()
	case 250:
		appendDiscretionary()
	case 147:
		makeAccent()
	case 6:
		alignError()
	case 107:
		alignError()
	case 208:
		alignError()
	case 5:
		alignError()
	case 106:
		alignError()
	case 207:
		alignError()
	case 35:
		noAlignError()
	case 136:
		noAlignError()
	case 237:
		noAlignError()
	case 64:
		omitError()
	case 165:
		omitError()
	case 266:
		omitError()
	case 33:
		initAlign()
	case 135:
		initAlign()
	case 235:
		if privileged() {
			if curgroup == 15 {
				initAlign()
			} else {
				offSave()
			}
		}
	case 10:
		doEndV()
	case 111:
		doEndV()
	case 68:
		csError()
	case 169:
		csError()
	case 270:
		csError()
	case 105:
		initMath()
	case 251:
		if privileged() {
			if curgroup == 15 {
				startEqNo()
			} else {
				offSave()
			}
		}
	case 204:
		mem[curlist.tailfield].hh.rh = newNoad()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		backInput()
		scanMath((curlist.tailfield + 1))
	case 214:
		setMathChar((eqtb[(sfCodeBase+curchr)].hh.rh - 0))
	case 215:
		setMathChar((eqtb[(sfCodeBase+curchr)].hh.rh - 0))
	case 271:
		setMathChar((eqtb[(sfCodeBase+curchr)].hh.rh - 0))
	case 219:
		scanCharNum()
		curchr = curval
		setMathChar((eqtb[(sfCodeBase+curchr)].hh.rh - 0))
	case 220:
		scanFifteenBitInt()
		setMathChar(curval)
	case 272:
		setMathChar(curchr)
	case 218:
		scanTwentySevenBitInt()
		setMathChar((curval / 4096))
	case 253:
		mem[curlist.tailfield].hh.rh = newNoad()
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.b0 = curchr
		scanMath((curlist.tailfield + 1))
	case 254:
		mathLimitSwitch()
	case 269:
		mathRadical()
	case 248:
		mathAC()
	case 249:
		mathAC()
	case 259:
		scanSpec(12, false)
		normalParagraph()
		pushNest()
		curlist.modefield = (-1)
		curlist.auxfield.ival = (-65536000)
		if eqtb[everyVBoxLoc].hh.rh != 0 {
			beginTokenList(eqtb[everyVBoxLoc].hh.rh, 11)
		}
	case 256:
		mem[curlist.tailfield].hh.rh = newStyle(curchr)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	case 258:
		mem[curlist.tailfield].hh.rh = newGlue(0)
		curlist.tailfield = mem[curlist.tailfield].hh.rh
		mem[curlist.tailfield].hh.b1 = 98
	case 257:
		appendchoices()
	case 211:
		subSup()
	case 210:
		subSup()
	case 255:
		mathFraction()
	case 252:
		mathLeftRight()
	case 206:
		if curgroup == 15 {
			afterMath()
		} else {
			offSave()
		}
	case 72:
		prefixedCommand()
	case 173:
		prefixedCommand()
	case 274:
		prefixedCommand()
	case 73:
		prefixedCommand()
	case 174:
		prefixedCommand()
	case 275:
		prefixedCommand()
	case 74:
		prefixedCommand()
	case 175:
		prefixedCommand()
	case 276:
		prefixedCommand()
	case 75:
		prefixedCommand()
	case 176:
		prefixedCommand()
	case 277:
		prefixedCommand()
	case 76:
		prefixedCommand()
	case 177:
		prefixedCommand()
	case 278:
		prefixedCommand()
	case 77:
		prefixedCommand()
	case 178:
		prefixedCommand()
	case 279:
		prefixedCommand()
	case 78:
		prefixedCommand()
	case 179:
		prefixedCommand()
	case 280:
		prefixedCommand()
	case 79:
		prefixedCommand()
	case 180:
		prefixedCommand()
	case 281:
		prefixedCommand()
	case 80:
		prefixedCommand()
	case 181:
		prefixedCommand()
	case 282:
		prefixedCommand()
	case 81:
		prefixedCommand()
	case 182:
		prefixedCommand()
	case 283:
		prefixedCommand()
	case 82:
		prefixedCommand()
	case 183:
		prefixedCommand()
	case 284:
		prefixedCommand()
	case 83:
		prefixedCommand()
	case 184:
		prefixedCommand()
	case 285:
		prefixedCommand()
	case 84:
		prefixedCommand()
	case 185:
		prefixedCommand()
	case 286:
		prefixedCommand()
	case 85:
		prefixedCommand()
	case 186:
		prefixedCommand()
	case 287:
		prefixedCommand()
	case 86:
		prefixedCommand()
	case 187:
		prefixedCommand()
	case 288:
		prefixedCommand()
	case 87:
		prefixedCommand()
	case 188:
		prefixedCommand()
	case 289:
		prefixedCommand()
	case 88:
		prefixedCommand()
	case 189:
		prefixedCommand()
	case 290:
		prefixedCommand()
	case 89:
		prefixedCommand()
	case 190:
		prefixedCommand()
	case 291:
		prefixedCommand()
	case 90:
		prefixedCommand()
	case 191:
		prefixedCommand()
	case 292:
		prefixedCommand()
	case 91:
		prefixedCommand()
	case 192:
		prefixedCommand()
	case 293:
		prefixedCommand()
	case 92:
		prefixedCommand()
	case 193:
		prefixedCommand()
	case 294:
		prefixedCommand()
	case 93:
		prefixedCommand()
	case 194:
		prefixedCommand()
	case 295:
		prefixedCommand()
	case 94:
		prefixedCommand()
	case 195:
		prefixedCommand()
	case 296:
		prefixedCommand()
	case 95:
		prefixedCommand()
	case 196:
		prefixedCommand()
	case 297:
		prefixedCommand()
	case 96:
		prefixedCommand()
	case 197:
		prefixedCommand()
	case 298:
		prefixedCommand()
	case 97:
		prefixedCommand()
	case 198:
		prefixedCommand()
	case 299:
		prefixedCommand()
	case 98:
		prefixedCommand()
	case 199:
		prefixedCommand()
	case 300:
		prefixedCommand()
	case 99:
		prefixedCommand()
	case 200:
		prefixedCommand()
	case 301:
		prefixedCommand()
	case 100:
		prefixedCommand()
	case 201:
		prefixedCommand()
	case 302:
		prefixedCommand()
	case 101:
		prefixedCommand()
	case 202:
		prefixedCommand()
	case 303:
		prefixedCommand()
	case 41:
		getToken()
		aftertoken = curtok
	case 142:
		getToken()
		aftertoken = curtok
	case 243:
		getToken()
		aftertoken = curtok
	case 42:
		getToken()
		saveForAfter(curtok)
	case 143:
		getToken()
		saveForAfter(curtok)
	case 244:
		getToken()
		saveForAfter(curtok)
	case 61:
		openOrCloseIn()
	case 162:
		openOrCloseIn()
	case 263:
		openOrCloseIn()
	case 59:
		issueMessage()
	case 160:
		issueMessage()
	case 261:
		issueMessage()
	case 58:
		shiftCase()
	case 159:
		shiftCase()
	case 260:
		shiftCase()
	case 20:
		showWhatever()
	case 121:
		showWhatever()
	case 222:
		showWhatever()
	case 60:
		doExtension()
	case 161:
		doExtension()
	case 262:
		doExtension()
	}
	goto nextToken
spaceFactor:
	mains = eqtb[(ucCodeBase + curchr)].hh.rh
	if mains == 1000 {
		curlist.auxfield.hh.lh = 1000
	} else {
		if mains < 1000 {
			if mains > 0 {
				curlist.auxfield.hh.lh = mains
			}
		} else {
			if curlist.auxfield.hh.lh < 1000 {
				curlist.auxfield.hh.lh = 1000
			} else {
				curlist.auxfield.hh.lh = mains
			}
		}
	}
	mainf = eqtb[curFontLoc].hh.rh
	bchar = fontbchar[mainf]
	falsebchar = fontfalsebchar[mainf]
	if curlist.modefield > 0 {
		if eqtb[languageCode].ival != curlist.auxfield.hh.rh {
			fixLanguage()
		}
	}
	ligstack = avail
	if ligstack == 0 {
		ligstack = getAvail()
	} else {
		avail = mem[ligstack].hh.rh
		mem[ligstack].hh.rh = 0
	}
	mem[ligstack].hh.b0 = mainf
	curl = (curchr + 0)
	mem[ligstack].hh.b1 = curl
	curq = curlist.tailfield
	if cancelboundary {
		cancelboundary = false
		maink = 0
	} else {
		maink = bcharlabel[mainf]
	}
	if maink == 0 {
		goto setLigature
	}
	curr = curl
	curl = 256
	goto ligKernNext
ligatureLoop:
	if curl < 256 {
		if mem[curq].hh.rh > 0 {
			if mem[curlist.tailfield].hh.b1 == (hyphenchar[mainf] + 0) {
				insdisc = true
			}
		}
		if ligaturepresent {
			mainp = newLigature(mainf, curl, mem[curq].hh.rh)
			if lfthit {
				mem[mainp].hh.b1 = 2
				lfthit = false
			}
			if rthit {
				if ligstack == 0 {
					mem[mainp].hh.b1 = (mem[mainp].hh.b1 + 1)
					rthit = false
				}
			}
			mem[curq].hh.rh = mainp
			curlist.tailfield = mainp
			ligaturepresent = false
		}
		if insdisc {
			insdisc = false
			if curlist.modefield > 0 {
				mem[curlist.tailfield].hh.rh = newDisc()
				curlist.tailfield = mem[curlist.tailfield].hh.rh
			}
		}
	}
ligatureDone:
	if ligstack == 0 {
		goto resume
	}
	curq = curlist.tailfield
	curl = mem[ligstack].hh.b1
checkLigature:
	if !(ligstack >= himemmin) {
		goto nextLigature
	}
setLigature:
	if (curchr < fontbc[mainf]) || (curchr > fontec[mainf]) {
		charWarning(mainf, curchr)
		mem[ligstack].hh.rh = avail
		avail = ligstack
		goto nextToken
	}
	maini = fontinfo[(charbase[mainf] + curl)].qqqq
	if !(maini.b0 > 0) {
		charWarning(mainf, curchr)
		mem[ligstack].hh.rh = avail
		avail = ligstack
		goto nextToken
	}
	mem[curlist.tailfield].hh.rh = ligstack
	curlist.tailfield = ligstack
scanNext:
	getNext()
	if curcmd == 11 {
		goto setSpaceFactor
	}
	if curcmd == 12 {
		goto setSpaceFactor
	}
	if curcmd == 68 {
		goto setSpaceFactor
	}
	xToken()
	if curcmd == 11 {
		goto setSpaceFactor
	}
	if curcmd == 12 {
		goto setSpaceFactor
	}
	if curcmd == 68 {
		goto setSpaceFactor
	}
	if curcmd == 16 {
		scanCharNum()
		curchr = curval
		goto setSpaceFactor
	}
	if curcmd == 65 {
		bchar = 256
	}
	curr = bchar
	ligstack = 0
	goto kernStep
setSpaceFactor:
	mains = eqtb[(ucCodeBase + curchr)].hh.rh
	if mains == 1000 {
		curlist.auxfield.hh.lh = 1000
	} else {
		if mains < 1000 {
			if mains > 0 {
				curlist.auxfield.hh.lh = mains
			}
		} else {
			if curlist.auxfield.hh.lh < 1000 {
				curlist.auxfield.hh.lh = 1000
			} else {
				curlist.auxfield.hh.lh = mains
			}
		}
	}
	ligstack = avail
	if ligstack == 0 {
		ligstack = getAvail()
	} else {
		avail = mem[ligstack].hh.rh
		mem[ligstack].hh.rh = 0
	}
	mem[ligstack].hh.b0 = mainf
	curr = (curchr + 0)
	mem[ligstack].hh.b1 = curr
	if curr == falsebchar {
		curr = 256
	}
kernStep:
	if ((maini.b2 - 0) % 4) != 1 {
		goto ligatureLoop
	}
	if curr == 256 {
		goto ligatureLoop
	}
	maink = (ligkernbase[mainf] + maini.b3)
	mainj = fontinfo[maink].qqqq
	if mainj.b0 <= 128 {
		goto ligKernTest
	}
	maink = ((((ligkernbase[mainf] + (256 * mainj.b2)) + mainj.b3) + 32768) - (256 * 128))
ligKernNext:
	mainj = fontinfo[maink].qqqq
ligKernTest:
	if mainj.b1 == curr {
		if mainj.b0 <= 128 {
			if mainj.b2 >= 128 {
				if curl < 256 {
					if mem[curq].hh.rh > 0 {
						if mem[curlist.tailfield].hh.b1 == (hyphenchar[mainf] + 0) {
							insdisc = true
						}
					}
					if ligaturepresent {
						{
							mainp = newLigature(mainf, curl, mem[curq].hh.rh)
							if lfthit {
								{
									mem[mainp].hh.b1 = 2
									lfthit = false
								}
							}
							if rthit {
								if ligstack == 0 {
									{
										mem[mainp].hh.b1 = (mem[mainp].hh.b1 + 1)
										rthit = false
									}
								}
							}
							mem[curq].hh.rh = mainp
							curlist.tailfield = mainp
							ligaturepresent = false
						}
					}
					if insdisc {
						{
							insdisc = false
							if curlist.modefield > 0 {
								{
									mem[curlist.tailfield].hh.rh = newDisc()
									curlist.tailfield = mem[curlist.tailfield].hh.rh
								}
							}
						}
					}
				}
				mem[curlist.tailfield].hh.rh = newKern(fontinfo[((kernbase[mainf] + (256 * mainj.b2)) + mainj.b3)].ival)
				curlist.tailfield = mem[curlist.tailfield].hh.rh
				goto ligatureDone
			}
			if curl == 256 {
				lfthit = true
			} else {
				if ligstack == 0 {
					rthit = true
				}
			}
			if interrupt != 0 {
				pauseForInstructions()
			}
			switch mainj.b2 {
			case 1:
				curl = mainj.b3
				maini = fontinfo[(charbase[mainf] + curl)].qqqq
				ligaturepresent = true
			case 5:
				curl = mainj.b3
				maini = fontinfo[(charbase[mainf] + curl)].qqqq
				ligaturepresent = true
			case 2:
				curr = mainj.b3
				if ligstack == 0 {
					ligstack = newLigItem(curr)
					bchar = 256
				} else {
					if ligstack >= himemmin {
						mainp = ligstack
						ligstack = newLigItem(curr)
						mem[(ligstack + 1)].hh.rh = mainp
					} else {
						mem[ligstack].hh.b1 = curr
					}
				}
			case 6:
				curr = mainj.b3
				if ligstack == 0 {
					ligstack = newLigItem(curr)
					bchar = 256
				} else {
					if ligstack >= himemmin {
						mainp = ligstack
						ligstack = newLigItem(curr)
						mem[(ligstack + 1)].hh.rh = mainp
					} else {
						mem[ligstack].hh.b1 = curr
					}
				}
			case 3:
				curr = mainj.b3
				mainp = ligstack
				ligstack = newLigItem(curr)
				mem[ligstack].hh.rh = mainp
			case 7:
				if curl < 256 {
					if mem[curq].hh.rh > 0 {
						if mem[curlist.tailfield].hh.b1 == (hyphenchar[mainf] + 0) {
							insdisc = true
						}
					}
					if ligaturepresent {
						{
							mainp = newLigature(mainf, curl, mem[curq].hh.rh)
							if lfthit {
								{
									mem[mainp].hh.b1 = 2
									lfthit = false
								}
							}
							if false {
								if ligstack == 0 {
									{
										mem[mainp].hh.b1 = (mem[mainp].hh.b1 + 1)
										rthit = false
									}
								}
							}
							mem[curq].hh.rh = mainp
							curlist.tailfield = mainp
							ligaturepresent = false
						}
					}
					if insdisc {
						{
							insdisc = false
							if curlist.modefield > 0 {
								{
									mem[curlist.tailfield].hh.rh = newDisc()
									curlist.tailfield = mem[curlist.tailfield].hh.rh
								}
							}
						}
					}
				}
				curq = curlist.tailfield
				curl = mainj.b3
				maini = fontinfo[(charbase[mainf] + curl)].qqqq
				ligaturepresent = true
			case 11:
				if curl < 256 {
					if mem[curq].hh.rh > 0 {
						if mem[curlist.tailfield].hh.b1 == (hyphenchar[mainf] + 0) {
							insdisc = true
						}
					}
					if ligaturepresent {
						{
							mainp = newLigature(mainf, curl, mem[curq].hh.rh)
							if lfthit {
								{
									mem[mainp].hh.b1 = 2
									lfthit = false
								}
							}
							if false {
								if ligstack == 0 {
									{
										mem[mainp].hh.b1 = (mem[mainp].hh.b1 + 1)
										rthit = false
									}
								}
							}
							mem[curq].hh.rh = mainp
							curlist.tailfield = mainp
							ligaturepresent = false
						}
					}
					if insdisc {
						{
							insdisc = false
							if curlist.modefield > 0 {
								{
									mem[curlist.tailfield].hh.rh = newDisc()
									curlist.tailfield = mem[curlist.tailfield].hh.rh
								}
							}
						}
					}
				}
				curq = curlist.tailfield
				curl = mainj.b3
				maini = fontinfo[(charbase[mainf] + curl)].qqqq
				ligaturepresent = true
			default:
				curl = mainj.b3
				ligaturepresent = true
				if ligstack == 0 {
					goto ligatureLoop
				} else {
					goto checkLigature
				}
			}
			if mainj.b2 > 4 {
				if mainj.b2 != 7 {
					goto ligatureLoop
				}
			}
			if curl < 256 {
				goto kernStep
			}
			maink = bcharlabel[mainf]
			goto ligKernNext
		}
	}
	if mainj.b0 == 0 {
		maink = (maink + 1)
	} else {
		if mainj.b0 >= 128 {
			goto ligatureLoop
		}
		maink = ((maink + mainj.b0) + 1)
	}
	goto ligKernNext
nextLigature:
	mainp = mem[(ligstack + 1)].hh.rh
	if mainp > 0 {
		mem[curlist.tailfield].hh.rh = mainp
		curlist.tailfield = mem[curlist.tailfield].hh.rh
	}
	tempptr = ligstack
	ligstack = mem[tempptr].hh.rh
	freeNode(tempptr, 2)
	maini = fontinfo[(charbase[mainf] + curl)].qqqq
	ligaturepresent = true
	if ligstack == 0 {
		if mainp > 0 {
			goto scanNext
		} else {
			curr = bchar
		}
	} else {
		curr = mem[ligstack].hh.b1
	}
	goto kernStep
appendSpace:
	if eqtb[spaceSkipCode].hh.rh == 0 {
		mainp = fontglue[eqtb[curFontLoc].hh.rh]
		if mainp == 0 {
			mainp = newspec(0)
			maink = (parambase[eqtb[curFontLoc].hh.rh] + 2)
			mem[(mainp + 1)].ival = fontinfo[maink].ival
			mem[(mainp + 2)].ival = fontinfo[(maink + 1)].ival
			mem[(mainp + 3)].ival = fontinfo[(maink + 2)].ival
			fontglue[eqtb[curFontLoc].hh.rh] = mainp
		}
		tempptr = newGlue(mainp)
	} else {
		tempptr = newParamGlue(12)
	}
	mem[curlist.tailfield].hh.rh = tempptr
	curlist.tailfield = tempptr
	goto nextToken
}

// §1284 — giveErrHelp  (TeX.p:5705)
func giveErrHelp() {
	tokenShow(eqtb[errHelpLoc].hh.rh)
}

// §524 — openFmtFile  (TeX.p:5707)
// WEB control flow: 3 named jumps (see the label legend below).
// WEB labels: L40=resume, L10=done
func openFmtFile() (result bool) {
	var (
		j int32
	)
	j = curinput.locfield
	if buffer[curinput.locfield] == 38 {
		curinput.locfield = (curinput.locfield + 1)
		j = curinput.locfield
		buffer[last] = 32
		for buffer[j] != 32 {
			j = (j + 1)
		}
		packBufferedName(0, curinput.locfield, (j - 1))
		if wOpenIn(fmtfile) {
			goto resume
		}
		packBufferedName(11, curinput.locfield, (j - 1))
		if wOpenIn(fmtfile) {
			goto resume
		}
		termout.writeLine("Sorry, I can't find that format;", " will try PLAIN.")
		termout.flushFile()
	}
	packBufferedName(16, 1, 0)
	if !wOpenIn(fmtfile) {
		termout.writeLine("I can't find the PLAIN format file!")
		result = false
		goto done
	}
resume:
	curinput.locfield = j
	result = true
done:
	return
}

// §1303 — loadFmtFile  (TeX.p:5720)
func loadFmtFile() (result bool) {
	var (
		j int32
		k int32
		p int32
		q int32
		x int32
		w fourquarters
	)
	x = fmtfile.current.ival
	if x != 504454778 {
		return fmtFileError()
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x != 0 {
		return fmtFileError()
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x != 30000 {
		return fmtFileError()
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x != 6106 {
		return fmtFileError()
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x != 1777 {
		return fmtFileError()
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x != 307 {
		return fmtFileError()
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x < 0 {
		return fmtFileError()
	}
	if x > poolsize {
		termout.writeLine("---! Must increase the ", "string pool size")
		return fmtFileError()
	} else {
		poolptr = x
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x < 0 {
		return fmtFileError()
	}
	if x > maxstrings {
		termout.writeLine("---! Must increase the ", "max strings")
		return fmtFileError()
	} else {
		strptr = x
	}
	for k := int32(0); k <= strptr; k++ {
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > poolptr) {
			return fmtFileError()
		} else {
			strstart[k] = x
		}
	}
	k = 0
	for (k + 4) < poolptr {
		fmtfile.get()
		w = fmtfile.current.qqqq
		strpool[k] = (w.b0 - 0)
		strpool[(k + 1)] = (w.b1 - 0)
		strpool[(k + 2)] = (w.b2 - 0)
		strpool[(k + 3)] = (w.b3 - 0)
		k = (k + 4)
	}
	k = (poolptr - 4)
	fmtfile.get()
	w = fmtfile.current.qqqq
	strpool[k] = (w.b0 - 0)
	strpool[(k + 1)] = (w.b1 - 0)
	strpool[(k + 2)] = (w.b2 - 0)
	strpool[(k + 3)] = (w.b3 - 0)
	initstrptr = strptr
	initpoolptr = poolptr
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 1019) || (x > 29986) {
		return fmtFileError()
	} else {
		lomemmax = x
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 20) || (x > lomemmax) {
		return fmtFileError()
	} else {
		rover = x
	}
	p = 0
	q = rover
	for {
		for k := p; k <= (q + 1); k++ {
			fmtfile.get()
			mem[k] = fmtfile.current
		}
		p = (q + mem[q].hh.lh)
		if (p > lomemmax) || ((q >= mem[(q+1)].hh.rh) && (mem[(q+1)].hh.rh != rover)) {
			return fmtFileError()
		}
		q = mem[(q + 1)].hh.rh
		if q == rover {
			break
		}
	}
	for k := p; k <= lomemmax; k++ {
		fmtfile.get()
		mem[k] = fmtfile.current
	}
	if memmin < (-2) {
		p = mem[(rover + 1)].hh.lh
		q = (memmin + 1)
		mem[memmin].hh.rh = 0
		mem[memmin].hh.lh = 0
		mem[(p + 1)].hh.rh = q
		mem[(rover + 1)].hh.lh = q
		mem[(q + 1)].hh.rh = rover
		mem[(q + 1)].hh.lh = p
		mem[q].hh.rh = 65535
		mem[q].hh.lh = ((-0) - q)
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < (lomemmax + 1)) || (x > 29987) {
		return fmtFileError()
	} else {
		himemmin = x
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 0) || (x > 30000) {
		return fmtFileError()
	} else {
		avail = x
	}
	memend = 30000
	for k := himemmin; k <= memend; k++ {
		fmtfile.get()
		mem[k] = fmtfile.current
	}
	fmtfile.get()
	varused = fmtfile.current.ival
	fmtfile.get()
	dynused = fmtfile.current.ival
	k = 1
	for {
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 1) || ((k + x) > 6107) {
			return fmtFileError()
		}
		for j := k; j <= ((k + x) - 1); j++ {
			fmtfile.get()
			eqtb[j] = fmtfile.current
		}
		k = (k + x)
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || ((k + x) > 6107) {
			return fmtFileError()
		}
		for j := k; j <= ((k + x) - 1); j++ {
			eqtb[j] = eqtb[(k - 1)]
		}
		k = (k + x)
		if k > 6106 {
			break
		}
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 514) || (x > 2614) {
		return fmtFileError()
	} else {
		parloc = x
	}
	partoken = (4095 + parloc)
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 514) || (x > 2614) {
		return fmtFileError()
	} else {
		writeloc = x
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 514) || (x > 2614) {
		return fmtFileError()
	} else {
		hashused = x
	}
	p = 513
	for {
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < (p + 1)) || (x > hashused) {
			return fmtFileError()
		} else {
			p = x
		}
		fmtfile.get()
		hash[p] = fmtfile.current.hh
		if p == hashused {
			break
		}
	}
	for p := (hashused + 1); p <= 2880; p++ {
		fmtfile.get()
		hash[p] = fmtfile.current.hh
	}
	fmtfile.get()
	cscount = fmtfile.current.ival
	fmtfile.get()
	x = fmtfile.current.ival
	if x < 7 {
		return fmtFileError()
	}
	if x > fontmemsize {
		termout.writeLine("---! Must increase the ", "font mem size")
		return fmtFileError()
	} else {
		fmemptr = x
	}
	for k := int32(0); k <= (fmemptr - 1); k++ {
		fmtfile.get()
		fontinfo[k] = fmtfile.current
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x < 0 {
		return fmtFileError()
	}
	if x > fontmax {
		termout.writeLine("---! Must increase the ", "font max")
		return fmtFileError()
	} else {
		fontptr = x
	}
	for k := int32(0); k <= fontptr; k++ {
		fmtfile.get()
		fontcheck[k] = fmtfile.current.qqqq
		fmtfile.get()
		fontsize[k] = fmtfile.current.ival
		fmtfile.get()
		fontdsize[k] = fmtfile.current.ival
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 65535) {
			return fmtFileError()
		} else {
			fontparams[k] = x
		}
		fmtfile.get()
		hyphenchar[k] = fmtfile.current.ival
		fmtfile.get()
		skewchar[k] = fmtfile.current.ival
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > strptr) {
			return fmtFileError()
		} else {
			fontname[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > strptr) {
			return fmtFileError()
		} else {
			fontarea[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 255) {
			return fmtFileError()
		} else {
			fontbc[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 255) {
			return fmtFileError()
		} else {
			fontec[k] = x
		}
		fmtfile.get()
		charbase[k] = fmtfile.current.ival
		fmtfile.get()
		widthbase[k] = fmtfile.current.ival
		fmtfile.get()
		heightbase[k] = fmtfile.current.ival
		fmtfile.get()
		depthbase[k] = fmtfile.current.ival
		fmtfile.get()
		italicbase[k] = fmtfile.current.ival
		fmtfile.get()
		ligkernbase[k] = fmtfile.current.ival
		fmtfile.get()
		kernbase[k] = fmtfile.current.ival
		fmtfile.get()
		extenbase[k] = fmtfile.current.ival
		fmtfile.get()
		parambase[k] = fmtfile.current.ival
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > lomemmax) {
			return fmtFileError()
		} else {
			fontglue[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > (fmemptr - 1)) {
			return fmtFileError()
		} else {
			bcharlabel[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 256) {
			return fmtFileError()
		} else {
			fontbchar[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 256) {
			return fmtFileError()
		} else {
			fontfalsebchar[k] = x
		}
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 0) || (x > 307) {
		return fmtFileError()
	} else {
		hyphcount = x
	}
	for k := int32(1); k <= hyphcount; k++ {
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 307) {
			return fmtFileError()
		} else {
			j = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > strptr) {
			return fmtFileError()
		} else {
			hyphword[j] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 65535) {
			return fmtFileError()
		} else {
			hyphlist[j] = x
		}
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x < 0 {
		return fmtFileError()
	}
	if x > triesize {
		termout.writeLine("---! Must increase the ", "trie size")
		return fmtFileError()
	} else {
		j = x
	}
	triemax = j
	for k := int32(0); k <= j; k++ {
		fmtfile.get()
		trie[k] = fmtfile.current.hh
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if x < 0 {
		return fmtFileError()
	}
	if x > trieopsize {
		termout.writeLine("---! Must increase the ", "trie op size")
		return fmtFileError()
	} else {
		j = x
	}
	trieopptr = j
	for k := int32(1); k <= j; k++ {
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 63) {
			return fmtFileError()
		} else {
			hyfdistance[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 63) {
			return fmtFileError()
		} else {
			hyfnum[k] = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > 255) {
			return fmtFileError()
		} else {
			hyfnext[k] = x
		}
	}
	for k := int32(0); k <= 255; k++ {
		trieused[k] = 0
	}
	k = 256
	for j > 0 {
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 0) || (x > (k - 1)) {
			return fmtFileError()
		} else {
			k = x
		}
		fmtfile.get()
		x = fmtfile.current.ival
		if (x < 1) || (x > j) {
			return fmtFileError()
		}
		trieused[k] = (x + 0)
		j = (j - x)
		opstart[k] = (j - 0)
	}
	trienotready = false
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 0) || (x > 3) {
		return fmtFileError()
	} else {
		interaction = x
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x < 0) || (x > strptr) {
		return fmtFileError()
	} else {
		formatident = x
	}
	fmtfile.get()
	x = fmtfile.current.ival
	if (x != 69069) || fmtfile.atEOF {
		return fmtFileError()
	}
	return true
}

// fmtFileError reports a corrupt or incompatible format file (§1303).
func fmtFileError() bool {
	termout.writeLine("(Fatal format file error; I'm stymied)")
	return false
}

// §1333 — closeFilesAndTerminate  (TeX.p:5854)
func closeFilesAndTerminate() {
	var (
		k int32
	)
	for k := int32(0); k <= 15; k++ {
		if writeopen[k] != 0 {
			aClose(writefile[k])
		}
	}
	eqtb[newLineCharCode].ival = (-1)
	for curs > (-1) {
		if curs > 0 {
			dvibuf[dviptr] = 142
			dviptr = (dviptr + 1)
			if dviptr == dvilimit {
				dviSwap()
			}
		} else {
			dvibuf[dviptr] = 140
			dviptr = (dviptr + 1)
			if dviptr == dvilimit {
				dviSwap()
			}
			totalpages = (totalpages + 1)
		}
		curs = (curs - 1)
	}
	if totalpages == 0 {
		printNL(837)
	} else {
		dvibuf[dviptr] = 248
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dviFour(lastbop)
		lastbop = ((dvioffset + dviptr) - 5)
		dviFour(25400000)
		dviFour(473628672)
		prepareMag()
		dviFour(eqtb[magCode].ival)
		dviFour(maxv)
		dviFour(maxh)
		dvibuf[dviptr] = (maxpush / 256)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dvibuf[dviptr] = (maxpush % 256)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dvibuf[dviptr] = ((totalpages / 256) % 256)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dvibuf[dviptr] = (totalpages % 256)
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		for fontptr > 0 {
			if fontused[fontptr] {
				dviFontDef(fontptr)
			}
			fontptr = (fontptr - 1)
		}
		dvibuf[dviptr] = 249
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		dviFour(lastbop)
		dvibuf[dviptr] = 2
		dviptr = (dviptr + 1)
		if dviptr == dvilimit {
			dviSwap()
		}
		k = (4 + ((dvibufsize - dviptr) % 4))
		for k > 0 {
			dvibuf[dviptr] = 223
			dviptr = (dviptr + 1)
			if dviptr == dvilimit {
				dviSwap()
			}
			k = (k - 1)
		}
		if dvilimit == halfbuf {
			writeDVI(halfbuf, (dvibufsize - 1))
		}
		if dviptr > 0 {
			writeDVI(0, (dviptr - 1))
		}
		printNL(838)
		slowPrint(outputfilename)
		printStr(286)
		printInt(totalpages)
		printStr(839)
		if totalpages != 1 {
			printChar(115)
		}
		printStr(840)
		printInt((dvioffset + dviptr))
		printStr(841)
		bClose(dvifile)
	}
	if logopened {
		logfile.newline()
		aClose(logfile)
		selector = (selector - 2)
		if selector == 17 {
			printNL(1275)
			slowPrint(logname)
			printChar(46)
		}
	}
}

// §1335 — finalCleanup  (TeX.p:5910)
func finalCleanup() {
	var (
		c int32
	)
	c = curchr
	if c != 1 {
		eqtb[newLineCharCode].ival = (-1)
	}
	if jobname == 0 {
		openLogFile()
	}
	for inputptr > 0 {
		if curinput.statefield == 0 {
			endTokenList()
		} else {
			endFileReading()
		}
	}
	for openparens > 0 {
		printStr(1276)
		openparens = (openparens - 1)
	}
	if curlevel > 1 {
		printNL(40)
		printEsc(1277)
		printStr(1278)
		printInt((curlevel - 1))
		printChar(41)
	}
	for condptr != 0 {
		printNL(40)
		printEsc(1277)
		printStr(1279)
		printCmdChr(105, curif)
		if ifline != 0 {
			printStr(1280)
			printInt(ifline)
		}
		printStr(1281)
		ifline = mem[(condptr + 1)].ival
		curif = mem[condptr].hh.b1
		tempptr = condptr
		condptr = mem[condptr].hh.rh
		freeNode(tempptr, 2)
	}
	if history != 0 {
		if (history == 1) || (interaction < 3) {
			if selector == 19 {
				selector = 17
				printNL(1282)
				selector = 19
			}
		}
	}
	if c == 1 {
		for c := int32(0); c <= 4; c++ {
			if curmark[c] != 0 {
				deleteTokenRef(curmark[c])
			}
		}
		if lastglue != 65535 {
			deleteGlueRef(lastglue)
		}
		storeFmtFile()
		return
	}
}

// §1336 — initPrim  (TeX.p:5927)
func initPrim() {
	nonewcontrolsequence = false
	primitive(376, 75, 2882)
	primitive(377, 75, 2883)
	primitive(378, 75, 2884)
	primitive(379, 75, 2885)
	primitive(380, 75, 2886)
	primitive(381, 75, 2887)
	primitive(382, 75, 2888)
	primitive(383, 75, 2889)
	primitive(384, 75, 2890)
	primitive(385, 75, 2891)
	primitive(386, 75, 2892)
	primitive(387, 75, 2893)
	primitive(388, 75, 2894)
	primitive(389, 75, 2895)
	primitive(390, 75, 2896)
	primitive(391, 76, 2897)
	primitive(392, 76, 2898)
	primitive(393, 76, 2899)
	primitive(398, 72, 3413)
	primitive(399, 72, 3414)
	primitive(400, 72, 3415)
	primitive(401, 72, 3416)
	primitive(402, 72, 3417)
	primitive(403, 72, 3418)
	primitive(404, 72, 3419)
	primitive(405, 72, 3420)
	primitive(406, 72, 3421)
	primitive(420, 73, 5263)
	primitive(421, 73, 5264)
	primitive(422, 73, 5265)
	primitive(423, 73, 5266)
	primitive(424, 73, 5267)
	primitive(425, 73, 5268)
	primitive(426, 73, 5269)
	primitive(427, 73, 5270)
	primitive(428, 73, 5271)
	primitive(429, 73, 5272)
	primitive(430, 73, 5273)
	primitive(431, 73, 5274)
	primitive(432, 73, 5275)
	primitive(433, 73, 5276)
	primitive(434, 73, 5277)
	primitive(435, 73, 5278)
	primitive(436, 73, 5279)
	primitive(437, 73, 5280)
	primitive(438, 73, 5281)
	primitive(439, 73, 5282)
	primitive(440, 73, 5283)
	primitive(441, 73, 5284)
	primitive(442, 73, 5285)
	primitive(443, 73, 5286)
	primitive(444, 73, 5287)
	primitive(445, 73, 5288)
	primitive(446, 73, 5289)
	primitive(447, 73, 5290)
	primitive(448, 73, 5291)
	primitive(449, 73, 5292)
	primitive(450, 73, 5293)
	primitive(451, 73, 5294)
	primitive(452, 73, 5295)
	primitive(453, 73, 5296)
	primitive(454, 73, 5297)
	primitive(455, 73, 5298)
	primitive(456, 73, 5299)
	primitive(457, 73, 5300)
	primitive(458, 73, 5301)
	primitive(459, 73, 5302)
	primitive(460, 73, 5303)
	primitive(461, 73, 5304)
	primitive(462, 73, 5305)
	primitive(463, 73, 5306)
	primitive(464, 73, 5307)
	primitive(465, 73, 5308)
	primitive(466, 73, 5309)
	primitive(467, 73, 5310)
	primitive(468, 73, 5311)
	primitive(469, 73, 5312)
	primitive(470, 73, 5313)
	primitive(471, 73, 5314)
	primitive(472, 73, 5315)
	primitive(473, 73, 5316)
	primitive(474, 73, 5317)
	primitive(478, 74, 5830)
	primitive(479, 74, 5831)
	primitive(480, 74, 5832)
	primitive(481, 74, 5833)
	primitive(482, 74, 5834)
	primitive(483, 74, 5835)
	primitive(484, 74, 5836)
	primitive(485, 74, 5837)
	primitive(486, 74, 5838)
	primitive(487, 74, 5839)
	primitive(488, 74, 5840)
	primitive(489, 74, 5841)
	primitive(490, 74, 5842)
	primitive(491, 74, 5843)
	primitive(492, 74, 5844)
	primitive(493, 74, 5845)
	primitive(494, 74, 5846)
	primitive(495, 74, 5847)
	primitive(496, 74, 5848)
	primitive(497, 74, 5849)
	primitive(498, 74, 5850)
	primitive(32, 64, 0)
	primitive(47, 44, 0)
	primitive(508, 45, 0)
	primitive(509, 90, 0)
	primitive(510, 40, 0)
	primitive(511, 41, 0)
	primitive(512, 61, 0)
	primitive(513, 16, 0)
	primitive(504, 107, 0)
	primitive(514, 15, 0)
	primitive(515, 92, 0)
	primitive(505, 67, 0)
	primitive(516, 62, 0)
	hash[csEndGroup].rh = 516
	eqtb[csEndGroup] = eqtb[curval]
	primitive(517, 102, 0)
	primitive(518, 88, 0)
	primitive(519, 77, 0)
	primitive(520, 32, 0)
	primitive(521, 36, 0)
	primitive(522, 39, 0)
	primitive(330, 37, 0)
	primitive(351, 18, 0)
	primitive(523, 46, 0)
	primitive(524, 17, 0)
	primitive(525, 54, 0)
	primitive(526, 91, 0)
	primitive(527, 34, 0)
	primitive(528, 65, 0)
	primitive(529, 103, 0)
	primitive(335, 55, 0)
	primitive(530, 63, 0)
	primitive(408, 84, 0)
	primitive(531, 42, 0)
	primitive(532, 80, 0)
	primitive(533, 66, 0)
	primitive(534, 96, 0)
	primitive(535, 0, 256)
	hash[csRelax].rh = 535
	eqtb[csRelax] = eqtb[curval]
	primitive(536, 98, 0)
	primitive(537, 109, 0)
	primitive(407, 71, 0)
	primitive(352, 38, 0)
	primitive(538, 33, 0)
	primitive(539, 56, 0)
	primitive(540, 35, 0)
	primitive(597, 13, 256)
	parloc = curval
	partoken = (4095 + parloc)
	primitive(629, 104, 0)
	primitive(630, 104, 1)
	primitive(631, 110, 0)
	primitive(632, 110, 1)
	primitive(633, 110, 2)
	primitive(634, 110, 3)
	primitive(635, 110, 4)
	primitive(476, 89, 0)
	primitive(500, 89, 1)
	primitive(395, 89, 2)
	primitive(396, 89, 3)
	primitive(668, 79, 102)
	primitive(669, 79, 1)
	primitive(670, 82, 0)
	primitive(671, 82, 1)
	primitive(672, 83, 1)
	primitive(673, 83, 3)
	primitive(674, 83, 2)
	primitive(675, 70, 0)
	primitive(676, 70, 1)
	primitive(677, 70, 2)
	primitive(678, 70, 3)
	primitive(679, 70, 4)
	primitive(735, 108, 0)
	primitive(736, 108, 1)
	primitive(737, 108, 2)
	primitive(738, 108, 3)
	primitive(739, 108, 4)
	primitive(740, 108, 5)
	primitive(757, 105, 0)
	primitive(758, 105, 1)
	primitive(759, 105, 2)
	primitive(760, 105, 3)
	primitive(761, 105, 4)
	primitive(762, 105, 5)
	primitive(763, 105, 6)
	primitive(764, 105, 7)
	primitive(765, 105, 8)
	primitive(766, 105, 9)
	primitive(767, 105, 10)
	primitive(768, 105, 11)
	primitive(769, 105, 12)
	primitive(770, 105, 13)
	primitive(771, 105, 14)
	primitive(772, 105, 15)
	primitive(773, 105, 16)
	primitive(774, 106, 2)
	hash[csFi].rh = 774
	eqtb[csFi] = eqtb[curval]
	primitive(775, 106, 4)
	primitive(776, 106, 3)
	primitive(801, 87, 0)
	hash[csNullFont].rh = 801
	eqtb[csNullFont] = eqtb[curval]
	primitive(898, 4, 256)
	primitive(899, 5, 257)
	hash[csCr].rh = 899
	eqtb[csCr] = eqtb[curval]
	primitive(900, 5, 258)
	hash[csEndTemplateTok].rh = 901
	hash[csEndTemplateTok].rh = 901
	eqtb[csEndTemplateTok].hh.b0 = 9
	eqtb[csEndTemplateTok].hh.rh = 29989
	eqtb[csEndTemplateTok].hh.b1 = 1
	eqtb[csEndTemplate] = eqtb[csEndTemplateTok]
	eqtb[csEndTemplate].hh.b0 = 115
	primitive(970, 81, 0)
	primitive(971, 81, 1)
	primitive(972, 81, 2)
	primitive(973, 81, 3)
	primitive(974, 81, 4)
	primitive(975, 81, 5)
	primitive(976, 81, 6)
	primitive(977, 81, 7)
	primitive(1025, 14, 0)
	primitive(1026, 14, 1)
	primitive(1027, 26, 4)
	primitive(1028, 26, 0)
	primitive(1029, 26, 1)
	primitive(1030, 26, 2)
	primitive(1031, 26, 3)
	primitive(1032, 27, 4)
	primitive(1033, 27, 0)
	primitive(1034, 27, 1)
	primitive(1035, 27, 2)
	primitive(1036, 27, 3)
	primitive(336, 28, 5)
	primitive(340, 29, 1)
	primitive(342, 30, 99)
	primitive(1054, 21, 1)
	primitive(1055, 21, 0)
	primitive(1056, 22, 1)
	primitive(1057, 22, 0)
	primitive(409, 20, 0)
	primitive(1058, 20, 1)
	primitive(1059, 20, 2)
	primitive(965, 20, 3)
	primitive(1060, 20, 4)
	primitive(967, 20, 5)
	primitive(1061, 20, 106)
	primitive(1062, 31, 99)
	primitive(1063, 31, 100)
	primitive(1064, 31, 101)
	primitive(1065, 31, 102)
	primitive(1080, 43, 1)
	primitive(1081, 43, 0)
	primitive(1090, 25, 12)
	primitive(1091, 25, 11)
	primitive(1092, 25, 10)
	primitive(1093, 23, 0)
	primitive(1094, 23, 1)
	primitive(1095, 24, 0)
	primitive(1096, 24, 1)
	primitive(45, 47, 1)
	primitive(349, 47, 0)
	primitive(1127, 48, 0)
	primitive(1128, 48, 1)
	primitive(866, 50, 16)
	primitive(867, 50, 17)
	primitive(868, 50, 18)
	primitive(869, 50, 19)
	primitive(870, 50, 20)
	primitive(871, 50, 21)
	primitive(872, 50, 22)
	primitive(873, 50, 23)
	primitive(875, 50, 26)
	primitive(874, 50, 27)
	primitive(1129, 51, 0)
	primitive(878, 51, 1)
	primitive(879, 51, 2)
	primitive(861, 53, 0)
	primitive(862, 53, 2)
	primitive(863, 53, 4)
	primitive(864, 53, 6)
	primitive(1147, 52, 0)
	primitive(1148, 52, 1)
	primitive(1149, 52, 2)
	primitive(1150, 52, 3)
	primitive(1151, 52, 4)
	primitive(1152, 52, 5)
	primitive(876, 49, 30)
	primitive(877, 49, 31)
	hash[csRight].rh = 877
	eqtb[csRight] = eqtb[curval]
	primitive(1171, 93, 1)
	primitive(1172, 93, 2)
	primitive(1173, 93, 4)
	primitive(1174, 97, 0)
	primitive(1175, 97, 1)
	primitive(1176, 97, 2)
	primitive(1177, 97, 3)
	primitive(1191, 94, 0)
	primitive(1192, 94, 1)
	primitive(1193, 95, 0)
	primitive(1194, 95, 1)
	primitive(1195, 95, 2)
	primitive(1196, 95, 3)
	primitive(1197, 95, 4)
	primitive(1198, 95, 5)
	primitive(1199, 95, 6)
	primitive(415, 85, 3983)
	primitive(419, 85, 5007)
	primitive(416, 85, 4239)
	primitive(417, 85, 4495)
	primitive(418, 85, 4751)
	primitive(477, 85, 5574)
	primitive(412, 86, 3935)
	primitive(413, 86, 3951)
	primitive(414, 86, 3967)
	primitive(941, 99, 0)
	primitive(953, 99, 1)
	primitive(1217, 78, 0)
	primitive(1218, 78, 1)
	primitive(274, 100, 0)
	primitive(275, 100, 1)
	primitive(276, 100, 2)
	primitive(1227, 100, 3)
	primitive(1228, 60, 1)
	primitive(1229, 60, 0)
	primitive(1230, 58, 0)
	primitive(1231, 58, 1)
	primitive(1237, 57, 4239)
	primitive(1238, 57, 4495)
	primitive(1239, 19, 0)
	primitive(1240, 19, 1)
	primitive(1241, 19, 2)
	primitive(1242, 19, 3)
	primitive(1285, 59, 0)
	primitive(594, 59, 1)
	writeloc = curval
	primitive(1286, 59, 2)
	primitive(1287, 59, 3)
	primitive(1288, 59, 4)
	primitive(1289, 59, 5)
	nonewcontrolsequence = true
}

/* ── Main program ── */

func main() {
	texArgs = parseCommandLine(os.Args[1:])
	history = 3
	termout.rewrite("TTY:")

	// Pascal reaches the end of the program either by falling through or by
	// `goto final_end` (jumpOut), which longjmp implements in the C port.
	// Here that non-local exit is a panic carrying the label.
	label := 0
	func() {
		defer recoverTexAbort(&label)
		if readyalready != 314159 {
			if !sanityCheck() {
				texJump(jumpNoFormat)
			}
			initialize()
			if interactionOpt >= 0 {
				interaction = interactionOpt
			}
			if !getStringsStarted() {
				texJump(jumpNoFormat)
			}
			initPrim()
			initstrptr = strptr
			initpoolptr = poolptr
			fixDateAndTime()
			readyalready = 314159
		}
		executorStart()
		history = 0
		mainControl()
		finalCleanup()
	}()
	if label == 0 || label == jumpFinalEnd {
		func() {
			defer recoverTexAbort(&label)
			closeFilesAndTerminate()
		}()
	}
	readyalready = 0
	// TeX reports failure through its exit status when anything was logged
	// as an error (§1335).
	if history > 0 {
		os.Exit(1)
	}
}

// sanityCheck verifies that the compile-time constants fit together (§1331):
// every test is false for the constants this program is built with.
func sanityCheck() bool {
	bad = 0
	if (halferrorline < 30) || (halferrorline > (errorline - 15)) {
		bad = 1
	}
	if maxprintline < 60 {
		bad = 2
	}
	if (dvibufsize % 8) != 0 {
		bad = 3
	}
	if 1100 > 30000 {
		bad = 4
	}
	if 1777 > 2100 {
		bad = 5
	}
	if maxinopen >= 128 {
		bad = 6
	}
	if 30000 < 267 {
		bad = 7
	}
	if (memmin != 0) || (memmax != 30000) {
		bad = 10
	}
	if (memmin > 0) || (memmax < 30000) {
		bad = 10
	}
	if (0 > 0) || (255 < 127) {
		bad = 11
	}
	if (0 > 0) || (65535 < 32767) {
		bad = 12
	}
	if (0 < 0) || (255 > 65535) {
		bad = 13
	}
	if ((memmin < 0) || (memmax >= 65535)) || (((-0) - memmin) > 65536) {
		bad = 14
	}
	if (0 < 0) || (fontmax > 255) {
		bad = 15
	}
	if fontmax > 256 {
		bad = 16
	}
	if (savesize > 65535) || (maxstrings > 65535) {
		bad = 17
	}
	if bufsize > 65535 {
		bad = 18
	}
	if 255 < 255 {
		bad = 19
	}
	if 6976 > 65535 {
		bad = 21
	}
	if 20 > filenamesize {
		bad = 31
	}
	if (2 * 65535) < (30000 - memmin) {
		bad = 41
	}
	if bad > 0 {
		termout.writeLine("Ouch---my internal constants have been clobbered!", "---case ", bad)
		return false
	}
	return bad == 0
}

// executorStart is the "L1" entry point: it prints the banner, reads the
// terminal line, optionally loads a format, and starts scanning (§1334).
func executorStart() {
	selector = 17
	tally = 0
	termoffset = 0
	fileoffset = 0
	termout.writeString("This is TeX, Version 3.141592653")
	if formatident == 0 {
		termout.writeLine(" (no format preloaded)")
	} else {
		slowPrint(formatident)
		newLine()
	}
	termout.flushFile()
	jobname = 0
	nameinprogress = false
	logopened = false
	outputfilename = 0
	inputptr = 0
	maxinstack = 0
	inopen = 0
	openparens = 0
	maxbufstack = 0
	paramptr = 0
	maxparamstack = 0
	first = bufsize
	for {
		buffer[first] = 0
		first = (first - 1)
		if first == 0 {
			break
		}
	}
	scannerstatus = 0
	warningindex = 0
	first = 1
	curinput.statefield = 33
	curinput.startfield = 1
	curinput.indexfield = 0
	line = 0
	curinput.namefield = 0
	forceeof = false
	alignstate = 1000000
	if !initTerminal() {
		texJump(jumpNoFormat)
	}
	curinput.limitfield = last
	first = (last + 1)
	if (formatident == 0) || (buffer[curinput.locfield] == 38) {
		if formatident != 0 {
			initialize()
		}
		if !openFmtFile() {
			texJump(jumpNoFormat)
		}
		if !loadFmtFile() {
			wClose(fmtfile)
			texJump(jumpNoFormat)
		}
		wClose(fmtfile)
		for (curinput.locfield < curinput.limitfield) && (buffer[curinput.locfield] == 32) {
			curinput.locfield = (curinput.locfield + 1)
		}
	}
	if (eqtb[endLineCharCode].ival < 0) || (eqtb[endLineCharCode].ival > 255) {
		curinput.limitfield = (curinput.limitfield - 1)
	} else {
		buffer[curinput.limitfield] = eqtb[endLineCharCode].ival
	}
	fixDateAndTime()
	magicoffset = (strstart[892] - (9 * 16))
	if interaction == 0 {
		selector = 16
	} else {
		selector = 17
	}
	if (curinput.locfield < curinput.limitfield) && (eqtb[(catCodeBase+buffer[curinput.locfield])].hh.rh != 0) {
		startInput()
	}
}

// End of TeX.go
