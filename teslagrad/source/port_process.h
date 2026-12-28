#pragma once
#include <stdio.h>
#include <string.h>
#include <unistd.h>
/* A loader invocation keeps ld-linux at argv[0]. Check the complete argument
 * vector and the working directory, also rejecting a recycled process ID. */
static int portcompat_game_process(int pid,const char *root,const char *host){
 if(pid<=1||!root||!*root)return 0;
 char path[80],cwd[4096],args[8192];
 snprintf(path,sizeof(path),"/proc/%d/cwd",pid);
 ssize_t length=readlink(path,cwd,sizeof(cwd)-1);
 if(length<=0||length>=(ssize_t)sizeof(cwd)-1)return 0;
 cwd[length]=0;if(strcmp(cwd,root))return 0;
 snprintf(path,sizeof(path),"/proc/%d/cmdline",pid);
 FILE *file=fopen(path,"rb");if(!file)return 0;
 size_t size=fread(args,1,sizeof(args)-1,file);fclose(file);args[size]=0;
 for(size_t at=0;at<size;){
  size_t count=strnlen(args+at,size-at);
  if(count==size-at)return 0;
  const char *leaf=strrchr(args+at,'/');leaf=leaf?leaf+1:args+at;
  size_t next=at+count+1;
  if(!strcmp(leaf,host)&&next<size&&strnlen(args+next,size-next)<size-next&&!strcmp(args+next,root))return 1;
  at=next;
 }
 return 0;
}
