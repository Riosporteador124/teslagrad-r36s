/* Read menu navigation directly from SDL, once per physical press.
 * Game input keeps the original Android path. Mouse hover cannot replace
 * the selected controller item. */
static unsigned char menu_mouse_inactive(void *self,void *method){(void)self;(void)method;return 0;}
static _Atomic unsigned menu_pressed;
static _Atomic int menu_pad_id=-1;
static uintptr_t menu_game;
static void (*menu_original_button_update)(void*,void*);
static void menu_button_update(void *self,void *method){
 menu_original_button_update(self,method);
 /* The wooden plate animation is brief. Give the currently selected
  * controller item a persistent colour after its normal visual update. */
 static void *tinted[64];
 void **reference=*(void***)(menu_game+0x15e7bd0);
 void *klass=reference?*reference:NULL;
 void *fields=klass?*(void**)((char*)klass+0xb8):NULL;
 void *manager=fields?*(void**)fields:NULL;
 int selected=manager&&*(void**)((char*)manager+0x148)==self;
 unsigned slot=64;
 for(unsigned i=0;i<64;i++)if(tinted[i]==self){slot=i;break;}
 if(!selected&&slot==64)return;
 if(selected&&slot<64)return;
 void *text=*(void**)((char*)self+0xe0);if(!text)return;
 if(selected){
  if(slot==64)for(unsigned i=0;i<64;i++)if(!tinted[i]){slot=i;tinted[i]=self;break;}
  ((void(*)(void*,float,float,float,float,void*))(menu_game+0xd88b64))(text,.45f,1.f,.35f,1.f,NULL);
 }else{
  tinted[slot]=NULL;
  ((void(*)(void*,float,float,float,float,void*))(menu_game+0xd88b64))(text,.93f,.86f,.81f,1.f,NULL);
 }
}
int SDL_PollEvent(void *event){
 static int(*real)(void*);if(!real)real=dlsym(RTLD_NEXT,"SDL_PollEvent");
 int result=real?real(event):0;
 if(result&&event&&*(unsigned*)event==0x651&&
    *(int*)((char*)event+8)==atomic_load_explicit(&menu_pad_id,memory_order_relaxed)){
  unsigned button=((unsigned char*)event)[12];
  if(button<16)atomic_fetch_or_explicit(&menu_pressed,1u<<button,memory_order_relaxed);
 }
 return result;
}
static void menu_controller_navigation(void *self,void *method){
 (void)method;
 teslagrad_loading_tune();
 static void *pad,*last;
 static void *(*open)(int);static unsigned char(*button)(void*,int);static short(*axis)(void*,int);
 static void *(*joystick)(void*);static int(*instance)(void*);
 static unsigned previous;static double last_action,last_poll;
 if(!open){open=dlsym(RTLD_NEXT,"SDL_GameControllerOpen");button=dlsym(RTLD_NEXT,"SDL_GameControllerGetButton");axis=dlsym(RTLD_NEXT,"SDL_GameControllerGetAxis");joystick=dlsym(RTLD_NEXT,"SDL_GameControllerGetJoystick");instance=dlsym(RTLD_NEXT,"SDL_JoystickInstanceID");}
 if(!pad&&open){pad=open(0);if(pad&&joystick&&instance)atomic_store(&menu_pad_id,instance(joystick(pad)));}
 if(!pad||!button)return;
 unsigned held=0;
 const int watched[]={0,1,4,6,11,12,13,14};
 for(unsigned i=0;i<sizeof(watched)/sizeof(watched[0]);i++)if(button(pad,watched[i]))held|=1u<<watched[i];
 /* A deliberate stick deflection can navigate too; its return to centre
  * cannot produce an opposite direction. D-pad input takes priority. */
 int x=axis?axis(pad,0):0,y=axis?axis(pad,1):0;
 static int stick_direction=-1,stick_ready;
 if(abs(x)<10000&&abs(y)<10000){stick_direction=-1;stick_ready=1;}
 else if(stick_ready&&(abs(x)>20000||abs(y)>20000)){
  stick_direction=abs(y)>=abs(x)?(y<0?11:12):(x<0?13:14);stick_ready=0;
 }
 if(!(held&0x7800)&&stick_direction>=0)held|=1u<<stick_direction;
 unsigned pressed=atomic_exchange_explicit(&menu_pressed,0,memory_order_relaxed)|(held&~previous);
 previous=held;
 struct timespec clock;clock_gettime(CLOCK_MONOTONIC,&clock);double now=clock.tv_sec+clock.tv_nsec/1e9;
 double gap=now-last_poll;last_poll=now;
 static unsigned logged;
 if(held!=logged||pressed){
  fprintf(stderr,"[teslagrad/menu-input] time=%.3f held=%04x pressed=%04x stick=%d,%d selected=%p\n",now,held,pressed,x,y,*(void**)((char*)self+0x148));logged=held;
 }
 /* Discard presses collected while a menu was closed, including the
  * button that opened it. Require a new press after the transition. */
 if(last!=self||gap>.3){last=self;last_action=now;return;}
 if(now-last_action<.18)return;
 if(pressed&((1u<<1)|(1u<<4))){
  last_action=now;((void(*)(void*,void*,void*))(menu_game+0xfdf648))(self,NULL,NULL);
  fprintf(stderr,"[teslagrad/menu] back\n");return;
 }
 int direction=pressed&(1u<<11)?0:pressed&(1u<<12)?1:pressed&(1u<<13)?2:pressed&(1u<<14)?3:-1;
 if(direction>=0){
  last_action=now;
  if(!((unsigned char(*)(void*,void*))(menu_game+0xfe7420))(self,NULL)){
   void *old=*(void**)((char*)self+0x148);
   void *next=((void*(*)(void*,int,void*,void*))(menu_game+0xfe002c))(self,direction,old,NULL);
   if(next){
    ((void(*)(void*,void*,void*,void*))(menu_game+0xfe4df0))(self,next,old,NULL);
    *(void**)((char*)self+0x148)=next;*(void**)((char*)self+0x110)=next;
   }
   fprintf(stderr,"[teslagrad/menu] direction=%d old=%p new=%p\n",direction,old,next);
  }
  return;
 }
 if(pressed&((1u<<0)|(1u<<6))){
  last_action=now;
  if(((unsigned char(*)(void*,void*))(menu_game+0xfe7420))(self,NULL))return;
  void *selected=*(void**)((char*)self+0x148);if(!selected)return;
  uintptr_t klass=*(uintptr_t*)selected;
  void(*state)(void*,int,void*)=*(void**)(klass+0x198);
  void(*activate)(void*,void*)=*(void**)(klass+0x1f8);
  if(!state||!activate||!executable_callback(state)||!executable_callback(activate))_exit(90);
  *(unsigned char*)((char*)self+0x1bc)=1;
  state(selected,1,*(void**)(klass+0x1a0));
  *(unsigned char*)((char*)self+0x1db)=1;
  fprintf(stderr,"[teslagrad/menu] confirm selected=%p\n",selected);
  activate(selected,*(void**)(klass+0x200));
 }
}
static void install_menu_controls(void *module){
 if(!getenv("TESLAGRAD_NATIVE_MENU"))return;
 void *entry=((void*(*)(void*,const char*))(base+0x42328))(module,"il2cpp_init");
 if(!entry)_exit(90);
 uintptr_t game=(uintptr_t)entry-0xdbf888;
 menu_game=game;
 const unsigned char prefix[]={0xeb,0x2b,0xb8,0x6d,0xe9,0x23,0x01,0x6d,0xfc,0x6f,0x02,0xa9,0xfa,0x67,0x03,0xa9};
 hook_region((void*)(game+0xfe5638),menu_mouse_inactive,prefix);
 const unsigned char keys[]={0xf8,0x5f,0xbc,0xa9,0xf6,0x57,0x01,0xa9,0xf4,0x4f,0x02,0xa9,0xfd,0x7b,0x03,0xa9};
 hook_region((void*)(game+0xfe5c3c),menu_controller_navigation,keys);
 const unsigned char update[]={0xeb,0x2b,0xbb,0x6d,0xe9,0x23,0x01,0x6d,0xf6,0x57,0x02,0xa9,0xf4,0x4f,0x03,0xa9};
 menu_original_button_update=hook_region((void*)(game+0xfd7058),menu_button_update,update);
 fprintf(stderr,"[teslagrad/menu] direct controller navigation, one step per press\n");
}
