#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 7 — STRINGS AND THE POOL (TeX.p §38-§42)
   ══════════════════════════════════════════════════════════════════ */

/* §47 — getstringsstarted (TeX.p:481) */
int getstringsstarted()
{
  int k = 0;
  int l = 0;
  char m = 0;
  char n = 0;
  int g = 0;
  int a = 0;
  int c = 0;
  int result = (int)0;
  poolptr = 0;
  strptr = 0;
  strstart[0] = 0;
  for (k = 0; k <= 255; ++k) {
    {
      if ((k < 32) || (k > 126)) {
        {
          {
            strpool[poolptr] = 94;
            poolptr = (poolptr + 1);
          }
          {
            strpool[poolptr] = 94;
            poolptr = (poolptr + 1);
          }
          if (k < 64) {
            {
              strpool[poolptr] = (k + 64);
              poolptr = (poolptr + 1);
            }
          } else {
            if (k < 128) {
              {
                strpool[poolptr] = (k - 64);
                poolptr = (poolptr + 1);
              }
            } else {
              {
                l = (k / 16);
                if (l < 10) {
                  {
                    strpool[poolptr] = (l + 48);
                    poolptr = (poolptr + 1);
                  }
                } else {
                  {
                    strpool[poolptr] = (l + 87);
                    poolptr = (poolptr + 1);
                  }
                }
                l = (k % 16);
                if (l < 10) {
                  {
                    strpool[poolptr] = (l + 48);
                    poolptr = (poolptr + 1);
                  }
                } else {
                  {
                    strpool[poolptr] = (l + 87);
                    poolptr = (poolptr + 1);
                  }
                }
              }
            }
          }
        }
      } else {
        {
          strpool[poolptr] = k;
          poolptr = (poolptr + 1);
        }
      }
      g = makestring();
    }
  }
  strcpy(nameoffile + 1, poolname);
  if (aopenin(&(poolfile))) {
    {
      c = 0;
      do {
        {
          if (eof(&(poolfile))) {
            {
              tex_text_write_string(&(termout), "! TEX.POOL has no check sum.");
              tex_text_newline(&(termout));
              aclose(&(poolfile));
              result = 0;
              goto done;
            }
          }
          m = (&(poolfile))->current;
          tex_text_get(&(poolfile));
          n = (&(poolfile))->current;
          tex_text_get(&(poolfile));
          if (m == '*') {
            {
              a = 0;
              k = 1;
              while (1) {
                {
                  if ((xord[(unsigned char)(n)] < 48) || (xord[(unsigned char)(n)] > 57)) {
                    {
                      tex_text_write_string(&(termout), "! TEX.POOL check sum doesn't have nine digits.");
                      tex_text_newline(&(termout));
                      aclose(&(poolfile));
                      result = 0;
                      goto done;
                    }
                  }
                  a = (((10 * a) + xord[(unsigned char)(n)]) - 48);
                  if (k == 9) {
                    goto pool_checksum;
                  }
                  k = (k + 1);
                  n = (&(poolfile))->current;
                  tex_text_get(&(poolfile));
                }
              }
              pool_checksum:
              if (a != 504454778) {
                {
                  tex_text_write_string(&(termout), "! TEX.POOL doesn't match; TANGLE me again.");
                  tex_text_newline(&(termout));
                  aclose(&(poolfile));
                  result = 0;
                  goto done;
                }
              }
              c = 1;
            }
          } else {
            {
              if ((((xord[(unsigned char)(m)] < 48) || (xord[(unsigned char)(m)] > 57)) || (xord[(unsigned char)(n)] < 48)) || (xord[(unsigned char)(n)] > 57)) {
                {
                  tex_text_write_string(&(termout), "! TEX.POOL line doesn't begin with two digits.");
                  tex_text_newline(&(termout));
                  aclose(&(poolfile));
                  result = 0;
                  goto done;
                }
              }
              l = (((xord[(unsigned char)(m)] * 10) + xord[(unsigned char)(n)]) - (48 * 11));
              if (((poolptr + l) + stringvacancies) > poolsize) {
                {
                  tex_text_write_string(&(termout), "! You have to increase POOLSIZE.");
                  tex_text_newline(&(termout));
                  aclose(&(poolfile));
                  result = 0;
                  goto done;
                }
              }
              for (k = 1; k <= l; ++k) {
                {
                  if (eoln(&(poolfile))) {
                    m = ' ';
                  } else {
                    m = (&(poolfile))->current;
                    tex_text_get(&(poolfile));
                  }
                  {
                    strpool[poolptr] = xord[(unsigned char)(m)];
                    poolptr = (poolptr + 1);
                  }
                }
              }
              tex_text_readln(&(poolfile));
              g = makestring();
            }
          }
        }
      } while (!(c));
      aclose(&(poolfile));
      result = 1;
    }
  } else {
    {
      tex_text_write_string(&(termout), "! I can't read TEX.POOL.");
      tex_text_newline(&(termout));
      aclose(&(poolfile));
      result = 0;
      goto done;
    }
  }
  done:
  ;
  (void)g;
  return result;
}


/* ══════════════════════════════════════════════════════════════════
   PART 7b — ROMAN NUMERALS AND OTHER PRINTING AIDS (TeX.p §60-§69)
   ══════════════════════════════════════════════════════════════════ */

/* §66 — printtwo (TeX.p:522) */
void printtwo(int n)
{
  n = (abs(n) % 100);
  printchar(48 + (n / 10));
  printchar(48 + (n % 10));
}


/* §67 — printhex (TeX.p:524) */
void printhex(int n)
{
  int k = 0;
  k = 0;
  printchar(34);
  do {
    dig[k] = (n % 16);
    n = (n / 16);
    k = (k + 1);
  } while (!(n == 0));
  printthedigs(k);
}


/* §69 — printromanint (TeX.p:526) */
/* Print |n| in roman numerals, using the table in the pool. */
void printromanint(int n)
{
  int j = strstart[str_roman];
  int k, u, v = 1000;

  while (n > 0) {
    while (n >= v) {
      printchar(strpool[j]);
      n = n - v;
    }
    if (n <= 0)
      break;
    k = j + 2;
    u = v / (strpool[k - 1] - '0');
    if (strpool[k - 1] == '2') {
      k = k + 2;
      u = u / (strpool[k - 1] - '0');
    }
    if (n + u >= v) {
      printchar(strpool[k]);
      n = n + u;
    } else {
      j = j + 2;
      v = v / (strpool[j - 1] - '0');
    }
  }
}


/* §70 — printcurrentstring (TeX.p:534) */
void printcurrentstring()
{
  int j = 0;
  j = strstart[strptr];
  while (j < poolptr) {
    {
      printchar(strpool[j]);
      j = (j + 1);
    }
  }
}


/* §78 — terminput (TeX.p:370) */
void terminput()
{
  int k = 0;
  flush_output(termout);
  if (!inputln(&(termin), 1)) {
    fatalerror(261);
  }
  termoffset = 0;
  selector = (selector - 1);
  if (last != first) {
    for (k = first; k <= (last - 1); ++k) {
      print(buffer[k]);
    }
  }
  println();
  selector = (selector + 1);
}


/* §91 — interror (TeX.p:541) */
void interror(int n)
{
  print(286);
  printint(n);
  printchar(41);
  error();
}


/* §78 — normalizeselector (TeX.p:369) */
void normalizeselector()
{
  if (logopened) {
    selector = 19;
  } else {
    selector = 17;
  }
  if (jobname == 0) {
    openlogfile();
  }
  if (interaction == 0) {
    selector = (selector - 1);
  }
}


/* §98 — pauseforinstructions (TeX.p:547) */
void pauseforinstructions()
{
  if (OKtointerrupt) {
    {
      interaction = 3;
      if ((selector == 18) || (selector == 16)) {
        selector = (selector + 1);
      }
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(296);
      }
      {
        helpptr = 3;
        helpline[2] = 297;
        helpline[1] = 298;
        helpline[0] = 299;
      }
      deletionsallowed = 0;
      error();
      deletionsallowed = 1;
      interrupt = 0;
    }
  }
}
