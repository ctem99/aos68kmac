// sim base.bin cases.bin out.bin: each case is 24 big-endian words (blitref.py REGS, 3 unused); out: per case crc32 of the 256 KB,
// A,B,C,D pointers, zero, bus clocks. sim ... N writes case N's memory to dump.bin
#include "Vtop.h"
#include "Vtop___024root.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <zlib.h>
static const unsigned SZ=262144;
static std::vector<unsigned char> rd(const char*p){FILE*f=fopen(p,"rb");std::vector<unsigned char>v;int c;char b[65536];size_t n;while((n=fread(b,1,65536,f))>0)v.insert(v.end(),b,b+n);fclose(f);return v;}
int main(int ac,char**av){
 auto base=rd(av[1]),cs=rd(av[2]);FILE*o=fopen(av[3],"wb");int only=ac>4?atoi(av[4]):-1;
 std::vector<unsigned char>m(SZ);Vtop*t=new Vtop;
 auto edge=[&](){t->clk=0;t->eval();unsigned a=(t->adr<<1)&(SZ-1);t->mem_q=m[a]<<8|m[a+1];t->eval();
   if(t->ack&&t->we){m[a]=t->dout>>8;m[a+1]=t->dout&255;}t->clk=1;t->eval();};
 t->reset=1;t->wr_reg=0xFF;t->wr_dat=0;edge();edge();t->reset=0;
 auto wr=[&](int r,int v){t->wr_reg=r>>1;t->wr_dat=v;edge();t->wr_reg=0xFF;t->wr_dat=0;};
 int n=cs.size()/48;
 for(int i=0;i<n;i++){ if(only>=0&&i!=only)continue;
  m=base;unsigned short w[24];for(int k=0;k<24;k++)w[k]=cs[i*48+2*k]<<8|cs[i*48+2*k+1];
  // con0 con1 fwm lwm adat bdat cdat apt(2) bpt(2) cpt(2) dpt(2) amod bmod cmod dmod h w
  wr(0x40,w[0]);wr(0x42,w[1]);wr(0x44,w[2]);wr(0x46,w[3]);wr(0x74,w[4]);wr(0x72,w[5]);wr(0x70,w[6]);
  wr(0x50,w[7]);wr(0x52,w[8]);wr(0x4c,w[9]);wr(0x4e,w[10]);wr(0x48,w[11]);wr(0x4a,w[12]);wr(0x54,w[13]);wr(0x56,w[14]);
  wr(0x64,w[15]);wr(0x62,w[16]);wr(0x60,w[17]);wr(0x66,w[18]);wr(0x5c,w[19]);wr(0x5e,w[20]);
  unsigned clk=0;do{edge();clk++;}while((t->busy||t->active)&&clk<4000000);edge();edge();
  unsigned r[7];r[0]=crc32(0,m.data(),SZ);
  auto&R=*t->rootp;auto&h=R.top__DOT__b__DOT__address_generator_1__DOT__bltpth;auto&l=R.top__DOT__b__DOT__address_generator_1__DOT__bltptl;
  auto p=[&](int c){return ((unsigned)h[c]<<16)|((unsigned)l[c]<<1);};
  r[1]=p(2);r[2]=p(1);r[3]=p(0);r[4]=p(3);r[5]=t->zero;r[6]=clk;fwrite(r,4,7,o);
  if(only>=0){FILE*d=fopen("dump.bin","wb");fwrite(m.data(),1,SZ,d);fclose(d);}
 }
 fclose(o);return 0;}
