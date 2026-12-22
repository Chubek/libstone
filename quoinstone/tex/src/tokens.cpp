#include "engine.hpp"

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
        if (curchr != 4) {
          conditional_finish();
          return;
        }
        // Negative indices skip every \or branch.
        if (n > 0)
          --n;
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
