// SPDX-License-Identifier: GPL-2.0-or-later
#include <X11/Xcursor/Xcursor.h>
#include <X11/cursorfont.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/Xpresent.h>
#include <poll.h>
#include <time.h>
#include <math.h>
#include <fcntl.h>
#include <sys/file.h>
#include <pthread.h>
#include <stdatomic.h>
#include <X11/Xlib-xcb.h>

static long long micros(void){
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return 1000000LL*t.tv_sec+t.tv_nsec/1000;
}
static long desktop_value(Display *d,Window root,const char *name){
    Atom type; int fmt; unsigned long n,left; unsigned char *data=NULL;
    XGetWindowProperty(d,root,XInternAtom(d,name,False),0,1,False,XA_CARDINAL,
                       &type,&fmt,&n,&left,&data);
    long v=(data && n && fmt==32)?(long)*(unsigned long*)data:-1;
    if(data) XFree(data);
    return v;
}
// Snapshot settings once per press, including any changes saved by Settings.
static struct SwipePrefs { int enabled, speed, indicator, size, bounce, effect, orientation, buffered; } swipePrefs;
static void read_swipe_preferences(void){
    swipePrefs=(struct SwipePrefs){1,100,2,150,1,2,0,1};
    const char *base=getenv("XDG_CONFIG_HOME");
    int fallback=!base || !*base;
    if(fallback)base=getenv("HOME");
    if(!base)return;
    char path[4096],line[512],key[64],value[32];
    int n=snprintf(path,sizeof path,"%s%s/skippy-deq/skippy-xd/skippy-xd.rc",
                   base,fallback?"/.config":"");
    if(n<0 || (size_t)n>=sizeof path)return;
    FILE *file=fopen(path,"r");
    if(!file)return;
    int section=0;
    while(fgets(line,sizeof line,file)){
        if(sscanf(line," [%63[^]]",key)==1){
            section=!strcmp(key,"deq");
            continue;
        }
        if(!section || sscanf(line," %63[^ =\t] = %31s",key,value)!=2)continue;
        char *end;
        long v=strtol(value,&end,10);
        if(*end)continue;
        if(!strcmp(key,"swipeEnabled") && (v==0 || v==1))swipePrefs.enabled=v;
        if(!strcmp(key,"swipeIndicator") && v>=0 && v<=2)swipePrefs.indicator=v;
        if(!strcmp(key,"swipeBounce") && (v==0 || v==1))swipePrefs.bounce=v;
        if(!strcmp(key,"swipeEffect") && v>=0 && v<=3)swipePrefs.effect=v;
        if(!strcmp(key,"swipeAxis") && v>=0 && v<=2)swipePrefs.orientation=v;
        if(!strcmp(key,"swipeBuffer") && (v==0 || v==1))swipePrefs.buffered=v;
        if(!strcmp(key,"swipeSpeed"))swipePrefs.speed=v<50?50:v>120?120:(int)v;
        if(!strcmp(key,"swipeSize") && v>=75 && v<=200)swipePrefs.size=v;
    }
    fclose(file);
}
#include <X11/extensions/Xrandr.h>
// EWMH orientation describes numbering order, not the physical axis.
static struct { int vertical,reverse; } axis;
static void read_axis(Display *d,Window root){
    axis.vertical=axis.reverse=0;
    if(swipePrefs.orientation){
        axis.vertical=swipePrefs.orientation==2;
        return;
    }
    Atom type; int format; unsigned long n,left; unsigned char *data=NULL;
    if(XGetWindowProperty(d,root,XInternAtom(d,"_NET_DESKTOP_LAYOUT",False),
            0,4,False,XA_CARDINAL,&type,&format,&n,&left,&data)==Success &&
            type==XA_CARDINAL && format==32 && n>=3){
        unsigned long *v=(unsigned long *)data;
        long count=desktop_value(d,root,"_NET_NUMBER_OF_DESKTOPS");
        unsigned long corner=n>=4?v[3]:0;
        axis.vertical=(v[1]==1 && v[2]!=1) ||
            (!v[1] && count>1 && v[2]>=(unsigned long)count) ||
            (!v[1] && !v[2] && v[0]==1);
        axis.reverse=axis.vertical?(corner==2 || corner==3):(corner==1 || corner==2);
    }
    if(data)XFree(data);
}
#include "indicator.h"
static void request_desktop(Display *d,Window root,int target){
    XEvent msg={0};
    msg.xclient.type=ClientMessage; msg.xclient.window=root;
    msg.xclient.message_type=XInternAtom(d,"_NET_CURRENT_DESKTOP",False);
    msg.xclient.format=32; msg.xclient.data.l[0]=target;
    msg.xclient.data.l[1]=CurrentTime;
    XSendEvent(d,root,False,SubstructureNotifyMask|SubstructureRedirectMask,&msg);
    XFlush(d);
}
typedef struct {
    Window root,cover;
    int w,h,from,to,dir,opcode,length,vertical;
    Picture faces[2];
    Pixmap src,dst,buf,spare;
    Picture spareCanvas,thirdCanvas;
    Pixmap third;
    long long ust,msc,target;
    double period;
    int pending,missed;
    GC gc;
    XID eid;
    unsigned serial,slow;
    long long last,sum,max;
    int samples,gap;
    long long begin;
    long long prepared;
    atomic_int layers;
    int reused, fresh;
    Picture canvas,shadow;
    int feather,count,phase,rebounding;
    Time grabTime;
    Picture badge;
    int cx,cy,bw,bh,badgePhase;
} Swipe;
static Bool swipe_event(Display *d,XEvent *e,XPointer arg){
    (void)d;
    Swipe *s=(Swipe*)arg;
    return e->type==GenericEvent && e->xcookie.extension==s->opcode &&
           e->xcookie.evtype==PresentCompleteNotify;
}
// Paint one narrow strip. XRender repeats its single row vertically.
static Picture shadow_rows[2];
static int shadow_width;
static void make_shadow(Display *d,Swipe *s){
    Pixmap row=XCreatePixmap(d,s->root,s->vertical?1:s->feather,s->vertical?s->feather:1,32);
    XRenderPictureAttributes repeat={.repeat=RepeatNormal};
    s->shadow=XRenderCreatePicture(d,row,XRenderFindStandardFormat(d,PictStandardARGB32),
                                  CPRepeat,&repeat);
    XFreePixmap(d,row);
    for(int i=0;i<s->feather;i++){
        double u=1.-i/(double)s->feather;
        XRenderColor c={0,0,0,(unsigned short)(65535.*(.32*u*u*u+.13*exp(-i*.27)))};
        int k=s->dir>0?i:s->feather-i-1;
        XRenderFillRectangle(d,PictOpSrc,s->shadow,&c,s->vertical?0:k,s->vertical?k:0,1,1);
    }
}
static void warm_shadows(Display *d,Window root,int w){
    int width=(int)fmax(32,fmin(112,w*.038));
    if(width==shadow_width)return;
    for(int i=0;i<2;i++){
        Swipe strip={.root=root,.dir=i?1:-1,.feather=width};
        make_shadow(d,&strip);
        if(shadow_rows[i])XRenderFreePicture(d,shadow_rows[i]);
        shadow_rows[i]=strip.shadow;
    }
    shadow_width=width;
    XFlush(d);
}
// Composite into the slide buffer so the indicator never takes input or focus.
static void center_badge(Display *d,Swipe *s,int x,int y){
    s->cx=s->w/2; s->cy=s->h/2;
    s->badgePhase=-1;
    int major,minor,n=0;
    if(!XRRQueryVersion(d,&major,&minor) || (major==1 && minor<5))return;
    XRRMonitorInfo *mon=XRRGetMonitors(d,s->root,True,&n);
    for(int i=0;mon && i<n;i++){
        XRRMonitorInfo m=mon[i];
        if(x>=m.x && x<m.x+m.width && y>=m.y && y<m.y+m.height){
            s->cx=m.x+m.width/2; s->cy=m.y+m.height/2;
            break;
        }
    }
    if(mon)XRRFreeMonitors(mon);
}
static void draw_badge(Display *d,Swipe *s,int entering){
    int phase=lround(32.*unit(1.15*entering/s->length));
    if(phase!=s->badgePhase){
        XcursorImage *im=workspace_image(s->count,s->from,s->to,phase/32.);
        if(!im)return;
        s->bw=im->width; s->bh=im->height;
        XImage *image=XCreateImage(d,DefaultVisual(d,DefaultScreen(d)),32,ZPixmap,
                                   0,(char*)im->pixels,s->bw,s->bh,32,0);
        if(!image){XcursorImageDestroy(im);return;}
        Pixmap pix=XCreatePixmap(d,s->root,s->bw,s->bh,32);
        GC gc=XCreateGC(d,pix,0,NULL);
        XPutImage(d,pix,gc,image,0,0,0,0,s->bw,s->bh);
        XFreeGC(d,gc);
        image->data=NULL;
        XDestroyImage(image);
        XcursorImageDestroy(im);
        if(s->badge)XRenderFreePicture(d,s->badge);
        s->badge=XRenderCreatePicture(d,pix,XRenderFindStandardFormat(d,PictStandardARGB32),0,NULL);
        XFreePixmap(d,pix);
        s->badgePhase=phase;
    }
    Picture mask=None;
    double opacity=unit(20.*(s->length-entering)/s->length);
    if(opacity<1.){
        XRenderColor alpha={0,0,0,(unsigned short)lround(65535.*opacity)};
        mask=XRenderCreateSolidFill(d,&alpha);
    }
    XRenderComposite(d,PictOpOver,s->badge,mask,s->canvas,0,0,0,0,
                     s->cx-s->bw/2,s->cy-s->bh/2,s->bw,s->bh);
    if(mask)XRenderFreePicture(d,mask);
}
#include "cube.h"
// Wait for the oldest submitted surface before drawing into it again.
static void finish_frame(Display *d,Swipe *s){
    if(s->pending){
        --s->pending;
        long long until=micros()+42000;
        struct pollfd fd={.fd=ConnectionNumber(d),.events=POLLIN};
        while(micros()<until){
            XEvent ev;
            if(XCheckIfEvent(d,&ev,swipe_event,(XPointer)s)){
                if(!XGetEventData(d,&ev.xcookie))continue;
                XPresentCompleteNotifyEvent *p=ev.xcookie.data;
                int done=p->eid==s->eid && p->serial_number==s->serial-s->pending;
                if(done && p->ust && p->msc){
                    if(s->msc && p->msc>(unsigned long long)s->msc){
                        long long ticks=p->msc-s->msc;
                        double interval=(p->ust-s->ust)/(double)ticks;
                        if(interval>=3000 && interval<=50000)s->period=interval;
                        if(ticks>1){
                            s->missed+=ticks-1;
                            fprintf(stderr,"miss at frame %d bounce=%d ticks=%lld\n",s->samples+1,s->rebounding,ticks);
                        }
                    }
                    s->msc=p->msc;s->ust=p->ust;
                }
                XFreeEventData(d,&ev.xcookie);
                if(done)goto timed;
            }else if(poll(&fd,1,2)>0) XEventsQueued(d,QueuedAfterReading);
        }
        XPresentFreeInput(d,s->cover,s->eid);s->eid=0;s->pending=0;
    }
    long long delay=s->last+16000-micros(); if(delay>0)usleep(delay);
    XCopyArea(d,s->buf,s->cover,s->gc,0,0,s->w,s->h,0,0);
    XFlush(d);
timed:;
    long long now=micros(),dt=now-s->last;
    if(!s->last && s->begin){
        fprintf(stderr,"first present %.1f ms\n",(now-s->begin)/1000.);
        s->begin=0;
    }
    if(s->last){
        ++s->samples;s->sum+=dt;
        if(dt>s->max)s->max=dt;
        if(dt>25000)++s->slow;
    }
    s->last=now;
}
static void slide(Display *d,Swipe *s,int dx){
    int w=s->length,n=abs(dx),vertical=s->vertical;
    int entering=n>s->gap?n-s->gap:0;
    int curtain=swipePrefs.effect==1;
    int offset=curtain?0:(entering?s->gap+(int)lround(.80*entering):n);
    int space=offset>entering?offset-entering:0;
    if(s->rebounding)space=w-entering;
    int leaving=w-entering-space;
    if(swipePrefs.effect>=2 && !s->rebounding && entering<w){
        cube(d,s,entering);
    }else{
        int pos=dx>0?entering+space:0;
        int src=curtain?pos:(dx<0?offset:0);
        int start=dx<0?leaving:entering;
        int dst=dx<0?w-entering:0;
        int skip=dx>0?w-entering:0;
        if(vertical){
            if(leaving)XCopyArea(d,s->src,s->buf,s->gc,0,src,s->w,leaving,0,pos);
            if(space)XFillRectangle(d,s->buf,s->gc,0,start,s->w,space);
            if(entering)XCopyArea(d,s->dst,s->buf,s->gc,0,skip,s->w,entering,0,dst);
        }else{
            if(leaving)XCopyArea(d,s->src,s->buf,s->gc,src,0,leaving,s->h,pos,0);
            if(space)XFillRectangle(d,s->buf,s->gc,start,0,space,s->h);
            if(entering)XCopyArea(d,s->dst,s->buf,s->gc,skip,0,entering,s->h,dst,0);
        }
        if(entering && entering<w){
            int edge=dx>0?entering:w-entering;
            int shade=dx>0?edge:edge-s->feather,line=dx>0?edge-1:edge;
            XRenderComposite(d,PictOpOver,s->shadow,None,s->canvas,0,0,0,0,
                vertical?0:shade,vertical?shade:0,vertical?s->w:s->feather,vertical?s->feather:s->h);
            XRenderColor light={0x2424,0x2626,0x2929,0x2929};
            XRenderFillRectangle(d,PictOpOver,s->canvas,&light,vertical?0:line,vertical?line:0,
                vertical?s->w:1,vertical?1:s->h);
        }
    }
    if(!s->rebounding && swipePrefs.indicator==2 && entering<w)draw_badge(d,s,entering);
    if(s->pending && !s->msc){
        XFlush(d);
        finish_frame(d,s);
        if(!s->eid)return;
    }
    if(s->eid){
        // Schedule consecutive refreshes instead of racing the compositor
        // after each completion event. Never queue two copies for one MSC.
        if(s->spare && s->msc){
            if(s->target<s->msc+s->pending)s->target=s->msc+s->pending;
            ++s->target;
        }
        XPresentPixmap(d,s->cover,s->buf,++s->serial,None,None,0,0,None,None,None,
                       PresentOptionCopy,s->target,0,0,NULL,0);
        XFlush(d);
        if(++s->pending==(s->third?3:2)){
            finish_frame(d,s);
            if(!s->eid)return;
        }
        if(s->spare){
            Pixmap p=s->buf;Picture pic=s->canvas;
            s->buf=s->spare;s->canvas=s->spareCanvas;
            if(s->third){
                s->spare=s->third;s->spareCanvas=s->thirdCanvas;
                s->third=p;s->thirdCanvas=pic;
            }else{
                s->spare=p;s->spareCanvas=pic;
            }
            return;
        }
    }
    finish_frame(d,s);
}
// Reconstruct the workspace underneath the cover from redirected frames.
static int capture_workspace(Display *d,Swipe *s,int use_saved){
    s->fresh=0;s->reused=0;
    Window r,parent,*kids=NULL;unsigned count=0;int layers=0;
    if(!XQueryTree(d,s->root,&r,&parent,&kids,&count))return 0;
    Picture dest=XRenderCreatePicture(d,s->dst,
        XRenderFindVisualFormat(d,DefaultVisual(d,DefaultScreen(d))),0,NULL);
    XRenderColor black={0,0,0,65535};
    XRenderFillRectangle(d,PictOpSrc,dest,&black,0,0,s->w,s->h);
    // Batch the geometry and visibility requests instead of a round trip
    // per top-level window. The separate display connection owns this queue.
    xcb_connection_t *conn=XGetXCBConnection(d);
    xcb_get_window_attributes_cookie_t *attrs=calloc(count,sizeof(*attrs));
    xcb_get_geometry_cookie_t *geom=calloc(count,sizeof(*geom));
    if(attrs && geom){
        for(unsigned i=0;i<count;i++){
            attrs[i]=xcb_get_window_attributes(conn,kids[i]);
            geom[i]=xcb_get_geometry(conn,kids[i]);
        }
        xcb_flush(conn);
        for(unsigned i=0;i<count;i++){
            xcb_get_window_attributes_reply_t *a=xcb_get_window_attributes_reply(conn,attrs[i],NULL);
            xcb_get_geometry_reply_t *g=xcb_get_geometry_reply(conn,geom[i],NULL);
            if(a && g && kids[i]!=s->cover && a->_class==XCB_WINDOW_CLASS_INPUT_OUTPUT &&
               a->map_state==XCB_MAP_STATE_VIEWABLE && g->x<s->w && g->y<s->h &&
               g->x+g->width>0 && g->y+g->height>0 && g->width>1 && g->height>1){
                XVisualInfo info={.visualid=a->visual};
                int nv=0;
                XVisualInfo *v=XGetVisualInfo(d,VisualIDMask,&info,&nv);
                XRenderPictFormat *fmt=v?XRenderFindVisualFormat(d,v->visual):NULL;
                if(fmt){
                    // The listener does not drain map events until the worker
                    // joins. Retained pixmaps still show the last painted frame.
                    Pixmap saved=None;
                    int tracked=0;
                    if(use_saved && !a->override_redirect){
                        for(Frame *f=frames;f<frames+256;f++){
                            if(f->frame!=kids[i])continue;
                            tracked=!f->hidden;
                            if(f->hidden && f->w==g->width && f->h==g->height)
                                saved=f->pixels;
                            break;
                        }
                    }
                    if(saved)s->reused++;
                    else if(!tracked && !a->override_redirect && use_saved)s->fresh++;
                    Pixmap pixels=saved?saved:XCompositeNameWindowPixmap(d,kids[i]);
                    Picture src=XRenderCreatePicture(d,pixels,fmt,0,NULL);
                    XRenderComposite(d,PictOpOver,src,None,dest,0,0,0,0,g->x,g->y,g->width,g->height);
                    XRenderFreePicture(d,src); if(!saved)XFreePixmap(d,pixels);++layers;
                }
                if(v)XFree(v);
            }
            free(a);free(g);
        }
    }
    free(attrs);free(geom);
    XFree(kids);XRenderFreePicture(d,dest);XSync(d,False);
    return layers;
}
static void dispose_swipe(Display *d,Swipe *s){
    if(!s->cover)return;
    if(s->eid)XPresentFreeInput(d,s->cover,s->eid);
    if(s->badge)XRenderFreePicture(d,s->badge);
    if(s->thirdCanvas)XRenderFreePicture(d,s->thirdCanvas);
    if(s->third)XFreePixmap(d,s->third);
    if(s->spareCanvas)XRenderFreePicture(d,s->spareCanvas);
    if(s->spare)XFreePixmap(d,s->spare);
    if(s->vertical && s->shadow)XRenderFreePicture(d,s->shadow);
    for(int i=0;i<2;i++)if(s->faces[i])XRenderFreePicture(d,s->faces[i]);
    XRenderFreePicture(d,s->canvas);
    XDestroyWindow(d,s->cover);
    if(s->src)XFreePixmap(d,s->src);
    if(s->dst)XFreePixmap(d,s->dst);
    XFreePixmap(d,s->buf);XFreeGC(d,s->gc);
    XFlush(d);s->cover=None;
}
static int begin_swipe(Display *d,Window root, Swipe *s,int sign){
    long long start=micros();
    int from=desktop_value(d,root,"_NET_CURRENT_DESKTOP");
    int count=desktop_value(d,root,"_NET_NUMBER_OF_DESKTOPS");
    int to=count==2?1-from:from+(axis.reverse?-sign:sign);
    if(from<0 || from>=count || to<0 || to>=count)return 0;
    char cm[64];snprintf(cm,sizeof cm,"_NET_WM_CM_S%d",DefaultScreen(d));
    if(!XGetSelectionOwner(d,XInternAtom(d,cm,False)))return 0;
    XWindowAttributes attr;
    if(!XGetWindowAttributes(d,root,&attr))return 0;
    // Stop speculative overview work before copying the desktop.
    cancel_click();
    int w=attr.width,h=attr.height;
    *s=(Swipe){.root=root,.w=w,.h=h,.from=from,.to=to,.dir=sign,.count=count,.vertical=axis.vertical,.length=axis.vertical?h:w};
    s->src=XCreatePixmap(d,root,w,h,attr.depth);
    s->begin=start;
    s->gap=w/36;
    s->dst=XCreatePixmap(d,root,w,h,attr.depth);
    s->buf=XCreatePixmap(d,root,w,h,attr.depth);
    XGCValues g={.subwindow_mode=IncludeInferiors,.graphics_exposures=False,.foreground=0x14151a};
    s->gc=XCreateGC(d,root,GCSubwindowMode|GCGraphicsExposures|GCForeground,&g);
    XCopyArea(d,root,s->src,s->gc,0,0,w,h,0,0);
    XSetWindowAttributes wa={.override_redirect=True,.background_pixmap=s->src};
    s->cover=XCreateWindow(d,root,0,0,w,h,0,CopyFromParent,InputOutput,CopyFromParent,
                           CWOverrideRedirect|CWBackPixmap,&wa);
    XStoreName(d,s->cover,"DeQ workspace swipe");
    unsigned long bypass=2;
    XChangeProperty(d,s->cover,XInternAtom(d,"_NET_WM_BYPASS_COMPOSITOR",False),
                    XA_CARDINAL,32,PropModeReplace,(unsigned char*)&bypass,1);
    XMapRaised(d,s->cover);
    int event,error;
    if(XPresentQueryExtension(d,&s->opcode,&event,&error))
        s->eid=XPresentSelectInput(d,s->cover,PresentCompleteNotifyMask);
    warm_shadows(d,root,w);
    s->feather=shadow_width;
    if(s->vertical)make_shadow(d,s);
    else s->shadow=shadow_rows[sign>0];
    s->period=16666.67;
    if(swipePrefs.effect>=2){
        if(s->eid && swipePrefs.buffered){
            s->spare=XCreatePixmap(d,root,w,h,attr.depth);
            s->spareCanvas=XRenderCreatePicture(d,s->spare,XRenderFindVisualFormat(d,attr.visual),0,NULL);
        }
        for(int i=0;i<2;i++){
            s->faces[i]=XRenderCreatePicture(d,i?s->dst:s->src,XRenderFindVisualFormat(d,attr.visual),0,NULL);
            XRenderSetPictureFilter(d,s->faces[i],FilterBilinear,NULL,0);
        }
    }
    s->canvas=XRenderCreatePicture(d,s->buf,XRenderFindVisualFormat(d,attr.visual),0,NULL);
    if(swipePrefs.effect<2)request_desktop(d,root,to);
    return 1;
}

// Only the capture worker uses this connection. glide joins it before
// another gesture can begin. Keep X11 setup out of the first frame pair.
static Display *capture_display;
// Do not block the animation loop waiting for XFWM to map its windows.
static void *prepare_target(void *ptr){
    Swipe *s=ptr;
    Display *d=capture_display?capture_display:XOpenDisplay(NULL);
    int layers=0;
    if(d){
        if(swipePrefs.effect>=2){
            // Offset XFWM mapping from submission of the first frame pair.
            // Only the capture worker waits; the renderer keeps running.
            usleep(2500);
            request_desktop(d,s->root,s->to);
        }
        for(int i=0;i<80;i++){
            if(desktop_value(d,s->root,"_NET_CURRENT_DESKTOP")==s->to){
                long long settled=micros()+65000;
                usleep(6500);
                layers=capture_workspace(d,s,1);
                if(s->fresh || !s->reused){
                    // XFWM advertises the new desktop before clients have
                    // repainted. Never publish the provisional scene.
                    // The provisional capture also consumes repaint time.
                    long long remaining=settled-micros();
                    if(remaining>0)usleep(remaining);
                    layers=capture_workspace(d,s,0);
                }
                break;
            }
            usleep(2000);
        }
        if(d!=capture_display)XCloseDisplay(d);
    }
    s->prepared=micros();
    atomic_store(&s->layers,layers?layers:-1);
    return NULL;
}
static void rebound(Display *d,Swipe *s,int span){
    s->rebounding=1;
    for(int i=0;i<2;i++){
        double distance=s->length/(i?120.:40.);
        double duration=fmax(85000.,(i?132000.:210000.)*100./swipePrefs.speed);
        long long start=micros();
        int frames=(int)fmax(2,lround(duration/s->period));
        for(int frame=1;;frame++){
            double t=s->spare && s->eid?unit(frame/(double)frames):unit((micros()-start+16667.)/duration);
            int back=lround(distance*4.*t*(1.-t));
            slide(d,s,s->dir*(span-back));
            if(t>=1.)break;
        }
    }
}
static void glide(Display *d,Swipe *s){
    long long trigger=s->begin;
    pthread_t worker;
    int joined=0;
    if(swipePrefs.effect<2){
        joined=pthread_create(&worker,NULL,prepare_target,s)==0;
        if(!joined)prepare_target(s);
    }
    // Start moving before XFWM finishes mapping the destination. The
    // separator grows only as far as the preparation time requires.
    int prev=0,waits=0,started=0;
    long long tick=micros();
    double ms=0,launch=0,v=0,elapsed=0;
    const double duration=55500./swipePrefs.speed;
    while(1){
        long long now=micros();
        double step=prev?fmin(21.5,(now-tick)/1000.):16.667;
        int rotating=swipePrefs.effect>=2;
        if(rotating && s->eid)step=s->period/1000.;
        tick=now;
        int ready=atomic_load(&s->layers);
        if(ready<0)break;
        int n;
        if(!launch){
            ms+=step;
            // Continuous ramp, limited to a narrow strip on a slow switch.
            double q=(0.12*ms+0.0065*ms*ms)/120.;
            double pos=120.*tanh(q);
            n=(int)lround(pos*s->length/1920.);
            // At most 5.625 degrees during warm-up. The incoming face
            // stays back-facing until asin(1/7), so only src is sampled.
            s->gap=rotating?0:n;
            if(ready && ms>=48.){
                launch=n;
                double speed=(0.12+0.013*ms)*(1.-tanh(q)*tanh(q));
                v=fmin(1.0,speed*duration/(1920.-(rotating?pos:0.)));
            }
        }else{
            elapsed+=step;
            double t=fmin(1.,elapsed/duration),u=1.-t;
            // Match the launch velocity, then coast to zero velocity and
            // acceleration. Stop on the first frame that rounds to the end.
            double left=u*u*u*(1.+(3.-v)*t+1.6*t*t);
            // Preserve a little velocity at impact instead of stopping first.
            if(swipePrefs.bounce)left+=.32*t*t*u;
            n=(int)lround(launch+(s->length+s->gap-launch)*(1.-left));
            if(n>=s->length+s->gap-1)break;
        }
        if(prev==n)++waits;
        if(s->grabTime){
            int phase=(int)lround(32.*unit((n-s->gap)/(double)s->length));
            if(phase!=s->phase){
                show_dots(d,s->count,s->from,s->to,phase/32.,s->grabTime);
                s->phase=phase;
            }
        }
        slide(d,s,s->dir*n);
        // Keep the first two visible frames ahead of the XFWM map burst.
        // The destination is still edge-on, so it is safe to start late.
        if(rotating && !started){
            started=1;
            // Insert a new surface before the first in-flight pixmap.
            // Allocate it only after submitting the first frame.
            if(s->spare && s->eid){
                int screen=DefaultScreen(d);
                s->third=s->spare;s->thirdCanvas=s->spareCanvas;
                s->spare=XCreatePixmap(d,s->root,s->w,s->h,DefaultDepth(d,screen));
                s->spareCanvas=XRenderCreatePicture(d,s->spare,
                        XRenderFindVisualFormat(d,DefaultVisual(d,screen)),0,NULL);
            }
            ms+=s->period/1000.;
            double q=(0.12*ms+0.0065*ms*ms)/120.;
            n=(int)lround(120.*tanh(q)*s->length/1920.);
            slide(d,s,s->dir*n);
            joined=pthread_create(&worker,NULL,prepare_target,s)==0;
            if(!joined)prepare_target(s);
        }
        prev=n;
    }
    int span=s->length+s->gap;
    if(joined)pthread_join(worker,NULL);
    if(atomic_load(&s->layers)>0){
        slide(d,s,s->dir*span);
        if(swipePrefs.bounce)rebound(d,s,span);
    }
    if(s->pending){
        // The most recently submitted surface is at the tail of the ring.
        Pixmap *tail=s->third?&s->third:&s->spare;
        Pixmap final=s->buf;s->buf=*tail;*tail=final;
        while(s->pending)finish_frame(d,s);
    }
    fprintf(stderr,"glide %d->%d dir=%d layers=%d retained=%d ready=%.1fms waits=%d duration=%.1fms frames=%d avg=%.2f max=%.2f slow=%u missed=%d present=%d\n",
       s->from,s->to,s->dir,atomic_load(&s->layers),s->reused,(s->prepared-trigger)/1000.,waits,
       (micros()-trigger)/1000.,s->samples+1,s->sum/1000./(s->samples?s->samples:1),s->max/1000.,s->slow,s->missed,!!s->eid);
    dispose_swipe(d,s);
}
static int overview_open(void){
    const char *runtime=getenv("XDG_RUNTIME_DIR"),*display=getenv("DISPLAY");
    if(!runtime || !display)return 0;
    char path[1024];
    snprintf(path,sizeof path,"%s/skippy-deq-%s/lock",runtime,display);
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if(fd<0)return 0;
    int busy=flock(fd,LOCK_EX|LOCK_NB)!=0;
    close(fd);
    return busy;
}
// Keep the gesture in the main loop so frame-cache events are processed
// between successive workspace switches, even during a long press.
typedef struct {
    int held,disabled,x,y,last;
    Time time;
} Gesture;
static int handle_gesture(Display *d,Window root,Gesture *g,XEvent *e,
                          unsigned button){
    if(e->type==ButtonPress && e->xbutton.button==button){
        read_swipe_preferences();
        read_axis(d,root);
        *g=(Gesture){.held=1,.time=e->xbutton.time,.disabled=!swipePrefs.enabled || overview_open(),.x=e->xbutton.x_root,.y=e->xbutton.y_root};
        current_dots(d,root,g->time);
        return 0;
    }
    if(!g->held)return 0;
    int up=e->type==ButtonRelease && e->xbutton.button==button;
    if(!up && e->type!=MotionNotify)return 0;
    int x=up?e->xbutton.x_root:e->xmotion.x_root;
    int y=up?e->xbutton.y_root:e->xmotion.y_root;
    int dx=x-g->x,dy=y-g->y;
    if(axis.vertical){int t=dx;dx=dy;dy=t;}
    if(up)g->held=0;
    // With two desktops, continuing the same stroke must not bounce back.
    // Follow the furthest point so a short reversal is sufficient.
    if(g->last && dx*g->last>=0){g->x=x;g->y=y;return 0;}
    if(!g->disabled && abs(dx)>=16 && abs(dx)>abs(dy)){
        Swipe s={0};
        int dir=dx>0?1:-1;
        if(begin_swipe(d,root,&s,dir)){
            g->last=dir;
            if(!up)s.grabTime=g->time;
            if(swipePrefs.indicator==2)center_badge(d,&s,g->x,g->y);
            glide(d,&s);
            if(up)return 0;
            // Discard only motion from the completed animation. Stop at
            // release so a new press remains intact in the event queue.
            g->x=x;g->y=y;
            XSync(d,False);
            XEvent pending;
            while(XCheckMaskEvent(d,ButtonReleaseMask|ButtonMotionMask|PointerMotionMask,&pending)){
                if(pending.type==ButtonRelease && pending.xbutton.button==button){
                    g->held=0;break;
                }
                if(pending.type==MotionNotify){
                    g->x=pending.xmotion.x_root;g->y=pending.xmotion.y_root;
                }
            }
            if(g->held)current_dots(d,root,g->time);
            return 0;
        }
        g->disabled=1;
    }
    return up && !g->last;
}
