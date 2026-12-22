#include "engine.hpp"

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
