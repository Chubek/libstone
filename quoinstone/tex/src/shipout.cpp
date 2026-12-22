#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 15 — DVI OUTPUT (TeX.p §594-§620)
   ══════════════════════════════════════════════════════════════════ */

/* §597 — writedvi (TeX.p:2374) */
void writedvi(int a, int b)
{
  int k = 0;
  for (k = a; k <= b; ++k) {
    tex_byte_write(&(dvifile), dvibuf[k]);
  }
}


/* Write one byte to the DVI buffer, flushing it when full (§601). */
void dvi_out(int b)
{
  dvibuf[dviptr] = (uint8_t)b;
  ++dviptr;
  if (dviptr == dvilimit)
    dviswap();
}

/* §598 — dviswap (TeX.p:2376) */
void dviswap()
{
  if (dvilimit == dvibufsize) {
    {
      writedvi(0, (halfbuf - 1));
      dvilimit = halfbuf;
      dvioffset = (dvioffset + dvibufsize);
      dviptr = 0;
    }
  } else {
    {
      writedvi(halfbuf, (dvibufsize - 1));
      dvilimit = dvibufsize;
    }
  }
  dvigone = (dvigone + halfbuf);
}


/* §600 — dvifour (TeX.p:2380) */
void dvifour(int x)
{
  if (x >= 0) {
    {
      dvi_out((x / 16777216));
    }
  } else {
    {
      x = (x + 1073741824);
      x = (x + 1073741824);
      {
        dvi_out(((x / 16777216) + 128));
      }
    }
  }
  x = (x % 16777216);
  {
    dvi_out((x / 65536));
  }
  x = (x % 65536);
  {
    dvi_out((x / 256));
  }
  {
    dvi_out((x % 256));
  }
}


/* §601 — dvipop (TeX.p:2391) */
void dvipop(int l)
{
  if ((l == (dvioffset + dviptr)) && (dviptr > 0)) {
    dviptr = (dviptr - 1);
  } else {
    {
      dvi_out(142);
    }
  }
}


/* §602 — dvifontdef (TeX.p:2395) */
void dvifontdef(int f)
{
  int k = 0;
  {
    dvi_out(243);
  }
  {
    dvi_out((f - 1));
  }
  {
    dvi_out((fontcheck[f].b0 - 0));
  }
  {
    dvi_out((fontcheck[f].b1 - 0));
  }
  {
    dvi_out((fontcheck[f].b2 - 0));
  }
  {
    dvi_out((fontcheck[f].b3 - 0));
  }
  dvifour(fontsize[f]);
  dvifour(fontdsize[f]);
  {
    dvi_out((strstart[(fontarea[f] + 1)] - strstart[fontarea[f]]));
  }
  {
    dvi_out((strstart[(fontname[f] + 1)] - strstart[fontname[f]]));
  }
  for (k = strstart[fontarea[f]]; k <= (strstart[(fontarea[f] + 1)] - 1); ++k) {
    {
      dvi_out(strpool[k]);
    }
  }
  for (k = strstart[fontname[f]]; k <= (strstart[(fontname[f] + 1)] - 1); ++k) {
    {
      dvi_out(strpool[k]);
    }
  }
}


/* §607 — movement (TeX.p:2417) */
/* Record a DVI movement of |w| units in direction |o| (157 = down,
   143 = right).  Consecutive movements in the same direction are merged when
   the buffer is flushed, which is what |prunemovements| and |dviswap| use. */
void movement(int w, uint8_t o)
{
  int mstate = 0, k;
  uint16_t p, q;

  q = getnode(3);
  mem[q + 1].cint = w;
  mem[q + 2].cint = dvioffset + dviptr;
  if (o == 157) {
    mem[q].hh.rh = downptr;
    downptr = q;
  } else {
    mem[q].hh.rh = rightptr;
    rightptr = q;
  }
  p = mem[q].hh.rh;
  while (p != 0) {
    bool merge = false;
    if (mem[p + 1].cint == w) {
      switch (mstate + mem[p].hh.lh) {
      case 3:
      case 4:
      case 15:
      case 16:
        if (mem[p + 2].cint < dvigone)
          p = 0;
        else {
          k = mem[p + 2].cint - dvioffset;
          if (k < 0)
            k = k + dvibufsize;
          dvibuf[k] = dvibuf[k] + 5;
          mem[p].hh.lh = 1;
          merge = true;
        }
        break;
      case 5:
      case 9:
      case 11:
        if (mem[p + 2].cint < dvigone)
          p = 0;
        else {
          k = mem[p + 2].cint - dvioffset;
          if (k < 0)
            k = k + dvibufsize;
          dvibuf[k] = dvibuf[k] + 10;
          mem[p].hh.lh = 2;
          merge = true;
        }
        break;
      case 1:
      case 2:
      case 8:
      case 13:
        merge = true;
        break;
      default:
        break;
      }
    } else {
      switch (mstate + mem[p].hh.lh) {
      case 1:
        mstate = 6;
        break;
      case 2:
        mstate = 12;
        break;
      case 8:
      case 13:
        p = 0;                        /* stop looking for a merge */
        break;
      default:
        break;
      }
    }
    if (merge) {                      /* L40: reuse the earlier movement */
      mem[q].hh.lh = mem[p].hh.lh;
      if (mem[q].hh.lh == 1) {
        dvi_out(o + 4);
        while (mem[q].hh.rh != p) {
          q = mem[q].hh.rh;
          switch (mem[q].hh.lh) {
          case 3:
            mem[q].hh.lh = 5;
            break;
          case 4:
            mem[q].hh.lh = 6;
            break;
          }
        }
      } else {
        dvi_out(o + 9);
        while (mem[q].hh.rh != p) {
          q = mem[q].hh.rh;
          switch (mem[q].hh.lh) {
          case 3:
            mem[q].hh.lh = 4;
            break;
          case 5:
            mem[q].hh.lh = 6;
            break;
          }
        }
      }
      return;
    }
    if (p == 0)
      break;
    p = mem[p].hh.rh;
  }
  /* L45: no merge was possible; emit the movement */
  mem[q].hh.lh = 3;
  if (abs(w) >= 8388608) {
    dvi_out(o + 3);
    dvifour(w);
  } else if (abs(w) >= 32768) {
    dvi_out(o + 2);
    if (w < 0)
      w = w + 16777216;
    dvi_out(w / 65536);
    w = w % 65536;
    dvi_out(w / 256);
    dvi_out(w % 256);
  } else if (abs(w) >= 128) {
    dvi_out(o + 1);
    if (w < 0)
      w = w + 65536;
    dvi_out(w / 256);
    dvi_out(w % 256);
  } else {
    dvi_out(o);
    if (w < 0)
      w = w + 256;
    dvi_out(w % 256);
  }
}


/* §615 — prunemovements (TeX.p:2456) */
/* Discard the recorded movements that lie outside the current page. */
void prunemovements(int l)
{
  uint16_t p;

  while (downptr != 0 && mem[downptr + 2].cint >= l) {
    p = downptr;
    downptr = mem[p].hh.rh;
    freenode(p, 3);
  }
  while (rightptr != 0 && mem[rightptr + 2].cint >= l) {
    p = rightptr;
    rightptr = mem[p].hh.rh;
    freenode(p, 3);
  }
}


/* §1368 — specialout (TeX.p:2463) */
void specialout(uint16_t p)
{
  int oldsetting = 0;
  int k = 0;
  if (curh != dvih) {
    {
      movement((curh - dvih), 143);
      dvih = curh;
    }
  }
  if (curv != dviv) {
    {
      movement((curv - dviv), 157);
      dviv = curv;
    }
  }
  oldsetting = selector;
  selector = 21;
  showtokenlist(mem[mem[(p + 1)].hh.rh].hh.rh, 0, (poolsize - poolptr));
  selector = oldsetting;
  {
    if ((poolptr + 1) > poolsize) {
      overflow(257, (poolsize - initpoolptr));
    }
  }
  if ((poolptr - strstart[strptr]) < 256) {
    {
      {
        dvi_out(239);
      }
      {
        dvi_out((poolptr - strstart[strptr]));
      }
    }
  } else {
    {
      {
        dvi_out(242);
      }
      dvifour(poolptr - strstart[strptr]);
    }
  }
  for (k = strstart[strptr]; k <= (poolptr - 1); ++k) {
    {
      dvi_out(strpool[k]);
    }
  }
  poolptr = strstart[strptr];
}


/* §1370 — writeout (TeX.p:2481) */
void writeout(uint16_t p)
{
  int oldsetting = 0;
  int oldmode = 0;
  int j = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  q = getavail();
  mem[q].hh.lh = 637;
  r = getavail();
  mem[q].hh.rh = r;
  mem[r].hh.lh = 6717;
  begintokenlist(q, 4);
  begintokenlist(mem[(p + 1)].hh.rh, 15);
  q = getavail();
  mem[q].hh.lh = 379;
  begintokenlist(q, 4);
  oldmode = curlist.modefield;
  curlist.modefield = 0;
  curcs = writeloc;
  q = scantoks(0, 1);
  gettoken();
  if (curtok != 6717) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(1297);
      }
      {
        helpptr = 2;
        helpline[1] = 1298;
        helpline[0] = 1012;
      }
      error();
      do {
        gettoken();
      } while (!(curtok == 6717));
    }
  }
  curlist.modefield = oldmode;
  endtokenlist();
  oldsetting = selector;
  j = mem[(p + 1)].hh.lh;
  if (writeopen[j]) {
    selector = j;
  } else {
    {
      if ((j == 17) && (selector == 19)) {
        selector = 18;
      }
      printnl(338);
    }
  }
  tokenshow(defref);
  println();
  flushlist(defref);
  selector = oldsetting;
}


/* §1373 — outwhat (TeX.p:2495) */
void outwhat(uint16_t p)
{
  int j = 0;
  switch (mem[p].hh.b1) {
  case 0:
  case 1:
  case 2:
    if (!doingleaders) {
      {
        j = mem[(p + 1)].hh.lh;
        if (mem[p].hh.b1 == 1) {
          writeout(p);
        } else {
          {
            if (writeopen[j]) {
              aclose(&(writefile[j]));
            }
            if (mem[p].hh.b1 == 2) {
              writeopen[j] = 0;
            } else {
              if (j < 16) {
                {
                  curname = mem[(p + 1)].hh.rh;
                  curarea = mem[(p + 2)].hh.lh;
                  curext = mem[(p + 2)].hh.rh;
                  if (curext == 338) {
                    curext = 791;
                  }
                  packfilename(curname, curarea, curext);
                  while (!aopenout(&(writefile[j]))) {
                    promptfilename(1300, 791);
                  }
                  writeopen[j] = 1;
                }
              }
            }
          }
        }
      }
    }
    break;
  case 3:
    specialout(p);
    break;
  case 4:
    ;
    break;
  default:
    confusion(1299);
    break;
  }
}


/* §1374 — hlistout (TeX.p:2505) */
/* Ship out an hlist (or unset list) to the DVI file. */
void hlistout()
{
  int baseline, leftedge, saveh, savev;
  uint16_t thisbox, p, leaderbox;
  int gorder, gsign, saveloc, leaderwd, lx, outerdoingleaders, edge, curg = 0;
  double gluetemp, curglue = 0;

  thisbox = tempptr;
  gorder = mem[thisbox + 5].hh.b1;
  gsign = mem[thisbox + 5].hh.b0;
  p = mem[thisbox + 5].hh.rh;
  curs = curs + 1;
  if (curs > 0) {
    dvibuf[dviptr] = 141;              /* push */
    ++dviptr;
    if (dviptr == dvilimit)
      dviswap();
  }
  if (curs > maxpush)
    maxpush = curs;
  saveloc = dvioffset + dviptr;
  baseline = curv;
  leftedge = curh;
  while (p != 0) {
    bool rule_special = false;         /* run the L14 code */
    bool add_rulewd = false;           /* run the L13 code */

    if (p >= himemmin) {               /* a run of character nodes */
      if (curh != dvih) {
        movement(curh - dvih, 143);
        dvih = curh;
      }
      if (curv != dviv) {
        movement(curv - dviv, 157);
        dviv = curv;
      }
      do {
        f = mem[p].hh.b0;
        c = mem[p].hh.b1;
        if (f != dvif) {
          if (!fontused[f]) {
            dvifontdef(f);
            fontused[f] = 1;
          }
          if (f <= 64) {
            dvibuf[dviptr] = f + 170;
            ++dviptr;
            if (dviptr == dvilimit)
              dviswap();
          } else {
            dvibuf[dviptr] = 235;
            ++dviptr;
            if (dviptr == dvilimit)
              dviswap();
            dvibuf[dviptr] = f - 1;
            ++dviptr;
            if (dviptr == dvilimit)
              dviswap();
          }
          dvif = f;
        }
        if (c >= 128) {
          dvibuf[dviptr] = 128;
          ++dviptr;
          if (dviptr == dvilimit)
            dviswap();
        }
        dvibuf[dviptr] = c - 0;
        ++dviptr;
        if (dviptr == dvilimit)
          dviswap();
        curh = curh + fontinfo[widthbase[f] + fontinfo[charbase[f] + c].qqqq.b0].cint;
        p = mem[p].hh.rh;
      } while (p >= himemmin);
      dvih = curh;
      continue;
    }
    switch (mem[p].hh.b0) {
    case 0:                           /* a box */
    case 1:
      if (mem[p + 5].hh.rh == 0) {
        curh = curh + mem[p + 1].cint;
      } else {
        saveh = dvih;
        savev = dviv;
        curv = baseline + mem[p + 4].cint;
        tempptr = p;
        edge = curh;
        if (mem[p].hh.b0 == 1)
          vlistout();
        else
          hlistout();
        dvih = saveh;
        dviv = savev;
        curh = edge + mem[p + 1].cint;
        curv = baseline;
      }
      break;
    case 2:                           /* a rule */
      ruleht = mem[p + 3].cint;
      ruledp = mem[p + 2].cint;
      rulewd = mem[p + 1].cint;
      rule_special = true;
      add_rulewd = true;
      break;
    case 8:                           /* a whatsit */
      outwhat(p);
      break;
    case 10:                          /* glue */
    {
      g = mem[p + 1].hh.lh;
      rulewd = mem[g + 1].cint - curg;
      if (gsign != 0) {
        if (gsign == 1) {
          if (mem[g].hh.b0 == gorder) {
            curglue = curglue + mem[g + 2].cint;
            gluetemp = mem[thisbox + 6].gr * curglue;
            if (gluetemp > 1000000000)
              gluetemp = 1000000000;
            else if (gluetemp < -1000000000)
              gluetemp = -1000000000;
            curg = round(gluetemp);
          }
        } else if (mem[g].hh.b1 == gorder) {
          curglue = curglue - mem[g + 3].cint;
          gluetemp = mem[thisbox + 6].gr * curglue;
          if (gluetemp > 1000000000)
            gluetemp = 1000000000;
          else if (gluetemp < -1000000000)
            gluetemp = -1000000000;
          curg = round(gluetemp);
        }
      }
      rulewd = rulewd + curg;
      if (mem[p].hh.b1 >= 100) {      /* leaders */
        leaderbox = mem[p + 1].hh.rh;
        if (mem[leaderbox].hh.b0 == 2) {
          ruleht = mem[leaderbox + 3].cint;
          ruledp = mem[leaderbox + 2].cint;
          rule_special = true;
          add_rulewd = true;
          break;
        }
        leaderwd = mem[leaderbox + 1].cint;
        if (leaderwd > 0 && rulewd > 0) {
          rulewd = rulewd + 10;
          edge = curh + rulewd;
          lx = 0;
          if (mem[p].hh.b1 == 100) {
            saveh = curh;
            curh = leftedge + leaderwd * ((curh - leftedge) / leaderwd);
            if (curh < saveh)
              curh = curh + leaderwd;
          } else {
            lq = rulewd / leaderwd;
            lr = rulewd % leaderwd;
            if (mem[p].hh.b1 == 101) {
              curh = curh + lr / 2;
            } else {
              lx = lr / (lq + 1);
              curh = curh + (lr - (lq - 1) * lx) / 2;
            }
          }
          while (curh + leaderwd <= edge) {
            curv = baseline + mem[leaderbox + 4].cint;
            if (curv != dviv) {
              movement(curv - dviv, 157);
              dviv = curv;
            }
            savev = dviv;
            if (curh != dvih) {
              movement(curh - dvih, 143);
              dvih = curh;
            }
            saveh = dvih;
            tempptr = leaderbox;
            outerdoingleaders = doingleaders;
            doingleaders = 1;
            if (mem[leaderbox].hh.b0 == 1)
              vlistout();
            else
              hlistout();
            doingleaders = outerdoingleaders;
            dviv = savev;
            dvih = saveh;
            curv = baseline;
            curh = saveh + leaderwd + lx;
          }
          curh = edge - 10;
          break;                      /* no rule for leaders: just advance */
        }
      }
      add_rulewd = true;
      break;
    }
    case 9:                           /* math */
    case 11:                          /* kern */
      curh = curh + mem[p + 1].cint;
      break;
    case 6:                           /* a ligature masquerades as a char */
      mem[tok_head] = mem[p + 1];
      mem[tok_head].hh.rh = mem[p].hh.rh;
      p = tok_head;
      continue;                       /* reprocess at the top */
    default:
      break;
    }
    if (rule_special) {               /* L14: emit a rule */
      if (ruleht == -1073741824)
        ruleht = mem[thisbox + 3].cint;
      if (ruledp == -1073741824)
        ruledp = mem[thisbox + 2].cint;
      ruleht = ruleht + ruledp;
      if (ruleht > 0 && rulewd > 0) {
        if (curh != dvih) {
          movement(curh - dvih, 143);
          dvih = curh;
        }
        curv = baseline + ruledp;
        if (curv != dviv) {
          movement(curv - dviv, 157);
          dviv = curv;
        }
        dvibuf[dviptr] = 132;         /* set_rule: also advances horizontally */
        ++dviptr;
        if (dviptr == dvilimit)
          dviswap();
        dvifour(ruleht);
        dvifour(rulewd);
        curv = baseline;
        dvih = dvih + rulewd;
      }
    }
    if (add_rulewd)                   /* L13 */
      curh = curh + rulewd;
    p = mem[p].hh.rh;                 /* L15 */
  }
  prunemovements(saveloc);
  if (curs > 0)
    dvipop(saveloc);
  curs = curs - 1;
}


/* §618 — vlistout (TeX.p:2462) */
/* Ship out a vlist to the DVI file. */
void vlistout()
{
  int leftedge, topedge, saveh, savev;
  uint16_t thisbox, p, leaderbox;
  int gorder, gsign, saveloc, leaderht, lx, outerdoingleaders, edge, curg = 0;
  double gluetemp, curglue = 0;

  thisbox = tempptr;
  gorder = mem[thisbox + 5].hh.b1;
  gsign = mem[thisbox + 5].hh.b0;
  p = mem[thisbox + 5].hh.rh;
  curs = curs + 1;
  if (curs > 0) {
    dvibuf[dviptr] = 141;              /* push */
    ++dviptr;
    if (dviptr == dvilimit)
      dviswap();
  }
  if (curs > maxpush)
    maxpush = curs;
  saveloc = dvioffset + dviptr;
  leftedge = curh;
  curv = curv - mem[thisbox + 3].cint;
  topedge = curv;
  while (p != 0) {
    bool rule_special = false;
    bool add_ruleht = false;

    if (p >= himemmin)
      confusion(828);                  /* a character in a vlist */
    else {
      switch (mem[p].hh.b0) {
      case 0:                          /* a box */
      case 1:
        if (mem[p + 5].hh.rh == 0) {
          curv = curv + mem[p + 3].cint + mem[p + 2].cint;
        } else {
          curv = curv + mem[p + 3].cint;
          if (curv != dviv) {
            movement(curv - dviv, 157);
            dviv = curv;
          }
          saveh = dvih;
          savev = dviv;
          curh = leftedge + mem[p + 4].cint;
          tempptr = p;
          if (mem[p].hh.b0 == 1)
            vlistout();
          else
            hlistout();
          dvih = saveh;
          dviv = savev;
          curv = savev + mem[p + 2].cint;
          curh = leftedge;
        }
        break;
      case 2:                          /* a rule */
        ruleht = mem[p + 3].cint;
        ruledp = mem[p + 2].cint;
        rulewd = mem[p + 1].cint;
        rule_special = true;
        break;
      case 8:                          /* a whatsit */
        outwhat(p);
        break;
      case 10:                         /* glue */
      {
        g = mem[p + 1].hh.lh;
        ruleht = mem[g + 1].cint - curg;
        if (gsign != 0) {
          if (gsign == 1) {
            if (mem[g].hh.b0 == gorder) {
              curglue = curglue + mem[g + 2].cint;
              gluetemp = mem[thisbox + 6].gr * curglue;
              if (gluetemp > 1000000000)
                gluetemp = 1000000000;
              else if (gluetemp < -1000000000)
                gluetemp = -1000000000;
              curg = round(gluetemp);
            }
          } else if (mem[g].hh.b1 == gorder) {
            curglue = curglue - mem[g + 3].cint;
            gluetemp = mem[thisbox + 6].gr * curglue;
            if (gluetemp > 1000000000)
              gluetemp = 1000000000;
            else if (gluetemp < -1000000000)
              gluetemp = -1000000000;
            curg = round(gluetemp);
          }
        }
        ruleht = ruleht + curg;
        if (mem[p].hh.b1 >= 100) {     /* leaders */
          leaderbox = mem[p + 1].hh.rh;
          if (mem[leaderbox].hh.b0 == 2) {
            rulewd = mem[leaderbox + 1].cint;
            ruledp = 0;
            rule_special = true;
            break;
          }
          leaderht = mem[leaderbox + 3].cint + mem[leaderbox + 2].cint;
          if (leaderht > 0 && ruleht > 0) {
            ruleht = ruleht + 10;
            edge = curv + ruleht;
            lx = 0;
            if (mem[p].hh.b1 == 100) {
              savev = curv;
              curv = topedge + leaderht * ((curv - topedge) / leaderht);
              if (curv < savev)
                curv = curv + leaderht;
            } else {
              lq = ruleht / leaderht;
              lr = ruleht % leaderht;
              if (mem[p].hh.b1 == 101) {
                curv = curv + lr / 2;
              } else {
                lx = lr / (lq + 1);
                curv = curv + (lr - (lq - 1) * lx) / 2;
              }
            }
            while (curv + leaderht <= edge) {
              curh = leftedge + mem[leaderbox + 4].cint;
              if (curh != dvih) {
                movement(curh - dvih, 143);
                dvih = curh;
              }
              saveh = dvih;
              curv = curv + mem[leaderbox + 3].cint;
              if (curv != dviv) {
                movement(curv - dviv, 157);
                dviv = curv;
              }
              savev = dviv;
              tempptr = leaderbox;
              outerdoingleaders = doingleaders;
              doingleaders = 1;
              if (mem[leaderbox].hh.b0 == 1)
                vlistout();
              else
                hlistout();
              doingleaders = outerdoingleaders;
              dviv = savev;
              dvih = saveh;
              curh = leftedge;
              curv = savev - mem[leaderbox + 3].cint + leaderht + lx;
            }
            curv = edge - 10;
            break;                    /* no rule for leaders: just advance */
          }
        }
        add_ruleht = true;
        break;
      }
      case 11:                         /* kern */
        curv = curv + mem[p + 1].cint;
        break;
      default:
        break;
      }
    }
    if (rule_special) {                /* L14: emit a rule */
      if (rulewd == -1073741824)
        rulewd = mem[thisbox + 1].cint;
      ruleht = ruleht + ruledp;
      curv = curv + ruleht;
      if (ruleht > 0 && rulewd > 0) {
        if (curh != dvih) {
          movement(curh - dvih, 143);
          dvih = curh;
        }
        if (curv != dviv) {
          movement(curv - dviv, 157);
          dviv = curv;
        }
        dvibuf[dviptr] = 137;          /* put_rule */
        ++dviptr;
        if (dviptr == dvilimit)
          dviswap();
        dvifour(ruleht);
        dvifour(rulewd);
      }
    }
    if (add_ruleht)                    /* L13 */
      curv = curv + ruleht;
    p = mem[p].hh.rh;                  /* L15 */
  }
  prunemovements(saveloc);
  if (curs > 0)
    dvipop(saveloc);
  curs = curs - 1;
}


/* Finish a |shipout|, whether the page was output or rejected (§638). */
static void shipout_finish(uint16_t p)
{
  if (eqtb[tracing_output_code].cint <= 0)
    printchar(']');
  deadcycles = 0;
  flush_output(termout);
  flushnodelist(p);
}

/* §638 — shipout (TeX.p:2643) */
void shipout(uint16_t p)
{
  int pageloc = 0;
  int j = 0;
  int k = 0;
  int s = 0;
  int oldsetting = 0;
  if (eqtb[tracing_output_code].cint > 0) {
    {
      printnl(338);
      println();
      print(829);
    }
  }
  if (termoffset > (maxprintline - 9)) {
    println();
  } else {
    if ((termoffset > 0) || (fileoffset > 0)) {
      printchar(32);
    }
  }
  printchar(91);
  j = 9;
  while ((eqtb[count_base + j].cint == 0) && (j > 0)) {
    j = (j - 1);
  }
  for (k = 0; k <= j; ++k) {
    {
      printint(eqtb[count_base + k].cint);
      if (k < j) {
        printchar(46);
      }
    }
  }
  flush_output(termout);
  if (eqtb[tracing_output_code].cint > 0) {
    {
      printchar(93);
      begindiagnostic();
      showbox(p);
      enddiagnostic(1);
    }
  }
  const long long page_height = static_cast<long long>(mem[p + 3].cint)
                              + mem[p + 2].cint + eqtb[v_offset_code].cint;
  const long long page_width = static_cast<long long>(mem[p + 1].cint)
                             + eqtb[h_offset_code].cint;
  if (mem[p + 3].cint > 1073741823 || mem[p + 2].cint > 1073741823 ||
      page_height > 1073741823 || page_width > 1073741823) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(833);
      }
      {
        helpptr = 2;
        helpline[1] = 834;
        helpline[0] = 835;
      }
      error();
      if (eqtb[tracing_output_code].cint <= 0) {
        {
          begindiagnostic();
          printnl(836);
          showbox(p);
          enddiagnostic(1);
        }
      }
      shipout_finish(p);
      return;
    }
  }
  if (page_height > maxv)
    maxv = static_cast<int>(page_height);
  if (page_width > maxh)
    maxh = static_cast<int>(page_width);
  dvih = 0;
  dviv = 0;
  curh = eqtb[h_offset_code].cint;
  dvif = 0;
  if (outputfilename == 0) {
    {
      if (jobname == 0) {
        openlogfile();
      }
      // Keep the embedded pool and dumped formats unchanged. String 338 is empty.
      packjobname(338);
      if (namelength > filenamesize - 3) {
        fprintf(stderr, "tex82ps: job name too long for .ps extension\n");
        history = 3;
        shipout_finish(p);
        jumpout();
      }
      memcpy(nameoffile + 1 + namelength, ".ps", 3);
      namelength += 3;
      strcpy(postscript_path, tex_file_name(nameoffile));
      dvifile.handle = tmpfile();
      if (!dvifile.handle) {
        perror("tex82ps: temporary DVI stream");
        history = 3;
        shipout_finish(p);
        jumpout();
      }
      outputfilename = bmakenamestring(&(dvifile));
    }
  }
  if (totalpages == 0) {
    {
      preparemag();
      {
        dvi_out(247);
      }
      {
        dvi_out(2);
      }
      dvifour(25400000);
      dvifour(473628672);
      dvifour(eqtb[mag_code].cint);
      oldsetting = selector;
      selector = 21;
      print(827);
      printint(eqtb[year_code].cint);
      printchar(46);
      printtwo(eqtb[month_code].cint);
      printchar(46);
      printtwo(eqtb[day_code].cint);
      printchar(58);
      printtwo(eqtb[time_code].cint / 60);
      printtwo(eqtb[time_code].cint % 60);
      selector = oldsetting;
      {
        dvi_out((poolptr - strstart[strptr]));
      }
      for (s = strstart[strptr]; s <= (poolptr - 1); ++s) {
        {
          dvi_out(strpool[s]);
        }
      }
      poolptr = strstart[strptr];
    }
  }
  pageloc = (dvioffset + dviptr);
  {
    dvi_out(139);
  }
  for (k = 0; k <= 9; ++k) {
    dvifour(eqtb[count_base + k].cint);
  }
  dvifour(lastbop);
  lastbop = pageloc;
  curv = (mem[(p + 3)].cint + eqtb[v_offset_code].cint);
  tempptr = p;
  if (mem[p].hh.b0 == 1) {
    vlistout();
  } else {
    hlistout();
  }
  {
    dvi_out(140);
  }
  totalpages = (totalpages + 1);
  curs = -1;
  shipout_finish(p);
}


/* §645 — scanspec (TeX.p:2693) */
/* Scan the optional "to"/"spread" keyword of a box specification, and the
   dimension that goes with it. */
void scanspec(int c, int threecodes)
{
  int s = 0;
  int speccode;
  bool have_keyword = true;

  if (threecodes)
    s = savestack[saveptr + 0].cint;
  if (scankeyword(842))               /* "to" */
    speccode = 0;
  else if (scankeyword(843))          /* "spread" */
    speccode = 1;
  else {
    speccode = 1;
    curval = 0;
    have_keyword = false;
  }
  if (have_keyword)
    scandimen(0, 0, 0);
  if (threecodes) {
    savestack[saveptr + 0].cint = s;
    saveptr = saveptr + 1;
  }
  savestack[saveptr + 0].cint = speccode;
  savestack[saveptr + 1].cint = curval;
  saveptr = saveptr + 2;
  newsavelevel(c);
  scanleftbrace();
}
