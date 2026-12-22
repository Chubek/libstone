#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 9e — MACRO EXPANSION (TeX.p §390-§400)
   ══════════════════════════════════════════════════════════════════ */

/* §389 — macrocall (TeX.p:1549) */
void macrocall()
{
  uint16_t r = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t s = 0;
  uint16_t t = 0;
  uint16_t u = 0;
  uint16_t v = 0;
  uint16_t rbraceptr = 0;
  int n = 0;
  uint16_t unbalance = 0;
  uint16_t m = 0;
  uint16_t refcount = 0;
  int savescannerstatus = 0;
  uint16_t savewarningindex = 0;
  uint8_t matchchr = 0;
  savescannerstatus = scannerstatus;
  savewarningindex = warningindex;
  warningindex = curcs;
  refcount = curchr;
  r = mem[refcount].hh.rh;
  n = 0;
  if (eqtb[tracing_macros_code].cint > 0) {
    {
      begindiagnostic();
      println();
      printcs(warningindex);
      tokenshow(refcount);
      enddiagnostic(0);
    }
  }
  if (mem[r].hh.lh != 3584) {
    {
      scannerstatus = 3;
      unbalance = 0;
      longstate = eqtb[curcs].hh.b0;
      if (longstate >= 113) {
        longstate = (longstate - 2);
      }
      do {
        mem[hold_head].hh.rh = 0;
        if ((mem[r].hh.lh > 3583) || (mem[r].hh.lh < 3328)) {
          s = 0;
        } else {
          {
            matchchr = (mem[r].hh.lh - 3328);
            s = mem[r].hh.rh;
            r = s;
            p = 29997;
            m = 0;
          }
        }
        match_next:
        gettoken();
        if (curtok == mem[r].hh.lh) {
          {
            r = mem[r].hh.rh;
            if ((mem[r].hh.lh >= 3328) && (mem[r].hh.lh <= 3584)) {
              {
                if (curtok < 512) {
                  alignstate = (alignstate - 1);
                }
                goto text_matched;
              }
            } else {
              goto match_next;
            }
          }
        }
        if (s != r) {
          if (s == 0) {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(650);
              }
              sprintcs(warningindex);
              print(651);
              {
                helpptr = 4;
                helpline[3] = 652;
                helpline[2] = 653;
                helpline[1] = 654;
                helpline[0] = 655;
              }
              error();
              goto done;
            }
          } else {
            {
              t = s;
              do {
                {
                  q = getavail();
                  mem[p].hh.rh = q;
                  mem[q].hh.lh = mem[t].hh.lh;
                  p = q;
                }
                m = (m + 1);
                u = mem[t].hh.rh;
                v = s;
                while (1) {
                  {
                    if (u == r) {
                      if (curtok != mem[v].hh.lh) {
                        goto try_next_prefix;
                      } else {
                        {
                          r = mem[v].hh.rh;
                          goto match_next;
                        }
                      }
                    }
                    if (mem[u].hh.lh != mem[v].hh.lh) {
                      goto try_next_prefix;
                    }
                    u = mem[u].hh.rh;
                    v = mem[v].hh.rh;
                  }
                }
                try_next_prefix:
                t = mem[t].hh.rh;
              } while (!(t == r));
              r = s;
            }
          }
        }
        if (curtok == partoken) {
          if (longstate != 112) {
            {
              if (longstate == 111) {
                {
                  runaway();
                  {
                    if (interaction == 3) {
                      ;
                    }
                    printnl(262);
                    print(645);
                  }
                  sprintcs(warningindex);
                  print(646);
                  {
                    helpptr = 3;
                    helpline[2] = 647;
                    helpline[1] = 648;
                    helpline[0] = 649;
                  }
                  backerror();
                }
              }
              pstack[n] = mem[hold_head].hh.rh;
              alignstate = (alignstate - unbalance);
              for (m = 0; m <= n; ++m) {
                flushlist(pstack[m]);
              }
              goto done;
            }
          }
        }
        if (curtok < 768) {
          if (curtok < 512) {
            {
              unbalance = 1;
              while (1) {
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
                    mem[q].hh.lh = curtok;
                    p = q;
                  }
                  gettoken();
                  if (curtok == partoken) {
                    if (longstate != 112) {
                      {
                        if (longstate == 111) {
                          {
                            runaway();
                            {
                              if (interaction == 3) {
                                ;
                              }
                              printnl(262);
                              print(645);
                            }
                            sprintcs(warningindex);
                            print(646);
                            {
                              helpptr = 3;
                              helpline[2] = 647;
                              helpline[1] = 648;
                              helpline[0] = 649;
                            }
                            backerror();
                          }
                        }
                        pstack[n] = mem[hold_head].hh.rh;
                        alignstate = (alignstate - unbalance);
                        for (m = 0; m <= n; ++m) {
                          flushlist(pstack[m]);
                        }
                        goto done;
                      }
                    }
                  }
                  if (curtok < 768) {
                    if (curtok < 512) {
                      unbalance = (unbalance + 1);
                    } else {
                      {
                        unbalance = (unbalance - 1);
                        if (unbalance == 0) {
                          goto store_token;
                        }
                      }
                    }
                  }
                }
              }
              store_token:
              rbraceptr = p;
              {
                q = getavail();
                mem[p].hh.rh = q;
                mem[q].hh.lh = curtok;
                p = q;
              }
            }
          } else {
            {
              backinput();
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(637);
              }
              sprintcs(warningindex);
              print(638);
              {
                helpptr = 6;
                helpline[5] = 639;
                helpline[4] = 640;
                helpline[3] = 641;
                helpline[2] = 642;
                helpline[1] = 643;
                helpline[0] = 644;
              }
              alignstate = (alignstate + 1);
              longstate = 111;
              curtok = partoken;
              inserror();
              goto match_next;
            }
          }
        } else {
          {
            if (curtok == 2592) {
              if (mem[r].hh.lh <= 3584) {
                if (mem[r].hh.lh >= 3328) {
                  goto match_next;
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
        m = (m + 1);
        if (mem[r].hh.lh > 3584) {
          goto match_next;
        }
        if (mem[r].hh.lh < 3328) {
          goto match_next;
        }
        text_matched:
        if (s != 0) {
          {
            if ((m == 1) && (mem[p].hh.lh < 768)) {
              {
                mem[rbraceptr].hh.rh = 0;
                {
                  mem[p].hh.rh = avail;
                  avail = p;
                }
                p = mem[hold_head].hh.rh;
                pstack[n] = mem[p].hh.rh;
                {
                  mem[p].hh.rh = avail;
                  avail = p;
                }
              }
            } else {
              pstack[n] = mem[hold_head].hh.rh;
            }
            n = (n + 1);
            if (eqtb[tracing_macros_code].cint > 0) {
              {
                begindiagnostic();
                printnl(matchchr);
                printint(n);
                print(656);
                showtokenlist(pstack[(n - 1)], 0, 1000);
                enddiagnostic(0);
              }
            }
          }
        }
      } while (!(mem[r].hh.lh == 3584));
    }
  }
  while (((curinput.statefield == 0) && (curinput.locfield == 0)) && (curinput.indexfield != 2)) {
    endtokenlist();
  }
  begintokenlist(refcount, 5);
  curinput.namefield = warningindex;
  curinput.locfield = mem[r].hh.rh;
  if (n > 0) {
    {
      if ((paramptr + n) > maxparamstack) {
        {
          maxparamstack = (paramptr + n);
          if (maxparamstack > paramsize) {
            overflow(636, paramsize);
          }
        }
      }
      for (m = 0; m <= (n - 1); ++m) {
        paramstack[(paramptr + m)] = pstack[m];
      }
      paramptr = (paramptr + n);
    }
  }
  done:
  scannerstatus = savescannerstatus;
  warningindex = savewarningindex;
}


/* §379 — insertrelax (TeX.p:1624) */
void insertrelax()
{
  curtok = (4095 + curcs);
  backinput();
  curtok = 6716;
  backinput();
  curinput.indexfield = 4;
}


/* ══════════════════════════════════════════════════════════════════
   PART 9f — EXPANSION PRIMITIVES (TeX.p §366-§400)
   ══════════════════════════════════════════════════════════════════ */

/* §379 — expand (TeX.p:1629) */
void expand()
{
  uint16_t t = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int j = 0;
  int cvbackup = 0;
  int cvlbackup = 0;
  int radixbackup = 0;
  int cobackup = 0;
  uint16_t backupbackup = 0;
  int savescannerstatus = 0;
  cvbackup = curval;
  cvlbackup = curvallevel;
  radixbackup = radix;
  cobackup = curorder;
  backupbackup = mem[backup_head].hh.rh;
  if (curcmd < 111) {
    {
      if (eqtb[tracing_commands_code].cint > 1) {
        showcurcmdchr();
      }
      switch (curcmd) {
      case 110:
        {
          if (curmark[curchr] != 0) {
            begintokenlist(curmark[curchr], 14);
          }
        }
        break;
      case 102:
        {
          gettoken();
          t = curtok;
          gettoken();
          if (curcmd > 100) {
            expand();
          } else {
            backinput();
          }
          curtok = t;
          backinput();
        }
        break;
      case 103:
        {
          savescannerstatus = scannerstatus;
          scannerstatus = 0;
          gettoken();
          scannerstatus = savescannerstatus;
          t = curtok;
          backinput();
          if (t >= 4095) {
            {
              p = getavail();
              mem[p].hh.lh = 6718;
              mem[p].hh.rh = curinput.locfield;
              curinput.startfield = p;
              curinput.locfield = p;
            }
          }
        }
        break;
      case 107:
        {
          r = getavail();
          p = r;
          do {
            getxtoken();
            if (curcs == 0) {
              {
                q = getavail();
                mem[p].hh.rh = q;
                mem[q].hh.lh = curtok;
                p = q;
              }
            }
          } while (!(curcs != 0));
          if (curcmd != 67) {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(625);
              }
              printesc(505);
              print(626);
              {
                helpptr = 2;
                helpline[1] = 627;
                helpline[0] = 628;
              }
              backerror();
            }
          }
          j = first;
          p = mem[r].hh.rh;
          while (p != 0) {
            {
              if (j >= maxbufstack) {
                {
                  maxbufstack = (j + 1);
                  if (maxbufstack == bufsize) {
                    overflow(256, bufsize);
                  }
                }
              }
              buffer[j] = (mem[p].hh.lh % 256);
              j = (j + 1);
              p = mem[p].hh.rh;
            }
          }
          if (j > (first + 1)) {
            {
              nonewcontrolsequence = 0;
              curcs = idlookup(first, (j - first));
              nonewcontrolsequence = 1;
            }
          } else {
            if (j == first) {
              curcs = 513;
            } else {
              curcs = (257 + buffer[first]);
            }
          }
          flushlist(r);
          if (eqtb[curcs].hh.b0 == 101) {
            {
              eqdefine(curcs, 0, 256);
            }
          }
          curtok = (curcs + 4095);
          backinput();
        }
        break;
      case 108:
        convtoks();
        break;
      case 109:
        insthetoks();
        break;
      case 105:
        conditional();
        break;
      case 106:
        if (curchr > iflimit) {
          if (iflimit == 1) {
            insertrelax();
          } else {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(777);
              }
              printcmdchr(106, curchr);
              {
                helpptr = 1;
                helpline[0] = 778;
              }
              error();
            }
          }
        } else {
          {
            while (curchr != 2) {
              passtext();
            }
            {
              p = condptr;
              ifline = mem[(p + 1)].cint;
              curif = mem[p].hh.b1;
              iflimit = mem[p].hh.b0;
              condptr = mem[p].hh.rh;
              freenode(p, 2);
            }
          }
        }
        break;
      case 104:
        if (curchr > 0) {
          forceeof = 1;
        } else {
          if (nameinprogress) {
            insertrelax();
          } else {
            startinput();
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
            print(619);
          }
          {
            helpptr = 5;
            helpline[4] = 620;
            helpline[3] = 621;
            helpline[2] = 622;
            helpline[1] = 623;
            helpline[0] = 624;
          }
          error();
        }
        break;
      }
    }
  } else {
    if (curcmd < 115) {
      macrocall();
    } else {
      {
        curtok = 6715;
        backinput();
      }
    }
  }
  curval = cvbackup;
  curvallevel = cvlbackup;
  radix = radixbackup;
  curorder = cobackup;
  mem[backup_head].hh.rh = backupbackup;
}


/* §379 — getxtoken (TeX.p:1628) */
/* Like |gettoken|, but expand macros and conditionals until a nonexpandable
   token is found. */
void getxtoken()
{
  for (;;) {
    getnext();
    if (curcmd <= 100)
      break;
    if (curcmd >= 111) {
      if (curcmd < 115) {
        macrocall();
      } else {
        curcs = 2620;
        curcmd = 9;
        break;
      }
    } else {
      expand();
    }
  }
  if (curcs == 0)
    curtok = curcmd * 256 + curchr;
  else
    curtok = 4095 + curcs;
}


/* §381 — xtoken (TeX.p:1678) */
void xtoken()
{
  while (curcmd > 100) {
    {
      expand();
      getnext();
    }
  }
  if (curcs == 0) {
    curtok = ((curcmd * 256) + curchr);
  } else {
    curtok = (4095 + curcs);
  }
}
