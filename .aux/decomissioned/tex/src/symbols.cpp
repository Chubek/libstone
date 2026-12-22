#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 6g — THE HASH TABLE AND SAVING (TeX.p §256-§271)
   ══════════════════════════════════════════════════════════════════ */

/* §259 — idlookup (TeX.p:1200) */
/* Find (or create) the control sequence whose name is |buffer[j..j+l-1]|. */
uint16_t idlookup(int j, int l)
{
  int h = buffer[j];
  int d;
  uint16_t p, k;

  for (k = j + 1; k <= j + l - 1; ++k) {
    h = h + h + buffer[k];
    while (h >= hash_prime)
      h = h - hash_prime;
  }
  p = h + hash_base;
  for (;;) {
    if (hash[p].rh > 0
        && strstart[hash[p].rh + 1] - strstart[hash[p].rh] == l
        && streqbuf(hash[p].rh, j))
      return p;
    if (hash[p].lh != 0) {
      p = hash[p].lh;                 /* follow the collision chain */
      continue;
    }
    /* The name is not present; insert it unless we are only looking. */
    if (nonewcontrolsequence)
      return undefined_control_sequence;
    if (hash[p].rh > 0) {
      do {
        if (hashused == hash_base)
          overflow(503, hash_slots);
        --hashused;
      } while (hash[hashused].rh != 0);
      hash[p].lh = hashused;
      p = hashused;
    }
    if (poolptr + l > poolsize)
      overflow(257, poolsize - initpoolptr);
    d = poolptr - strstart[strptr];
    while (poolptr > strstart[strptr]) {
      --poolptr;
      strpool[poolptr + l] = strpool[poolptr];
    }
    for (k = j; k <= j + l - 1; ++k) {
      strpool[poolptr] = buffer[k];
      ++poolptr;
    }
    hash[p].rh = makestring();
    poolptr = poolptr + d;
    return p;
  }
}


/* §264 — primitive (TeX.p:1217) */
void primitive(int s, uint8_t c, uint16_t o)
{
  int k = 0;
  int j = 0;
  int l = 0;
  if (s < 256) {
    curval = (s + 257);
  } else {
    {
      k = strstart[s];
      l = (strstart[(s + 1)] - k);
      for (j = 0; j <= (l - 1); ++j) {
        buffer[j] = strpool[(k + j)];
      }
      curval = idlookup(0, l);
      {
        strptr = (strptr - 1);
        poolptr = strstart[strptr];
      }
      hash[curval].rh = s;
    }
  }
  eqtb[curval].hh.b1 = 1;
  eqtb[curval].hh.b0 = c;
  eqtb[curval].hh.rh = o;
#ifdef TEX_DEBUG
  if (s == 535)
    fprintf(stderr, "DEBUG primitive relax: curval=%d range=%d..%d "
            "cmd=%u chr=%u hash=%u\n", curval, strstart[s],
            strstart[s + 1], eqtb[curval].hh.b0, eqtb[curval].hh.rh,
            hash[curval].rh);
#endif
}


/* §274 — newsavelevel (TeX.p:1224) */
void newsavelevel(int c)
{
  if (saveptr > maxsavestack) {
    {
      maxsavestack = saveptr;
      if (maxsavestack > (savesize - 6)) {
        overflow(541, savesize);
      }
    }
  }
  savestack[saveptr].hh.b0 = 3;
  savestack[saveptr].hh.b1 = curgroup;
  savestack[saveptr].hh.rh = curboundary;
  if (curlevel == 255) {
    overflow(542, 255);
  }
  curboundary = saveptr;
  curlevel = (curlevel + 1);
  saveptr = (saveptr + 1);
  curgroup = c;
}


/* §275 — eqdestroy (TeX.p:1231) */
void eqdestroy(memoryword_t w)
{
  uint16_t q = 0;
  switch (w.hh.b0) {
  case 111:
  case 112:
  case 113:
  case 114:
    deletetokenref(w.hh.rh);
    break;
  case 117:
    deleteglueref(w.hh.rh);
    break;
  case 118:
    {
      q = w.hh.rh;
      if (q != 0) {
        freenode(q, ((mem[q].hh.lh + mem[q].hh.lh) + 1));
      }
    }
    break;
  case 119:
    flushnodelist(w.hh.rh);
    break;
  default:
    ;
    break;
  }
}


/* §276 — eqsave (TeX.p:1236) */
void eqsave(uint16_t p, uint8_t l)
{
  if (saveptr > maxsavestack) {
    {
      maxsavestack = saveptr;
      if (maxsavestack > (savesize - 6)) {
        overflow(541, savesize);
      }
    }
  }
  if (l == 0) {
    savestack[saveptr].hh.b0 = 1;
  } else {
    {
      savestack[saveptr] = eqtb[p];
      saveptr = (saveptr + 1);
      savestack[saveptr].hh.b0 = 0;
    }
  }
  savestack[saveptr].hh.b1 = l;
  savestack[saveptr].hh.rh = p;
  saveptr = (saveptr + 1);
}


/* §277 — eqdefine (TeX.p:1242) */
void eqdefine(uint16_t p, uint8_t t, uint16_t e)
{
  if (eqtb[p].hh.b1 == curlevel) {
    eqdestroy(eqtb[p]);
  } else {
    if (curlevel > 1) {
      eqsave(p, eqtb[p].hh.b1);
    }
  }
  eqtb[p].hh.b1 = curlevel;
  eqtb[p].hh.b0 = t;
  eqtb[p].hh.rh = e;
}


/* §278 — eqworddefine (TeX.p:1246) */
void eqworddefine(uint16_t p, int w)
{
  if (xeqlevel[p] != curlevel) {
    {
      eqsave(p, xeqlevel[p]);
      xeqlevel[p] = curlevel;
    }
  }
  eqtb[p].cint = w;
}


/* §279 — geqdefine (TeX.p:1250) */
void geqdefine(uint16_t p, uint8_t t, uint16_t e)
{
  eqdestroy(eqtb[p]);
  eqtb[p].hh.b1 = 1;
  eqtb[p].hh.b0 = t;
  eqtb[p].hh.rh = e;
}


/* §279 — geqworddefine (TeX.p:1252) */
void geqworddefine(uint16_t p, int w)
{
  eqtb[p].cint = w;
  xeqlevel[p] = 1;
}


/* §280 — saveforafter (TeX.p:1254) */
void saveforafter(uint16_t t)
{
  if (curlevel > 1) {
    {
      if (saveptr > maxsavestack) {
        {
          maxsavestack = saveptr;
          if (maxsavestack > (savesize - 6)) {
            overflow(541, savesize);
          }
        }
      }
      savestack[saveptr].hh.b0 = 2;
      savestack[saveptr].hh.b1 = 0;
      savestack[saveptr].hh.rh = t;
      saveptr = (saveptr + 1);
    }
  }
}


/* §284 — unsave (TeX.p:1263) */
/* Leave the current group, restoring all saved values. */
void unsave()
{
  uint16_t p;
  uint8_t l = 0;
  uint16_t t;

  if (curlevel <= 1) {
    confusion(543);
    return;
  }
  curlevel = curlevel - 1;
  for (;;) {
    saveptr = saveptr - 1;
    if (savestack[saveptr].hh.b0 == 3)
      break;                          /* the end of this group's entries */
    p = savestack[saveptr].hh.rh;
    if (savestack[saveptr].hh.b0 == 2) {
      t = curtok;
      curtok = p;
      backinput();
      curtok = t;
    } else {
      if (savestack[saveptr].hh.b0 == 0) {
        l = savestack[saveptr].hh.b1;
        saveptr = saveptr - 1;
      } else {
        savestack[saveptr] = eqtb[undefined_control_sequence];
      }
      if (p < int_base) {
        if (eqtb[p].hh.b1 == 1) {
          eqdestroy(savestack[saveptr]);
        } else {
          eqdestroy(eqtb[p]);
          eqtb[p] = savestack[saveptr];
        }
      } else if (xeqlevel[p] != 1) {
        eqtb[p] = savestack[saveptr];
        xeqlevel[p] = l;
      }
    }
  }
  curgroup = savestack[saveptr].hh.b1;
  curboundary = savestack[saveptr].hh.rh;
}


/* ══════════════════════════════════════════════════════════════════
   PART 6h — MAGNIFICATION AND THE SAVE STACK (TeX.p §286-§290)
   ══════════════════════════════════════════════════════════════════ */

/* §288 — preparemag (TeX.p:1281) */
void preparemag()
{
  if ((magset > 0) && (eqtb[mag_code].cint != magset)) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(547);
      }
      printint(eqtb[mag_code].cint);
      print(548);
      printnl(549);
      {
        helpptr = 2;
        helpline[1] = 550;
        helpline[0] = 551;
      }
      interror(magset);
      geqworddefine(5280, magset);
    }
  }
  if ((eqtb[mag_code].cint <= 0) || (eqtb[mag_code].cint > 32768)) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(552);
      }
      {
        helpptr = 1;
        helpline[0] = 553;
      }
      interror(eqtb[mag_code].cint);
      geqworddefine(5280, 1000);
    }
  }
  magset = eqtb[mag_code].cint;
}


/* §295 — tokenshow (TeX.p:1290) */
void tokenshow(uint16_t p)
{
  if (p != 0) {
    showtokenlist(mem[p].hh.rh, 0, 10000000);
  }
}


/* §296 — printmeaning (TeX.p:1292) */
void printmeaning()
{
  printcmdchr(curcmd, curchr);
  if (curcmd >= 111) {
    {
      printchar(58);
      println();
      tokenshow(curchr);
    }
  } else {
    if (curcmd == 110) {
      {
        printchar(58);
        println();
        tokenshow(curmark[curchr]);
      }
    }
  }
}
