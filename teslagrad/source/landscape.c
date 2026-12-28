#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <stdatomic.h>
#include <pthread.h>
static _Atomic uint64_t requested_canvas;
void afterplace_request_canvas(int w,int h){atomic_store_explicit(&requested_canvas,((uint64_t)(uint32_t)w<<32)|(uint32_t)h,memory_order_release);}
/* A real GLES3 framebuffer, keeping the Android landscape canvas intact. */
static void *(*real_proc)(const char*);
static void *proc(const char *name) {
 /* Unity resolves imports before SDL has made its first EGL context current.
  * libGLES entry points already exist at that stage; SDL may return NULL. */
 static void *gles;if(!gles)gles=dlopen("libGLESv2.so.2",RTLD_LAZY|RTLD_LOCAL);
 void *value=gles?dlsym(gles,name):NULL;
 if(!value){if(!real_proc)real_proc=dlsym(RTLD_NEXT,"SDL_GL_GetProcAddress");value=real_proc?real_proc(name):NULL;}
 return value;
}
static int active(void) {static __thread int enabled=-1;if(enabled<0)enabled=getenv("TESLAGRAD_LETTERBOX")!=NULL;return enabled;}
/* GL objects and bindings belong to a context, which Unity can move between
 * threads. Track names by context so they remain consistent after migration. */
typedef struct {void *context;unsigned canvas,colour,depth,draw,read;int width,height;} CanvasContext;
static CanvasContext contexts[32];static pthread_mutex_t context_lock=PTHREAD_MUTEX_INITIALIZER;
static __thread CanvasContext *selected;
#define canvas (selected->canvas)
#define colour (selected->colour)
#define depth (selected->depth)
#define draw (selected->draw)
#define read (selected->read)
#define canvas_width (selected->width)
#define canvas_height (selected->height)
static __thread int presenting,capturing;
extern int teslagrad_panel_width(void),teslagrad_panel_height(void);
extern void teslagrad_set_drawable_size(int,int);
static void (*bind_fb)(unsigned,unsigned);
static void (*get_int)(unsigned,int*);
static void safe_bind(unsigned target,unsigned buffer){
 static __thread int sync_binding=-1;
 if(sync_binding<0){const char *value=getenv("AFTERPLACE_SYNC_BIND");sync_binding=!value||strcmp(value,"0");}
 if(sync_binding){
  int current=0;get_int(target==0x8ca8?0x8caa:0x8ca6,&current);
  if((unsigned)current!=buffer){static void (*finish)(void);if(!finish)finish=proc("glFinish");if(finish)finish();}
 }
 bind_fb(target,buffer);
}
static int select_context(void){
 static void *(*current)(void);
 if(!current)current=dlsym(RTLD_NEXT,"SDL_GL_GetCurrentContext");
 void *context=current?current():NULL;
 if(!context)return 0;if(selected&&selected->context==context)return 1;
 pthread_mutex_lock(&context_lock);CanvasContext *found=NULL;
 for(unsigned i=0;i<32;i++)if(contexts[i].context==context){found=contexts+i;break;}
 if(!found)for(unsigned i=0;i<32;i++)if(!contexts[i].context){found=contexts+i;found->context=context;break;}
 selected=found;pthread_mutex_unlock(&context_lock);if(!selected)_Exit(96);return 1;
}
static int ensure_canvas(void) {
 if(!select_context())return 0;
 uint64_t request=atomic_load_explicit(&requested_canvas,memory_order_acquire);
 int cw=request?(int)(request>>32):teslagrad_panel_width(),ch=request?(int)(request&0xffffffffu):teslagrad_panel_height();
 if(canvas&&canvas_width==cw&&canvas_height==ch)return 1;
 bind_fb=proc("glBindFramebuffer");get_int=proc("glGetIntegerv");
 void (*gen_fb)(int,unsigned*)=proc("glGenFramebuffers"),(*gen_rb)(int,unsigned*)=proc("glGenRenderbuffers");
 void (*bind_rb)(unsigned,unsigned)=proc("glBindRenderbuffer"),(*storage)(unsigned,unsigned,int,int)=proc("glRenderbufferStorage");
 void (*attach)(unsigned,unsigned,unsigned,unsigned)=proc("glFramebufferRenderbuffer");
 unsigned (*status)(unsigned)=proc("glCheckFramebufferStatus");
 int old_fb=0,old_rb=0;get_int(0x8ca6,&old_fb);get_int(0x8ca7,&old_rb);
 if(canvas){
  void (*delete_fb)(int,const unsigned*)=proc("glDeleteFramebuffers"),(*delete_rb)(int,const unsigned*)=proc("glDeleteRenderbuffers");
  if(old_fb==(int)canvas)old_fb=0;if(old_rb==(int)colour||old_rb==(int)depth)old_rb=0;
  delete_fb(1,&canvas);delete_rb(1,&colour);delete_rb(1,&depth);canvas=colour=depth=0;
 }
 canvas_width=cw;canvas_height=ch;
 gen_fb(1,&canvas);bind_fb(0x8d40,canvas);
 gen_rb(1,&colour);bind_rb(0x8d41,colour);storage(0x8d41,0x8058,cw,ch);attach(0x8d40,0x8ce0,0x8d41,colour);
 gen_rb(1,&depth);bind_rb(0x8d41,depth);storage(0x8d41,0x88f0,cw,ch);attach(0x8d40,0x821a,0x8d41,depth);
 unsigned complete=status(0x8d40);fprintf(stderr,"[teslagrad/video] GLES3 canvas %dx%d status=%#x\n",cw,ch,complete);
 if(complete!=0x8cd5)_Exit(96);
 bind_rb(0x8d41,old_rb);bind_fb(0x8d40,old_fb);
 return 1;
}
static void canvas_bind(unsigned target,unsigned buffer) {
 if(!active()){((void(*)(unsigned,unsigned))proc("glBindFramebuffer"))(target,buffer);return;}
 if(!ensure_canvas()){((void(*)(unsigned,unsigned))proc("glBindFramebuffer"))(target,buffer);return;}
 if(target==0x8d40 || target==0x8ca9)draw=buffer;
 if(target==0x8d40 || target==0x8ca8)read=buffer;
 safe_bind(target,buffer?buffer:canvas);
}
static void canvas_get(unsigned target,int *value) {
 static void (*get)(unsigned,int*);if(!get)get=proc("glGetIntegerv");
 get(target,value);
 if(active() && select_context() && (target==0x8ca6 || target==0x8caa) && *value==(int)canvas)*value=0;
}
static void canvas_draw_buffers(int count,const unsigned *buffers) {
 unsigned tmp[16];if(active() && select_context() && !draw && count>=0 && count<=16){for(int i=0;i<count;i++)tmp[i]=buffers[i]==0x405?0x8ce0:buffers[i];buffers=tmp;}
 static void (*set)(int,const unsigned*);if(!set)set=proc("glDrawBuffers");
 set(count,buffers);
}
static void canvas_read_buffer(unsigned buffer) {
 static void (*set)(unsigned);if(!set)set=proc("glReadBuffer");
 if(active() && select_context() && !read && buffer==0x405)buffer=0x8ce0;set(buffer);
}
static void canvas_invalidate(unsigned target,int count,const unsigned *buffers) {
 unsigned tmp[16];if(active() && select_context() && !(target==0x8ca8?read:draw) && count>=0 && count<=16){for(int i=0;i<count;i++)tmp[i]=buffers[i]==0x1800?0x8ce0:buffers[i]==0x1801?0x8d00:buffers[i]==0x1802?0x8d20:buffers[i];buffers=tmp;}
 static void (*invalidate)(unsigned,int,const unsigned*);if(!invalidate)invalidate=proc("glInvalidateFramebuffer");
 invalidate(target,count,buffers);
}
static void canvas_delete(int count,const unsigned *buffers){
 static void (*real)(int,const unsigned*);if(!real)real=proc("glDeleteFramebuffers");
 if(!active()||!select_context()){real(count,buffers);return;}
 int owned=0,restore_draw=0,restore_read=0;
 if(count<0){real(count,buffers);return;}
 for(int i=0;i<count;i++){
  if(buffers[i]&&buffers[i]==canvas){owned=1;continue;}
  if(buffers[i]&&buffers[i]==draw)restore_draw=1;
  if(buffers[i]&&buffers[i]==read)restore_read=1;
 }
 /* GLES owns the lifetime of work already queued against deleted objects.
  * A CPU/GPU glFinish for each name serializes the entire renderer. */
 if(!owned)real(count,buffers);
 else for(int i=0;i<count;i++)if(buffers[i]!=canvas)real(1,buffers+i);
 /* Deleting a bound FBO binds the physical default. Virtual default zero
  * must still render into our complete landscape canvas. */
 if(restore_draw){draw=0;bind_fb(0x8ca9,canvas);}
 if(restore_read){read=0;bind_fb(0x8ca8,canvas);}
}
void *SDL_GL_GetProcAddress(const char *name) {
 if(!name)return NULL;
 void *value=proc(name);if(!active())return value;
 if(!strcmp(name,"glBindFramebuffer"))return canvas_bind;
 if(!strcmp(name,"glDeleteFramebuffers"))return canvas_delete;
 if(!strcmp(name,"glGetIntegerv"))return canvas_get;
 if(!strcmp(name,"glDrawBuffers"))return canvas_draw_buffers;
 if(!strcmp(name,"glReadBuffer"))return canvas_read_buffer;
 if(!strcmp(name,"glInvalidateFramebuffer"))return canvas_invalidate;
 return value;
}
void teslagrad_present_canvas(void) {
 if(!active() || !select_context() || presenting || !canvas)return;
 presenting=1;
 if(getenv("AFTERPLACE_SYNC_FRAME")){static void (*finish)(void);if(!finish)finish=proc("glFinish");if(finish)finish();}
 static void (*blit)(int,int,int,int,int,int,int,int,unsigned,unsigned);
 static void (*disable)(unsigned),(*enable)(unsigned);
 static unsigned char (*is_enabled)(unsigned);
 static void (*mask)(unsigned char,unsigned char,unsigned char,unsigned char);
 static void *(*current_window)(void);
 static void (*size)(void*,int*,int*);
 if(!blit) {
  blit=proc("glBlitFramebuffer");disable=proc("glDisable");enable=proc("glEnable");
  is_enabled=proc("glIsEnabled");mask=proc("glColorMask");
  current_window=dlsym(RTLD_NEXT,"SDL_GL_GetCurrentWindow");size=dlsym(RTLD_NEXT,"SDL_GL_GetDrawableSize");
 }
 int w=0,h=0;
 void *window=current_window?current_window():NULL;
 if(window&&size)size(window,&w,&h);
 if(w<=0||h<=0){presenting=0;return;}
 teslagrad_set_drawable_size(w,h);
 int old_draw=0,old_read=0,old_mask[4];
 get_int(0x8ca6,&old_draw);get_int(0x8caa,&old_read);get_int(0xc23,old_mask);
 unsigned char scissor=is_enabled(0xc11);disable(0xc11);mask(1,1,1,1);
 safe_bind(0x8ca9,0);safe_bind(0x8ca8,canvas);
 int cw=canvas_width,ch=canvas_height;
 blit(0,0,cw,ch,0,0,w,h,0x4000,(cw==w&&ch==h)?0x2600:0x2601);
 safe_bind(0x8ca9,old_draw);safe_bind(0x8ca8,old_read);
 mask(old_mask[0],old_mask[1],old_mask[2],old_mask[3]);if(scissor)enable(0xc11);
 presenting=0;
}
void sparklite_framebuffer_capture(int start) {
 if(!active() || !select_context() || !canvas)return;
 if(start){teslagrad_present_canvas();bind_fb(0x8d40,0);void afterplace_fps_draw(int,int);void *(*window)(void)=dlsym(RTLD_NEXT,"SDL_GL_GetCurrentWindow");void (*size)(void*,int*,int*)=dlsym(RTLD_NEXT,"SDL_GL_GetDrawableSize");int w=720,h=720;if(window&&size)size(window(),&w,&h);afterplace_fps_draw(w,h);capturing=1;}
 else if(capturing){bind_fb(0x8ca9,draw?draw:canvas);bind_fb(0x8ca8,read?read:canvas);capturing=0;}
}
void SDL_GL_GetDrawableSize(void *window,int *w,int *h){
 static void(*real)(void*,int*,int*);if(!real)real=dlsym(RTLD_NEXT,"SDL_GL_GetDrawableSize");
 if(real)real(window,w,h);
 if(active()){
  if(real&&w&&h)teslagrad_set_drawable_size(*w,*h);
  if(w)*w=teslagrad_panel_width();
  if(h)*h=teslagrad_panel_height();
 }
}
void SDL_GetWindowSize(void *window,int *w,int *h){
 static void(*real)(void*,int*,int*);if(!real)real=dlsym(RTLD_NEXT,"SDL_GetWindowSize");
 if(real)real(window,w,h);if(active()){if(w)*w=teslagrad_panel_width();if(h)*h=teslagrad_panel_height();}
}
