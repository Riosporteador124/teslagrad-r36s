/* Unity 2018's documented async texture ring buffer + configurable 60 FPS cap.
 * Reserve 16 MiB before gameplay to avoid repeated growth during scene loads,
 * and unlock Android's default 30 FPS cap to 60 FPS (TESLAGRAD_MAX_FPS, 0=default). */
static void *(*teslagrad_icall)(const char*);
static void teslagrad_fps_unlock(int force_log){
 if(!teslagrad_icall)return;
 static int target_cached=-1,logged_once=0;
 static int (*get_fps)(void),(*get_vsync)(void);
 static void (*set_fps)(int),(*set_vsync)(int);
 if(target_cached<0){
  const char *env=getenv("TESLAGRAD_MAX_FPS");
  target_cached=env?atoi(env):60;
  get_fps=teslagrad_icall("UnityEngine.Application::get_targetFrameRate");
  set_fps=teslagrad_icall("UnityEngine.Application::set_targetFrameRate");
  get_vsync=teslagrad_icall("UnityEngine.QualitySettings::get_vSyncCount");
  set_vsync=teslagrad_icall("UnityEngine.QualitySettings::set_vSyncCount");
 }
 if(target_cached<=0)return;
 int cur_fps=get_fps?get_fps():-999;
 int cur_vs=get_vsync?get_vsync():-999;
 int changed=0;
 if(set_vsync&&(cur_vs>0||!logged_once)){set_vsync(0);if(cur_vs>0)changed=1;}
 if(set_fps&&cur_fps!=target_cached){set_fps(target_cached);changed=1;}
 if(force_log||changed||!logged_once){
  logged_once=1;
  fprintf(stderr,"[teslagrad/fps-cap] targetFrameRate %d->%d vSyncCount %d->%d\n",
          cur_fps,get_fps?get_fps():-1,cur_vs,get_vsync?get_vsync():0);
 }
}
static void teslagrad_loading_tune(void){
 static int done;
 if(!teslagrad_icall)return;
 if(done){
  static unsigned tick;
  if((++tick&63u)==1u)teslagrad_fps_unlock(0);
  return;
 }
 done=1;
 int (*get)(void)=teslagrad_icall("UnityEngine.QualitySettings::get_asyncUploadBufferSize");
 void (*set)(int)=teslagrad_icall("UnityEngine.QualitySettings::set_asyncUploadBufferSize");
 int (*slice)(void)=teslagrad_icall("UnityEngine.QualitySettings::get_asyncUploadTimeSlice");
 if(!get||!set){fprintf(stderr,"[teslagrad/loading] async buffer API unavailable\n");}
 else{
  int before=get();if(before>0&&before<16)set(16);
  fprintf(stderr,"[teslagrad/loading] async upload buffer before=%d MiB applied=%d MiB time-slice=%d ms\n",before,get(),slice?slice():-1);
 }
 teslagrad_fps_unlock(1);
}
static void install_loading_tune(void *module){
 teslagrad_icall=((void*(*)(void*,const char*))(base+0x42328))(module,"il2cpp_resolve_icall");
}
