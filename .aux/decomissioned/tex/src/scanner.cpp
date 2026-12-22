#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 9 — THE SCANNER: TOKENS AND CONTEXTS (TeX.p §297-§320)
   ══════════════════════════════════════════════════════════════════ */

/* §299 — showcurcmdchr (TeX.p:1295) */
void showcurcmdchr()
{
  begindiagnostic();
  printnl(123);
  if (curlist.modefield != shownmode) {
    {
      printmode(curlist.modefield);
      print(568);
      shownmode = curlist.modefield;
    }
  }
  printcmdchr(curcmd, curchr);
  printchar(125);
  enddiagnostic(0);
}


/* §78 — showcontext (TeX.p:370) */
void showcontext()
{
  int oldsetting = 0;
  int nn = 0;
  int bottomline = 0;
  int i = 0;
  int j = 0;
  int l = 0;
  int m = 0;
  int n = 0;
  int p = 0;
  int q = 0;
  baseptr = inputptr;
  inputstack[baseptr] = curinput;
  nn = (-1);
  bottomline = 0;
  while (1) {
    {
      curinput = inputstack[baseptr];
      if (curinput.statefield != 0) {
        if ((curinput.namefield > 17) || (baseptr == 0)) {
          bottomline = 1;
        }
      }
      if (((baseptr == inputptr) || bottomline) || (nn < eqtb[error_context_lines_code].cint)) {
        {
          if ((((baseptr == inputptr) || (curinput.statefield != 0)) || (curinput.indexfield != 3)) || (curinput.locfield != 0)) {
            {
              tally = 0;
              oldsetting = selector;
              if (curinput.statefield != 0) {
                {
                  if (curinput.namefield <= 17) {
                    if (curinput.namefield == 0) {
                      if (baseptr == 0) {
                        printnl(574);
                      } else {
                        printnl(575);
                      }
                    } else {
                      {
                        printnl(576);
                        if (curinput.namefield == 17) {
                          printchar(42);
                        } else {
                          printint(curinput.namefield - 1);
                        }
                        printchar(62);
                      }
                    }
                  } else {
                    {
                      printnl(577);
                      printint(line);
                    }
                  }
                  printchar(32);
                  {
                    l = tally;
                    tally = 0;
                    selector = 20;
                    trickcount = 1000000;
                  }
                  if (buffer[curinput.limitfield] == eqtb[end_line_char_code].cint) {
                    j = curinput.limitfield;
                  } else {
                    j = (curinput.limitfield + 1);
                  }
                  if (j > 0) {
                    for (i = curinput.startfield; i <= (j - 1); ++i) {
                      {
                        if (i == curinput.locfield) {
                          {
                            firstcount = tally;
                            trickcount = (((tally + 1) + errorline) - halferrorline);
                            if (trickcount < errorline) {
                              trickcount = errorline;
                            }
                          }
                        }
                        print(buffer[i]);
                      }
                    }
                  }
                }
              } else {
                {
                  switch (curinput.indexfield) {
                  case 0:
                    printnl(578);
                    break;
                  case 1:
                  case 2:
                    printnl(579);
                    break;
                  case 3:
                    if (curinput.locfield == 0) {
                      printnl(580);
                    } else {
                      printnl(581);
                    }
                    break;
                  case 4:
                    printnl(582);
                    break;
                  case 5:
                    {
                      println();
                      printcs(curinput.namefield);
                    }
                    break;
                  case 6:
                    printnl(583);
                    break;
                  case 7:
                    printnl(584);
                    break;
                  case 8:
                    printnl(585);
                    break;
                  case 9:
                    printnl(586);
                    break;
                  case 10:
                    printnl(587);
                    break;
                  case 11:
                    printnl(588);
                    break;
                  case 12:
                    printnl(589);
                    break;
                  case 13:
                    printnl(590);
                    break;
                  case 14:
                    printnl(591);
                    break;
                  case 15:
                    printnl(592);
                    break;
                  default:
                    printnl(63);
                    break;
                  }
                  {
                    l = tally;
                    tally = 0;
                    selector = 20;
                    trickcount = 1000000;
                  }
                  if (curinput.indexfield < 5) {
                    showtokenlist(curinput.startfield, curinput.locfield, 100000);
                  } else {
                    showtokenlist(mem[curinput.startfield].hh.rh, curinput.locfield, 100000);
                  }
                }
              }
              selector = oldsetting;
              if (trickcount == 1000000) {
                {
                  firstcount = tally;
                  trickcount = (((tally + 1) + errorline) - halferrorline);
                  if (trickcount < errorline) {
                    trickcount = errorline;
                  }
                }
              }
              if (tally < trickcount) {
                m = (tally - firstcount);
              } else {
                m = (trickcount - firstcount);
              }
              if ((l + firstcount) <= halferrorline) {
                {
                  p = 0;
                  n = (l + firstcount);
                }
              } else {
                {
                  print(277);
                  p = (((l + firstcount) - halferrorline) + 3);
                  n = halferrorline;
                }
              }
              for (q = p; q <= (firstcount - 1); ++q) {
                printchar(trickbuf[(q % errorline)]);
              }
              println();
              for (q = 1; q <= n; ++q) {
                printchar(32);
              }
              if ((m + n) <= errorline) {
                p = (firstcount + m);
              } else {
                p = (firstcount + ((errorline - n) - 3));
              }
              for (q = firstcount; q <= (p - 1); ++q) {
                printchar(trickbuf[(q % errorline)]);
              }
              if ((m + n) > errorline) {
                print(277);
              }
              nn = (nn + 1);
            }
          }
        }
      } else {
        if (nn == eqtb[error_context_lines_code].cint) {
          {
            printnl(277);
            nn = (nn + 1);
          }
        }
      }
      if (bottomline)
        break;                        /* the outermost line has been shown */
      baseptr = baseptr - 1;
    }
  }
  curinput = inputstack[inputptr];
}


/* ══════════════════════════════════════════════════════════════════
   PART 9b — TOKEN LISTS (TeX.p §321-§334)
   ══════════════════════════════════════════════════════════════════ */

/* §323 — begintokenlist (TeX.p:1350) */
void begintokenlist(uint16_t p, uint8_t t)
{
  {
    if (inputptr > maxinstack) {
      {
        maxinstack = inputptr;
        if (inputptr == stacksize) {
          overflow(593, stacksize);
        }
      }
    }
    inputstack[inputptr] = curinput;
    inputptr = (inputptr + 1);
  }
  curinput.statefield = 0;
  curinput.startfield = p;
  curinput.indexfield = t;
  if (t >= 5) {
    {
      mem[p].hh.lh = (mem[p].hh.lh + 1);
      if (t == 5) {
        curinput.limitfield = paramptr;
      } else {
        {
          curinput.locfield = mem[p].hh.rh;
          if (eqtb[tracing_macros_code].cint > 1) {
            {
              begindiagnostic();
              printnl(338);
              switch (t) {
              case 14:
                printesc(351);
                break;
              case 15:
                printesc(594);
                break;
              default:
                printcmdchr(72, (t + 3407));
                break;
              }
              print(556);
              tokenshow(p);
              enddiagnostic(0);
            }
          }
        }
      }
    }
  } else {
    curinput.locfield = p;
  }
}


/* §324 — endtokenlist (TeX.p:1361) */
void endtokenlist()
{
  if (curinput.indexfield >= 3) {
    {
      if (curinput.indexfield <= 4) {
        flushlist(curinput.startfield);
      } else {
        {
          deletetokenref(curinput.startfield);
          if (curinput.indexfield == 5) {
            while (paramptr > curinput.limitfield) {
              {
                paramptr = (paramptr - 1);
                flushlist(paramstack[paramptr]);
              }
            }
          }
        }
      }
    }
  } else {
    if (curinput.indexfield == 1) {
      if (alignstate > 500000) {
        alignstate = 0;
      } else {
        fatalerror(595);
      }
    }
  }
  {
    inputptr = (inputptr - 1);
    curinput = inputstack[inputptr];
  }
  {
    if (interrupt != 0) {
      pauseforinstructions();
    }
  }
}


/* §284 — backinput (TeX.p:1262) */
void backinput()
{
  uint16_t p = 0;
  while (((curinput.statefield == 0) && (curinput.locfield == 0)) && (curinput.indexfield != 2)) {
    endtokenlist();
  }
  p = getavail();
  mem[p].hh.lh = curtok;
  if (curtok < 768) {
    if (curtok < 512) {
      alignstate = (alignstate - 1);
    } else {
      alignstate = (alignstate + 1);
    }
  }
  {
    if (inputptr > maxinstack) {
      {
        maxinstack = inputptr;
        if (inputptr == stacksize) {
          overflow(593, stacksize);
        }
      }
    }
    inputstack[inputptr] = curinput;
    inputptr = (inputptr + 1);
  }
  curinput.statefield = 0;
  curinput.startfield = p;
  curinput.indexfield = 3;
  curinput.locfield = p;
}


/* §327 — backerror (TeX.p:1380) */
void backerror()
{
  OKtointerrupt = 0;
  backinput();
  OKtointerrupt = 1;
  error();
}


/* §327 — inserror (TeX.p:1382) */
void inserror()
{
  OKtointerrupt = 0;
  backinput();
  curinput.indexfield = 4;
  OKtointerrupt = 1;
  error();
}


/* §78 — beginfilereading (TeX.p:371) */
void beginfilereading()
{
  if (inopen == maxinopen) {
    overflow(596, maxinopen);
  }
  if (first == bufsize) {
    overflow(256, bufsize);
  }
  inopen = (inopen + 1);
  {
    if (inputptr > maxinstack) {
      {
        maxinstack = inputptr;
        if (inputptr == stacksize) {
          overflow(593, stacksize);
        }
      }
    }
    inputstack[inputptr] = curinput;
    inputptr = (inputptr + 1);
  }
  curinput.indexfield = inopen;
  linestack[curinput.indexfield] = line;
  curinput.startfield = first;
  curinput.statefield = 1;
  curinput.namefield = 0;
}


/* §329 — endfilereading (TeX.p:1392) */
void endfilereading()
{
  first = curinput.startfield;
  line = linestack[curinput.indexfield];
  if (curinput.namefield > 17) {
    aclose(&(inputfile[curinput.indexfield]));
  }
  {
    inputptr = (inputptr - 1);
    curinput = inputstack[inputptr];
  }
  inopen = (inopen - 1);
}


/* §78 — clearforerrorprompt (TeX.p:372) */
void clearforerrorprompt()
{
  while ((((curinput.statefield != 0) && (curinput.namefield == 0)) && (inputptr > 0)) && (curinput.locfield > curinput.limitfield)) {
    endfilereading();
  }
  println();
}


/* ══════════════════════════════════════════════════════════════════
   PART 9c — INPUT FILES AND THE MAIN TOKEN LOOP (TeX.p §336-§370)
   ══════════════════════════════════════════════════════════════════ */

/* §336 — checkoutervalidity (TeX.p:1399) */
void checkoutervalidity()
{
  uint16_t p = 0;
  uint16_t q = 0;
  if (scannerstatus != 0) {
    {
      deletionsallowed = 0;
      if (curcs != 0) {
        {
          if (((curinput.statefield == 0) || (curinput.namefield < 1)) || (curinput.namefield > 17)) {
            {
              p = getavail();
              mem[p].hh.lh = (4095 + curcs);
              begintokenlist(p, 3);
            }
          }
          curcmd = 10;
          curchr = 32;
        }
      }
      if (scannerstatus > 1) {
        {
          runaway();
          if (curcs == 0) {
            {
              if (interaction == 3) {
                ;
              }
              printnl(262);
              print(604);
            }
          } else {
            {
              curcs = 0;
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(605);
              }
            }
          }
          print(606);
          p = getavail();
          switch (scannerstatus) {
          case 2:
            {
              print(570);
              mem[p].hh.lh = 637;
            }
            break;
          case 3:
            {
              print(612);
              mem[p].hh.lh = partoken;
              longstate = 113;
            }
            break;
          case 4:
            {
              print(572);
              mem[p].hh.lh = 637;
              q = p;
              p = getavail();
              mem[p].hh.rh = q;
              mem[p].hh.lh = 6710;
              alignstate = (-1000000);
            }
            break;
          case 5:
            {
              print(573);
              mem[p].hh.lh = 637;
            }
            break;
          }
          begintokenlist(p, 4);
          print(607);
          sprintcs(warningindex);
          {
            helpptr = 4;
            helpline[3] = 608;
            helpline[2] = 609;
            helpline[1] = 610;
            helpline[0] = 611;
          }
          error();
        }
      } else {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(598);
          }
          printcmdchr(105, curif);
          print(599);
          printint(skipline);
          {
            helpptr = 3;
            helpline[2] = 600;
            helpline[1] = 601;
            helpline[0] = 602;
          }
          if (curcs != 0) {
            curcs = 0;
          } else {
            helpline[2] = 603;
          }
          curtok = 6713;
          inserror();
        }
      }
      deletionsallowed = 1;
    }
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 9d — get_next, THE HEART OF THE SCANNER (TeX.p §370)
   ══════════════════════════════════════════════════════════════════ */

/* §341 — getnext (TeX.p:1421) */
void getnext()
{
  int k = 0;
  uint16_t t = 0;
  int cat = 0;
  uint8_t c = 0;
  uint8_t cc = 0;
  int d = 0;
  restart:
  curcs = 0;
  if (curinput.statefield != 0) {
    {
      next_char:
      if (curinput.locfield <= curinput.limitfield) {
        {
          curchr = buffer[curinput.locfield];
          curinput.locfield = (curinput.locfield + 1);
          dispatch:
          curcmd = eqtb[cat_code_base + curchr].hh.rh;
          switch (curinput.statefield + curcmd) {
          case 10:
          case 26:
          case 42:
          case 27:
          case 43:
            goto next_char;
            break;
          case 1:
          case 17:
          case 33:
            {
              if (curinput.locfield > curinput.limitfield) {
                curcs = 513;
              } else {
                {
                  read_name:
                  k = curinput.locfield;
                  curchr = buffer[k];
                  cat = eqtb[cat_code_base + curchr].hh.rh;
                  k = (k + 1);
                  if (cat == 11) {
                    curinput.statefield = 17;
                  } else {
                    if (cat == 10) {
                      curinput.statefield = 17;
                    } else {
                      curinput.statefield = 1;
                    }
                  }
                  if ((cat == 11) && (k <= curinput.limitfield)) {
                    {
                      do {
                        curchr = buffer[k];
                        cat = eqtb[cat_code_base + curchr].hh.rh;
                        k = (k + 1);
                      } while (!((cat != 11) || (k > curinput.limitfield)));
                      {
                        if (buffer[k] == curchr) {
                          if (cat == 7) {
                            if (k < curinput.limitfield) {
                              {
                                c = buffer[(k + 1)];
                                if (c < 128) {
                                  {
                                    d = 2;
                                    if (((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102))) {
                                      if ((k + 2) <= curinput.limitfield) {
                                        {
                                          cc = buffer[(k + 2)];
                                          if (((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102))) {
                                            d = (d + 1);
                                          }
                                        }
                                      }
                                    }
                                    if (d > 2) {
                                      {
                                        if (c <= 57) {
                                          curchr = (c - 48);
                                        } else {
                                          curchr = (c - 87);
                                        }
                                        if (cc <= 57) {
                                          curchr = (((16 * curchr) + cc) - 48);
                                        } else {
                                          curchr = (((16 * curchr) + cc) - 87);
                                        }
                                        buffer[(k - 1)] = curchr;
                                      }
                                    } else {
                                      if (c < 64) {
                                        buffer[(k - 1)] = (c + 64);
                                      } else {
                                        buffer[(k - 1)] = (c - 64);
                                      }
                                    }
                                    curinput.limitfield = (curinput.limitfield - d);
                                    first = (first - d);
                                    while (k <= curinput.limitfield) {
                                      {
                                        buffer[k] = buffer[(k + d)];
                                        k = (k + 1);
                                      }
                                    }
                                    goto read_name;
                                  }
                                }
                              }
                            }
                          }
                        }
                      }
                      if (cat != 11) {
                        k = (k - 1);
                      }
                      if (k > (curinput.locfield + 1)) {
                        {
                          curcs = idlookup(curinput.locfield, (k - curinput.locfield));
                          curinput.locfield = k;
                          goto cs_ready;
                        }
                      }
                    }
                  } else {
                    {
                      if (buffer[k] == curchr) {
                        if (cat == 7) {
                          if (k < curinput.limitfield) {
                            {
                              c = buffer[(k + 1)];
                              if (c < 128) {
                                {
                                  d = 2;
                                  if (((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102))) {
                                    if ((k + 2) <= curinput.limitfield) {
                                      {
                                        cc = buffer[(k + 2)];
                                        if (((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102))) {
                                          d = (d + 1);
                                        }
                                      }
                                    }
                                  }
                                  if (d > 2) {
                                    {
                                      if (c <= 57) {
                                        curchr = (c - 48);
                                      } else {
                                        curchr = (c - 87);
                                      }
                                      if (cc <= 57) {
                                        curchr = (((16 * curchr) + cc) - 48);
                                      } else {
                                        curchr = (((16 * curchr) + cc) - 87);
                                      }
                                      buffer[(k - 1)] = curchr;
                                    }
                                  } else {
                                    if (c < 64) {
                                      buffer[(k - 1)] = (c + 64);
                                    } else {
                                      buffer[(k - 1)] = (c - 64);
                                    }
                                  }
                                  curinput.limitfield = (curinput.limitfield - d);
                                  first = (first - d);
                                  while (k <= curinput.limitfield) {
                                    {
                                      buffer[k] = buffer[(k + d)];
                                      k = (k + 1);
                                    }
                                  }
                                  goto read_name;
                                }
                              }
                            }
                          }
                        }
                      }
                    }
                  }
                  curcs = (257 + buffer[curinput.locfield]);
                  curinput.locfield = (curinput.locfield + 1);
                }
              }
              cs_ready:
              curcmd = eqtb[curcs].hh.b0;
              curchr = eqtb[curcs].hh.rh;
              if (curcmd >= 113) {
                checkoutervalidity();
              }
            }
            break;
          case 14:
          case 30:
          case 46:
            {
              curcs = (curchr + 1);
              curcmd = eqtb[curcs].hh.b0;
              curchr = eqtb[curcs].hh.rh;
              curinput.statefield = 1;
              if (curcmd >= 113) {
                checkoutervalidity();
              }
            }
            break;
          case 8:
          case 24:
          case 40:
            {
              if (curchr == buffer[curinput.locfield]) {
                if (curinput.locfield < curinput.limitfield) {
                  {
                    c = buffer[(curinput.locfield + 1)];
                    if (c < 128) {
                      {
                        curinput.locfield = (curinput.locfield + 2);
                        if (((c >= 48) && (c <= 57)) || ((c >= 97) && (c <= 102))) {
                          if (curinput.locfield <= curinput.limitfield) {
                            {
                              cc = buffer[curinput.locfield];
                              if (((cc >= 48) && (cc <= 57)) || ((cc >= 97) && (cc <= 102))) {
                                {
                                  curinput.locfield = (curinput.locfield + 1);
                                  if (c <= 57) {
                                    curchr = (c - 48);
                                  } else {
                                    curchr = (c - 87);
                                  }
                                  if (cc <= 57) {
                                    curchr = (((16 * curchr) + cc) - 48);
                                  } else {
                                    curchr = (((16 * curchr) + cc) - 87);
                                  }
                                  goto dispatch;
                                }
                              }
                            }
                          }
                        }
                        if (c < 64) {
                          curchr = (c + 64);
                        } else {
                          curchr = (c - 64);
                        }
                        goto dispatch;
                      }
                    }
                  }
                }
              }
              curinput.statefield = 1;
            }
            break;
          case 16:
          case 32:
          case 48:
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(613);
              }
              {
                helpptr = 2;
                helpline[1] = 614;
                helpline[0] = 615;
              }
              deletionsallowed = 0;
              error();
              deletionsallowed = 1;
              goto restart;
            }
            break;
          case 11:
            {
              curinput.statefield = 17;
              curchr = 32;
            }
            break;
          case 6:
            {
              curinput.locfield = (curinput.limitfield + 1);
              curcmd = 10;
              curchr = 32;
            }
            break;
          case 22:
          case 15:
          case 31:
          case 47:
            {
              curinput.locfield = (curinput.limitfield + 1);
              goto next_char;
            }
            break;
          case 38:
            {
              curinput.locfield = (curinput.limitfield + 1);
              curcs = parloc;
              curcmd = eqtb[curcs].hh.b0;
              curchr = eqtb[curcs].hh.rh;
              if (curcmd >= 113) {
                checkoutervalidity();
              }
            }
            break;
          case 2:
            alignstate = (alignstate + 1);
            break;
          case 18:
          case 34:
            {
              curinput.statefield = 1;
              alignstate = (alignstate + 1);
            }
            break;
          case 3:
            alignstate = (alignstate - 1);
            break;
          case 19:
          case 35:
            {
              curinput.statefield = 1;
              alignstate = (alignstate - 1);
            }
            break;
          case 20:
          case 21:
          case 23:
          case 25:
          case 28:
          case 29:
          case 36:
          case 37:
          case 39:
          case 41:
          case 44:
          case 45:
            curinput.statefield = 1;
            break;
          default:
            ;
            break;
          }
        }
      } else {
        {
          curinput.statefield = 33;
          if (curinput.namefield > 17) {
            {
              line = (line + 1);
              first = curinput.startfield;
              if (!forceeof) {
                {
                  if (inputln(&(inputfile[curinput.indexfield]), 1)) {
                    firmuptheline();
                  } else {
                    forceeof = 1;
                  }
                }
              }
              if (forceeof) {
                {
                  printchar(41);
                  openparens = (openparens - 1);
                  flush_output(termout);
                  forceeof = 0;
                  endfilereading();
                  checkoutervalidity();
                  goto restart;
                }
              }
              if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
                curinput.limitfield = (curinput.limitfield - 1);
              } else {
                buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
              }
              first = (curinput.limitfield + 1);
              curinput.locfield = curinput.startfield;
            }
          } else {
            {
              if (!(curinput.namefield == 0)) {
                {
                  curcmd = 0;
                  curchr = 0;
                  goto done;
                }
              }
              if (inputptr > 0) {
                {
                  endfilereading();
                  goto restart;
                }
              }
              if (selector < 18) {
                openlogfile();
              }
              if (interaction > 1) {
                {
                  if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
                    curinput.limitfield = (curinput.limitfield + 1);
                  }
                  if (curinput.limitfield == curinput.startfield) {
                    printnl(616);
                  }
                  println();
                  first = curinput.startfield;
                  {
                    print(42);
                    terminput();
                  }
                  curinput.limitfield = last;
                  if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
                    curinput.limitfield = (curinput.limitfield - 1);
                  } else {
                    buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
                  }
                  first = (curinput.limitfield + 1);
                  curinput.locfield = curinput.startfield;
                }
              } else {
                fatalerror(617);
              }
            }
          }
          {
            if (interrupt != 0) {
              pauseforinstructions();
            }
          }
          goto next_char;
        }
      }
    }
  } else {
    if (curinput.locfield != 0) {
      {
        t = mem[curinput.locfield].hh.lh;
        curinput.locfield = mem[curinput.locfield].hh.rh;
        if (t >= 4095) {
          {
            curcs = (t - 4095);
            curcmd = eqtb[curcs].hh.b0;
            curchr = eqtb[curcs].hh.rh;
            if (curcmd >= 113) {
              if (curcmd == 116) {
                {
                  curcs = (mem[curinput.locfield].hh.lh - 4095);
                  curinput.locfield = 0;
                  curcmd = eqtb[curcs].hh.b0;
                  curchr = eqtb[curcs].hh.rh;
                  if (curcmd > 100) {
                    {
                      curcmd = 0;
                      curchr = 257;
                    }
                  }
                }
              } else {
                checkoutervalidity();
              }
            }
          }
        } else {
          {
            curcmd = (t / 256);
            curchr = (t % 256);
            switch (curcmd) {
            case 1:
              alignstate = (alignstate + 1);
              break;
            case 2:
              alignstate = (alignstate - 1);
              break;
            case 5:
              {
                begintokenlist(paramstack[((curinput.limitfield + curchr) - 1)], 0);
                goto restart;
              }
              break;
            default:
              ;
              break;
            }
          }
        }
      }
    } else {
      {
        endtokenlist();
        goto restart;
      }
    }
  }
  if (curcmd <= 5) {
    if (curcmd >= 4) {
      if (alignstate == 0) {
        {
          if ((scannerstatus == 4) || (curalign == 0)) {
            fatalerror(595);
          }
          curcmd = mem[(curalign + 5)].hh.lh;
          mem[(curalign + 5)].hh.lh = curchr;
          if (curcmd == 63) {
            begintokenlist(29990, 2);
          } else {
            begintokenlist(mem[(curalign + 2)].cint, 2);
          }
          alignstate = 1000000;
          goto restart;
        }
      }
    }
  }
  done:
  ;
#ifdef TEX_DEBUG
  fprintf(stderr, "DEBUG token: cs=%u cmd=%u chr=%u hash=%u\n",
          curcs, curcmd, curchr, curcs ? hash[curcs].rh : 0);
#endif
}


/* §340 — firmuptheline (TeX.p:1420) */
void firmuptheline()
{
  int k = 0;
  curinput.limitfield = last;
  if (eqtb[pausing_code].cint > 0) {
    if (interaction > 1) {
      {
        println();
        if (curinput.startfield < curinput.limitfield) {
          for (k = curinput.startfield; k <= (curinput.limitfield - 1); ++k) {
            print(buffer[k]);
          }
        }
        first = curinput.limitfield;
        {
          print(618);
          terminput();
        }
        if (last > first) {
          {
            for (k = first; k <= (last - 1); ++k) {
              buffer[((k + curinput.startfield) - first)] = buffer[k];
            }
            curinput.limitfield = ((curinput.startfield + last) - first);
          }
        }
      }
    }
  }
}


/* §78 — gettoken (TeX.p:369) */
void gettoken()
{
  nonewcontrolsequence = 0;
  getnext();
  nonewcontrolsequence = 1;
  if (curcs == 0) {
    curtok = ((curcmd * 256) + curchr);
  } else {
    curtok = (4095 + curcs);
  }
}
