#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 12 — MATH LISTS (TeX.p §680-§700)
   ══════════════════════════════════════════════════════════════════ */

/* §686 — newnoad (TeX.p:2826) */
uint16_t newnoad()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(4);
  mem[p].hh.b0 = 16;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh = emptyfield;
  mem[(p + 3)].hh = emptyfield;
  mem[(p + 2)].hh = emptyfield;
  result = p;
  return result;
}


/* §688 — newstyle (TeX.p:2829) */
uint16_t newstyle(int s)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(3);
  mem[p].hh.b0 = 14;
  mem[p].hh.b1 = s;
  mem[(p + 1)].cint = 0;
  mem[(p + 2)].cint = 0;
  result = p;
  return result;
}


/* §689 — newchoice (TeX.p:2832) */
uint16_t newchoice()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(3);
  mem[p].hh.b0 = 15;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh.lh = 0;
  mem[(p + 1)].hh.rh = 0;
  mem[(p + 2)].hh.lh = 0;
  mem[(p + 2)].hh.rh = 0;
  result = p;
  return result;
}


/* §692 — showinfo (TeX.p:778) */
void showinfo()
{
  shownodelist(mem[tempptr].hh.lh);
}


/* §704 — fractionrule (TeX.p:2836) */
uint16_t fractionrule(int t)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = newrule();
  mem[(p + 3)].cint = t;
  mem[(p + 2)].cint = 0;
  result = p;
  return result;
}


/* §705 — overbar (TeX.p:2838) */
uint16_t overbar(uint16_t b, int k, int t)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  p = newkern(k);
  mem[p].hh.rh = b;
  q = fractionrule(t);
  mem[q].hh.rh = p;
  p = newkern(t);
  mem[p].hh.rh = q;
  result = vpackage(p, 0, 1, 1073741823);
  return result;
}


/* §709 — charbox (TeX.p:2842) */
uint16_t charbox(int f, uint8_t c)
{
  fourquarters_t q;
  uint8_t hd = 0;
  uint16_t b = 0;
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  q = fontinfo[(charbase[f] + c)].qqqq;
  hd = (q.b1 - 0);
  b = newnullbox();
  mem[(b + 1)].cint = (fontinfo[(widthbase[f] + q.b0)].cint + fontinfo[(italicbase[f] + ((q.b2 - 0) / 4))].cint);
  mem[(b + 3)].cint = fontinfo[(heightbase[f] + (hd / 16))].cint;
  mem[(b + 2)].cint = fontinfo[(depthbase[f] + (hd % 16))].cint;
  p = getavail();
  mem[p].hh.b1 = c;
  mem[p].hh.b0 = f;
  mem[(b + 5)].hh.rh = p;
  result = b;
  return result;
}


/* §711 — stackintobox (TeX.p:2849) */
void stackintobox(uint16_t b, int f, uint8_t c)
{
  uint16_t p = 0;
  p = charbox(f, c);
  mem[p].hh.rh = mem[(b + 5)].hh.rh;
  mem[(b + 5)].hh.rh = p;
  mem[(b + 3)].cint = mem[(p + 3)].cint;
}


/* §712 — heightplusdepth (TeX.p:2853) */
int heightplusdepth(int f, uint8_t c)
{
  fourquarters_t q;
  uint8_t hd = 0;
  int result = (int)0;
  q = fontinfo[(charbase[f] + c)].qqqq;
  hd = (q.b1 - 0);
  result = (fontinfo[(heightbase[f] + (hd / 16))].cint + fontinfo[(depthbase[f] + (hd % 16))].cint);
  return result;
}


/* §712 — vardelimiter (TeX.p:2857) */
/* Build a delimiter of size at least |v| in style |s|, from delimiter code |d|. */
uint16_t vardelimiter(uint16_t d, int s, int v)
{
  uint16_t b;
  int f = 0, g, m, n, u, w = 0, z;
  uint8_t c = 0, x, y, hd;
  fourquarters_t q = {0}, r;
  int largeattempt = 0;
  bool found = false;

  z = mem[d].qqqq.b0;
  x = mem[d].qqqq.b1;
  for (;;) {
    if (z != 0 || x != 0) {
      z = z + s + 16;
      do {
        z = z - 16;
        g = eqtb[text_font_base + z].hh.rh;
        if (g == 0)
          continue;
        y = x;
        if (y < fontbc[g] || y > fontec[g])
          continue;
        for (;;) {                    /* examine character |y| of font |g| */
          q = fontinfo[charbase[g] + y].qqqq;
          if (q.b0 <= 0)
            break;
          if ((q.b2 - 0) % 4 == 3) {  /* an extensible character */
            f = g;
            c = y;
            found = true;
            break;
          }
          hd = q.b1 - 0;
          u = fontinfo[heightbase[g] + hd / 16].cint
              + fontinfo[depthbase[g] + hd % 16].cint;
          if (u > w) {
            f = g;
            c = y;
            w = u;
            if (u >= v) {
              found = true;
              break;
            }
          }
          if ((q.b2 - 0) % 4 != 2)
            break;
          y = q.b3;                   /* a chain of larger characters */
        }
        if (found)
          break;
      } while (z >= 16);
      if (found)
        break;
    }
    if (largeattempt)
      break;
    largeattempt = 1;
    z = mem[d].qqqq.b2;               /* try the "large" variant */
    x = mem[d].qqqq.b3;
  }
  if (f != 0) {
    if ((q.b2 - 0) % 4 == 3) {        /* stack the pieces of an extensible */
      b = newnullbox();
      mem[b].hh.b0 = 1;
      r = fontinfo[extenbase[f] + q.b3].qqqq;
      c = r.b3;
      u = heightplusdepth(f, c);
      w = 0;
      q = fontinfo[charbase[f] + c].qqqq;
      mem[b + 1].cint = fontinfo[widthbase[f] + q.b0].cint
                        + fontinfo[italicbase[f] + (q.b2 - 0) / 4].cint;
      c = r.b2;
      if (c != 0)
        w = w + heightplusdepth(f, c);
      c = r.b1;
      if (c != 0)
        w = w + heightplusdepth(f, c);
      c = r.b0;
      if (c != 0)
        w = w + heightplusdepth(f, c);
      n = 0;
      if (u > 0)
        while (w < v) {
          w = w + u;
          ++n;
          if (r.b1 != 0)
            w = w + u;
        }
      c = r.b2;
      if (c != 0)
        stackintobox(b, f, c);
      c = r.b3;
      for (m = 1; m <= n; ++m)
        stackintobox(b, f, c);
      c = r.b1;
      if (c != 0) {
        stackintobox(b, f, c);
        c = r.b3;
        for (m = 1; m <= n; ++m)
          stackintobox(b, f, c);
      }
      c = r.b0;
      if (c != 0)
        stackintobox(b, f, c);
      mem[b + 2].cint = w - mem[b + 3].cint;
    } else {
      b = charbox(f, c);
    }
  } else {
    b = newnullbox();
    mem[b + 1].cint = eqtb[null_delimiter_space_code].cint;
  }
  mem[b + 4].cint = half(mem[b + 3].cint - mem[b + 2].cint)
                    - fontinfo[22 + parambase[eqtb[text_font_base + 2 + s].hh.rh]].cint;
  return b;
}


/* §715 — rebox (TeX.p:2890) */
uint16_t rebox(uint16_t b, int w)
{
  uint16_t p = 0;
  int f = 0;
  int v = 0;
  uint16_t result = (uint16_t)0;
  if ((mem[(b + 1)].cint != w) && (mem[(b + 5)].hh.rh != 0)) {
    {
      if (mem[b].hh.b0 == 1) {
        b = hpack(b, 0, 1);
      }
      p = mem[(b + 5)].hh.rh;
      if ((p >= himemmin) && (mem[p].hh.rh == 0)) {
        {
          f = mem[p].hh.b0;
          v = fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[p].hh.b1)].qqqq.b0)].cint;
          if (v != mem[(b + 1)].cint) {
            mem[p].hh.rh = newkern(mem[(b + 1)].cint - v);
          }
        }
      }
      freenode(b, 7);
      b = newglue(12);
      mem[b].hh.rh = p;
      while (mem[p].hh.rh != 0) {
        p = mem[p].hh.rh;
      }
      mem[p].hh.rh = newglue(12);
      result = hpack(b, w, 0);
    }
  } else {
    {
      mem[(b + 1)].cint = w;
      result = b;
    }
  }
  return result;
}


/* §716 — mathglue (TeX.p:2900) */
uint16_t mathglue(uint16_t g, int m)
{
  uint16_t p = 0;
  int n = 0;
  int f = 0;
  uint16_t result = (uint16_t)0;
  n = xovern(m, 65536);
  f = remainder;
  if (f < 0) {
    {
      n = (n - 1);
      f = (f + 65536);
    }
  }
  p = getnode(4);
  mem[(p + 1)].cint = multandadd(n, mem[(g + 1)].cint, xnoverd(mem[(g + 1)].cint, f, 65536), 1073741823);
  mem[p].hh.b0 = mem[g].hh.b0;
  if (mem[p].hh.b0 == 0) {
    mem[(p + 2)].cint = multandadd(n, mem[(g + 2)].cint, xnoverd(mem[(g + 2)].cint, f, 65536), 1073741823);
  } else {
    mem[(p + 2)].cint = mem[(g + 2)].cint;
  }
  mem[p].hh.b1 = mem[g].hh.b1;
  if (mem[p].hh.b1 == 0) {
    mem[(p + 3)].cint = multandadd(n, mem[(g + 3)].cint, xnoverd(mem[(g + 3)].cint, f, 65536), 1073741823);
  } else {
    mem[(p + 3)].cint = mem[(g + 3)].cint;
  }
  result = p;
  return result;
}


/* §717 — mathkern (TeX.p:2910) */
void mathkern(uint16_t p, int m)
{
  int n = 0;
  int f = 0;
  if (mem[p].hh.b1 == 99) {
    {
      n = xovern(m, 65536);
      f = remainder;
      if (f < 0) {
        {
          n = (n - 1);
          f = (f + 65536);
        }
      }
      mem[(p + 1)].cint = multandadd(n, mem[(p + 1)].cint, xnoverd(mem[(p + 1)].cint, f, 65536), 1073741823);
      mem[p].hh.b1 = 1;
    }
  }
}


/* §718 — flushmath (TeX.p:2915) */
void flushmath()
{
  flushnodelist(mem[curlist.headfield].hh.rh);
  flushnodelist(curlist.auxfield.cint);
  mem[curlist.headfield].hh.rh = 0;
  curlist.tailfield = curlist.headfield;
  curlist.auxfield.cint = 0;
}


/* §720 — cleanbox (TeX.p:2919) */
/* Convert a math list or box node to an hbox of style |s|, with a trailing
   glue node removed. */
uint16_t cleanbox(uint16_t p, int s)
{
  uint16_t q = 0;
  int savestyle;
  uint16_t x, r;
  bool have_box = false;

  switch (mem[p].hh.rh) {
  case 1:                             /* a subformula */
    curmlist = newnoad();
    mem[curmlist + 1] = mem[p];
    break;
  case 2:                             /* an already-made box */
    q = mem[p].hh.lh;
    have_box = true;
    break;
  case 3:                             /* a math list */
    curmlist = mem[p].hh.lh;
    break;
  default:                            /* an empty box */
    q = newnullbox();
    have_box = true;
    break;
  }
  if (!have_box) {
    savestyle = curstyle;
    curstyle = s;
    mlistpenalties = 0;
    mlisttohlist();
    q = mem[hold_head].hh.rh;
    curstyle = savestyle;
    if (curstyle < 4)
      cursize = 0;
    else
      cursize = 16 * ((curstyle - 2) / 2);
    curmu = xovern(
        fontinfo[6 + parambase[eqtb[text_font_base + 2 + cursize].hh.rh]].cint, 18);
  }
  if (q >= himemmin || q == 0)
    x = hpack(q, 0, 1);
  else if (mem[q].hh.rh == 0 && mem[q].hh.b0 <= 1 && mem[q + 4].cint == 0)
    x = q;
  else
    x = hpack(q, 0, 1);
  q = mem[x + 5].hh.rh;
  if (q >= himemmin) {
    r = mem[q].hh.rh;
    if (r != 0 && mem[r].hh.rh == 0 && !(r >= himemmin) && mem[r].hh.b0 == 11) {
      freenode(r, 2);
      mem[q].hh.rh = 0;
    }
  }
  return x;
}


/* §722 — fetch (TeX.p:2936) */
void fetch(uint16_t a)
{
  curc = mem[a].hh.b1;
  curf = eqtb[((3935 + mem[a].hh.b0) + cursize)].hh.rh;
  if (curf == 0) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(338);
      }
      printsize(cursize);
      printchar(32);
      printint(mem[a].hh.b0);
      print(884);
      print(curc - 0);
      printchar(41);
      {
        helpptr = 4;
        helpline[3] = 885;
        helpline[2] = 886;
        helpline[1] = 887;
        helpline[0] = 888;
      }
      error();
      curi = nullcharacter;
      mem[a].hh.rh = 0;
    }
  } else {
    {
      if (((curc - 0) >= fontbc[curf]) && ((curc - 0) <= fontec[curf])) {
        curi = fontinfo[(charbase[curf] + curc)].qqqq;
      } else {
        curi = nullcharacter;
      }
      if (!(curi.b0 > 0)) {
        {
          charwarning(curf, (curc - 0));
          mem[a].hh.rh = 0;
          curi = nullcharacter;
        }
      }
    }
  }
}


/* §734 — makeover (TeX.p:2947) */
void makeover(uint16_t q)
{
  mem[(q + 1)].hh.lh = overbar(cleanbox((q + 1), ((2 * (curstyle / 2)) + 1)), (3 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint), fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  mem[(q + 1)].hh.rh = 2;
}


/* §735 — makeunder (TeX.p:2951) */
void makeunder(uint16_t q)
{
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  int delta = 0;
  x = cleanbox((q + 1), curstyle);
  p = newkern(3 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  mem[x].hh.rh = p;
  mem[p].hh.rh = fractionrule(fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  y = vpackage(x, 0, 1, 1073741823);
  delta = ((mem[(y + 3)].cint + mem[(y + 2)].cint) + fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
  mem[(y + 3)].cint = mem[(x + 3)].cint;
  mem[(y + 2)].cint = (delta - mem[(y + 3)].cint);
  mem[(q + 1)].hh.lh = y;
  mem[(q + 1)].hh.rh = 2;
}


/* §736 — makevcenter (TeX.p:2960) */
void makevcenter(uint16_t q)
{
  uint16_t v = 0;
  int delta = 0;
  v = mem[(q + 1)].hh.lh;
  if (mem[v].hh.b0 != 1) {
    confusion(539);
  }
  delta = (mem[(v + 3)].cint + mem[(v + 2)].cint);
  mem[(v + 3)].cint = (fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint + half(delta));
  mem[(v + 2)].cint = (delta - mem[(v + 3)].cint);
}


/* §737 — makeradical (TeX.p:2965) */
void makeradical(uint16_t q)
{
  uint16_t x = 0;
  uint16_t y = 0;
  int delta = 0;
  int clr = 0;
  x = cleanbox((q + 1), ((2 * (curstyle / 2)) + 1));
  if (curstyle < 2) {
    clr = (fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint + (abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) / 4));
  } else {
    {
      clr = fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
      clr = (clr + (abs(clr) / 4));
    }
  }
  y = vardelimiter((q + 4), cursize, (((mem[(x + 3)].cint + mem[(x + 2)].cint) + clr) + fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint));
  delta = (mem[(y + 2)].cint - ((mem[(x + 3)].cint + mem[(x + 2)].cint) + clr));
  if (delta > 0) {
    clr = (clr + half(delta));
  }
  mem[(y + 4)].cint = (-(mem[(x + 3)].cint + clr));
  mem[y].hh.rh = overbar(x, clr, mem[(y + 3)].cint);
  mem[(q + 1)].hh.lh = hpack(y, 0, 1);
  mem[(q + 1)].hh.rh = 2;
}


/* §738 — makemathaccent (TeX.p:2976) */
void makemathaccent(uint16_t q)
{
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  int a = 0;
  uint8_t c = 0;
  int f = 0;
  fourquarters_t i;
  int s = 0;
  int h = 0;
  int delta = 0;
  int w = 0;
  fetch(q + 4);
  if (curi.b0 > 0) {
    {
      i = curi;
      c = curc;
      f = curf;
      s = 0;
      if (mem[(q + 1)].hh.rh == 1) {
        {
          fetch(q + 1);
          if (((curi.b2 - 0) % 4) == 1) {
            {
              a = (ligkernbase[curf] + curi.b3);
              curi = fontinfo[a].qqqq;
              if (curi.b0 > 128) {
                {
                  a = ((((ligkernbase[curf] + (256 * curi.b2)) + curi.b3) + 32768) - (256 * 128));
                  curi = fontinfo[a].qqqq;
                }
              }
              while (1) {
                {
                  if ((curi.b1 - 0) == skewchar[curf]) {
                    {
                      if (curi.b2 >= 128) {
                        if (curi.b0 <= 128) {
                          s = fontinfo[((kernbase[curf] + (256 * curi.b2)) + curi.b3)].cint;
                        }
                      }
                      break;
                    }
                  }
                  if (curi.b0 >= 128) {
                    break;
                  }
                  a = ((a + curi.b0) + 1);
                  curi = fontinfo[a].qqqq;
                }
              }
            }
          }
        }
      }
      x = cleanbox((q + 1), ((2 * (curstyle / 2)) + 1));
      w = mem[(x + 1)].cint;
      h = mem[(x + 3)].cint;
      while (1) {
        {
          if (((i.b2 - 0) % 4) != 2) {
            break;
          }
          y = i.b3;
          i = fontinfo[(charbase[f] + y)].qqqq;
          if (!(i.b0 > 0)) {
            break;
          }
          if (fontinfo[(widthbase[f] + i.b0)].cint > w) {
            break;
          }
          c = y;
        }
      }
      if (h < fontinfo[(5 + parambase[f])].cint) {
        delta = h;
      } else {
        delta = fontinfo[(5 + parambase[f])].cint;
      }
      if ((mem[(q + 2)].hh.rh != 0) || (mem[(q + 3)].hh.rh != 0)) {
        if (mem[(q + 1)].hh.rh == 1) {
          {
            flushnodelist(x);
            x = newnoad();
            mem[(x + 1)] = mem[(q + 1)];
            mem[(x + 2)] = mem[(q + 2)];
            mem[(x + 3)] = mem[(q + 3)];
            mem[(q + 2)].hh = emptyfield;
            mem[(q + 3)].hh = emptyfield;
            mem[(q + 1)].hh.rh = 3;
            mem[(q + 1)].hh.lh = x;
            x = cleanbox((q + 1), curstyle);
            delta = ((delta + mem[(x + 3)].cint) - h);
            h = mem[(x + 3)].cint;
          }
        }
      }
      y = charbox(f, c);
      mem[(y + 4)].cint = (s + half(w - mem[(y + 1)].cint));
      mem[(y + 1)].cint = 0;
      p = newkern(-delta);
      mem[p].hh.rh = x;
      mem[y].hh.rh = p;
      y = vpackage(y, 0, 1, 1073741823);
      mem[(y + 1)].cint = mem[(x + 1)].cint;
      if (mem[(y + 3)].cint < h) {
        {
          p = newkern(h - mem[(y + 3)].cint);
          mem[p].hh.rh = mem[(y + 5)].hh.rh;
          mem[(y + 5)].hh.rh = p;
          mem[(y + 3)].cint = h;
        }
      }
      mem[(q + 1)].hh.lh = y;
      mem[(q + 1)].hh.rh = 2;
    }
  }
}


/* §743 — makefraction (TeX.p:3006) */
void makefraction(uint16_t q)
{
  uint16_t p = 0;
  uint16_t v = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  int delta = 0;
  int delta1 = 0;
  int delta2 = 0;
  int shiftup = 0;
  int shiftdown = 0;
  int clr = 0;
  if (mem[(q + 1)].cint == 1073741824) {
    mem[(q + 1)].cint = fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
  }
  x = cleanbox((q + 2), ((curstyle + 2) - (2 * (curstyle / 6))));
  z = cleanbox((q + 3), (((2 * (curstyle / 2)) + 3) - (2 * (curstyle / 6))));
  if (mem[(x + 1)].cint < mem[(z + 1)].cint) {
    x = rebox(x, mem[(z + 1)].cint);
  } else {
    z = rebox(z, mem[(x + 1)].cint);
  }
  if (curstyle < 2) {
    {
      shiftup = fontinfo[(8 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      shiftdown = fontinfo[(11 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
    }
  } else {
    {
      shiftdown = fontinfo[(12 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      if (mem[(q + 1)].cint != 0) {
        shiftup = fontinfo[(9 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      } else {
        shiftup = fontinfo[(10 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      }
    }
  }
  if (mem[(q + 1)].cint == 0) {
    {
      if (curstyle < 2) {
        clr = (7 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
      } else {
        clr = (3 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
      }
      delta = half(clr - ((shiftup - mem[(x + 2)].cint) - (mem[(z + 3)].cint - shiftdown)));
      if (delta > 0) {
        {
          shiftup = (shiftup + delta);
          shiftdown = (shiftdown + delta);
        }
      }
    }
  } else {
    {
      if (curstyle < 2) {
        clr = (3 * mem[(q + 1)].cint);
      } else {
        clr = mem[(q + 1)].cint;
      }
      delta = half(mem[(q + 1)].cint);
      delta1 = (clr - ((shiftup - mem[(x + 2)].cint) - (fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint + delta)));
      delta2 = (clr - ((fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint - delta) - (mem[(z + 3)].cint - shiftdown)));
      if (delta1 > 0) {
        shiftup = (shiftup + delta1);
      }
      if (delta2 > 0) {
        shiftdown = (shiftdown + delta2);
      }
    }
  }
  v = newnullbox();
  mem[v].hh.b0 = 1;
  mem[(v + 3)].cint = (shiftup + mem[(x + 3)].cint);
  mem[(v + 2)].cint = (mem[(z + 2)].cint + shiftdown);
  mem[(v + 1)].cint = mem[(x + 1)].cint;
  if (mem[(q + 1)].cint == 0) {
    {
      p = newkern((shiftup - mem[(x + 2)].cint) - (mem[(z + 3)].cint - shiftdown));
      mem[p].hh.rh = z;
    }
  } else {
    {
      y = fractionrule(mem[(q + 1)].cint);
      p = newkern((fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint - delta) - (mem[(z + 3)].cint - shiftdown));
      mem[y].hh.rh = p;
      mem[p].hh.rh = z;
      p = newkern((shiftup - mem[(x + 2)].cint) - (fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint + delta));
      mem[p].hh.rh = y;
    }
  }
  mem[x].hh.rh = p;
  mem[(v + 5)].hh.rh = x;
  if (curstyle < 2) {
    delta = fontinfo[(20 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
  } else {
    delta = fontinfo[(21 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
  }
  x = vardelimiter((q + 4), cursize, delta);
  mem[x].hh.rh = v;
  z = vardelimiter((q + 5), cursize, delta);
  mem[v].hh.rh = z;
  mem[(q + 1)].cint = hpack(x, 0, 1);
}


/* §749 — makeop (TeX.p:3050) */
int makeop(uint16_t q)
{
  int delta = 0;
  uint16_t p = 0;
  uint16_t v = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  uint8_t c = 0;
  fourquarters_t i;
  int shiftup = 0;
  int shiftdown = 0;
  int result = (int)0;
  if ((mem[q].hh.b1 == 0) && (curstyle < 2)) {
    mem[q].hh.b1 = 1;
  }
  if (mem[(q + 1)].hh.rh == 1) {
    {
      fetch(q + 1);
      if ((curstyle < 2) && (((curi.b2 - 0) % 4) == 2)) {
        {
          c = curi.b3;
          i = fontinfo[(charbase[curf] + c)].qqqq;
          if (i.b0 > 0) {
            {
              curc = c;
              curi = i;
              mem[(q + 1)].hh.b1 = c;
            }
          }
        }
      }
      delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].cint;
      x = cleanbox((q + 1), curstyle);
      if ((mem[(q + 3)].hh.rh != 0) && (mem[q].hh.b1 != 1)) {
        mem[(x + 1)].cint = (mem[(x + 1)].cint - delta);
      }
      mem[(x + 4)].cint = (half(mem[(x + 3)].cint - mem[(x + 2)].cint) - fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint);
      mem[(q + 1)].hh.rh = 2;
      mem[(q + 1)].hh.lh = x;
    }
  } else {
    delta = 0;
  }
  if (mem[q].hh.b1 == 1) {
    {
      x = cleanbox((q + 2), (((2 * (curstyle / 4)) + 4) + (curstyle % 2)));
      y = cleanbox((q + 1), curstyle);
      z = cleanbox((q + 3), ((2 * (curstyle / 4)) + 5));
      v = newnullbox();
      mem[v].hh.b0 = 1;
      mem[(v + 1)].cint = mem[(y + 1)].cint;
      if (mem[(x + 1)].cint > mem[(v + 1)].cint) {
        mem[(v + 1)].cint = mem[(x + 1)].cint;
      }
      if (mem[(z + 1)].cint > mem[(v + 1)].cint) {
        mem[(v + 1)].cint = mem[(z + 1)].cint;
      }
      x = rebox(x, mem[(v + 1)].cint);
      y = rebox(y, mem[(v + 1)].cint);
      z = rebox(z, mem[(v + 1)].cint);
      mem[(x + 4)].cint = half(delta);
      mem[(z + 4)].cint = (-mem[(x + 4)].cint);
      mem[(v + 3)].cint = mem[(y + 3)].cint;
      mem[(v + 2)].cint = mem[(y + 2)].cint;
      if (mem[(q + 2)].hh.rh == 0) {
        {
          freenode(x, 7);
          mem[(v + 5)].hh.rh = y;
        }
      } else {
        {
          shiftup = (fontinfo[(11 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint - mem[(x + 2)].cint);
          if (shiftup < fontinfo[(9 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) {
            shiftup = fontinfo[(9 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
          }
          p = newkern(shiftup);
          mem[p].hh.rh = y;
          mem[x].hh.rh = p;
          p = newkern(fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
          mem[p].hh.rh = x;
          mem[(v + 5)].hh.rh = p;
          mem[(v + 3)].cint = ((((mem[(v + 3)].cint + fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) + mem[(x + 3)].cint) + mem[(x + 2)].cint) + shiftup);
        }
      }
      if (mem[(q + 3)].hh.rh == 0) {
        freenode(z, 7);
      } else {
        {
          shiftdown = (fontinfo[(12 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint - mem[(z + 3)].cint);
          if (shiftdown < fontinfo[(10 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) {
            shiftdown = fontinfo[(10 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint;
          }
          p = newkern(shiftdown);
          mem[y].hh.rh = p;
          mem[p].hh.rh = z;
          p = newkern(fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint);
          mem[z].hh.rh = p;
          mem[(v + 2)].cint = ((((mem[(v + 2)].cint + fontinfo[(13 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) + mem[(z + 3)].cint) + mem[(z + 2)].cint) + shiftdown);
        }
      }
      mem[(q + 1)].cint = v;
    }
  }
  result = delta;
  return result;
}


/* §752 — makeord (TeX.p:3094) */
/* Combine an ordinary character with the following one by a ligature or a
   kern, according to the font's ligature/kern program. */
void makeord(uint16_t q)
{
  int a;
  uint16_t p, r;

  for (;;) {                          /* retry here after a ligature */
    bool retry = false;

    if (mem[q + 3].hh.rh != 0 || mem[q + 2].hh.rh != 0
        || mem[q + 1].hh.rh != 1)
      return;
    p = mem[q].hh.rh;
    if (p == 0 || mem[p].hh.b0 < 16 || mem[p].hh.b0 > 22
        || mem[p + 1].hh.rh != 1 || mem[p + 1].hh.b0 != mem[q + 1].hh.b0)
      return;
    mem[q + 1].hh.rh = 4;
    fetch(q + 1);
    if ((curi.b2 - 0) % 4 != 1)
      return;
    a = ligkernbase[curf] + curi.b3;
    curc = mem[p + 1].hh.b1;
    curi = fontinfo[a].qqqq;
    if (curi.b0 > 128)
      a = ligkernbase[curf] + 256 * curi.b2 + curi.b3 + 32768 - 256 * 128;
    curi = fontinfo[a].qqqq;
    for (;;) {                        /* walk the ligature/kern program */
      if (curi.b1 == curc && curi.b0 <= 128) {
        if (curi.b2 >= 128) {         /* a kern */
          p = newkern(fontinfo[kernbase[curf] + 256 * curi.b2 + curi.b3].cint);
          mem[p].hh.rh = mem[q].hh.rh;
          mem[q].hh.rh = p;
          return;
        }
        /* a ligature or a "special" instruction */
        if (interrupt != 0)
          pauseforinstructions();
        switch (curi.b2) {
        case 1:
        case 5:
          mem[q + 1].hh.b1 = curi.b3;
          break;
        case 2:
        case 6:
          mem[p + 1].hh.b1 = curi.b3;
          break;
        case 3:
        case 7:
        case 11:
          r = newnoad();
          mem[r + 1].hh.b1 = curi.b3;
          mem[r + 1].hh.b0 = mem[q + 1].hh.b0;
          mem[q].hh.rh = r;
          mem[r].hh.rh = p;
          mem[r + 1].hh.rh = (curi.b2 < 11) ? 1 : 4;
          break;
        default:
          mem[q].hh.rh = mem[p].hh.rh;
          mem[q + 1].hh.b1 = curi.b3;
          mem[q + 3] = mem[p + 3];
          mem[q + 2] = mem[p + 2];
          freenode(p, 4);
          break;
        }
        if (curi.b2 > 3)
          return;
        mem[q + 1].hh.rh = 1;
        retry = true;
        break;
      }
      if (curi.b0 >= 128)
        return;
      a = a + curi.b0 + 1;
      curi = fontinfo[a].qqqq;
    }
    if (!retry)
      return;
  }
}


/* §756 — makescripts (TeX.p:3117) */
void makescripts(uint16_t q, int delta)
{
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  int shiftup = 0;
  int shiftdown = 0;
  int clr = 0;
  int t = 0;
  p = mem[(q + 1)].cint;
  if (p >= himemmin) {
    {
      shiftup = 0;
      shiftdown = 0;
    }
  } else {
    {
      z = hpack(p, 0, 1);
      if (curstyle < 4) {
        t = 16;
      } else {
        t = 32;
      }
      shiftup = (mem[(z + 3)].cint - fontinfo[(18 + parambase[eqtb[(3937 + t)].hh.rh])].cint);
      shiftdown = (mem[(z + 2)].cint + fontinfo[(19 + parambase[eqtb[(3937 + t)].hh.rh])].cint);
      freenode(z, 7);
    }
  }
  if (mem[(q + 2)].hh.rh == 0) {
    {
      x = cleanbox((q + 3), ((2 * (curstyle / 4)) + 5));
      mem[(x + 1)].cint = (mem[(x + 1)].cint + eqtb[script_space_code].cint);
      if (shiftdown < fontinfo[(16 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) {
        shiftdown = fontinfo[(16 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
      }
      clr = (mem[(x + 3)].cint - (abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint * 4) / 5));
      if (shiftdown < clr) {
        shiftdown = clr;
      }
      mem[(x + 4)].cint = shiftdown;
    }
  } else {
    {
      {
        x = cleanbox((q + 2), (((2 * (curstyle / 4)) + 4) + (curstyle % 2)));
        mem[(x + 1)].cint = (mem[(x + 1)].cint + eqtb[script_space_code].cint);
        if (odd(curstyle)) {
          clr = fontinfo[(15 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
        } else {
          if (curstyle < 2) {
            clr = fontinfo[(13 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
          } else {
            clr = fontinfo[(14 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
          }
        }
        if (shiftup < clr) {
          shiftup = clr;
        }
        clr = (mem[(x + 2)].cint + (abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) / 4));
        if (shiftup < clr) {
          shiftup = clr;
        }
      }
      if (mem[(q + 3)].hh.rh == 0) {
        mem[(x + 4)].cint = (-shiftup);
      } else {
        {
          y = cleanbox((q + 3), ((2 * (curstyle / 4)) + 5));
          mem[(y + 1)].cint = (mem[(y + 1)].cint + eqtb[script_space_code].cint);
          if (shiftdown < fontinfo[(17 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint) {
            shiftdown = fontinfo[(17 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint;
          }
          clr = ((4 * fontinfo[(8 + parambase[eqtb[(3938 + cursize)].hh.rh])].cint) - ((shiftup - mem[(x + 2)].cint) - (mem[(y + 3)].cint - shiftdown)));
          if (clr > 0) {
            {
              shiftdown = (shiftdown + clr);
              clr = ((abs(fontinfo[(5 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint * 4) / 5) - (shiftup - mem[(x + 2)].cint));
              if (clr > 0) {
                {
                  shiftup = (shiftup + clr);
                  shiftdown = (shiftdown - clr);
                }
              }
            }
          }
          mem[(x + 4)].cint = delta;
          p = newkern((shiftup - mem[(x + 2)].cint) - (mem[(y + 3)].cint - shiftdown));
          mem[x].hh.rh = p;
          mem[p].hh.rh = y;
          x = vpackage(x, 0, 1, 1073741823);
          mem[(x + 4)].cint = shiftdown;
        }
      }
    }
  }
  if (mem[(q + 1)].cint == 0) {
    mem[(q + 1)].cint = x;
  } else {
    {
      p = mem[(q + 1)].cint;
      while (mem[p].hh.rh != 0) {
        p = mem[p].hh.rh;
      }
      mem[p].hh.rh = x;
    }
  }
}


/* §762 — makeleftright (TeX.p:3156) */
int makeleftright(uint16_t q, int style, int maxd, int maxh)
{
  int delta = 0;
  int delta1 = 0;
  int delta2 = 0;
  int result = (int)0;
  if (style < 4) {
    cursize = 0;
  } else {
    cursize = (16 * ((style - 2) / 2));
  }
  delta2 = (maxd + fontinfo[(22 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint);
  delta1 = ((maxh + maxd) - delta2);
  if (delta2 > delta1) {
    delta1 = delta2;
  }
  delta = ((delta1 / 500) * eqtb[delimiter_factor_code].cint);
  delta2 = ((delta1 + delta1) - eqtb[delimiter_shortfall_code].cint);
  if (delta < delta2) {
    delta = delta2;
  }
  mem[(q + 1)].cint = vardelimiter((q + 1), cursize, delta);
  result = (mem[q].hh.b0 - 10);
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 12b — MATH LISTS TO HORIZONTAL LISTS (TeX.p §700-§730)
   ══════════════════════════════════════════════════════════════════ */

/* §720 — mlisttohlist (TeX.p:2919) */
void mlisttohlist()
{
  uint16_t mlist = 0;
  int penalties = 0;
  int style = 0;
  int savestyle = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int rtype = 0;
  int t = 0;
  uint16_t p = 0;
  uint16_t x = 0;
  uint16_t y = 0;
  uint16_t z = 0;
  int pen = 0;
  int s = 0;
  int maxh = 0;
  int maxd = 0;
  int delta = 0;
  mlist = curmlist;
  penalties = mlistpenalties;
  style = curstyle;
  q = mlist;
  r = 0;
  rtype = 17;
  maxh = 0;
  maxd = 0;
  {
    if (curstyle < 4) {
      cursize = 0;
    } else {
      cursize = (16 * ((curstyle - 2) / 2));
    }
    curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
  }
  while (q != 0) {
    {
      prepass_node:
      delta = 0;
      switch (mem[q].hh.b0) {
      case 18:
        switch (rtype) {
        case 18:
        case 17:
        case 19:
        case 20:
        case 22:
        case 30:
          {
            mem[q].hh.b0 = 16;
            goto prepass_node;
          }
          break;
        default:
          ;
          break;
        }
        break;
      case 19:
      case 21:
      case 22:
      case 31:
        {
          if (rtype == 18) {
            mem[r].hh.b0 = 16;
          }
          if (mem[q].hh.b0 == 31) {
            goto prepass_advance;
          }
        }
        break;
      case 30:
        goto prepass_advance;
        break;
      case 25:
        {
          makefraction(q);
          goto pack_noad;
        }
        break;
      case 17:
        {
          delta = makeop(q);
          if (mem[q].hh.b1 == 1) {
            goto pack_noad;
          }
        }
        break;
      case 16:
        makeord(q);
        break;
      case 20:
      case 23:
        ;
        break;
      case 24:
        makeradical(q);
        break;
      case 27:
        makeover(q);
        break;
      case 26:
        makeunder(q);
        break;
      case 28:
        makemathaccent(q);
        break;
      case 29:
        makevcenter(q);
        break;
      case 14:
        {
          curstyle = mem[q].hh.b1;
          {
            if (curstyle < 4) {
              cursize = 0;
            } else {
              cursize = (16 * ((curstyle - 2) / 2));
            }
            curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
          }
          goto prepass_next;
        }
        break;
      case 15:
        {
          switch (curstyle / 2) {
          case 0:
            {
              p = mem[(q + 1)].hh.lh;
              mem[(q + 1)].hh.lh = 0;
            }
            break;
          case 1:
            {
              p = mem[(q + 1)].hh.rh;
              mem[(q + 1)].hh.rh = 0;
            }
            break;
          case 2:
            {
              p = mem[(q + 2)].hh.lh;
              mem[(q + 2)].hh.lh = 0;
            }
            break;
          case 3:
            {
              p = mem[(q + 2)].hh.rh;
              mem[(q + 2)].hh.rh = 0;
            }
            break;
          }
          flushnodelist(mem[(q + 1)].hh.lh);
          flushnodelist(mem[(q + 1)].hh.rh);
          flushnodelist(mem[(q + 2)].hh.lh);
          flushnodelist(mem[(q + 2)].hh.rh);
          mem[q].hh.b0 = 14;
          mem[q].hh.b1 = curstyle;
          mem[(q + 1)].cint = 0;
          mem[(q + 2)].cint = 0;
          if (p != 0) {
            {
              z = mem[q].hh.rh;
              mem[q].hh.rh = p;
              while (mem[p].hh.rh != 0) {
                p = mem[p].hh.rh;
              }
              mem[p].hh.rh = z;
            }
          }
          goto prepass_next;
        }
        break;
      case 3:
      case 4:
      case 5:
      case 8:
      case 12:
      case 7:
        goto prepass_next;
        break;
      case 2:
        {
          if (mem[(q + 3)].cint > maxh) {
            maxh = mem[(q + 3)].cint;
          }
          if (mem[(q + 2)].cint > maxd) {
            maxd = mem[(q + 2)].cint;
          }
          goto prepass_next;
        }
        break;
      case 10:
        {
          if (mem[q].hh.b1 == 99) {
            {
              x = mem[(q + 1)].hh.lh;
              y = mathglue(x, curmu);
              deleteglueref(x);
              mem[(q + 1)].hh.lh = y;
              mem[q].hh.b1 = 0;
            }
          } else {
            if ((cursize != 0) && (mem[q].hh.b1 == 98)) {
              {
                p = mem[q].hh.rh;
                if (p != 0) {
                  if ((mem[p].hh.b0 == 10) || (mem[p].hh.b0 == 11)) {
                    {
                      mem[q].hh.rh = mem[p].hh.rh;
                      mem[p].hh.rh = 0;
                      flushnodelist(p);
                    }
                  }
                }
              }
            }
          }
          goto prepass_next;
        }
        break;
      case 11:
        {
          mathkern(q, curmu);
          goto prepass_next;
        }
        break;
      default:
        confusion(889);
        break;
      }
      switch (mem[(q + 1)].hh.rh) {
      case 1:
      case 4:
        {
          fetch(q + 1);
          if (curi.b0 > 0) {
            {
              delta = fontinfo[(italicbase[curf] + ((curi.b2 - 0) / 4))].cint;
              p = newcharacter(curf, (curc - 0));
              if ((mem[(q + 1)].hh.rh == 4) && (fontinfo[(2 + parambase[curf])].cint != 0)) {
                delta = 0;
              }
              if ((mem[(q + 3)].hh.rh == 0) && (delta != 0)) {
                {
                  mem[p].hh.rh = newkern(delta);
                  delta = 0;
                }
              }
            }
          } else {
            p = 0;
          }
        }
        break;
      case 0:
        p = 0;
        break;
      case 2:
        p = mem[(q + 1)].hh.lh;
        break;
      case 3:
        {
          curmlist = mem[(q + 1)].hh.lh;
          savestyle = curstyle;
          mlistpenalties = 0;
          mlisttohlist();
          curstyle = savestyle;
          {
            if (curstyle < 4) {
              cursize = 0;
            } else {
              cursize = (16 * ((curstyle - 2) / 2));
            }
            curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
          }
          p = hpack(mem[hold_head].hh.rh, 0, 1);
        }
        break;
      default:
        confusion(890);
        break;
      }
      mem[(q + 1)].cint = p;
      if ((mem[(q + 3)].hh.rh == 0) && (mem[(q + 2)].hh.rh == 0)) {
        goto pack_noad;
      }
      makescripts(q, delta);
      pack_noad:
      z = hpack(mem[(q + 1)].cint, 0, 1);
      if (mem[(z + 3)].cint > maxh) {
        maxh = mem[(z + 3)].cint;
      }
      if (mem[(z + 2)].cint > maxd) {
        maxd = mem[(z + 2)].cint;
      }
      freenode(z, 7);
      prepass_advance:
      r = q;
      rtype = mem[r].hh.b0;
      prepass_next:
      q = mem[q].hh.rh;
    }
  }
  if (rtype == 18) {
    mem[r].hh.b0 = 16;
  }
  p = 29997;
  mem[p].hh.rh = 0;
  q = mlist;
  rtype = 0;
  curstyle = style;
  {
    if (curstyle < 4) {
      cursize = 0;
    } else {
      cursize = (16 * ((curstyle - 2) / 2));
    }
    curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
  }
  while (q != 0) {
    {
      t = 16;
      s = 4;
      pen = 10000;
      switch (mem[q].hh.b0) {
      case 17:
      case 20:
      case 21:
      case 22:
      case 23:
        t = mem[q].hh.b0;
        break;
      case 18:
        {
          t = 18;
          pen = eqtb[bin_op_penalty_code].cint;
        }
        break;
      case 19:
        {
          t = 19;
          pen = eqtb[rel_penalty_code].cint;
        }
        break;
      case 16:
      case 29:
      case 27:
      case 26:
        ;
        break;
      case 24:
        s = 5;
        break;
      case 28:
        s = 5;
        break;
      case 25:
        s = 6;
        break;
      case 30:
      case 31:
        t = makeleftright(q, style, maxd, maxh);
        break;
      case 14:
        {
          curstyle = mem[q].hh.b1;
          s = 3;
          {
            if (curstyle < 4) {
              cursize = 0;
            } else {
              cursize = (16 * ((curstyle - 2) / 2));
            }
            curmu = xovern(fontinfo[(6 + parambase[eqtb[(3937 + cursize)].hh.rh])].cint, 18);
          }
          goto discard_noad;
        }
        break;
      case 8:
      case 12:
      case 2:
      case 7:
      case 5:
      case 3:
      case 4:
      case 10:
      case 11:
        {
          mem[p].hh.rh = q;
          p = q;
          q = mem[q].hh.rh;
          mem[p].hh.rh = 0;
          goto continue_output;
        }
        break;
      default:
        confusion(891);
        break;
      }
      if (rtype > 0) {
        {
          switch (strpool[(((rtype * 8) + t) + magicoffset)]) {
          case 48:
            x = 0;
            break;
          case 49:
            if (curstyle < 4) {
              x = 15;
            } else {
              x = 0;
            }
            break;
          case 50:
            x = 15;
            break;
          case 51:
            if (curstyle < 4) {
              x = 16;
            } else {
              x = 0;
            }
            break;
          case 52:
            if (curstyle < 4) {
              x = 17;
            } else {
              x = 0;
            }
            break;
          default:
            confusion(893);
            break;
          }
          if (x != 0) {
            {
              y = mathglue(eqtb[glue_base + x].hh.rh, curmu);
              z = newglue(y);
              mem[y].hh.rh = 0;
              mem[p].hh.rh = z;
              p = z;
              mem[z].hh.b1 = (x + 1);
            }
          }
        }
      }
      if (mem[(q + 1)].cint != 0) {
        {
          mem[p].hh.rh = mem[(q + 1)].cint;
          do {
            p = mem[p].hh.rh;
          } while (!(mem[p].hh.rh == 0));
        }
      }
      if (penalties) {
        if (mem[q].hh.rh != 0) {
          if (pen < 10000) {
            {
              rtype = mem[mem[q].hh.rh].hh.b0;
              if (rtype != 12) {
                if (rtype != 19) {
                  {
                    z = newpenalty(pen);
                    mem[p].hh.rh = z;
                    p = z;
                  }
                }
              }
            }
          }
        }
      }
      rtype = t;
      discard_noad:
      r = q;
      q = mem[q].hh.rh;
      freenode(r, s);
      continue_output:
      ;
    }
  }
}
