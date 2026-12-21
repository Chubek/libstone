#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 15b — WHATSITS (TeX.p §1350-§1370)
   ══════════════════════════════════════════════════════════════════ */

/* §1349 — newwhatsit (TeX.p:5406) */
void newwhatsit(int s, int w)
{
  uint16_t p = 0;
  p = getnode(w);
  mem[p].hh.b0 = 8;
  mem[p].hh.b1 = s;
  mem[curlist.tailfield].hh.rh = p;
  curlist.tailfield = p;
}


/* §1350 — newwritewhatsit (TeX.p:5409) */
void newwritewhatsit(int w)
{
  newwhatsit(curchr, w);
  if (w != 2) {
    scanfourbitint();
  } else {
    {
      scanint();
      if (curval < 0) {
        curval = 17;
      } else {
        if (curval > 15) {
          curval = 16;
        }
      }
    }
  }
  mem[(curlist.tailfield + 1)].hh.lh = curval;
}


/* §1350 — doextension (TeX.p:5413) */
void doextension()
{
  int k = 0;
  uint16_t p;
  switch (curchr) {
  case 0:
    {
      newwritewhatsit(3);
      scanoptionalequals();
      scanfilename();
      mem[(curlist.tailfield + 1)].hh.rh = curname;
      mem[(curlist.tailfield + 2)].hh.lh = curarea;
      mem[(curlist.tailfield + 2)].hh.rh = curext;
    }
    break;
  case 1:
    {
      k = curcs;
      newwritewhatsit(2);
      curcs = k;
      p = scantoks(0, 0);
      mem[(curlist.tailfield + 1)].hh.rh = defref;
    }
    break;
  case 2:
    {
      newwritewhatsit(2);
      mem[(curlist.tailfield + 1)].hh.rh = 0;
    }
    break;
  case 3:
    {
      newwhatsit(3, 2);
      mem[(curlist.tailfield + 1)].hh.lh = 0;
      p = scantoks(0, 1);
      mem[(curlist.tailfield + 1)].hh.rh = defref;
    }
    break;
  case 4:
    {
      getxtoken();
      if ((curcmd == 59) && (curchr <= 2)) {
        {
          p = curlist.tailfield;
          doextension();
          outwhat(curlist.tailfield);
          flushnodelist(curlist.tailfield);
          curlist.tailfield = p;
          mem[p].hh.rh = 0;
        }
      } else {
        backinput();
      }
    }
    break;
  case 5:
    if (abs(curlist.modefield) != 102) {
      reportillegalcase();
    } else {
      {
        newwhatsit(4, 2);
        scanint();
        if (curval <= 0) {
          curlist.auxfield.hh.rh = 0;
        } else {
          if (curval > 255) {
            curlist.auxfield.hh.rh = 0;
          } else {
            curlist.auxfield.hh.rh = curval;
          }
        }
        mem[(curlist.tailfield + 1)].hh.rh = curlist.auxfield.hh.rh;
        mem[(curlist.tailfield + 1)].hh.b0 = normmin(eqtb[left_hyphen_min_code].cint);
        mem[(curlist.tailfield + 1)].hh.b1 = normmin(eqtb[right_hyphen_min_code].cint);
      }
    }
    break;
  default:
    confusion(1291);
    break;
  }
}


/* §1376 — fixlanguage (TeX.p:5436) */
void fixlanguage()
{
  uint8_t l = 0;
  if (eqtb[language_code].cint <= 0) {
    l = 0;
  } else {
    if (eqtb[language_code].cint > 255) {
      l = 0;
    } else {
      l = eqtb[language_code].cint;
    }
  }
  if (l != curlist.auxfield.hh.rh) {
    {
      newwhatsit(4, 2);
      mem[(curlist.tailfield + 1)].hh.rh = l;
      curlist.auxfield.hh.rh = l;
      mem[(curlist.tailfield + 1)].hh.b0 = normmin(eqtb[left_hyphen_min_code].cint);
      mem[(curlist.tailfield + 1)].hh.b1 = normmin(eqtb[right_hyphen_min_code].cint);
    }
  }
}


/* §1068 — handlerightbrace (TeX.p:5444) */
void handlerightbrace()
{
  uint16_t p = 0;
  uint16_t q = 0;
  int d = 0;
  int f = 0;
  switch (curgroup) {
  case 1:
    unsave();
    break;
  case 0:
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(1044);
      }
      {
        helpptr = 2;
        helpline[1] = 1045;
        helpline[0] = 1046;
      }
      error();
    }
    break;
  case 14:
  case 15:
  case 16:
    extrarightbrace();
    break;
  case 2:
    package(0);
    break;
  case 3:
    {
      adjusttail = 29995;
      package(0);
    }
    break;
  case 4:
    {
      endgraf();
      package(0);
    }
    break;
  case 5:
    {
      endgraf();
      package(4);
    }
    break;
  case 11:
    {
      endgraf();
      q = eqtb[split_top_skip_code].hh.rh;
      mem[q].hh.rh = (mem[q].hh.rh + 1);
      d = eqtb[split_max_depth_code].cint;
      f = eqtb[floating_penalty_code].cint;
      unsave();
      saveptr = (saveptr - 1);
      p = vpackage(mem[curlist.headfield].hh.rh, 0, 1, 1073741823);
      popnest();
      if (savestack[(saveptr + 0)].cint < 255) {
        {
          {
            mem[curlist.tailfield].hh.rh = getnode(5);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = 3;
          mem[curlist.tailfield].hh.b1 = (savestack[(saveptr + 0)].cint + 0);
          mem[(curlist.tailfield + 3)].cint = (mem[(p + 3)].cint + mem[(p + 2)].cint);
          mem[(curlist.tailfield + 4)].hh.lh = mem[(p + 5)].hh.rh;
          mem[(curlist.tailfield + 4)].hh.rh = q;
          mem[(curlist.tailfield + 2)].cint = d;
          mem[(curlist.tailfield + 1)].cint = f;
        }
      } else {
        {
          {
            mem[curlist.tailfield].hh.rh = getnode(2);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = 5;
          mem[curlist.tailfield].hh.b1 = 0;
          mem[(curlist.tailfield + 1)].cint = mem[(p + 5)].hh.rh;
          deleteglueref(q);
        }
      }
      freenode(p, 7);
      if (nestptr == 0) {
        buildpage();
      }
    }
    break;
  case 8:
    {
      if ((curinput.locfield != 0) || ((curinput.indexfield != 6) && (curinput.indexfield != 3))) {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(1010);
          }
          {
            helpptr = 2;
            helpline[1] = 1011;
            helpline[0] = 1012;
          }
          error();
          do {
            gettoken();
          } while (!(curinput.locfield == 0));
        }
      }
      endtokenlist();
      endgraf();
      unsave();
      outputactive = 0;
      insertpenalties = 0;
      if (eqtb[box_base + 255].hh.rh != 0) {
        {
          {
            if (interaction == 3) {
              ;
            }
            printnl(262);
            print(1013);
          }
          printesc(409);
          printint(255);
          {
            helpptr = 3;
            helpline[2] = 1014;
            helpline[1] = 1015;
            helpline[0] = 1016;
          }
          boxerror(255);
        }
      }
      if (curlist.tailfield != curlist.headfield) {
        {
          mem[pagetail].hh.rh = mem[curlist.headfield].hh.rh;
          pagetail = curlist.tailfield;
        }
      }
      if (mem[page_head].hh.rh != 0) {
        {
          if (mem[contribution_head].hh.rh == 0) {
            nest[0].tailfield = pagetail;
          }
          mem[pagetail].hh.rh = mem[contribution_head].hh.rh;
          mem[contribution_head].hh.rh = mem[page_head].hh.rh;
          mem[page_head].hh.rh = 0;
          pagetail = page_head;
        }
      }
      popnest();
      buildpage();
    }
    break;
  case 10:
    builddiscretionary();
    break;
  case 6:
    {
      backinput();
      curtok = 6710;
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(625);
      }
      printesc(899);
      print(626);
      {
        helpptr = 1;
        helpline[0] = 1125;
      }
      inserror();
    }
    break;
  case 7:
    {
      endgraf();
      unsave();
      alignpeek();
    }
    break;
  case 12:
    {
      endgraf();
      unsave();
      saveptr = (saveptr - 2);
      p = vpackage(mem[curlist.headfield].hh.rh, savestack[(saveptr + 1)].cint, savestack[(saveptr + 0)].cint, 1073741823);
      popnest();
      {
        mem[curlist.tailfield].hh.rh = newnoad();
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      mem[curlist.tailfield].hh.b0 = 29;
      mem[(curlist.tailfield + 1)].hh.rh = 2;
      mem[(curlist.tailfield + 1)].hh.lh = p;
    }
    break;
  case 13:
    buildchoices();
    break;
  case 9:
    {
      unsave();
      saveptr = (saveptr - 1);
      mem[savestack[(saveptr + 0)].cint].hh.rh = 3;
      p = finmlist(0);
      mem[savestack[(saveptr + 0)].cint].hh.lh = p;
      if (p != 0) {
        if (mem[p].hh.rh == 0) {
          if (mem[p].hh.b0 == 16) {
            {
              if (mem[(p + 3)].hh.rh == 0) {
                if (mem[(p + 2)].hh.rh == 0) {
                  {
                    mem[savestack[(saveptr + 0)].cint].hh = mem[(p + 1)].hh;
                    freenode(p, 4);
                  }
                }
              }
            }
          } else {
            if (mem[p].hh.b0 == 28) {
              if (savestack[(saveptr + 0)].cint == (curlist.tailfield + 1)) {
                if (mem[curlist.tailfield].hh.b0 == 16) {
                  {
                    q = curlist.headfield;
                    while (mem[q].hh.rh != curlist.tailfield) {
                      q = mem[q].hh.rh;
                    }
                    mem[q].hh.rh = p;
                    freenode(curlist.tailfield, 4);
                    curlist.tailfield = p;
                  }
                }
              }
            }
          }
        }
      }
    }
    break;
  default:
    confusion(1047);
    break;
  }
}
