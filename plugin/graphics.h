#pragma once
#include "../build/artwork.h"
#ifdef __APPLE__
static NSString* nsText(const wstring& s){return [NSString stringWithUTF8String:utf8(s).c_str()];}
static NSColor* colorFor(ARGB c){
    return [NSColor colorWithSRGBRed:((c>>16)&255)/255. green:((c>>8)&255)/255. blue:(c&255)/255. alpha:1];
}
struct Graphics {
    void box(int a,int b,int w,int h,ARGB c,int r){
        [colorFor(c) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(a,b,w,h) xRadius:r yRadius:r] fill];
    }
    void label(int a,int b,int w,int h,const wstring& s,ARGB c,int size,bool bold,bool center){
        auto style=[NSMutableParagraphStyle new];
        style.alignment=center?NSTextAlignmentCenter:NSTextAlignmentLeft;
        style.lineBreakMode=NSLineBreakByTruncatingTail;
        NSFont* font=bold?[NSFont boldSystemFontOfSize:size]:[NSFont systemFontOfSize:size];
        NSDictionary* attrs=@{NSFontAttributeName:font,NSForegroundColorAttributeName:colorFor(c),NSParagraphStyleAttributeName:style};
        [nsText(s) drawInRect:NSMakeRect(a,b+(h-size*1.25)/2,w,h) withAttributes:attrs];
    }
    void DrawArc(Pen* p,double x,double y,double w,double h,double start,double sweep){
        [colorFor(p->color) setStroke];
        NSBezierPath* path=[NSBezierPath bezierPath];
        path.lineWidth=p->width;
        [path appendBezierPathWithArcWithCenter:NSMakePoint(x+w/2,y+h/2) radius:w/2 startAngle:start endAngle:start+sweep clockwise:NO];
        [path stroke];
    }
    void pedal(int i,int left){
        static NSImage* cache[10];
        if(!cache[i])cache[i]=[[NSImage alloc] initWithData:[NSData dataWithBytes:art[i] length:artLen[i]]];
        auto image=cache[i];auto size=image.size;
        if(!size.width||!size.height)return;
        double scale=std::min(65./size.width,62./size.height),w=size.width*scale,h=size.height*scale;
        [image drawInRect:NSMakeRect(left+(71-w)/2,85+(62-h)/2,w,h) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    }
};
#else
struct Graphics {
    cairo_t* cr;
    void color(ARGB c){cairo_set_source_rgb(cr,((c>>16)&255)/255.,((c>>8)&255)/255.,(c&255)/255.);}
    void box(int x,int y,int w,int h,ARGB c,int r){
        color(c);double q=M_PI/2;
        cairo_new_path(cr);
        cairo_arc(cr,x+w-r,y+r,r,-q,0);cairo_arc(cr,x+w-r,y+h-r,r,0,q);
        cairo_arc(cr,x+r,y+h-r,r,q,2*q);cairo_arc(cr,x+r,y+r,r,2*q,3*q);
        cairo_close_path(cr);cairo_fill(cr);
    }
    void label(int a,int b,int w,int h,const wstring& s,ARGB c,int size,bool bold,bool center){
        cairo_save(cr);color(c);
        cairo_rectangle(cr,a,b,w,h);cairo_clip(cr);
        cairo_select_font_face(cr,"DejaVu Sans",CAIRO_FONT_SLANT_NORMAL,bold?CAIRO_FONT_WEIGHT_BOLD:CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr,size);
        auto str=utf8(s);cairo_text_extents_t ext{};
        cairo_text_extents(cr,str.c_str(),&ext);
        if(ext.width>w&&ext.width>0)cairo_set_font_size(cr,std::max(10.,size*w/ext.width));
        cairo_text_extents(cr,str.c_str(),&ext);
        cairo_move_to(cr,a+(center?(w-ext.width)/2:0),b+h/2.+size*.34);
        cairo_show_text(cr,str.c_str());cairo_restore(cr);
    }
    void DrawArc(Pen* p,double x,double y,double w,double h,double start,double sweep){
        color(p->color);cairo_set_line_width(cr,p->width);
        cairo_arc(cr,x+w/2,y+h/2,w/2,start*M_PI/180,(start+sweep)*M_PI/180);cairo_stroke(cr);
    }
    void pedal(int i,int left){
        struct Cache {
            cairo_surface_t* images[10]{};
            ~Cache(){for(auto s:images)if(s)cairo_surface_destroy(s);}
        };
        static Cache cache;
        auto& image=cache.images[i];
        if(!image){
            struct Bytes {const unsigned char* ptr;size_t left;} bytes{art[i],artLen[i]};
            image=cairo_image_surface_create_from_png_stream([](void* data,unsigned char* out,unsigned len){
                auto& b=*static_cast<Bytes*>(data);
                if(len>b.left)return CAIRO_STATUS_READ_ERROR;
                memcpy(out,b.ptr,len);b.ptr+=len;b.left-=len;return CAIRO_STATUS_SUCCESS;
            },&bytes);
        }
        int w=cairo_image_surface_get_width(image),h=cairo_image_surface_get_height(image);
        if(!w||!h)return;
        double scale=std::min(65./w,62./h);
        cairo_save(cr);cairo_translate(cr,left+(71-w*scale)/2,85+(62-h*scale)/2);
        cairo_scale(cr,scale,scale);cairo_set_source_surface(cr,image,0,0);cairo_paint(cr);cairo_restore(cr);
    }
};
#endif
