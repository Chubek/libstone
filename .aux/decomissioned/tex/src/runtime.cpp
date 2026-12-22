#include <filesystem>
#include <string>

#include "engine.hpp"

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
jmp_buf tex_exit_environment;
bool tex_exit_environment_ready;
int tex_command_argc;
char **tex_command_argv;
static std::filesystem::path resource_root;

static std::filesystem::path executable_path(const char *name)
{
    namespace fs = std::filesystem;
    std::error_code error;
    if (strchr(name, '/'))
        return fs::canonical(name, error);
    const char *environment = getenv("PATH");
    const std::string path = environment ? environment : "";
    size_t start = 0;
    for (;;) {
        const size_t end = path.find(':', start);
        const auto candidate = fs::path(path.substr(start, end - start)) / name;
        if (access(candidate.c_str(), X_OK) == 0)
            return fs::canonical(candidate, error);
        if (end == std::string::npos)
            return {};
        start = end + 1;
    }
}

void tex_runtime_set_arguments(int argc, char **argv)
{
    tex_command_argc = argc;
    tex_command_argv = argv;
    const auto executable = executable_path(argv[0]);
    if (!executable.empty())
        resource_root = executable.parent_path() / "resources";
}

/*
 * Command-line handling.
 *
 * Whatever is left on the command line after the options have been removed is
 * fed to TeX as its first line of terminal input, exactly as if it had been
 * typed at the "**" prompt.  That is what makes both of the following work:
 *
 *     tex82ps '\input plain \dump'        (a command line)
 *     tex82ps '&plain' document.tex       (a format and a file)
 *
 * Options are the ones every TeX distribution understands:
 *
 *     -interaction=batchmode | nonstopmode | scrollmode | errorstopmode
 *
 * The requested mode is recorded here and applied after the format has been
 * loaded, because loading a format re-runs |initialize| (which restores the
 * default interaction mode).
 */
int tex_requested_interaction = -1;

void tex_parse_options(void)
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
            fputs("usage: tex82ps [-interaction=MODE] [--] [&FORMAT] [FILE|\\COMMAND]\n"
                  "MODE is batchmode, nonstopmode, scrollmode or errorstopmode.\n",
                  stderr);
            exit(EXIT_SUCCESS);
        }
        if (strcmp(arg, "--") == 0) {
            while (++in < tex_command_argc)
                tex_command_argv[out++] = tex_command_argv[in];
            break;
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

void tex_jump(int label)
{
    if (tex_exit_environment_ready)
        longjmp(tex_exit_environment, label);
    exit(EXIT_FAILURE);
}

int odd(int value)
{
    return (value & 1) != 0;
}

const char *tex_file_name(const char *name)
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

const char *tex_find_resource(const char *name, const char *environment, const char *bundled)
{
    static char resolved[2048];
    if (strchr(name, '/') != NULL || access(name, R_OK) == 0)
        return name;
    for (const char *part = getenv(environment); part; ) {
        const char *separator = strchr(part, ':');
        size_t directory_length = separator == NULL
            ? strlen(part) : (size_t)(separator - part);
        if (directory_length > 0 && directory_length < sizeof(resolved)) {
            const int length = snprintf(resolved, sizeof(resolved), "%.*s/%s",
                                        (int)directory_length, part, name);
            if (length >= 0 && (size_t)length < sizeof(resolved)
                && access(resolved, R_OK) == 0)
                return resolved;
        }
        part = separator ? separator + 1 : nullptr;
    }
    if (bundled && !resource_root.empty()) {
        const auto path = resource_root / bundled / name;
        if (path.native().size() < sizeof(resolved) && access(path.c_str(), R_OK) == 0) {
            memcpy(resolved, path.c_str(), path.native().size() + 1);
            return resolved;
        }
    }
    return name;
}

const char *tex_resolve_input(const char *name)
{
    if (strncmp(name, "TeXfonts:", 9) == 0)
        return tex_find_resource(name + 9, "TEXFONTS", "knuth");
    if (strncmp(name, "TeXinputs:", 10) == 0)
        return tex_find_resource(name + 10, "TEXINPUTS", "knuth");
    if (strncmp(name, "TeXformats:", 11) == 0)
        return tex_find_resource(name + 11, "TEXFORMATS", nullptr);
    return name;
}

void tex_text_prime(alphafile *file)
{
    int value = fgetc(file->handle);
    file->current = value;
    file->at_eof = value == EOF;
    file->at_eoln = value == '\n' || value == '\r' || value == EOF;
}

void tex_text_reset(alphafile *file, const char *name,
                           const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    if (strcmp(tex_file_name(name), "TTY:") == 0) {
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
    } else if (strcmp(tex_file_name(name), "TeXformats:TEX.POOL") == 0) {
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

void tex_text_rewrite(alphafile *file, const char *name,
                             const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    if (strcmp(tex_file_name(name), "TTY:") == 0)
        file->handle = stdout;
    else
        file->handle = fopen(tex_file_name(name), "w");
    file->status = file->handle == NULL ? errno : 0;
}

void tex_byte_prime(bytefile *file)
{
    int value = fgetc(file->handle);
    file->current = value == EOF ? 0 : (uint8_t)value;
    file->at_eof = value == EOF;
}

void tex_byte_reset(bytefile *file, const char *name,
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

void tex_byte_rewrite(bytefile *file, const char *name,
                             const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    file->handle = fopen(tex_file_name(name), "wb");
    file->status = file->handle == NULL ? errno : 0;
}

void tex_word_prime(wordfile *file)
{
    file->at_eof =
        fread(&file->current, sizeof(file->current), 1, file->handle) != 1;
}

void tex_word_reset(wordfile *file, const char *name,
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

void tex_word_rewrite(wordfile *file, const char *name,
                             const char *options)
{
    (void)options;
    memset(file, 0, sizeof(*file));
    file->handle = fopen(tex_file_name(name), "wb");
    file->status = file->handle == NULL ? errno : 0;
}

void tex_text_get(alphafile *file)
{
    if (file->handle != NULL) {
        const bool after_cr = file->current == '\r';
        tex_text_prime(file);
        if (after_cr && file->current == '\n')
            tex_text_prime(file);
        if (file == &termin && file->at_eof && file->handle != stdin) {
            /* Command-line input precedes any subsequent terminal input. */
            tex_text_close(file);
            file->handle = stdin;
            tex_text_prime(file);
        }
    }
}

void tex_byte_get(bytefile *file)
{
    if (file->handle != NULL)
        tex_byte_prime(file);
}

void tex_word_get(wordfile *file)
{
    if (file->handle != NULL)
        tex_word_prime(file);
}

void tex_word_put(wordfile *file)
{
    if (file->handle != NULL
        && fwrite(&file->current, sizeof(file->current), 1, file->handle) != 1)
        file->status = errno ? errno : EIO;
}

void tex_text_close(alphafile *file)
{
    if (file->handle != NULL && file->handle != stdin
        && file->handle != stdout && file->handle != stderr)
        fclose(file->handle);
    file->handle = NULL;
}

void tex_byte_close(bytefile *file)
{
    if (file->handle != NULL)
        fclose(file->handle);
    file->handle = NULL;
}

void tex_word_close(wordfile *file)
{
    if (file->handle != NULL && fclose(file->handle) == EOF && file->status == 0)
        file->status = errno ? errno : EIO;
    file->handle = NULL;
}

void tex_text_readln(alphafile *file)
{
    if (file->synthetic_eol) {
        file->synthetic_eol = false;
        return;
    }
    while (!file->at_eof && !file->at_eoln)
        tex_text_get(file);
    if (!file->at_eof)
        tex_text_get(file);
}

void tex_text_write_char(alphafile *file, int value)
{
    if (file->handle != NULL)
        fputc((unsigned char)value, file->handle);
}

void tex_text_write_string(alphafile *file, const char *value)
{
    if (file->handle != NULL)
        fputs(value, file->handle);
}

void tex_text_write_int(alphafile *file, int value, int width)
{
    if (file->handle != NULL)
        fprintf(file->handle, "%*d", width, value);
}

void tex_text_newline(alphafile *file)
{
    if (file->handle != NULL)
        fputc('\n', file->handle);
}

void tex_byte_write(bytefile *file, int value)
{
    if (file->handle != NULL
        && fputc((unsigned char)value, file->handle) == EOF)
        file->status = errno ? errno : EIO;
}

/* Flush a text file; the Pascal |break| that TeX uses after prompts. */
void flush_output(alphafile file)
{
    if (file.handle != NULL)
        fflush(file.handle);
}
