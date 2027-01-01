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
        int row=(int)lround(v/18.+(rows-1)*.5);
        if(row>=0 && row<rows){
            int len=count-row*cols; if(len>cols)len=cols;
            int col=(int)lround(u/19.+(len-1)*.5);
            if(col>=0 && col<len){
                int k=row*cols+col;
                double r=hypot(u-(col-(len-1)*.5)*19.,v-(row-(rows-1)*.5)*18.);
                double t=k==from?1.-progress:k==to?progress:0.;
                if(from==to && from==k)t=1.;
                double ring=unit(6.-r)*unit(r-3.5);
                double fill=t>0?unit(5.*sqrt(t)+.5-r):0.;
                mark=fmax(mark,fmax(ring,fill));
            }
        }
        unsigned a=lround(255.*unit(alpha+(1.-alpha)*mark));
        unsigned white=lround(255.*unit(light+(1.-light)*mark));
        im->pixels[axis.vertical?x*height+y:y*width+x]=(a<<24)|(white*0x010101u);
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
