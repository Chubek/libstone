#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 16b — READING AND WRITING FORMAT FILES (TeX.p §1300-§1345)
   ══════════════════════════════════════════════════════════════════ */

/* §524 — openfmtfile (TeX.p:5707) */
/* Open the format file named after "&" on the command line, or plain.fmt. */
int openfmtfile()
{
  int j = curinput.locfield;
  bool opened = false;

  if (buffer[curinput.locfield] == '&') {
    curinput.locfield = curinput.locfield + 1;
    j = curinput.locfield;
    buffer[last] = ' ';
    while (buffer[j] != ' ')
      ++j;
    /* First try the name as given, then with the "TeXformats:" prefix. */
    packbufferedname(0, curinput.locfield, j - 1);
    opened = wopenin(&fmtfile);
    if (!opened) {
      packbufferedname(11, curinput.locfield, j - 1);
      opened = wopenin(&fmtfile);
    }
    if (!opened) {
      tex_text_write_string(&termout, "Sorry, I can't find that format;");
      tex_text_write_string(&termout, " will try PLAIN.");
      tex_text_newline(&termout);
      flush_output(termout);
    }
  }
  if (!opened) {
    packbufferedname(16, 1, 0);       /* "TeXformats:plain" + ".fmt" */
    if (!wopenin(&fmtfile)) {
      tex_text_write_string(&termout, "I can't find the PLAIN format file!");
      tex_text_newline(&termout);
      return 0;
    }
  }
  curinput.locfield = j;
  return 1;
}


/* §524 — loadfmtfile (TeX.p:5720) */
int loadfmtfile()
{
  int j = 0;
  int k = 0;
  uint16_t p = 0;
  uint16_t q = 0;
  int x = 0;
  fourquarters_t w;
  int result = (int)0;
  x = fmtfile.current.cint;
  if (x != 504454778) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 0) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 30000) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 6106) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 1777) {
    goto bad_format;
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if (x != 307) {
    goto bad_format;
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > poolsize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "string pool size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      poolptr = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > maxstrings) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "max strings");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      strptr = x;
    }
  }
  for (k = 0; k <= strptr; ++k) {
    {
      {
        get(&(fmtfile));
        x = fmtfile.current.cint;
      }
      if ((x < 0) || (x > poolptr)) {
        goto bad_format;
      } else {
        strstart[k] = x;
      }
    }
  }
  k = 0;
  while ((k + 4) < poolptr) {
    {
      {
        get(&(fmtfile));
        w = fmtfile.current.qqqq;
      }
      strpool[k] = (w.b0 - 0);
      strpool[(k + 1)] = (w.b1 - 0);
      strpool[(k + 2)] = (w.b2 - 0);
      strpool[(k + 3)] = (w.b3 - 0);
      k = (k + 4);
    }
  }
  k = (poolptr - 4);
  {
    get(&(fmtfile));
    w = fmtfile.current.qqqq;
  }
  strpool[k] = (w.b0 - 0);
  strpool[(k + 1)] = (w.b1 - 0);
  strpool[(k + 2)] = (w.b2 - 0);
  strpool[(k + 3)] = (w.b3 - 0);
  initstrptr = strptr;
  initpoolptr = poolptr;
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 1019) || (x > 29986)) {
      goto bad_format;
    } else {
      lomemmax = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 20) || (x > lomemmax)) {
      goto bad_format;
    } else {
      rover = x;
    }
  }
  p = 0;
  q = rover;
  do {
    for (k = p; k <= (q + 1); ++k) {
      {
        get(&(fmtfile));
        mem[k] = fmtfile.current;
      }
    }
    p = (q + mem[q].hh.lh);
    if ((p > lomemmax) || ((q >= mem[(q + 1)].hh.rh) && (mem[(q + 1)].hh.rh != rover))) {
      goto bad_format;
    }
    q = mem[(q + 1)].hh.rh;
  } while (!(q == rover));
  for (k = p; k <= lomemmax; ++k) {
    {
      get(&(fmtfile));
      mem[k] = fmtfile.current;
    }
  }
  if (memmin < (-2)) {
    {
      p = mem[(rover + 1)].hh.lh;
      q = (memmin + 1);
      mem[memmin].hh.rh = 0;
      mem[memmin].hh.lh = 0;
      mem[(p + 1)].hh.rh = q;
      mem[(rover + 1)].hh.lh = q;
      mem[(q + 1)].hh.rh = rover;
      mem[(q + 1)].hh.lh = p;
      mem[q].hh.rh = 65535;
      mem[q].hh.lh = ((-0) - q);
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < (lomemmax + 1)) || (x > 29987)) {
      goto bad_format;
    } else {
      himemmin = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > 30000)) {
      goto bad_format;
    } else {
      avail = x;
    }
  }
  memend = 30000;
  for (k = himemmin; k <= memend; ++k) {
    {
      get(&(fmtfile));
      mem[k] = fmtfile.current;
    }
  }
  {
    get(&(fmtfile));
    varused = fmtfile.current.cint;
  }
  {
    get(&(fmtfile));
    dynused = fmtfile.current.cint;
  }
  k = 1;
  do {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 1) || ((k + x) > 6107)) {
      goto bad_format;
    }
    for (j = k; j <= ((k + x) - 1); ++j) {
      {
        get(&(fmtfile));
        eqtb[j] = fmtfile.current;
      }
    }
    k = (k + x);
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || ((k + x) > 6107)) {
      goto bad_format;
    }
    for (j = k; j <= ((k + x) - 1); ++j) {
      eqtb[j] = eqtb[(k - 1)];
    }
    k = (k + x);
  } while (!(k > 6106));
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 514) || (x > 2614)) {
      goto bad_format;
    } else {
      parloc = x;
    }
  }
  partoken = (4095 + parloc);
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 514) || (x > 2614)) {
      goto bad_format;
    } else {
      writeloc = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 514) || (x > 2614)) {
      goto bad_format;
    } else {
      hashused = x;
    }
  }
  p = 513;
  do {
    {
      {
        get(&(fmtfile));
        x = fmtfile.current.cint;
      }
      if ((x < (p + 1)) || (x > hashused)) {
        goto bad_format;
      } else {
        p = x;
      }
    }
    {
      get(&(fmtfile));
      hash[p] = fmtfile.current.hh;
    }
  } while (!(p == hashused));
  for (p = (hashused + 1); p <= 2880; ++p) {
    {
      get(&(fmtfile));
      hash[p] = fmtfile.current.hh;
    }
  }
  {
    get(&(fmtfile));
    cscount = fmtfile.current.cint;
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 7) {
      goto bad_format;
    }
    if (x > fontmemsize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "font mem size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      fmemptr = x;
    }
  }
  for (k = 0; k <= (fmemptr - 1); ++k) {
    {
      get(&(fmtfile));
      fontinfo[k] = fmtfile.current;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > fontmax) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "font max");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      fontptr = x;
    }
  }
  for (k = 0; k <= fontptr; ++k) {
    {
      {
        get(&(fmtfile));
        fontcheck[k] = fmtfile.current.qqqq;
      }
      {
        get(&(fmtfile));
        fontsize[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        fontdsize[k] = fmtfile.current.cint;
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 65535)) {
          goto bad_format;
        } else {
          fontparams[k] = x;
        }
      }
      {
        get(&(fmtfile));
        hyphenchar[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        skewchar[k] = fmtfile.current.cint;
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > strptr)) {
          goto bad_format;
        } else {
          fontname[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > strptr)) {
          goto bad_format;
        } else {
          fontarea[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 255)) {
          goto bad_format;
        } else {
          fontbc[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 255)) {
          goto bad_format;
        } else {
          fontec[k] = x;
        }
      }
      {
        get(&(fmtfile));
        charbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        widthbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        heightbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        depthbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        italicbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        ligkernbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        kernbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        extenbase[k] = fmtfile.current.cint;
      }
      {
        get(&(fmtfile));
        parambase[k] = fmtfile.current.cint;
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > lomemmax)) {
          goto bad_format;
        } else {
          fontglue[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > (fmemptr - 1))) {
          goto bad_format;
        } else {
          bcharlabel[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 256)) {
          goto bad_format;
        } else {
          fontbchar[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 256)) {
          goto bad_format;
        } else {
          fontfalsebchar[k] = x;
        }
      }
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > 307)) {
      goto bad_format;
    } else {
      hyphcount = x;
    }
  }
  for (k = 1; k <= hyphcount; ++k) {
    {
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 307)) {
          goto bad_format;
        } else {
          j = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > strptr)) {
          goto bad_format;
        } else {
          hyphword[j] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 65535)) {
          goto bad_format;
        } else {
          hyphlist[j] = x;
        }
      }
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > triesize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "trie size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      j = x;
    }
  }
  triemax = j;
  for (k = 0; k <= j; ++k) {
    {
      get(&(fmtfile));
      trie[k] = fmtfile.current.hh;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if (x < 0) {
      goto bad_format;
    }
    if (x > trieopsize) {
      {
        tex_text_write_string(&(termout), "---! Must increase the ");
        tex_text_write_string(&(termout), "trie op size");
        tex_text_newline(&(termout));
        goto bad_format;
      }
    } else {
      j = x;
    }
  }
  trieopptr = j;
  for (k = 1; k <= j; ++k) {
    {
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 63)) {
          goto bad_format;
        } else {
          hyfdistance[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 63)) {
          goto bad_format;
        } else {
          hyfnum[k] = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > 255)) {
          goto bad_format;
        } else {
          hyfnext[k] = x;
        }
      }
    }
  }
  for (k = 0; k <= 255; ++k) {
    trieused[k] = 0;
  }
  k = 256;
  while (j > 0) {
    {
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 0) || (x > (k - 1))) {
          goto bad_format;
        } else {
          k = x;
        }
      }
      {
        {
          get(&(fmtfile));
          x = fmtfile.current.cint;
        }
        if ((x < 1) || (x > j)) {
          goto bad_format;
        } else {
          x = x;
        }
      }
      trieused[k] = (x + 0);
      j = (j - x);
      opstart[k] = (j - 0);
    }
  }
  trienotready = 0;
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > 3)) {
      goto bad_format;
    } else {
      interaction = x;
    }
  }
  {
    {
      get(&(fmtfile));
      x = fmtfile.current.cint;
    }
    if ((x < 0) || (x > strptr)) {
      goto bad_format;
    } else {
      formatident = x;
    }
  }
  {
    get(&(fmtfile));
    x = fmtfile.current.cint;
  }
  if ((x != 69069) || eof(&(fmtfile))) {
    goto bad_format;
  }
  result = 1;
  goto done;
  bad_format:
  ;
  tex_text_write_string(&(termout), "(Fatal format file error; I'm stymied)");
  tex_text_newline(&(termout));
  result = 0;
  done:
  ;
  return result;
}
