/* Keep RAM pressure from freezing the whole handheld during an asset load. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <time.h>
#include "port_process.h"
static int same_game(int pid,const char *root){return portcompat_game_process(pid,root,"unity6-gles3");}
int main(int argc,char **argv){
 if(argc!=3)return 2;int pid=atoi(argv[1]),low=0,critical=0;struct timespec interval={0,25000000};
 for(int i=0;i<400&&!same_game(pid,argv[2]);i++){if(kill(pid,0))return 0;nanosleep(&interval,NULL);}
 fprintf(stderr,"[teslagrad/memory] guardian started for pid=%d\n",pid);
 while(same_game(pid,argv[2])){
  FILE *f=fopen("/proc/meminfo","r");unsigned long available=0,swapfree=0;char line[128];
  if(f){while(fgets(line,sizeof(line),f)){sscanf(line,"MemAvailable: %lu kB",&available);sscanf(line,"SwapFree: %lu kB",&swapfree);}fclose(f);}
  unsigned long threshold=swapfree>131072?98304:131072;
  low=available && available<threshold?low+1:0;
  critical=available && available<65536?critical+1:0;
  /* Allow a brief reclaim burst when compressed reserve is still plentiful;
   * keep a separate fast stop for genuinely critical physical pressure. */
  if(low>=(swapfree>131072?10:4)||critical>=2){
   fprintf(stderr,"[teslagrad/memory] stopping game at %lu KiB available to preserve console responsiveness\n",available);
   if(same_game(pid,argv[2]))kill(pid,SIGKILL);return 10;
  }
  nanosleep(&interval,NULL);
 }
 return 0;
}
