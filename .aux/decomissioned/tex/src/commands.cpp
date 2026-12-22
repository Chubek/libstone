#include "engine.hpp"

/* ══════════════════════════════════════════════════════════════════
   PART 6f — PRINTING PARAMETERS AND COMMAND NAMES (TeX.p §222-§240)
   ══════════════════════════════════════════════════════════════════ */

/* §237 — printparam (TeX.p:1010) */
void printparam(int n)
{
  switch (n) {
  case 0:
    printesc(420);
    break;
  case 1:
    printesc(421);
    break;
  case 2:
    printesc(422);
    break;
  case 3:
    printesc(423);
    break;
  case 4:
    printesc(424);
    break;
  case 5:
    printesc(425);
    break;
  case 6:
    printesc(426);
    break;
  case 7:
    printesc(427);
    break;
  case 8:
    printesc(428);
    break;
  case 9:
    printesc(429);
    break;
  case 10:
    printesc(430);
    break;
  case 11:
    printesc(431);
    break;
  case 12:
    printesc(432);
    break;
  case 13:
    printesc(433);
    break;
  case 14:
    printesc(434);
    break;
  case 15:
    printesc(435);
    break;
  case 16:
    printesc(436);
    break;
  case 17:
    printesc(437);
    break;
  case 18:
    printesc(438);
    break;
  case 19:
    printesc(439);
    break;
  case 20:
    printesc(440);
    break;
  case 21:
    printesc(441);
    break;
  case 22:
    printesc(442);
    break;
  case 23:
    printesc(443);
    break;
  case 24:
    printesc(444);
    break;
  case 25:
    printesc(445);
    break;
  case 26:
    printesc(446);
    break;
  case 27:
    printesc(447);
    break;
  case 28:
    printesc(448);
    break;
  case 29:
    printesc(449);
    break;
  case 30:
    printesc(450);
    break;
  case 31:
    printesc(451);
    break;
  case 32:
    printesc(452);
    break;
  case 33:
    printesc(453);
    break;
  case 34:
    printesc(454);
    break;
  case 35:
    printesc(455);
    break;
  case 36:
    printesc(456);
    break;
  case 37:
    printesc(457);
    break;
  case 38:
    printesc(458);
    break;
  case 39:
    printesc(459);
    break;
  case 40:
    printesc(460);
    break;
  case 41:
    printesc(461);
    break;
  case 42:
    printesc(462);
    break;
  case 43:
    printesc(463);
    break;
  case 44:
    printesc(464);
    break;
  case 45:
    printesc(465);
    break;
  case 46:
    printesc(466);
    break;
  case 47:
    printesc(467);
    break;
  case 48:
    printesc(468);
    break;
  case 49:
    printesc(469);
    break;
  case 50:
    printesc(470);
    break;
  case 51:
    printesc(471);
    break;
  case 52:
    printesc(472);
    break;
  case 53:
    printesc(473);
    break;
  case 54:
    printesc(474);
    break;
  default:
    print(475);
    break;
  }
}


/* §241 — fixdateandtime (TeX.p:1025) */
void fixdateandtime()
{
  systime = (12 * 60);
  sysday = 4;
  sysmonth = 7;
  sysyear = 1776;
  eqtb[time_code].cint = systime;
  eqtb[day_code].cint = sysday;
  eqtb[month_code].cint = sysmonth;
  eqtb[year_code].cint = sysyear;
  {
    time_t now = time(NULL);
    struct tm local_now;
#if defined(_POSIX_VERSION)
    localtime_r(&now, &local_now);
#else
    local_now = *localtime(&now);
#endif
    systime = local_now.tm_hour * 60 + local_now.tm_min;
    sysday = local_now.tm_mday;
    sysmonth = local_now.tm_mon + 1;
    sysyear = local_now.tm_year + 1900;
  }
}


/* §245 — begindiagnostic (TeX.p:1028) */
void begindiagnostic()
{
  oldsetting = selector;
  if ((eqtb[tracing_online_code].cint <= 0) && (selector == 19)) {
    {
      selector = (selector - 1);
      if (history == 0) {
        history = 1;
      }
    }
  }
}


/* §245 — enddiagnostic (TeX.p:1032) */
void enddiagnostic(int blankline)
{
  printnl(338);
  if (blankline) {
    println();
  }
  selector = oldsetting;
}


/* §247 — printlengthparam (TeX.p:1034) */
void printlengthparam(int n)
{
  switch (n) {
  case 0:
    printesc(478);
    break;
  case 1:
    printesc(479);
    break;
  case 2:
    printesc(480);
    break;
  case 3:
    printesc(481);
    break;
  case 4:
    printesc(482);
    break;
  case 5:
    printesc(483);
    break;
  case 6:
    printesc(484);
    break;
  case 7:
    printesc(485);
    break;
  case 8:
    printesc(486);
    break;
  case 9:
    printesc(487);
    break;
  case 10:
    printesc(488);
    break;
  case 11:
    printesc(489);
    break;
  case 12:
    printesc(490);
    break;
  case 13:
    printesc(491);
    break;
  case 14:
    printesc(492);
    break;
  case 15:
    printesc(493);
    break;
  case 16:
    printesc(494);
    break;
  case 17:
    printesc(495);
    break;
  case 18:
    printesc(496);
    break;
  case 19:
    printesc(497);
    break;
  case 20:
    printesc(498);
    break;
  default:
    print(499);
    break;
  }
}


/* §298 — printcmdchr (TeX.p:1041) */
void printcmdchr(uint8_t cmd, uint16_t chrcode)
{
  switch (cmd) {
  case 1:
    {
      print(557);
      print(chrcode);
    }
    break;
  case 2:
    {
      print(558);
      print(chrcode);
    }
    break;
  case 3:
    {
      print(559);
      print(chrcode);
    }
    break;
  case 6:
    {
      print(560);
      print(chrcode);
    }
    break;
  case 7:
    {
      print(561);
      print(chrcode);
    }
    break;
  case 8:
    {
      print(562);
      print(chrcode);
    }
    break;
  case 9:
    print(563);
    break;
  case 10:
    {
      print(564);
      print(chrcode);
    }
    break;
  case 11:
    {
      print(565);
      print(chrcode);
    }
    break;
  case 12:
    {
      print(566);
      print(chrcode);
    }
    break;
  case 75:
  case 76:
    if (chrcode < 2900) {
      printskipparam(chrcode - 2882);
    } else {
      if (chrcode < 3156) {
        {
          printesc(395);
          printint(chrcode - skip_base);
        }
      } else {
        {
          printesc(396);
          printint(chrcode - muskip_base);
        }
      }
    }
    break;
  case 72:
    if (chrcode >= 3422) {
      {
        printesc(407);
        printint(chrcode - 3422);
      }
    } else {
      switch (chrcode) {
      case 3413:
        printesc(398);
        break;
      case 3414:
        printesc(399);
        break;
      case 3415:
        printesc(400);
        break;
      case 3416:
        printesc(401);
        break;
      case 3417:
        printesc(402);
        break;
      case 3418:
        printesc(403);
        break;
      case 3419:
        printesc(404);
        break;
      case 3420:
        printesc(405);
        break;
      default:
        printesc(406);
        break;
      }
    }
    break;
  case 73:
    if (chrcode < 5318) {
      printparam(chrcode - int_base);
    } else {
      {
        printesc(476);
        printint(chrcode - count_base);
      }
    }
    break;
  case 74:
    if (chrcode < 5851) {
      printlengthparam(chrcode - dimen_base);
    } else {
      {
        printesc(500);
        printint(chrcode - dimen_reg_base);
      }
    }
    break;
  case 45:
    printesc(508);
    break;
  case 90:
    printesc(509);
    break;
  case 40:
    printesc(510);
    break;
  case 41:
    printesc(511);
    break;
  case 77:
    printesc(519);
    break;
  case 61:
    printesc(512);
    break;
  case 42:
    printesc(531);
    break;
  case 16:
    printesc(513);
    break;
  case 107:
    printesc(504);
    break;
  case 88:
    printesc(518);
    break;
  case 15:
    printesc(514);
    break;
  case 92:
    printesc(515);
    break;
  case 67:
    printesc(505);
    break;
  case 62:
    printesc(516);
    break;
  case 64:
    printesc(32);
    break;
  case 102:
    printesc(517);
    break;
  case 32:
    printesc(520);
    break;
  case 36:
    printesc(521);
    break;
  case 39:
    printesc(522);
    break;
  case 37:
    printesc(330);
    break;
  case 44:
    printesc(47);
    break;
  case 18:
    printesc(351);
    break;
  case 46:
    printesc(523);
    break;
  case 17:
    printesc(524);
    break;
  case 54:
    printesc(525);
    break;
  case 91:
    printesc(526);
    break;
  case 34:
    printesc(527);
    break;
  case 65:
    printesc(528);
    break;
  case 103:
    printesc(529);
    break;
  case 55:
    printesc(335);
    break;
  case 63:
    printesc(530);
    break;
  case 66:
    printesc(533);
    break;
  case 96:
    printesc(534);
    break;
  case 0:
    printesc(535);
    break;
  case 98:
    printesc(536);
    break;
  case 80:
    printesc(532);
    break;
  case 84:
    printesc(408);
    break;
  case 109:
    printesc(537);
    break;
  case 71:
    printesc(407);
    break;
  case 38:
    printesc(352);
    break;
  case 33:
    printesc(538);
    break;
  case 56:
    printesc(539);
    break;
  case 35:
    printesc(540);
    break;
  case 13:
    printesc(597);
    break;
  case 104:
    if (chrcode == 0) {
      printesc(629);
    } else {
      printesc(630);
    }
    break;
  case 110:
    switch (chrcode) {
    case 1:
      printesc(632);
      break;
    case 2:
      printesc(633);
      break;
    case 3:
      printesc(634);
      break;
    case 4:
      printesc(635);
      break;
    default:
      printesc(631);
      break;
    }
    break;
  case 89:
    if (chrcode == 0) {
      printesc(476);
    } else {
      if (chrcode == 1) {
        printesc(500);
      } else {
        if (chrcode == 2) {
          printesc(395);
        } else {
          printesc(396);
        }
      }
    }
    break;
  case 79:
    if (chrcode == 1) {
      printesc(669);
    } else {
      printesc(668);
    }
    break;
  case 82:
    if (chrcode == 0) {
      printesc(670);
    } else {
      printesc(671);
    }
    break;
  case 83:
    if (chrcode == 1) {
      printesc(672);
    } else {
      if (chrcode == 3) {
        printesc(673);
      } else {
        printesc(674);
      }
    }
    break;
  case 70:
    switch (chrcode) {
    case 0:
      printesc(675);
      break;
    case 1:
      printesc(676);
      break;
    case 2:
      printesc(677);
      break;
    case 3:
      printesc(678);
      break;
    default:
      printesc(679);
      break;
    }
    break;
  case 108:
    switch (chrcode) {
    case 0:
      printesc(735);
      break;
    case 1:
      printesc(736);
      break;
    case 2:
      printesc(737);
      break;
    case 3:
      printesc(738);
      break;
    case 4:
      printesc(739);
      break;
    default:
      printesc(740);
      break;
    }
    break;
  case 105:
    switch (chrcode) {
    case 1:
      printesc(758);
      break;
    case 2:
      printesc(759);
      break;
    case 3:
      printesc(760);
      break;
    case 4:
      printesc(761);
      break;
    case 5:
      printesc(762);
      break;
    case 6:
      printesc(763);
      break;
    case 7:
      printesc(764);
      break;
    case 8:
      printesc(765);
      break;
    case 9:
      printesc(766);
      break;
    case 10:
      printesc(767);
      break;
    case 11:
      printesc(768);
      break;
    case 12:
      printesc(769);
      break;
    case 13:
      printesc(770);
      break;
    case 14:
      printesc(771);
      break;
    case 15:
      printesc(772);
      break;
    case 16:
      printesc(773);
      break;
    default:
      printesc(757);
      break;
    }
    break;
  case 106:
    if (chrcode == 2) {
      printesc(774);
    } else {
      if (chrcode == 4) {
        printesc(775);
      } else {
        printesc(776);
      }
    }
    break;
  case 4:
    if (chrcode == 256) {
      printesc(898);
    } else {
      {
        print(902);
        print(chrcode);
      }
    }
    break;
  case 5:
    if (chrcode == 257) {
      printesc(899);
    } else {
      printesc(900);
    }
    break;
  case 81:
    switch (chrcode) {
    case 0:
      printesc(970);
      break;
    case 1:
      printesc(971);
      break;
    case 2:
      printesc(972);
      break;
    case 3:
      printesc(973);
      break;
    case 4:
      printesc(974);
      break;
    case 5:
      printesc(975);
      break;
    case 6:
      printesc(976);
      break;
    default:
      printesc(977);
      break;
    }
    break;
  case 14:
    if (chrcode == 1) {
      printesc(1026);
    } else {
      printesc(1025);
    }
    break;
  case 26:
    switch (chrcode) {
    case 4:
      printesc(1027);
      break;
    case 0:
      printesc(1028);
      break;
    case 1:
      printesc(1029);
      break;
    case 2:
      printesc(1030);
      break;
    default:
      printesc(1031);
      break;
    }
    break;
  case 27:
    switch (chrcode) {
    case 4:
      printesc(1032);
      break;
    case 0:
      printesc(1033);
      break;
    case 1:
      printesc(1034);
      break;
    case 2:
      printesc(1035);
      break;
    default:
      printesc(1036);
      break;
    }
    break;
  case 28:
    printesc(336);
    break;
  case 29:
    printesc(340);
    break;
  case 30:
    printesc(342);
    break;
  case 21:
    if (chrcode == 1) {
      printesc(1054);
    } else {
      printesc(1055);
    }
    break;
  case 22:
    if (chrcode == 1) {
      printesc(1056);
    } else {
      printesc(1057);
    }
    break;
  case 20:
    switch (chrcode) {
    case 0:
      printesc(409);
      break;
    case 1:
      printesc(1058);
      break;
    case 2:
      printesc(1059);
      break;
    case 3:
      printesc(965);
      break;
    case 4:
      printesc(1060);
      break;
    case 5:
      printesc(967);
      break;
    default:
      printesc(1061);
      break;
    }
    break;
  case 31:
    if (chrcode == 100) {
      printesc(1063);
    } else {
      if (chrcode == 101) {
        printesc(1064);
      } else {
        if (chrcode == 102) {
          printesc(1065);
        } else {
          printesc(1062);
        }
      }
    }
    break;
  case 43:
    if (chrcode == 0) {
      printesc(1081);
    } else {
      printesc(1080);
    }
    break;
  case 25:
    if (chrcode == 10) {
      printesc(1092);
    } else {
      if (chrcode == 11) {
        printesc(1091);
      } else {
        printesc(1090);
      }
    }
    break;
  case 23:
    if (chrcode == 1) {
      printesc(1094);
    } else {
      printesc(1093);
    }
    break;
  case 24:
    if (chrcode == 1) {
      printesc(1096);
    } else {
      printesc(1095);
    }
    break;
  case 47:
    if (chrcode == 1) {
      printesc(45);
    } else {
      printesc(349);
    }
    break;
  case 48:
    if (chrcode == 1) {
      printesc(1128);
    } else {
      printesc(1127);
    }
    break;
  case 50:
    switch (chrcode) {
    case 16:
      printesc(866);
      break;
    case 17:
      printesc(867);
      break;
    case 18:
      printesc(868);
      break;
    case 19:
      printesc(869);
      break;
    case 20:
      printesc(870);
      break;
    case 21:
      printesc(871);
      break;
    case 22:
      printesc(872);
      break;
    case 23:
      printesc(873);
      break;
    case 26:
      printesc(875);
      break;
    default:
      printesc(874);
      break;
    }
    break;
  case 51:
    if (chrcode == 1) {
      printesc(878);
    } else {
      if (chrcode == 2) {
        printesc(879);
      } else {
        printesc(1129);
      }
    }
    break;
  case 53:
    printstyle(chrcode);
    break;
  case 52:
    switch (chrcode) {
    case 1:
      printesc(1148);
      break;
    case 2:
      printesc(1149);
      break;
    case 3:
      printesc(1150);
      break;
    case 4:
      printesc(1151);
      break;
    case 5:
      printesc(1152);
      break;
    default:
      printesc(1147);
      break;
    }
    break;
  case 49:
    if (chrcode == 30) {
      printesc(876);
    } else {
      printesc(877);
    }
    break;
  case 93:
    if (chrcode == 1) {
      printesc(1171);
    } else {
      if (chrcode == 2) {
        printesc(1172);
      } else {
        printesc(1173);
      }
    }
    break;
  case 97:
    if (chrcode == 0) {
      printesc(1174);
    } else {
      if (chrcode == 1) {
        printesc(1175);
      } else {
        if (chrcode == 2) {
          printesc(1176);
        } else {
          printesc(1177);
        }
      }
    }
    break;
  case 94:
    if (chrcode != 0) {
      printesc(1192);
    } else {
      printesc(1191);
    }
    break;
  case 95:
    switch (chrcode) {
    case 0:
      printesc(1193);
      break;
    case 1:
      printesc(1194);
      break;
    case 2:
      printesc(1195);
      break;
    case 3:
      printesc(1196);
      break;
    case 4:
      printesc(1197);
      break;
    case 5:
      printesc(1198);
      break;
    default:
      printesc(1199);
      break;
    }
    break;
  case 68:
    {
      printesc(513);
      printhex(chrcode);
    }
    break;
  case 69:
    {
      printesc(524);
      printhex(chrcode);
    }
    break;
  case 85:
    if (chrcode == 3983) {
      printesc(415);
    } else {
      if (chrcode == 5007) {
        printesc(419);
      } else {
        if (chrcode == 4239) {
          printesc(416);
        } else {
          if (chrcode == 4495) {
            printesc(417);
          } else {
            if (chrcode == 4751) {
              printesc(418);
            } else {
              printesc(477);
            }
          }
        }
      }
    }
    break;
  case 86:
    printsize(chrcode - 3935);
    break;
  case 99:
    if (chrcode == 1) {
      printesc(953);
    } else {
      printesc(941);
    }
    break;
  case 78:
    if (chrcode == 0) {
      printesc(1217);
    } else {
      printesc(1218);
    }
    break;
  case 87:
    {
      print(1226);
      slowprint(fontname[chrcode]);
      if (fontsize[chrcode] != fontdsize[chrcode]) {
        {
          print(741);
          printscaled(fontsize[chrcode]);
          print(397);
        }
      }
    }
    break;
  case 100:
    switch (chrcode) {
    case 0:
      printesc(274);
      break;
    case 1:
      printesc(275);
      break;
    case 2:
      printesc(276);
      break;
    default:
      printesc(1227);
      break;
    }
    break;
  case 60:
    if (chrcode == 0) {
      printesc(1229);
    } else {
      printesc(1228);
    }
    break;
  case 58:
    if (chrcode == 0) {
      printesc(1230);
    } else {
      printesc(1231);
    }
    break;
  case 57:
    if (chrcode == 4239) {
      printesc(1237);
    } else {
      printesc(1238);
    }
    break;
  case 19:
    switch (chrcode) {
    case 1:
      printesc(1240);
      break;
    case 2:
      printesc(1241);
      break;
    case 3:
      printesc(1242);
      break;
    default:
      printesc(1239);
      break;
    }
    break;
  case 101:
    print(1249);
    break;
  case 111:
    print(1250);
    break;
  case 112:
    printesc(1251);
    break;
  case 113:
    printesc(1252);
    break;
  case 114:
    {
      printesc(1171);
      printesc(1252);
    }
    break;
  case 115:
    printesc(1253);
    break;
  case 59:
    switch (chrcode) {
    case 0:
      printesc(1285);
      break;
    case 1:
      printesc(594);
      break;
    case 2:
      printesc(1286);
      break;
    case 3:
      printesc(1287);
      break;
    case 4:
      printesc(1288);
      break;
    case 5:
      printesc(1289);
      break;
    default:
      print(1290);
      break;
    }
    break;
  default:
    print(567);
    break;
  }
}
