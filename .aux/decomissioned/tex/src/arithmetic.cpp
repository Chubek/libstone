#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 8 — ARITHMETIC (TeX.p §101-§107)
   ══════════════════════════════════════════════════════════════════ */

/* §100 — half (TeX.p:553) */
int half(int x)
{
  int result = (int)0;
  if (odd(x)) {
    result = ((x + 1) / 2);
  } else {
    result = (x / 2);
  }
  return result;
}


/* §102 — rounddecimals (TeX.p:555) */
int rounddecimals(int k)
{
  int a = 0;
  int result = (int)0;
  a = 0;
  while (k > 0) {
    {
      k = (k - 1);
      a = ((a + (dig[k] * 131072)) / 10);
    }
  }
  result = ((a + 1) / 2);
  return result;
}


/* §103 — printscaled (TeX.p:558) */
void printscaled(int s)
{
  int delta = 0;
  if (s < 0) {
    {
      printchar(45);
      s = (-s);
    }
  }
  printint(s / 65536);
  printchar(46);
  s = ((10 * (s % 65536)) + 5);
  delta = 10;
  do {
    if (delta > 65536) {
      s = (s - 17232);
    }
    printchar(48 + (s / 65536));
    s = (10 * (s % 65536));
    delta = (delta * 10);
  } while (!(s <= delta));
}


/* §105 — multandadd (TeX.p:563) */
int multandadd(int n, int x, int y, int maxanswer)
{
  int result = (int)0;
  if (n < 0) {
    {
      x = (-x);
      n = (-n);
    }
  }
  if (n == 0) {
    result = y;
  } else {
    if ((x <= ((maxanswer - y) / n)) && ((-x) <= ((maxanswer + y) / n))) {
      result = ((n * x) + y);
    } else {
      {
        aritherror = 1;
        result = 0;
      }
    }
  }
  return result;
}


/* §106 — xovern (TeX.p:567) */
int xovern(int x, int n)
{
  int negative = 0;
  int result = (int)0;
  negative = 0;
  if (n == 0) {
    {
      aritherror = 1;
      result = 0;
      remainder = x;
    }
  } else {
    {
      if (n < 0) {
        {
          x = (-x);
          n = (-n);
          negative = 1;
        }
      }
      if (x >= 0) {
        {
          result = (x / n);
          remainder = (x % n);
        }
      } else {
        {
          result = (-((-x) / n));
          remainder = (-((-x) % n));
        }
      }
    }
  }
  if (negative) {
    remainder = (-remainder);
  }
  return result;
}


/* §107 — xnoverd (TeX.p:574) */
int xnoverd(int x, int n, int d)
{
  int positive = 0;
  int t = 0;
  int u = 0;
  int v = 0;
  int result = (int)0;
  if (x >= 0) {
    positive = 1;
  } else {
    {
      x = (-x);
      positive = 0;
    }
  }
  t = ((x % 32768) * n);
  u = (((x / 32768) * n) + (t / 32768));
  v = (((u % d) * 32768) + (t % 32768));
  if ((u / d) >= 32768) {
    aritherror = 1;
  } else {
    u = ((32768 * (u / d)) + (v / d));
  }
  if (positive) {
    {
      result = u;
      remainder = (v % d);
    }
  } else {
    {
      result = (-u);
      remainder = (-(v % d));
    }
  }
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 8b — BADNESS AND TOKEN LISTS (TeX.p §108-§112)
   ══════════════════════════════════════════════════════════════════ */

/* §108 — badness (TeX.p:582) */
uint16_t badness(int t, int s)
{
  int r = 0;
  uint16_t result = (uint16_t)0;
  if (t == 0) {
    result = 0;
  } else {
    if (s <= 0) {
      result = 10000;
    } else {
      {
        if (t <= 7230584) {
          r = ((t * 297) / s);
        } else {
          if (s >= 1663497) {
            r = (t / (s / 297));
          } else {
            r = t;
          }
        }
        if (r > 1290) {
          result = 10000;
        } else {
          result = ((((r * r) * r) + 131072) / 262144);
        }
      }
    }
  }
  return result;
}


/* §292 — showtokenlist (TeX.p:594) */
/* Display tokens |p..q| of a token list, at most |l| characters. */
void showtokenlist(int p, int q, int l)
{
  int m, c;
  uint8_t matchchr = '#';              /* the alignment character */
  uint8_t n = '0';

  tally = 0;
  while (p != 0 && tally < l) {
    if (p == q) {
      firstcount = tally;
      trickcount = tally + 1 + errorline - halferrorline;
      if (trickcount < errorline)
        trickcount = errorline;
    }
    if (p < himemmin || p > memend) {
      printesc(309);
      return;
    }
    if (mem[p].hh.lh >= 4095) {
      printcs(mem[p].hh.lh - 4095);
    } else {
      m = mem[p].hh.lh / 256;
      c = mem[p].hh.lh % 256;
      if (mem[p].hh.lh < 0) {
        printesc(555);
      } else {
        switch (m) {
        case 1:
        case 2:
        case 3:
        case 4:
        case 7:
        case 8:
        case 10:
        case 11:
        case 12:
          print(c);
          break;
        case 6:
          print(c);
          print(c);
          break;
        case 5:
          print(matchchr);
          if (c <= 9)
            printchar(c + '0');
          else {
            printchar('!');
            return;
          }
          break;
        case 13:
          matchchr = c;
          print(c);
          n = n + 1;
          printchar(n);
          if (n > '9')
            return;
          break;
        case 14:
          print(556);
          break;
        default:
          printesc(555);
          break;
        }
      }
    }
    p = mem[p].hh.rh;
  }
  if (p != 0)
    printesc(554);
}


/* §306 — runaway (TeX.p:609) */
void runaway()
{
  uint16_t p = 0;
  if (scannerstatus > 1) {
    {
      printnl(569);
      switch (scannerstatus) {
      case 2:
        {
          print(570);
          p = defref;
        }
        break;
      case 3:
        {
          print(571);
          p = 29997;
        }
        break;
      case 4:
        {
          print(572);
          p = 29996;
        }
        break;
      case 5:
        {
          print(573);
          p = defref;
        }
        break;
      }
      printchar(63);
      println();
      showtokenlist(mem[p].hh.rh, 0, (errorline - 10));
    }
  }
}
