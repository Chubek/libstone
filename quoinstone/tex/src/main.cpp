#include "engine.hpp"

int main(int argc, char *argv[])
{
  tex_runtime_set_arguments(argc, argv);
  if (argc > 1 && strcmp(argv[1], "--dvi-to-postscript") == 0) {
    if (argc == 4) return convert_dvi_file(argv[2], argv[3]);
    fprintf(stderr, "usage: tex82ps --dvi-to-postscript INPUT.dvi OUTPUT.ps\n");
    return 2;
  }
  tex_parse_options();
  int tex_jump_label = setjmp(tex_exit_environment);
  tex_exit_environment_ready = true;
  if (tex_jump_label == 9998) goto close_and_terminate;
  if (tex_jump_label == 9999) goto exit_now;
  history = 3;
  rewrite(&(termout), "TTY:", "/O");
  if (readyalready == 314159) {
    goto resume;
  }
  bad = 0;
  if ((halferrorline < 30) || (halferrorline > (errorline - 15))) {
    bad = 1;
  }
  if (maxprintline < 60) {
    bad = 2;
  }
  if ((dvibufsize % 8) != 0) {
    bad = 3;
  }
  if (1100 > 30000) {
    bad = 4;
  }
  if (1777 > 2100) {
    bad = 5;
  }
  if (maxinopen >= 128) {
    bad = 6;
  }
  if (30000 < 267) {
    bad = 7;
  }
  if ((memmin != 0) || (memmax != 30000)) {
    bad = 10;
  }
  if ((memmin > 0) || (memmax < 30000)) {
    bad = 10;
  }
  if ((0 > 0) || (255 < 127)) {
    bad = 11;
  }
  if ((0 > 0) || (65535 < 32767)) {
    bad = 12;
  }
  if ((0 < 0) || (255 > 65535)) {
    bad = 13;
  }
  if (((memmin < 0) || (memmax >= 65535)) || (((-0) - memmin) > 65536)) {
    bad = 14;
  }
  if ((0 < 0) || (fontmax > 255)) {
    bad = 15;
  }
  if (fontmax > 256) {
    bad = 16;
  }
  if ((savesize > 65535) || (maxstrings > 65535)) {
    bad = 17;
  }
  if (bufsize > 65535) {
    bad = 18;
  }
  if (255 < 255) {
    bad = 19;
  }
  if (6976 > 65535) {
    bad = 21;
  }
  if (20 > filenamesize) {
    bad = 31;
  }
  if ((2 * 65535) < (30000 - memmin)) {
    bad = 41;
  }
  if (bad > 0) {
    {
      tex_text_write_string(&(termout), "Ouch---my internal constants have been clobbered!");
      tex_text_write_string(&(termout), "---case ");
      tex_text_write_int(&(termout), bad, 1);
      tex_text_newline(&(termout));
      goto exit_now;
    }
  }
  initialize();
  if (!getstringsstarted()) {
    goto exit_now;
  }
  initprim();
  initstrptr = strptr;
  initpoolptr = poolptr;
  fixdateandtime();
  readyalready = 314159;
  resume:
  selector = 17;
  tally = 0;
  termoffset = 0;
  fileoffset = 0;
  tex_text_write_string(&(termout), "This is TeX82PS (based on TeX 3.141592653)");
  if (formatident == 0) {
    tex_text_write_string(&(termout), " (no format preloaded)");
    tex_text_newline(&(termout));
  } else {
    {
      slowprint(formatident);
      println();
    }
  }
  flush_output(termout);
  jobname = 0;
  nameinprogress = 0;
  logopened = 0;
  outputfilename = 0;
  {
    {
      inputptr = 0;
      maxinstack = 0;
      inopen = 0;
      openparens = 0;
      maxbufstack = 0;
      paramptr = 0;
      maxparamstack = 0;
      first = bufsize;
      do {
        buffer[first] = 0;
        first = (first - 1);
      } while (!(first == 0));
      scannerstatus = 0;
      warningindex = 0;
      first = 1;
      curinput.statefield = 33;
      curinput.startfield = 1;
      curinput.indexfield = 0;
      line = 0;
      curinput.namefield = 0;
      forceeof = 0;
      alignstate = 1000000;
      if (!initterminal()) {
        goto exit_now;
      }
      curinput.limitfield = last;
      first = (last + 1);
    }
    if ((formatident == 0) || (buffer[curinput.locfield] == 38)) {
      {
        if (formatident != 0) {
          initialize();
        }
        if (!openfmtfile()) {
          goto exit_now;
        }
        if (!loadfmtfile()) {
          {
            wclose(&(fmtfile));
            goto exit_now;
          }
        }
        wclose(&(fmtfile));
        while ((curinput.locfield < curinput.limitfield) && (buffer[curinput.locfield] == 32)) {
          curinput.locfield = (curinput.locfield + 1);
        }
      }
    }
    if ((eqtb[end_line_char_code].cint < 0) || (eqtb[end_line_char_code].cint > 255)) {
      curinput.limitfield = (curinput.limitfield - 1);
    } else {
      buffer[curinput.limitfield] = eqtb[end_line_char_code].cint;
    }
    fixdateandtime();
    magicoffset = (strstart[str_math_spacing] - (9 * 16));
    if (tex_requested_interaction >= 0) {
      interaction = tex_requested_interaction;
    }
    if (interaction == 0) {
      selector = 16;
    } else {
      selector = 17;
    }
    if ((curinput.locfield < curinput.limitfield) && (eqtb[cat_code_base + buffer[curinput.locfield]].hh.rh != 0)) {
      startinput();
    }
  }
  history = 0;
  maincontrol();
  finalcleanup();
  close_and_terminate:
  closefilesandterminate();
  exit_now:
  aclose(&termin);
  readyalready = 0;
  return history == 0 ? 0 : 1;
}
