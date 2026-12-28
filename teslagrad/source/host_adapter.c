#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <errno.h>
#include <time.h>
#include "host_profile.h"
typedef struct {const char *klass,*name,*sig;void *fn;} Method;
typedef uintptr_t (*Dispatch)(void*,void*,uintptr_t,void*,void*);
static uintptr_t base;
static Dispatch original_dispatch;
static void *hook_region(unsigned char*,void*,const unsigned char[16]);
static void *(*original_dlopen)(const char*,int);
static void *(*original_surface)(int,void*);
static uint32_t (*original_queue_register)(void*,void*,void*);
static int executable_callback(void *callback){
 if(!callback)return 1;
 FILE *maps=fopen("/proc/self/maps","r");if(!maps)return 0;
 char line[1024],permissions[5];unsigned long lo,hi;int valid=0;
 while(fgets(line,sizeof(line),maps))if(sscanf(line,"%lx-%lx %4s",&lo,&hi,permissions)==3&&lo<=(uintptr_t)callback&&(uintptr_t)callback<hi){valid=permissions[2]=='x';break;}
 fclose(maps);return valid;
}
static uint32_t queue_register(void *self,void *callback,void *context){
 if(!executable_callback(callback)){fprintf(stderr,"[teslagrad/audio] rejected a non-executable buffer callback\n");return 2;}
 fprintf(stderr,"[teslagrad/audio] executable buffer callback registered\n");
 return original_queue_register(self,callback,context);
}
static uint32_t queue_state(void *self,void *state){
 /* Exact OpenSL ES queue ABI: slot 2 is GetState, slot 3 RegisterCallback.
  * This host has a legacy combined slot 2; its verified GetState branch is
  * a standalone leaf at 0x4c738. Do not guess from the address of state. */
 return ((uint32_t(*)(void*,void*))(base+0x4c738))(self,state);
}
static char apk_path[1024],lib_path[1024];
static void *app_info,*package_info;
static void *class_loader;
static int same(const char *a,const char *b){return a&&!strcmp(a,b);}
#include "pinned_unity_host.h"
static int find_main(struct dl_phdr_info *i,size_t n,void *unused){(void)n;(void)unused;return portcompat_host_match(i,&base); }
static void *object(const char *klass){unsigned char *p=calloc(1,0x60);*(uint32_t*)p=4;*(const char**)(p+8)=klass;return p;}
static uintptr_t string(const char *s){return ((uintptr_t(*)(const char*))(base+0x33ce0))(s);}
static const char *first_string(void *env,void *obj,void *args,void *extra,Method *method){
 struct {void *env,*obj,*args,*values;int cursor;void *method;} context={env,obj,args,extra,0,method};
 unsigned char copy[32];if(args){memcpy(copy,args,32);context.args=copy;}
 return ((const char*(*)(void*))(base+0x3d380))(&context);
}
static int teslagrad_panel_enabled(void){const char *v=getenv("TESLAGRAD_PANEL");return v&&strcmp(v,"0");}
static int teslagrad_scale_dim(int dim){const char *v=getenv("TESLAGRAD_RENDER_PCT");int p=v?atoi(v):100;if(p>=50&&p<100){int s=((dim*p)/100)&~1;if(s>=240)return s;}return dim;}
static _Atomic uint64_t drawable_size;
void teslagrad_set_drawable_size(int width,int height){
 if(width<320 || width>8192 || height<240 || height>8192)return;
 uint64_t dimensions=((uint64_t)(unsigned)width<<32)|(unsigned)height;
 if(atomic_load_explicit(&drawable_size,memory_order_relaxed)!=dimensions)
  atomic_store_explicit(&drawable_size,dimensions,memory_order_relaxed);
}
static int teslagrad_panel_dimension(int width){
 int fallback=width?720:405;
 if(!teslagrad_panel_enabled())return teslagrad_scale_dim(fallback);
 uint64_t dimensions=atomic_load_explicit(&drawable_size,memory_order_relaxed);
 if(dimensions)return teslagrad_scale_dim(width?(int)(dimensions>>32):(int)(uint32_t)dimensions);
 const char *value=getenv(width?"ST_SCREEN_W":"ST_SCREEN_H");
 int dimension=value?atoi(value):0;
 return teslagrad_scale_dim(dimension>=(width?320:240)&&dimension<=8192?dimension:fallback);
}
int teslagrad_panel_width(void){return teslagrad_panel_dimension(1);}
int teslagrad_panel_height(void){return teslagrad_panel_dimension(0);}
static void *make_surface(int kind,void *attributes){
 void *surface=original_surface(kind,attributes);
 if(surface&&kind&&getenv("TESLAGRAD_LETTERBOX")){int *s=surface;s[2]=teslagrad_panel_width();s[3]=teslagrad_panel_height();fprintf(stderr,"[teslagrad/video] surface %dx%d\n",s[2],s[3]);}
 return surface;
}
#include "jni_compat.h"
static uintptr_t dispatch(void *env,void *obj,uintptr_t id,void *args,void *extra){
 int count=*(int*)(base+0xcec10);
 if(id&&id<=(uintptr_t)count){
  Method *m=(Method*)(base+0x121770)+(id-1);const char *c=m->klass,*n=m->name,*s=m->sig;
  static unsigned char seen[12000];if(id<sizeof(seen)&&!seen[id]){seen[id]=1;fprintf(stderr,"[teslagrad/jni] %s.%s %s\n",c?c:"?",n?n:"?",s?s:"?");}
  if(same(n,"getClassLoader")){
   if(!class_loader)class_loader=object("java/lang/ClassLoader");
   return (uintptr_t)class_loader;
  }
  if((same(n,"loadClass")||same(n,"forName"))&&s&&strstr(s,"Ljava/lang/String;")){
   const char *name=first_string(env,obj,args,extra,m);if(!name)return 0;
   char path[1024];snprintf(path,sizeof(path),"%s",name);for(char *p=path;*p;p++)if(*p=='.')*p='/';
   fprintf(stderr,"[teslagrad/classloader] %s\n",path);
   return ((uintptr_t(*)(void*,const char*))(base+0x34488))(env,path);
  }
  if(same(n,"getPackageName"))return string("com.Rain.Teslagrad");
  if(same(n,"getPackageCodePath")||same(n,"getPackageResourcePath"))return string(apk_path);
  if(same(n,"getApplicationInfo")){if(!app_info)app_info=object("android/content/pm/ApplicationInfo");return (uintptr_t)app_info;}
  if(same(c,"android/content/pm/ApplicationInfo")){
   if(same(n,"sourceDir")||same(n,"publicSourceDir"))return string(apk_path);
   if(same(n,"nativeLibraryDir"))return string(lib_path);
   if(same(n,"packageName"))return string("com.Rain.Teslagrad");
  }
  if(same(c,"android/content/pm/PackageManager")&&same(n,"getPackageInfo")){if(!package_info)package_info=object("android/content/pm/PackageInfo");return (uintptr_t)package_info;}
  if(same(c,"android/content/pm/PackageInfo")){
   if(same(n,"versionName"))return string("2.2");
   if(same(n,"versionCode")||same(n,"getLongVersionCode"))return 96;
   if(same(n,"packageName"))return string("com.Rain.Teslagrad");
  }
  if(same(c,"java/util/Locale")){
   if(same(n,"getLanguage"))return string("es");
   if(same(n,"getCountry"))return string("ES");
   if(same(n,"toString"))return string("es_ES");
  }
  if(getenv("TESLAGRAD_LETTERBOX")){
   if(same(c,"android/view/Display")&&same(n,"getWidth"))return teslagrad_panel_width();
   if(same(c,"android/view/Display")&&same(n,"getHeight"))return teslagrad_panel_height();
   if(same(c,"android/util/DisplayMetrics")&&same(n,"widthPixels"))return teslagrad_panel_width();
   if(same(c,"android/util/DisplayMetrics")&&same(n,"heightPixels"))return teslagrad_panel_height();
  }
  if(same(c,"android/view/InputDevice"))for(int j=0;j<count;j++){
   Method *other=(Method*)(base+0x121770)+j;
   if(same(other->klass,c)&&same(other->name,n)&&!same(other->sig,s)&&other->fn)return original_dispatch(env,obj,j+1,args,extra);
  }
  uintptr_t result;if(compatible_java(env,obj,args,extra,m,&result))return result;
 }
 return original_dispatch(env,obj,id,args,extra);
}
#include "asset_api.h"
#include "loading_tuning.h"
#include "menu_controls.h"
#include "save_on_exit.h"
#include "comfort_controls.h"
static int (*original_resolve)(void*);
static void prepare_imports(void){
 static int ready;if(ready)return;ready=1;
 teslagrad_initialize_guard();install_assets();
}
static int resolve_module(void *module){
 prepare_imports();
 int verbose=*(int*)(base+0x13d210);*(int*)(base+0x13d210)=1;
 int missing=original_resolve(module);
 *(int*)(base+0x13d210)=verbose;
 return missing;
}
static void *dependency(const char *leaf){
 void *(*find)(const char*)=(void*)(base+0x42600);void *m=find(leaf);if(m)return m;
 char path[1200];snprintf(path,sizeof(path),"%s/%s",lib_path,leaf);
 int saved_verbose=*(int*)(base+0x13d210);*(int*)(base+0x13d210)=1;
 m=((void*(*)(const char*,const char*))(base+0x41c38))(path,leaf);if(!m){*(int*)(base+0x13d210)=saved_verbose;return NULL;}
 int missing=((int(*)(void*))(base+0x42698))(m);*(int*)(base+0x13d210)=saved_verbose;
 fprintf(stderr,"[teslagrad/dependency] %s unresolved=%d\n",leaf,missing);if(missing)_exit(89);

 ((void(*)(void*))(base+0x42710))(m);
 int(*onload)(void*,void*)=((void*(*)(void*,const char*))(base+0x42328))(m,"JNI_OnLoad");
 if(onload){int v=onload(((void*(*)(void))(base+0x3c430))(),NULL);fprintf(stderr,"[teslagrad/dependency] %s JNI_OnLoad=%#x\n",leaf,v);if(v<0)return NULL;}
 return m;
}
static void *load_dependencies(const char *name,int flags){
 static int prepared;
 if(!prepared){
  prepared=1;prepare_imports();
  void *(*find)(const char*)=(void*)(base+0x42600);
  const char *modules[]={"libunity.so","libil2cpp.so"};
  for(int i=0;i<2;i++){
   void *m=find(modules[i]);if(!m)continue;
   fprintf(stderr,"[teslagrad/dependency] %s relink unresolved=%d\n",modules[i],((int(*)(void*))(base+0x42698))(m));
   /* Unity 2018 defers its il2cpp dlopen until initJni. The host has already
    * mapped it and checks ELF initialization before that point. Run its
    * original guarded init_array now, as dlopen would normally do. */
   if(i==1){
    ((void(*)(void*))(base+0x42710))(m);
    install_loading_tune(m);
    install_menu_controls(m);
    install_save_on_exit(m);
    install_comfort_controls(m);
   }
  }
 }
 if(!name)return original_dlopen(name,flags);
 const char *leaf=strrchr(name,'/');leaf=leaf?leaf+1:name;
 if(!strcmp(leaf,"libgpg.so")||!strcmp(leaf,"libmain.so"))return dependency(leaf);
 return original_dlopen(name,flags);
}
static void *hook_region(unsigned char *p,void *replacement,const unsigned char expected[16]){
 if(memcmp(p,expected,16)){fprintf(stderr,"[teslagrad/adapter] incompatible ABI at %p\n",p);_exit(90);}
 unsigned char *t=mmap(NULL,4096,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(t==MAP_FAILED)_exit(91);
 memcpy(t,p,16);uint32_t jump[]={0x58000050,0xd61f0200};
 /* Relocate CBZ/CBNZ in the verified function prefix. Each skipped branch
  * uses an absolute veneer beyond the trampoline's return jump. */
 for(int i=0;i<4;i++){uint32_t ins;memcpy(&ins,p+i*4,4);if((ins&0x9f000000)==0x90000000||(ins&0x9f000000)==0x10000000){
  int64_t imm=((ins>>5)&0x7ffff)*4+((ins>>29)&3);if(imm&(1<<20))imm-=1<<21;
  uintptr_t pc=(uintptr_t)p+i*4,target=(ins&0x80000000)?(pc&~(uintptr_t)4095)+(imm*4096):pc+imm;
  int slot=128+i*8;uint32_t moved=0x58000000u|(((slot-i*4)/4)<<5)|(ins&31);memcpy(t+i*4,&moved,4);memcpy(t+slot,&target,8);
 }else if((ins&0x7e000000)==0x34000000){
  int32_t displacement=(int32_t)(ins<<8)>>13;uintptr_t target=(uintptr_t)p+i*4+(int64_t)displacement*4;
  int slot=64+i*16;uint32_t moved=(ins&~0x00ffffe0u)|(((slot-i*4)/4)<<5);
  memcpy(t+i*4,&moved,4);memcpy(t+slot,jump,8);memcpy(t+slot+8,&target,8);
 }}
 memcpy(t+16,jump,8);uintptr_t resume=(uintptr_t)p+16;memcpy(t+24,&resume,8);
 long page=sysconf(_SC_PAGESIZE);void *start=(void*)((uintptr_t)p&~((uintptr_t)page-1));if(mprotect(start,page,PROT_READ|PROT_WRITE|PROT_EXEC))_exit(92);
 memcpy(p,jump,8);memcpy(p+8,&replacement,8);__builtin___clear_cache((char*)t,(char*)t+128);__builtin___clear_cache((char*)p,(char*)p+16);mprotect(start,page,PROT_READ|PROT_EXEC);return t;
}
static void *hook(uintptr_t address,void *replacement,const unsigned char expected[16]){return hook_region((void*)(base+address),replacement,expected);}
void teslagrad_test_touch_poll(void){
 static int pending;static float x,y;
 if(!getenv("TESLAGRAD_INPUT_TEST"))return;
 int action=1;
 if(!pending){
  FILE *f=fopen("reports/test-touch.req","r");if(!f)return;
  int valid=fscanf(f,"%f %f",&x,&y)==2;fclose(f);unlink("reports/test-touch.req");
  if(!valid||x<0||x>=teslagrad_panel_width()||y<0||y>=teslagrad_panel_height())return;
  pending=1;action=0;
 }else pending=0;
 void *(*lookup)(const char*,const char*)=(void*)(base+0x3bc30);
 unsigned char(*inject)(void*,void*,void*,unsigned char)=lookup("com/unity3d/player/UnityPlayer","nativeInjectEvent");
 if(inject){
  void *event=((void*(*)(int,float,float))(base+0x3baa8))(action,x,y);
  unsigned accepted=inject(((void*(*)(void))(base+0x3c420))(),*(void**)(base+0xcff18),event,0);
  fprintf(stderr,"[teslagrad/input-test] touch action=%d x=%.0f y=%.0f accepted=%u\n",action,x,y,accepted);
 }
}
__attribute__((constructor))static void initialize(void){
 if(!getenv("TESLAGRAD_ENABLE_ADAPTER"))return;
 dl_iterate_phdr(find_main,NULL);if(!base)return;char cwd[900];if(!getcwd(cwd,sizeof(cwd)))_exit(93);
 snprintf(apk_path,sizeof(apk_path),"%s/runtime-assets.apk",cwd);snprintf(lib_path,sizeof(lib_path),"%s/lib",cwd);
 original_dispatch=hook(0x39088,dispatch,dispatch_prefix);
 const unsigned char resolve_prefix[]={0xfd,0x7b,0xbd,0xa9,0xfd,0x03,0x00,0x91,0xf3,0x0b,0x00,0xf9,0xf3,0x03,0x00,0xaa};
 original_resolve=hook(0x42698,resolve_module,resolve_prefix);
 original_dlopen=hook(0x1eb40,load_dependencies,dlopen_prefix);
 original_surface=hook(0x278b8,make_surface,surface_prefix);
 const unsigned char state_prefix[]={0x83,0x07,0x00,0xb0,0x63,0xc0,0x09,0x91,0x64,0x04,0x41,0xf9,0xa4,0x02,0x00,0xb4};
 const unsigned char register_prefix[]={0x04,0x0c,0x00,0xf0,0x05,0x8c,0x80,0xd2,0x84,0xa0,0x28,0x91,0x03,0x00,0x80,0x52};
 hook(0x4c6d8,queue_state,state_prefix);
 original_queue_register=hook(0x4a608,queue_register,register_prefix);
 fprintf(stderr,"[teslagrad/adapter] native console adapter; landscape image and Spanish locale\n");
}
