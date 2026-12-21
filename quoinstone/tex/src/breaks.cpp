#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 13 — THE PARAGRAPH BUILDER: LINE BREAKING (TeX.p §800-§890)
   ══════════════════════════════════════════════════════════════════ */

/* §829 — trybreak (TeX.p:3504) */
void trybreak(int pi, int breaktype)
{
  uint16_t r = 0;
  uint16_t prevr = 0;
  uint16_t oldl = 0;
  int nobreakyet = 0;
  uint16_t prevprevr = 0;
  uint16_t s = 0;
  uint16_t q = 0;
  uint16_t v = 0;
  int t = 0;
  int f = 0;
  uint16_t l = 0;
  int noderstaysactive = 0;
  int linewidth = 0;
  int fitclass = 0;
  uint16_t b = 0;
  int d = 0;
  int artificialdemerits = 0;
  int shortfall = 0;
  if (abs(pi) >= 10000) {
    if (pi > 0) {
      goto done;
    } else {
      pi = (-10000);
    }
  }
  nobreakyet = 1;
  prevr = 29993;
  oldl = 0;
  curactivewidth[1] = activewidth[1];
  curactivewidth[2] = activewidth[2];
  curactivewidth[3] = activewidth[3];
  curactivewidth[4] = activewidth[4];
  curactivewidth[5] = activewidth[5];
  curactivewidth[6] = activewidth[6];
  while (1) {
    {
      next_active_node:
      r = mem[prevr].hh.rh;
      if (mem[r].hh.b0 == 2) {
        {
          curactivewidth[1] = (curactivewidth[1] + mem[(r + 1)].cint);
          curactivewidth[2] = (curactivewidth[2] + mem[(r + 2)].cint);
          curactivewidth[3] = (curactivewidth[3] + mem[(r + 3)].cint);
          curactivewidth[4] = (curactivewidth[4] + mem[(r + 4)].cint);
          curactivewidth[5] = (curactivewidth[5] + mem[(r + 5)].cint);
          curactivewidth[6] = (curactivewidth[6] + mem[(r + 6)].cint);
          prevprevr = prevr;
          prevr = r;
          goto next_active_node;
        }
      }
      {
        l = mem[(r + 1)].hh.lh;
        if (l > oldl) {
          {
            if ((minimumdemerits < 1073741823) && ((oldl != easyline) || (r == 29993))) {
              {
                if (nobreakyet) {
                  {
                    nobreakyet = 0;
                    breakwidth[1] = background[1];
                    breakwidth[2] = background[2];
                    breakwidth[3] = background[3];
                    breakwidth[4] = background[4];
                    breakwidth[5] = background[5];
                    breakwidth[6] = background[6];
                    s = curp;
                    if (breaktype > 0) {
                      if (curp != 0) {
                        {
                          t = mem[curp].hh.b1;
                          v = curp;
                          s = mem[(curp + 1)].hh.rh;
                          while (t > 0) {
                            {
                              t = (t - 1);
                              v = mem[v].hh.rh;
                              if (v >= himemmin) {
                                {
                                  f = mem[v].hh.b0;
                                  breakwidth[1] = (breakwidth[1] - fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[v].hh.b1)].qqqq.b0)].cint);
                                }
                              } else {
                                switch (mem[v].hh.b0) {
                                case 6:
                                  {
                                    f = mem[(v + 1)].hh.b0;
                                    breakwidth[1] = (breakwidth[1] - fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(v + 1)].hh.b1)].qqqq.b0)].cint);
                                  }
                                  break;
                                case 0:
                                case 1:
                                case 2:
                                case 11:
                                  breakwidth[1] = (breakwidth[1] - mem[(v + 1)].cint);
                                  break;
                                default:
                                  confusion(923);
                                  break;
                                }
                              }
                            }
                          }
                          while (s != 0) {
                            {
                              if (s >= himemmin) {
                                {
                                  f = mem[s].hh.b0;
                                  breakwidth[1] = (breakwidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[s].hh.b1)].qqqq.b0)].cint);
                                }
                              } else {
                                switch (mem[s].hh.b0) {
                                case 6:
                                  {
                                    f = mem[(s + 1)].hh.b0;
                                    breakwidth[1] = (breakwidth[1] + fontinfo[(widthbase[f] + fontinfo[(charbase[f] + mem[(s + 1)].hh.b1)].qqqq.b0)].cint);
                                  }
                                  break;
                                case 0:
                                case 1:
                                case 2:
                                case 11:
                                  breakwidth[1] = (breakwidth[1] + mem[(s + 1)].cint);
                                  break;
                                default:
                                  confusion(924);
                                  break;
                                }
                              }
                              s = mem[s].hh.rh;
                            }
                          }
                          breakwidth[1] = (breakwidth[1] + discwidth);
                          if (mem[(curp + 1)].hh.rh == 0) {
                            s = mem[v].hh.rh;
                          }
                        }
                      }
                    }
                    while (s != 0) {
                      {
                        if (s >= himemmin) {
                          goto widths_done;
                        }
                        switch (mem[s].hh.b0) {
                        case 10:
                          {
                            v = mem[(s + 1)].hh.lh;
                            breakwidth[1] = (breakwidth[1] - mem[(v + 1)].cint);
                            breakwidth[(2 + mem[v].hh.b0)] = (breakwidth[(2 + mem[v].hh.b0)] - mem[(v + 2)].cint);
                            breakwidth[6] = (breakwidth[6] - mem[(v + 3)].cint);
                          }
                          break;
                        case 12:
                          ;
                          break;
                        case 9:
                          breakwidth[1] = (breakwidth[1] - mem[(s + 1)].cint);
                          break;
                        case 11:
                          if (mem[s].hh.b1 != 1) {
                            goto widths_done;
                          } else {
                            breakwidth[1] = (breakwidth[1] - mem[(s + 1)].cint);
                          }
                          break;
                        default:
                          goto widths_done;
                          break;
                        }
                        s = mem[s].hh.rh;
                      }
                    }
                    widths_done:
                    ;
                  }
                }
                if (mem[prevr].hh.b0 == 2) {
                  {
                    mem[(prevr + 1)].cint = ((mem[(prevr + 1)].cint - curactivewidth[1]) + breakwidth[1]);
                    mem[(prevr + 2)].cint = ((mem[(prevr + 2)].cint - curactivewidth[2]) + breakwidth[2]);
                    mem[(prevr + 3)].cint = ((mem[(prevr + 3)].cint - curactivewidth[3]) + breakwidth[3]);
                    mem[(prevr + 4)].cint = ((mem[(prevr + 4)].cint - curactivewidth[4]) + breakwidth[4]);
                    mem[(prevr + 5)].cint = ((mem[(prevr + 5)].cint - curactivewidth[5]) + breakwidth[5]);
                    mem[(prevr + 6)].cint = ((mem[(prevr + 6)].cint - curactivewidth[6]) + breakwidth[6]);
                  }
                } else {
                  if (prevr == 29993) {
                    {
                      activewidth[1] = breakwidth[1];
                      activewidth[2] = breakwidth[2];
                      activewidth[3] = breakwidth[3];
                      activewidth[4] = breakwidth[4];
                      activewidth[5] = breakwidth[5];
                      activewidth[6] = breakwidth[6];
                    }
                  } else {
                    {
                      q = getnode(7);
                      mem[q].hh.rh = r;
                      mem[q].hh.b0 = 2;
                      mem[q].hh.b1 = 0;
                      mem[(q + 1)].cint = (breakwidth[1] - curactivewidth[1]);
                      mem[(q + 2)].cint = (breakwidth[2] - curactivewidth[2]);
                      mem[(q + 3)].cint = (breakwidth[3] - curactivewidth[3]);
                      mem[(q + 4)].cint = (breakwidth[4] - curactivewidth[4]);
                      mem[(q + 5)].cint = (breakwidth[5] - curactivewidth[5]);
                      mem[(q + 6)].cint = (breakwidth[6] - curactivewidth[6]);
                      mem[prevr].hh.rh = q;
                      prevprevr = prevr;
                      prevr = q;
                    }
                  }
                }
                if (abs(eqtb[adj_demerits_code].cint) >= (1073741823 - minimumdemerits)) {
                  minimumdemerits = 1073741822;
                } else {
                  minimumdemerits = (minimumdemerits + abs(eqtb[adj_demerits_code].cint));
                }
                for (fitclass = 0; fitclass <= 3; ++fitclass) {
                  {
                    if (minimaldemerits[fitclass] <= minimumdemerits) {
                      {
                        q = getnode(2);
                        mem[q].hh.rh = passive;
                        passive = q;
                        mem[(q + 1)].hh.rh = curp;
                        mem[(q + 1)].hh.lh = bestplace[fitclass];
                        q = getnode(3);
                        mem[(q + 1)].hh.rh = passive;
                        mem[(q + 1)].hh.lh = (bestplline[fitclass] + 1);
                        mem[q].hh.b1 = fitclass;
                        mem[q].hh.b0 = breaktype;
                        mem[(q + 2)].cint = minimaldemerits[fitclass];
                        mem[q].hh.rh = r;
                        mem[prevr].hh.rh = q;
                        prevr = q;
                      }
                    }
                    minimaldemerits[fitclass] = 1073741823;
                  }
                }
                minimumdemerits = 1073741823;
                if (r != 29993) {
                  {
                    q = getnode(7);
                    mem[q].hh.rh = r;
                    mem[q].hh.b0 = 2;
                    mem[q].hh.b1 = 0;
                    mem[(q + 1)].cint = (curactivewidth[1] - breakwidth[1]);
                    mem[(q + 2)].cint = (curactivewidth[2] - breakwidth[2]);
                    mem[(q + 3)].cint = (curactivewidth[3] - breakwidth[3]);
                    mem[(q + 4)].cint = (curactivewidth[4] - breakwidth[4]);
                    mem[(q + 5)].cint = (curactivewidth[5] - breakwidth[5]);
                    mem[(q + 6)].cint = (curactivewidth[6] - breakwidth[6]);
                    mem[prevr].hh.rh = q;
                    prevprevr = prevr;
                    prevr = q;
                  }
                }
              }
            }
            if (r == 29993) {
              goto done;
            }
            if (l > easyline) {
              {
                linewidth = secondwidth;
                oldl = 65534;
              }
            } else {
              {
                oldl = l;
                if (l > lastspecialline) {
                  linewidth = secondwidth;
                } else {
                  if (eqtb[par_shape_loc].hh.rh == 0) {
                    linewidth = firstwidth;
                  } else {
                    linewidth = mem[(eqtb[par_shape_loc].hh.rh + (2 * l))].cint;
                  }
                }
              }
            }
          }
        }
      }
      {
        artificialdemerits = 0;
        shortfall = (linewidth - curactivewidth[1]);
        if (shortfall > 0) {
          if (((curactivewidth[3] != 0) || (curactivewidth[4] != 0)) || (curactivewidth[5] != 0)) {
            {
              b = 0;
              fitclass = 2;
            }
          } else {
            {
              if (shortfall > 7230584) {
                if (curactivewidth[2] < 1663497) {
                  {
                    b = 10000;
                    fitclass = 0;
                    goto fit_class_ready;
                  }
                }
              }
              b = badness(shortfall, curactivewidth[2]);
              if (b > 12) {
                if (b > 99) {
                  fitclass = 0;
                } else {
                  fitclass = 1;
                }
              } else {
                fitclass = 2;
              }
              fit_class_ready:
              ;
            }
          }
        } else {
          {
            if ((-shortfall) > curactivewidth[6]) {
              b = 10001;
            } else {
              b = badness((-shortfall), curactivewidth[6]);
            }
            if (b > 12) {
              fitclass = 3;
            } else {
              fitclass = 2;
            }
          }
        }
        if ((b > 10000) || (pi == (-10000))) {
          {
            if (((finalpass && (minimumdemerits == 1073741823)) && (mem[r].hh.rh == 29993)) && (prevr == 29993)) {
              artificialdemerits = 1;
            } else {
              if (b > threshold) {
                goto delete_node;
              }
            }
            noderstaysactive = 0;
          }
        } else {
          {
            prevr = r;
            if (b > threshold) {
              goto next_active_node;
            }
            noderstaysactive = 1;
          }
        }
        if (artificialdemerits) {
          d = 0;
        } else {
          {
            d = (eqtb[line_penalty_code].cint + b);
            if (abs(d) >= 10000) {
              d = 100000000;
            } else {
              d = (d * d);
            }
            if (pi != 0) {
              if (pi > 0) {
                d = (d + (pi * pi));
              } else {
                if (pi > (-10000)) {
                  d = (d - (pi * pi));
                }
              }
            }
            if ((breaktype == 1) && (mem[r].hh.b0 == 1)) {
              if (curp != 0) {
                d = (d + eqtb[double_hyphen_demerits_code].cint);
              } else {
                d = (d + eqtb[final_hyphen_demerits_code].cint);
              }
            }
            if (abs(fitclass - mem[r].hh.b1) > 1) {
              d = (d + eqtb[adj_demerits_code].cint);
            }
          }
        }
        d = (d + mem[(r + 2)].cint);
        if (d <= minimaldemerits[fitclass]) {
          {
            minimaldemerits[fitclass] = d;
            bestplace[fitclass] = mem[(r + 1)].hh.rh;
            bestplline[fitclass] = l;
            if (d < minimumdemerits) {
              minimumdemerits = d;
            }
          }
        }
        if (noderstaysactive) {
          goto next_active_node;
        }
        delete_node:
        mem[prevr].hh.rh = mem[r].hh.rh;
        freenode(r, 3);
        if (prevr == 29993) {
          {
            r = mem[active_head].hh.rh;
            if (mem[r].hh.b0 == 2) {
              {
                activewidth[1] = (activewidth[1] + mem[(r + 1)].cint);
                activewidth[2] = (activewidth[2] + mem[(r + 2)].cint);
                activewidth[3] = (activewidth[3] + mem[(r + 3)].cint);
                activewidth[4] = (activewidth[4] + mem[(r + 4)].cint);
                activewidth[5] = (activewidth[5] + mem[(r + 5)].cint);
                activewidth[6] = (activewidth[6] + mem[(r + 6)].cint);
                curactivewidth[1] = activewidth[1];
                curactivewidth[2] = activewidth[2];
                curactivewidth[3] = activewidth[3];
                curactivewidth[4] = activewidth[4];
                curactivewidth[5] = activewidth[5];
                curactivewidth[6] = activewidth[6];
                mem[active_head].hh.rh = mem[r].hh.rh;
                freenode(r, 7);
              }
            }
          }
        } else {
          if (mem[prevr].hh.b0 == 2) {
            {
              r = mem[prevr].hh.rh;
              if (r == 29993) {
                {
                  curactivewidth[1] = (curactivewidth[1] - mem[(prevr + 1)].cint);
                  curactivewidth[2] = (curactivewidth[2] - mem[(prevr + 2)].cint);
                  curactivewidth[3] = (curactivewidth[3] - mem[(prevr + 3)].cint);
                  curactivewidth[4] = (curactivewidth[4] - mem[(prevr + 4)].cint);
                  curactivewidth[5] = (curactivewidth[5] - mem[(prevr + 5)].cint);
                  curactivewidth[6] = (curactivewidth[6] - mem[(prevr + 6)].cint);
                  mem[prevprevr].hh.rh = 29993;
                  freenode(prevr, 7);
                  prevr = prevprevr;
                }
              } else {
                if (mem[r].hh.b0 == 2) {
                  {
                    curactivewidth[1] = (curactivewidth[1] + mem[(r + 1)].cint);
                    curactivewidth[2] = (curactivewidth[2] + mem[(r + 2)].cint);
                    curactivewidth[3] = (curactivewidth[3] + mem[(r + 3)].cint);
                    curactivewidth[4] = (curactivewidth[4] + mem[(r + 4)].cint);
                    curactivewidth[5] = (curactivewidth[5] + mem[(r + 5)].cint);
                    curactivewidth[6] = (curactivewidth[6] + mem[(r + 6)].cint);
                    mem[(prevr + 1)].cint = (mem[(prevr + 1)].cint + mem[(r + 1)].cint);
                    mem[(prevr + 2)].cint = (mem[(prevr + 2)].cint + mem[(r + 2)].cint);
                    mem[(prevr + 3)].cint = (mem[(prevr + 3)].cint + mem[(r + 3)].cint);
                    mem[(prevr + 4)].cint = (mem[(prevr + 4)].cint + mem[(r + 4)].cint);
                    mem[(prevr + 5)].cint = (mem[(prevr + 5)].cint + mem[(r + 5)].cint);
                    mem[(prevr + 6)].cint = (mem[(prevr + 6)].cint + mem[(r + 6)].cint);
                    mem[prevr].hh.rh = mem[r].hh.rh;
                    freenode(r, 7);
                  }
                }
              }
            }
          }
        }
      }
    }
  }
  done:
  ;
}


/* §877 — postlinebreak (TeX.p:3683) */
void postlinebreak(int finalwidowpenalty)
{
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  int discbreak = 0;
  int postdiscbreak = 0;
  int curwidth = 0;
  int curindent = 0;
  uint8_t t = 0;
  int pen = 0;
  uint16_t curline = 0;
  q = mem[(bestbet + 1)].hh.rh;
  curp = 0;
  do {
    r = q;
    q = mem[(q + 1)].hh.lh;
    mem[(r + 1)].hh.lh = curp;
    curp = r;
  } while (!(q == 0));
  curline = (curlist.pgfield + 1);
  do {
    bool append_rightskip = true;

    q = mem[(curp + 1)].hh.rh;
    discbreak = 0;
    postdiscbreak = 0;
    if (q == 0) {
      /* The line has no glue after it: append the |\rightskip| below. */
      q = hold_head;
      while (mem[q].hh.rh != 0)
        q = mem[q].hh.rh;
    } else if (mem[q].hh.b0 == 10) {
      /* Replace the glue after the line by the |\rightskip|. */
      deleteglueref(mem[(q + 1)].hh.lh);
      mem[(q + 1)].hh.lh = eqtb[right_skip_code].hh.rh;
      mem[q].hh.b1 = 9;
      mem[eqtb[right_skip_code].hh.rh].hh.rh =
          mem[eqtb[right_skip_code].hh.rh].hh.rh + 1;
      append_rightskip = false;         /* WEB's "goto 30" */
    } else {
      {
        {
          if (mem[q].hh.b0 == 7) {
            {
              t = mem[q].hh.b1;
              if (t == 0) {
                r = mem[q].hh.rh;
              } else {
                {
                  r = q;
                  while (t > 1) {
                    {
                      r = mem[r].hh.rh;
                      t = (t - 1);
                    }
                  }
                  s = mem[r].hh.rh;
                  r = mem[s].hh.rh;
                  mem[s].hh.rh = 0;
                  flushnodelist(mem[q].hh.rh);
                  mem[q].hh.b1 = 0;
                }
              }
              if (mem[(q + 1)].hh.rh != 0) {
                {
                  s = mem[(q + 1)].hh.rh;
                  while (mem[s].hh.rh != 0) {
                    s = mem[s].hh.rh;
                  }
                  mem[s].hh.rh = r;
                  r = mem[(q + 1)].hh.rh;
                  mem[(q + 1)].hh.rh = 0;
                  postdiscbreak = 1;
                }
              }
              if (mem[(q + 1)].hh.lh != 0) {
                {
                  s = mem[(q + 1)].hh.lh;
                  mem[q].hh.rh = s;
                  while (mem[s].hh.rh != 0) {
                    s = mem[s].hh.rh;
                  }
                  mem[(q + 1)].hh.lh = 0;
                  q = s;
                }
              }
              mem[q].hh.rh = r;
              discbreak = 1;
            }
          } else {
            if ((mem[q].hh.b0 == 9) || (mem[q].hh.b0 == 11)) {
              mem[(q + 1)].cint = 0;
            }
          }
        }
      }
    }
    if (append_rightskip) {
      r = newparamglue(right_skip_code);
      mem[r].hh.rh = mem[q].hh.rh;
      mem[q].hh.rh = r;
      q = r;
    }
    r = mem[q].hh.rh;
    mem[q].hh.rh = 0;
    q = mem[hold_head].hh.rh;
    mem[hold_head].hh.rh = r;
    if (eqtb[left_skip_code].hh.rh != 0) {
      {
        r = newparamglue(left_skip_code);
        mem[r].hh.rh = q;
        q = r;
      }
    }
    if (curline > lastspecialline) {
      {
        curwidth = secondwidth;
        curindent = secondindent;
      }
    } else {
      if (eqtb[par_shape_loc].hh.rh == 0) {
        {
          curwidth = firstwidth;
          curindent = firstindent;
        }
      } else {
        {
          curwidth = mem[(eqtb[par_shape_loc].hh.rh + (2 * curline))].cint;
          curindent = mem[((eqtb[par_shape_loc].hh.rh + (2 * curline)) - 1)].cint;
        }
      }
    }
    adjusttail = 29995;
    justbox = hpack(q, curwidth, 0);
    mem[(justbox + 4)].cint = curindent;
    appendtovlist(justbox);
    if (29995 != adjusttail) {
      {
        mem[curlist.tailfield].hh.rh = mem[adjust_head].hh.rh;
        curlist.tailfield = adjusttail;
      }
    }
    adjusttail = 0;
    if ((curline + 1) != bestline) {
      {
        pen = eqtb[inter_line_penalty_code].cint;
        if (curline == (curlist.pgfield + 1)) {
          pen = (pen + eqtb[club_penalty_code].cint);
        }
        if ((curline + 2) == bestline) {
          pen = (pen + finalwidowpenalty);
        }
        if (discbreak) {
          pen = (pen + eqtb[broken_penalty_code].cint);
        }
        if (pen != 0) {
          {
            r = newpenalty(pen);
            mem[curlist.tailfield].hh.rh = r;
            curlist.tailfield = r;
          }
        }
      }
    }
    curline = (curline + 1);
    curp = mem[(curp + 1)].hh.lh;
    if (curp != 0) {
      if (!postdiscbreak) {
        {
          /* Find the end of the glue that may be carried over to the next
             line; stop at anything that is not a kern or glue. */
          r = hold_head;
          for (;;) {
            q = mem[r].hh.rh;
            if (q == mem[curp + 1].hh.rh)
              break;
            if (q >= himemmin)
              break;
            if (mem[q].hh.b0 < 9)
              break;
            if (mem[q].hh.b0 == 11 && mem[q].hh.b1 != 1)
              break;
            r = q;
          }
          if (r != hold_head) {
            {
              mem[r].hh.rh = 0;
              flushnodelist(mem[hold_head].hh.rh);
              mem[hold_head].hh.rh = q;
            }
          }
        }
      }
    }
  } while (!(curp == 0));
  if ((curline != bestline) || (mem[hold_head].hh.rh != 0)) {
    confusion(939);
  }
  curlist.pgfield = (bestline - 1);
}


/* §906 — reconstitute (TeX.p:3737) */
int reconstitute(int j, int n, uint16_t bchar, uint16_t hchar)
{
  uint16_t p = 0;
  uint16_t t = 0;
  fourquarters_t q;
  uint16_t currh = 0;
  uint16_t testchar = 0;
  int w = 0;
  int k = 0;
  int result = (int)0;
  hyphenpassed = 0;
  t = 29996;
  w = 0;
  mem[temp_head].hh.rh = 0;
  curl = (hu[j] + 0);
  curq = t;
  if (j == 0) {
    {
      ligaturepresent = initlig;
      p = initlist;
      if (ligaturepresent) {
        lfthit = initlft;
      }
      while (p > 0) {
        {
          {
            mem[t].hh.rh = getavail();
            t = mem[t].hh.rh;
            mem[t].hh.b0 = hf;
            mem[t].hh.b1 = mem[p].hh.b1;
          }
          p = mem[p].hh.rh;
        }
      }
    }
  } else {
    if (curl < 256) {
      {
        mem[t].hh.rh = getavail();
        t = mem[t].hh.rh;
        mem[t].hh.b0 = hf;
        mem[t].hh.b1 = curl;
      }
    }
  }
  ligstack = 0;
  {
    if (j < n) {
      curr = (hu[(j + 1)] + 0);
    } else {
      curr = bchar;
    }
    if (odd(hyf[j])) {
      currh = hchar;
    } else {
      currh = 256;
    }
  }
  match_char:
  if (curl == 256) {
    {
      k = bcharlabel[hf];
      if (k == 0) {
        goto char_done;
      } else {
        q = fontinfo[k].qqqq;
      }
    }
  } else {
    {
      q = fontinfo[(charbase[hf] + curl)].qqqq;
      if (((q.b2 - 0) % 4) != 1) {
        goto char_done;
      }
      k = (ligkernbase[hf] + q.b3);
      q = fontinfo[k].qqqq;
      if (q.b0 > 128) {
        {
          k = ((((ligkernbase[hf] + (256 * q.b2)) + q.b3) + 32768) - (256 * 128));
          q = fontinfo[k].qqqq;
        }
      }
    }
  }
  if (currh < 256) {
    testchar = currh;
  } else {
    testchar = curr;
  }
  while (1) {
    {
      if (q.b1 == testchar) {
        if (q.b0 <= 128) {
          if (currh < 256) {
            {
              hyphenpassed = j;
              hchar = 256;
              currh = 256;
              goto match_char;
            }
          } else {
            {
              if (hchar < 256) {
                if (odd(hyf[j])) {
                  {
                    hyphenpassed = j;
                    hchar = 256;
                  }
                }
              }
              if (q.b2 < 128) {
                {
                  if (curl == 256) {
                    lfthit = 1;
                  }
                  if (j == n) {
                    if (ligstack == 0) {
                      rthit = 1;
                    }
                  }
                  {
                    if (interrupt != 0) {
                      pauseforinstructions();
                    }
                  }
                  switch (q.b2) {
                  case 1:
                  case 5:
                    {
                      curl = q.b3;
                      ligaturepresent = 1;
                    }
                    break;
                  case 2:
                  case 6:
                    {
                      curr = q.b3;
                      if (ligstack > 0) {
                        mem[ligstack].hh.b1 = curr;
                      } else {
                        {
                          ligstack = newligitem(curr);
                          if (j == n) {
                            bchar = 256;
                          } else {
                            {
                              p = getavail();
                              mem[(ligstack + 1)].hh.rh = p;
                              mem[p].hh.b1 = (hu[(j + 1)] + 0);
                              mem[p].hh.b0 = hf;
                            }
                          }
                        }
                      }
                    }
                    break;
                  case 3:
                    {
                      curr = q.b3;
                      p = ligstack;
                      ligstack = newligitem(curr);
                      mem[ligstack].hh.rh = p;
                    }
                    break;
                  case 7:
                  case 11:
                    {
                      if (ligaturepresent) {
                        {
                          p = newligature(hf, curl, mem[curq].hh.rh);
                          if (lfthit) {
                            {
                              mem[p].hh.b1 = 2;
                              lfthit = 0;
                            }
                          }
                          if (0) {
                            if (ligstack == 0) {
                              {
                                mem[p].hh.b1 = (mem[p].hh.b1 + 1);
                                rthit = 0;
                              }
                            }
                          }
                          mem[curq].hh.rh = p;
                          t = p;
                          ligaturepresent = 0;
                        }
                      }
                      curq = t;
                      curl = q.b3;
                      ligaturepresent = 1;
                    }
                    break;
                  default:
                    {
                      curl = q.b3;
                      ligaturepresent = 1;
                      if (ligstack > 0) {
                        {
                          if (mem[(ligstack + 1)].hh.rh > 0) {
                            {
                              mem[t].hh.rh = mem[(ligstack + 1)].hh.rh;
                              t = mem[t].hh.rh;
                              j = (j + 1);
                            }
                          }
                          p = ligstack;
                          ligstack = mem[p].hh.rh;
                          freenode(p, 2);
                          if (ligstack == 0) {
                            {
                              if (j < n) {
                                curr = (hu[(j + 1)] + 0);
                              } else {
                                curr = bchar;
                              }
                              if (odd(hyf[j])) {
                                currh = hchar;
                              } else {
                                currh = 256;
                              }
                            }
                          } else {
                            curr = mem[ligstack].hh.b1;
                          }
                        }
                      } else {
                        if (j == n) {
                          goto char_done;
                        } else {
                          {
                            {
                              mem[t].hh.rh = getavail();
                              t = mem[t].hh.rh;
                              mem[t].hh.b0 = hf;
                              mem[t].hh.b1 = curr;
                            }
                            j = (j + 1);
                            {
                              if (j < n) {
                                curr = (hu[(j + 1)] + 0);
                              } else {
                                curr = bchar;
                              }
                              if (odd(hyf[j])) {
                                currh = hchar;
                              } else {
                                currh = 256;
                              }
                            }
                          }
                        }
                      }
                    }
                    break;
                  }
                  if (q.b2 > 4) {
                    if (q.b2 != 7) {
                      goto char_done;
                    }
                  }
                  goto match_char;
                }
              }
              w = fontinfo[((kernbase[hf] + (256 * q.b2)) + q.b3)].cint;
              goto char_done;
            }
          }
        }
      }
      if (q.b0 >= 128) {
        if (currh == 256) {
          goto char_done;
        } else {
          {
            currh = 256;
            goto match_char;
          }
        }
      }
      k = ((k + q.b0) + 1);
      q = fontinfo[k].qqqq;
    }
  }
  char_done:
  ;
  if (ligaturepresent) {
    {
      p = newligature(hf, curl, mem[curq].hh.rh);
      if (lfthit) {
        {
          mem[p].hh.b1 = 2;
          lfthit = 0;
        }
      }
      if (rthit) {
        if (ligstack == 0) {
          {
            mem[p].hh.b1 = (mem[p].hh.b1 + 1);
            rthit = 0;
          }
        }
      }
      mem[curq].hh.rh = p;
      t = p;
      ligaturepresent = 0;
    }
  }
  if (w != 0) {
    {
      mem[t].hh.rh = newkern(w);
      t = mem[t].hh.rh;
      w = 0;
    }
  }
  if (ligstack > 0) {
    {
      curq = t;
      curl = mem[ligstack].hh.b1;
      ligaturepresent = 1;
      {
        if (mem[(ligstack + 1)].hh.rh > 0) {
          {
            mem[t].hh.rh = mem[(ligstack + 1)].hh.rh;
            t = mem[t].hh.rh;
            j = (j + 1);
          }
        }
        p = ligstack;
        ligstack = mem[p].hh.rh;
        freenode(p, 2);
        if (ligstack == 0) {
          {
            if (j < n) {
              curr = (hu[(j + 1)] + 0);
            } else {
              curr = bchar;
            }
            if (odd(hyf[j])) {
              currh = hchar;
            } else {
              currh = 256;
            }
          }
        } else {
          curr = mem[ligstack].hh.b1;
        }
      }
      goto match_char;
    }
  }
  result = j;
  return result;
}
