#pragma once
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/auxv.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
/* Only the SHA-pinned unity6 host family with these executable prefixes.
 * A private ld-linux launch must not be identified through /proc/self/exe. */
static int portcompat_host_prefix(const struct dl_phdr_info *info,uintptr_t at,const unsigned char expected[16]){
 for(ElfW(Half) i=0;i<info->dlpi_phnum;i++){
  const ElfW(Phdr)*p=info->dlpi_phdr+i;
  if(p->p_type!=PT_LOAD||(p->p_flags&(PF_R|PF_X))!=(PF_R|PF_X))continue;
  if(at>=p->p_vaddr&&at+16<=p->p_vaddr+p->p_memsz)
   return !memcmp((const void*)(info->dlpi_addr+at),expected,16);
 }
 return 0;
}
static int portcompat_host_match(const struct dl_phdr_info *info,uintptr_t *address){
 const char *name=info->dlpi_name,*leaf=name?strrchr(name,'/'):NULL;leaf=leaf?leaf+1:name;
 if(name&&*name&&(!leaf||strcmp(leaf,"unity6-gles3")))return 0;
 static const unsigned char dispatch[]={0xff,0x83,0x09,0xd1,0xfd,0x7b,0x00,0xa9,0xfd,0x03,0x00,0x91,0xf5,0x5b,0x02,0xa9};
 static const unsigned char open_library[]={0xfd,0x7b,0xbd,0xa9,0xfd,0x03,0x00,0x91,0xf3,0x53,0x01,0xa9,0xa0,0x08,0x00,0xb4};
 if(!portcompat_host_prefix(info,0x39088,dispatch)||!portcompat_host_prefix(info,0x1eb40,open_library))return 0;
 *address=info->dlpi_addr;
 fprintf(stderr,"[portcompat/host] verified Unity host image=%s base=%p\n",name&&*name?name:"<main>",(void*)*address);
 return 1;
}
/* Keep a random, process-stable Android stack guard even if the private
 * loader's auxiliary-vector API no longer exposes AT_RANDOM. */
static int portcompat_secure_guard(uintptr_t *guard){
 if(*guard)return 1;
 const uintptr_t *random=(const uintptr_t*)getauxval(AT_RANDOM);
 uintptr_t value=random?*random:0;value&=~(uintptr_t)255;
 if(!value){
  int fd=open("/dev/urandom",O_RDONLY|O_CLOEXEC);if(fd<0)return 0;
  size_t done=0;
  while(done<sizeof(value)){
   ssize_t n=read(fd,(char*)&value+done,sizeof(value)-done);
   if(n<0&&errno==EINTR)continue;
   if(n<=0){close(fd);return 0;}done+=(size_t)n;
  }
  close(fd);value&=~(uintptr_t)255;if(!value)return 0;
  fprintf(stderr,"[portcompat/guard] AT_RANDOM unavailable; random guard initialized from kernel entropy\n");
 }
 *guard=value;return 1;
}
