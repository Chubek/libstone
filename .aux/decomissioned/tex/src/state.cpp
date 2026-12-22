#include "engine.hpp"

/* ── Global variables ── */
int bad;

/* -- Character set translation and the character/byte files (§§20-32) -- */
uint8_t xord[255 + 2];
char xchr[255 + 2];

/* -- File names (§26) -- */
char nameoffile[filenamesize + 2];
int namelength;

/* -- The input buffer (§30) -- */
uint8_t buffer[bufsize + 2];
int first;
int last;
int maxbufstack;
alphafile termin;
alphafile termout;

/* -- Strings and the pool (§39) -- */
uint8_t strpool[poolsize + 2];
int strstart[maxstrings + 2];
int poolptr;
int strptr;
int initpoolptr;
int initstrptr;

/* -- The transcript: terminal, log file and selectors (§§50-54) -- */
alphafile poolfile;
alphafile logfile;
int selector;
int dig[22 + 2];
int tally;
int termoffset;
int fileoffset;
uint8_t trickbuf[errorline + 2];
int trickcount;
int firstcount;

/* -- Error handling and interaction (§§73-96) -- */
int interaction;
int deletionsallowed;
int setboxallowed;
int history;
int errorcount;
int helpline[5 + 2];
int helpptr;
int useerrhelp;
int interrupt;
int OKtointerrupt;
int aritherror;
int remainder;

/* -- TeX's main memory (§§115-124) -- */
uint16_t tempptr;
memoryword_t mem[memmax + 2];
uint16_t lomemmax;
uint16_t himemmin;
int varused;
int dynused;
uint16_t avail;
uint16_t memend;
uint16_t rover;
int fontinshortdisplay;

/* -- Diagnostic display limits (§181) -- */
int depththreshold;
int breadthmax;

/* -- The semantic nest (§213) -- */
liststaterecord_t nest[nestsize + 2];
int nestptr;
int maxneststack;
liststaterecord_t curlist;
int shownmode;

/* -- System date and time (§246) -- */
int oldsetting;
int systime;
int sysday;
int sysmonth;
int sysyear;

/* -- The table of equivalents, and the hash table (§§253-256) -- */
memoryword_t eqtb[eqtb_size + 2];
uint8_t xeqlevel[eqtb_size + 2];
twohalves_t hash[hash_base + hash_size - 514 + 2];
uint16_t hashused;
int nonewcontrolsequence;
int cscount;

/* -- The save stack and groups (§271) -- */
memoryword_t savestack[savesize + 2];
int saveptr;
int maxsavestack;
uint8_t curlevel;
int curgroup;
int curboundary;

/* -- Magnification (§286) -- */
int magset;

/* -- The current token and scanner state (§297) -- */
uint8_t curcmd;
uint16_t curchr;
uint16_t curcs;
uint16_t curtok;

/* -- The input stack (§§301-305) -- */
instaterecord_t inputstack[stacksize + 2];
int inputptr;
int maxinstack;
instaterecord_t curinput;
int inopen;
int openparens;
alphafile inputfile[maxinopen + 2];
int line;
int linestack[maxinopen + 2];

/* -- Scanner status and warning locations (§305) -- */
int scannerstatus;
uint16_t warningindex;
uint16_t defref;

/* -- Macro parameters (§308) -- */
uint16_t paramstack[paramsize + 2];
int paramptr;
int maxparamstack;

/* -- Alignment state (§§309-310) -- */
int alignstate;
int baseptr;

/* -- The current paragraph (§333) -- */
uint16_t parloc;
uint16_t partoken;

/* -- Forced end of file (§361) -- */
int forceeof;

/* -- Marks (§382) -- */
uint16_t curmark[4 + 2];

/* -- Conditional state (§387) -- */
int longstate;

/* -- The conditional stack (§388) -- */
uint16_t pstack[8 + 2];

/* -- Results of scanning (§410) -- */
int curval;
int curvallevel;

/* -- The radix for \the (§438) -- */
int radix;

/* -- Glue order (§447) -- */
int curorder;

/* -- Input/output streams (§480) -- */
alphafile readfile[15 + 2];
int readopen[16 + 2];

/* -- Conditionals and skipping (§489) -- */
uint16_t condptr;
int iflimit;
int curif;
int ifline;

/* -- Skipping to \fi (§493) -- */
int skipline;

/* -- File names being built (§§512-513) -- */
int curname;
int curarea;
int curext;
int areadelimiter;
int extdelimiter;

/* -- The default format name and its area (§520) -- */
char TEXformatdefault[20 + 2];

/* -- The job name and log file (§527) -- */
int nameinprogress;
int jobname;
int logopened;

/* -- The DVI file (§532) -- */
bytefile dvifile;
int outputfilename;
int logname;

/* -- Font metric files (§539) -- */
bytefile tfmfile;

/* -- Font memory (§549) -- */
memoryword_t fontinfo[fontmemsize + 2];
int fmemptr;
int fontptr;
fourquarters_t fontcheck[fontmax + 2];
int fontsize[fontmax + 2];
int fontdsize[fontmax + 2];
int fontparams[fontmax + 2];
int fontname[fontmax + 2];
int fontarea[fontmax + 2];
uint8_t fontbc[fontmax + 2];
uint8_t fontec[fontmax + 2];
uint16_t fontglue[fontmax + 2];
int fontused[fontmax + 2];
int hyphenchar[fontmax + 2];
int skewchar[fontmax + 2];
int bcharlabel[fontmax + 2];
int fontbchar[fontmax + 2];
int fontfalsebchar[fontmax + 2];

/* -- Font parameter tables (§550) -- */
int charbase[fontmax + 2];
int widthbase[fontmax + 2];
int heightbase[fontmax + 2];
int depthbase[fontmax + 2];
int italicbase[fontmax + 2];
int ligkernbase[fontmax + 2];
int kernbase[fontmax + 2];
int extenbase[fontmax + 2];
int parambase[fontmax + 2];

/* -- The null character (§555) -- */
fourquarters_t nullcharacter;

/* -- DVI state (§592) -- */
int totalpages;
int maxv;
int maxh;
int maxpush;
int lastbop;
int deadcycles;
int doingleaders;
uint8_t c;
uint8_t f;
int ruleht;
int ruledp;
int rulewd;
uint16_t g;
int lq;
int lr;

/* -- The DVI buffer (§§594-604) -- */
uint8_t dvibuf[dvibufsize + 2];
int halfbuf;
int dvilimit;
int dviptr;
int dvioffset;
int dvigone;
uint16_t downptr;
uint16_t rightptr;
int dvih;
int dviv;
int curh;
int curv;
int dvif;
int curs;

/* -- Glue accounting for boxes (§§650-668) -- */
int totalstretch[3 + 2];
int totalshrink[3 + 2];
int lastbadness;
uint16_t adjusttail;
int packbeginline;

/* -- Noad fields and delimiters (§685) -- */
twohalves_t emptyfield;
fourquarters_t nulldelimiter;

/* -- Math list state (§§700-730) -- */
uint16_t curmlist;
int curstyle;
int cursize;
int curmu;
int mlistpenalties;
int curf;
uint8_t curc;
fourquarters_t curi;

/* -- The math spacing table (§765) -- */
int magicoffset;

/* -- Alignment state (§771) -- */
uint16_t curalign;
uint16_t curspan;
uint16_t curloop;
uint16_t alignptr;
uint16_t curhead;
uint16_t curtail;

/* -- The paragraph being broken into lines (§§800-890) -- */
uint16_t justbox;

/* -- The passive and active lists of the line breaker (§§810-890) -- */
uint16_t passive;
uint16_t printednode;
uint16_t passnumber;
int activewidth[6 + 2];
int curactivewidth[6 + 2];
int background[6 + 2];
int breakwidth[6 + 2];
int noshrinkerroryet;
uint16_t curp;
int secondpass;
int finalpass;
int threshold;
int minimaldemerits[3 + 2];
int minimumdemerits;
uint16_t bestplace[3 + 2];
uint16_t bestplline[3 + 2];
int discwidth;
uint16_t easyline;
uint16_t lastspecialline;
int firstwidth;
int secondwidth;
int firstindent;
int secondindent;
uint16_t bestbet;
int fewestdemerits;
uint16_t bestline;
int actuallooseness;
int linediff;

/* -- Hyphenation: the word being considered (§§900-950) -- */
int hc[65 + 2];
int hn;
uint16_t ha;
uint16_t hb;
int hf;
int hu[63 + 2];

/* -- Hyphenation parameters (§§920-950) -- */
int hyfchar;
uint8_t curlang;
uint8_t initcurlang;
int lhyf;
int rhyf;
int initlhyf;
int initrhyf;
uint16_t hyfbchar;
int hyf[64 + 2];
uint16_t initlist;
int initlig;
int initlft;
int hyphenpassed;
uint16_t curl;
uint16_t curr;
uint16_t curq;
uint16_t ligstack;
int ligaturepresent;
int lfthit;
int rthit;

/* -- The hyphenation trie (§§925-960) -- */
twohalves_t trie[triesize + 2];
int hyfdistance[trieopsize + 2];
int hyfnum[trieopsize + 2];
uint8_t hyfnext[trieopsize + 2];
int opstart[255 + 2];
int hyphword[307 + 2];
uint16_t hyphlist[307 + 2];
int hyphcount;
int trieophash[2 * trieopsize + 1];
uint8_t trieused[255 + 2];
uint8_t trieoplang[trieopsize + 2];
uint8_t trieopval[trieopsize + 2];
int trieopptr;
uint8_t triec[triesize + 2];
uint8_t trieo[triesize + 2];
int triel[triesize + 2];
int trier[triesize + 2];
int trieptr;
int triehash[triesize + 2];
int trietaken[triesize + 2];
int triemin[255 + 2];
int triemax;
int trienotready;

/* -- The page builder (§§980-1030) -- */
int bestheightplusdepth;
uint16_t pagetail;
int pagecontents;
int pagemaxdepth;
uint16_t bestpagebreak;
int leastpagecost;
int bestsize;
int pagesofar[7 + 2];
uint16_t lastglue;
int lastpenalty;
int lastkern;
int insertpenalties;
int outputactive;

/* -- Temporaries of the main control loop (§§1030-1040) -- */
int mainf;
fourquarters_t maini;
fourquarters_t mainj;
int maink;
uint16_t mainp;
int mains;

/* -- Boundary characters for ligature and kern lookups (§§1030-1040) -- */
uint16_t bchar;
uint16_t falsebchar;
int cancelboundary;
int insdisc;

/* -- Boxes and token lists (§§1070-1110) -- */
uint16_t curbox;
uint16_t aftertoken;
int longhelpseen;
int formatident;

/* -- Format files (§§1300-1345) -- */
wordfile fmtfile;
int readyalready;

/* -- Write registers (§§1340-1370) -- */
alphafile writefile[15 + 2];
int writeopen[17 + 2];
uint16_t writeloc;
