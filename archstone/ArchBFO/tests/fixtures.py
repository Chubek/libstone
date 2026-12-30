"""Independent struct-packed fixtures; no ArchBFO writer used."""
import struct,sys,pathlib
out=pathlib.Path(sys.argv[1]);out.mkdir(exist_ok=True)
def write(n,b): (out/n).write_bytes(b)
def pack(b,off,fmt,*args): struct.pack_into(fmt,b,off,*args)
for bits in (32,64):
 for en in ('le','be'):
  e='<' if en=='le' else '>';x=bits==64
  h,sh=(64,64) if x else (52,40);data=b'ABCD';names=b'\0.text\0.shstrtab\0'
  table=(h+len(data)+len(names)+7)&~7;b=bytearray(table+3*sh);b[:16]=bytes([127,69,76,70,2 if x else 1,1 if en=='le' else 2,1]+[0]*9)
  pack(b,16,e+('HHIQQQIHHHHHH' if x else 'HHIIIIIHHHHHH'),1,62 if x else 3,1,0,0,table,0,h,56 if x else 32,0,sh,3,2)
  b[h:h+4]=data;b[h+4:h+4+len(names)]=names
  fmt=e+('IIQQQQIIQQ' if x else 'IIIIIIIIII')
  pack(b,table+sh,fmt,1,1,6,0,h,4,0,0,4,0);pack(b,table+2*sh,fmt,7,3,0,0,h+4,len(names),0,0,1,0)
  write(f'elf{bits}{en}',b)
  # Thin Mach-O with LC_SEGMENT[_64], one section and LC_SYMTAB.
  h,seg,sec,ns=(32,72,80,16) if x else (28,56,68,12)
  cmds=seg+sec+24;payload=h+cmds;nlist=payload+4;strings=nlist+ns;b=bytearray(strings+5)
  pack(b,0,e+'IIIIIII',0xfeedfacf if x else 0xfeedface,0x1000007 if x else 7,3,1,2,cmds,0)
  pack(b,h,e+'II',25 if x else 1,seg+sec);b[h+8:h+14]=b'__TEXT'
  pack(b,h+24,e+('QQQQIIII' if x else 'IIIIIIII'),0,4,payload,4,7,5,1,0)
  off=h+seg;b[off:off+6]=b'__text';b[off+16:off+22]=b'__TEXT'
  pack(b,off+32,e+('QQIIIIIIII' if x else 'IIIIIIIII'),0,4,payload,2,0,0,0,0,0,*([0] if x else []))
  pack(b,h+seg+sec,e+'IIIIII',2,24,nlist,1,strings,5)
  b[payload:payload+4]=data;pack(b,nlist,e+('IBBHQ' if x else 'IBBHI'),1,15,1,0,0);b[strings:]=b'\0foo\0'
  write(f'macho{bits}{en}',b)
for bits in (32,64):
 for pe in (False,True):
  optsize=(240 if bits==64 else 224) if pe else 0;coff=68 if pe else 0;section=coff+20+optsize;payload=section+40;symbol=payload+4
  b=bytearray(symbol+18+4)
  if pe:
   b[:2]=b'MZ';pack(b,60,'<I',64);b[64:68]=b'PE\0\0';pack(b,coff+20,'<H',0x20b if bits==64 else 0x10b)
  pack(b,coff,'<HHIIIHH',0x8664 if bits==64 else 0x14c,1,0,symbol,1,optsize,0)
  b[section:section+5]=b'.text';pack(b,section+8,'<IIIIIIHHI',4,0,4,payload,0,0,0,0,0x60000020)
  b[payload:payload+4]=b'ABCD';b[symbol:symbol+3]=b'foo';pack(b,symbol+8,'<IHHBB',0,1,0x20,2,0);pack(b,symbol+18,'<I',4)
  write(('pe' if pe else 'coff')+str(bits),b)
for bits in (32,64):
 h,sh=(20,40) if bits==32 else (24,72);payload=h+sh;b=bytearray(payload+4)
 pack(b,0,'>HH',0x1df if bits==32 else 0x1f7,1);b[h:h+5]=b'.text'
 pack(b,h+8,'>IIIIIIHHI' if bits==32 else '>QQQQQQIII',0,0,4,payload,0,0,0,0,0x20);b[payload:]=b'ABCD';write('xcoff'+str(bits),b)
for en,magic,fmt in [('little',0x162,'<'),('big',0x160,'>')]:
 b=bytearray(64);pack(b,0,fmt+'HH',magic,1);b[20:25]=b'.text';pack(b,28,fmt+'IIIIIIHHI',0,0,4,60,0,0,0,0,0x20);b[60:]=b'ABCD';write('ecoff_'+en,b)
for bits in (32,64):
 h=8+(20 if bits==32 else 32);b=bytearray(h+4);pack(b,0,'>II',0xcafebabe if bits==32 else 0xcafebabf,1)
 if bits==32:pack(b,8,'>IIIII',7,3,h,4,2)
 else:pack(b,8,'>IIQQII',7,3,h,4,3,0)
 b[h:]=b'ABCD';write('fat_macho'+('64' if bits==64 else ''),b)
b=bytearray(512);pack(b,0,'<IIIIIIII',0x0a324655,0x9e5d5157,0,0x1000,4,0,1,0);b[32:36]=b'ABCD';pack(b,508,'<I',0x0ab16f30);write('uf2',b)
b=bytearray(84);pack(b,0,'<HHBBHIIQ',0x5a56,0x8664,1,10,40,0,0,0);b[40:45]=b'.text';pack(b,48,'<IIIIIIHHI',4,0,4,80,0,0,0,0,0x20);b[80:]=b'ABCD';write('uefi_te',b)
b=bytearray(36);pack(b,0,'<IIIIIIII',263|(100<<16),4,0,0,0,0,0,0);b[32:]=b'ABCD';write('aout_i386',b)
write('raw',b'ABCD')
write('wasm',b'\0asm\1\0\0\0\0\x04ABCD')
header=b'member/         '+b'0           '+b'0     '+b'0     '+b'100644  '+b'4         '+b'`\n'
assert len(header)==60
write('ar',b'!<arch>\n'+header+b'ABCD')
write('goff',b'\x03\xf0\0'+b'ABCD'+bytes(73))
payload=bytes([0x80,5,0])+b'ABCD';write('omf',payload+bytes([(-sum(payload))&255]))
body=bytes([4,0,0,0])+b'ABCD';write('ihex',b':'+(body+bytes([(-sum(body))&255])).hex().upper().encode()+b'\n:00000001FF\n')
body=bytes([7,0,0])+b'ABCD';write('srec',b'S1'+(body+bytes([(255-sum(body))&255])).hex().upper().encode()+b'\nS9030000FC\n')
