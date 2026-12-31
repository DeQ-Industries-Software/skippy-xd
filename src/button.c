// SPDX-License-Identifier: GPL-2.0-or-later
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static int failed;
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

int skippy_session(int argc, char **argv) {
    Display *d = XOpenDisplay(NULL);
    if (!d) return 1;
    Window root = DefaultRootWindow(d);
    Atom owner = XInternAtom(d, "_DEQ_SKIPPY_BUTTON_V1", False);
    Atom activate = XInternAtom(d, "_DEQ_SKIPPY_SHOW_V1", False);
    if (!strcmp(argv[1], "--session-activate")) {
        Window target = XGetSelectionOwner(d,owner);
        if (!target) return 1;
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
            XGrabButton(d,button,mods|i,root,False,ButtonPressMask,
                        GrabModeAsync,GrabModeAsync,None,None);
    XSync(d,False);
    if (failed) return 2;
    XSetSelectionOwner(d,owner,win,CurrentTime);
    if (XGetSelectionOwner(d,owner) != win) return 1;
    start_cache(d,root,win);
    puts("READY");
    fclose(stdout);
    signal(SIGCHLD,SIG_IGN);
    for (;;) {
        XEvent e;
        XNextEvent(d,&e);
        if (e.type == MapNotify && !e.xmap.override_redirect)
            track_frame(d,win,e.xmap.window,e.type,0,0);
        if (e.type == UnmapNotify)
            track_frame(d,win,e.xunmap.window,e.type,0,0);
        if (e.type == DestroyNotify)
            track_frame(d,win,e.xdestroywindow.window,e.type,0,0);
        if (e.type == ConfigureNotify && !e.xconfigure.override_redirect)
            track_frame(d,win,e.xconfigure.window,e.type,e.xconfigure.width,e.xconfigure.height);
        if (e.type == SelectionClear) break;
        if (((e.type == ButtonPress && button && e.xbutton.button == (unsigned)button) ||
             (e.type == ClientMessage && e.xclient.message_type == activate)) && fork()==0) {
            close(ConnectionNumber(d));
            signal(SIGCHLD,SIG_DFL);
            execl(argv[3],argv[3],"--direct",(char *)NULL);
            _exit(1);
        }
    }
    XCloseDisplay(d);
    return 0;
}
