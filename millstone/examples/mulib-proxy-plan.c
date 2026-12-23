/* Print a candidate transaction. This example never runs nft. */
#define _GNU_SOURCE
#define MULIB_IMPL_NFT
#include "mulib-nft.h"

int main(void)
{
  char rules[512];
  int n=mulib_nft_script(rules,sizeof rules,MULIB_NFT_TPROXY,71,443,15001,71,0);
  if (n<0) return 1;
  return fputs(rules,stdout)==EOF;
}
