#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 5 — PRINTING, DIAGNOSTICS AND ERROR HANDLING (TeX.p §54-§90)
   ══════════════════════════════════════════════════════════════════ */

/* §57 — println (TeX.p:307) */
void println()
{
  switch (selector) {
  case 19:
    {
      tex_text_newline(&(termout));
      tex_text_newline(&(logfile));
      termoffset = 0;
      fileoffset = 0;
    }
    break;
  case 18:
    {
      tex_text_newline(&(logfile));
      fileoffset = 0;
    }
    break;
  case 17:
    {
      tex_text_newline(&(termout));
      termoffset = 0;
    }
    break;
  case 16:
  case 20:
  case 21:
    ;
    break;
  default:
    tex_text_newline(&(writefile[selector]));
    break;
  }
}


/* §58 — printchar (TeX.p:311) */
/* Print one character, remembering where it goes (terminal, log, pool, ...). */
void printchar(uint8_t s)
{
  if (s == eqtb[new_line_char_code].cint && selector < 20) {
    println();
    return;
  }
  switch (selector) {
  case 19:
    tex_text_write_char(&termout, xchr[s]);
    tex_text_write_char(&logfile, xchr[s]);
    ++termoffset;
    ++fileoffset;
    if (termoffset == maxprintline) {
      tex_text_newline(&termout);
      termoffset = 0;
    }
    if (fileoffset == maxprintline) {
      tex_text_newline(&logfile);
      fileoffset = 0;
    }
    break;
  case 18:
    tex_text_write_char(&logfile, xchr[s]);
    ++fileoffset;
    if (fileoffset == maxprintline)
      println();
    break;
  case 17:
    tex_text_write_char(&termout, xchr[s]);
    ++termoffset;
    if (termoffset == maxprintline)
      println();
    break;
  case 16:
    break;
  case 20:
    if (tally < trickcount)
      trickbuf[tally % errorline] = s;
    break;
  case 21:
    if (poolptr < poolsize) {
      strpool[poolptr] = s;
      ++poolptr;
    }
    break;
  default:
    tex_text_write_char(&writefile[selector], xchr[s]);
    break;
  }
  ++tally;
}


/* §59 — print (TeX.p:325) */
/* Print string |s| (or the single character |s| if |s<256|). */
void print(int s)
{
  int j, nl;

  if (s >= strptr || s < 0)
    s = 259;
  if (s < 256) {
    if (selector > 20) {
      printchar(s);
      return;
    }
    if (s == eqtb[new_line_char_code].cint && selector < 20) {
      println();
      return;
    }
    nl = eqtb[new_line_char_code].cint;
    eqtb[new_line_char_code].cint = -1;
    for (j = strstart[s]; j < strstart[s + 1]; ++j)
      printchar(strpool[j]);
    eqtb[new_line_char_code].cint = nl;
    return;
  }
  for (j = strstart[s]; j < strstart[s + 1]; ++j)
    printchar(strpool[j]);
}


/* §60 — slowprint (TeX.p:334) */
void slowprint(int s)
{
  int j = 0;
  if ((s >= strptr) || (s < 256)) {
    print(s);
  } else {
    {
      j = strstart[s];
      while (j < strstart[(s + 1)]) {
        {
          print(strpool[j]);
          j = (j + 1);
        }
      }
    }
  }
}


/* §62 — printnl (TeX.p:337) */
void printnl(int s)
{
  if (((termoffset > 0) && odd(selector)) || ((fileoffset > 0) && (selector >= 18))) {
    println();
  }
  print(s);
}


/* §63 — printesc (TeX.p:340) */
void printesc(int s)
{
  int c = 0;
  c = eqtb[escape_char_code].cint;
  if (c >= 0) {
    if (c < 256) {
      print(c);
    }
  }
  slowprint(s);
}


/* §64 — printthedigs (TeX.p:342) */
void printthedigs(uint8_t k)
{
  while (k > 0) {
    {
      k = (k - 1);
      if (dig[k] < 10) {
        printchar(48 + dig[k]);
      } else {
        printchar(55 + dig[k]);
      }
    }
  }
}


/* §65 — printint (TeX.p:345) */
void printint(int n)
{
  int k = 0;
  int m = 0;
  k = 0;
  if (n < 0) {
    {
      printchar(45);
      if (n > (-100000000)) {
        n = (-n);
      } else {
        {
          m = ((-1) - n);
          n = (m / 10);
          m = ((m % 10) + 1);
          k = 1;
          if (m < 10) {
            dig[0] = m;
          } else {
            {
              dig[0] = 0;
              n = (n + 1);
            }
          }
        }
      }
    }
  }
  do {
    dig[k] = (n % 10);
    n = (n / 10);
    k = (k + 1);
  } while (!(n == 0));
  printthedigs(k);
}


/* §262 — printcs (TeX.p:350) */
void printcs(int p)
{
  if (p < 514) {
    if (p >= 257) {
      if (p == 513) {
        {
          printesc(504);
          printesc(505);
          printchar(32);
        }
      } else {
        {
          printesc(p - 257);
          if (eqtb[((3983 + p) - 257)].hh.rh == 11) {
            printchar(32);
          }
        }
      }
    } else {
      if (p < 1) {
        printesc(506);
      } else {
        print(p - 1);
      }
    }
  } else {
    if (p >= 2881) {
      printesc(506);
    } else {
      if ((hash[p].rh < 0) || (hash[p].rh >= strptr)) {
        printesc(507);
      } else {
        {
          printesc(hash[p].rh);
          printchar(32);
        }
      }
    }
  }
}


/* §263 — sprintcs (TeX.p:357) */
void sprintcs(uint16_t p)
{
  if (p < 514) {
    if (p < 257) {
      print(p - 1);
    } else {
      if (p < 513) {
        printesc(p - 257);
      } else {
        {
          printesc(504);
          printesc(505);
        }
      }
    }
  } else {
    printesc(hash[p].rh);
  }
}


/* §518 — printfilename (TeX.p:361) */
void printfilename(int n, int a, int e)
{
  slowprint(a);
  slowprint(n);
  slowprint(e);
}


/* §699 — printsize (TeX.p:363) */
void printsize(int s)
{
  if (s == 0) {
    printesc(412);
  } else {
    if (s == 16) {
      printesc(413);
    } else {
      printesc(414);
    }
  }
}


/* §1355 — printwritewhatsit (TeX.p:365) */
void printwritewhatsit(int s, uint16_t p)
{
  printesc(s);
  if (mem[(p + 1)].hh.lh < 16) {
    printint(mem[(p + 1)].hh.lh);
  } else {
    if (mem[(p + 1)].hh.lh == 16) {
      printchar(42);
    } else {
      printchar(45);
    }
  }
}


/* §81 — jumpout (TeX.p:374) */
void jumpout()
{
  tex_jump(9998);
}


/* §82 — error (TeX.p:375) */
/* Complain about the current token, and let the user respond. */
void error()
{
  uint8_t c;
  int s1, s2, s3, s4;

  if (history < 2)
    history = 2;
  printchar('.');
  showcontext();
  if (interaction == 3) {
    for (;;) {
      if (interaction != 3)
        return;
      clearforerrorprompt();
      print(264);
      terminput();
      if (last == first)
        return;
      c = buffer[first];
      if (c >= 'a')
        c = c - 32;
      switch (c) {
      case '0':                       /* delete the next few tokens */
      case '1':
      case '2':
      case '3':
      case '4':
      case '5':
      case '6':
      case '7':
      case '8':
      case '9':
        if (deletionsallowed) {
          s1 = curtok;
          s2 = curcmd;
          s3 = curchr;
          s4 = alignstate;
          alignstate = 1000000;
          OKtointerrupt = 0;
          if (last > first + 1 && buffer[first + 1] >= '0'
              && buffer[first + 1] <= '9')
            c = c * 10 + buffer[first + 1] - 48 * 11;
          else
            c = c - '0';
          while (c > 0) {
            gettoken();
            --c;
          }
          curtok = s1;
          curcmd = s2;
          curchr = s3;
          alignstate = s4;
          OKtointerrupt = 1;
          helpptr = 2;
          helpline[1] = 279;
          helpline[0] = 280;
          showcontext();
          continue;
        }
        break;
      case 'E':                       /* edit the file */
        if (baseptr > 0 && inputstack[baseptr].namefield >= 256) {
          printnl(265);
          slowprint(inputstack[baseptr].namefield);
          print(266);
          printint(line);
          interaction = 2;
          jumpout();
        }
        break;
      case 'H':                       /* give help */
        if (useerrhelp) {
          giveerrhelp();
          useerrhelp = 0;
        } else {
          if (helpptr == 0) {
            helpptr = 2;
            helpline[1] = 281;
            helpline[0] = 282;
          }
          do {
            helpptr = helpptr - 1;
            print(helpline[helpptr]);
            println();
          } while (helpptr != 0);
        }
        helpptr = 4;
        helpline[3] = 283;
        helpline[2] = 282;
        helpline[1] = 284;
        helpline[0] = 285;
        continue;
      case 'I':                       /* insert something */
        beginfilereading();
        if (last > first + 1) {
          curinput.locfield = first + 1;
          buffer[first] = ' ';
        } else {
          print(278);
          terminput();
          curinput.locfield = first;
        }
        first = last;
        curinput.limitfield = last - 1;
        return;
      case 'Q':                       /* change the interaction mode */
      case 'R':
      case 'S':
        errorcount = 0;
        interaction = c - 'Q';
        print(273);
        switch (c) {
        case 'Q':
          printesc(274);
          selector = selector - 1;
          break;
        case 'R':
          printesc(275);
          break;
        case 'S':
          printesc(276);
          break;
        }
        print(277);
        println();
        flush_output(termout);
        return;
      case 'X':                       /* quit */
        interaction = 2;
        jumpout();
        break;
      default:
        break;
      }
      print(267);
      printnl(268);
      printnl(269);
      if (baseptr > 0 && inputstack[baseptr].namefield >= 256)
        print(270);
      if (deletionsallowed)
        printnl(271);
      printnl(272);
    }
  }
  errorcount = errorcount + 1;
  if (errorcount == 100) {
    printnl(263);
    history = 3;
    jumpout();
  }
  if (interaction > 0)
    selector = selector - 1;
  if (useerrhelp) {
    println();
    giveerrhelp();
  } else {
    while (helpptr > 0) {
      helpptr = helpptr - 1;
      printnl(helpline[helpptr]);
    }
  }
  println();
  if (interaction > 0)
    selector = selector + 1;
  println();
}


/* §93 — fatalerror (TeX.p:415) */
void fatalerror(int s)
{
  normalizeselector();
  {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(287);
  }
  {
    helpptr = 1;
    helpline[0] = s;
  }
  {
    if (interaction == 3) {
      interaction = 2;
    }
    if (logopened) {
      error();
    }
    history = 3;
    jumpout();
  }
}


/* §94 — overflow (TeX.p:420) */
void overflow(int s, int n)
{
  normalizeselector();
  {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(288);
  }
  print(s);
  printchar(61);
  printint(n);
  printchar(93);
  {
    helpptr = 2;
    helpline[1] = 289;
    helpline[0] = 290;
  }
  {
    if (interaction == 3) {
      interaction = 2;
    }
    if (logopened) {
      error();
    }
    history = 3;
    jumpout();
  }
}


/* §95 — confusion (TeX.p:426) */
void confusion(int s)
{
  normalizeselector();
  if (history < 2) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(291);
      }
      print(s);
      printchar(41);
      {
        helpptr = 1;
        helpline[0] = 292;
      }
    }
  } else {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(293);
      }
      {
        helpptr = 2;
        helpline[1] = 294;
        helpline[0] = 295;
      }
    }
  }
  {
    if (interaction == 3) {
      interaction = 2;
    }
    if (logopened) {
      error();
    }
    history = 3;
    jumpout();
  }
}


/* §27 — aopenin (TeX.p:433) */
int aopenin(alphafile * f)
{
  int result = (int)0;
  reset(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — aopenout (TeX.p:435) */
int aopenout(alphafile * f)
{
  int result = (int)0;
  rewrite(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — bopenin (TeX.p:437) */
int bopenin(bytefile * f)
{
  int result = (int)0;
  reset(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — bopenout (TeX.p:438) */
int bopenout(bytefile * f)
{
  int result = (int)0;
  rewrite(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — wopenin (TeX.p:440) */
int wopenin(wordfile * f)
{
  int result = (int)0;
  reset(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §27 — wopenout (TeX.p:441) */
int wopenout(wordfile * f)
{
  int result = (int)0;
  rewrite(f, nameoffile, "/O");
  result = (erstat(f) == 0);
  return result;
}


/* §28 — aclose (TeX.p:443) */
void aclose(alphafile * f)
{
  close(f);
}


/* §28 — bclose (TeX.p:444) */
void bclose(bytefile * f)
{
  close(f);
}


/* §28 — wclose (TeX.p:445) */
void wclose(wordfile * f)
{
  close(f);
}


/* §31 — inputln (TeX.p:446) */
int inputln(alphafile * f, int bypasseoln)
{
  int lastnonblank = 0;
  int result = (int)0;
  if (bypasseoln) {
    if (!eof(f)) {
      get(f);
    }
  }
  last = first;
  if (eof(f)) {
    result = 0;
  } else {
    {
      lastnonblank = first;
      while (!eoln(f)) {
        {
          if (last >= maxbufstack) {
            {
              maxbufstack = (last + 1);
              if (maxbufstack == bufsize) {
                if (formatident == 0) {
                  {
                    tex_text_write_string(&(termout), "Buffer size exceeded!");
                    tex_text_newline(&(termout));
                    tex_jump(9999);
                  }
                } else {
                  {
                    curinput.locfield = first;
                    curinput.limitfield = (last - 1);
                    overflow(256, bufsize);
                  }
                }
              }
            }
          }
          buffer[last] = xord[(unsigned char)(f->current)];
          get(f);
          last = (last + 1);
          if (buffer[(last - 1)] != 32) {
            lastnonblank = last;
          }
        }
      }
      last = lastnonblank;
      result = 1;
    }
  }
  return result;
}


/* §37 — initterminal (TeX.p:458) */
/* Read TeX's first line of input from the terminal (or the command line). */
int initterminal()
{
  reset(&termin, "TTY:", "/O/I");
  for (;;) {
    tex_text_write_string(&termout, "**");
    flush_output(termout);
    if (!inputln(&termin, 1)) {
      tex_text_newline(&termout);
      tex_text_write_string(&termout, "! End of file on the terminal... why?");
      tex_text_newline(&termout);
      return 0;
    }
    curinput.locfield = first;
    while (curinput.locfield < last && buffer[curinput.locfield] == ' ')
      ++curinput.locfield;
    if (curinput.locfield < last)
      return 1;
    tex_text_write_string(&termout, "Please type the name of your input file.");
    tex_text_newline(&termout);
  }
}


/* §43 — makestring (TeX.p:468) */
int makestring()
{
  int result = (int)0;
  if (strptr == maxstrings) {
    overflow(258, (maxstrings - initstrptr));
  }
  strptr = (strptr + 1);
  strstart[strptr] = poolptr;
  result = (strptr - 1);
  return result;
}


/* §45 — streqbuf (TeX.p:471) */
/* Compare the string |s| with |l| characters of |buffer| starting at |k|. */
int streqbuf(int s, int k)
{
  int j;

  for (j = strstart[s]; j < strstart[s + 1]; ++j, ++k)
    if (strpool[j] != buffer[k])
      return 0;
  return 1;
}


/* §46 — streqstr (TeX.p:475) */
/* Compare the strings |s| and |t|. */
int streqstr(int s, int t)
{
  int j, k;

  if (strstart[s + 1] - strstart[s] != strstart[t + 1] - strstart[t])
    return 0;
  j = strstart[s];
  k = strstart[t];
  for (; j < strstart[s + 1]; ++j, ++k)
    if (strpool[j] != strpool[k])
      return 0;
  return 1;
}
