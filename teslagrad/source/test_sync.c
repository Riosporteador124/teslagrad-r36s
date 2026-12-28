#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>
#include <pthread.h>
#include <signal.h>
#include <assert.h>
#include "native_sync.h"
static uint32_t semaphore[4],notification[4];
static _Atomic unsigned done;
static void handler(int signal){(void)signal;audio_sem_post(notification);}
static void *consumer(void *ignored){
 (void)ignored;
 for(unsigned n=0;n<40000;n++){int rc;do{rc=audio_sem_wait(semaphore);}while(rc&&errno==EINTR);assert(rc==0);atomic_fetch_add(&done,1);}
 return NULL;
}
int main(void){
 uint32_t bounded[4]={0,0x12345678,0x9abcdef0,0x31415926};
 assert(audio_sem_init(bounded,0,2)==0);
 assert(audio_sem_wait(bounded)==0&&audio_sem_wait(bounded)==0);
 assert(audio_sem_trywait(bounded)==-1&&errno==EAGAIN);
 struct timespec until;clock_gettime(CLOCK_REALTIME,&until);until.tv_nsec+=20000000;
 if(until.tv_nsec>=1000000000){until.tv_nsec-=1000000000;until.tv_sec++;}
 assert(audio_sem_timedwait(bounded,&until)==-1&&errno==ETIMEDOUT);
 assert(bounded[1]==0x12345678&&bounded[2]==0x9abcdef0&&bounded[3]==0x31415926);
 audio_sem_init(notification,0,0);struct sigaction sa={.sa_handler=handler};sigemptyset(&sa.sa_mask);assert(!sigaction(SIGUSR1,&sa,NULL));
 for(int n=0;n<10000;n++){raise(SIGUSR1);assert(!audio_sem_wait(notification));}
 audio_sem_init(semaphore,0,0);pthread_t threads[4];
 for(int i=0;i<4;i++)assert(!pthread_create(threads+i,NULL,consumer,NULL));
 for(unsigned n=0;n<160000;n++)assert(!audio_sem_post(semaphore));
 for(int i=0;i<4;i++)assert(!pthread_join(threads[i],NULL));
 int remaining=-1;audio_sem_getvalue(semaphore,&remaining);assert(remaining==0&&done==160000);
 assert(!audio_sem_destroy(semaphore));assert(!audio_sem_init(semaphore,0,3));audio_sem_getvalue(semaphore,&remaining);assert(remaining==3);
 puts("PASS: Android object bounds, timeout, 10000 signal posts, 160000 concurrent waits, address reuse");
}
