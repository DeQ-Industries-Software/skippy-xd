// SPDX-License-Identifier: GPL-2.0-or-later
// Map each projected trapezoid back to its desktop. Coordinates in the
// transform are local to the destination rectangle, with a shared seam.
static void cube_face(Display *d,Swipe *s,int face,int start,int end,
                      double left,double right,double light){
    int span=end-start;
    if(span<=0)return;
    int v=s->vertical;
    double mid=(v?s->w:s->h)*.5;
    double slope=(right-left)/span;
    double stretch=s->length*right/span;
    // Some XRender backends interpolate projective coordinates affinely
    // on two triangles. Use short affine strips with shared endpoints.
    XRenderColor dim={0,0,0,(unsigned short)lround(light*65535.)};
    Picture mask=XRenderCreateSolidFill(d,&dim);
    int strips=1+(int)ceil(fabs(right-left)*mid/2.);
    if(strips>span)strips=span;
    for(int i=0;i<strips;i++){
        int x=i*span/strips,endx=(i+1)*span/strips,n=endx-x;
        double l=left+slope*x,r=left+slope*endx;
        double u=x*stretch/l,du=stretch*left/(l*r);
        double inv=2./(l+r);
        XTransform m={0};
        m.matrix[v][v]=XDoubleToFixed(du);
        m.matrix[v][2]=XDoubleToFixed(u);
        m.matrix[1-v][1-v]=XDoubleToFixed(inv);
        m.matrix[1-v][2]=XDoubleToFixed(mid*(1.-inv));
        m.matrix[2][2]=XDoubleToFixed(1.);
        XRenderSetPictureTransform(d,s->faces[face],&m);
        // The bilinear footprint extends one pixel beyond the image.
        // Leave two more for rounding the fixed-point transform.
        int pad=swipePrefs.effect==3?(int)fmax(0.,floor(mid*(1.-l))-3.):0;
        XRenderComposite(d,PictOpOver,s->faces[face],mask,s->canvas,v?pad:0,v?0:pad,0,0,
                         v?pad:start+x,v?start+x:pad,v?s->w-2*pad:n,v?n:s->h-2*pad);
    }
    XRenderFreePicture(d,mask);
}
static void cube(Display *d,Swipe *s,int entering){
    int w=s->length;
    if(!entering){
        XCopyArea(d,s->src,s->buf,s->gc,0,0,s->w,s->h,0,0);
        return;
    }
    double theta=1.5707963267948966*entering/w;
    double c=cos(theta),sn=sin(theta);
    // Rotate a rigid square cross-section about its centre. Project
    // the three shared edges with a single camera and uniform zoom.
    double radius=c+sn, delta=c-sn;
    const double camera=7.;
    double focal=(camera-1.)/radius;
    double a=focal/(camera-delta);
    double ridge=focal/(camera-radius);
    double b=focal/(camera+delta);
    int near=lround(.5*w*(1.-radius*a));
    int seam=lround(.5*w*(1.+delta*ridge));
    int far=lround(.5*w*(1.+radius*b));
    // Equal edge heights make each face a single affine rectangle.
    // Keep the seam and visibility identical, including the warm-up.
    if(swipePrefs.effect==3)a=b=ridge;
    // Back-facing sides are culled by the span check in cube_face.
    XFillRectangle(d,s->buf,s->gc,0,0,s->w,s->h);
    if(s->dir<0){
        cube_face(d,s,0,near,seam,a,ridge,.66+.34*c);
        cube_face(d,s,1,seam,far,ridge,b,.66+.34*sn);
    }else{
        cube_face(d,s,1,w-far,w-seam,b,ridge,.66+.34*sn);
        cube_face(d,s,0,w-seam,w-near,ridge,a,.66+.34*c);
    }
}
