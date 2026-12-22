#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 9l — FILE NAMES (TeX.p §511-§520)
   ══════════════════════════════════════════════════════════════════ */

/* §515 — beginname (TeX.p:2127) */
void beginname()
{
  areadelimiter = 0;
  extdelimiter = 0;
}


/* §516 — morename (TeX.p:2128) */
int morename(uint8_t c)
{
  int result = (int)0;
  if (c == 32) {
    result = 0;
  } else {
    {
      {
        if ((poolptr + 1) > poolsize) {
          overflow(257, (poolsize - initpoolptr));
        }
      }
      {
        strpool[poolptr] = c;
        poolptr = (poolptr + 1);
      }
      if ((c == 62) || (c == 58)) {
        areadelimiter = (poolptr - strstart[strptr]);
        extdelimiter = 0;
      } else if (c == '/') {
        /* Keep POSIX directory components in the job name, but only
           recognize an extension in the final component. */
        extdelimiter = 0;
      } else if ((c == 46) && (extdelimiter == 0)) {
        extdelimiter = (poolptr - strstart[strptr]);
      }
      result = 1;
    }
  }
  return result;
}


/* §517 — endname (TeX.p:2135) */
void endname()
{
  if ((strptr + 3) > maxstrings) {
    overflow(258, (maxstrings - initstrptr));
  }
  if (areadelimiter == 0) {
    curarea = 338;
  } else {
    {
      curarea = strptr;
      strstart[(strptr + 1)] = (strstart[strptr] + areadelimiter);
      strptr = (strptr + 1);
    }
  }
  if (extdelimiter == 0) {
    {
      curext = 338;
      curname = makestring();
    }
  } else {
    {
      curname = strptr;
      strstart[(strptr + 1)] = (((strstart[strptr] + extdelimiter) - areadelimiter) - 1);
      strptr = (strptr + 1);
      curext = makestring();
    }
  }
}


/* §519 — packfilename (TeX.p:2143) */
void packfilename(int n, int a, int e)
{
  int k = 0;
  uint8_t c = 0;
  int j = 0;
  k = 0;
  for (j = strstart[a]; j <= (strstart[(a + 1)] - 1); ++j) {
    {
      c = strpool[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = strstart[n]; j <= (strstart[(n + 1)] - 1); ++j) {
    {
      c = strpool[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = strstart[e]; j <= (strstart[(e + 1)] - 1); ++j) {
    {
      c = strpool[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  if (k <= filenamesize) {
    namelength = k;
  } else {
    namelength = filenamesize;
  }
  for (k = (namelength + 1); k <= filenamesize; ++k) {
    nameoffile[k] = ' ';
  }
}


/* §523 — packbufferedname (TeX.p:2153) */
void packbufferedname(int n, int a, int b)
{
  int k = 0;
  uint8_t c = 0;
  int j = 0;
  /* The caller can supply either a format stem or the .fmt file name. */
  if (b - a >= 3 && buffer[b - 3] == '.' && buffer[b - 2] == 'f'
      && buffer[b - 1] == 'm' && buffer[b] == 't')
    b -= 4;
  if (n + b - a + 5 > filenamesize)
    b = a + filenamesize - n - 5;
  k = 0;
  for (j = 1; j <= n; ++j) {
    {
      c = xord[(unsigned char)(TEXformatdefault[j])];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = a; j <= b; ++j) {
    {
      c = buffer[j];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  for (j = 17; j <= 20; ++j) {
    {
      c = xord[(unsigned char)(TEXformatdefault[j])];
      k = (k + 1);
      if (k <= filenamesize) {
        nameoffile[k] = xchr[c];
      }
    }
  }
  if (k <= filenamesize) {
    namelength = k;
  } else {
    namelength = filenamesize;
  }
  for (k = (namelength + 1); k <= filenamesize; ++k) {
    nameoffile[k] = ' ';
  }
}


/* §525 — makenamestring (TeX.p:2164) */
int makenamestring()
{
  int k = 0;
  int result = (int)0;
  if ((((poolptr + namelength) > poolsize) || (strptr == maxstrings)) || ((poolptr - strstart[strptr]) > 0)) {
    result = 63;
  } else {
    {
      for (k = 1; k <= namelength; ++k) {
        {
          strpool[poolptr] = xord[(unsigned char)(nameoffile[k])];
          poolptr = (poolptr + 1);
        }
      }
      result = makestring();
    }
  }
  return result;
}


/* §525 — amakenamestring (TeX.p:2169) */
int amakenamestring(alphafile * f)
{
  int result = (int)0;
  result = makenamestring();
  return result;
}


/* §525 — bmakenamestring (TeX.p:2171) */
int bmakenamestring(bytefile * f)
{
  int result = (int)0;
  result = makenamestring();
  return result;
}


/* §525 — wmakenamestring (TeX.p:2173) */
int wmakenamestring(wordfile * f)
{
  int result = (int)0;
  result = makenamestring();
  return result;
}


/* §526 — scanfilename (TeX.p:2175) */
/* Scan a file name that appears in the input. */
void scanfilename()
{
  nameinprogress = 1;
  beginname();
  do {
    getxtoken();
  } while (curcmd == 10);
  for (;;) {
    if (curcmd > 12 || curchr > 255) {
      backinput();
      break;
    }
    if (!morename(curchr))
      break;
    getxtoken();
  }
  endname();
  nameinprogress = 0;
}


/* §529 — packjobname (TeX.p:2180) */
void packjobname(int s)
{
  curarea = 338;
  curext = s;
  curname = jobname;
  packfilename(curname, curarea, curext);
}


/* §530 — promptfilename (TeX.p:2182) */
/* Ask the user for a file name, with a message keyed by |s|. */
void promptfilename(int s, int e)
{
  int k;

  if (interaction == 2) {
    ;
  }
  if (s == 787) {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(788);
  } else {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(789);
  }
  printfilename(curname, curarea, curext);
  print(790);
  if (e == 791)
    showcontext();
  printnl(792);
  print(s);
  if (interaction < 2)
    fatalerror(793);
  print(568);
  terminput();
  beginname();
  for (k = first; k < last && buffer[k] == ' '; ++k)
    ;
  while (k != last && morename(buffer[k]))
    ++k;
  endname();
  if (curext == 338)
    curext = e;
  packfilename(curname, curarea, curext);
}


/* §78 — openlogfile (TeX.p:371) */
void openlogfile()
{
  int oldsetting = 0;
  int k = 0;
  int l = 0;
  char months[36 + 2];
  oldsetting = selector;
  if (jobname == 0) {
    jobname = 796;
  }
  packjobname(797);
  while (!aopenout(&(logfile))) {
    {
      selector = 17;
      promptfilename(799, 797);
    }
  }
  logname = amakenamestring(&(logfile));
  selector = 18;
  logopened = 1;
  {
    tex_text_write_string(&(logfile), "This is TeX82PS (based on TeX 3.141592653)");
    slowprint(formatident);
    print(800);
    printint(sysday);
    printchar(32);
    strcpy(months + 1, "JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC");
    for (k = ((3 * sysmonth) - 2); k <= (3 * sysmonth); ++k) {
      tex_text_write_char(&(logfile), months[k]);
    }
    printchar(32);
    printint(sysyear);
    printchar(32);
    printtwo(systime / 60);
    printchar(58);
    printtwo(systime % 60);
  }
  inputstack[inputptr] = curinput;
  printnl(798);
  l = inputstack[0].limitfield;
  if (buffer[l] == eqtb[end_line_char_code].cint) {
    l = (l - 1);
  }
  for (k = 1; k <= l; ++k) {
    print(buffer[k]);
  }
  println();
  selector = (oldsetting + 2);
}


/* §379 — startinput (TeX.p:1627) */
/* Open the file named by the last |scanfilename| and start reading it. */
void startinput()
{
  scanfilename();
  if (curext == str_empty)
    curext = str_dot_tex;
  packfilename(curname, curarea, curext);
  for (;;) {
    beginfilereading();
    if (aopenin(&inputfile[curinput.indexfield]))
      break;
    if (curarea == str_empty) {         /* also try the TeXinputs area */
      packfilename(curname, str_tex_inputs, curext);
      if (aopenin(&inputfile[curinput.indexfield]))
        break;
    }
    endfilereading();
    promptfilename(787, str_dot_tex);
  }
  curinput.namefield = amakenamestring(&inputfile[curinput.indexfield]);
  if (jobname == 0) {
    jobname = curname;
    openlogfile();
  }
  if (termoffset + (strstart[curinput.namefield + 1] - strstart[curinput.namefield])
      > maxprintline - 2)
    println();
  else if (termoffset > 0 || fileoffset > 0)
    printchar(' ');
  printchar('(');
  openparens = openparens + 1;
  slowprint(curinput.namefield);
  flush_output(termout);
  curinput.statefield = 33;
  if (curinput.namefield == strptr - 1) {
    strptr = strptr - 1;              /* the name is on the input stack */
    poolptr = strstart[strptr];
    curinput.namefield = curname;
  }
  line = 1;
  (void)inputln(&inputfile[curinput.indexfield], 0);
  firmuptheline();
  if (eqtb[end_line_char_code].cint < 0 || eqtb[end_line_char_code].cint > 255)
    curinput.limitfield = curinput.limitfield - 1;
  else
    buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
  first = curinput.limitfield + 1;
  curinput.locfield = curinput.startfield;
}
