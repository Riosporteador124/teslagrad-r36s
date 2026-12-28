/* Teslagrad 2.2 / metadata 24.0 InputType values, verified from this build.
 * Replace only combat, map and menu actions. Movement retains its existing
 * path. Reading held state lets the original game generate charge/release
 * events and preserves its cooldowns and equipment requirements. */
static unsigned char (*comfort_original_get_key)(void*,int,unsigned char,void*);
static unsigned char comfort_button(int wanted){
 static void *pad;
 static void *(*open)(int);
 static int (*attached)(void*);
 static void (*close)(void*);
 static unsigned char (*button)(void*,int);
 if(!open){
  open=dlsym(RTLD_NEXT,"SDL_GameControllerOpen");
  attached=dlsym(RTLD_NEXT,"SDL_GameControllerGetAttached");
  close=dlsym(RTLD_NEXT,"SDL_GameControllerClose");
  button=dlsym(RTLD_NEXT,"SDL_GameControllerGetButton");
 }
 if(pad&&attached&&!attached(pad)){if(close)close(pad);pad=NULL;}
 if(!pad&&open)pad=open(0);
 return pad&&button?!!button(pad,wanted):0;
}
static unsigned char comfort_get_key(void *self,int action,unsigned char alternate,void *method){
 static unsigned fps_tick;
 if((++fps_tick&255u)==1u)teslagrad_fps_unlock(0);
 switch(action){
  case 7:case 21:return comfort_button(10); /* R1: Positive */
  case 8:case 22:return comfort_button(9);  /* L1: Negative */
  case 9:case 23:return comfort_button(6);  /* START: pause/menu */
  case 10:case 24:return comfort_button(4); /* SELECT: map */
  default:return comfort_original_get_key(self,action,alternate,method);
 }
}
static void install_comfort_controls(void *module){
 void *entry=((void*(*)(void*,const char*))(base+0x42328))(module,"il2cpp_init");
 if(!entry)_exit(90);
 uintptr_t game=(uintptr_t)entry-0xdbf888;
 const unsigned char prefix[]={0xf6,0x57,0xbd,0xa9,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
 comfort_original_get_key=hook_region((void*)(game+0xfd57c8),comfort_get_key,prefix);
 fprintf(stderr,"[teslagrad/controls] L1=negative R1=positive SELECT=map START=menu; movement unchanged\n");
}
