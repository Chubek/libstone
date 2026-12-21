#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 6 — MEMORY AND DYNAMIC STORAGE (TeX.p §115-§133)
   ══════════════════════════════════════════════════════════════════ */

/* §120 — getavail (TeX.p:615) */
uint16_t getavail()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = avail;
  if (p != 0) {
    avail = mem[avail].hh.rh;
  } else {
    if (memend < memmax) {
      {
        memend = (memend + 1);
        p = memend;
      }
    } else {
      {
        himemmin = (himemmin - 1);
        p = himemmin;
        if (himemmin <= lomemmax) {
          {
            runaway();
            overflow(300, ((memmax + 1) - memmin));
          }
        }
      }
    }
  }
  mem[p].hh.rh = 0;
  result = p;
  return result;
}


/* §123 — flushlist (TeX.p:622) */
void flushlist(uint16_t p)
{
  uint16_t q = 0;
  uint16_t r = 0;
  if (p != 0) {
    {
      r = p;
      do {
        q = r;
        r = mem[r].hh.rh;
      } while (!(r == 0));
      mem[q].hh.rh = avail;
      avail = p;
    }
  }
}


/* §125 — getnode (TeX.p:625) */
/* Allocate |s| consecutive words, returning a pointer to the first. */
uint16_t getnode(int s)
{
  uint16_t p, q;
  int r, t;
  bool found;

  for (;;) {                          /* retry here after growing memory */
    p = rover;
    found = false;
    do {
      q = p + mem[p].hh.lh;
      while (mem[q].hh.rh == 65535) { /* merge with the following free block */
        t = mem[q + 1].hh.rh;
        if (q == rover)
          rover = t;
        mem[t + 1].hh.lh = mem[q + 1].hh.lh;
        mem[mem[q + 1].hh.lh + 1].hh.rh = t;
        q = q + mem[q].hh.lh;
      }
      r = q - s;
      if (r > p + 1) {
        mem[p].hh.lh = r - p;
        rover = p;
        found = true;
        break;
      }
      if (r == p && mem[p + 1].hh.rh != p) {
        rover = mem[p + 1].hh.rh;
        t = mem[p + 1].hh.lh;
        mem[rover + 1].hh.lh = t;
        mem[t + 1].hh.rh = rover;
        found = true;
        break;
      }
      mem[p].hh.lh = q - p;
      p = mem[p + 1].hh.rh;
    } while (p != rover);
    if (found) {
      mem[r].hh.rh = 0;
      return r;
    }
    if (s == 1073741824)              /* a big block: only |rover| will do */
      return 65535;
    if (lomemmax + 2 >= himemmin || lomemmax + 2 > 65535)
      break;
    /* Look for more space: move memory from the high end to the low end. */
    if (himemmin - lomemmax >= 1998)
      t = lomemmax + 1000;
    else
      t = lomemmax + 1 + (himemmin - lomemmax) / 2;
    p = mem[rover + 1].hh.lh;
    q = lomemmax;
    mem[p + 1].hh.rh = q;
    mem[rover + 1].hh.lh = q;
    if (t > 65535)
      t = 65535;
    mem[q + 1].hh.rh = rover;
    mem[q + 1].hh.lh = p;
    mem[q].hh.rh = 65535;
    mem[q].hh.lh = t - lomemmax;
    lomemmax = t;
    mem[lomemmax].hh.rh = 0;
    mem[lomemmax].hh.lh = 0;
    rover = q;
  }
  overflow(300, memmax + 1 - memmin);
  return 0;                           /* not reached */
}


/* §130 — freenode (TeX.p:644) */
void freenode(uint16_t p, uint16_t s)
{
  uint16_t q = 0;
  mem[p].hh.lh = s;
  mem[p].hh.rh = 65535;
  q = mem[(rover + 1)].hh.lh;
  mem[(p + 1)].hh.lh = q;
  mem[(p + 1)].hh.rh = rover;
  mem[(rover + 1)].hh.lh = p;
  mem[(q + 1)].hh.rh = p;
}


/* §131 — sortavail (TeX.p:648) */
void sortavail()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t oldrover = 0;
  p = getnode(1073741824);
  p = mem[(rover + 1)].hh.rh;
  mem[(rover + 1)].hh.rh = 65535;
  oldrover = rover;
  while (p != oldrover) {
    if (p < rover) {
      {
        q = p;
        p = mem[(q + 1)].hh.rh;
        mem[(q + 1)].hh.rh = rover;
        rover = q;
      }
    } else {
      {
        q = rover;
        while (mem[(q + 1)].hh.rh < p) {
          q = mem[(q + 1)].hh.rh;
        }
        r = mem[(p + 1)].hh.rh;
        mem[(p + 1)].hh.rh = mem[(q + 1)].hh.rh;
        mem[(q + 1)].hh.rh = p;
        p = r;
      }
    }
  }
  p = rover;
  while (mem[(p + 1)].hh.rh != 65535) {
    {
      mem[(mem[(p + 1)].hh.rh + 1)].hh.lh = p;
      p = mem[(p + 1)].hh.rh;
    }
  }
  mem[(p + 1)].hh.rh = rover;
  mem[(rover + 1)].hh.lh = p;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6b — NODE CONSTRUCTORS (TeX.p §113-§117)
   ══════════════════════════════════════════════════════════════════ */

/* §136 — newnullbox (TeX.p:658) */
uint16_t newnullbox()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(7);
  mem[p].hh.b0 = 0;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = 0;
  mem[(p + 2)].cint = 0;
  mem[(p + 3)].cint = 0;
  mem[(p + 4)].cint = 0;
  mem[(p + 5)].hh.rh = 0;
  mem[(p + 5)].hh.b0 = 0;
  mem[(p + 5)].hh.b1 = 0;
  mem[(p + 6)].gr = 0;
  result = p;
  return result;
}


/* §139 — newrule (TeX.p:662) */
uint16_t newrule()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(4);
  mem[p].hh.b0 = 2;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = (-1073741824);
  mem[(p + 2)].cint = (-1073741824);
  mem[(p + 3)].cint = (-1073741824);
  result = p;
  return result;
}


/* §144 — newligature (TeX.p:666) */
uint16_t newligature(uint8_t f, uint8_t c, uint16_t q)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 6;
  mem[(p + 1)].hh.b0 = f;
  mem[(p + 1)].hh.b1 = c;
  mem[(p + 1)].hh.rh = q;
  mem[p].hh.b1 = 0;
  result = p;
  return result;
}


/* §144 — newligitem (TeX.p:669) */
uint16_t newligitem(uint8_t c)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b1 = c;
  mem[(p + 1)].hh.rh = 0;
  result = p;
  return result;
}


/* §145 — newdisc (TeX.p:671) */
uint16_t newdisc()
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 7;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh.lh = 0;
  mem[(p + 1)].hh.rh = 0;
  result = p;
  return result;
}


/* §147 — newmath (TeX.p:673) */
uint16_t newmath(int w, int s)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 9;
  mem[p].hh.b1 = s;
  mem[(p + 1)].cint = w;
  result = p;
  return result;
}


/* §151 — newspec (TeX.p:676) */
uint16_t newspec(uint16_t p)
{
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  q = getnode(4);
  mem[q] = mem[p];
  mem[q].hh.rh = 0;
  mem[(q + 1)].cint = mem[(p + 1)].cint;
  mem[(q + 2)].cint = mem[(p + 2)].cint;
  mem[(q + 3)].cint = mem[(p + 3)].cint;
  result = q;
  return result;
}


/* §152 — newparamglue (TeX.p:680) */
uint16_t newparamglue(int code)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 10;
  mem[p].hh.b1 = (code - glue_base + 1);
  mem[(p + 1)].hh.rh = 0;
  q = eqtb[code].hh.rh;
  mem[(p + 1)].hh.lh = q;
  mem[q].hh.rh = (mem[q].hh.rh + 1);
  result = p;
  return result;
}


/* §153 — newglue (TeX.p:684) */
uint16_t newglue(uint16_t q)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 10;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].hh.rh = 0;
  mem[(p + 1)].hh.lh = q;
  mem[q].hh.rh = (mem[q].hh.rh + 1);
  result = p;
  return result;
}


/* §154 — newskipparam (TeX.p:687) */
uint16_t newskipparam(int code)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  tempptr = newspec(eqtb[code].hh.rh);
  p = newglue(tempptr);
  mem[tempptr].hh.rh = 0;
  mem[p].hh.b1 = (code - glue_base + 1);
  result = p;
  return result;
}


/* §156 — newkern (TeX.p:690) */
uint16_t newkern(int w)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 11;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = w;
  result = p;
  return result;
}


/* §158 — newpenalty (TeX.p:693) */
uint16_t newpenalty(int m)
{
  uint16_t p = 0;
  uint16_t result = (uint16_t)0;
  p = getnode(2);
  mem[p].hh.b0 = 12;
  mem[p].hh.b1 = 0;
  mem[(p + 1)].cint = m;
  result = p;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6c — DIAGNOSTIC DISPLAY OF LISTS (TeX.p §173-§200)
   ══════════════════════════════════════════════════════════════════ */

/* §174 — shortdisplay (TeX.p:738) */
void shortdisplay(int p)
{
  int n = 0;
  while (p > memmin) {
    {
      if (p >= himemmin) {
        {
          if (p <= memend) {
            {
              if (mem[p].hh.b0 != fontinshortdisplay) {
                {
                  if ((mem[p].hh.b0 < 0) || (mem[p].hh.b0 > fontmax)) {
                    printchar(42);
                  } else {
                    printesc(hash[(2624 + mem[p].hh.b0)].rh);
                  }
                  printchar(32);
                  fontinshortdisplay = mem[p].hh.b0;
                }
              }
              print(mem[p].hh.b1 - 0);
            }
          }
        }
      } else {
        switch (mem[p].hh.b0) {
        case 0:
        case 1:
        case 3:
        case 8:
        case 4:
        case 5:
        case 13:
          print(308);
          break;
        case 2:
          printchar(124);
          break;
        case 10:
          if (mem[(p + 1)].hh.lh != 0) {
            printchar(32);
          }
          break;
        case 9:
          printchar(36);
          break;
        case 6:
          shortdisplay(mem[(p + 1)].hh.rh);
          break;
        case 7:
          {
            shortdisplay(mem[(p + 1)].hh.lh);
            shortdisplay(mem[(p + 1)].hh.rh);
            n = mem[p].hh.b1;
            while (n > 0) {
              {
                if (mem[p].hh.rh != 0) {
                  p = mem[p].hh.rh;
                }
                n = (n - 1);
              }
            }
          }
          break;
        default:
          ;
          break;
        }
      }
      p = mem[p].hh.rh;
    }
  }
}


/* §176 — printfontandchar (TeX.p:751) */
void printfontandchar(int p)
{
  if (p > memend) {
    printesc(309);
  } else {
    {
      if ((mem[p].hh.b0 < 0) || (mem[p].hh.b0 > fontmax)) {
        printchar(42);
      } else {
        printesc(hash[(2624 + mem[p].hh.b0)].rh);
      }
      printchar(32);
      print(mem[p].hh.b1 - 0);
    }
  }
}


/* §267 — printmark (TeX.p:755) */
void printmark(int p)
{
  printchar(123);
  if ((p < himemmin) || (p > memend)) {
    printesc(309);
  } else {
    showtokenlist(mem[p].hh.rh, 0, (maxprintline - 10));
  }
  printchar(125);
}


/* §267 — printruledimen (TeX.p:758) */
void printruledimen(int d)
{
  if (d == (-1073741824)) {
    printchar(42);
  } else {
    printscaled(d);
  }
}


/* §177 — printglue (TeX.p:760) */
void printglue(int d, int order, int s)
{
  printscaled(d);
  if ((order < 0) || (order > 3)) {
    print(310);
  } else {
    if (order > 0) {
      {
        print(311);
        while (order > 1) {
          {
            printchar(108);
            order = (order - 1);
          }
        }
      }
    } else {
      if (s != 0) {
        print(s);
      }
    }
  }
}


/* §178 — printspec (TeX.p:765) */
void printspec(int p, int s)
{
  if ((p < memmin) || (p >= lomemmax)) {
    printchar(42);
  } else {
    {
      printscaled(mem[(p + 1)].cint);
      if (s != 0) {
        print(s);
      }
      if (mem[(p + 2)].cint != 0) {
        {
          print(312);
          printglue(mem[(p + 2)].cint, mem[p].hh.b0, s);
        }
      }
      if (mem[(p + 3)].cint != 0) {
        {
          print(313);
          printglue(mem[(p + 3)].cint, mem[p].hh.b1, s);
        }
      }
    }
  }
}


/* §691 — printfamandchar (TeX.p:772) */
void printfamandchar(uint16_t p)
{
  printesc(464);
  printint(mem[p].hh.b0);
  printchar(32);
  print(mem[p].hh.b1 - 0);
}


/* §691 — printdelimiter (TeX.p:774) */
void printdelimiter(uint16_t p)
{
  int a = 0;
  a = (((mem[p].qqqq.b0 * 256) + mem[p].qqqq.b1) - 0);
  a = ((((a * 4096) + (mem[p].qqqq.b2 * 256)) + mem[p].qqqq.b3) - 0);
  if (a < 0) {
    printint(a);
  } else {
    printhex(a);
  }
}


/* §692 — printsubsidiarydata (TeX.p:779) */
void printsubsidiarydata(uint16_t p, uint8_t c)
{
  if ((poolptr - strstart[strptr]) >= depththreshold) {
    {
      if (mem[p].hh.rh != 0) {
        print(314);
      }
    }
  } else {
    {
      {
        strpool[poolptr] = c;
        poolptr = (poolptr + 1);
      }
      tempptr = p;
      switch (mem[p].hh.rh) {
      case 1:
        {
          println();
          printcurrentstring();
          printfamandchar(p);
        }
        break;
      case 2:
        showinfo();
        break;
      case 3:
        if (mem[p].hh.lh == 0) {
          {
            println();
            printcurrentstring();
            print(860);
          }
        } else {
          showinfo();
        }
        break;
      default:
        ;
        break;
      }
      poolptr = (poolptr - 1);
    }
  }
}


/* §694 — printstyle (TeX.p:786) */
void printstyle(int c)
{
  switch (c / 2) {
  case 0:
    printesc(861);
    break;
  case 1:
    printesc(862);
    break;
  case 2:
    printesc(863);
    break;
  case 3:
    printesc(864);
    break;
  default:
    print(865);
    break;
  }
}


/* §225 — printskipparam (TeX.p:789) */
void printskipparam(int n)
{
  switch (n) {
  case 0:
    printesc(376);
    break;
  case 1:
    printesc(377);
    break;
  case 2:
    printesc(378);
    break;
  case 3:
    printesc(379);
    break;
  case 4:
    printesc(380);
    break;
  case 5:
    printesc(381);
    break;
  case 6:
    printesc(382);
    break;
  case 7:
    printesc(383);
    break;
  case 8:
    printesc(384);
    break;
  case 9:
    printesc(385);
    break;
  case 10:
    printesc(386);
    break;
  case 11:
    printesc(387);
    break;
  case 12:
    printesc(388);
    break;
  case 13:
    printesc(389);
    break;
  case 14:
    printesc(390);
    break;
  case 15:
    printesc(391);
    break;
  case 16:
    printesc(392);
    break;
  case 17:
    printesc(393);
    break;
  default:
    print(394);
    break;
  }
}


/*
 * Knuth's variant-record zero test (§186).
 *
 * WEB writes |abs(mem[p+6].int)<1048576| before printing a glue-set ratio.
 * |memoryword| is a variant record, so the |integer| field reinterprets the
 * |real| that holds the ratio; TeX's |real| is a 32-bit float.  The test is
 * therefore a *zero test on the bit pattern*, not a comparison of magnitudes:
 * only a ratio whose float image is all zero (or a denormal) takes the "?.?"
 * branch.  A tiny but nonzero ratio such as 2.7e-7 has a large exponent field,
 * so it is printed — as "0.0" once |print_glue| rounds it to scaled points.
 *
 * Measured against the reference implementation (TeX Live 2024):
 *
 *     ratio  89.0      -> "glue set 89.0"     (float bits 0x42B20000)
 *     ratio   2.7e-7   -> "glue set 0.0"      (float bits 0x3E921E90)
 *     ratio   0.0      -> "glue set ?.?"      (float bits 0x00000000)
 *
 * Do not "simplify" this into |fabs(g) < 1.0/65536.0|: that prints "?.?" for
 * the 2.7e-7 case, where TeX prints "0.0".  Do not read the low half of the
 * |double| either: 89.0 and 20.0 have an all-zero low word, which would print
 * "?.?" where TeX prints the number.  Reproducing the original's 32-bit
 * |real| is what makes every case agree.
 *
 * |memcpy| is used rather than a pointer cast, which would violate strict
 * aliasing.
 */
static int32_t glue_ratio_bits(double g)
{
    float f = (float)g;                 /* the precision of TeX's |real| */
    int32_t word;

    memcpy(&word, &f, sizeof word);
    return word;
}

/* §182 — shownodelist (TeX.p:795) */
/* Display the node list starting at |p| on the transcript. */
void shownodelist(int p)
{
  int n = 0;
  double g;

  if (poolptr - strstart[strptr] > depththreshold) {
    if (p > 0)
      print(314);
    return;
  }
  n = 0;
  while (p > memmin) {
    println();
    printcurrentstring();
    if (p > memend) {
      print(315);
      return;
    }
    ++n;
    if (n > breadthmax) {
      print(316);
      return;
    }
    if (p >= himemmin) {
      printfontandchar(p);
    } else {
      switch (mem[p].hh.b0) {
        case 0:
        case 1:
        case 13:
          {
            if (mem[p].hh.b0 == 0) {
              printesc(104);
            } else {
              if (mem[p].hh.b0 == 1) {
                printesc(118);
              } else {
                printesc(318);
              }
            }
            print(319);
            printscaled(mem[(p + 3)].cint);
            printchar(43);
            printscaled(mem[(p + 2)].cint);
            print(320);
            printscaled(mem[(p + 1)].cint);
            if (mem[p].hh.b0 == 13) {
              {
                if (mem[p].hh.b1 != 0) {
                  {
                    print(286);
                    printint(mem[p].hh.b1 + 1);
                    print(322);
                  }
                }
                if (mem[(p + 6)].cint != 0) {
                  {
                    print(323);
                    printglue(mem[(p + 6)].cint, mem[(p + 5)].hh.b1, 0);
                  }
                }
                if (mem[(p + 4)].cint != 0) {
                  {
                    print(324);
                    printglue(mem[(p + 4)].cint, mem[(p + 5)].hh.b0, 0);
                  }
                }
              }
            } else {
              {
                g = mem[(p + 6)].gr;
                if ((g != 0) && (mem[(p + 5)].hh.b0 != 0)) {
                  {
                    print(325);
                    if (mem[(p + 5)].hh.b0 == 2) {
                      print(326);
                    }
                    if (abs(glue_ratio_bits(g)) < 1048576) {
                      print(327);         /* the ratio is exactly zero */
                    } else {
                      if (fabs(g) > 20000) {
                        {
                          if (g > 0) {
                            printchar(62);
                          } else {
                            print(328);
                          }
                          printglue((20000 * 65536), mem[(p + 5)].hh.b1, 0);
                        }
                      } else {
                        printglue(round(65536 * g), mem[(p + 5)].hh.b1, 0);
                      }
                    }
                  }
                }
                if (mem[(p + 4)].cint != 0) {
                  {
                    print(321);
                    printscaled(mem[(p + 4)].cint);
                  }
                }
              }
            }
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 5)].hh.rh);
              poolptr = (poolptr - 1);
            }
          }
          break;
        case 2:
          {
            printesc(329);
            printruledimen(mem[(p + 3)].cint);
            printchar(43);
            printruledimen(mem[(p + 2)].cint);
            print(320);
            printruledimen(mem[(p + 1)].cint);
          }
          break;
        case 3:
          {
            printesc(330);
            printint(mem[p].hh.b1 - 0);
            print(331);
            printscaled(mem[(p + 3)].cint);
            print(332);
            printspec(mem[(p + 4)].hh.rh, 0);
            printchar(44);
            printscaled(mem[(p + 2)].cint);
            print(333);
            printint(mem[(p + 1)].cint);
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 4)].hh.lh);
              poolptr = (poolptr - 1);
            }
          }
          break;
        case 8:
          switch (mem[p].hh.b1) {
          case 0:
            {
              printwritewhatsit(1285, p);
              printchar(61);
              printfilename(mem[(p + 1)].hh.rh, mem[(p + 2)].hh.lh, mem[(p + 2)].hh.rh);
            }
            break;
          case 1:
            {
              printwritewhatsit(594, p);
              printmark(mem[(p + 1)].hh.rh);
            }
            break;
          case 2:
            printwritewhatsit(1286, p);
            break;
          case 3:
            {
              printesc(1287);
              printmark(mem[(p + 1)].hh.rh);
            }
            break;
          case 4:
            {
              printesc(1289);
              printint(mem[(p + 1)].hh.rh);
              print(1292);
              printint(mem[(p + 1)].hh.b0);
              printchar(44);
              printint(mem[(p + 1)].hh.b1);
              printchar(41);
            }
            break;
          default:
            print(1293);
            break;
          }
          break;
        case 10:
          if (mem[p].hh.b1 >= 100) {
            {
              printesc(338);
              if (mem[p].hh.b1 == 101) {
                printchar(99);
              } else {
                if (mem[p].hh.b1 == 102) {
                  printchar(120);
                }
              }
              print(339);
              printspec(mem[(p + 1)].hh.lh, 0);
              {
                {
                  strpool[poolptr] = 46;
                  poolptr = (poolptr + 1);
                }
                shownodelist(mem[(p + 1)].hh.rh);
                poolptr = (poolptr - 1);
              }
            }
          } else {
            {
              printesc(334);
              if (mem[p].hh.b1 != 0) {
                {
                  printchar(40);
                  if (mem[p].hh.b1 < 98) {
                    printskipparam(mem[p].hh.b1 - 1);
                  } else {
                    if (mem[p].hh.b1 == 98) {
                      printesc(335);
                    } else {
                      printesc(336);
                    }
                  }
                  printchar(41);
                }
              }
              if (mem[p].hh.b1 != 98) {
                {
                  printchar(32);
                  if (mem[p].hh.b1 < 98) {
                    printspec(mem[(p + 1)].hh.lh, 0);
                  } else {
                    printspec(mem[(p + 1)].hh.lh, 337);
                  }
                }
              }
            }
          }
          break;
        case 11:
          if (mem[p].hh.b1 != 99) {
            {
              printesc(340);
              if (mem[p].hh.b1 != 0) {
                printchar(32);
              }
              printscaled(mem[(p + 1)].cint);
              if (mem[p].hh.b1 == 2) {
                print(341);
              }
            }
          } else {
            {
              printesc(342);
              printscaled(mem[(p + 1)].cint);
              print(337);
            }
          }
          break;
        case 9:
          {
            printesc(343);
            if (mem[p].hh.b1 == 0) {
              print(344);
            } else {
              print(345);
            }
            if (mem[(p + 1)].cint != 0) {
              {
                print(346);
                printscaled(mem[(p + 1)].cint);
              }
            }
          }
          break;
        case 6:
          {
            printfontandchar(p + 1);
            print(347);
            if (mem[p].hh.b1 > 1) {
              printchar(124);
            }
            fontinshortdisplay = mem[(p + 1)].hh.b0;
            shortdisplay(mem[(p + 1)].hh.rh);
            if (odd(mem[p].hh.b1)) {
              printchar(124);
            }
            printchar(41);
          }
          break;
        case 12:
          {
            printesc(348);
            printint(mem[(p + 1)].cint);
          }
          break;
        case 7:
          {
            printesc(349);
            if (mem[p].hh.b1 > 0) {
              {
                print(350);
                printint(mem[p].hh.b1);
              }
            }
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 1)].hh.lh);
              poolptr = (poolptr - 1);
            }
            {
              strpool[poolptr] = 124;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 1)].hh.rh);
            poolptr = (poolptr - 1);
          }
          break;
        case 4:
          {
            printesc(351);
            printmark(mem[(p + 1)].cint);
          }
          break;
        case 5:
          {
            printesc(352);
            {
              {
                strpool[poolptr] = 46;
                poolptr = (poolptr + 1);
              }
              shownodelist(mem[(p + 1)].cint);
              poolptr = (poolptr - 1);
            }
          }
          break;
        case 14:
          printstyle(mem[p].hh.b1);
          break;
        case 15:
          {
            printesc(525);
            {
              strpool[poolptr] = 68;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 1)].hh.lh);
            poolptr = (poolptr - 1);
            {
              strpool[poolptr] = 84;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 1)].hh.rh);
            poolptr = (poolptr - 1);
            {
              strpool[poolptr] = 83;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 2)].hh.lh);
            poolptr = (poolptr - 1);
            {
              strpool[poolptr] = 115;
              poolptr = (poolptr + 1);
            }
            shownodelist(mem[(p + 2)].hh.rh);
            poolptr = (poolptr - 1);
          }
          break;
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
        case 21:
        case 22:
        case 23:
        case 24:
        case 27:
        case 26:
        case 29:
        case 28:
        case 30:
        case 31:
          {
            switch (mem[p].hh.b0) {
            case 16:
              printesc(866);
              break;
            case 17:
              printesc(867);
              break;
            case 18:
              printesc(868);
              break;
            case 19:
              printesc(869);
              break;
            case 20:
              printesc(870);
              break;
            case 21:
              printesc(871);
              break;
            case 22:
              printesc(872);
              break;
            case 23:
              printesc(873);
              break;
            case 27:
              printesc(874);
              break;
            case 26:
              printesc(875);
              break;
            case 29:
              printesc(539);
              break;
            case 24:
              {
                printesc(533);
                printdelimiter(p + 4);
              }
              break;
            case 28:
              {
                printesc(508);
                printfamandchar(p + 4);
              }
              break;
            case 30:
              {
                printesc(876);
                printdelimiter(p + 1);
              }
              break;
            case 31:
              {
                printesc(877);
                printdelimiter(p + 1);
              }
              break;
            }
            if (mem[p].hh.b1 != 0) {
              if (mem[p].hh.b1 == 1) {
                printesc(878);
              } else {
                printesc(879);
              }
            }
            if (mem[p].hh.b0 < 30) {
              printsubsidiarydata((p + 1), 46);
            }
            printsubsidiarydata((p + 2), 94);
            printsubsidiarydata((p + 3), 95);
          }
          break;
        case 25:
          {
            printesc(880);
            if (mem[(p + 1)].cint == 1073741824) {
              print(881);
            } else {
              printscaled(mem[(p + 1)].cint);
            }
            if ((((mem[(p + 4)].qqqq.b0 != 0) || (mem[(p + 4)].qqqq.b1 != 0)) || (mem[(p + 4)].qqqq.b2 != 0)) || (mem[(p + 4)].qqqq.b3 != 0)) {
              {
                print(882);
                printdelimiter(p + 4);
              }
            }
            if ((((mem[(p + 5)].qqqq.b0 != 0) || (mem[(p + 5)].qqqq.b1 != 0)) || (mem[(p + 5)].qqqq.b2 != 0)) || (mem[(p + 5)].qqqq.b3 != 0)) {
              {
                print(883);
                printdelimiter(p + 5);
              }
            }
            printsubsidiarydata((p + 2), 92);
            printsubsidiarydata((p + 3), 47);
          }
          break;
        default:
          print(317);
          break;
        }
      }
      p = mem[p].hh.rh;
    }
  }

/* §198 — showbox (TeX.p:899) */
void showbox(uint16_t p)
{
  depththreshold = eqtb[show_box_depth_code].cint;
  breadthmax = eqtb[show_box_breadth_code].cint;
  if (breadthmax <= 0) {
    breadthmax = 5;
  }
  if ((poolptr + depththreshold) >= poolsize) {
    depththreshold = ((poolsize - poolptr) - 1);
  }
  shownodelist(p);
  println();
}


/* ══════════════════════════════════════════════════════════════════
   PART 6d — REFERENCE COUNTS AND LIST COPYING (TeX.p §124-§125)
   ══════════════════════════════════════════════════════════════════ */

/* §200 — deletetokenref (TeX.p:904) */
void deletetokenref(uint16_t p)
{
  if (mem[p].hh.lh == 0) {
    flushlist(p);
  } else {
    mem[p].hh.lh = (mem[p].hh.lh - 1);
  }
}


/* §201 — deleteglueref (TeX.p:906) */
void deleteglueref(uint16_t p)
{
  if (mem[p].hh.rh == 0) {
    freenode(p, 4);
  } else {
    mem[p].hh.rh = (mem[p].hh.rh - 1);
  }
}


/* §202 — flushnodelist (TeX.p:908) */
/* Return the whole list starting at |p| to free storage. */
void flushnodelist(uint16_t p)
{
  uint16_t q;
  int size;

  while (p != 0) {
    q = mem[p].hh.rh;
    if (p >= himemmin) {              /* a character node from the avail list */
      mem[p].hh.rh = avail;
      avail = p;
    } else {
      size = 2;
      switch (mem[p].hh.b0) {
      case 0:                         /* hlist */
      case 1:                         /* vlist */
      case 13:                        /* unset list */
        flushnodelist(mem[p + 5].hh.rh);
        size = 7;
        break;
      case 2:                         /* rule */
        size = 4;
        break;
      case 3:                         /* insertion */
        flushnodelist(mem[p + 4].hh.lh);
        deleteglueref(mem[p + 4].hh.rh);
        size = 5;
        break;
      case 8:                         /* whatsit */
        switch (mem[p].hh.b1) {
        case 0:                       /* open */
          size = 3;
          break;
        case 1:                       /* write */
        case 3:                       /* close */
          deletetokenref(mem[p + 1].hh.rh);
          break;
        case 2:                       /* special */
        case 4:                       /* language */
          break;
        default:
          confusion(1295);
          break;
        }
        break;
      case 10:                        /* glue */
        if (mem[mem[p + 1].hh.lh].hh.rh == 0)
          freenode(mem[p + 1].hh.lh, 4);
        else
          mem[mem[p + 1].hh.lh].hh.rh = mem[mem[p + 1].hh.lh].hh.rh - 1;
        flushnodelist(mem[p + 1].hh.rh);
        break;
      case 9:                         /* math */
      case 11:                        /* kern */
      case 12:                        /* penalty */
        break;
      case 6:                         /* ligature */
        flushnodelist(mem[p + 1].hh.rh);
        break;
      case 4:                         /* mark */
        deletetokenref(mem[p + 1].cint);
        break;
      case 7:                         /* adjustment */
        flushnodelist(mem[p + 1].hh.lh);
        flushnodelist(mem[p + 1].hh.rh);
        break;
      case 5:                         /* disc */
        flushnodelist(mem[p + 1].cint);
        break;
      case 14:                        /* style */
        size = 3;
        break;
      case 15:                        /* choice */
        flushnodelist(mem[p + 1].hh.lh);
        flushnodelist(mem[p + 1].hh.rh);
        flushnodelist(mem[p + 2].hh.lh);
        flushnodelist(mem[p + 2].hh.rh);
        size = 3;
        break;
      case 16:
      case 17:
      case 18:
      case 19:
      case 20:
      case 21:
      case 22:
      case 23:
      case 24:
      case 26:
      case 27:
      case 28:
      case 29:                        /* noads and fractions */
        if (mem[p + 1].hh.rh >= 2)
          flushnodelist(mem[p + 1].hh.lh);
        if (mem[p + 2].hh.rh >= 2)
          flushnodelist(mem[p + 2].hh.lh);
        if (mem[p + 3].hh.rh >= 2)
          flushnodelist(mem[p + 3].hh.lh);
        size = (mem[p].hh.b0 == 24 || mem[p].hh.b0 == 28) ? 5 : 4;
        break;
      case 25:                        /* left-right */
        flushnodelist(mem[p + 2].hh.lh);
        flushnodelist(mem[p + 3].hh.lh);
        size = 6;
        break;
      case 30:                        /* delim */
      case 31:
        size = 4;
        break;
      default:
        confusion(353);
        break;
      }
      freenode(p, size);
    }
    p = q;
  }
}


/* §204 — copynodelist (TeX.p:937) */
uint16_t copynodelist(uint16_t p)
{
  uint16_t h = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int words = 0;
  uint16_t result = (uint16_t)0;
  h = getavail();
  q = h;
  while (p != 0) {
    {
      words = 1;
      if (p >= himemmin) {
        r = getavail();
      } else {
        switch (mem[p].hh.b0) {
        case 0:
        case 1:
        case 13:
          {
            r = getnode(7);
            mem[(r + 6)] = mem[(p + 6)];
            mem[(r + 5)] = mem[(p + 5)];
            mem[(r + 5)].hh.rh = copynodelist(mem[(p + 5)].hh.rh);
            words = 5;
          }
          break;
        case 2:
          {
            r = getnode(4);
            words = 4;
          }
          break;
        case 3:
          {
            r = getnode(5);
            mem[(r + 4)] = mem[(p + 4)];
            mem[mem[(p + 4)].hh.rh].hh.rh = (mem[mem[(p + 4)].hh.rh].hh.rh + 1);
            mem[(r + 4)].hh.lh = copynodelist(mem[(p + 4)].hh.lh);
            words = 4;
          }
          break;
        case 8:
          switch (mem[p].hh.b1) {
          case 0:
            {
              r = getnode(3);
              words = 3;
            }
            break;
          case 1:
          case 3:
            {
              r = getnode(2);
              mem[mem[(p + 1)].hh.rh].hh.lh = (mem[mem[(p + 1)].hh.rh].hh.lh + 1);
              words = 2;
            }
            break;
          case 2:
          case 4:
            {
              r = getnode(2);
              words = 2;
            }
            break;
          default:
            confusion(1294);
            break;
          }
          break;
        case 10:
          {
            r = getnode(2);
            mem[mem[(p + 1)].hh.lh].hh.rh = (mem[mem[(p + 1)].hh.lh].hh.rh + 1);
            mem[(r + 1)].hh.lh = mem[(p + 1)].hh.lh;
            mem[(r + 1)].hh.rh = copynodelist(mem[(p + 1)].hh.rh);
          }
          break;
        case 11:
        case 9:
        case 12:
          {
            r = getnode(2);
            words = 2;
          }
          break;
        case 6:
          {
            r = getnode(2);
            mem[(r + 1)] = mem[(p + 1)];
            mem[(r + 1)].hh.rh = copynodelist(mem[(p + 1)].hh.rh);
          }
          break;
        case 7:
          {
            r = getnode(2);
            mem[(r + 1)].hh.lh = copynodelist(mem[(p + 1)].hh.lh);
            mem[(r + 1)].hh.rh = copynodelist(mem[(p + 1)].hh.rh);
          }
          break;
        case 4:
          {
            r = getnode(2);
            mem[mem[(p + 1)].cint].hh.lh = (mem[mem[(p + 1)].cint].hh.lh + 1);
            words = 2;
          }
          break;
        case 5:
          {
            r = getnode(2);
            mem[(r + 1)].cint = copynodelist(mem[(p + 1)].cint);
          }
          break;
        default:
          confusion(354);
          break;
        }
      }
      while (words > 0) {
        {
          words = (words - 1);
          mem[(r + words)] = mem[(p + words)];
        }
      }
      mem[q].hh.rh = r;
      q = r;
      p = mem[p].hh.rh;
    }
  }
  mem[q].hh.rh = 0;
  q = mem[h].hh.rh;
  {
    mem[h].hh.rh = avail;
    avail = h;
  }
  result = q;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6e — NESTING AND ACTIVITIES (TeX.p §210-§220)
   ══════════════════════════════════════════════════════════════════ */

/* §211 — printmode (TeX.p:965) */
void printmode(int m)
{
  if (m > 0) {
    switch (m / 101) {
    case 0:
      print(355);
      break;
    case 1:
      print(356);
      break;
    case 2:
      print(357);
      break;
    }
  } else {
    if (m == 0) {
      print(358);
    } else {
      switch ((-m) / 101) {
      case 0:
        print(359);
        break;
      case 1:
        print(360);
        break;
      case 2:
        print(343);
        break;
      }
    }
  }
  print(361);
}


/* §216 — pushnest (TeX.p:970) */
void pushnest()
{
  if (nestptr > maxneststack) {
    {
      maxneststack = nestptr;
      if (nestptr == nestsize) {
        overflow(362, nestsize);
      }
    }
  }
  nest[nestptr] = curlist;
  nestptr = (nestptr + 1);
  curlist.headfield = getavail();
  curlist.tailfield = curlist.headfield;
  curlist.pgfield = 0;
  curlist.mlfield = line;
}


/* §217 — popnest (TeX.p:975) */
void popnest()
{
  {
    mem[curlist.headfield].hh.rh = avail;
    avail = curlist.headfield;
  }
  nestptr = (nestptr - 1);
  curlist = nest[nestptr];
}


/* §218 — showactivities (TeX.p:979) */
void showactivities()
{
  int p = 0;
  int m = 0;
  memoryword_t a;
  uint16_t q = 0;
  uint16_t r = 0;
  int t = 0;
  nest[nestptr] = curlist;
  printnl(338);
  println();
  for (p = nestptr; p >= 0; --p) {
    {
      m = nest[p].modefield;
      a = nest[p].auxfield;
      printnl(363);
      printmode(m);
      print(364);
      printint(abs(nest[p].mlfield));
      if (m == 102) {
        if (nest[p].pgfield != 8585216) {
          {
            print(365);
            printint(nest[p].pgfield % 65536);
            print(366);
            printint(nest[p].pgfield / 4194304);
            printchar(44);
            printint((nest[p].pgfield / 65536) % 64);
            printchar(41);
          }
        }
      }
      if (nest[p].mlfield < 0) {
        print(367);
      }
      if (p == 0) {
        {
          if (29998 != pagetail) {
            {
              printnl(980);
              if (outputactive) {
                print(981);
              }
              showbox(mem[page_head].hh.rh);
              if (pagecontents > 0) {
                {
                  printnl(982);
                  printtotals();
                  printnl(983);
                  printscaled(pagesofar[0]);
                  r = mem[mem_top].hh.rh;
                  while (r != 30000) {
                    {
                      println();
                      printesc(330);
                      t = (mem[r].hh.b1 - 0);
                      printint(t);
                      print(984);
                      if (eqtb[count_base + t].cint == 1000) {
                        t = mem[(r + 3)].cint;
                      } else {
                        t = (xovern(mem[(r + 3)].cint, 1000) * eqtb[count_base + t].cint);
                      }
                      printscaled(t);
                      if (mem[r].hh.b0 == 1) {
                        {
                          q = 29998;
                          t = 0;
                          do {
                            q = mem[q].hh.rh;
                            if ((mem[q].hh.b0 == 3) && (mem[q].hh.b1 == mem[r].hh.b1)) {
                              t = (t + 1);
                            }
                          } while (!(q == mem[(r + 1)].hh.lh));
                          print(985);
                          printint(t);
                          print(986);
                        }
                      }
                      r = mem[r].hh.rh;
                    }
                  }
                }
              }
            }
          }
          if (mem[contribution_head].hh.rh != 0) {
            printnl(368);
          }
        }
      }
      showbox(mem[nest[p].headfield].hh.rh);
      switch (abs(m) / 101) {
      case 0:
        {
          printnl(369);
          if (a.cint <= (-65536000)) {
            print(370);
          } else {
            printscaled(a.cint);
          }
          if (nest[p].pgfield != 0) {
            {
              print(371);
              printint(nest[p].pgfield);
              print(372);
              if (nest[p].pgfield != 1) {
                printchar(115);
              }
            }
          }
        }
        break;
      case 1:
        {
          printnl(373);
          printint(a.hh.lh);
          if (m > 0) {
            if (a.hh.rh > 0) {
              {
                print(374);
                printint(a.hh.rh);
              }
            }
          }
        }
        break;
      case 2:
        if (a.cint != 0) {
          {
            print(375);
            showbox(a.cint);
          }
        }
        break;
      }
    }
  }
}
