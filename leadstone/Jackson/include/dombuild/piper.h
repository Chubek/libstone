#ifndef DOMBUILD_PIPER_H
#define DOMBUILD_PIPER_H

#ifdef __cplusplus
extern "C" {
#endif

/* argv contains Piper arguments (install, list, ...), without the program name. */
int dombuild_piper_main(int argc, const char *const *argv);

#ifdef __cplusplus
}
#endif

#endif
