/* Android's 32-bit semaphore counter lives inside the original object.
 * The low bit records sharing; upper bits hold a signed count, with -1
 * meaning contention. No allocation, pointer table, mutex or retained nodes.
 * ABI reference: AOSP bionic libc/bionic/semaphore.cpp, android-8.1.0_r1. */
#include <stdatomic.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <limits.h>
#define ANDROID_SEM_MAX 0x3fffffff
_Static_assert(ATOMIC_INT_LOCK_FREE==2,"Signal handlers require lock-free atomics");
static int native_sem_take(void *key,int contended){
 _Atomic unsigned *counter=key;unsigned state=atomic_load_explicit(counter,memory_order_relaxed);
 for(;;){
  int value=(int)state>>1;
  if(value<0||(!value&&!contended))return 0;
  unsigned next=value>0?state-2:0xfffffffeu|(state&1);
  if(atomic_compare_exchange_weak(counter,&state,next))return value>0;
 }
}
static int audio_sem_init(void *key,int shared,unsigned value){
 if(!key||value>ANDROID_SEM_MAX){errno=EINVAL;return -1;}
 atomic_store((_Atomic unsigned*)key,(value<<1)|(shared!=0));return 0;
}
static int audio_sem_wait(void *key){
 _Atomic unsigned *counter=key;
 for(;;){
  if(native_sem_take(key,1))return 0;
  unsigned shared=atomic_load_explicit(counter,memory_order_relaxed)&1;
  int result=syscall(SYS_futex,key,FUTEX_WAIT|(shared?0:FUTEX_PRIVATE_FLAG),0xfffffffeu|shared,NULL,NULL,0);
  if(result<0&&errno==EINTR)return -1;
 }
}
static int audio_sem_post(void *key){
 _Atomic unsigned *counter=key;unsigned state=atomic_load_explicit(counter,memory_order_relaxed);
 for(;;){
  int value=(int)state>>1;
  if(value==ANDROID_SEM_MAX){errno=EOVERFLOW;return -1;}
  unsigned next=value<0?2|(state&1):state+2;
  if(atomic_compare_exchange_weak(counter,&state,next)){
   if(value<0)syscall(SYS_futex,key,FUTEX_WAKE|((state&1)?0:FUTEX_PRIVATE_FLAG),INT_MAX,NULL,NULL,0);
   return 0;
  }
 }
}
static int audio_sem_timedwait(void *key,const struct timespec *until){
 if(native_sem_take(key,0))return 0;
 if(!until||until->tv_nsec<0||until->tv_nsec>=1000000000L){errno=EINVAL;return -1;}
 if(until->tv_sec<0){errno=ETIMEDOUT;return -1;}
 for(;;){
  if(native_sem_take(key,1))return 0;
  unsigned shared=atomic_load_explicit((_Atomic unsigned*)key,memory_order_relaxed)&1;
  int operation=FUTEX_WAIT_BITSET|FUTEX_CLOCK_REALTIME|(shared?0:FUTEX_PRIVATE_FLAG);
  int result=syscall(SYS_futex,key,operation,0xfffffffeu|shared,until,NULL,FUTEX_BITSET_MATCH_ANY);
  if(result<0&&(errno==ETIMEDOUT||errno==EINTR))return -1;
 }
}
static int audio_sem_getvalue(void *key,int *value){
 int count=(int)atomic_load((_Atomic unsigned*)key)>>1;*value=count<0?0:count;return 0;
}
static int audio_sem_trywait(void *key){
 if(native_sem_take(key,0))return 0;errno=EAGAIN;return -1;
}
static int audio_sem_destroy(void *key){(void)key;return 0;}
static void *audio_sem_open(const char *name,int flags,...){(void)name;(void)flags;errno=ENOSYS;return (void*)-1;}
