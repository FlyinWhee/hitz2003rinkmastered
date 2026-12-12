/* Xbox ADPCM (WAVE_FORMAT 0x0069) -> 16-bit PCM WAV, for the SPEECHMAN banks.
   usage: xadpcm <bank.dat> <joblist>   joblist lines: "<offset> <out.wav>"
   Each job is one RIFF/WAVE clip at <offset> in the bank. Blocks are 36 bytes per channel:
   int16 predictor, u8 step index, u8 pad, 32 bytes of nibbles (low first) = 65 samples. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
static const int steps[89]={7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int idxt[16]={-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8};
static int16_t nib(int n,int*pred,int*idx){int s=steps[*idx],d=s>>3;if(n&4)d+=s;if(n&2)d+=s>>1;if(n&1)d+=s>>2;
 if(n&8)*pred-=d;else *pred+=d;if(*pred>32767)*pred=32767;if(*pred<-32768)*pred=-32768;
 *idx+=idxt[n];if(*idx<0)*idx=0;if(*idx>88)*idx=88;return(int16_t)*pred;}
static void put32(FILE*f,uint32_t v){fwrite(&v,4,1,f);} static void put16(FILE*f,uint16_t v){fwrite(&v,2,1,f);}
int main(int argc,char**argv){
 if(argc<3){fprintf(stderr,"usage: xadpcm bank.dat joblist\n");return 2;}
 FILE*b=fopen(argv[1],"rb"),*j=fopen(argv[2],"r"); if(!b||!j){perror("open");return 1;}
 char line[2048]; long long off; char out[1800]; int done=0,bad=0;
 while(fgets(line,sizeof line,j)){
  if(sscanf(line,"%lld %1799[^\r\n]",&off,out)!=2)continue;
  uint8_t hdr[12]; _fseeki64(b,off,SEEK_SET); fread(hdr,1,12,b);
  if(memcmp(hdr,"RIFF",4)||memcmp(hdr+8,"WAVE",4)){fprintf(stderr,"no RIFF at %lld\n",off);bad++;continue;}
  uint32_t rsz=*(uint32_t*)(hdr+4); uint8_t*r=malloc(rsz+8); _fseeki64(b,off,SEEK_SET); fread(r,1,rsz+8,b);
  uint32_t p=12,ch=1,rate=22050,ba=36,nfact=0,dsz=0; uint8_t*data=0;
  while(p+8<=rsz+8){uint32_t cs=*(uint32_t*)(r+p+4); uint8_t*c=r+p+8;
   if(!memcmp(r+p,"fmt ",4)){ch=*(uint16_t*)(c+2);rate=*(uint32_t*)(c+4);ba=*(uint16_t*)(c+12);}
   else if(!memcmp(r+p,"fact",4))nfact=*(uint32_t*)c; else if(!memcmp(r+p,"data",4)){data=c;dsz=cs;}
   p+=8+cs+(cs&1);}
  if(!data||ch!=1){fprintf(stderr,"skip %lld ch=%u\n",off,ch);free(r);bad++;continue;}
  uint32_t nb=dsz/ba,spb=(ba-4)*2+1,ns=nb*spb; if(nfact&&nfact<ns)ns=nfact;
  int16_t*pcm=malloc((size_t)nb*spb*2); uint32_t k=0;
  for(uint32_t bi=0;bi<nb;bi++){uint8_t*q=data+bi*ba;int pred=*(int16_t*)q,idx=q[2];if(idx>88)idx=88;pcm[k++]=(int16_t)pred;
   for(uint32_t i=4;i<ba;i++){pcm[k++]=nib(q[i]&15,&pred,&idx);pcm[k++]=nib(q[i]>>4,&pred,&idx);}}
  FILE*o=fopen(out,"wb"); if(!o){perror(out);free(r);free(pcm);bad++;continue;}
  fwrite("RIFF",1,4,o);put32(o,36+ns*2);fwrite("WAVEfmt ",1,8,o);put32(o,16);put16(o,1);put16(o,1);put32(o,rate);put32(o,rate*2);put16(o,2);put16(o,16);
  fwrite("data",1,4,o);put32(o,ns*2);fwrite(pcm,2,ns,o);fclose(o);free(r);free(pcm);done++;}
 printf("decoded %d, failed %d\n",done,bad);return bad?1:0;}
