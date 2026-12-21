#include "engine.hpp"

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
