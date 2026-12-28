#include <fcntl.h>
#include <sys/stat.h>
static uintptr_t save_game;
static void *(*save_method)(void*,const char*,int);
static void *(*save_invoke)(void*,void*,void**,void**);
static void (*save_exception)(void*,char*,int);
static void (*save_original_quit)(void*,void*);
static void (*save_original_main_menu)(void*,void*,void*);
static void (*save_original_pause)(void*,unsigned char,void*);
static void (*save_original_open_menu)(void*,void*);
static int save_copy(const char *source,const char *target){
 char temporary[1200];snprintf(temporary,sizeof(temporary),"%s.tmp",target);
 FILE *in=fopen(source,"rb");if(!in)return 0;
 FILE *out=fopen(temporary,"wb");if(!out){fclose(in);return 0;}
 char buffer[4096];size_t n;int good=1;
 while((n=fread(buffer,1,sizeof(buffer),in)))if(fwrite(buffer,1,n,out)!=n){good=0;break;}
 if(ferror(in)||fflush(out)||fsync(fileno(out)))good=0;
 fclose(in);if(fclose(out))good=0;
 if(good&&rename(temporary,target))good=0;
 if(!good)unlink(temporary);return good;
}
static void save_progress_on_exit(const char *reason){
 static int busy;static time_t last;
 if(busy||time(NULL)==last)return;
 void **reference=*(void***)(save_game+0x1610778);
 void *klass=reference?*reference:NULL;if(!klass)return;
 void *fields=*(void**)((char*)klass+0xb8);if(!fields)return;
 int slot=*(int*)((char*)fields+8);
 void *saved=*(void**)((char*)fields+0x10);
 /* The title has no active save. Never create a slot from that state. */
 if(!saved||*(void**)saved!=klass||slot<1||slot>99)return;
 void *method=save_method(klass,"ForceSaveToFileConsole",0);
 if(!method||*(uintptr_t*)method!=save_game+0xe898cc){
  fprintf(stderr,"[teslagrad/save] serializer ABI mismatch\n");return;
 }
 busy=1;
 char file[256];
 snprintf(file,sizeof(file),"home/TeslagradSavesSave%d.bin",slot);
 struct stat st;unsigned char *previous=NULL;size_t previous_size=0;
 int existed=stat(file,&st)==0;
 if(existed){
  if(st.st_size<0||st.st_size>8*1024*1024){busy=0;return;}
  previous_size=(size_t)st.st_size;previous=malloc(previous_size?previous_size:1);
  FILE *old=fopen(file,"rb");
  if(!previous||!old){if(old)fclose(old);free(previous);busy=0;return;}
  int good=fread(previous,1,previous_size,old)==previous_size&&!ferror(old);fclose(old);
  if(!good){free(previous);busy=0;return;}
 }
 void *exception=NULL;save_invoke(method,NULL,NULL,&exception);
 if(exception){
  char message[1024]={0};if(save_exception)save_exception(exception,message,sizeof(message));
  fprintf(stderr,"[teslagrad/save] failed reason=%s slot=%d %s\n",reason,slot,message);
  if(existed){
   char temporary[320];snprintf(temporary,sizeof(temporary),"%s.rollback-tmp",file);
   FILE *out=fopen(temporary,"wb");
   if(out){int good=fwrite(previous,1,previous_size,out)==previous_size&&!fflush(out)&&!fsync(fileno(out));
    if(fclose(out))good=0;if(good)rename(temporary,file);else unlink(temporary);}
  }
 }else{
  int fd=open(file,O_RDONLY|O_CLOEXEC);
  int good=fd>=0&&!fstat(fd,&st)&&st.st_size>0&&!fsync(fd);
  if(fd>=0)close(fd);
  fprintf(stderr,"[teslagrad/save] reason=%s slot=%d persisted=%d bytes=%lld\n",reason,slot,good,good?(long long)st.st_size:0);
  if(good)last=time(NULL);
 }
 free(previous);busy=0;
}
static void save_quit(void *self,void *method){
 save_progress_on_exit("quit");save_original_quit(self,method);
}
static void save_open_menu(void *self,void *method){
 save_progress_on_exit("open-pause-menu");
 save_original_open_menu(self,method);
}
static void save_main_menu(void *self,void *button,void *method){
 save_progress_on_exit("main-menu");save_original_main_menu(self,button,method);
}
static void save_pause(void *self,unsigned char paused,void *method){
 if(paused)save_progress_on_exit("application-pause");
 save_original_pause(self,paused,method);
}
static void save_application_quit(void *self,void *method){
 (void)self;(void)method;save_progress_on_exit("application-quit");
}
static void install_save_on_exit(void *module){
 void *(*lookup)(void*,const char*)=(void*)(base+0x42328);
 void *entry=lookup(module,"il2cpp_init");if(!entry)_exit(90);
 save_game=(uintptr_t)entry-0xdbf888;
 save_method=lookup(module,"il2cpp_class_get_method_from_name");
 save_invoke=lookup(module,"il2cpp_runtime_invoke");
 save_exception=lookup(module,"il2cpp_format_exception");
 if(!save_method||!save_invoke)_exit(90);
 const unsigned char quit[]={0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91,0xff,0x43,0x00,0xd1};
 save_original_quit=hook_region((void*)(save_game+0x8df990),save_quit,quit);
 const unsigned char main_menu[]={0xf6,0x57,0xbd,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
 save_original_main_menu=hook_region((void*)(save_game+0xfdfb20),save_main_menu,main_menu);
 const unsigned char open_menu[]={0xf6,0x57,0xbd,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
 save_original_open_menu=hook_region((void*)(save_game+0xfdd38c),save_open_menu,open_menu);
 const unsigned char pause[]={0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91,0xf3,0x03,0x00,0xaa};
 save_original_pause=hook_region((void*)(save_game+0xeb16d4),save_pause,pause);
 /* Unity calls this message through IL2CPP's registered method pointer.
  * Replace its verified empty callback, without overwriting adjacent code. */
 uintptr_t *message=(void*)(save_game+0x15c82d8);
 if(*message!=save_game+0xeb1e34)_exit(90);
 *message=(uintptr_t)save_application_quit;
 fprintf(stderr,"[teslagrad/save] original checkpoint serializer on exit; previous save protected in RAM\n");
}
