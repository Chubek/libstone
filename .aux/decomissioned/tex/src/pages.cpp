#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 14 — THE PAGE BUILDER (TeX.p §980-§1030)
   ══════════════════════════════════════════════════════════════════ */

/* §968 — prunepagetop (TeX.p:4182) */
uint16_t prunepagetop(uint16_t p)
{
  uint16_t prevp = 0;
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  prevp = 29997;
  mem[hold_head].hh.rh = p;
  while (p != 0) {
    switch (mem[p].hh.b0) {
    case 0:
    case 1:
    case 2:
      {
        q = newskipparam(split_top_skip_code);
        mem[prevp].hh.rh = q;
        mem[q].hh.rh = p;
        if (mem[(tempptr + 1)].cint > mem[(p + 3)].cint) {
          mem[(tempptr + 1)].cint = (mem[(tempptr + 1)].cint - mem[(p + 3)].cint);
        } else {
          mem[(tempptr + 1)].cint = 0;
        }
        p = 0;
      }
      break;
    case 8:
    case 4:
    case 3:
      {
        prevp = p;
        p = mem[prevp].hh.rh;
      }
      break;
    case 10:
    case 11:
    case 12:
      {
        q = p;
        p = mem[q].hh.rh;
        mem[q].hh.rh = 0;
        mem[prevp].hh.rh = p;
        flushnodelist(q);
      }
      break;
    default:
      confusion(959);
      break;
    }
  }
  result = mem[hold_head].hh.rh;
  return result;
}


/* §970 — vertbreak (TeX.p:4191) */
/* Find the best place to break a vlist at height |h| and depth |d|. */
uint16_t vertbreak(uint16_t p, int h, int d)
{
  uint16_t prevp, q, r, bestplace = 0;
  int pi = 0, b, leastcost, prevdp = 0, t;

  prevp = p;
  leastcost = 1073741823;
  for (b = 1; b <= 6; ++b)
    activewidth[b] = 0;
  for (;;) {
    bool skip_eval = false;
    bool do_glue = false;

    pi = 0;
    if (p == 0) {
      pi = -10000;                    /* the end of the list is a forced break */
    } else {
      switch (mem[p].hh.b0) {
      case 0:                         /* a box */
      case 1:
      case 2:                         /* a rule */
        activewidth[1] = activewidth[1] + prevdp + mem[p + 3].cint;
        prevdp = mem[p + 2].cint;
        skip_eval = true;
        break;
      case 8:                         /* a whatsit */
        skip_eval = true;
        break;
      case 10:                        /* glue */
        if (mem[prevp].hh.b0 < 9)
          pi = 0;
        else {
          skip_eval = true;
          do_glue = true;
        }
        break;
      case 11:                        /* kern */
        t = (mem[p].hh.rh == 0) ? 12 : mem[mem[p].hh.rh].hh.b0;
        if (t == 10)
          pi = 0;
        else {
          skip_eval = true;
          do_glue = true;
        }
        break;
      case 12:                        /* penalty */
        pi = mem[p + 1].cint;
        break;
      case 3:                         /* an insertion */
      case 4:                         /* a mark */
        skip_eval = true;
        break;
      default:
        confusion(960);
        break;
      }
    }
    if (!skip_eval) {
      /* Evaluate a possible break at |p|. */
      if (pi < 10000) {
        if (activewidth[1] < h) {
          if (activewidth[3] != 0 || activewidth[4] != 0 || activewidth[5] != 0)
            b = 0;
          else
            b = badness(h - activewidth[1], activewidth[2]);
        } else if (activewidth[1] - h > activewidth[6]) {
          b = 1073741823;
        } else {
          b = badness(activewidth[1] - h, activewidth[6]);
        }
        if (b < 1073741823) {
          if (pi <= -10000)
            b = pi;
          else if (b < 10000)
            b = b + pi;
          else
            b = 100000;
        }
        if (b <= leastcost) {
          bestplace = p;
          leastcost = b;
          bestheightplusdepth = activewidth[1] + prevdp;
        }
        if (b == 1073741823 || pi <= -10000)
          return bestplace;
      }
      if (mem[p].hh.b0 < 10 || mem[p].hh.b0 > 11) {
        /* no glue follows: simply advance (L45) */
        if (prevdp > d) {
          activewidth[1] = activewidth[1] + prevdp - d;
          prevdp = d;
        }
        prevp = p;
        p = mem[prevp].hh.rh;
        continue;
      }
      do_glue = true;
    }
    if (do_glue) {
      if (mem[p].hh.b0 == 11) {
        q = p;
      } else {
        q = mem[p + 1].hh.lh;
        activewidth[2 + mem[q].hh.b0] =
            activewidth[2 + mem[q].hh.b0] + mem[q + 2].cint;
        activewidth[6] = activewidth[6] + mem[q + 3].cint;
        if (mem[q].hh.b1 != 0 && mem[q + 3].cint != 0) {
          printnl(262);
          print(961);
          helpptr = 4;
          helpline[3] = 962;
          helpline[2] = 963;
          helpline[1] = 964;
          helpline[0] = 922;
          error();
          r = newspec(q);
          mem[r].hh.b1 = 0;
          deleteglueref(q);
          mem[p + 1].hh.lh = r;
          q = r;
        }
      }
      activewidth[1] = activewidth[1] + prevdp + mem[q + 1].cint;
      prevdp = 0;
    }
    /* L45 */
    if (prevdp > d) {
      activewidth[1] = activewidth[1] + prevdp - d;
      prevdp = d;
    }
    prevp = p;
    p = mem[prevp].hh.rh;
  }
}


/* §977 — vsplit (TeX.p:4225) */
/* Split box |n| at height |h|; return the part that stays behind. */
uint16_t vsplit(uint8_t n, int h)
{
  uint16_t v, p, q;

  v = eqtb[box_base + n].hh.rh;
  if (curmark[3] != 0) {
    deletetokenref(curmark[3]);
    curmark[3] = 0;
    deletetokenref(curmark[4]);
    curmark[4] = 0;
  }
  if (v == 0)
    return 0;
  if (mem[v].hh.b0 != 1) {
    printnl(262);
    print(338);
    printesc(965);
    print(966);
    printesc(967);
    helpptr = 2;
    helpline[1] = 968;
    helpline[0] = 969;
    error();
    return 0;
  }
  q = vertbreak(mem[v + 5].hh.rh, h, eqtb[split_max_depth_code].cint);
  p = mem[v + 5].hh.rh;
  if (p == q) {
    mem[v + 5].hh.rh = 0;
  } else {
    for (;;) {
      if (mem[p].hh.b0 == 4) {        /* a mark node */
        if (curmark[3] == 0) {
          curmark[3] = mem[p + 1].cint;
          curmark[4] = curmark[3];
          mem[curmark[3]].hh.lh = mem[curmark[3]].hh.lh + 2;
        } else {
          deletetokenref(curmark[4]);
          curmark[4] = mem[p + 1].cint;
          mem[curmark[4]].hh.lh = mem[curmark[4]].hh.lh + 1;
        }
      }
      if (mem[p].hh.rh == q) {
        mem[p].hh.rh = 0;
        break;
      }
      p = mem[p].hh.rh;
    }
  }
  q = prunepagetop(q);
  p = mem[v + 5].hh.rh;
  freenode(v, 7);
  if (q == 0)
    eqtb[box_base + n].hh.rh = 0;
  else
    eqtb[box_base + n].hh.rh = vpackage(q, 0, 1, 1073741823);
  return vpackage(p, h, 0, eqtb[split_max_depth_code].cint);
}


/* §218 — printtotals (TeX.p:978) */
void printtotals()
{
  printscaled(pagesofar[1]);
  if (pagesofar[2] != 0) {
    {
      print(312);
      printscaled(pagesofar[2]);
      print(338);
    }
  }
  if (pagesofar[3] != 0) {
    {
      print(312);
      printscaled(pagesofar[3]);
      print(311);
    }
  }
  if (pagesofar[4] != 0) {
    {
      print(312);
      printscaled(pagesofar[4]);
      print(978);
    }
  }
  if (pagesofar[5] != 0) {
    {
      print(312);
      printscaled(pagesofar[5]);
      print(979);
    }
  }
  if (pagesofar[6] != 0) {
    {
      print(313);
      printscaled(pagesofar[6]);
    }
  }
}


/* §987 — freezepagespecs (TeX.p:4253) */
void freezepagespecs(int s)
{
  pagecontents = s;
  pagesofar[0] = eqtb[vsize_code].cint;
  pagemaxdepth = eqtb[max_depth_code].cint;
  pagesofar[7] = 0;
  pagesofar[1] = 0;
  pagesofar[2] = 0;
  pagesofar[3] = 0;
  pagesofar[4] = 0;
  pagesofar[5] = 0;
  pagesofar[6] = 0;
  leastpagecost = 1073741823;
}


/* §992 — boxerror (TeX.p:4261) */
void boxerror(uint8_t n)
{
  error();
  begindiagnostic();
  printnl(836);
  showbox(eqtb[box_base + n].hh.rh);
  enddiagnostic(1);
  flushnodelist(eqtb[box_base + n].hh.rh);
  eqtb[box_base + n].hh.rh = 0;
}


/* §993 — ensurevbox (TeX.p:4264) */
void ensurevbox(uint8_t n)
{
  uint16_t p = 0;
  p = eqtb[box_base + n].hh.rh;
  if (p != 0) {
    if (mem[p].hh.b0 == 0) {
      {
        {
          if (interaction == 3) {
            ;
          }
          printnl(262);
          print(989);
        }
        {
          helpptr = 3;
          helpline[2] = 990;
          helpline[1] = 991;
          helpline[0] = 992;
        }
        boxerror(n);
      }
    }
  }
}


/* §1012 — fireup (TeX.p:4269) */
void fireup(uint16_t c)
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t prevp = 0;
  int n = 0;
  int wait = 0;
  int savevbadness = 0;
  int savevfuzz = 0;
  uint16_t savesplittopskip = 0;
  if (mem[bestpagebreak].hh.b0 == 12) {
    {
      geqworddefine(5302, mem[(bestpagebreak + 1)].cint);
      mem[(bestpagebreak + 1)].cint = 10000;
    }
  } else {
    geqworddefine(5302, 10000);
  }
  if (curmark[2] != 0) {
    {
      if (curmark[0] != 0) {
        deletetokenref(curmark[0]);
      }
      curmark[0] = curmark[2];
      mem[curmark[0]].hh.lh = (mem[curmark[0]].hh.lh + 1);
      deletetokenref(curmark[1]);
      curmark[1] = 0;
    }
  }
  if (c == bestpagebreak) {
    bestpagebreak = 0;
  }
  if (eqtb[box_base + 255].hh.rh != 0) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(338);
      }
      printesc(409);
      print(1003);
      {
        helpptr = 2;
        helpline[1] = 1004;
        helpline[0] = 992;
      }
      boxerror(255);
    }
  }
  insertpenalties = 0;
  savesplittopskip = eqtb[split_top_skip_code].hh.rh;
  if (eqtb[holding_inserts_code].cint <= 0) {
    {
      r = mem[mem_top].hh.rh;
      while (r != 30000) {
        {
          if (mem[(r + 2)].hh.lh != 0) {
            {
              n = (mem[r].hh.b1 - 0);
              ensurevbox(n);
              if (eqtb[box_base + n].hh.rh == 0) {
                eqtb[box_base + n].hh.rh = newnullbox();
              }
              p = (eqtb[box_base + n].hh.rh + 5);
              while (mem[p].hh.rh != 0) {
                p = mem[p].hh.rh;
              }
              mem[(r + 2)].hh.rh = p;
            }
          }
          r = mem[r].hh.rh;
        }
      }
    }
  }
  q = 29996;
  mem[q].hh.rh = 0;
  prevp = 29998;
  p = mem[prevp].hh.rh;
  while (p != bestpagebreak) {
    {
      if (mem[p].hh.b0 == 3) {
        {
          if (eqtb[holding_inserts_code].cint <= 0) {
            {
              r = mem[mem_top].hh.rh;
              while (mem[r].hh.b1 != mem[p].hh.b1) {
                r = mem[r].hh.rh;
              }
              if (mem[(r + 2)].hh.lh == 0) {
                wait = 1;
              } else {
                {
                  wait = 0;
                  s = mem[(r + 2)].hh.rh;
                  mem[s].hh.rh = mem[(p + 4)].hh.lh;
                  if (mem[(r + 2)].hh.lh == p) {
                    {
                      if (mem[r].hh.b0 == 1) {
                        if ((mem[(r + 1)].hh.lh == p) && (mem[(r + 1)].hh.rh != 0)) {
                          {
                            while (mem[s].hh.rh != mem[(r + 1)].hh.rh) {
                              s = mem[s].hh.rh;
                            }
                            mem[s].hh.rh = 0;
                            eqtb[split_top_skip_code].hh.rh = mem[(p + 4)].hh.rh;
                            mem[(p + 4)].hh.lh = prunepagetop(mem[(r + 1)].hh.rh);
                            if (mem[(p + 4)].hh.lh != 0) {
                              {
                                tempptr = vpackage(mem[(p + 4)].hh.lh, 0, 1, 1073741823);
                                mem[(p + 3)].cint = (mem[(tempptr + 3)].cint + mem[(tempptr + 2)].cint);
                                freenode(tempptr, 7);
                                wait = 1;
                              }
                            }
                          }
                        }
                      }
                      mem[(r + 2)].hh.lh = 0;
                      n = (mem[r].hh.b1 - 0);
                      tempptr = mem[(eqtb[box_base + n].hh.rh + 5)].hh.rh;
                      freenode(eqtb[box_base + n].hh.rh, 7);
                      eqtb[box_base + n].hh.rh = vpackage(tempptr, 0, 1, 1073741823);
                    }
                  } else {
                    {
                      while (mem[s].hh.rh != 0) {
                        s = mem[s].hh.rh;
                      }
                      mem[(r + 2)].hh.rh = s;
                    }
                  }
                }
              }
              mem[prevp].hh.rh = mem[p].hh.rh;
              mem[p].hh.rh = 0;
              if (wait) {
                {
                  mem[q].hh.rh = p;
                  q = p;
                  insertpenalties = (insertpenalties + 1);
                }
              } else {
                {
                  deleteglueref(mem[(p + 4)].hh.rh);
                  freenode(p, 5);
                }
              }
              p = prevp;
            }
          }
        }
      } else {
        if (mem[p].hh.b0 == 4) {
          {
            if (curmark[1] == 0) {
              {
                curmark[1] = mem[(p + 1)].cint;
                mem[curmark[1]].hh.lh = (mem[curmark[1]].hh.lh + 1);
              }
            }
            if (curmark[2] != 0) {
              deletetokenref(curmark[2]);
            }
            curmark[2] = mem[(p + 1)].cint;
            mem[curmark[2]].hh.lh = (mem[curmark[2]].hh.lh + 1);
          }
        }
      }
      prevp = p;
      p = mem[prevp].hh.rh;
    }
  }
  eqtb[split_top_skip_code].hh.rh = savesplittopskip;
  if (p != 0) {
    {
      if (mem[contribution_head].hh.rh == 0) {
        if (nestptr == 0) {
          curlist.tailfield = pagetail;
        } else {
          nest[0].tailfield = pagetail;
        }
      }
      mem[pagetail].hh.rh = mem[contribution_head].hh.rh;
      mem[contribution_head].hh.rh = p;
      mem[prevp].hh.rh = 0;
    }
  }
  savevbadness = eqtb[vbadness_code].cint;
  eqtb[vbadness_code].cint = 10000;
  savevfuzz = eqtb[vfuzz_code].cint;
  eqtb[vfuzz_code].cint = 1073741823;
  eqtb[box_base + 255].hh.rh = vpackage(mem[page_head].hh.rh, bestsize, 0, pagemaxdepth);
  eqtb[vbadness_code].cint = savevbadness;
  eqtb[vfuzz_code].cint = savevfuzz;
  if (lastglue != 65535) {
    deleteglueref(lastglue);
  }
  pagecontents = 0;
  pagetail = page_head;
  mem[page_head].hh.rh = 0;
  lastglue = 65535;
  lastpenalty = 0;
  lastkern = 0;
  pagesofar[7] = 0;
  pagemaxdepth = 0;
  if (q != 29996) {
    {
      mem[page_head].hh.rh = mem[temp_head].hh.rh;
      pagetail = q;
    }
  }
  r = mem[mem_top].hh.rh;
  while (r != 30000) {
    {
      q = mem[r].hh.rh;
      freenode(r, 4);
      r = q;
    }
  }
  mem[mem_top].hh.rh = 30000;
  if ((curmark[0] != 0) && (curmark[1] == 0)) {
    {
      curmark[1] = curmark[0];
      mem[curmark[0]].hh.lh = (mem[curmark[0]].hh.lh + 1);
    }
  }
  if (eqtb[output_routine_loc].hh.rh != 0) {
    if (deadcycles >= eqtb[max_dead_cycles_code].cint) {
      {
        {
          if (interaction == 3) {
            ;
          }
          printnl(262);
          print(1005);
        }
        printint(deadcycles);
        print(1006);
        {
          helpptr = 3;
          helpline[2] = 1007;
          helpline[1] = 1008;
          helpline[0] = 1009;
        }
        error();
      }
    } else {
      {
        outputactive = 1;
        deadcycles = (deadcycles + 1);
        pushnest();
        curlist.modefield = (-1);
        curlist.auxfield.cint = (-65536000);
        curlist.mlfield = (-line);
        begintokenlist(eqtb[output_routine_loc].hh.rh, 6);
        newsavelevel(8);
        normalparagraph();
        scanleftbrace();
        return;                       /* the output routine is now running */
      }
    }
  }
  {
    if (mem[page_head].hh.rh != 0) {
      {
        if (mem[contribution_head].hh.rh == 0) {
          if (nestptr == 0) {
            curlist.tailfield = pagetail;
          } else {
            nest[0].tailfield = pagetail;
          }
        } else {
          mem[pagetail].hh.rh = mem[contribution_head].hh.rh;
        }
        mem[contribution_head].hh.rh = mem[page_head].hh.rh;
        mem[page_head].hh.rh = 0;
        pagetail = page_head;
      }
    }
    shipout(eqtb[box_base + 255].hh.rh);
    eqtb[box_base + 255].hh.rh = 0;
  }
}


/* ══════════════════════════════════════════════════════════════════
   PART 14b — build_page (TeX.p §1000-§1030)
   ══════════════════════════════════════════════════════════════════ */

/* §800 — buildpage (TeX.p:3382) */
void buildpage()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  int b = 0;
  int c = 0;
  int pi = 0;
  int n = 0;
  int delta = 0;
  int h = 0;
  int w = 0;
  if ((mem[contribution_head].hh.rh == 0) || outputactive) {
    goto done;
  }
  do {
    process_contribution:
    p = mem[contribution_head].hh.rh;
    if (lastglue != 65535) {
      deleteglueref(lastglue);
    }
    lastpenalty = 0;
    lastkern = 0;
    if (mem[p].hh.b0 == 10) {
      {
        lastglue = mem[(p + 1)].hh.lh;
        mem[lastglue].hh.rh = (mem[lastglue].hh.rh + 1);
      }
    } else {
      {
        lastglue = 65535;
        if (mem[p].hh.b0 == 12) {
          lastpenalty = mem[(p + 1)].cint;
        } else {
          if (mem[p].hh.b0 == 11) {
            lastkern = mem[(p + 1)].cint;
          }
        }
      }
    }
    switch (mem[p].hh.b0) {
    case 0:
    case 1:
    case 2:
      if (pagecontents < 2) {
        {
          if (pagecontents == 0) {
            freezepagespecs(2);
          } else {
            pagecontents = 2;
          }
          q = newskipparam(top_skip_code);
          if (mem[(tempptr + 1)].cint > mem[(p + 3)].cint) {
            mem[(tempptr + 1)].cint = (mem[(tempptr + 1)].cint - mem[(p + 3)].cint);
          } else {
            mem[(tempptr + 1)].cint = 0;
          }
          mem[q].hh.rh = p;
          mem[contribution_head].hh.rh = q;
          goto process_contribution;
        }
      } else {
        {
          pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(p + 3)].cint);
          pagesofar[7] = mem[(p + 2)].cint;
          goto compute_cost;
        }
      }
      break;
    case 8:
      goto compute_cost;
      break;
    case 10:
      if (pagecontents < 2) {
        goto drop_node;
      } else {
        if (mem[pagetail].hh.b0 < 9) {
          pi = 0;
        } else {
          goto add_glue;
        }
      }
      break;
    case 11:
      if (pagecontents < 2) {
        goto drop_node;
      } else {
        if (mem[p].hh.rh == 0) {
          goto done;
        } else {
          if (mem[mem[p].hh.rh].hh.b0 == 10) {
            pi = 0;
          } else {
            goto add_glue;
          }
        }
      }
      break;
    case 12:
      if (pagecontents < 2) {
        goto drop_node;
      } else {
        pi = mem[(p + 1)].cint;
      }
      break;
    case 4:
      goto compute_cost;
      break;
    case 3:
      {
        if (pagecontents == 0) {
          freezepagespecs(1);
        }
        n = mem[p].hh.b1;
        r = 30000;
        while (n >= mem[mem[r].hh.rh].hh.b1) {
          r = mem[r].hh.rh;
        }
        n = (n - 0);
        if (mem[r].hh.b1 != (n + 0)) {
          {
            q = getnode(4);
            mem[q].hh.rh = mem[r].hh.rh;
            mem[r].hh.rh = q;
            r = q;
            mem[r].hh.b1 = (n + 0);
            mem[r].hh.b0 = 0;
            ensurevbox(n);
            if (eqtb[box_base + n].hh.rh == 0) {
              mem[(r + 3)].cint = 0;
            } else {
              mem[(r + 3)].cint = (mem[(eqtb[box_base + n].hh.rh + 3)].cint + mem[(eqtb[box_base + n].hh.rh + 2)].cint);
            }
            mem[(r + 2)].hh.lh = 0;
            q = eqtb[skip_base + n].hh.rh;
            if (eqtb[count_base + n].cint == 1000) {
              h = mem[(r + 3)].cint;
            } else {
              h = (xovern(mem[(r + 3)].cint, 1000) * eqtb[count_base + n].cint);
            }
            pagesofar[0] = ((pagesofar[0] - h) - mem[(q + 1)].cint);
            pagesofar[(2 + mem[q].hh.b0)] = (pagesofar[(2 + mem[q].hh.b0)] + mem[(q + 2)].cint);
            pagesofar[6] = (pagesofar[6] + mem[(q + 3)].cint);
            if ((mem[q].hh.b1 != 0) && (mem[(q + 3)].cint != 0)) {
              {
                {
                  if (interaction == 3) {
                    ;
                  }
                  printnl(262);
                  print(998);
                }
                printesc(395);
                printint(n);
                {
                  helpptr = 3;
                  helpline[2] = 999;
                  helpline[1] = 1000;
                  helpline[0] = 922;
                }
                error();
              }
            }
          }
        }
        if (mem[r].hh.b0 == 1) {
          insertpenalties = (insertpenalties + mem[(p + 1)].cint);
        } else {
          {
            mem[(r + 2)].hh.rh = p;
            delta = (((pagesofar[0] - pagesofar[1]) - pagesofar[7]) + pagesofar[6]);
            if (eqtb[count_base + n].cint == 1000) {
              h = mem[(p + 3)].cint;
            } else {
              h = (xovern(mem[(p + 3)].cint, 1000) * eqtb[count_base + n].cint);
            }
            if (((h <= 0) || (h <= delta)) && ((mem[(p + 3)].cint + mem[(r + 3)].cint) <= eqtb[dimen_reg_base + n].cint)) {
              {
                pagesofar[0] = (pagesofar[0] - h);
                mem[(r + 3)].cint = (mem[(r + 3)].cint + mem[(p + 3)].cint);
              }
            } else {
              {
                if (eqtb[count_base + n].cint <= 0) {
                  w = 1073741823;
                } else {
                  {
                    w = ((pagesofar[0] - pagesofar[1]) - pagesofar[7]);
                    if (eqtb[count_base + n].cint != 1000) {
                      w = (xovern(w, eqtb[count_base + n].cint) * 1000);
                    }
                  }
                }
                if (w > (eqtb[dimen_reg_base + n].cint - mem[(r + 3)].cint)) {
                  w = (eqtb[dimen_reg_base + n].cint - mem[(r + 3)].cint);
                }
                q = vertbreak(mem[(p + 4)].hh.lh, w, mem[(p + 2)].cint);
                mem[(r + 3)].cint = (mem[(r + 3)].cint + bestheightplusdepth);
                if (eqtb[count_base + n].cint != 1000) {
                  bestheightplusdepth = (xovern(bestheightplusdepth, 1000) * eqtb[count_base + n].cint);
                }
                pagesofar[0] = (pagesofar[0] - bestheightplusdepth);
                mem[r].hh.b0 = 1;
                mem[(r + 1)].hh.rh = q;
                mem[(r + 1)].hh.lh = p;
                if (q == 0) {
                  insertpenalties = (insertpenalties - 10000);
                } else {
                  if (mem[q].hh.b0 == 12) {
                    insertpenalties = (insertpenalties + mem[(q + 1)].cint);
                  }
                }
              }
            }
          }
        }
        goto compute_cost;
      }
      break;
    default:
      confusion(993);
      break;
    }
    if (pi < 10000) {
      {
        if (pagesofar[1] < pagesofar[0]) {
          if (((pagesofar[3] != 0) || (pagesofar[4] != 0)) || (pagesofar[5] != 0)) {
            b = 0;
          } else {
            b = badness((pagesofar[0] - pagesofar[1]), pagesofar[2]);
          }
        } else {
          if ((pagesofar[1] - pagesofar[0]) > pagesofar[6]) {
            b = 1073741823;
          } else {
            b = badness((pagesofar[1] - pagesofar[0]), pagesofar[6]);
          }
        }
        if (b < 1073741823) {
          if (pi <= (-10000)) {
            c = pi;
          } else {
            if (b < 10000) {
              c = ((b + pi) + insertpenalties);
            } else {
              c = 100000;
            }
          }
        } else {
          c = b;
        }
        if (insertpenalties >= 10000) {
          c = 1073741823;
        }
        if (c <= leastpagecost) {
          {
            bestpagebreak = p;
            bestsize = pagesofar[0];
            leastpagecost = c;
            r = mem[mem_top].hh.rh;
            while (r != 30000) {
              {
                mem[(r + 2)].hh.lh = mem[(r + 2)].hh.rh;
                r = mem[r].hh.rh;
              }
            }
          }
        }
        if ((c == 1073741823) || (pi <= (-10000))) {
          {
            fireup(p);
            if (outputactive) {
              goto done;
            }
            goto contribution_done;
          }
        }
      }
    }
    if ((mem[p].hh.b0 < 10) || (mem[p].hh.b0 > 11)) {
      goto compute_cost;
    }
    add_glue:
    if (mem[p].hh.b0 == 11) {
      q = p;
    } else {
      {
        q = mem[(p + 1)].hh.lh;
        pagesofar[(2 + mem[q].hh.b0)] = (pagesofar[(2 + mem[q].hh.b0)] + mem[(q + 2)].cint);
        pagesofar[6] = (pagesofar[6] + mem[(q + 3)].cint);
        if ((mem[q].hh.b1 != 0) && (mem[(q + 3)].cint != 0)) {
          {
            {
              if (interaction == 3) {
                ;
              }
              printnl(262);
              print(994);
            }
            {
              helpptr = 4;
              helpline[3] = 995;
              helpline[2] = 963;
              helpline[1] = 964;
              helpline[0] = 922;
            }
            error();
            r = newspec(q);
            mem[r].hh.b1 = 0;
            deleteglueref(q);
            mem[(p + 1)].hh.lh = r;
            q = r;
          }
        }
      }
    }
    pagesofar[1] = ((pagesofar[1] + pagesofar[7]) + mem[(q + 1)].cint);
    pagesofar[7] = 0;
    compute_cost:
    if (pagesofar[7] > pagemaxdepth) {
      {
        pagesofar[1] = ((pagesofar[1] + pagesofar[7]) - pagemaxdepth);
        pagesofar[7] = pagemaxdepth;
      }
    }
    mem[pagetail].hh.rh = p;
    pagetail = p;
    mem[contribution_head].hh.rh = mem[p].hh.rh;
    mem[p].hh.rh = 0;
    goto contribution_done;
    drop_node:
    mem[contribution_head].hh.rh = mem[p].hh.rh;
    mem[p].hh.rh = 0;
    flushnodelist(p);
    contribution_done:
    ;
  } while (!(mem[contribution_head].hh.rh == 0));
  if (nestptr == 0) {
    curlist.tailfield = 29999;
  } else {
    nest[0].tailfield = 29999;
  }
  done:
  ;
}
