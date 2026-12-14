#define MULIB_IMPL_QRCODE
#include "mulib-qrcode.h"
#include <stdio.h>
int main(void){uint8_t grid[MULIB_QR_MAX_MODULES];int n;const uint8_t msg[]="Hello Millstone";if(!mulib_qr_encode(msg,sizeof(msg)-1,0,MULIB_QR_M,-1,grid,sizeof grid,&n))return 1;printf("P1\n%d %d\n",n+8,n+8);for(int y=-4;y<n+4;y++){for(int x=-4;x<n+4;x++)printf("%d ",x>=0&&y>=0&&x<n&&y<n?grid[y*n+x]:0);putchar('\n');}return 0;}
