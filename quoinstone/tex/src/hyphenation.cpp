#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 13b — HYPHENATION (TeX.p §900-§950)
   ══════════════════════════════════════════════════════════════════ */

/* §910 — hyphenate (TeX.p:3804) */
void hyphenate()
{
  int i = 0;
  int j = 0;
  int l = 0;
  uint16_t q = 0;
  uint16_t r = 0;
  uint16_t s = 0;
  uint16_t bchar = 0;
  uint16_t majortail = 0;
  uint16_t minortail = 0;
  uint8_t c = 0;
  int cloc = 0;
  int rcount = 0;
  uint16_t hyfnode = 0;
  int z = 0;
  int v = 0;
  int h = 0;
  int k = 0;
  int u = 0;
  for (j = 0; j <= hn; ++j) {
    hyf[j] = 0;
  }
  h = hc[1];
  hn = (hn + 1);
  hc[hn] = curlang;
  for (j = 2; j <= hn; ++j) {
    h = (((h + h) + hc[j]) % 307);
  }
  while (1) {
    {
      k = hyphword[h];
      if (k == 0) {
        goto use_trie;
      }
      if ((strstart[(k + 1)] - strstart[k]) < hn) {
        goto use_trie;
      }
      if ((strstart[(k + 1)] - strstart[k]) == hn) {
        {
          j = 1;
          u = strstart[k];
          do {
            if (strpool[u] < hc[j]) {
              goto use_trie;
            }
            if (strpool[u] > hc[j]) {
              goto next_hash_slot;
            }
            j = (j + 1);
            u = (u + 1);
          } while (!(j > hn));
          s = hyphlist[h];
          while (s != 0) {
            {
              hyf[mem[s].hh.lh] = 1;
              s = mem[s].hh.rh;
            }
          }
          hn = (hn - 1);
          goto check_hyphens;
        }
      }
      next_hash_slot:
      ;
      if (h > 0) {
        h = (h - 1);
      } else {
        h = 307;
      }
    }
  }
  use_trie:
  hn = (hn - 1);
  if (trie[(curlang + 1)].b1 != (curlang + 0)) {
    goto done;
  }
  hc[0] = 0;
  hc[(hn + 1)] = 0;
  hc[(hn + 2)] = 256;
  for (j = 0; j <= ((hn - rhyf) + 1); ++j) {
    {
      z = (trie[(curlang + 1)].rh + hc[j]);
      l = j;
      while (hc[l] == (trie[z].b1 - 0)) {
        {
          if (trie[z].b0 != 0) {
            {
              v = trie[z].b0;
              do {
                v = (v + opstart[curlang]);
                i = (l - hyfdistance[v]);
                if (hyfnum[v] > hyf[i]) {
                  hyf[i] = hyfnum[v];
                }
                v = hyfnext[v];
              } while (!(v == 0));
            }
          }
          l = (l + 1);
          z = (trie[z].rh + hc[l]);
        }
      }
    }
  }
  check_hyphens:
  for (j = 0; j <= (lhyf - 1); ++j) {
    hyf[j] = 0;
  }
  for (j = 0; j <= (rhyf - 1); ++j) {
    hyf[(hn - j)] = 0;
  }
  for (j = lhyf; j <= (hn - rhyf); ++j) {
    if (odd(hyf[j])) {
      goto hyphens_found;
    }
  }
  goto done;
  hyphens_found:
  ;
  q = mem[hb].hh.rh;
  mem[hb].hh.rh = 0;
  r = mem[ha].hh.rh;
  mem[ha].hh.rh = 0;
  bchar = hyfbchar;
  if (ha >= himemmin) {
    if (mem[ha].hh.b0 != hf) {
      goto use_boundary_char;
    } else {
      {
        initlist = ha;
        initlig = 0;
        hu[0] = (mem[ha].hh.b1 - 0);
      }
    }
  } else {
    if (mem[ha].hh.b0 == 6) {
      if (mem[(ha + 1)].hh.b0 != hf) {
        goto use_boundary_char;
      } else {
        {
          initlist = mem[(ha + 1)].hh.rh;
          initlig = 1;
          initlft = (mem[ha].hh.b1 > 1);
          hu[0] = (mem[(ha + 1)].hh.b1 - 0);
          if (initlist == 0) {
            if (initlft) {
              {
                hu[0] = 256;
                initlig = 0;
              }
            }
          }
          freenode(ha, 2);
        }
      }
    } else {
      {
        if (!(r >= himemmin)) {
          if (mem[r].hh.b0 == 6) {
            if (mem[r].hh.b1 > 1) {
              goto use_boundary_char;
            }
          }
        }
        j = 1;
        s = ha;
        initlist = 0;
        goto reconstitute_word;
      }
    }
  }
  s = curp;
  while (mem[s].hh.rh != ha) {
    s = mem[s].hh.rh;
  }
  j = 0;
  goto reconstitute_word;
  use_boundary_char:
  s = ha;
  j = 0;
  hu[0] = 256;
  initlig = 0;
  initlist = 0;
  reconstitute_word:
  flushnodelist(r);
  do {
    l = j;
    j = (reconstitute(j, hn, bchar, (hyfchar + 0)) + 1);
    if (hyphenpassed == 0) {
      {
        mem[s].hh.rh = mem[temp_head].hh.rh;
        while (mem[s].hh.rh > 0) {
          s = mem[s].hh.rh;
        }
        if (odd(hyf[(j - 1)])) {
          {
            l = j;
            hyphenpassed = (j - 1);
            mem[temp_head].hh.rh = 0;
          }
        }
      }
    }
    if (hyphenpassed > 0) {
      do {
        r = getnode(2);
        mem[r].hh.rh = mem[temp_head].hh.rh;
        mem[r].hh.b0 = 7;
        majortail = r;
        rcount = 0;
        while (mem[majortail].hh.rh > 0) {
          {
            majortail = mem[majortail].hh.rh;
            rcount = (rcount + 1);
          }
        }
        i = hyphenpassed;
        hyf[i] = 0;
        minortail = 0;
        mem[(r + 1)].hh.lh = 0;
        hyfnode = newcharacter(hf, hyfchar);
        if (hyfnode != 0) {
          {
            i = (i + 1);
            c = hu[i];
            hu[i] = hyfchar;
            {
              mem[hyfnode].hh.rh = avail;
              avail = hyfnode;
            }
          }
        }
        while (l <= i) {
          {
            l = (reconstitute(l, i, fontbchar[hf], 256) + 1);
            if (mem[temp_head].hh.rh > 0) {
              {
                if (minortail == 0) {
                  mem[(r + 1)].hh.lh = mem[temp_head].hh.rh;
                } else {
                  mem[minortail].hh.rh = mem[temp_head].hh.rh;
                }
                minortail = mem[temp_head].hh.rh;
                while (mem[minortail].hh.rh > 0) {
                  minortail = mem[minortail].hh.rh;
                }
              }
            }
          }
        }
        if (hyfnode != 0) {
          {
            hu[i] = c;
            l = i;
            i = (i - 1);
          }
        }
        minortail = 0;
        mem[(r + 1)].hh.rh = 0;
        cloc = 0;
        if (bcharlabel[hf] != 0) {
          {
            l = (l - 1);
            c = hu[l];
            cloc = l;
            hu[l] = 256;
          }
        }
        while (l < j) {
          {
            do {
              l = (reconstitute(l, hn, bchar, 256) + 1);
              if (cloc > 0) {
                {
                  hu[cloc] = c;
                  cloc = 0;
                }
              }
              if (mem[temp_head].hh.rh > 0) {
                {
                  if (minortail == 0) {
                    mem[(r + 1)].hh.rh = mem[temp_head].hh.rh;
                  } else {
                    mem[minortail].hh.rh = mem[temp_head].hh.rh;
                  }
                  minortail = mem[temp_head].hh.rh;
                  while (mem[minortail].hh.rh > 0) {
                    minortail = mem[minortail].hh.rh;
                  }
                }
              }
            } while (!(l >= j));
            while (l > j) {
              {
                j = (reconstitute(j, hn, bchar, 256) + 1);
                mem[majortail].hh.rh = mem[temp_head].hh.rh;
                while (mem[majortail].hh.rh > 0) {
                  {
                    majortail = mem[majortail].hh.rh;
                    rcount = (rcount + 1);
                  }
                }
              }
            }
          }
        }
        if (rcount > 127) {
          {
            mem[s].hh.rh = mem[r].hh.rh;
            mem[r].hh.rh = 0;
            flushnodelist(r);
          }
        } else {
          {
            mem[s].hh.rh = r;
            mem[r].hh.b1 = rcount;
          }
        }
        s = majortail;
        hyphenpassed = (j - 1);
        mem[temp_head].hh.rh = 0;
      } while (!(!odd(hyf[(j - 1)])));
    }
  } while (!(j > hn));
  mem[s].hh.rh = q;
  flushlist(initlist);
  done:
  ;
}


/* §944 — newtrieop (TeX.p:3875) */
/* Give an internal number to a hyphenation operation, reusing one if seen. */
uint8_t newtrieop(int d, int n, uint8_t v)
{
  int h, l;
  uint8_t u;

  h = abs(n + 313 * d + 361 * v + 1009 * curlang) % (trieopsize + trieopsize)
      - trieopsize;
  for (;;) {
    l = trieophash[h + trieopsize];
    if (l == 0) {
      if (trieopptr == trieopsize)
        overflow(949, trieopsize);
      u = trieused[curlang];
      if (u == 255)
        overflow(950, 255);
      ++trieopptr;
      u = u + 1;
      trieused[curlang] = u;
      hyfdistance[trieopptr] = d;
      hyfnum[trieopptr] = n;
      hyfnext[trieopptr] = v;
      trieoplang[trieopptr] = curlang;
      trieophash[h + trieopsize] = trieopptr;
      trieopval[trieopptr] = u;
      return u;
    }
    if (hyfdistance[l] == d && hyfnum[l] == n && hyfnext[l] == v
        && trieoplang[l] == curlang)
      return trieopval[l];
    h = (h > -trieopsize) ? h - 1 : trieopsize;
  }
}


/* §948 — trienode (TeX.p:3889) */
/* Insert the trie node |p| in the hash table, reusing an equal node. */
int trienode(int p)
{
  int h, q;

  h = abs(triec[p] + 1009 * trieo[p] + 2718 * triel[p] + 3142 * trier[p]) % triesize;
  for (;;) {
    q = triehash[h];
    if (q == 0) {
      triehash[h] = p;
      return p;
    }
    if (triec[q] == triec[p] && trieo[q] == trieo[p]
        && triel[q] == triel[p] && trier[q] == trier[p])
      return q;
    h = (h > 0) ? h - 1 : triesize;
  }
}


/* §949 — compresstrie (TeX.p:3897) */
int compresstrie(int p)
{
  int result = (int)0;
  if (p == 0) {
    result = 0;
  } else {
    {
      triel[p] = compresstrie(triel[p]);
      trier[p] = compresstrie(trier[p]);
      result = trienode(p);
    }
  }
  return result;
}


/* §953 — firstfit (TeX.p:3900) */
/* Find the first trie slot where node |p| fits. */
void firstfit(int p)
{
  int h, z, q, l, r, ll;
  uint8_t c;
  bool fits;

  c = triec[p];
  z = triemin[c];
  for (;;) {
    h = z - c;
    if (triemax < h + 256) {
      if (triesize <= h + 256)
        overflow(951, triesize);
      do {
        ++triemax;
        trietaken[triemax] = 0;
        trie[triemax].rh = triemax + 1;
        trie[triemax].lh = triemax - 1;
      } while (triemax != h + 256);
    }
    fits = !trietaken[h];
    if (fits)
      for (q = trier[p]; q > 0; q = trier[q])
        if (trie[h + triec[q]].rh == 0) {
          fits = false;
          break;
        }
    if (fits)
      break;
    z = trie[z].rh;
  }
  trietaken[h] = 1;
  triehash[p] = h;
  q = p;
  do {
    z = h + triec[q];
    l = trie[z].lh;
    r = trie[z].rh;
    trie[r].lh = l;
    trie[l].rh = r;
    trie[z].rh = 0;
    if (l < 256) {
      ll = (z < 256) ? z : 256;
      do {
        triemin[l] = r;
        ++l;
      } while (l != ll);
    }
    q = trier[q];
  } while (q != 0);
}


/* §957 — triepack (TeX.p:3915) */
void triepack(int p)
{
  int q = 0;
  do {
    q = triel[p];
    if ((q > 0) && (triehash[q] == 0)) {
      {
        firstfit(q);
        triepack(q);
      }
    }
    p = trier[p];
  } while (!(p == 0));
}


/* §959 — triefix (TeX.p:3918) */
void triefix(int p)
{
  int q = 0;
  uint8_t c = 0;
  int z = 0;
  z = triehash[p];
  do {
    q = triel[p];
    c = triec[p];
    trie[(z + c)].rh = triehash[q];
    trie[(z + c)].b1 = (c + 0);
    trie[(z + c)].b0 = trieo[p];
    if (q > 0) {
      triefix(q);
    }
    p = trier[p];
  } while (!(p == 0));
}


/* §960 — newpatterns (TeX.p:3922) */
/* \patterns: read hyphenation patterns and add them to the trie. */
void newpatterns()
{
  int k = 0, l, digitsensed = 0;
  uint8_t v = 0;
  int p, q, firstchild;
  uint8_t c;

  if (!trienotready) {
    printnl(262);
    print(952);
    printesc(953);
    helpptr = 1;
    helpline[0] = 954;
    error();
    mem[tok_head].hh.rh = scantoks(0, 0);
    flushlist(defref);
    return;
  }
  if (eqtb[language_code].cint <= 0 || eqtb[language_code].cint > 255)
    curlang = 0;
  else
    curlang = eqtb[language_code].cint;
  scanleftbrace();
  k = 0;
  hyf[0] = 0;
  digitsensed = 0;
  for (;;) {
    getxtoken();
    switch (curcmd) {
    case 11:
    case 12:
      if (!digitsensed && curchr >= '0' && curchr <= '9') {
        if (k < 63) {
          hyf[k] = curchr - '0';
          digitsensed = 1;
        }
        break;
      }
      /* a letter or a dot */
      if (curchr == '.')
        curchr = 0;
      else {
        curchr = eqtb[lc_code_base + curchr].hh.rh;
        if (curchr == 0) {
          printnl(262);
          print(957);
          helpptr = 1;
          helpline[0] = 956;
          error();
        }
      }
      if (k < 63) {
        ++k;
        hc[k] = curchr;
        hyf[k] = 0;
        digitsensed = 0;
      }
      break;
    case 10:
    case 2:
      if (k > 0) {
        if (hc[1] == 0)
          hyf[0] = 0;
        if (hc[k] == 0)
          hyf[k] = 0;
        v = 0;
        /* hyf[0] holds a weight before the pattern's first letter. */
        for (l = k; l >= 0; --l) {
          if (hyf[l] != 0)
            v = newtrieop(k - l, hyf[l], v);
        }
        /* Insert the language followed by the pattern into the trie. */
        q = 0;
        l = 0;
        hc[0] = curlang;
        while (l <= k) {
          c = hc[l];
          ++l;
          p = triel[q];
          firstchild = 1;
          while (p > 0 && c > triec[p]) {
            q = p;
            p = trier[q];
            firstchild = 0;
          }
          if (p == 0 || c < triec[p]) {
            if (trieptr == triesize)
              overflow(951, triesize);
            ++trieptr;
            trier[trieptr] = p;
            p = trieptr;
            triel[p] = 0;
            if (firstchild)
              triel[q] = p;
            else
              trier[q] = p;
            triec[p] = c;
            trieo[p] = 0;
          }
          q = p;
        }
        if (trieo[q] != 0) {
          printnl(262);
          print(958);
          helpptr = 1;
          helpline[0] = 956;
          error();
        }
        trieo[q] = v;
      }
      if (curcmd == 2)                  /* the closing brace ends the patterns */
        return;
      k = 0;
      hyf[0] = 0;
      digitsensed = 0;
      break;
    default:
      printnl(262);
      print(955);
      printesc(953);
      helpptr = 1;
      helpline[0] = 956;
      error();
      break;
    }
  }
}


/* §966 — inittrie (TeX.p:3956) */
void inittrie()
{
  int p = 0;
  int j = 0;
  int k = 0;
  int t = 0;
  int r = 0;
  int s = 0;
  twohalves_t h;
  opstart[0] = (-0);
  for (j = 1; j <= 255; ++j) {
    opstart[j] = ((opstart[(j - 1)] + trieused[(j - 1)]) - 0);
  }
  for (j = 1; j <= trieopptr; ++j) {
    trieophash[(j + trieopsize)] = (opstart[trieoplang[j]] + trieopval[j]);
  }
  for (j = 1; j <= trieopptr; ++j) {
    while (trieophash[(j + trieopsize)] > j) {
      {
        k = trieophash[(j + trieopsize)];
        t = hyfdistance[k];
        hyfdistance[k] = hyfdistance[j];
        hyfdistance[j] = t;
        t = hyfnum[k];
        hyfnum[k] = hyfnum[j];
        hyfnum[j] = t;
        t = hyfnext[k];
        hyfnext[k] = hyfnext[j];
        hyfnext[j] = t;
        trieophash[(j + trieopsize)] = trieophash[(k + trieopsize)];
        trieophash[(k + trieopsize)] = k;
      }
    }
  }
  for (p = 0; p <= triesize; ++p) {
    triehash[p] = 0;
  }
  triel[0] = compresstrie(triel[0]);
  for (p = 0; p <= trieptr; ++p) {
    triehash[p] = 0;
  }
  for (p = 0; p <= 255; ++p) {
    triemin[p] = (p + 1);
  }
  trie[0].rh = 1;
  triemax = 0;
  if (triel[0] != 0) {
    {
      firstfit(triel[0]);
      triepack(triel[0]);
    }
  }
  h.rh = 0;
  h.b0 = 0;
  h.b1 = 0;
  if (triel[0] == 0) {
    {
      for (r = 0; r <= 256; ++r) {
        trie[r] = h;
      }
      triemax = 256;
    }
  } else {
    {
      triefix(triel[0]);
      r = 0;
      do {
        s = trie[r].rh;
        trie[r] = h;
        r = s;
      } while (!(r > triemax));
    }
  }
  trie[0].b1 = 63;
  trienotready = 0;
}
