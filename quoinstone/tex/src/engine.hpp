#pragma once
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
    // lh and b0 share the same integer in the original memory layout.
    union { halfword lh; quarterword b0; };
    quarterword b1;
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

extern jmp_buf tex_exit_environment;
extern bool tex_exit_environment_ready;
extern int tex_command_argc;
extern char **tex_command_argv;
void tex_runtime_set_arguments(int argc, char **argv);
extern int tex_requested_interaction;
void tex_parse_options(void);
void tex_jump(int label);
int odd(int value);
const char *tex_file_name(const char *name);
const char *tex_resolve_input(const char *logical_name);
const char *tex_find_resource(const char *name, const char *environment, const char *bundled);
void tex_text_prime(alphafile *file);
void tex_text_reset(alphafile *file, const char *name,
                           const char *options);
void tex_text_rewrite(alphafile *file, const char *name,
                             const char *options);
void tex_byte_prime(bytefile *file);
void tex_byte_reset(bytefile *file, const char *name,
                           const char *options);
void tex_byte_rewrite(bytefile *file, const char *name,
                             const char *options);
void tex_word_prime(wordfile *file);
void tex_word_reset(wordfile *file, const char *name,
                           const char *options);
void tex_word_rewrite(wordfile *file, const char *name,
                             const char *options);
void tex_text_get(alphafile *file);
void tex_byte_get(bytefile *file);
void tex_word_get(wordfile *file);
void tex_word_put(wordfile *file);
void tex_text_close(alphafile *file);
void tex_byte_close(bytefile *file);
void tex_word_close(wordfile *file);
void tex_text_readln(alphafile *file);
void tex_text_write_char(alphafile *file, int value);
void tex_text_write_string(alphafile *file, const char *value);
void tex_text_write_int(alphafile *file, int value, int width);
void tex_text_newline(alphafile *file);
void tex_byte_write(bytefile *file, int value);
void flush_output(alphafile file);
inline void reset(tex_text_file_t *f, const char *name, const char *opts) { tex_text_reset(f, name, opts); }
inline void reset(tex_byte_file_t *f, const char *name, const char *opts) { tex_byte_reset(f, name, opts); }
inline void reset(wordfile *f, const char *name, const char *opts) { tex_word_reset(f, name, opts); }
inline void rewrite(tex_text_file_t *f, const char *name, const char *opts) { tex_text_rewrite(f, name, opts); }
inline void rewrite(tex_byte_file_t *f, const char *name, const char *opts) { tex_byte_rewrite(f, name, opts); }
inline void rewrite(wordfile *f, const char *name, const char *opts) { tex_word_rewrite(f, name, opts); }
inline void get(tex_text_file_t *f) { tex_text_get(f); }
inline void get(tex_byte_file_t *f) { tex_byte_get(f); }
inline void get(wordfile *f) { tex_word_get(f); }
inline void close(tex_text_file_t *f) { tex_text_close(f); }
inline void close(tex_byte_file_t *f) { tex_byte_close(f); }
inline void close(wordfile *f) { tex_word_close(f); }
#define erstat(file) ((file)->status)
#define eof(file) ((file)->at_eof)
#define eoln(file) ((file)->at_eoln)
#define put(file) tex_word_put(file)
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
extern int bad;

/* -- Character set translation and the character/byte files (§§20-32) -- */
extern uint8_t xord[255 + 2];
extern char xchr[255 + 2];

/* -- File names (§26) -- */
extern char nameoffile[filenamesize + 2];
extern int namelength;

/* -- The input buffer (§30) -- */
extern uint8_t buffer[bufsize + 2];
extern int first;
extern int last;
extern int maxbufstack;
extern alphafile termin;
extern alphafile termout;

/* -- Strings and the pool (§39) -- */
extern uint8_t strpool[poolsize + 2];
extern int strstart[maxstrings + 2];
extern int poolptr;
extern int strptr;
extern int initpoolptr;
extern int initstrptr;

/* -- The transcript: terminal, log file and selectors (§§50-54) -- */
extern alphafile poolfile;
extern alphafile logfile;
extern int selector;
extern int dig[22 + 2];
extern int tally;
extern int termoffset;
extern int fileoffset;
extern uint8_t trickbuf[errorline + 2];
extern int trickcount;
extern int firstcount;

/* -- Error handling and interaction (§§73-96) -- */
extern int interaction;
extern int deletionsallowed;
extern int setboxallowed;
extern int history;
extern int errorcount;
extern int helpline[5 + 2];
extern int helpptr;
extern int useerrhelp;
extern int interrupt;
extern int OKtointerrupt;
extern int aritherror;
extern int remainder;

/* -- TeX's main memory (§§115-124) -- */
extern uint16_t tempptr;
extern memoryword_t mem[memmax + 2];
extern uint16_t lomemmax;
extern uint16_t himemmin;
extern int varused;
extern int dynused;
extern uint16_t avail;
extern uint16_t memend;
extern uint16_t rover;
extern int fontinshortdisplay;

/* -- Diagnostic display limits (§181) -- */
extern int depththreshold;
extern int breadthmax;

/* -- The semantic nest (§213) -- */
extern liststaterecord_t nest[nestsize + 2];
extern int nestptr;
extern int maxneststack;
extern liststaterecord_t curlist;
extern int shownmode;

/* -- System date and time (§246) -- */
extern int oldsetting;
extern int systime;
extern int sysday;
extern int sysmonth;
extern int sysyear;

/* -- The table of equivalents, and the hash table (§§253-256) -- */
extern memoryword_t eqtb[eqtb_size + 2];
extern uint8_t xeqlevel[eqtb_size + 2];
extern twohalves_t hash[hash_base + hash_size - 514 + 2];
extern uint16_t hashused;
extern int nonewcontrolsequence;
extern int cscount;

/* -- The save stack and groups (§271) -- */
extern memoryword_t savestack[savesize + 2];
extern int saveptr;
extern int maxsavestack;
extern uint8_t curlevel;
extern int curgroup;
extern int curboundary;

/* -- Magnification (§286) -- */
extern int magset;

/* -- The current token and scanner state (§297) -- */
extern uint8_t curcmd;
extern uint16_t curchr;
extern uint16_t curcs;
extern uint16_t curtok;

/* -- The input stack (§§301-305) -- */
extern instaterecord_t inputstack[stacksize + 2];
extern int inputptr;
extern int maxinstack;
extern instaterecord_t curinput;
extern int inopen;
extern int openparens;
extern alphafile inputfile[maxinopen + 2];
extern int line;
extern int linestack[maxinopen + 2];

/* -- Scanner status and warning locations (§305) -- */
extern int scannerstatus;
extern uint16_t warningindex;
extern uint16_t defref;

/* -- Macro parameters (§308) -- */
extern uint16_t paramstack[paramsize + 2];
extern int paramptr;
extern int maxparamstack;

/* -- Alignment state (§§309-310) -- */
extern int alignstate;
extern int baseptr;

/* -- The current paragraph (§333) -- */
extern uint16_t parloc;
extern uint16_t partoken;

/* -- Forced end of file (§361) -- */
extern int forceeof;

/* -- Marks (§382) -- */
extern uint16_t curmark[4 + 2];

/* -- Conditional state (§387) -- */
extern int longstate;

/* -- The conditional stack (§388) -- */
extern uint16_t pstack[8 + 2];

/* -- Results of scanning (§410) -- */
extern int curval;
extern int curvallevel;

/* -- The radix for \the (§438) -- */
extern int radix;

/* -- Glue order (§447) -- */
extern int curorder;

/* -- Input/output streams (§480) -- */
extern alphafile readfile[15 + 2];
extern int readopen[16 + 2];

/* -- Conditionals and skipping (§489) -- */
extern uint16_t condptr;
extern int iflimit;
extern int curif;
extern int ifline;

/* -- Skipping to \fi (§493) -- */
extern int skipline;

/* -- File names being built (§§512-513) -- */
extern int curname;
extern int curarea;
extern int curext;
extern int areadelimiter;
extern int extdelimiter;

/* -- The default format name and its area (§520) -- */
extern char TEXformatdefault[20 + 2];

/* -- The job name and log file (§527) -- */
extern int nameinprogress;
extern int jobname;
extern int logopened;

/* -- The DVI file (§532) -- */
extern bytefile dvifile;
extern int outputfilename;
extern int logname;

/* -- Font metric files (§539) -- */
extern bytefile tfmfile;

/* -- Font memory (§549) -- */
extern memoryword_t fontinfo[fontmemsize + 2];
extern int fmemptr;
extern int fontptr;
extern fourquarters_t fontcheck[fontmax + 2];
extern int fontsize[fontmax + 2];
extern int fontdsize[fontmax + 2];
extern int fontparams[fontmax + 2];
extern int fontname[fontmax + 2];
extern int fontarea[fontmax + 2];
extern uint8_t fontbc[fontmax + 2];
extern uint8_t fontec[fontmax + 2];
extern uint16_t fontglue[fontmax + 2];
extern int fontused[fontmax + 2];
extern int hyphenchar[fontmax + 2];
extern int skewchar[fontmax + 2];
extern int bcharlabel[fontmax + 2];
extern int fontbchar[fontmax + 2];
extern int fontfalsebchar[fontmax + 2];

/* -- Font parameter tables (§550) -- */
extern int charbase[fontmax + 2];
extern int widthbase[fontmax + 2];
extern int heightbase[fontmax + 2];
extern int depthbase[fontmax + 2];
extern int italicbase[fontmax + 2];
extern int ligkernbase[fontmax + 2];
extern int kernbase[fontmax + 2];
extern int extenbase[fontmax + 2];
extern int parambase[fontmax + 2];

/* -- The null character (§555) -- */
extern fourquarters_t nullcharacter;

/* -- DVI state (§592) -- */
extern int totalpages;
extern int maxv;
extern int maxh;
extern int maxpush;
extern int lastbop;
extern int deadcycles;
extern int doingleaders;
extern uint8_t c;
extern uint8_t f;
extern int ruleht;
extern int ruledp;
extern int rulewd;
extern uint16_t g;
extern int lq;
extern int lr;

/* -- The DVI buffer (§§594-604) -- */
extern uint8_t dvibuf[dvibufsize + 2];
extern int halfbuf;
extern int dvilimit;
extern int dviptr;
extern int dvioffset;
extern int dvigone;
extern uint16_t downptr;
extern uint16_t rightptr;
extern int dvih;
extern int dviv;
extern int curh;
extern int curv;
extern int dvif;
extern int curs;

/* -- Glue accounting for boxes (§§650-668) -- */
extern int totalstretch[3 + 2];
extern int totalshrink[3 + 2];
extern int lastbadness;
extern uint16_t adjusttail;
extern int packbeginline;

/* -- Noad fields and delimiters (§685) -- */
extern twohalves_t emptyfield;
extern fourquarters_t nulldelimiter;

/* -- Math list state (§§700-730) -- */
extern uint16_t curmlist;
extern int curstyle;
extern int cursize;
extern int curmu;
extern int mlistpenalties;
extern int curf;
extern uint8_t curc;
extern fourquarters_t curi;

/* -- The math spacing table (§765) -- */
extern int magicoffset;

/* -- Alignment state (§771) -- */
extern uint16_t curalign;
extern uint16_t curspan;
extern uint16_t curloop;
extern uint16_t alignptr;
extern uint16_t curhead;
extern uint16_t curtail;

/* -- The paragraph being broken into lines (§§800-890) -- */
extern uint16_t justbox;

/* -- The passive and active lists of the line breaker (§§810-890) -- */
extern uint16_t passive;
extern uint16_t printednode;
extern uint16_t passnumber;
extern int activewidth[6 + 2];
extern int curactivewidth[6 + 2];
extern int background[6 + 2];
extern int breakwidth[6 + 2];
extern int noshrinkerroryet;
extern uint16_t curp;
extern int secondpass;
extern int finalpass;
extern int threshold;
extern int minimaldemerits[3 + 2];
extern int minimumdemerits;
extern uint16_t bestplace[3 + 2];
extern uint16_t bestplline[3 + 2];
extern int discwidth;
extern uint16_t easyline;
extern uint16_t lastspecialline;
extern int firstwidth;
extern int secondwidth;
extern int firstindent;
extern int secondindent;
extern uint16_t bestbet;
extern int fewestdemerits;
extern uint16_t bestline;
extern int actuallooseness;
extern int linediff;

/* -- Hyphenation: the word being considered (§§900-950) -- */
extern int hc[65 + 2];
extern int hn;
extern uint16_t ha;
extern uint16_t hb;
extern int hf;
extern int hu[63 + 2];

/* -- Hyphenation parameters (§§920-950) -- */
extern int hyfchar;
extern uint8_t curlang;
extern uint8_t initcurlang;
extern int lhyf;
extern int rhyf;
extern int initlhyf;
extern int initrhyf;
extern uint16_t hyfbchar;
extern int hyf[64 + 2];
extern uint16_t initlist;
extern int initlig;
extern int initlft;
extern int hyphenpassed;
extern uint16_t curl;
extern uint16_t curr;
extern uint16_t curq;
extern uint16_t ligstack;
extern int ligaturepresent;
extern int lfthit;
extern int rthit;

/* -- The hyphenation trie (§§925-960) -- */
extern twohalves_t trie[triesize + 2];
extern int hyfdistance[trieopsize + 2];
extern int hyfnum[trieopsize + 2];
extern uint8_t hyfnext[trieopsize + 2];
extern int opstart[255 + 2];
extern int hyphword[307 + 2];
extern uint16_t hyphlist[307 + 2];
extern int hyphcount;
extern int trieophash[2 * trieopsize + 1];
extern uint8_t trieused[255 + 2];
extern uint8_t trieoplang[trieopsize + 2];
extern uint8_t trieopval[trieopsize + 2];
extern int trieopptr;
extern uint8_t triec[triesize + 2];
extern uint8_t trieo[triesize + 2];
extern int triel[triesize + 2];
extern int trier[triesize + 2];
extern int trieptr;
extern int triehash[triesize + 2];
extern int trietaken[triesize + 2];
extern int triemin[255 + 2];
extern int triemax;
extern int trienotready;

/* -- The page builder (§§980-1030) -- */
extern int bestheightplusdepth;
extern uint16_t pagetail;
extern int pagecontents;
extern int pagemaxdepth;
extern uint16_t bestpagebreak;
extern int leastpagecost;
extern int bestsize;
extern int pagesofar[7 + 2];
extern uint16_t lastglue;
extern int lastpenalty;
extern int lastkern;
extern int insertpenalties;
extern int outputactive;

/* -- Temporaries of the main control loop (§§1030-1040) -- */
extern int mainf;
extern fourquarters_t maini;
extern fourquarters_t mainj;
extern int maink;
extern uint16_t mainp;
extern int mains;

/* -- Boundary characters for ligature and kern lookups (§§1030-1040) -- */
extern uint16_t bchar;
extern uint16_t falsebchar;
extern int cancelboundary;
extern int insdisc;

/* -- Boxes and token lists (§§1070-1110) -- */
extern uint16_t curbox;
extern uint16_t aftertoken;
extern int longhelpseen;
extern int formatident;

/* -- Format files (§§1300-1345) -- */
extern wordfile fmtfile;
extern int readyalready;

/* -- Write registers (§§1340-1370) -- */
extern alphafile writefile[15 + 2];
extern int writeopen[17 + 2];
extern uint16_t writeloc;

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

void dvi_out(int b);
long long emit_postscript(FILE *input, const char *path);
int convert_dvi_file(const char *input, const char *output);
extern char postscript_path[filenamesize + 2];
