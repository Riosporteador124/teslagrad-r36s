#define _GNU_SOURCE
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/uio.h>
#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
struct Registers {uint64_t x[31],sp,pc,pstate;};
int main(int argc,char **argv){
 if(argc<2)return 2;
 alarm(6);
 for(int i=1;i<argc;i++)if(ptrace(PTRACE_SEIZE,atoi(argv[i]),0,0)<0)return 3;
 for(int k=0;k<100;k++){
  for(int i=1;i<argc;i++){
   int tid=atoi(argv[i]),status;if(ptrace(PTRACE_INTERRUPT,tid,0,0)<0)continue;
   int waited;do{waited=waitpid(tid,&status,__WALL);}while(waited<0&&errno==EINTR);
   if(waited!=tid||!WIFSTOPPED(status))continue;
   struct Registers r={0};struct iovec io={&r,sizeof(r)};
   if(!ptrace(PTRACE_GETREGSET,tid,(void*)NT_PRSTATUS,&io))
    printf("%d %llx %llx\n",tid,(unsigned long long)r.pc,(unsigned long long)r.x[30]);
   int signal=(status>>16)==PTRACE_EVENT_STOP?0:WSTOPSIG(status);
   ptrace(PTRACE_CONT,tid,0,signal);
  }
  usleep(17000);
 }
 for(int i=1;i<argc;i++){
  int tid=atoi(argv[i]),status;if(ptrace(PTRACE_INTERRUPT,tid,0,0)<0)continue;
  int waited;do{waited=waitpid(tid,&status,__WALL);}while(waited<0&&errno==EINTR);
  if(waited==tid&&WIFSTOPPED(status)){
   int signal=(status>>16)==PTRACE_EVENT_STOP?0:WSTOPSIG(status);
   ptrace(PTRACE_DETACH,tid,0,signal);
  }
 }
 return 0;
}
