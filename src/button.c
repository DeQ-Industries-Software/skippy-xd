// SPDX-License-Identifier: GPL-2.0-or-later
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

static _Thread_local int failed;
static int on_error(Display *d, XErrorEvent *e) {
    (void)d; (void)e;
    failed = 1;
    return 0;
}

#include <X11/Xatom.h>
#include <X11/extensions/Xcomposite.h>

// Name the compositor's existing storage while mapped. Only unmapped
// frames retain extra storage. Publish handles on our short-lived owner.
typedef struct {
    Window frame;
    Pixmap pixels;
    int w, h, hidden;
    unsigned long age;
} Frame;
static Frame frames[256];
static unsigned long serial;
static Atom cache_atom;

static void publish_frames(Display *d, Window owner) {
    unsigned long pairs[512], bytes = 0;
    int n = 0;
    for (Frame *p = frames; p < frames+256; ++p)
        if (p->hidden) bytes += 4UL*p->w*p->h;
    while (bytes > 128UL*1024*1024) {
        Frame *old = NULL;
        for (Frame *p = frames; p < frames+256; ++p)
            if (p->hidden && (!old || p->age < old->age)) old = p;
        if (!old) break;
        bytes -= 4UL*old->w*old->h;
        XFreePixmap(d,old->pixels);
        *old = (Frame){0};
    }
    for (Frame *p = frames; p < frames+256; ++p)
        if (p->hidden) {
            pairs[n++] = p->frame;
            pairs[n++] = p->pixels;
        }
    XChangeProperty(d,owner,cache_atom,XA_CARDINAL,32,PropModeReplace,
                    (unsigned char *)pairs,n);
}

static void track_frame(Display *d, Window owner, Window w, int event, int width, int height) {
    Frame *p = NULL, *empty = NULL;
    for (Frame *i = frames; i < frames+256; ++i) {
        if (i->frame == w) { p = i; break; }
        if (!i->frame) empty = i;
    }
    if (event == UnmapNotify) {
        if (p) {
            p->age = ++serial;
            p->hidden = 1;
            publish_frames(d,owner);
        }
        return;
    }
    if (event == ConfigureNotify &&
        (!p || p->hidden || (width == p->w && height == p->h))) return;
    if (p) {
        int changed = p->hidden;
        XFreePixmap(d,p->pixels);
        *p = (Frame){0};
        if (changed) publish_frames(d,owner);
    } else p = empty;
    if (!p || event == DestroyNotify) return;
    XWindowAttributes a;
    if (!XGetWindowAttributes(d,w,&a) || a.override_redirect ||
        a.class != InputOutput || a.map_state != IsViewable) return;
    failed = 0;
    Pixmap pixels = XCompositeNameWindowPixmap(d,w);
    XSync(d,False);
    if (!failed) *p = (Frame){w,pixels,a.width,a.height,0,0};
}

static void start_cache(Display *d, Window root, Window owner) {
    int event, error;
    if (!XCompositeQueryExtension(d,&event,&error)) return;
    cache_atom = XInternAtom(d,"_DEQ_MINIMIZED_FRAMES",False);
    XSelectInput(d,root,SubstructureNotifyMask);
    Window r,parent,*children = NULL;
    unsigned count;
    if (XQueryTree(d,root,&r,&parent,&children,&count)) {
        for (unsigned i=0;i<count;i++)
            track_frame(d,owner,children[i],MapNotify,0,0);
        XFree(children);
    }
}

// Keep a second X11 reference to the same compositor storage across
// listener restarts. No pixels leave X11. Only copy on handoff: the
// swipe worker may still need a snapshot after the keeper sees MapNotify.
static void cache_event(Display *d,Window win,XEvent event){
        if (event.type == MapNotify && !event.xmap.override_redirect)
            track_frame(d,win,event.xmap.window,event.type,0,0);
        if (event.type == UnmapNotify)
            track_frame(d,win,event.xunmap.window,event.type,0,0);
        if (event.type == DestroyNotify)
            track_frame(d,win,event.xdestroywindow.window,event.type,0,0);
        if (event.type == ConfigureNotify && !event.xconfigure.override_redirect)
            track_frame(d,win,event.xconfigure.window,event.type,event.xconfigure.width,event.xconfigure.height);
}

static void import_hidden(Display *d,Window win,Window source){
    if(!source || !cache_atom)return;
    Atom type; int format;
    unsigned long count,left;
    unsigned char *data=NULL;
    if(XGetWindowProperty(d,source,cache_atom,0,512,False,XA_CARDINAL,
            &type,&format,&count,&left,&data)!=Success)return;
    unsigned long *pairs=(unsigned long *)data;
    if(type==XA_CARDINAL && format==32)for(unsigned long i=0;i+1<count;i+=2){
        Window frame=pairs[i],root;
        Pixmap src=pairs[i+1];
        XWindowAttributes attr;
        int x,y;
        unsigned w,h,b,depth;
        if(!XGetWindowAttributes(d,frame,&attr) || attr.map_state==IsViewable ||
           attr.override_redirect || attr.class!=InputOutput ||
           !XGetGeometry(d,src,&root,&x,&y,&w,&h,&b,&depth) ||
           w!=(unsigned)attr.width || h!=(unsigned)attr.height ||
           depth!=(unsigned)attr.depth || root!=attr.root ||
           (unsigned long)w*h>32UL*1024*1024)continue;
        Frame *slot=NULL;
        for(Frame *f=frames;f<frames+256;f++){
            if(f->frame==frame){slot=NULL;break;}
            if(!f->frame)slot=f;
        }
        if(!slot)continue;
        failed=0;
        Pixmap copy=XCreatePixmap(d,root,w,h,depth);
        XGCValues values={.graphics_exposures=False};
        GC gc=XCreateGC(d,copy,GCGraphicsExposures,&values);
        XCopyArea(d,src,copy,gc,0,0,w,h,0,0);
        XFreeGC(d,gc);
        XSync(d,False);
        if(failed){XFreePixmap(d,copy);continue;}
        *slot=(Frame){frame,copy,(int)w,(int)h,1,++serial};
        publish_frames(d,win);
    }
    if(data)XFree(data);
}

static int keep_frames(Display *d,Window root,Atom selection,Atom listener){
    XSetErrorHandler(on_error);
    Window win=XCreateSimpleWindow(d,root,0,0,1,1,0,0,0);
    XGrabServer(d);
    int available=!XGetSelectionOwner(d,selection);
    if(available)XSetSelectionOwner(d,selection,win,CurrentTime);
    XUngrabServer(d);
    XFlush(d);
    if(!available)return 0;
    start_cache(d,root,win);
    if(!cache_atom)return 1;
    import_hidden(d,win,XGetSelectionOwner(d,listener));
    for(;;){
        XEvent e;
        XNextEvent(d,&e);
        if(e.type==SelectionClear)break;
        cache_event(d,win,e);
    }
    return 0;
}

static void launch_keeper(Display *d,const char *binary){
    char *path=realpath(binary,NULL);
    if(!path)path=realpath("/proc/self/exe",NULL);
    if(!path)return;
    if(fork()==0){
        close(ConnectionNumber(d));
        signal(SIGCHLD,SIG_DFL);
        setsid();
        if(!freopen("/dev/null","r",stdin) || !freopen("/dev/null","w",stdout))_exit(1);
        // Keep the cache outside a transient listener service when available.
        if(getenv("XDG_RUNTIME_DIR") && !access("/usr/bin/systemd-run",X_OK)){
            pid_t pid=fork();
            if(pid==0){
                char *args[12]={"systemd-run","--user","--quiet","--collect","--setenv=DISPLAY"};
                int n=5;
                if(getenv("XAUTHORITY") && *getenv("XAUTHORITY"))args[n++]="--setenv=XAUTHORITY";
                args[n++]="--";
                args[n++]=path;
                args[n++]="--frame-cache";
                execv("/usr/bin/systemd-run",args);
                _exit(1);
            }
            int status;
            if(pid>0 && waitpid(pid,&status,0)==pid && WIFEXITED(status) && !WEXITSTATUS(status))_exit(0);
        }
        execl(path,path,"--frame-cache",(char *)NULL);
        _exit(1);
    }
    free(path);
}

#include <sys/socket.h>
#include <fcntl.h>
#include <poll.h>
#ifdef __linux__
#include <sys/syscall.h>
#include <linux/memfd.h>
#endif
static int layout_fd = -1;
// A private socket commits a prepared overview on release. EOF cancels it.
static int pending_click=-1;
static void cancel_click(void){
    if(pending_click>=0)close(pending_click);
    pending_click=-1;
}
static int standby=-1;
static int spawn_worker(Display *d,const char *launcher,int warm){
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair))return -1;
    pid_t pid=fork();
    if(pid==0){
        close(pair[0]);
        close(ConnectionNumber(d));
        signal(SIGCHLD,SIG_DFL);
        if(layout_fd>=0){
            int copy=fcntl(layout_fd,F_DUPFD,10);
            if(copy>=0){
                char value[24];
                snprintf(value,sizeof value,"%d",copy);
                setenv("SKIPPY_LAYOUT_FD",value,1);
            }
        }
        if(dup2(pair[1],7)<0 || fcntl(7,F_SETFD,0)<0)_exit(1);
        if(pair[1]!=7)close(pair[1]);
        execl(launcher,launcher,warm ? "--standby" : "--prepare",(char *)NULL);
        _exit(1);
    }
    close(pair[1]);
    if(pid<0)close(pair[0]);
    return pid<0 ? -1 : pair[0];
}
static void prepare_click(Display *d,const char *launcher){
    cancel_click();
    if(standby>=0){
        if(send(standby,"p",1,MSG_NOSIGNAL)==1)pending_click=standby;
        else close(standby);
        standby=-1;
    }
    if(pending_click<0)pending_click=spawn_worker(d,launcher,0);
}
#include "swipe.h"

int skippy_session(int argc, char **argv) {
    XInitThreads();
    Display *d = XOpenDisplay(NULL);
    if (!d) return 1;
    Window root = DefaultRootWindow(d);
    Atom owner = XInternAtom(d, "_DEQ_SKIPPY_BUTTON_V1", False);
    Atom keeper=XInternAtom(d,"_DEQ_SKIPPY_FRAME_CACHE_V1",False);
    if(argc==2 && !strcmp(argv[1],"--frame-cache"))return keep_frames(d,root,keeper,owner);
    const char *binary=argv[0];
    Atom activate = XInternAtom(d, "_DEQ_SKIPPY_SHOW_V1", False);
    if (!strcmp(argv[1], "--session-activate")) {
        Window target = XGetSelectionOwner(d,owner);
        if (!target) {
            // Keyboard-only launches need snapshots too. Start before
            // iniciar opens its lock so the keeper cannot inherit it.
            if (!XGetSelectionOwner(d,keeper)) launch_keeper(d,binary);
            return 1;
        }
        XEvent msg = {0};
        msg.xclient.type = ClientMessage;
        msg.xclient.window = target;
        msg.xclient.message_type = activate;
        msg.xclient.format = 32;
        XSetErrorHandler(on_error);
        if (!XSendEvent(d,target,False,NoEventMask,&msg)) return 1;
        XSync(d,False);
        return failed ? 1 : 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--session-stop")) {
        XSetSelectionOwner(d, owner, None, CurrentTime);
        XSync(d, False);
        return 0;
    }
    ++argv; --argc;
    if (argc != 4) return 1;
    int button = atoi(argv[1]), mods = atoi(argv[2]);
    if ((button != 0 && button != 2 && (button < 8 || button > 32)) ||
        (mods & ~(ShiftMask|ControlMask|Mod1Mask|Mod4Mask)) ||
        access(argv[3], X_OK) != 0) return 1;
    Window win = XCreateSimpleWindow(d,root,0,0,1,1,0,0,0);
    XModifierKeymap *map = XGetModifierMapping(d);
    unsigned locks = LockMask;
    if (map) {
        KeyCode num = XKeysymToKeycode(d, XK_Num_Lock);
        KeyCode scroll = XKeysymToKeycode(d, XK_Scroll_Lock);
        for (int i=0; i<8*map->max_keypermod; ++i) {
            KeyCode code = map->modifiermap[i];
            if (code && (code == num || code == scroll))
                locks |= 1u << (i / map->max_keypermod);
        }
        XFreeModifiermap(map);
    }
    locks &= ~(ShiftMask|ControlMask|Mod1Mask|Mod4Mask);
    XSetErrorHandler(on_error);
    for (unsigned i=0; i<256; ++i)
        if (button && !(i & ~locks))
            XGrabButton(d,button,mods|i,root,False,ButtonPressMask|ButtonReleaseMask|ButtonMotionMask,
                        GrabModeAsync,GrabModeAsync,None,None);
    XSync(d,False);
    if (failed) return 2;
    XSetSelectionOwner(d,owner,win,CurrentTime);
    if (XGetSelectionOwner(d,owner) != win) return 1;
    start_cache(d,root,win);
    Window source=XGetSelectionOwner(d,keeper);
    if(source)import_hidden(d,win,source);
    else if(cache_atom){
        signal(SIGCHLD,SIG_IGN);
        launch_keeper(d,binary);
    }
    Atom desktops=XInternAtom(d,"_NET_NUMBER_OF_DESKTOPS",False);
    Atom activeDesk=XInternAtom(d,"_NET_CURRENT_DESKTOP",False);
    XSelectInput(d,root,SubstructureNotifyMask|PropertyChangeMask);
    warm_shadows(d,root,DisplayWidth(d,DefaultScreen(d)));
    if(button){
        capture_display=XOpenDisplay(NULL);
        if(capture_display){
            XRenderFindVisualFormat(capture_display,DefaultVisual(capture_display,DefaultScreen(capture_display)));
            XInternAtom(capture_display,"_NET_CURRENT_DESKTOP",False);
        }
    }
    puts("READY");
    fclose(stdout);
    signal(SIGCHLD,SIG_IGN);
    Gesture gesture={0};
#ifdef SYS_memfd_create
    if(button)layout_fd=syscall(SYS_memfd_create,"skippy-layout",MFD_CLOEXEC);
#endif
    if(button)standby=spawn_worker(d,argv[3],1);
    for (;;) {
        XEvent e;
        if(button && !gesture.held && standby<0 && !XPending(d)){
            struct pollfd input={.fd=ConnectionNumber(d),.events=POLLIN};
            if(poll(&input,1,80)==0)standby=spawn_worker(d,argv[3],1);
        }
        XNextEvent(d,&e);
        if(e.type==PropertyNotify && gesture.held &&
           (e.xproperty.atom==desktops || e.xproperty.atom==activeDesk))
            current_dots(d,root,gesture.time);
        cache_event(d,win,e);
        if (e.type == SelectionClear) break;
        int click=button && handle_gesture(d,root,&gesture,&e,button);
        if(button && e.type==ButtonPress && e.xbutton.button==(unsigned)button &&
           !gesture.disabled)prepare_click(d,argv[3]);

        if(click && pending_click>=0){
            int sent=send(pending_click,"y",1,MSG_NOSIGNAL)==1;
            cancel_click();
            if(sent)continue;
        }
        int shortcut=e.type==ClientMessage && e.xclient.message_type==activate;
        if(shortcut && pending_click>=0){
            send(pending_click,"y",1,MSG_NOSIGNAL);
            cancel_click();
            gesture.held=0;
            continue;
        }
        if ((click || shortcut) && fork()==0) {
            close(ConnectionNumber(d));
            signal(SIGCHLD,SIG_DFL);
            execl(argv[3],argv[3],"--direct",(char *)NULL);
            _exit(1);
        }
    }
    if(layout_fd>=0)close(layout_fd);
    if(standby>=0)close(standby);
    cancel_click();
    if(capture_display)XCloseDisplay(capture_display);
    XCloseDisplay(d);
    return 0;
}
