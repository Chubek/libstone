#include "engine.hpp"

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
