#define _GNU_SOURCE
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/uio.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static int fetch(int pid,uintptr_t address,void *data,size_t size){struct iovec local={data,size},remote={(void*)address,size};return process_vm_readv(pid,&local,1,&remote,1,0)==(ssize_t)size;}
int main(int argc,char **argv){
 if(argc!=2)return 2;int pid=atoi(argv[1]);if(ptrace(PTRACE_ATTACH,pid,0,0)){perror("attach");return 3;}int status;waitpid(pid,&status,__WALL);
 uint64_t regs[34]={0};struct iovec io={regs,sizeof(regs)};int error=ptrace(PTRACE_GETREGSET,pid,(void*)1,&io);if(error){perror("registers");ptrace(PTRACE_DETACH,pid,0,0);return 4;}
 printf("tid=%d pc=%#lx lr=%#lx sp=%#lx fp=%#lx\n",pid,regs[32],regs[30],regs[31],regs[29]);
 uintptr_t fp=regs[29],words[2];for(int i=0;i<65;i++){if(!fp||!fetch(pid,fp,words,sizeof(words)))break;printf("  %#lx\n",words[1]);if(words[0]<=fp||words[0]-fp>16*1024*1024)break;fp=words[0];}
 uintptr_t scan[1024];if(fetch(pid,regs[31],scan,sizeof(scan)))for(int i=0;i<1024;i++)if(scan[i]>0x5000000000UL&&scan[i]<0x8000000000UL)printf("scan+%x=%#lx\n",i*8,scan[i]);
 ptrace(PTRACE_DETACH,pid,0,0);return 0;
}
