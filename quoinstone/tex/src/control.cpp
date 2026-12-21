#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 17 — THE MAIN CONTROL LOOP (TeX.p §1030-§1080)
   ══════════════════════════════════════════════════════════════════ */

/*
 * The space factor of the character just read (§1030).  TeX repeats this
 * little block in three places; |curchr| is the character.
 */
static void set_spacefactor(void)
{
  mains = eqtb[sf_code_base + curchr].hh.rh;
  if (mains == 1000)
    curlist.auxfield.hh.lh = 1000;
  else if (mains < 1000) {
    if (mains > 0)
      curlist.auxfield.hh.lh = mains;
  } else if (curlist.auxfield.hh.lh < 1000)
    curlist.auxfield.hh.lh = 1000;
  else
    curlist.auxfield.hh.lh = mains;
}

/*
 * Turn the ligature under construction (if any) into a node, and insert the
 * discretionary hyphen that TeX defers until it knows whether a ligature
 * happened (§1030).
 *
 * WEB writes the |rthit| adjustment in this block twice, but the second copy
 * (program steps 7 and 11) is guarded by |if false| — TeX deliberately neither
 * adjusts nor clears |rthit| there — so the flag is passed in.
 */
static void finish_ligature(bool adjust_rthit)
{
  if (curl >= 256)
    return;
  if (mem[curq].hh.rh > 0
      && mem[curlist.tailfield].hh.b1 == hyphenchar[mainf] + 0)
    insdisc = 1;
  if (ligaturepresent) {
    mainp = newligature(mainf, curl, mem[curq].hh.rh);
    if (lfthit) {
      mem[mainp].hh.b1 = 2;
      lfthit = 0;
    }
    if (adjust_rthit && rthit && ligstack == 0) {
      mem[mainp].hh.b1 = mem[mainp].hh.b1 + 1;
      rthit = 0;
    }
    mem[curq].hh.rh = mainp;
    curlist.tailfield = mainp;
    ligaturepresent = 0;
  }
  if (insdisc) {
    insdisc = 0;
    if (curlist.modefield > 0) {
      mem[curlist.tailfield].hh.rh = newdisc();
      curlist.tailfield = mem[curlist.tailfield].hh.rh;
    }
  }
}

/*
 * The character-processing state machine of §§1030-1040.
 *
 * TeX reads a character, then looks ahead for a ligature or a kern defined by
 * the font's program, possibly replacing the character and reading again.  WEB
 * expresses this with labels 70, 80, 90, 91, 92, 95, 100, 101, 110, 111 and
 * 112; here the same states are an explicit |state| variable.
 *
 * Returns |true| when the token that has been read ahead should be dispatched
 * by the main loop without reading another one (WEB's "goto 21"), and |false|
 * when the main loop should read a new token (WEB's "goto 60").
 */
static bool main_character(void)
{
  enum {
    finish = 80,                      /* the ligature/kern run is over */
    next_run = 90,                    /* continue with |ligstack| */
    check_ligitem = 91,               /* is |ligstack| an item or a character? */
    append_char = 92,                 /* append the character to the list */
    pop_ligitem = 95,                 /* move on to the next ligature item */
    lookahead = 100,                  /* read the token after the character */
    new_char = 101,                   /* another character follows */
    try_ligkern = 110,                /* look for a ligature or kern */
    get_ligkern = 111,                /* fetch the next program step */
    test_ligkern = 112                /* test the program step */
  } state;

  set_spacefactor();
  mainf = eqtb[cur_font_loc].hh.rh;
  bchar = fontbchar[mainf];
  falsebchar = fontfalsebchar[mainf];
  if (curlist.modefield > 0 && eqtb[language_code].cint != curlist.auxfield.hh.rh)
    fixlanguage();
  ligstack = getavail();              /* WEB's |fast_get_avail| */
  mem[ligstack].hh.b0 = mainf;
  curl = curchr + 0;
  mem[ligstack].hh.b1 = curl;
  curq = curlist.tailfield;
  if (cancelboundary) {
    cancelboundary = 0;
    maink = 0;
  } else {
    maink = bcharlabel[mainf];
  }
  if (maink != 0) {
    curr = curl;
    curl = 256;
    state = get_ligkern;
  } else {
    state = append_char;
  }
  for (;;) {
    switch (state) {
    case finish:                      /* the run ends: ship the ligature */
      finish_ligature(true);
      state = next_run;
      break;
    case next_run:
      if (ligstack == 0)
        return true;                  /* dispatch the lookahead token */
      curq = curlist.tailfield;
      curl = mem[ligstack].hh.b1;
      state = (ligstack >= himemmin) ? append_char : check_ligitem;
      break;
    case check_ligitem:
      state = (ligstack >= himemmin) ? append_char : pop_ligitem;
      break;
    case append_char:
      if (curchr < fontbc[mainf] || curchr > fontec[mainf]
          || !(fontinfo[charbase[mainf] + curl].qqqq.b0 > 0)) {
        charwarning(mainf, curchr);
        mem[ligstack].hh.rh = avail;
        avail = ligstack;
        return false;                 /* read a new token */
      }
      maini = fontinfo[charbase[mainf] + curl].qqqq;
      mem[curlist.tailfield].hh.rh = ligstack;
      curlist.tailfield = ligstack;
      state = lookahead;
      break;
    case pop_ligitem:
      mainp = mem[ligstack + 1].hh.rh;
      if (mainp > 0) {
        mem[curlist.tailfield].hh.rh = mainp;
        curlist.tailfield = mem[curlist.tailfield].hh.rh;
      }
      tempptr = ligstack;
      ligstack = mem[tempptr].hh.rh;
      freenode(tempptr, 2);
      maini = fontinfo[charbase[mainf] + curl].qqqq;
      ligaturepresent = 1;
      if (ligstack == 0) {
        if (mainp > 0)
          state = lookahead;
        else {
          curr = bchar;
          state = try_ligkern;
        }
      } else {
        curr = mem[ligstack].hh.b1;
        state = try_ligkern;
      }
      break;
    case lookahead:
      /* Look ahead for the next character, expanding as necessary. */
      getnext();
      if (curcmd == 11 || curcmd == 12 || curcmd == 68)
        state = new_char;
      else {
        xtoken();
        if (curcmd == 11 || curcmd == 12 || curcmd == 68)
          state = new_char;
        else if (curcmd == 16) {
          scancharnum();
          curchr = curval;
          state = new_char;
        } else {
          if (curcmd == 65)           /* \noligs */
            bchar = 256;
          curr = bchar;
          ligstack = 0;
          state = try_ligkern;
        }
      }
      break;
    case new_char:
      set_spacefactor();
      ligstack = getavail();
      mem[ligstack].hh.b0 = mainf;
      curr = curchr + 0;
      mem[ligstack].hh.b1 = curr;
      if (curr == falsebchar)
        curr = 256;
      state = try_ligkern;
      break;
    case try_ligkern:
      if ((maini.b2 - 0) % 4 != 1 || curr == 256) {
        state = finish;
        break;
      }
      maink = ligkernbase[mainf] + maini.b3;
      mainj = fontinfo[maink].qqqq;
      if (mainj.b0 <= 128) {
        state = test_ligkern;
      } else {
        maink = ligkernbase[mainf] + 256 * mainj.b2 + mainj.b3 + 32768
                - 256 * 128;
        state = get_ligkern;
      }
      break;
    case get_ligkern:
      mainj = fontinfo[maink].qqqq;
      state = test_ligkern;
      break;
    case test_ligkern:
      if (mainj.b1 == curr && mainj.b0 <= 128) {
        if (mainj.b2 >= 128) {        /* a kern */
          finish_ligature(true);
          mem[curlist.tailfield].hh.rh = newkern(
              fontinfo[kernbase[mainf] + 256 * mainj.b2 + mainj.b3].cint);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
          state = next_run;
          break;
        }
        /* a ligature or a "special" program step */
        if (curl == 256)
          lfthit = 1;
        else if (ligstack == 0)
          rthit = 1;
        if (interrupt != 0)
          pauseforinstructions();
        switch (mainj.b2) {
        case 1:
        case 5:
          curl = mainj.b3;
          maini = fontinfo[charbase[mainf] + curl].qqqq;
          ligaturepresent = 1;
          break;
        case 2:
        case 6:
          curr = mainj.b3;
          if (ligstack == 0) {
            ligstack = newligitem(curr);
            bchar = 256;
          } else if (ligstack >= himemmin) {
            mainp = ligstack;
            ligstack = newligitem(curr);
            mem[ligstack + 1].hh.rh = mainp;
          } else {
            mem[ligstack].hh.b1 = curr;
          }
          break;
        case 3:
          curr = mainj.b3;
          mainp = ligstack;
          ligstack = newligitem(curr);
          mem[ligstack].hh.rh = mainp;
          break;
        case 7:                       /* the last character of a ligature */
        case 11:                      /* a "special" ligature step */
          finish_ligature(false);     /* see the comment on the helper */
          curq = curlist.tailfield;
          curl = mainj.b3;
          maini = fontinfo[charbase[mainf] + curl].qqqq;
          ligaturepresent = 1;
          break;
        default:
          curl = mainj.b3;
          ligaturepresent = 1;
          state = (ligstack == 0) ? finish : check_ligitem;
          continue;                   /* skip the ordinary tail below */
        }
        if (mainj.b2 > 4 && mainj.b2 != 7)
          state = finish;
        else if (curl < 256)
          state = try_ligkern;
        else {
          maink = bcharlabel[mainf];
          state = get_ligkern;
        }
      } else {
        /* The program step does not match: move on to the next step. */
        if (mainj.b0 == 0)
          maink = maink + 1;
        else if (mainj.b0 >= 128) {
          state = finish;
          break;
        } else {
          maink = maink + mainj.b0 + 1;
        }
        state = get_ligkern;
      }
      break;
    }
  }
}

/* Insert the interword glue that stands for the space just read (§1030). */
static void main_space(void)
{
  if (eqtb[space_skip_code].hh.rh == 0) {
    /* Use the font's own interword glue (\fontdimen2,3,4). */
    mainp = fontglue[eqtb[cur_font_loc].hh.rh];
    if (mainp == 0) {
      mainp = newspec(0);
      maink = parambase[eqtb[cur_font_loc].hh.rh] + 2;
      mem[mainp + 1].cint = fontinfo[maink].cint;
      mem[mainp + 2].cint = fontinfo[maink + 1].cint;
      mem[mainp + 3].cint = fontinfo[maink + 2].cint;
      fontglue[eqtb[cur_font_loc].hh.rh] = mainp;
    }
    tempptr = newglue(mainp);
  } else {
    tempptr = newparamglue(space_skip_code);
  }
  mem[curlist.tailfield].hh.rh = tempptr;
  curlist.tailfield = tempptr;
}

/* §1187 — maincontrol (TeX.p:5506) */
/* The main loop: read a token and act on it. */
void maincontrol()
{
  int t = 0;

  if (eqtb[every_job_loc].hh.rh != 0)
    begintokenlist(eqtb[every_job_loc].hh.rh, 12);
  for (;;) {
    getxtoken();
    /* Dispatch the token.  A few commands ask for the token to be looked at
       again after they have changed the state; those set |again|. */
    for (;;) {
      bool again = false;

      if (interrupt != 0 && OKtointerrupt) {
        backinput();
        if (interrupt != 0)
          pauseforinstructions();
        break;                        /* read a new token */
      }
      if (eqtb[tracing_commands_code].cint > 0)
        showcurcmdchr();
      switch (abs(curlist.modefield) + curcmd) {
      case 113:
      case 114:
      case 170:                           /* a character to typeset */
        again = main_character();
        break;
      case 118:                           /* \char<number> */
        scancharnum();
        curchr = curval;
        again = main_character();
        break;
      case 167:
        {
          getxtoken();
          if ((((curcmd == 11) || (curcmd == 12)) || (curcmd == 68)) || (curcmd == 16)) {
            cancelboundary = 1;
          }
          again = true;
        }
        break;
      case 112:
        if (curlist.auxfield.hh.lh == 1000)
          main_space();
        else
          appspace();
        break;
      case 166:                           /* a space token */
      case 267:
        main_space();
        break;
      case 1:
      case 102:
      case 203:
      case 11:
      case 213:
      case 268:
        ;
        break;
      case 40:
      case 141:
      case 242:
        {
          do {
            getxtoken();
          } while (curcmd == 10);
          again = true;
        }
        break;
      case 15:                            /* \end */
        if (itsallover())
          return;
        break;
      case 23:
      case 123:
      case 224:
      case 71:
      case 172:
      case 273:
      case 39:
      case 45:
      case 49:
      case 150:
      case 7:
      case 108:
      case 209:
        reportillegalcase();
        break;
      case 8:
      case 109:
      case 9:
      case 110:
      case 18:
      case 119:
      case 70:
      case 171:
      case 51:
      case 152:
      case 16:
      case 117:
      case 50:
      case 151:
      case 53:
      case 154:
      case 67:
      case 168:
      case 54:
      case 155:
      case 55:
      case 156:
      case 57:
      case 158:
      case 56:
      case 157:
      case 31:
      case 132:
      case 52:
      case 153:
      case 29:
      case 130:
      case 47:
      case 148:
      case 212:
      case 216:
      case 217:
      case 230:
      case 227:
      case 236:
      case 239:
        insertdollarsign();
        break;
      case 37:
      case 137:
      case 238:
        {
          {
            mem[curlist.tailfield].hh.rh = scanrulespec();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          if (abs(curlist.modefield) == 1) {
            curlist.auxfield.cint = (-65536000);
          } else {
            if (abs(curlist.modefield) == 102) {
              curlist.auxfield.hh.lh = 1000;
            }
          }
        }
        break;
      case 28:
      case 128:
      case 229:
      case 231:
        appendglue();
        break;
      case 30:
      case 131:
      case 232:
      case 233:
        appendkern();
        break;
      case 2:
      case 103:
        newsavelevel(1);
        break;
      case 62:
      case 163:
      case 264:
        newsavelevel(14);
        break;
      case 63:
      case 164:
      case 265:
        if (curgroup == 14) {
          unsave();
        } else {
          offsave();
        }
        break;
      case 3:
      case 104:
      case 205:
        handlerightbrace();
        break;
      case 22:
      case 124:
      case 225:
        {
          t = curchr;
          scandimen(0, 0, 0);
          if (t == 0) {
            scanbox(curval);
          } else {
            scanbox(-curval);
          }
        }
        break;
      case 32:
      case 133:
      case 234:
        scanbox(1073742237 + curchr);
        break;
      case 21:
      case 122:
      case 223:
        beginbox(0);
        break;
      case 44:
        newgraf(curchr > 0);
        break;
      case 12:
      case 13:
      case 17:
      case 69:
      case 4:
      case 24:
      case 36:
      case 46:
      case 48:
      case 27:
      case 34:
      case 65:
      case 66:
        {
          backinput();
          newgraf(1);
        }
        break;
      case 145:
      case 246:
        indentinhmode();
        break;
      case 14:
        {
          normalparagraph();
          if (curlist.modefield > 0) {
            buildpage();
          }
        }
        break;
      case 115:
        {
          if (alignstate < 0) {
            offsave();
          }
          endgraf();
          if (curlist.modefield == 1) {
            buildpage();
          }
        }
        break;
      case 116:
      case 129:
      case 138:
      case 126:
      case 134:
        headforvmode();
        break;
      case 38:
      case 139:
      case 240:
      case 140:
      case 241:
        begininsertoradjust();
        break;
      case 19:
      case 120:
      case 221:
        makemark();
        break;
      case 43:
      case 144:
      case 245:
        appendpenalty();
        break;
      case 26:
      case 127:
      case 228:
        deletelast();
        break;
      case 25:
      case 125:
      case 226:
        unpackage();
        break;
      case 146:
        appenditaliccorrection();
        break;
      case 247:
        {
          mem[curlist.tailfield].hh.rh = newkern(0);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        break;
      case 149:
      case 250:
        appenddiscretionary();
        break;
      case 147:
        makeaccent();
        break;
      case 6:
      case 107:
      case 208:
      case 5:
      case 106:
      case 207:
        alignerror();
        break;
      case 35:
      case 136:
      case 237:
        noalignerror();
        break;
      case 64:
      case 165:
      case 266:
        omiterror();
        break;
      case 33:
      case 135:
        initalign();
        break;
      case 235:
        if (privileged()) {
          if (curgroup == 15) {
            initalign();
          } else {
            offsave();
          }
        }
        break;
      case 10:
      case 111:
        doendv();
        break;
      case 68:
      case 169:
      case 270:
        cserror();
        break;
      case 105:
        initmath();
        break;
      case 251:
        if (privileged()) {
          if (curgroup == 15) {
            starteqno();
          } else {
            offsave();
          }
        }
        break;
      case 204:
        {
          {
            mem[curlist.tailfield].hh.rh = newnoad();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          backinput();
          scanmath(curlist.tailfield + 1);
        }
        break;
      case 214:
      case 215:
      case 271:
        setmathchar(eqtb[math_code_base + curchr].hh.rh - 0);
        break;
      case 219:
        {
          scancharnum();
          curchr = curval;
          setmathchar(eqtb[math_code_base + curchr].hh.rh - 0);
        }
        break;
      case 220:
        {
          scanfifteenbitint();
          setmathchar(curval);
        }
        break;
      case 272:
        setmathchar(curchr);
        break;
      case 218:
        {
          scantwentysevenbitint();
          setmathchar(curval / 4096);
        }
        break;
      case 253:
        {
          {
            mem[curlist.tailfield].hh.rh = newnoad();
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b0 = curchr;
          scanmath(curlist.tailfield + 1);
        }
        break;
      case 254:
        mathlimitswitch();
        break;
      case 269:
        mathradical();
        break;
      case 248:
      case 249:
        mathac();
        break;
      case 259:
        {
          scanspec(12, 0);
          normalparagraph();
          pushnest();
          curlist.modefield = (-1);
          curlist.auxfield.cint = (-65536000);
          if (eqtb[every_vbox_loc].hh.rh != 0) {
            begintokenlist(eqtb[every_vbox_loc].hh.rh, 11);
          }
        }
        break;
      case 256:
        {
          mem[curlist.tailfield].hh.rh = newstyle(curchr);
          curlist.tailfield = mem[curlist.tailfield].hh.rh;
        }
        break;
      case 258:
        {
          {
            mem[curlist.tailfield].hh.rh = newglue(0);
            curlist.tailfield = mem[curlist.tailfield].hh.rh;
          }
          mem[curlist.tailfield].hh.b1 = 98;
        }
        break;
      case 257:
        appendchoices();
        break;
      case 211:
      case 210:
        subsup();
        break;
      case 255:
        mathfraction();
        break;
      case 252:
        mathleftright();
        break;
      case 206:
        if (curgroup == 15) {
          aftermath();
        } else {
          offsave();
        }
        break;
      case 72:
      case 173:
      case 274:
      case 73:
      case 174:
      case 275:
      case 74:
      case 175:
      case 276:
      case 75:
      case 176:
      case 277:
      case 76:
      case 177:
      case 278:
      case 77:
      case 178:
      case 279:
      case 78:
      case 179:
      case 280:
      case 79:
      case 180:
      case 281:
      case 80:
      case 181:
      case 282:
      case 81:
      case 182:
      case 283:
      case 82:
      case 183:
      case 284:
      case 83:
      case 184:
      case 285:
      case 84:
      case 185:
      case 286:
      case 85:
      case 186:
      case 287:
      case 86:
      case 187:
      case 288:
      case 87:
      case 188:
      case 289:
      case 88:
      case 189:
      case 290:
      case 89:
      case 190:
      case 291:
      case 90:
      case 191:
      case 292:
      case 91:
      case 192:
      case 293:
      case 92:
      case 193:
      case 294:
      case 93:
      case 194:
      case 295:
      case 94:
      case 195:
      case 296:
      case 95:
      case 196:
      case 297:
      case 96:
      case 197:
      case 298:
      case 97:
      case 198:
      case 299:
      case 98:
      case 199:
      case 300:
      case 99:
      case 200:
      case 301:
      case 100:
      case 201:
      case 302:
      case 101:
      case 202:
      case 303:
        prefixedcommand();
        break;
      case 41:
      case 142:
      case 243:
        {
          gettoken();
          aftertoken = curtok;
        }
        break;
      case 42:
      case 143:
      case 244:
        {
          gettoken();
          saveforafter(curtok);
        }
        break;
      case 61:
      case 162:
      case 263:
        openorclosein();
        break;
      case 59:
      case 160:
      case 261:
        issuemessage();
        break;
      case 58:
      case 159:
      case 260:
        shiftcase();
        break;
      case 20:
      case 121:
      case 222:
        showwhatever();
        break;
      case 60:
      case 161:
      case 262:
        doextension();
        break;
      }
      if (!again)
        break;
    }
  }
}


/* §78 — giveerrhelp (TeX.p:373) */
void giveerrhelp()
{
  tokenshow(eqtb[err_help_loc].hh.rh);
}
