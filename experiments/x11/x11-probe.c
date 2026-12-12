// SPDX-License-Identifier: GPL-3.0-only
// Prove a framebuffer X server can paint, route pointer gestures, and read
// pixels within the calling Android application. Does not host the VST.
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

static void check(int ok,const char* message) {
    if (!ok) {
        fprintf(stderr,"X11_FAIL %s\n",message);
        exit(1);
    }
}
static void pause_ms(long ms) {
    const struct timespec time = {ms/1000,(ms%1000)*1000000};
    nanosleep(&time,NULL);
}
static Display* connect_display(void) {
    for (int i=0;i<360;++i) {
        Display* d = XOpenDisplay(NULL);
        if(d) return d;
        pause_ms(250);
    }
    check(0,"could not open private display");
    return NULL;
}
static int coord(const char* text, int limit) {
    char* after;
    long pos = strtol(text,&after,10);
    check(*text && *after == '\0' && pos >= 0 && pos < limit,"invalid click coordinate");
    return (int)pos;
}
static void click(Display* display,int screen,int x,int y) {
    check(XTestFakeMotionEvent(display,screen,x,y,CurrentTime),"XTEST pointer");
    check(XTestFakeButtonEvent(display,1,True,CurrentTime),"XTEST down");
    check(XTestFakeButtonEvent(display,1,False,CurrentTime),"XTEST up");
    XSync(display,False);
}
int main(int argc,char** argv) {
    check(getuid()>=10000 && getuid()<20000,"not ordinary Android app UID");
    check(argc == 1 || (argc == 4 && strcmp(argv[1],"click") == 0),
          "usage: x11-probe [click X Y]");
    Display* d = connect_display();
    int screen = DefaultScreen(d);
    int ev,err,major,minor;
    check(XTestQueryExtension(d,&ev,&err,&major,&minor),"no XTEST");
    if(argc == 4) {
        int width=DisplayWidth(d,screen),height=DisplayHeight(d,screen);
        check((width==640 && height==480)||(width==1024 && height==768),
              "unexpected private X screen");
        const int clickx=coord(argv[2],width),clicky=coord(argv[3],height);
        click(d,screen,clickx,clicky);
        printf("X11_CLICK uid=%d x=%d y=%d\n",getuid(),clickx,clicky);
        XCloseDisplay(d);
        return 0;
    }
    unsigned long pixel = WhitePixel(d,screen);
    Window w = XCreateSimpleWindow(d,RootWindow(d,screen),20,20,80,80,0,
                                  BlackPixel(d,screen),pixel);
    XSelectInput(d,w,ButtonPressMask|ButtonReleaseMask|StructureNotifyMask);
    XMapWindow(d,w);
    XSync(d,False);
    XWindowAttributes attr;
    check(XGetWindowAttributes(d,w,&attr)!=0 && attr.map_state==IsViewable,"not mapped");
    XImage* image = XGetImage(d,RootWindow(d,screen),30,30,1,1,AllPlanes,ZPixmap);
    check(image!=NULL,"root raster read");
    check(XGetPixel(image,0,0)==pixel,"mapped window not painted");
    XDestroyImage(image);
    click(d,screen,48,48);
    XEvent event;
    check(XCheckWindowEvent(d,w,ButtonPressMask,&event) && event.xbutton.button==1,
          "no button press reached the window");
    check(XCheckWindowEvent(d,w,ButtonReleaseMask,&event) && event.xbutton.button==1,
          "no button release reached the window");
    printf("X11_OK uid=%d screen=%dx%d xtest=%d.%d win=%lu pixel=%lx\n",
           getuid(),DisplayWidth(d,screen),DisplayHeight(d,screen),
           major,minor,(unsigned long)w,pixel);
    XDestroyWindow(d,w);
    XCloseDisplay(d);
    return 0;
}
