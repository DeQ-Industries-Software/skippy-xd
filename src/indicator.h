// SPDX-License-Identifier: GPL-2.0-or-later
// Render a small premultiplied ARGB cursor; no window or pointer warp.
static double unit(double x){return fmax(0.,fmin(1.,x));}
static XcursorImage *workspace_image(int count,int from,int to,double progress){
    if(count<1 || count>1024)return None;
    if(axis.reverse){from=count-1-from;to=count-1-to;}
    const int cols=count>12?12:count,rows=(count+cols-1)/cols;
    const double scale=swipePrefs.size/100.;
    int baseWidth=19*(cols-1)+79;
    int width=lround(scale*baseWidth), height=lround(scale*(35+18*(rows-1)));
    XcursorImage *im=XcursorImageCreate(axis.vertical?height:width,axis.vertical?width:height);
    if(!im)return None;
    im->xhot=im->width/2; im->yhot=im->height/2;
    // Cache only the capsule and arrows. The dots are
    // redrawn over it. Limit storage to a single workspace layout.
    static XcursorPixel *base;
    static int oldWidth,oldHeight,oldCount,oldSize,oldAxis;
    size_t bytes=(size_t)width*height*sizeof(*base);
    if(!base || oldWidth!=width || oldHeight!=height || oldCount!=count ||
            oldSize!=swipePrefs.size || oldAxis!=axis.vertical){
        free(base);
        base=malloc(bytes);
        if(!base){XcursorImageDestroy(im);return NULL;}
        oldWidth=width;oldHeight=height;oldCount=count;
        oldSize=swipePrefs.size;oldAxis=axis.vertical;
        for(int y=0;y<height;y++)for(int x=0;x<width;x++){
            double u=(x-width/2)/scale,v=(y-height/2)/scale;
            double edge=hypot(fmax(0.,fabs(u)-(baseWidth/2-17)),
                              fmax(0.,fabs(v)-9*(rows-1)))-15.;
            double body=unit(.5-edge),rim=unit(.5-fabs(edge+.55));
            double alpha=.79*body+.11*rim;
            double light=.065*body+.22*rim;
            // White triangular direction markers, independent of the current dot.
            double tip=fabs(u)-(baseWidth/2-21);
            double mark=unit(.5-fmax(-tip,(tip+1.35*fabs(v)-8.)/1.68));
            unsigned a=lround(255.*unit(alpha+(1.-alpha)*mark));
            unsigned white=lround(255.*unit(light+(1.-light)*mark));
            base[axis.vertical?x*height+y:y*width+x]=(a<<24)|(white*0x010101u);
        }
    }
    memcpy(im->pixels,base,bytes);
    // Dots are entirely inside the uniform part of the capsule.
    for(int k=0;k<count;k++){
        int row=k/cols,col=k%cols,len=count-row*cols;
        if(len>cols)len=cols;
        double cx=(col-(len-1)*.5)*19.,cy=(row-(rows-1)*.5)*18.;
        double t=k==from?(from==to?1.:1.-progress):k==to?progress:0.;
        double fill=t>0?5.*sqrt(t)+.5:0.;
        int x0=width/2+(int)floor((cx-6)*scale),x1=width/2+(int)ceil((cx+6)*scale);
        int y0=height/2+(int)floor((cy-6)*scale),y1=height/2+(int)ceil((cy+6)*scale);
        for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
            double r=hypot((x-width/2)/scale-cx,(y-height/2)/scale-cy);
            double mark=fmax(unit(6.-r)*unit(r-3.5),unit(fill-r));
            if(mark==0.)continue;
            unsigned a=lround(255.*(.79+(1.-.79)*mark));
            unsigned white=lround(255.*(.065+(1.-.065)*mark));
            im->pixels[axis.vertical?x*height+y:y*width+x]=(a<<24)|(white*0x010101u);
        }
    }
    return im;
}
static void show_dots(Display *d,int count,int from,int to,double progress,Time time){
    if(!swipePrefs.enabled || swipePrefs.indicator!=1)return;
    XcursorImage *im=workspace_image(count,from,to,progress);
    if(!im)return;
    Cursor c=XcursorImageLoadCursor(d,im);
    XcursorImageDestroy(im);
    if(!c)return;
    XChangeActivePointerGrab(d,ButtonPressMask|ButtonReleaseMask|ButtonMotionMask,c,time);
    XFreeCursor(d,c);
    XFlush(d);
}
static void current_dots(Display *d,Window root,Time time){
    if(!swipePrefs.enabled || swipePrefs.indicator!=1)return;
    int count=desktop_value(d,root,"_NET_NUMBER_OF_DESKTOPS");
    int current=desktop_value(d,root,"_NET_CURRENT_DESKTOP");
    if(current>=0 && current<count)show_dots(d,count,current,current,0,time);
}
