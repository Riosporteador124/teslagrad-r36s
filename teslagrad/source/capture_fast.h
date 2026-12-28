/* A bounded, explicit diagnostic request. One bulk file write, preserving
 * GLES3 pixel-pack state and the caller's read framebuffer. */
static void capture_fast(int w,int h){
 if(access("capture.req",F_OK))return;unlink("capture.req");
 if(w<=0||h<=0||w>1920||h>1920)return;
 static void *gles;static void(*read)(int,int,int,int,unsigned,unsigned,void*),(*get)(unsigned,int*),(*bind)(unsigned,unsigned),(*buffer)(unsigned,unsigned),(*store)(unsigned,int);
 if(!gles){gles=dlopen("libGLESv2.so.2",RTLD_LAZY|RTLD_LOCAL);if(!gles)return;
  read=dlsym(gles,"glReadPixels");get=dlsym(gles,"glGetIntegerv");bind=dlsym(gles,"glBindFramebuffer");buffer=dlsym(gles,"glBindBuffer");store=dlsym(gles,"glPixelStorei");}
 if(!read||!get||!bind||!buffer||!store)return;
 size_t count=(size_t)w*h;unsigned char *rgba=malloc(count*4),*rgb=malloc(count*3);
 if(!rgba||!rgb){free(rgba);free(rgb);return;}
 double began=now();int old_fbo,old_buffer,pack[4];const unsigned names[]={0x0d05,0x0d02,0x0d03,0x0d04};
 get(0x8caa,&old_fbo);get(0x88ed,&old_buffer);buffer(0x88eb,0);
 for(int i=0;i<4;i++){get(names[i],pack+i);store(names[i],i?0:1);}
 bind(0x8ca8,0);read(0,0,w,h,0x1908,0x1401,rgba);bind(0x8ca8,old_fbo);
 for(int i=0;i<4;i++)store(names[i],pack[i]);buffer(0x88eb,old_buffer);
 for(int y=0;y<h;y++)for(int x=0;x<w;x++){
  size_t dest=((size_t)y*w+x)*3,src=((size_t)(h-y-1)*w+x)*4;
  rgb[dest]=rgba[src];rgb[dest+1]=rgba[src+1];rgb[dest+2]=rgba[src+2];
 }free(rgba);
 FILE *f=fopen("capture.ppm.staging","wb");
 if(f){fprintf(f,"P6\n%d %d\n255\n",w,h);int ok=fwrite(rgb,3,count,f)==count;int closed=fclose(f)==0;
  if(ok&&closed){rename("capture.ppm.staging","capture.ppm");fprintf(stderr,"[teslagrad/capture] frame=%u size=%dx%d milliseconds=%.1f\n",frame,w,h,(now()-began)*1000);}}
 free(rgb);
}
