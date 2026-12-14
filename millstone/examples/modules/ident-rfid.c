#define MULIB_IMPL_RFID
#include "mulib-rfid.h"
#include <stdio.h>
int main(void){uint8_t frame[13];size_t n;if(!mulib_rfid_v_inventory(NULL,0,frame,sizeof frame,&n))return 1;for(size_t i=0;i<n;i++)printf("%02X%s",(unsigned)frame[i],i+1==n?"\n":" ");return 0;}
