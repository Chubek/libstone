#include "engine.hpp"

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
