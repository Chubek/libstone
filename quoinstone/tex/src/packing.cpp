#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 10 — BOXES: PACKING AND UNPACKING (TeX.p §643-§650)
   ══════════════════════════════════════════════════════════════════ */

/* Helper for |hpack|: explain why a box was reported as over/underfull. */
static void hpack_report(uint16_t r)
{
  if (outputactive)
    print(847);
  else {
    if (packbeginline != 0) {
      if (packbeginline > 0)
        print(848);
      else
        print(849);
      printint(abs(packbeginline));
      print(850);
    } else {
      print(851);
    }
    printint(line);
  }
  println();
  fontinshortdisplay = 0;
  shortdisplay(mem[r + 5].hh.rh);
  println();
  begindiagnostic();
  showbox(r);
  enddiagnostic(1);
}

/* §649 — hpack (TeX.p:2702) */
/* Put the list |p| into an hbox of width |w|; |m=1| means "exactly". */
uint16_t hpack(uint16_t p, int w, int m)
{
  uint16_t r, q, g;
  int h, d, x, s, o, f;
  fourquarters_t i;
  uint8_t hd;

  lastbadness = 0;
  r = getnode(7);
  mem[r].hh.b0 = 0;
  mem[r].hh.b1 = 0;
  mem[r + 4].cint = 0;
  q = r + 5;
  mem[q].hh.rh = p;
  h = 0;
  d = 0;
  x = 0;
  for (o = 0; o <= 3; ++o) {
    totalstretch[o] = 0;
    totalshrink[o] = 0;
  }
  while (p != 0) {
    if (p >= himemmin) {              /* measure a run of character nodes */
      do {
        f = mem[p].hh.b0;
        i = fontinfo[charbase[f] + mem[p].hh.b1].qqqq;
        hd = i.b1 - 0;
        x = x + fontinfo[widthbase[f] + i.b0].cint;
        s = fontinfo[heightbase[f] + hd / 16].cint;
        if (s > h)
          h = s;
        s = fontinfo[depthbase[f] + hd % 16].cint;
        if (s > d)
          d = s;
        p = mem[p].hh.rh;
      } while (p >= himemmin);
      continue;
    }
    switch (mem[p].hh.b0) {
    case 0:                           /* a box */
    case 1:
    case 2:                           /* a rule */
    case 13:
      x = x + mem[p + 1].cint;
      s = (mem[p].hh.b0 >= 2) ? 0 : mem[p + 4].cint;
      if (mem[p + 3].cint - s > h)
        h = mem[p + 3].cint - s;
      if (mem[p + 2].cint + s > d)
        d = mem[p + 2].cint + s;
      break;
    case 3:                           /* an insertion */
    case 4:                           /* a mark */
    case 5:                           /* a discardable item */
      if (adjusttail != 0) {
        while (mem[q].hh.rh != p)
          q = mem[q].hh.rh;
        if (mem[p].hh.b0 == 5) {      /* a discardable: splice in its contents */
          mem[adjusttail].hh.rh = mem[p + 1].cint;
          while (mem[adjusttail].hh.rh != 0)
            adjusttail = mem[adjusttail].hh.rh;
          p = mem[p].hh.rh;
          freenode(mem[q].hh.rh, 2);
        } else {
          mem[adjusttail].hh.rh = p;
          adjusttail = p;
          p = mem[p].hh.rh;
        }
        mem[q].hh.rh = p;
        p = q;
      }
      break;
    case 8:                           /* a whatsit */
      break;
    case 10:                          /* glue */
      g = mem[p + 1].hh.lh;
      x = x + mem[g + 1].cint;
      o = mem[g].hh.b0;
      totalstretch[o] = totalstretch[o] + mem[g + 2].cint;
      o = mem[g].hh.b1;
      totalshrink[o] = totalshrink[o] + mem[g + 3].cint;
      if (mem[p].hh.b1 >= 100) {      /* leaders contribute their box */
        g = mem[p + 1].hh.rh;
        if (mem[g + 3].cint > h)
          h = mem[g + 3].cint;
        if (mem[g + 2].cint > d)
          d = mem[g + 2].cint;
      }
      break;
    case 9:                           /* math */
    case 11:                          /* kern */
      x = x + mem[p + 1].cint;
      break;
    case 6:                           /* a ligature masquerades as a char */
      mem[tok_head] = mem[p + 1];
      mem[tok_head].hh.rh = mem[p].hh.rh;
      p = tok_head;
      continue;
    default:
      break;
    }
    p = mem[p].hh.rh;
  }
  if (adjusttail != 0)
    mem[adjusttail].hh.rh = 0;
  mem[r + 3].cint = h;
  mem[r + 2].cint = d;
  if (m == 1)
    w = x + w;
  mem[r + 1].cint = w;
  x = w - x;
  if (x == 0) {
    mem[r + 5].hh.b0 = 0;
    mem[r + 5].hh.b1 = 0;
    mem[r + 6].gr = 0;
    return r;
  }
  if (x > 0) {                        /* stretch */
    for (o = 3; o > 0; --o)
      if (totalstretch[o] != 0)
        break;
    mem[r + 5].hh.b1 = o;
    mem[r + 5].hh.b0 = 1;
    if (totalstretch[o] != 0)
      mem[r + 6].gr = (double)x / totalstretch[o];
    else {
      mem[r + 5].hh.b0 = 0;
      mem[r + 6].gr = 0;
    }
    if (o == 0 && mem[r + 5].hh.rh != 0) {
      lastbadness = badness(x, totalstretch[0]);
      if (lastbadness > eqtb[hbadness_code].cint) {
        println();
        if (lastbadness > 100)
          printnl(844);
        else
          printnl(845);
        print(846);
        printint(lastbadness);
        hpack_report(r);
      }
    }
    return r;
  }
  /* |x < 0|: shrink */
  for (o = 3; o > 0; --o)
    if (totalshrink[o] != 0)
      break;
  mem[r + 5].hh.b1 = o;
  mem[r + 5].hh.b0 = 2;
  if (totalshrink[o] != 0)
    mem[r + 6].gr = (double)(-x) / totalshrink[o];
  else {
    mem[r + 5].hh.b0 = 0;
    mem[r + 6].gr = 0;
  }
  if (totalshrink[o] < -x && o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = 1000000;
    mem[r + 6].gr = 1;
    if (-x - totalshrink[0] > eqtb[hfuzz_code].cint
        || eqtb[hbadness_code].cint < 100) {
      if (eqtb[overfull_rule_code].cint > 0
          && -x - totalshrink[0] > eqtb[hfuzz_code].cint) {
        while (mem[q].hh.rh != 0)
          q = mem[q].hh.rh;
        mem[q].hh.rh = newrule();
        mem[mem[q].hh.rh + 1].cint = eqtb[overfull_rule_code].cint;
      }
      println();
      printnl(852);
      printscaled(-x - totalshrink[0]);
      print(853);
      hpack_report(r);
    }
  } else if (o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = badness(-x, totalshrink[0]);
    if (lastbadness > eqtb[hbadness_code].cint) {
      println();
      printnl(854);
      printint(lastbadness);
      hpack_report(r);
    }
  }
  return r;
}


/* Helper for |vpackage|: explain why a box was reported as over/underfull. */
static void vpackage_report(uint16_t r)
{
  if (outputactive)
    print(847);
  else {
    if (packbeginline != 0) {
      print(849);
      printint(abs(packbeginline));
      print(850);
    } else {
      print(851);
    }
    printint(line);
    println();
  }
  begindiagnostic();
  showbox(r);
  enddiagnostic(1);
}

/* §668 — vpackage (TeX.p:2771) */
/* Put the list |p| into a vbox of height |h|, ignoring depth beyond |l|. */
uint16_t vpackage(uint16_t p, int h, int m, int l)
{
  uint16_t r, g;
  int w = 0, d = 0, x = 0, s, o;

  lastbadness = 0;
  r = getnode(7);
  mem[r].hh.b0 = 1;
  mem[r].hh.b1 = 0;
  mem[r + 4].cint = 0;
  mem[r + 5].hh.rh = p;
  for (o = 0; o <= 3; ++o) {
    totalstretch[o] = 0;
    totalshrink[o] = 0;
  }
  while (p != 0) {
    if (p >= himemmin)
      confusion(855);                 /* a character in a vlist */
    switch (mem[p].hh.b0) {
    case 0:                           /* a box */
    case 1:
    case 2:                           /* a rule */
    case 13:
      x = x + d + mem[p + 3].cint;
      d = mem[p + 2].cint;
      s = (mem[p].hh.b0 >= 2) ? 0 : mem[p + 4].cint;
      if (mem[p + 1].cint + s > w)
        w = mem[p + 1].cint + s;
      break;
    case 8:                           /* a whatsit */
      break;
    case 10:                          /* glue */
      x = x + d;
      d = 0;
      g = mem[p + 1].hh.lh;
      x = x + mem[g + 1].cint;
      o = mem[g].hh.b0;
      totalstretch[o] = totalstretch[o] + mem[g + 2].cint;
      o = mem[g].hh.b1;
      totalshrink[o] = totalshrink[o] + mem[g + 3].cint;
      if (mem[p].hh.b1 >= 100) {      /* leaders contribute their box */
        g = mem[p + 1].hh.rh;
        if (mem[g + 1].cint > w)
          w = mem[g + 1].cint;
      }
      break;
    case 11:                          /* kern */
      x = x + d + mem[p + 1].cint;
      d = 0;
      break;
    default:
      break;
    }
    p = mem[p].hh.rh;
  }
  mem[r + 1].cint = w;
  if (d > l) {
    x = x + d - l;
    mem[r + 2].cint = l;
  } else {
    mem[r + 2].cint = d;
  }
  if (m == 1)
    h = x + h;
  mem[r + 3].cint = h;
  x = h - x;
  if (x == 0) {
    mem[r + 5].hh.b0 = 0;
    mem[r + 5].hh.b1 = 0;
    mem[r + 6].gr = 0;
    return r;
  }
  if (x > 0) {                        /* stretch */
    for (o = 3; o > 0; --o)
      if (totalstretch[o] != 0)
        break;
    mem[r + 5].hh.b1 = o;
    mem[r + 5].hh.b0 = 1;
    if (totalstretch[o] != 0)
      mem[r + 6].gr = (double)x / totalstretch[o];
    else {
      mem[r + 5].hh.b0 = 0;
      mem[r + 6].gr = 0;
    }
    if (o == 0 && mem[r + 5].hh.rh != 0) {
      lastbadness = badness(x, totalstretch[0]);
      if (lastbadness > eqtb[vbadness_code].cint) {
        println();
        if (lastbadness > 100)
          printnl(844);
        else
          printnl(845);
        print(856);
        printint(lastbadness);
        vpackage_report(r);
      }
    }
    return r;
  }
  /* |x < 0|: shrink */
  for (o = 3; o > 0; --o)
    if (totalshrink[o] != 0)
      break;
  mem[r + 5].hh.b1 = o;
  mem[r + 5].hh.b0 = 2;
  if (totalshrink[o] != 0)
    mem[r + 6].gr = (double)(-x) / totalshrink[o];
  else {
    mem[r + 5].hh.b0 = 0;
    mem[r + 6].gr = 0;
  }
  if (totalshrink[o] < -x && o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = 1000000;
    mem[r + 6].gr = 1;
    if (-x - totalshrink[0] > eqtb[vfuzz_code].cint
        || eqtb[vbadness_code].cint < 100) {
      println();
      printnl(857);
      printscaled(-x - totalshrink[0]);
      print(858);
      vpackage_report(r);
    }
  } else if (o == 0 && mem[r + 5].hh.rh != 0) {
    lastbadness = badness(-x, totalshrink[0]);
    if (lastbadness > eqtb[vbadness_code].cint) {
      println();
      printnl(859);
      printint(lastbadness);
      vpackage_report(r);
    }
  }
  return r;
}


/* §679 — appendtovlist (TeX.p:2819) */
void appendtovlist(uint16_t b)
{
  int d = 0;
  uint16_t p = 0;
  if (curlist.auxfield.cint > (-65536000)) {
    {
      d = ((mem[(eqtb[baseline_skip_code].hh.rh + 1)].cint - curlist.auxfield.cint) - mem[(b + 3)].cint);
      if (d < eqtb[line_skip_limit_code].cint) {
        p = newparamglue(line_skip_code);
      } else {
        {
          p = newskipparam(baseline_skip_code);
          mem[(tempptr + 1)].cint = d;
        }
      }
      mem[curlist.tailfield].hh.rh = p;
      curlist.tailfield = p;
    }
  }
  mem[curlist.tailfield].hh.rh = b;
  curlist.tailfield = b;
  curlist.auxfield.cint = mem[(b + 2)].cint;
}
