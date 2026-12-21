#include "engine.hpp"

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
