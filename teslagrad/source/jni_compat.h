/* Match Java inheritance and the original Unity 2018 proxy handle width. */
typedef struct {void *env,*obj,*args,*values;int cursor;void *method;unsigned char copy[32];} JavaCall;
static uint64_t java_word(JavaCall *c){
 if(c->values)return ((uint64_t*)c->values)[c->cursor++];
 if(!c->args)return 0;
 struct {void *stack,*gr_top,*vr_top;int gr_offs,vr_offs;} *v=c->args;
 void *p;
 if(v->gr_offs<0){p=(char*)v->gr_top+v->gr_offs;v->gr_offs+=8;}
 else {p=v->stack;v->stack=(char*)v->stack+8;}
 uint64_t value;memcpy(&value,p,8);return value;
}
static int compatible_java(void *env,void *obj,void *args,void *extra,Method *m,uintptr_t *result){
 const char *c=m->klass,*n=m->name,*s=m->sig;
 if(same(c,"java/lang/String")&&same(n,"length")){
  const unsigned char *p=((const unsigned char*(*)(void*,void*,void*))(base+0x31fb8))(env,obj,NULL);
  size_t length=0;
  if(p)for(;*p;p++)if((*p&0xc0)!=0x80)length+=*p>=0xf0?2:1;
  *result=length;return 1;
 }
 if(same(c,"android/os/Environment")&&same(n,"getExternalStorageDirectory")){
  char path[1200];snprintf(path,sizeof(path),"%s/storage",getenv("TESLAGRAD_PORT_DIR"));
  *result=((uintptr_t(*)(const char*))(base+0x34810))(path);return 1;
 }
 if(same(n,"getObbDir")||same(n,"getObbDirs")){
  char path[1200],file[1400];const char *root=getenv("TESLAGRAD_PORT_DIR");
  snprintf(path,sizeof(path),"%s/storage/Android/obb/com.Rain.Teslagrad",root);
  snprintf(file,sizeof(file),"%s/main.96.com.Rain.Teslagrad.obb",path);
  if(access(file,R_OK)){
   snprintf(path,sizeof(path),"%s/gamedata",root);
   snprintf(file,sizeof(file),"%s/main.96.com.Rain.Teslagrad.obb",path);
  }
  void *value=(void*)((uintptr_t(*)(const char*))(base+0x34810))(path);
  if(same(n,"getObbDirs")){
   void *array=((void*(*)(void*,int,void*,void*))(base+0x34bc0))(env,1,NULL,NULL);
   ((void(*)(void*,void*,int,void*))(base+0x32060))(env,array,0,value);value=array;
  }
  *result=(uintptr_t)value;return 1;
 }
 if(same(c,"com/unity3d/player/ReflectionHelper")&&same(n,"newProxyInstance")&&s&&!strncmp(s,"(I",2)){
  JavaCall call={env,obj,args,extra,0,m,{0}};
  if(args){memcpy(call.copy,args,32);call.args=call.copy;}
  uintptr_t handle=(uint32_t)java_word(&call);void *interfaces=(void*)java_word(&call);
  if(!strstr(s,"[Ljava/lang/Class;")){
   void *array=((void*(*)(void*,int,void*,void*))(base+0x34bc0))(env,1,NULL,NULL);
   ((void(*)(void*,void*,int,void*))(base+0x32060))(env,array,0,interfaces);interfaces=array;
  }
  *result=((uintptr_t(*)(uintptr_t,void*,int))(base+0x378a0))(handle,interfaces,32);
  fprintf(stderr,"[teslagrad/proxy] Unity 2018 handle=%lu\n",(unsigned long)handle);return 1;
 }
 if(same(c,"com/unity3d/plugin/UnityAndroidPermissions")&&same(n,"IsPermissionGranted")){
  char path[1200];snprintf(path,sizeof(path),"%s/home",getenv("TESLAGRAD_PORT_DIR"));
  *result=access(path,R_OK|W_OK)==0;return 1;
 }
 const char *parent=NULL;
 if(same(n,"getClass"))parent="java/lang/Object";
 else if(same(n,"getName")&&same(s,"()Ljava/lang/String;"))parent="java/lang/Class";
 else if(same(c,"com/unity3d/player/UnityPlayerActivity")||same(c,"android/app/Activity"))parent="android/content/Context";
 else if(same(c,"java/io/File"))parent=c;
 if(parent){
  int count=*(int*)(base+0xcec10);Method *table=(Method*)(base+0x121770);
  for(int i=0;i<count;i++)if(table+i!=m&&table[i].fn&&same(table[i].klass,parent)&&same(table[i].name,n)){
   *result=original_dispatch(env,obj,i+1,args,extra);return 1;
  }
 }
 return 0;
}
