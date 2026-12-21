#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 9m — FONT METRIC FILES (TeX.p §548-§560)
   ══════════════════════════════════════════════════════════════════ */

/* §560 — readfontinfo (TeX.p:2229) */
int readfontinfo(uint16_t u, int nom, int aire, int s)
{
  int k = 0;
  int fileopened = 0;
  uint16_t lf = 0;
  uint16_t lh = 0;
  uint16_t bc = 0;
  uint16_t ec = 0;
  uint16_t nw = 0;
  uint16_t nh = 0;
  uint16_t nd = 0;
  uint16_t ni = 0;
  uint16_t nl = 0;
  uint16_t nk = 0;
  uint16_t ne = 0;
  uint16_t np = 0;
  int f = 0;
  int g = 0;
  uint8_t a = 0;
  uint8_t b = 0;
  uint8_t c = 0;
  uint8_t d = 0;
  fourquarters_t qw;
  int sw = 0;
  int bchlabel = 0;
  int bchar = 0;
  int z = 0;
  int alpha = 0;
  int beta = 0;
  int result = (int)0;
  g = 0;
  fileopened = 0;
  if (aire == 338) {
    packfilename(nom, 785, 811);
  } else {
    packfilename(nom, aire, 811);
  }
  if (!bopenin(&(tfmfile))) {
    goto font_error;
  }
  fileopened = 1;
  {
    {
      lf = tfmfile.current;
      if (lf > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      lf = ((lf * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      lh = tfmfile.current;
      if (lh > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      lh = ((lh * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      bc = tfmfile.current;
      if (bc > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      bc = ((bc * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      ec = tfmfile.current;
      if (ec > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      ec = ((ec * 256) + tfmfile.current);
    }
    if ((bc > (ec + 1)) || (ec > 255)) {
      goto font_error;
    }
    if (bc > 255) {
      {
        bc = 1;
        ec = 0;
      }
    }
    get(&(tfmfile));
    {
      nw = tfmfile.current;
      if (nw > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nw = ((nw * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nh = tfmfile.current;
      if (nh > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nh = ((nh * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nd = tfmfile.current;
      if (nd > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nd = ((nd * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      ni = tfmfile.current;
      if (ni > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      ni = ((ni * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nl = tfmfile.current;
      if (nl > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nl = ((nl * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      nk = tfmfile.current;
      if (nk > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      nk = ((nk * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      ne = tfmfile.current;
      if (ne > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      ne = ((ne * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    {
      np = tfmfile.current;
      if (np > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      np = ((np * 256) + tfmfile.current);
    }
    if (lf != ((((((((((6 + lh) + ((ec - bc) + 1)) + nw) + nh) + nd) + ni) + nl) + nk) + ne) + np)) {
      goto font_error;
    }
    if ((((nw == 0) || (nh == 0)) || (nd == 0)) || (ni == 0)) {
      goto font_error;
    }
  }
  lf = ((lf - 6) - lh);
  if (np < 7) {
    lf = ((lf + 7) - np);
  }
  if ((fontptr == fontmax) || ((fmemptr + lf) > fontmemsize)) {
    {
      {
        if (interaction == 3) {
          ;
        }
        printnl(262);
        print(802);
      }
      sprintcs(u);
      printchar(61);
      printfilename(nom, aire, 338);
      if (s >= 0) {
        {
          print(741);
          printscaled(s);
          print(397);
        }
      } else {
        if (s != (-1000)) {
          {
            print(803);
            printint(-s);
          }
        }
      }
      print(812);
      {
        helpptr = 4;
        helpline[3] = 813;
        helpline[2] = 814;
        helpline[1] = 815;
        helpline[0] = 816;
      }
      error();
      goto finish;
    }
  }
  f = (fontptr + 1);
  charbase[f] = (fmemptr - bc);
  widthbase[f] = ((charbase[f] + ec) + 1);
  heightbase[f] = (widthbase[f] + nw);
  depthbase[f] = (heightbase[f] + nh);
  italicbase[f] = (depthbase[f] + nd);
  ligkernbase[f] = (italicbase[f] + ni);
  kernbase[f] = ((ligkernbase[f] + nl) - (256 * 128));
  extenbase[f] = ((kernbase[f] + (256 * 128)) + nk);
  parambase[f] = (extenbase[f] + ne);
  {
    if (lh < 2) {
      goto font_error;
    }
    {
      get(&(tfmfile));
      a = tfmfile.current;
      qw.b0 = (a + 0);
      get(&(tfmfile));
      b = tfmfile.current;
      qw.b1 = (b + 0);
      get(&(tfmfile));
      c = tfmfile.current;
      qw.b2 = (c + 0);
      get(&(tfmfile));
      d = tfmfile.current;
      qw.b3 = (d + 0);
      fontcheck[f] = qw;
    }
    get(&(tfmfile));
    {
      z = tfmfile.current;
      if (z > 127) {
        goto font_error;
      }
      get(&(tfmfile));
      z = ((z * 256) + tfmfile.current);
    }
    get(&(tfmfile));
    z = ((z * 256) + tfmfile.current);
    get(&(tfmfile));
    z = ((z * 16) + (tfmfile.current / 16));
    if (z < 65536) {
      goto font_error;
    }
    while (lh > 2) {
      {
        get(&(tfmfile));
        get(&(tfmfile));
        get(&(tfmfile));
        get(&(tfmfile));
        lh = (lh - 1);
      }
    }
    fontdsize[f] = z;
    if (s != (-1000)) {
      if (s >= 0) {
        z = s;
      } else {
        z = xnoverd(z, (-s), 1000);
      }
    }
    fontsize[f] = z;
  }
  for (k = fmemptr; k <= (widthbase[f] - 1); ++k) {
    {
      {
        get(&(tfmfile));
        a = tfmfile.current;
        qw.b0 = (a + 0);
        get(&(tfmfile));
        b = tfmfile.current;
        qw.b1 = (b + 0);
        get(&(tfmfile));
        c = tfmfile.current;
        qw.b2 = (c + 0);
        get(&(tfmfile));
        d = tfmfile.current;
        qw.b3 = (d + 0);
        fontinfo[k].qqqq = qw;
      }
      if ((((a >= nw) || ((b / 16) >= nh)) || ((b % 16) >= nd)) || ((c / 4) >= ni)) {
        goto font_error;
      }
      switch (c % 4) {
      case 1:
        if (d >= nl) {
          goto font_error;
        }
        break;
      case 3:
        if (d >= ne) {
          goto font_error;
        }
        break;
      case 2:
        {
          {
            if ((d < bc) || (d > ec)) {
              goto font_error;
            }
          }
          while (d < ((k + bc) - fmemptr)) {
            {
              qw = fontinfo[(charbase[f] + d)].qqqq;
              if (((qw.b2 - 0) % 4) != 2) {
                goto table_done;
              }
              d = (qw.b3 - 0);
            }
          }
          if (d == ((k + bc) - fmemptr)) {
            goto font_error;
          }
          table_done:
          ;
        }
        break;
      default:
        ;
        break;
      }
    }
  }
  {
    {
      alpha = 16;
      while (z >= 8388608) {
        {
          z = (z / 2);
          alpha = (alpha + alpha);
        }
      }
      beta = (256 / alpha);
      alpha = (alpha * z);
    }
    for (k = widthbase[f]; k <= (ligkernbase[f] - 1); ++k) {
      {
        get(&(tfmfile));
        a = tfmfile.current;
        get(&(tfmfile));
        b = tfmfile.current;
        get(&(tfmfile));
        c = tfmfile.current;
        get(&(tfmfile));
        d = tfmfile.current;
        sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta);
        if (a == 0) {
          fontinfo[k].cint = sw;
        } else {
          if (a == 255) {
            fontinfo[k].cint = (sw - alpha);
          } else {
            goto font_error;
          }
        }
      }
    }
    if (fontinfo[widthbase[f]].cint != 0) {
      goto font_error;
    }
    if (fontinfo[heightbase[f]].cint != 0) {
      goto font_error;
    }
    if (fontinfo[depthbase[f]].cint != 0) {
      goto font_error;
    }
    if (fontinfo[italicbase[f]].cint != 0) {
      goto font_error;
    }
  }
  bchlabel = 32767;
  bchar = 256;
  if (nl > 0) {
    {
      for (k = ligkernbase[f]; k <= ((kernbase[f] + (256 * 128)) - 1); ++k) {
        {
          {
            get(&(tfmfile));
            a = tfmfile.current;
            qw.b0 = (a + 0);
            get(&(tfmfile));
            b = tfmfile.current;
            qw.b1 = (b + 0);
            get(&(tfmfile));
            c = tfmfile.current;
            qw.b2 = (c + 0);
            get(&(tfmfile));
            d = tfmfile.current;
            qw.b3 = (d + 0);
            fontinfo[k].qqqq = qw;
          }
          if (a > 128) {
            {
              if (((256 * c) + d) >= nl) {
                goto font_error;
              }
              if (a == 255) {
                if (k == ligkernbase[f]) {
                  bchar = b;
                }
              }
            }
          } else {
            {
              if (b != bchar) {
                {
                  {
                    if ((b < bc) || (b > ec)) {
                      goto font_error;
                    }
                  }
                  qw = fontinfo[(charbase[f] + b)].qqqq;
                  if (!(qw.b0 > 0)) {
                    goto font_error;
                  }
                }
              }
              if (c < 128) {
                {
                  {
                    if ((d < bc) || (d > ec)) {
                      goto font_error;
                    }
                  }
                  qw = fontinfo[(charbase[f] + d)].qqqq;
                  if (!(qw.b0 > 0)) {
                    goto font_error;
                  }
                }
              } else {
                if (((256 * (c - 128)) + d) >= nk) {
                  goto font_error;
                }
              }
              if (a < 128) {
                if ((((k - ligkernbase[f]) + a) + 1) >= nl) {
                  goto font_error;
                }
              }
            }
          }
        }
      }
      if (a == 255) {
        bchlabel = ((256 * c) + d);
      }
    }
  }
  for (k = (kernbase[f] + (256 * 128)); k <= (extenbase[f] - 1); ++k) {
    {
      get(&(tfmfile));
      a = tfmfile.current;
      get(&(tfmfile));
      b = tfmfile.current;
      get(&(tfmfile));
      c = tfmfile.current;
      get(&(tfmfile));
      d = tfmfile.current;
      sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta);
      if (a == 0) {
        fontinfo[k].cint = sw;
      } else {
        if (a == 255) {
          fontinfo[k].cint = (sw - alpha);
        } else {
          goto font_error;
        }
      }
    }
  }
  for (k = extenbase[f]; k <= (parambase[f] - 1); ++k) {
    {
      {
        get(&(tfmfile));
        a = tfmfile.current;
        qw.b0 = (a + 0);
        get(&(tfmfile));
        b = tfmfile.current;
        qw.b1 = (b + 0);
        get(&(tfmfile));
        c = tfmfile.current;
        qw.b2 = (c + 0);
        get(&(tfmfile));
        d = tfmfile.current;
        qw.b3 = (d + 0);
        fontinfo[k].qqqq = qw;
      }
      if (a != 0) {
        {
          {
            if ((a < bc) || (a > ec)) {
              goto font_error;
            }
          }
          qw = fontinfo[(charbase[f] + a)].qqqq;
          if (!(qw.b0 > 0)) {
            goto font_error;
          }
        }
      }
      if (b != 0) {
        {
          {
            if ((b < bc) || (b > ec)) {
              goto font_error;
            }
          }
          qw = fontinfo[(charbase[f] + b)].qqqq;
          if (!(qw.b0 > 0)) {
            goto font_error;
          }
        }
      }
      if (c != 0) {
        {
          {
            if ((c < bc) || (c > ec)) {
              goto font_error;
            }
          }
          qw = fontinfo[(charbase[f] + c)].qqqq;
          if (!(qw.b0 > 0)) {
            goto font_error;
          }
        }
      }
      {
        {
          if ((d < bc) || (d > ec)) {
            goto font_error;
          }
        }
        qw = fontinfo[(charbase[f] + d)].qqqq;
        if (!(qw.b0 > 0)) {
          goto font_error;
        }
      }
    }
  }
  {
    for (k = 1; k <= np; ++k) {
      if (k == 1) {
        {
          get(&(tfmfile));
          sw = tfmfile.current;
          if (sw > 127) {
            sw = (sw - 256);
          }
          get(&(tfmfile));
          sw = ((sw * 256) + tfmfile.current);
          get(&(tfmfile));
          sw = ((sw * 256) + tfmfile.current);
          get(&(tfmfile));
          fontinfo[parambase[f]].cint = ((sw * 16) + (tfmfile.current / 16));
        }
      } else {
        {
          get(&(tfmfile));
          a = tfmfile.current;
          get(&(tfmfile));
          b = tfmfile.current;
          get(&(tfmfile));
          c = tfmfile.current;
          get(&(tfmfile));
          d = tfmfile.current;
          sw = ((((((d * z) / 256) + (c * z)) / 256) + (b * z)) / beta);
          if (a == 0) {
            fontinfo[((parambase[f] + k) - 1)].cint = sw;
          } else {
            if (a == 255) {
              fontinfo[((parambase[f] + k) - 1)].cint = (sw - alpha);
            } else {
              goto font_error;
            }
          }
        }
      }
    }
    if (eof(&(tfmfile))) {
      goto font_error;
    }
    for (k = (np + 1); k <= 7; ++k) {
      fontinfo[((parambase[f] + k) - 1)].cint = 0;
    }
  }
  if (np >= 7) {
    fontparams[f] = np;
  } else {
    fontparams[f] = 7;
  }
  hyphenchar[f] = eqtb[default_hyphen_char_code].cint;
  skewchar[f] = eqtb[default_skew_char_code].cint;
  if (bchlabel < nl) {
    bcharlabel[f] = (bchlabel + ligkernbase[f]);
  } else {
    bcharlabel[f] = 0;
  }
  fontbchar[f] = (bchar + 0);
  fontfalsebchar[f] = (bchar + 0);
  if (bchar <= ec) {
    if (bchar >= bc) {
      {
        qw = fontinfo[(charbase[f] + bchar)].qqqq;
        if (qw.b0 > 0) {
          fontfalsebchar[f] = 256;
        }
      }
    }
  }
  fontname[f] = nom;
  fontarea[f] = aire;
  fontbc[f] = bc;
  fontec[f] = ec;
  fontglue[f] = 0;
  charbase[f] = (charbase[f] - 0);
  widthbase[f] = (widthbase[f] - 0);
  ligkernbase[f] = (ligkernbase[f] - 0);
  kernbase[f] = (kernbase[f] - 0);
  extenbase[f] = (extenbase[f] - 0);
  parambase[f] = (parambase[f] - 1);
  fmemptr = (fmemptr + lf);
  fontptr = f;
  g = f;
  goto finish;
  font_error:
  {
    if (interaction == 3) {
      ;
    }
    printnl(262);
    print(802);
  }
  sprintcs(u);
  printchar(61);
  printfilename(nom, aire, 338);
  if (s >= 0) {
    {
      print(741);
      printscaled(s);
      print(397);
    }
  } else {
    if (s != (-1000)) {
      {
        print(803);
        printint(-s);
      }
    }
  }
  if (fileopened) {
    print(804);
  } else {
    print(805);
  }
  {
    helpptr = 5;
    helpline[4] = 806;
    helpline[3] = 807;
    helpline[2] = 808;
    helpline[1] = 809;
    helpline[0] = 810;
  }
  error();
  finish:
  if (fileopened) {
    bclose(&(tfmfile));
  }
  result = g;
  return result;
}


/* §581 — charwarning (TeX.p:2365) */
void charwarning(int f, uint8_t c)
{
  if (eqtb[tracing_lost_chars_code].cint > 0) {
    {
      begindiagnostic();
      printnl(825);
      print(c);
      print(826);
      slowprint(fontname[f]);
      printchar(33);
      enddiagnostic(0);
    }
  }
}


/* §582 — newcharacter (TeX.p:2369) */
uint16_t newcharacter(int f, uint8_t c)
{
  uint16_t p;

  if (fontbc[f] <= c && fontec[f] >= c && fontinfo[charbase[f] + c].qqqq.b0 > 0) {
    p = getavail();
    mem[p].hh.b0 = f;
    mem[p].hh.b1 = c;
    return p;
  }
  charwarning(f, c);
  return 0;
}
