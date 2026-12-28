#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
static unsigned frame;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
#include "capture_fast.h"
void teslagrad_present_canvas(void);
void afterplace_fps_draw(int,int);
void afterplace_fps_complete(void);
void teslagrad_test_touch_poll(void);
int SDL_GL_SetAttribute(int attr,int value){static int(*real)(int,int);if(!real)real=dlsym(RTLD_NEXT,"SDL_GL_SetAttribute");if(attr==17&&value==2)value=3;return real?real(attr,value):-1;}
int SDL_GL_SetSwapInterval(int requested){
 static int(*real)(int);if(!real)real=dlsym(RTLD_NEXT,"SDL_GL_SetSwapInterval");
 int result=real?real(0):-1;
 fprintf(stderr,"[teslagrad/video] swap interval requested=%d applied=0 result=%d\n",requested,result);return result;
}
void SDL_GL_SwapWindow(void *window){
 static void(*swap)(void*),(*size)(void*,int*,int*);
 if(!swap){swap=dlsym(RTLD_NEXT,"SDL_GL_SwapWindow");size=dlsym(RTLD_NEXT,"SDL_GL_GetDrawableSize");}
 ++frame;teslagrad_test_touch_poll();int w=0,h=0;if(size)size(window,&w,&h);
 if(w>0&&h>0){teslagrad_present_canvas();afterplace_fps_draw(w,h);capture_fast(w,h);}
 if(swap){swap(window);afterplace_fps_complete();}
}
