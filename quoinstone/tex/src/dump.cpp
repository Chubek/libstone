#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 16 — FORMAT DUMP AND UNDUMP (TeX.p §1300-§1345)
   ══════════════════════════════════════════════════════════════════ */

/* §1302 — storefmtfile (TeX.p:5286) */
void storefmtfile()
{
  int j = 0;
  int k = 0;
  int l = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int x = 0;
  fourquarters_t w;
  if (saveptr != 0) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(1258);
      }
      {
        helpptr = 1;
        helpline[0] = 1259;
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
  }
  selector = 21;
  print(1272);
  print(jobname);
  printchar(32);
  printint(eqtb[year_code].cint);
  printchar(46);
  printint(eqtb[month_code].cint);
  printchar(46);
  printint(eqtb[day_code].cint);
  printchar(41);
  if (interaction == 0) {
    selector = 18;
  } else {
    selector = 19;
  }
  {
    if ((poolptr + 1) > poolsize) {
      overflow(257, (poolsize - initpoolptr));
    }
  }
  formatident = makestring();
  packjobname(786);
  while (!wopenout(&(fmtfile))) {
    promptfilename(1273, 786);
  }
  printnl(1274);
  slowprint(wmakenamestring(&(fmtfile)));
  {
    strptr = (strptr - 1);
    poolptr = strstart[strptr];
  }
  printnl(338);
  slowprint(formatident);
  {
    fmtfile.current.cint = 504454778;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 0;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 30000;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 6106;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 1777;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 307;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = poolptr;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = strptr;
    put(&(fmtfile));
  }
  for (k = 0; k <= strptr; ++k) {
    {
      fmtfile.current.cint = strstart[k];
      put(&(fmtfile));
    }
  }
  k = 0;
  while ((k + 4) < poolptr) {
    {
      w.b0 = (strpool[k] + 0);
      w.b1 = (strpool[(k + 1)] + 0);
      w.b2 = (strpool[(k + 2)] + 0);
      w.b3 = (strpool[(k + 3)] + 0);
      {
        fmtfile.current.qqqq = w;
        put(&(fmtfile));
      }
      k = (k + 4);
    }
  }
  k = (poolptr - 4);
  w.b0 = (strpool[k] + 0);
  w.b1 = (strpool[(k + 1)] + 0);
  w.b2 = (strpool[(k + 2)] + 0);
  w.b3 = (strpool[(k + 3)] + 0);
  {
    fmtfile.current.qqqq = w;
    put(&(fmtfile));
  }
  println();
  printint(strptr);
  print(1260);
  printint(poolptr);
  sortavail();
  varused = 0;
  {
    fmtfile.current.cint = lomemmax;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = rover;
    put(&(fmtfile));
  }
  p = 0;
  q = rover;
  x = 0;
  do {
    for (k = p; k <= (q + 1); ++k) {
      {
        fmtfile.current = mem[k];
        put(&(fmtfile));
      }
    }
    x = (((x + q) + 2) - p);
    varused = ((varused + q) - p);
    p = (q + mem[q].hh.lh);
    q = mem[(q + 1)].hh.rh;
  } while (!(q == rover));
  varused = ((varused + lomemmax) - p);
  dynused = ((memend + 1) - himemmin);
  for (k = p; k <= lomemmax; ++k) {
    {
      fmtfile.current = mem[k];
      put(&(fmtfile));
    }
  }
  x = (((x + lomemmax) + 1) - p);
  {
    fmtfile.current.cint = himemmin;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = avail;
    put(&(fmtfile));
  }
  for (k = himemmin; k <= memend; ++k) {
    {
      fmtfile.current = mem[k];
      put(&(fmtfile));
    }
  }
  x = (((x + memend) + 1) - himemmin);
  p = avail;
  while (p != 0) {
    {
      dynused = (dynused - 1);
      p = mem[p].hh.rh;
    }
  }
  {
    fmtfile.current.cint = varused;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = dynused;
    put(&(fmtfile));
  }
  println();
  printint(x);
  print(1261);
  printint(varused);
  printchar(38);
  printint(dynused);
  k = 1;
  do {
    j = k;
    while (j < 5262) {
      {
        if (((eqtb[j].hh.rh == eqtb[(j + 1)].hh.rh) && (eqtb[j].hh.b0 == eqtb[(j + 1)].hh.b0)) && (eqtb[j].hh.b1 == eqtb[(j + 1)].hh.b1)) {
          goto first_change;
        }
        j = (j + 1);
      }
    }
    l = 5263;
    goto dump_block;
    first_change:
    j = (j + 1);
    l = j;
    while (j < 5262) {
      {
        if (((eqtb[j].hh.rh != eqtb[(j + 1)].hh.rh) || (eqtb[j].hh.b0 != eqtb[(j + 1)].hh.b0)) || (eqtb[j].hh.b1 != eqtb[(j + 1)].hh.b1)) {
          goto dump_block;
        }
        j = (j + 1);
      }
    }
    dump_block:
    {
      fmtfile.current.cint = (l - k);
      put(&(fmtfile));
    }
    while (k < l) {
      {
        {
          fmtfile.current = eqtb[k];
          put(&(fmtfile));
        }
        k = (k + 1);
      }
    }
    k = (j + 1);
    {
      fmtfile.current.cint = (k - l);
      put(&(fmtfile));
    }
  } while (!(k == 5263));
  do {
    j = k;
    while (j < 6106) {
      {
        if (eqtb[j].cint == eqtb[(j + 1)].cint) {
          goto first_int_change;
        }
        j = (j + 1);
      }
    }
    l = 6107;
    goto dump_int_block;
    first_int_change:
    j = (j + 1);
    l = j;
    while (j < 6106) {
      {
        if (eqtb[j].cint != eqtb[(j + 1)].cint) {
          goto dump_int_block;
        }
        j = (j + 1);
      }
    }
    dump_int_block:
    {
      fmtfile.current.cint = (l - k);
      put(&(fmtfile));
    }
    while (k < l) {
      {
        {
          fmtfile.current = eqtb[k];
          put(&(fmtfile));
        }
        k = (k + 1);
      }
    }
    k = (j + 1);
    {
      fmtfile.current.cint = (k - l);
      put(&(fmtfile));
    }
  } while (!(k > 6106));
  {
    fmtfile.current.cint = parloc;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = writeloc;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = hashused;
    put(&(fmtfile));
  }
  cscount = (2613 - hashused);
  for (p = 514; p <= hashused; ++p) {
    if (hash[p].rh != 0) {
      {
        {
          fmtfile.current.cint = p;
          put(&(fmtfile));
        }
        {
          fmtfile.current.hh = hash[p];
          put(&(fmtfile));
        }
        cscount = (cscount + 1);
      }
    }
  }
  for (p = (hashused + 1); p <= 2880; ++p) {
    {
      fmtfile.current.hh = hash[p];
      put(&(fmtfile));
    }
  }
  {
    fmtfile.current.cint = cscount;
    put(&(fmtfile));
  }
  println();
  printint(cscount);
  print(1262);
  {
    fmtfile.current.cint = fmemptr;
    put(&(fmtfile));
  }
  for (k = 0; k <= (fmemptr - 1); ++k) {
    {
      fmtfile.current = fontinfo[k];
      put(&(fmtfile));
    }
  }
  {
    fmtfile.current.cint = fontptr;
    put(&(fmtfile));
  }
  for (k = 0; k <= fontptr; ++k) {
    {
      {
        fmtfile.current.qqqq = fontcheck[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontsize[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontdsize[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontparams[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = hyphenchar[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = skewchar[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontname[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontarea[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontbc[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontec[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = charbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = widthbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = heightbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = depthbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = italicbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = ligkernbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = kernbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = extenbase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = parambase[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontglue[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = bcharlabel[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontbchar[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = fontfalsebchar[k];
        put(&(fmtfile));
      }
      printnl(1265);
      printesc(hash[(2624 + k)].rh);
      printchar(61);
      printfilename(fontname[k], fontarea[k], 338);
      if (fontsize[k] != fontdsize[k]) {
        {
          print(741);
          printscaled(fontsize[k]);
          print(397);
        }
      }
    }
  }
  println();
  printint(fmemptr - 7);
  print(1263);
  printint(fontptr - 0);
  print(1264);
  if (fontptr != 1) {
    printchar(115);
  }
  {
    fmtfile.current.cint = hyphcount;
    put(&(fmtfile));
  }
  for (k = 0; k <= 307; ++k) {
    if (hyphword[k] != 0) {
      {
        {
          fmtfile.current.cint = k;
          put(&(fmtfile));
        }
        {
          fmtfile.current.cint = hyphword[k];
          put(&(fmtfile));
        }
        {
          fmtfile.current.cint = hyphlist[k];
          put(&(fmtfile));
        }
      }
    }
  }
  println();
  printint(hyphcount);
  print(1266);
  if (hyphcount != 1) {
    printchar(115);
  }
  if (trienotready) {
    inittrie();
  }
  {
    fmtfile.current.cint = triemax;
    put(&(fmtfile));
  }
  for (k = 0; k <= triemax; ++k) {
    {
      fmtfile.current.hh = trie[k];
      put(&(fmtfile));
    }
  }
  {
    fmtfile.current.cint = trieopptr;
    put(&(fmtfile));
  }
  for (k = 1; k <= trieopptr; ++k) {
    {
      {
        fmtfile.current.cint = hyfdistance[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = hyfnum[k];
        put(&(fmtfile));
      }
      {
        fmtfile.current.cint = hyfnext[k];
        put(&(fmtfile));
      }
    }
  }
  printnl(1267);
  printint(triemax);
  print(1268);
  printint(trieopptr);
  print(1269);
  if (trieopptr != 1) {
    printchar(115);
  }
  print(1270);
  printint(trieopsize);
  for (k = 255; k >= 0; --k) {
    if (trieused[k] > 0) {
      {
        printnl(800);
        printint(trieused[k] - 0);
        print(1271);
        printint(k);
        {
          fmtfile.current.cint = k;
          put(&(fmtfile));
        }
        {
          fmtfile.current.cint = (trieused[k] - 0);
          put(&(fmtfile));
        }
      }
    }
  }
  {
    fmtfile.current.cint = interaction;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = formatident;
    put(&(fmtfile));
  }
  {
    fmtfile.current.cint = 69069;
    put(&(fmtfile));
  }
  eqtb[tracing_stats_code].cint = 0;
  wclose(&(fmtfile));
  if (erstat(&fmtfile) != 0) {
    fprintf(stderr, "tex82ps: cannot write format %s: %s\n",
            tex_file_name(nameoffile), strerror(erstat(&fmtfile)));
    history = 3;
  }
}
