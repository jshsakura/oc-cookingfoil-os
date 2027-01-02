/* Trim only the uniform outside border. Keep a small margin near ink. */
static void trim_page(uint16_t *pixels,int width,int height)
{
    int left=width,right=-1,top=height,bottom=-1;
    int x0=width,x1=-1,y0=height,y1=-1;
    for(int y=0;y<height;y++)for(int x=0;x<width;x++)if(pixels[y*width+x]){
        if(x<x0)x0=x;
        if(x>x1)x1=x;
        if(y<y0)y0=y;
        if(y>y1)y1=y;
    }
    for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++) {
        uint16_t p=pixels[y*width+x];
        if (((p>>11)>=29 && ((p>>5)&63)>=58 && (p&31)>=29)) continue;
        if(x<left)left=x;
        if(x>right)right=x;
        if(y<top)top=y;
        if(y>bottom)bottom=y;
    }
    if (right-left<width/8 || bottom-top<height/8)return;
    left=left>8?left-8:0;
    top=top>8?top-8:0;
    right=right+9<width?right+9:width;
    bottom=bottom+9<height?bottom+9:height;
    int sw=right-left,sh=bottom-top;
    int w=width,h=height;
    if(sw*h>sh*w)h=sh*w/sw;
    else w=sw*h/sh;
    if (w<=sw || h<=sh) return;
    uint16_t *copy=foil_big_alloc(sw*sh*2);
    if(!copy)return;
    for(int y=0;y<sh;y++)memcpy(copy+y*sw,pixels+(y+top)*width+left,sw*2);
    memset(pixels,0,width*height*2);
    for(int y=0;y<h;y++){
        uint16_t *out=pixels+(y+(height-h)/2)*width+(width-w)/2;
        const uint16_t *in=copy+(y*sh/h)*sw;
        for(int x=0;x<w;x++)out[x]=in[x*sw/w];
    }
    foil_big_free(copy);
}
