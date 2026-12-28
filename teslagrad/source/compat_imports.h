#pragma once
#include <errno.h>
#include <sys/auxv.h>
#include "native_sync.h"
static uintptr_t teslagrad_stack_guard;
static void teslagrad_initialize_guard(void){
 if(!portcompat_secure_guard(&teslagrad_stack_guard))_exit(87);
}
/* Private opaque OpenSL configuration ID understood by this host's optional
 * interface path. The stream's play and buffer-queue interfaces stay original. */
static const unsigned char teslagrad_config_token[16]={0x4f,0x44,0x44,0x4d,0x41,0x52};
static const void *teslagrad_config_id=teslagrad_config_token;
/* The game runs with redirected files, never a terminal. Avoid passing the
 * Android termios layout to glibc's different structure layout. */
static int teslagrad_tcgetattr(int fd,void *state){(void)fd;(void)state;errno=ENOTTY;return -1;}
static int teslagrad_tcsetattr(int fd,int action,const void *state){(void)fd;(void)action;(void)state;errno=ENOTTY;return -1;}
static int teslagrad_tcflush(int fd,int queue){(void)fd;(void)queue;errno=ENOTTY;return -1;}
static uint32_t teslagrad_sl_create(void **engine,uint32_t options,const void *option_data,uint32_t interfaces,const void *ids,const void *required){
 return ((uint32_t(*)(void**,uint32_t,const void*,uint32_t,const void*,const void*))(base+0x4cce8))(engine,options,option_data,interfaces,ids,required);
}
#define TESLAGRAD_EXTRA_IMPORTS \
 {"sem_init",audio_sem_init},{"sem_wait",audio_sem_wait},{"sem_post",audio_sem_post},{"sem_destroy",audio_sem_destroy}, \
 {"sem_timedwait",audio_sem_timedwait},{"sem_getvalue",audio_sem_getvalue}, \
 {"sem_trywait",audio_sem_trywait},{"sem_open",audio_sem_open}, \
 {"__stack_chk_guard",&teslagrad_stack_guard}, \
 {"tgkill",NULL},{"inet_ntoa",NULL},{"inet_aton",NULL}, \
 {"SL_IID_BUFFERQUEUE",(void*)(base+0x7d618)},{"SL_IID_ENGINE",(void*)(base+0x7d630)},{"SL_IID_PLAY",(void*)(base+0x7d628)}, \
 {"slCreateEngine",teslagrad_sl_create},{"lrintf",NULL},{"mkstemp",NULL},{"pthread_setschedparam",NULL}, \
 {"SL_IID_ANDROIDCONFIGURATION",&teslagrad_config_id}, \
 {"atof",NULL},{"getc",NULL},{"wctype",NULL},{"iswctype",NULL},{"wcsftime",NULL}, \
 {"tcgetattr",teslagrad_tcgetattr},{"tcsetattr",teslagrad_tcsetattr},{"tcflush",teslagrad_tcflush},
