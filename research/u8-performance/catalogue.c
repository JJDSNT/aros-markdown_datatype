/* Where the time of the font catalogue goes, in a guest just booted: listing,
 * opening, reading. Built with the AROS compiler against src/amdt_fontinfo.c,
 * run as the first program; two passes, the second with everything cached. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include "amdt_fontinfo.h"
static double now(void){struct timeval t;gettimeofday(&t,NULL);return t.tv_sec+t.tv_usec/1e6;}
static int rd(void *c,uint32_t o,void *b,uint32_t n){BPTR f=(BPTR)c;return Seek(f,o,OFFSET_BEGINNING)>=0&&Read(f,b,n)==(LONG)n;}
static char names[200][108]; static int count;
int main(void){
  struct FileInfoBlock *fib=AllocDosObject(DOS_FIB,NULL); BPTR l=Lock("FONTS:TrueType",SHARED_LOCK); double t; int i,pass;
  t=now(); Examine(l,fib); while(ExNext(l,fib)&&count<200){int n=strlen(fib->fib_FileName); if(n>4&&!Stricmp(fib->fib_FileName+n-4,".ttf")) strcpy(names[count++],fib->fib_FileName);} 
  printf("list %d files %.1f ms\n",count,(now()-t)*1e3); UnLock(l);
  for(pass=0;pass<2;pass++){
  t=now(); for(i=0;i<count;i++){char p[256];BPTR f;strcpy(p,"FONTS:TrueType");AddPart(p,names[i],256);f=Open(p,MODE_OLDFILE);if(f)Close(f);} printf("open+close %.1f ms\n",(now()-t)*1e3);
  t=now(); for(i=0;i<count;i++){char p[256];BPTR f;unsigned char h[12+16*40];strcpy(p,"FONTS:TrueType");AddPart(p,names[i],256);f=Open(p,MODE_OLDFILE);if(f){Read(f,h,sizeof h);Close(f);}} printf("open+dir %.1f ms\n",(now()-t)*1e3);
  t=now(); for(i=0;i<count;i++){char p[256];BPTR f;LONG s;amdt_font_info in;strcpy(p,"FONTS:TrueType");AddPart(p,names[i],256);f=Open(p,MODE_OLDFILE);if(f){Seek(f,0,OFFSET_END);s=Seek(f,0,OFFSET_BEGINNING);if(amdt_font_info_read(rd,(void*)f,s,&in)==AMDT_OK)amdt_font_info_clear(&in);Close(f);}} printf("full read %.1f ms\n",(now()-t)*1e3);
  t=now(); for(i=0;i<count;i++){char p[256];BPTR f;LONG s;strcpy(p,"FONTS:TrueType");AddPart(p,names[i],256);f=Open(p,MODE_OLDFILE);if(f){Seek(f,0,OFFSET_END);s=Seek(f,0,OFFSET_BEGINNING);(void)s;Close(f);}} printf("open+size %.1f ms\n",(now()-t)*1e3);
  }
  return 0;}
