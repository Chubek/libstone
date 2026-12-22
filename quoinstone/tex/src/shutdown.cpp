#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 17b — SHUTDOWN (TeX.p §1330-§1345)
   ══════════════════════════════════════════════════════════════════ */

/* §78 — closefilesandterminate (TeX.p:372) */
void closefilesandterminate()
{
  int k = 0;
  for (k = 0; k <= 15; ++k) {
    if (writeopen[k]) {
      aclose(&(writefile[k]));
      writeopen[k] = 0;
    }
  }
  eqtb[new_line_char_code].cint = (-1);
  while (curs > (-1)) {
    {
      if (curs > 0) {
        {
          dvi_out(142);
        }
      } else {
        {
          {
            dvi_out(140);
          }
          totalpages = (totalpages + 1);
        }
      }
      curs = (curs - 1);
    }
  }
  if (totalpages == 0) {
    printnl(837);
  } else {
    {
      // A magnification error can jump back into shutdown.
      preparemag();
      {
        dvi_out(248);
      }
      dvifour(lastbop);
      lastbop = ((dvioffset + dviptr) - 5);
      dvifour(25400000);
      dvifour(473628672);
      dvifour(eqtb[mag_code].cint);
      dvifour(maxv);
      dvifour(maxh);
      {
        dvi_out((maxpush / 256));
      }
      {
        dvi_out((maxpush % 256));
      }
      {
        dvi_out(((totalpages / 256) % 256));
      }
      {
        dvi_out((totalpages % 256));
      }
      while (fontptr > 0) {
        {
          if (fontused[fontptr]) {
            dvifontdef(fontptr);
          }
          fontptr = (fontptr - 1);
        }
      }
      {
        dvi_out(249);
      }
      dvifour(lastbop);
      {
        dvi_out(2);
      }
      k = (4 + ((dvibufsize - dviptr) % 4));
      while (k > 0) {
        {
          {
            dvi_out(223);
          }
          k = (k - 1);
        }
      }
      if (dvilimit == halfbuf) {
        writedvi(halfbuf, (dvibufsize - 1));
      }
      if (dviptr > 0) {
        writedvi(0, (dviptr - 1));
      }
      const auto bytes = emit_postscript(dvifile.handle, postscript_path);
      if (bytes < 0) {
        history = 3;
        if (logopened)
          fprintf(logfile.handle, "\n! PostScript output failed for %s.", postscript_path);
      } else {
        printnl(838);
        slowprint(outputfilename);
        print(286);
        printint(totalpages);
        print(839);
        if (totalpages != 1) {
          printchar(115);
        }
        print(840);
        char digits[32];
        snprintf(digits, sizeof digits, "%lld", bytes);
        for (char *p = digits; *p; ++p) printchar(*p);
        print(841);
      }
    }
  }
  if (dvifile.handle)
    bclose(&(dvifile));
  if (logopened) {
    {
      tex_text_newline(&(logfile));
      aclose(&(logfile));
      selector = (selector - 2);
      if (selector == 17) {
        {
          printnl(1275);
          slowprint(logname);
          printchar(46);
          println();
        }
      }
    }
  }
}


/* §1335 — finalcleanup (TeX.p:5910) */
/* Close up shop: finish the log, complain about unfinished groups, dump. */
void finalcleanup()
{
  int c = curchr;

  if (c != 1)
    eqtb[new_line_char_code].cint = -1;
  if (jobname == 0)
    openlogfile();
  while (inputptr > 0) {
    if (curinput.statefield == 0)
      endtokenlist();
    else
      endfilereading();
  }
  while (openparens > 0) {
    print(1276);
    openparens = openparens - 1;
  }
  if (curlevel > 1) {
    printnl('(');
    printesc(1277);
    print(1278);
    printint(curlevel - 1);
    printchar(')');
  }
  while (condptr != 0) {
    printnl('(');
    printesc(1277);
    print(1279);
    printcmdchr(105, curif);
    if (ifline != 0) {
      print(1280);
      printint(ifline);
    }
    print(1281);
    ifline = mem[condptr + 1].cint;
    curif = mem[condptr].hh.b1;
    tempptr = condptr;
    condptr = mem[condptr].hh.rh;
    freenode(tempptr, 2);
  }
  if (history != 0 && (history == 1 || interaction < 3) && selector == 19) {
    selector = 17;
    printnl(1282);
    selector = 19;
  }
  if (c == 1) {
    for (c = 0; c <= 4; ++c)
      if (curmark[c] != 0)
        deletetokenref(curmark[c]);
    if (lastglue != 65535)
      deleteglueref(lastglue);
    storefmtfile();
  }
}
