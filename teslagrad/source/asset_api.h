#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#include "compat_imports.h"
typedef struct {int fd;off_t length,offset;void *mapping;} OddmarAsset;
typedef struct {DIR *dir;} OddmarDir;
static int asset_manager;
static int asset_path(const char *name,char *out,size_t cap){
 if(!name||*name=='/'||strstr(name,"..")){errno=EINVAL;return 0;}
 const char *root=getenv("TESLAGRAD_PORT_DIR");return root&&snprintf(out,cap,"%s/assets/%s",root,name)<(int)cap;
}
static void *asset_from_java(void *env,void *object){(void)env;(void)object;return &asset_manager;}
static void *asset_open(void *manager,const char *name,int mode){
 (void)manager;(void)mode;char path[4096];if(!asset_path(name,path,sizeof(path)))return NULL;
 int fd=open(path,O_RDONLY|O_CLOEXEC);if(fd<0)return NULL;struct stat st;
 if(fstat(fd,&st)||!S_ISREG(st.st_mode)){close(fd);return NULL;}
 OddmarAsset *a=calloc(1,sizeof(*a));if(!a){close(fd);return NULL;}a->fd=fd;a->length=st.st_size;return a;
}
static int asset_read(OddmarAsset *a,void *buf,size_t count){if(!a)return -1;ssize_t n=read(a->fd,buf,count);if(n>0)a->offset+=n;return n;}
static off_t asset_seek(OddmarAsset *a,off_t n,int where){if(!a)return -1;off_t pos=lseek(a->fd,n,where);if(pos>=0)a->offset=pos;return pos;}
static off_t asset_length(OddmarAsset *a){return a?a->length:0;}
static off_t asset_remaining(OddmarAsset *a){return a?a->length-a->offset:0;}
static const void *asset_buffer(OddmarAsset *a){
 if(!a||!a->length)return NULL;if(!a->mapping){a->mapping=mmap(NULL,a->length,PROT_READ,MAP_PRIVATE,a->fd,0);if(a->mapping==MAP_FAILED)a->mapping=NULL;}return a->mapping;
}
static void asset_close(OddmarAsset *a){if(!a)return;if(a->mapping)munmap(a->mapping,a->length);close(a->fd);free(a);}
static int asset_fd(OddmarAsset *a,off_t *start,off_t *length){if(!a)return -1;*start=0;*length=a->length;return dup(a->fd);}
static int asset_allocated(OddmarAsset *a){(void)a;return 0;}
static void *asset_dir(void *manager,const char *name){
 (void)manager;char path[4096];if(!asset_path(name,path,sizeof(path)))return NULL;DIR *d=opendir(path);if(!d)return NULL;
 OddmarDir *out=malloc(sizeof(*out));if(!out){closedir(d);return NULL;}out->dir=d;return out;
}
static const char *asset_next(OddmarDir *d){if(!d)return NULL;struct dirent *e;while((e=readdir(d->dir)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))return e->d_name;return NULL;}
static void asset_rewind(OddmarDir *d){if(d)rewinddir(d->dir);}
static void asset_dir_close(OddmarDir *d){if(d){closedir(d->dir);free(d);}}
typedef struct {const char *name;void *address;} OddmarImport;
static OddmarImport *asset_imports;
static int asset_sdk(void *config){(void)config;return 34;}
static int compare_import(const void *a,const void *b){return strcmp(((const OddmarImport*)a)->name,((const OddmarImport*)b)->name);}
static void install_assets(void){
 OddmarImport *original=*(OddmarImport**)(base+0x13d218);size_t count=*(size_t*)(base+0x13d220);
 if(!original||count>5000||count<500)_exit(86);
 OddmarImport extra[]={
 TESLAGRAD_EXTRA_IMPORTS
 {"AAssetManager_fromJava",asset_from_java},{"AAssetManager_open",asset_open},{"AAsset_read",asset_read},{"AAsset_seek",asset_seek},{"AAsset_seek64",asset_seek},
 {"AAsset_getLength",asset_length},{"AAsset_getLength64",asset_length},{"AAsset_getRemainingLength",asset_remaining},{"AAsset_getRemainingLength64",asset_remaining},
 {"AAsset_getBuffer",asset_buffer},{"AAsset_close",asset_close},{"AAsset_openFileDescriptor",asset_fd},{"AAsset_openFileDescriptor64",asset_fd},{"AAsset_isAllocated",asset_allocated},
 {"AAssetManager_openDir",asset_dir},{"AAssetDir_getNextFileName",asset_next},{"AAssetDir_rewind",asset_rewind},{"AAssetDir_close",asset_dir_close},
 {"AConfiguration_getSdkVersion",asset_sdk},
 {"fork",NULL},{"execl",NULL},{"waitpid",NULL},{"kill",NULL},{"perror",NULL},{"__open_2",NULL},{"expm1f",NULL},{"nanf",NULL},{"socketpair",NULL}};
 size_t total=count,add=sizeof(extra)/sizeof(extra[0]);asset_imports=calloc(count+add,sizeof(*asset_imports));if(!asset_imports)_exit(86);memcpy(asset_imports,original,count*sizeof(*original));
 for(size_t i=0;i<add;i++){size_t j;for(j=0;j<count;j++)if(!strcmp(extra[i].name,original[j].name))break;
  if(j<count&&extra[i].address)asset_imports[j].address=extra[i].address;
  if(j==count){if(!extra[i].address)extra[i].address=dlsym(RTLD_DEFAULT,extra[i].name);if(!extra[i].address){fprintf(stderr,"[teslagrad/assets] unavailable native binding %s\n",extra[i].name);_exit(86);}asset_imports[total++]=extra[i];}}
 qsort(asset_imports,total,sizeof(*asset_imports),compare_import);((void(*)(OddmarImport*,size_t))(base+0x41b90))(asset_imports,total);
 fprintf(stderr,"[teslagrad/assets] original file data via %zu Android asset bindings\n",total-count);
}
