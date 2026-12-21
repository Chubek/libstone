#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 12c — ALIGNMENTS (TeX.p §770-§790)
   ══════════════════════════════════════════════════════════════════ */

/* §772 — pushalignment (TeX.p:3253) */
void pushalignment()
{
  uint16_t p = 0;
  p = getnode(5);
  mem[p].hh.rh = alignptr;
  mem[p].hh.lh = curalign;
  mem[(p + 1)].hh.lh = mem[align_head].hh.rh;
  mem[(p + 1)].hh.rh = curspan;
  mem[(p + 2)].cint = curloop;
  mem[(p + 3)].cint = alignstate;
  mem[(p + 4)].hh.lh = curhead;
  mem[(p + 4)].hh.rh = curtail;
  alignptr = p;
  curhead = getavail();
}


/* §772 — popalignment (TeX.p:3258) */
void popalignment()
{
  uint16_t p = 0;
  {
    mem[curhead].hh.rh = avail;
    avail = curhead;
  }
  p = alignptr;
  curtail = mem[(p + 4)].hh.rh;
  curhead = mem[(p + 4)].hh.lh;
  alignstate = mem[(p + 3)].cint;
  curloop = mem[(p + 2)].cint;
  curspan = mem[(p + 1)].hh.rh;
  mem[align_head].hh.rh = mem[(p + 1)].hh.lh;
  curalign = mem[p].hh.lh;
  alignptr = mem[p].hh.rh;
  freenode(p, 5);
}


/* §782 — getpreambletoken (TeX.p:3264) */
void getpreambletoken()
{
  for (;;) {
    gettoken();
    while (curchr == 256 && curcmd == 4) {   /* \span \span ... */
      gettoken();
      if (curcmd > 100) {                    /* a macro call: expand it */
        expand();
        gettoken();
      }
    }
    if (curcmd == 9)
      fatalerror(595);
    if (curcmd == 75 && curchr == 2893) {    /* \tabskip */
      scanoptionalequals();
      scanglue(2);
      if (eqtb[global_defs_code].cint > 0)
        geqdefine(tab_skip_code, 117, curval);
      else
        eqdefine(tab_skip_code, 117, curval);
      continue;
    }
    return;
  }
}


/* §783 — initalign (TeX.p:3271) */
/* \halign, \valign: scan the preamble and set up the alignment. */
void initalign()
{
  uint16_t savecsptr = curcs;
  uint16_t p;

  pushalignment();
  alignstate = -1000000;
  if (curlist.modefield == 203
      && (curlist.tailfield != curlist.headfield || curlist.auxfield.cint != 0)) {
    printnl(262);
    print(680);
    printesc(520);
    print(894);
    helpptr = 3;
    helpline[2] = 895;
    helpline[1] = 896;
    helpline[0] = 897;
    error();
    flushmath();
  }
  pushnest();
  if (curlist.modefield == 203) {
    curlist.modefield = -1;
    curlist.auxfield.cint = nest[nestptr - 2].auxfield.cint;
  } else if (curlist.modefield > 0) {
    curlist.modefield = -curlist.modefield;
  }
  scanspec(6, 0);
  mem[align_head].hh.rh = 0;
  curalign = align_head;
  curloop = 0;
  scannerstatus = 4;
  warningindex = savecsptr;
  alignstate = -1000000;
  for (;;) {                          /* one iteration per column template */
    mem[curalign].hh.rh = newparamglue(tab_skip_code);
    curalign = mem[curalign].hh.rh;
    if (curcmd == 5)                  /* \cr ends the preamble */
      break;
    /* The part of the template before #. */
    p = temp_head;
    mem[p].hh.rh = 0;
    for (;;) {
      getpreambletoken();
      if (curcmd == 6)                /* & ends this template */
        break;
      if (curcmd >= 4 && curcmd <= 5 && alignstate == -1000000) {
        if (p == temp_head && curloop == 0 && curcmd == 4)
          curloop = curalign;         /* a leading & repeats the last column */
        else {
          printnl(262);
          print(903);
          helpptr = 3;
          helpline[2] = 904;
          helpline[1] = 905;
          helpline[0] = 906;
          backerror();
          break;
        }
      } else if (curcmd != 10 || p != temp_head) {
        mem[p].hh.rh = getavail();
        p = mem[p].hh.rh;
        mem[p].hh.lh = curtok;
      }
    }
    /* Allocate the align record for this column. */
    mem[curalign].hh.rh = newnullbox();
    curalign = mem[curalign].hh.rh;
    mem[curalign].hh.lh = omit_template;
    mem[curalign + 1].cint = -1073741824;
    mem[curalign + 3].cint = mem[temp_head].hh.rh;
    /* The part of the template after #. */
    p = temp_head;
    mem[p].hh.rh = 0;
    for (;;) {
      getpreambletoken();
      if (curcmd >= 4 && curcmd <= 5 && alignstate == -1000000)
        break;
      if (curcmd == 6) {              /* a second # is not allowed */
        printnl(262);
        print(907);
        helpptr = 3;
        helpline[2] = 904;
        helpline[1] = 905;
        helpline[0] = 908;
        error();
        continue;
      }
      mem[p].hh.rh = getavail();
      p = mem[p].hh.rh;
      mem[p].hh.lh = curtok;
    }
    /* Append the |\endtemplate| token: it is a |\fi|, which closes the
       conditional that |\omit| opens. */
    mem[p].hh.rh = getavail();
    p = mem[p].hh.rh;
    mem[p].hh.lh = cs_token_flag + frozen_fi;
    mem[curalign + 2].cint = mem[temp_head].hh.rh;
  }
  scannerstatus = 0;
  newsavelevel(6);
  if (eqtb[every_cr_loc].hh.rh != 0)
    begintokenlist(eqtb[every_cr_loc].hh.rh, 13);
  alignpeek();
}


/* §787 — initspan (TeX.p:3309) */
void initspan(uint16_t p)
{
  pushnest();
  if (curlist.modefield == (-102)) {
    curlist.auxfield.hh.lh = 1000;
  } else {
    {
      curlist.auxfield.cint = (-65536000);
      normalparagraph();
    }
  }
  curspan = p;
}


/* §787 — initrow (TeX.p:3313) */
void initrow()
{
  pushnest();
  curlist.modefield = ((-103) - curlist.modefield);
  if (curlist.modefield == (-102)) {
    curlist.auxfield.hh.lh = 0;
  } else {
    curlist.auxfield.cint = 0;
  }
  {
    mem[curlist.tailfield].hh.rh = newglue(mem[(mem[align_head].hh.rh + 1)].hh.lh);
    curlist.tailfield = mem[curlist.tailfield].hh.rh;
  }
  mem[curlist.tailfield].hh.b1 = 12;
  curalign = mem[mem[align_head].hh.rh].hh.rh;
  curtail = curhead;
  initspan(curalign);
}


/* §788 — initcol (TeX.p:3320) */
void initcol()
{
  mem[(curalign + 5)].hh.lh = curcmd;
  if (curcmd == 63) {
    alignstate = 0;
  } else {
    {
      backinput();
      begintokenlist(mem[(curalign + 3)].cint, 1);
    }
  }
}


/* §791 — fincol (TeX.p:3324) */
int fincol()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t u = 0;
  int w = 0;
  int o = 0;
  uint16_t n = 0;
  if (curalign == 0) {
    confusion(909);
  }
  q = mem[curalign].hh.rh;
  if (q == 0) {
    confusion(909);
  }
  if (alignstate < 500000) {
    fatalerror(595);
  }
  p = mem[q].hh.rh;
  if ((p == 0) && (mem[(curalign + 5)].hh.lh < 257)) {
    if (curloop != 0) {
      {
        mem[q].hh.rh = newnullbox();
        p = mem[q].hh.rh;
        mem[p].hh.lh = omit_template;
        mem[(p + 1)].cint = (-1073741824);
        curloop = mem[curloop].hh.rh;
        q = 29996;
        r = mem[(curloop + 3)].cint;
        while (r != 0) {
          {
            mem[q].hh.rh = getavail();
            q = mem[q].hh.rh;
            mem[q].hh.lh = mem[r].hh.lh;
            r = mem[r].hh.rh;
          }
        }
        mem[q].hh.rh = 0;
        mem[(p + 3)].cint = mem[temp_head].hh.rh;
        q = 29996;
        r = mem[(curloop + 2)].cint;
        while (r != 0) {
          {
            mem[q].hh.rh = getavail();
            q = mem[q].hh.rh;
            mem[q].hh.lh = mem[r].hh.lh;
            r = mem[r].hh.rh;
          }
        }
        mem[q].hh.rh = 0;
        mem[(p + 2)].cint = mem[temp_head].hh.rh;
        curloop = mem[curloop].hh.rh;
        mem[p].hh.rh = newglue(mem[(curloop + 1)].hh.lh);
        mem[mem[p].hh.rh].hh.b1 = 12;
      }
    } else {
      {
        {
          if (interaction == 3) {
            ;
          }
          printnl(262);
          print(910);
        }
        printesc(899);
        {
          helpptr = 3;
          helpline[2] = 911;
          helpline[1] = 912;
          helpline[0] = 913;
        }
        mem[(curalign + 5)].hh.lh = 257;
        error();
      }
    }
  }
  if (mem[(curalign + 5)].hh.lh != 256) {
    {
      unsave();
      newsavelevel(6);
      {
        if (curlist.modefield == (-102)) {
          {
            adjusttail = curtail;
            u = hpack(mem[curlist.headfield].hh.rh, 0, 1);
            w = mem[(u + 1)].cint;
            curtail = adjusttail;
            adjusttail = 0;
          }
        } else {
          {
            u = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 0);
            w = mem[(u + 3)].cint;
          }
        }
        n = 0;
        if (curspan != curalign) {
          {
            q = curspan;
            do {
              n = (n + 1);
              q = mem[mem[q].hh.rh].hh.rh;
            } while (!(q == curalign));
            if (n > 255) {
              confusion(914);
            }
            q = curspan;
            while (mem[mem[q].hh.lh].hh.rh < n) {
              q = mem[q].hh.lh;
            }
            if (mem[mem[q].hh.lh].hh.rh > n) {
              {
                s = getnode(2);
                mem[s].hh.lh = mem[q].hh.lh;
                mem[s].hh.rh = n;
                mem[q].hh.lh = s;
                mem[(s + 1)].cint = w;
              }
            } else {
              if (mem[(mem[q].hh.lh + 1)].cint < w) {
                mem[(mem[q].hh.lh + 1)].cint = w;
              }
            }
          }
        } else {
          if (w > mem[(curalign + 1)].cint) {
            mem[(curalign + 1)].cint = w;
          }
        }
        mem[u].hh.b0 = 13;
        mem[u].hh.b1 = n;
        if (totalstretch[3] != 0) {
          o = 3;
        } else {
          if (totalstretch[2] != 0) {
            o = 2;
          } else {
            if (totalstretch[1] != 0) {
              o = 1;
            } else {
              o = 0;
            }
          }
        }
        mem[(u + 5)].hh.b1 = o;
        mem[(u + 6)].cint = totalstretch[o];
        if (totalshrink[3] != 0) {
          o = 3;
        } else {
          if (totalshrink[2] != 0) {
            o = 2;
          } else {
            if (totalshrink[1] != 0) {
              o = 1;
            } else {
              o = 0;
            }
          }
        }
        mem[(u + 5)].hh.b0 = o;
        mem[(u + 4)].cint = totalshrink[o];
        popnest();
        mem[curlist.tailfield].hh.rh = u;
        curlist.tailfield = u;
      }
      {
        mem[curlist.tailfield].hh.rh = newglue(mem[(mem[curalign].hh.rh + 1)].hh.lh);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      mem[curlist.tailfield].hh.b1 = 12;
      if (mem[curalign + 5].hh.lh >= 257)
        return 1;                     /* the column ended with \cr */
      initspan(p);
    }
  }
  alignstate = 1000000;
  do {
    getxtoken();
  } while (!(curcmd != 10));
  curalign = p;
  initcol();
  return 0;
}


/* §799 — finrow (TeX.p:3372) */
void finrow()
{
  uint16_t p = 0;
  if (curlist.modefield == (-102)) {
    {
      p = hpack(mem[curlist.headfield].hh.rh, 0, 1);
      popnest();
      appendtovlist(p);
      if (curhead != curtail) {
        {
          mem[curlist.tailfield].hh.rh = mem[curhead].hh.rh;
          curlist.tailfield = curtail;
        }
      }
    }
  } else {
    {
      p = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823);
      popnest();
      mem[curlist.tailfield].hh.rh = p;
      curlist.tailfield = p;
      curlist.auxfield.hh.lh = 1000;
    }
  }
  mem[p].hh.b0 = 13;
  mem[(p + 6)].cint = 0;
  if (eqtb[every_cr_loc].hh.rh != 0) {
    begintokenlist(eqtb[every_cr_loc].hh.rh, 13);
  }
  alignpeek();
}


/* §800 — finalign (TeX.p:3383) */
void finalign()
{
  uint16_t p = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t u = 0;
  uint16_t v = 0;
  int t = 0;
  int w = 0;
  int o = 0;
  uint16_t n = 0;
  int rulesave = 0;
  memoryword_t auxsave;
  if (curgroup != 6) {
    confusion(915);
  }
  unsave();
  if (curgroup != 6) {
    confusion(916);
  }
  unsave();
  if (nest[(nestptr - 1)].modefield == 203) {
    o = eqtb[display_indent_code].cint;
  } else {
    o = 0;
  }
  q = mem[mem[align_head].hh.rh].hh.rh;
  do {
    flushlist(mem[(q + 3)].cint);
    flushlist(mem[(q + 2)].cint);
    p = mem[mem[q].hh.rh].hh.rh;
    if (mem[(q + 1)].cint == (-1073741824)) {
      {
        mem[(q + 1)].cint = 0;
        r = mem[q].hh.rh;
        s = mem[(r + 1)].hh.lh;
        if (s != 0) {
          {
            mem[zero_glue].hh.rh = (mem[zero_glue].hh.rh + 1);
            deleteglueref(s);
            mem[(r + 1)].hh.lh = 0;
          }
        }
      }
    }
    if (mem[q].hh.lh != omit_template) {
      {
        t = (mem[(q + 1)].cint + mem[(mem[(mem[q].hh.rh + 1)].hh.lh + 1)].cint);
        r = mem[q].hh.lh;
        s = omit_template;
        mem[s].hh.lh = p;
        n = 1;
        do {
          mem[(r + 1)].cint = (mem[(r + 1)].cint - t);
          u = mem[r].hh.lh;
          while (mem[r].hh.rh > n) {
            {
              s = mem[s].hh.lh;
              n = (mem[mem[s].hh.lh].hh.rh + 1);
            }
          }
          if (mem[r].hh.rh < n) {
            {
              mem[r].hh.lh = mem[s].hh.lh;
              mem[s].hh.lh = r;
              mem[r].hh.rh = (mem[r].hh.rh - 1);
              s = r;
            }
          } else {
            {
              if (mem[(r + 1)].cint > mem[(mem[s].hh.lh + 1)].cint) {
                mem[(mem[s].hh.lh + 1)].cint = mem[(r + 1)].cint;
              }
              freenode(r, 2);
            }
          }
          r = u;
        } while (!(r == omit_template));
      }
    }
    mem[q].hh.b0 = 13;
    mem[q].hh.b1 = 0;
    mem[(q + 3)].cint = 0;
    mem[(q + 2)].cint = 0;
    mem[(q + 5)].hh.b1 = 0;
    mem[(q + 5)].hh.b0 = 0;
    mem[(q + 6)].cint = 0;
    mem[(q + 4)].cint = 0;
    q = p;
  } while (!(q == 0));
  saveptr = (saveptr - 2);
  packbeginline = (-curlist.mlfield);
  if (curlist.modefield == (-1)) {
    {
      rulesave = eqtb[overfull_rule_code].cint;
      eqtb[overfull_rule_code].cint = 0;
      p = hpack(mem[align_head].hh.rh, savestack[(saveptr + 1)].cint, savestack[(saveptr + 0)].cint);
      eqtb[overfull_rule_code].cint = rulesave;
    }
  } else {
    {
      q = mem[mem[align_head].hh.rh].hh.rh;
      do {
        mem[(q + 3)].cint = mem[(q + 1)].cint;
        mem[(q + 1)].cint = 0;
        q = mem[mem[q].hh.rh].hh.rh;
      } while (!(q == 0));
      p = vpackage(mem[align_head].hh.rh, savestack[(saveptr + 1)].cint, savestack[(saveptr + 0)].cint, 1073741823);
      q = mem[mem[align_head].hh.rh].hh.rh;
      do {
        mem[(q + 1)].cint = mem[(q + 3)].cint;
        mem[(q + 3)].cint = 0;
        q = mem[mem[q].hh.rh].hh.rh;
      } while (!(q == 0));
    }
  }
  packbeginline = 0;
  q = mem[curlist.headfield].hh.rh;
  s = curlist.headfield;
  while (q != 0) {
    {
      if (!(q >= himemmin)) {
        if (mem[q].hh.b0 == 13) {
          {
            if (curlist.modefield == (-1)) {
              {
                mem[q].hh.b0 = 0;
                mem[(q + 1)].cint = mem[(p + 1)].cint;
              }
            } else {
              {
                mem[q].hh.b0 = 1;
                mem[(q + 3)].cint = mem[(p + 3)].cint;
              }
            }
            mem[(q + 5)].hh.b1 = mem[(p + 5)].hh.b1;
            mem[(q + 5)].hh.b0 = mem[(p + 5)].hh.b0;
            mem[(q + 6)].gr = mem[(p + 6)].gr;
            mem[(q + 4)].cint = o;
            r = mem[mem[(q + 5)].hh.rh].hh.rh;
            s = mem[mem[(p + 5)].hh.rh].hh.rh;
            do {
              n = mem[r].hh.b1;
              t = mem[(s + 1)].cint;
              w = t;
              u = 29996;
              while (n > 0) {
                {
                  n = (n - 1);
                  s = mem[s].hh.rh;
                  v = mem[(s + 1)].hh.lh;
                  mem[u].hh.rh = newglue(v);
                  u = mem[u].hh.rh;
                  mem[u].hh.b1 = 12;
                  t = (t + mem[(v + 1)].cint);
                  if (mem[(p + 5)].hh.b0 == 1) {
                    {
                      if (mem[v].hh.b0 == mem[(p + 5)].hh.b1) {
                        t = (t + round(mem[(p + 6)].gr * mem[(v + 2)].cint));
                      }
                    }
                  } else {
                    if (mem[(p + 5)].hh.b0 == 2) {
                      {
                        if (mem[v].hh.b1 == mem[(p + 5)].hh.b1) {
                          t = (t - round(mem[(p + 6)].gr * mem[(v + 3)].cint));
                        }
                      }
                    }
                  }
                  s = mem[s].hh.rh;
                  mem[u].hh.rh = newnullbox();
                  u = mem[u].hh.rh;
                  t = (t + mem[(s + 1)].cint);
                  if (curlist.modefield == (-1)) {
                    mem[(u + 1)].cint = mem[(s + 1)].cint;
                  } else {
                    {
                      mem[u].hh.b0 = 1;
                      mem[(u + 3)].cint = mem[(s + 1)].cint;
                    }
                  }
                }
              }
              if (curlist.modefield == (-1)) {
                {
                  mem[(r + 3)].cint = mem[(q + 3)].cint;
                  mem[(r + 2)].cint = mem[(q + 2)].cint;
                  if (t == mem[(r + 1)].cint) {
                    {
                      mem[(r + 5)].hh.b0 = 0;
                      mem[(r + 5)].hh.b1 = 0;
                      mem[(r + 6)].gr = 0;
                    }
                  } else {
                    if (t > mem[(r + 1)].cint) {
                      {
                        mem[(r + 5)].hh.b0 = 1;
                        if (mem[(r + 6)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          mem[(r + 6)].gr = (double)(t - mem[(r + 1)].cint) / mem[(r + 6)].cint;
                        }
                      }
                    } else {
                      {
                        mem[(r + 5)].hh.b1 = mem[(r + 5)].hh.b0;
                        mem[(r + 5)].hh.b0 = 2;
                        if (mem[(r + 4)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          if ((mem[(r + 5)].hh.b1 == 0) && ((mem[(r + 1)].cint - t) > mem[(r + 4)].cint)) {
                            mem[(r + 6)].gr = 1;
                          } else {
                            mem[(r + 6)].gr = (double)(mem[(r + 1)].cint - t) / mem[(r + 4)].cint;
                          }
                        }
                      }
                    }
                  }
                  mem[(r + 1)].cint = w;
                  mem[r].hh.b0 = 0;
                }
              } else {
                {
                  mem[(r + 1)].cint = mem[(q + 1)].cint;
                  if (t == mem[(r + 3)].cint) {
                    {
                      mem[(r + 5)].hh.b0 = 0;
                      mem[(r + 5)].hh.b1 = 0;
                      mem[(r + 6)].gr = 0;
                    }
                  } else {
                    if (t > mem[(r + 3)].cint) {
                      {
                        mem[(r + 5)].hh.b0 = 1;
                        if (mem[(r + 6)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          mem[(r + 6)].gr = (double)(t - mem[(r + 3)].cint) / mem[(r + 6)].cint;
                        }
                      }
                    } else {
                      {
                        mem[(r + 5)].hh.b1 = mem[(r + 5)].hh.b0;
                        mem[(r + 5)].hh.b0 = 2;
                        if (mem[(r + 4)].cint == 0) {
                          mem[(r + 6)].gr = 0;
                        } else {
                          if ((mem[(r + 5)].hh.b1 == 0) && ((mem[(r + 3)].cint - t) > mem[(r + 4)].cint)) {
                            mem[(r + 6)].gr = 1;
                          } else {
                            mem[(r + 6)].gr = (double)(mem[(r + 3)].cint - t) / mem[(r + 4)].cint;
                          }
                        }
                      }
                    }
                  }
                  mem[(r + 3)].cint = w;
                  mem[r].hh.b0 = 1;
                }
              }
              mem[(r + 4)].cint = 0;
              if (u != 29996) {
                {
                  mem[u].hh.rh = mem[r].hh.rh;
                  mem[r].hh.rh = mem[temp_head].hh.rh;
                  r = u;
                }
              }
              r = mem[mem[r].hh.rh].hh.rh;
              s = mem[mem[s].hh.rh].hh.rh;
            } while (!(r == 0));
          }
        } else {
          if (mem[q].hh.b0 == 2) {
            {
              if (mem[(q + 1)].cint == (-1073741824)) {
                mem[(q + 1)].cint = mem[(p + 1)].cint;
              }
              if (mem[(q + 3)].cint == (-1073741824)) {
                mem[(q + 3)].cint = mem[(p + 3)].cint;
              }
              if (mem[(q + 2)].cint == (-1073741824)) {
                mem[(q + 2)].cint = mem[(p + 2)].cint;
              }
              if (o != 0) {
                {
                  r = mem[q].hh.rh;
                  mem[q].hh.rh = 0;
                  q = hpack(q, 0, 1);
                  mem[(q + 4)].cint = o;
                  mem[q].hh.rh = r;
                  mem[s].hh.rh = q;
                }
              }
            }
          }
        }
      }
      s = q;
      q = mem[q].hh.rh;
    }
  }
  flushnodelist(p);
  popalignment();
  auxsave = curlist.auxfield;
  p = mem[curlist.headfield].hh.rh;
  q = curlist.tailfield;
  popnest();
  if (curlist.modefield == 203) {
    {
      doassignments();
      if (curcmd != 3) {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(1170);
          }
          {
            helpptr = 2;
            helpline[1] = 895;
            helpline[0] = 896;
          }
          backerror();
        }
      } else {
        {
          getxtoken();
          if (curcmd != 3) {
            {
              {
                if (interaction == 3) {
                  ;
                }
                printnl(262);
                print(1166);
              }
              {
                helpptr = 2;
                helpline[1] = 1167;
                helpline[0] = 1168;
              }
              backerror();
            }
          }
        }
      }
      popnest();
      {
        mem[curlist.tailfield].hh.rh = newpenalty(eqtb[pre_display_penalty_code].cint);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      {
        mem[curlist.tailfield].hh.rh = newparamglue(above_display_skip_code);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      mem[curlist.tailfield].hh.rh = p;
      if (p != 0) {
        curlist.tailfield = q;
      }
      {
        mem[curlist.tailfield].hh.rh = newpenalty(eqtb[post_display_penalty_code].cint);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      {
        mem[curlist.tailfield].hh.rh = newparamglue(below_display_skip_code);
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      curlist.auxfield.cint = auxsave.cint;
      resumeafterdisplay();
    }
  } else {
    {
      curlist.auxfield = auxsave;
      mem[curlist.tailfield].hh.rh = p;
      if (p != 0) {
        curlist.tailfield = q;
      }
      if (curlist.modefield == 1) {
        buildpage();
      }
    }
  }
}


/* §782 — alignpeek (TeX.p:3270) */
void alignpeek()
{
  for (;;) {
    alignstate = 1000000;
    do {
      getxtoken();
    } while (curcmd == 10);
    if (curcmd == 34) {
      scanleftbrace();
      newsavelevel(7);
      if (curlist.modefield == (-1))
        normalparagraph();
      return;
    }
    if (curcmd == 2) {
      finalign();
      return;
    }
    if (curcmd == 5 && curchr == 258)
      continue;                       /* \crcr: look at the next token */
    initrow();
    initcol();
    return;
  }
}


/* §826 — finiteshrink (TeX.p:3495) */
uint16_t finiteshrink(uint16_t p)
{
  uint16_t q = 0;
  uint16_t result = (uint16_t)0;
  if (noshrinkerroryet) {
    {
      noshrinkerroryet = 0;
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(917);
      }
      {
        helpptr = 5;
        helpline[4] = 918;
        helpline[3] = 919;
        helpline[2] = 920;
        helpline[1] = 921;
        helpline[0] = 922;
      }
      error();
    }
  }
  q = newspec(p);
  mem[q].hh.b1 = 0;
  deleteglueref(p);
  result = q;
  return result;
}
