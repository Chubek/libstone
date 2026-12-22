#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 13c — THE LINE-BREAKING ALGORITHM (TeX.p §860-§890)
   ══════════════════════════════════════════════════════════════════ */

/* §958 — linebreak (TeX.p:3973) */
void linebreak(int finalwidowpenalty)
{
  int autobreaking = 0;
  uint16_t prevp = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t prevs = 0;
  int f = 0;
  int j = 0;
  int c = 0;
  packbeginline = curlist.mlfield;
  mem[hold_head].hh.rh = mem[curlist.headfield].hh.rh;
  if (curlist.tailfield >= himemmin) {
    {
      mem[curlist.tailfield].hh.rh = newpenalty(10000);
      curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
  } else {
    if (mem[curlist.tailfield].hh.b0 != 10) {
      {
        mem[curlist.tailfield].hh.rh = newpenalty(10000);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
    } else {
      {
        mem[curlist.tailfield].hh.b0 = 12;
        deleteglueref(mem[(curlist.tailfield + 1)].hh.lh);
        flushnodelist(mem[(curlist.tailfield + 1)].hh.rh);
        mem[(curlist.tailfield + 1)].cint = 10000;
      }
    }
  }
  mem[curlist.tailfield].hh.rh = newparamglue(par_fill_skip_code);
  initcurlang = (curlist.pgfield % 65536);
  initlhyf = (curlist.pgfield / 4194304);
  initrhyf = ((curlist.pgfield / 65536) % 64);
  popnest();
  noshrinkerroryet = 1;
  if ((mem[eqtb[left_skip_code].hh.rh].hh.b1 != 0) && (mem[(eqtb[left_skip_code].hh.rh + 3)].cint != 0)) {
    {
      eqtb[left_skip_code].hh.rh = finiteshrink(eqtb[left_skip_code].hh.rh);
    }
  }
  if ((mem[eqtb[right_skip_code].hh.rh].hh.b1 != 0) && (mem[(eqtb[right_skip_code].hh.rh + 3)].cint != 0)) {
    {
      eqtb[right_skip_code].hh.rh = finiteshrink(eqtb[right_skip_code].hh.rh);
    }
  }
  q = eqtb[left_skip_code].hh.rh;
  r = eqtb[right_skip_code].hh.rh;
  background[1] = (mem[(q + 1)].cint + mem[(r + 1)].cint);
  background[2] = 0;
  background[3] = 0;
  background[4] = 0;
  background[5] = 0;
  background[(2 + mem[q].hh.b0)] = mem[(q + 2)].cint;
  background[(2 + mem[r].hh.b0)] = (background[(2 + mem[r].hh.b0)] + mem[(r + 2)].cint);
  background[6] = (mem[(q + 3)].cint + mem[(r + 3)].cint);
  minimumdemerits = 1073741823;
  minimaldemerits[3] = 1073741823;
  minimaldemerits[2] = 1073741823;
  minimaldemerits[1] = 1073741823;
  minimaldemerits[0] = 1073741823;
  if (eqtb[par_shape_loc].hh.rh == 0) {
    if (eqtb[hang_indent_code].cint == 0) {
      {
        lastspecialline = 0;
        secondwidth = eqtb[hsize_code].cint;
        secondindent = 0;
      }
    } else {
      {
        lastspecialline = abs(eqtb[hang_after_code].cint);
        if (eqtb[hang_after_code].cint < 0) {
          {
            firstwidth = (eqtb[hsize_code].cint - abs(eqtb[hang_indent_code].cint));
            if (eqtb[hang_indent_code].cint >= 0) {
              firstindent = eqtb[hang_indent_code].cint;
            } else {
              firstindent = 0;
            }
            secondwidth = eqtb[hsize_code].cint;
            secondindent = 0;
          }
        } else {
          {
            firstwidth = eqtb[hsize_code].cint;
            firstindent = 0;
            secondwidth = (eqtb[hsize_code].cint - abs(eqtb[hang_indent_code].cint));
            if (eqtb[hang_indent_code].cint >= 0) {
              secondindent = eqtb[hang_indent_code].cint;
            } else {
              secondindent = 0;
            }
          }
        }
      }
    }
  } else {
    {
      lastspecialline = (mem[eqtb[par_shape_loc].hh.rh].hh.lh - 1);
      secondwidth = mem[(eqtb[par_shape_loc].hh.rh + (2 * (lastspecialline + 1)))].cint;
      secondindent = mem[((eqtb[par_shape_loc].hh.rh + (2 * lastspecialline)) + 1)].cint;
    }
  }
  if (eqtb[looseness_code].cint == 0) {
    easyline = lastspecialline;
  } else {
    easyline = 65535;
  }
  threshold = eqtb[pretolerance_code].cint;
  if (threshold >= 0) {
    {
      secondpass = 0;
      finalpass = 0;
    }
  } else {
    {
      threshold = eqtb[tolerance_code].cint;
      secondpass = 1;
      finalpass = (eqtb[emergency_stretch_code].cint <= 0);
    }
  }
  while (1) {
    {
      if (threshold > 10000) {
        threshold = 10000;
      }
      if (secondpass) {
        {
          if (trienotready) {
            inittrie();
          }
          curlang = initcurlang;
          lhyf = initlhyf;
          rhyf = initrhyf;
        }
      }
      q = getnode(3);
      mem[q].hh.b0 = 0;
      mem[q].hh.b1 = 2;
      mem[q].hh.rh = 29993;
      mem[(q + 1)].hh.rh = 0;
      mem[(q + 1)].hh.lh = (curlist.pgfield + 1);
      mem[(q + 2)].cint = 0;
      mem[active_head].hh.rh = q;
      activewidth[1] = background[1];
      activewidth[2] = background[2];
      activewidth[3] = background[3];
      activewidth[4] = background[4];
      activewidth[5] = background[5];
      activewidth[6] = background[6];
      passive = 0;
      printednode = 29997;
      passnumber = 0;
      fontinshortdisplay = 0;
      curp = mem[hold_head].hh.rh;
      autobreaking = 1;
      prevp = curp;
      while ((curp != 0) && (mem[active_head].hh.rh != 29993)) {
        {
          if (curp >= himemmin) {
            {
              prevp = curp;
              do {
                f = mem[curp].hh.b0;
                activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[curp].hh.b1)].qqqq.b0)].cint);
                curp = mem[curp].hh.rh;
              } while (!(!(curp >= himemmin)));
            }
          }
          switch (mem[curp].hh.b0) {
          case 0:
          case 1:
          case 2:
            activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
            break;
          case 8:
            if (mem[curp].hh.b1 == 4) {
              {
                curlang = mem[(curp + 1)].hh.rh;
                lhyf = mem[(curp + 1)].hh.b0;
                rhyf = mem[(curp + 1)].hh.b1;
              }
            }
            break;
          case 10:
            {
              if (autobreaking) {
                {
                  if (prevp >= himemmin) {
                    trybreak(0, 0);
                  } else {
                    if (mem[prevp].hh.b0 < 9) {
                      trybreak(0, 0);
                    } else {
                      if ((mem[prevp].hh.b0 == 11) && (mem[prevp].hh.b1 != 1)) {
                        trybreak(0, 0);
                      }
                    }
                  }
                }
              }
              if ((mem[mem[(curp + 1)].hh.lh].hh.b1 != 0) && (mem[(mem[(curp + 1)].hh.lh + 3)].cint != 0)) {
                {
                  mem[(curp + 1)].hh.lh = finiteshrink(mem[(curp + 1)].hh.lh);
                }
              }
              q = mem[(curp + 1)].hh.lh;
              activewidth[1] = (activewidth[1] + mem[(q + 1)].cint);
              activewidth[(2 + mem[q].hh.b0)] = (activewidth[(2 + mem[q].hh.b0)] + mem[(q + 2)].cint);
              activewidth[6] = (activewidth[6] + mem[(q + 3)].cint);
              if (secondpass && autobreaking) {
                {
                  prevs = curp;
                  s = mem[prevs].hh.rh;
                  if (s != 0) {
                    {
                      while (1) {
                        {
                          if (s >= himemmin) {
                            {
                              c = (mem[s].hh.b1 - 0);
                              hf = mem[s].hh.b0;
                            }
                          } else {
                            if (mem[s].hh.b0 == 6) {
                              if (mem[(s + 1)].hh.rh == 0) {
                                goto next_input_node;
                              } else {
                                {
                                  q = mem[(s + 1)].hh.rh;
                                  c = (mem[q].hh.b1 - 0);
                                  hf = mem[q].hh.b0;
                                }
                              }
                            } else {
                              if ((mem[s].hh.b0 == 11) && (mem[s].hh.b1 == 0)) {
                                goto next_input_node;
                              } else {
                                if (mem[s].hh.b0 == 8) {
                                  {
                                    if (mem[s].hh.b1 == 4) {
                                      {
                                        curlang = mem[(s + 1)].hh.rh;
                                        lhyf = mem[(s + 1)].hh.b0;
                                        rhyf = mem[(s + 1)].hh.b1;
                                      }
                                    }
                                    goto next_input_node;
                                  }
                                } else {
                                  goto word_scan_done;
                                }
                              }
                            }
                          }
                          if (eqtb[lc_code_base + c].hh.rh != 0) {
                            if ((eqtb[lc_code_base + c].hh.rh == c) || (eqtb[uc_hyph_code].cint > 0)) {
                              goto word_found;
                            } else {
                              goto word_scan_done;
                            }
                          }
                          next_input_node:
                          prevs = s;
                          s = mem[prevs].hh.rh;
                        }
                      }
                      word_found:
                      hyfchar = hyphenchar[hf];
                      if (hyfchar < 0) {
                        goto word_scan_done;
                      }
                      if (hyfchar > 255) {
                        goto word_scan_done;
                      }
                      ha = prevs;
                      if ((lhyf + rhyf) > 63) {
                        goto word_scan_done;
                      }
                      hn = 0;
                      while (1) {
                        {
                          if (s >= himemmin) {
                            {
                              if (mem[s].hh.b0 != hf) {
                                goto word_collected;
                              }
                              hyfbchar = mem[s].hh.b1;
                              c = (hyfbchar - 0);
                              if (eqtb[lc_code_base + c].hh.rh == 0) {
                                goto word_collected;
                              }
                              if (hn == 63) {
                                goto word_collected;
                              }
                              hb = s;
                              hn = (hn + 1);
                              hu[hn] = c;
                              hc[hn] = eqtb[lc_code_base + c].hh.rh;
                              hyfbchar = 256;
                            }
                          } else {
                            if (mem[s].hh.b0 == 6) {
                              {
                                if (mem[(s + 1)].hh.b0 != hf) {
                                  goto word_collected;
                                }
                                j = hn;
                                q = mem[(s + 1)].hh.rh;
                                if (q > 0) {
                                  hyfbchar = mem[q].hh.b1;
                                }
                                while (q > 0) {
                                  {
                                    c = (mem[q].hh.b1 - 0);
                                    if (eqtb[lc_code_base + c].hh.rh == 0) {
                                      goto word_collected;
                                    }
                                    if (j == 63) {
                                      goto word_collected;
                                    }
                                    j = (j + 1);
                                    hu[j] = c;
                                    hc[j] = eqtb[lc_code_base + c].hh.rh;
                                    q = mem[q].hh.rh;
                                  }
                                }
                                hb = s;
                                hn = j;
                                if (odd(mem[s].hh.b1)) {
                                  hyfbchar = fontbchar[hf];
                                } else {
                                  hyfbchar = 256;
                                }
                              }
                            } else {
                              if ((mem[s].hh.b0 == 11) && (mem[s].hh.b1 == 0)) {
                                {
                                  hb = s;
                                  hyfbchar = fontbchar[hf];
                                }
                              } else {
                                goto word_collected;
                              }
                            }
                          }
                          s = mem[s].hh.rh;
                        }
                      }
                      word_collected:
                      ;
                      if (hn < (lhyf + rhyf)) {
                        goto word_scan_done;
                      }
                      while (1) {
                        {
                          if (!(s >= himemmin)) {
                            switch (mem[s].hh.b0) {
                            case 6:
                              ;
                              break;
                            case 11:
                              if (mem[s].hh.b1 != 0) {
                                goto hyphenate_word;
                              }
                              break;
                            case 8:
                            case 10:
                            case 12:
                            case 3:
                            case 5:
                            case 4:
                              goto hyphenate_word;
                              break;
                            default:
                              goto word_scan_done;
                              break;
                            }
                          }
                          s = mem[s].hh.rh;
                        }
                      }
                      hyphenate_word:
                      ;
                      hyphenate();
                    }
                  }
                  word_scan_done:
                  ;
                }
              }
            }
            break;
          case 11:
            if (mem[curp].hh.b1 == 1) {
              {
                if ((!(mem[curp].hh.rh >= himemmin)) && autobreaking) {
                  if (mem[mem[curp].hh.rh].hh.b0 == 10) {
                    trybreak(0, 0);
                  }
                }
                activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
              }
            } else {
              activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
            }
            break;
          case 6:
            {
              f = mem[(curp + 1)].hh.b0;
              activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(curp + 1)].hh.b1)].qqqq.b0)].cint);
            }
            break;
          case 7:
            {
              s = mem[(curp + 1)].hh.lh;
              discwidth = 0;
              if (s == 0) {
                trybreak(eqtb[ex_hyphen_penalty_code].cint, 1);
              } else {
                {
                  do {
                    if (s >= himemmin) {
                      {
                        f = mem[s].hh.b0;
                        discwidth = (discwidth + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[s].hh.b1)].qqqq.b0)].cint);
                      }
                    } else {
                      switch (mem[s].hh.b0) {
                      case 6:
                        {
                          f = mem[(s + 1)].hh.b0;
                          discwidth = (discwidth + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(s + 1)].hh.b1)].qqqq.b0)].cint);
                        }
                        break;
                      case 0:
                      case 1:
                      case 2:
                      case 11:
                        discwidth = (discwidth + mem[(s + 1)].cint);
                        break;
                      default:
                        confusion(937);
                        break;
                      }
                    }
                    s = mem[s].hh.rh;
                  } while (!(s == 0));
                  activewidth[1] = (activewidth[1] + discwidth);
                  trybreak(eqtb[hyphen_penalty_code].cint, 1);
                  activewidth[1] = (activewidth[1] - discwidth);
                }
              }
              r = mem[curp].hh.b1;
              s = mem[curp].hh.rh;
              while (r > 0) {
                {
                  if (s >= himemmin) {
                    {
                      f = mem[s].hh.b0;
                      activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[s].hh.b1)].qqqq.b0)].cint);
                    }
                  } else {
                    switch (mem[s].hh.b0) {
                    case 6:
                      {
                        f = mem[(s + 1)].hh.b0;
                        activewidth[1] = (activewidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(s + 1)].hh.b1)].qqqq.b0)].cint);
                      }
                      break;
                    case 0:
                    case 1:
                    case 2:
                    case 11:
                      activewidth[1] = (activewidth[1] + mem[(s + 1)].cint);
                      break;
                    default:
                      confusion(938);
                      break;
                    }
                  }
                  r = (r - 1);
                  s = mem[s].hh.rh;
                }
              }
              prevp = curp;
              curp = s;
              goto continue_scan;
            }
            break;
          case 9:
            {
              autobreaking = (mem[curp].hh.b1 == 1);
              {
                if ((!(mem[curp].hh.rh >= himemmin)) && autobreaking) {
                  if (mem[mem[curp].hh.rh].hh.b0 == 10) {
                    trybreak(0, 0);
                  }
                }
                activewidth[1] = (activewidth[1] + mem[(curp + 1)].cint);
              }
            }
            break;
          case 12:
            trybreak(mem[(curp + 1)].cint, 0);
            break;
          case 4:
          case 3:
          case 5:
            ;
            break;
          default:
            confusion(936);
            break;
          }
          prevp = curp;
          curp = mem[curp].hh.rh;
          continue_scan:
          ;
        }
      }
      if (curp == 0) {
        {
          trybreak((-10000), 1);
          if (mem[active_head].hh.rh != 29993) {
            {
              r = mem[active_head].hh.rh;
              fewestdemerits = 1073741823;
              do {
                if (mem[r].hh.b0 != 2) {
                  if (mem[(r + 2)].cint < fewestdemerits) {
                    {
                      fewestdemerits = mem[(r + 2)].cint;
                      bestbet = r;
                    }
                  }
                }
                r = mem[r].hh.rh;
              } while (!(r == 29993));
              bestline = mem[(bestbet + 1)].hh.lh;
              if (eqtb[looseness_code].cint == 0) {
                goto done;
              }
              {
                r = mem[active_head].hh.rh;
                actuallooseness = 0;
                do {
                  if (mem[r].hh.b0 != 2) {
                    {
                      linediff = (mem[(r + 1)].hh.lh - bestline);
                      if (((linediff < actuallooseness) && (eqtb[looseness_code].cint <= linediff)) || ((linediff > actuallooseness) && (eqtb[looseness_code].cint >= linediff))) {
                        {
                          bestbet = r;
                          actuallooseness = linediff;
                          fewestdemerits = mem[(r + 2)].cint;
                        }
                      } else {
                        if ((linediff == actuallooseness) && (mem[(r + 2)].cint < fewestdemerits)) {
                          {
                            bestbet = r;
                            fewestdemerits = mem[(r + 2)].cint;
                          }
                        }
                      }
                    }
                  }
                  r = mem[r].hh.rh;
                } while (!(r == 29993));
                bestline = mem[(bestbet + 1)].hh.lh;
              }
              if ((actuallooseness == eqtb[looseness_code].cint) || finalpass) {
                goto done;
              }
            }
          }
        }
      }
      q = mem[active_head].hh.rh;
      while (q != 29993) {
        {
          curp = mem[q].hh.rh;
          if (mem[q].hh.b0 == 2) {
            freenode(q, 7);
          } else {
            freenode(q, 3);
          }
          q = curp;
        }
      }
      q = passive;
      while (q != 0) {
        {
          curp = mem[q].hh.rh;
          freenode(q, 2);
          q = curp;
        }
      }
      if (!secondpass) {
        {
          threshold = eqtb[tolerance_code].cint;
          secondpass = 1;
          finalpass = (eqtb[emergency_stretch_code].cint <= 0);
        }
      } else {
        {
          background[2] = (background[2] + eqtb[emergency_stretch_code].cint);
          finalpass = 1;
        }
      }
    }
  }
  done:
  ;
  postlinebreak(finalwidowpenalty);
  q = mem[active_head].hh.rh;
  while (q != 29993) {
    {
      curp = mem[q].hh.rh;
      if (mem[q].hh.b0 == 2) {
        freenode(q, 7);
      } else {
        freenode(q, 3);
      }
      q = curp;
    }
  }
  q = passive;
  while (q != 0) {
    {
      curp = mem[q].hh.rh;
      freenode(q, 2);
      q = curp;
    }
  }
  packbeginline = 0;
}


/* §934 — newhyphexceptions (TeX.p:4151) */
void newhyphexceptions()
{
  int n = 0;
  int j = 0;
  int h = 0;
  int k = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int s = 0;
  int t = 0;
  int u = 0;
  int v = 0;
  scanleftbrace();
  if (eqtb[language_code].cint <= 0) {
    curlang = 0;
  } else {
    if (eqtb[language_code].cint > 255) {
      curlang = 0;
    } else {
      curlang = eqtb[language_code].cint;
    }
  }
  n = 0;
  p = 0;
  while (1) {
    {
      getxtoken();
      dispatch:
      switch (curcmd) {
      case 11:
      case 12:
      case 68:
        if (curchr == 45) {
          {
            if (n < 63) {
              {
                q = getavail();
                mem[q].hh.rh = p;
                mem[q].hh.lh = n;
                p = q;
              }
            }
          }
        } else {
          {
            if (eqtb[lc_code_base + curchr].hh.rh == 0) {
              {
                {
                  if (interaction == 3) {
                    ;
                  }
                  printnl(262);
                  print(945);
                }
                {
                  helpptr = 2;
                  helpline[1] = 946;
                  helpline[0] = 947;
                }
                error();
              }
            } else {
              if (n < 63) {
                {
                  n = (n + 1);
                  hc[n] = eqtb[lc_code_base + curchr].hh.rh;
                }
              }
            }
          }
        }
        break;
      case 16:
        {
          scancharnum();
          curchr = curval;
          curcmd = 68;
          goto dispatch;
        }
        break;
      case 10:
      case 2:
        {
          if (n > 1) {
            {
              n = (n + 1);
              hc[n] = curlang;
              {
                if ((poolptr + n) > poolsize) {
                  overflow(257, (poolsize - initpoolptr));
                }
              }
              h = 0;
              for (j = 1; j <= n; ++j) {
                {
                  h = (((h + h) + hc[j]) % 307);
                  {
                    strpool[poolptr] = hc[j];
                    poolptr = (poolptr + 1);
                  }
                }
              }
              s = makestring();
              if (hyphcount == 307) {
                overflow(948, 307);
              }
              hyphcount = (hyphcount + 1);
              while (hyphword[h] != 0) {
                {
                  k = hyphword[h];
                  if ((strstart[(k + 1)] - strstart[k]) < (strstart[(s + 1)] - strstart[s])) {
                    goto store_exception;
                  }
                  if ((strstart[(k + 1)] - strstart[k]) > (strstart[(s + 1)] - strstart[s])) {
                    goto next_slot;
                  }
                  u = strstart[k];
                  v = strstart[s];
                  do {
                    if (strpool[u] < strpool[v]) {
                      goto store_exception;
                    }
                    if (strpool[u] > strpool[v]) {
                      goto next_slot;
                    }
                    u = (u + 1);
                    v = (v + 1);
                  } while (!(u == strstart[(k + 1)]));
                  store_exception:
                  q = hyphlist[h];
                  hyphlist[h] = p;
                  p = q;
                  t = hyphword[h];
                  hyphword[h] = s;
                  s = t;
                  next_slot:
                  ;
                  if (h > 0) {
                    h = (h - 1);
                  } else {
                    h = 307;
                  }
                }
              }
              hyphword[h] = s;
              hyphlist[h] = p;
            }
          }
          if (curcmd == 2) {
            goto done;
          }
          n = 0;
          p = 0;
        }
        break;
      default:
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(680);
          }
          printesc(941);
          print(942);
          {
            helpptr = 2;
            helpline[1] = 943;
            helpline[0] = 944;
          }
          error();
        }
        break;
      }
    }
  }
  done:
  ;
}
