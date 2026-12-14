#pragma once
#ifdef __APPLE__
@interface TPMControlView:NSView
@property(nonatomic,assign) Plugin* instance;
@end
static constexpr auto platform=CLAP_WINDOW_API_COCOA;
#else
static constexpr auto platform=CLAP_WINDOW_API_X11;
#endif
struct Native{
    bool shown=false,dirty=true,busy=false;
    int pressed=-1;
    std::atomic<bool> stop{false},requested{false};
    std::thread timer;
#ifdef __APPLE__
    TPMControlView* view=nil;
#else
    Display* display=nullptr;
    Window window=0,parent=0;
    int width=0,height=0;
    Time last=0;
    int lastId=-1;
#endif
};
static void InvalidateRect(HWND h,void*,bool){if(h)h->dirty=true;}
static bool IsWindowVisible(HWND h){return h&&h->shown;}
static void key(Plugin& x,int k){
    if(k==27){x.locked=false;if(x.originalParent)toggleFull(x);}
    else if(x.tab==4){
        if(k==-3)toggleFull(x);
        if(k==-1||k==-2)click(x,k==-1?SongPrev:SongNext);
        if(k>='1'&&k<='8'){
            int i=x.showPage*8+k-'1';auto items=x.assigned();
            if(i<int(items.size()))x.send(-items[i]-1);
        }
    }
    x.hwnd->dirty=true;
}
static void pointerEvent(Plugin& x,int type,double px,double py,bool fine,bool twice){
    auto h=x.hwnd;
    if(h->busy)return;
    View v{x,nullptr,int(px/x.scale),int(py/x.scale)};v.draw();
    if(v.hit!=x.hover){x.hover=v.hit;h->dirty=true;}
    if(type==1){
        h->pressed=v.hit;
        if(v.hit>=KnobStart&&v.hit<KnobStart+12){
            int b=x.board,k=v.hit-KnobStart,m=x.liveModel(b);
            if(m<0)return;
            if(twice){x.send(initial(b,m,k));h->pressed=-1;return;}
            x.drag=k;x.dragModel=m;x.draggingY=v.my;x.sentAt=0;x.sentValue=x.preview=x.starting=x.rig.values[b][k];
        }
    }
    if(x.drag>=0){
        int b=x.board,k=x.drag,m=x.dragModel;
        const auto& knob=catalog[b].models[m].knobs[k];
        double step=fine?0.25:std::max(1.,(knob.high-knob.low)/140.);
        x.preview=std::clamp(x.starting+int(std::round((x.draggingY-v.my)*step)),knob.low,knob.high);
        auto now=GetTickCount64();
        if(x.liveModel(b)!=m)x.drag=-1;
        else if(x.preview!=x.sentValue&&(type==2||now-x.sentAt>=45)){
            x.send(parameter(b,m,k,x.preview));x.sentAt=now;x.sentValue=x.preview;
        }
        h->dirty=true;
    }else if(h->pressed==ValueBar&&kind(x.action())==Parameter){
        int a=x.action();auto& knob=knobFor(a);
        int value=knob.low+int(std::round(std::clamp((v.mx-404)/319.,0.,1.)*(knob.high-knob.low)));
        if(value!=valueOf(a)){x.setAction(a+value-valueOf(a),!x.dragSaved);x.dragSaved=true;h->dirty=true;}
    }else if(type==2&&h->pressed==v.hit&&v.hit>=0){
        h->busy=true;click(x,v.hit);h->busy=false;h->dirty=true;
    }
    if(type==2){x.drag=-1;x.dragSaved=false;h->pressed=-1;}
}
#ifdef __APPLE__
@implementation TPMControlView
-(BOOL)isFlipped{return YES;}
-(BOOL)acceptsFirstResponder{return YES;}
-(void)drawRect:(NSRect)rect{
    if(!_instance)return;
    [NSGraphicsContext saveGraphicsState];
    NSAffineTransform* tx=[NSAffineTransform transform];
    [tx scaleBy:_instance->scale];[tx concat];
    Graphics g;g.box(0,0,W,H,bg,0);
    View{*_instance,&g,-1,-1}.draw();
    [NSGraphicsContext restoreGraphicsState];
}
-(void)handleMouse:(NSEvent*)e type:(int)type{
    if(!_instance)return;
    NSPoint pos=[self convertPoint:e.locationInWindow fromView:nil];
    pointerEvent(*_instance,type,pos.x,pos.y,(e.modifierFlags&NSEventModifierFlagShift)!=0,type==1&&e.clickCount==2);
}
-(void)mouseDown:(NSEvent*)e{[self.window makeFirstResponder:self];[self handleMouse:e type:1];}
-(void)mouseDragged:(NSEvent*)e{[self handleMouse:e type:0];}
-(void)mouseUp:(NSEvent*)e{[self handleMouse:e type:2];}
-(void)keyDown:(NSEvent*)e{
    if(!_instance||!e.charactersIgnoringModifiers.length||e.isARepeat)return;
    int k=[e.charactersIgnoringModifiers characterAtIndex:0];
    key(*_instance,k==NSLeftArrowFunctionKey?-1:k==NSRightArrowFunctionKey?-2:k==NSF11FunctionKey?-3:k);
}
@end
#endif
static void toggleFull(Plugin& x){
    auto h=x.hwnd;
    bool entering=!x.originalParent;
    if(entering)x.originalScale=x.scale;
#ifdef __APPLE__
    if(entering){
        if(![h->view enterFullScreenMode:h->view.window.screen withOptions:@{NSFullScreenModeAllScreens:@NO}])return;
        auto size=h->view.bounds.size;x.scale=std::min(size.width/W,size.height/H);
    }else{[h->view exitFullScreenModeWithOptions:nil];x.scale=x.originalScale;}
#else
    auto d=h->display;int s=DefaultScreen(d);
    XReparentWindow(d,h->window,entering?RootWindow(d,s):h->parent,0,0);
    x.scale=entering?std::min(double(DisplayWidth(d,s))/W,double(DisplayHeight(d,s))/H):x.originalScale;
    h->width=int(x.scale*W);h->height=int(x.scale*H);
    XResizeWindow(d,h->window,h->width,h->height);XMapRaised(d,h->window);
#endif
    x.originalParent=entering?h:nullptr;h->dirty=true;
}
static void pump(Plugin& x){
    auto h=x.hwnd;h->requested=false;
    if(h->busy||!h->shown)return;
    tick(x,h);
#ifdef __APPLE__
    if(h->dirty){h->dirty=false;[h->view setNeedsDisplay:YES];}
#else
    auto d=h->display;
    while(XPending(d)){
        XEvent ev;XNextEvent(d,&ev);
        if(ev.type==12)h->dirty=true;
        if(ev.type==KeyPress){
            auto k=XLookupKeysym(&ev.xkey,0);
            key(x,k==XK_Escape?27:k==XK_Left?-1:k==XK_Right?-2:k==XK_F11?-3:int(k));
        }
        if(ev.type==ButtonPress||ev.type==ButtonRelease||ev.type==MotionNotify){
            if(ev.type!=MotionNotify&&ev.xbutton.button!=Button1)continue;
            int type=ev.type==ButtonPress?1:ev.type==ButtonRelease?2:0;
            auto& e=ev.xbutton;
            if(type==1)XSetInputFocus(d,h->window,RevertToParent,CurrentTime);
            View v{x,nullptr,int(e.x/x.scale),int(e.y/x.scale)};
            if(type==1)v.draw();
            bool twice=type==1&&e.time-h->last<350&&v.hit==h->lastId;
            if(type==1){h->last=e.time;h->lastId=v.hit;}
            pointerEvent(x,type,e.x,e.y,e.state&ShiftMask,twice);
        }
    }
    if(h->dirty){
        h->dirty=false;
        auto surface=cairo_xlib_surface_create(d,h->window,DefaultVisual(d,DefaultScreen(d)),h->width,h->height);
        auto cr=cairo_create(surface);cairo_scale(cr,x.scale,x.scale);
        cairo_push_group(cr);
        Graphics g{cr};g.box(0,0,W,H,bg,0);View{x,&g,-1,-1}.draw();
        cairo_pop_group_to_source(cr);cairo_paint(cr);
        cairo_destroy(cr);cairo_surface_destroy(surface);XFlush(d);
    }
#endif
}
static void destroyGui(P p){
    auto& x=self(p);auto h=x.hwnd;if(!h)return;
    h->stop=true;if(h->timer.joinable())h->timer.join();
    if(x.originalParent)toggleFull(x);
#ifdef __APPLE__
    h->view.instance=nullptr;[h->view removeFromSuperview];
#else
    if(h->display){if(h->window)XDestroyWindow(h->display,h->window);XCloseDisplay(h->display);}
#endif
    x.hwnd=nullptr;delete h;x.armed=false;x.connected=false;x.pedal=-1;x.learn=-1;x.locked=false;
}
static bool guiSupported(P,const char* api,bool floating){return !floating&&api&&!strcmp(api,platform);}
static bool resizeGui(P p,uint32_t w,uint32_t h){
    auto& x=self(p);if(!w||!h||x.originalParent)return false;
    x.scale=std::min(double(w)/W,double(h)/H);
    auto n=x.hwnd;
    if(n){
#ifdef __APPLE__
        [n->view setFrameSize:NSMakeSize(w,h)];
#else
        n->width=w;n->height=h;XResizeWindow(n->display,n->window,w,h);
#endif
        n->dirty=true;
    }
    return true;
}
static const clap_plugin_gui_t gui={
    guiSupported,
    [](P,const char** api,bool* floating){*api=platform;*floating=false;return true;},
    guiSupported,destroyGui,
    [](P p,double s){return s>=0.65&&s<=4&&resizeGui(p,uint32_t(W*s),uint32_t(H*s));},
    [](P p,uint32_t* w,uint32_t* h){*w=uint32_t(W*self(p).scale);*h=uint32_t(H*self(p).scale);return true;},
    [](P){return true;},[](P,clap_gui_resize_hints_t* h){*h={true,true,true,W,H};return true;},
    [](P,uint32_t* w,uint32_t* h){
        auto s=std::clamp(std::min(double(*w)/W,double(*h)/H),0.65,4.);
        *w=uint32_t(std::round(W*s));*h=uint32_t(std::round(H*s));return true;
    },resizeGui,
    [](P p,const clap_window_t* parent){
        auto& x=self(p);
        if(!guiSupported(p,parent->api,false)||x.hwnd)return false;
        auto n=x.hwnd=new(std::nothrow) Native;if(!n)return false;
#ifdef __APPLE__
        n->view=[[TPMControlView alloc] initWithFrame:NSMakeRect(0,0,W*x.scale,H*x.scale)];
        n->view.instance=&x;
        [(__bridge NSView*)parent->cocoa addSubview:n->view];
#else
        auto d=n->display=XOpenDisplay(nullptr);
        if(!d){destroyGui(p);return false;}
        n->parent=parent->x11;n->width=int(W*x.scale);n->height=int(H*x.scale);
        n->window=XCreateSimpleWindow(d,n->parent,0,0,n->width,n->height,0,0,0);
        XSelectInput(d,n->window,ExposureMask|ButtonPressMask|ButtonReleaseMask|PointerMotionMask|KeyPressMask);
        XFlush(d);
#endif
        try{
            n->timer=std::thread([n,host=x.host]{
                while(!n->stop){
                    if(!n->requested.exchange(true))host->request_callback(host);
                    std::this_thread::sleep_for(std::chrono::milliseconds(33));
                }
            });
        }catch(...){destroyGui(p);return false;}
        return true;
    },
    [](P,const clap_window_t*){return false;},[](P,const char*){},
    [](P p){
        auto h=self(p).hwnd;if(!h)return false;h->shown=true;h->dirty=true;
#ifdef __APPLE__
        h->view.hidden=NO;
#else
        XMapWindow(h->display,h->window);XFlush(h->display);
#endif
        return true;
    },
    [](P p){
        auto& x=self(p);auto h=x.hwnd;if(!h)return false;
        if(x.originalParent)toggleFull(x);
        h->shown=false;x.armed=false;x.connected=false;x.pedal=-1;x.learn=-1;
#ifdef __APPLE__
        h->view.hidden=YES;
#else
        XUnmapWindow(h->display,h->window);XFlush(h->display);
#endif
        return true;
    }
};
