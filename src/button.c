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
    puts("READY");
    fclose(stdout);
    signal(SIGCHLD,SIG_IGN);
    for (;;) {
        XEvent e;
        XNextEvent(d,&e);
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
