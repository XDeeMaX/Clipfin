#pragma once
#include <gdiplus.h>
using namespace Gdiplus;
using uiColor=DWORD;
constexpr uiColor bg=0x17191f,card=0x23262e,hover=0x2d313b,edge=0x363943,
    bright=0xf6f6f8,muted=0xadb2bf,dim=0x949baa,accent=0xff8169,coral=0xff7056,
    dark=0x211916,success=0x76dcc2,red=0xff746d;
inline Color color(uiColor c){return Color(0xff000000|c);}
inline void rounded(GraphicsPath& p,float x,float y,float w,float h,float r){
    float a=2*r;
    p.AddArc(x,y,a,a,180,90); p.AddArc(x+w-a,y,a,a,270,90);
    p.AddArc(x+w-a,y+h-a,a,a,0,90);p.AddArc(x,y+h-a,a,a,90,90); p.CloseFigure();
}

struct Draw {
    Graphics g;
    Draw(HDC dc,float scale):g(dc){
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.Clear(color(bg));
    }
    void box(float x,float y,float w,float h,float r,uiColor fill,uiColor stroke=0,float thickness=1){
        GraphicsPath p;rounded(p,x,y,w,h,r);
        if(fill){SolidBrush b(color(fill));g.FillPath(&b,&p);}
        if(stroke){Pen pen(color(stroke),thickness);g.DrawPath(&pen,&p);}
    }
    void dot(float x,float y,float r,uiColor c){
        SolidBrush b(color(c));g.FillEllipse(&b,x-r,y-r,r*2,r*2);
    }
    void line(float x,float y,float ex,float ey,uiColor c,float thickness=1.6f){
        Pen p(color(c),thickness);p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);g.DrawLine(&p,x,y,ex,ey);
    }
    void text(wstring value,float x,float y,float w,float h,float px,uiColor c=bright,bool heavy=false,int align=0,const wchar_t* family=nullptr){
        SolidBrush b(color(c));
        Font f(family?family:(heavy?L"Segoe UI Semibold":L"Segoe UI"),px,FontStyleRegular,UnitPixel);
        StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetFormatFlags(StringFormatFlagsNoWrap|StringFormatFlagsNoClip);
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetAlignment(StringAlignment(align));
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(value.c_str(),int(value.size()),&f,RectF(x,y,w,h),&fmt,&b);
    }
    void symbol(wstring glyph,float x,float y,float px,uiColor c){
        text(glyph,x-17,y-17,34,34,px,c,false,1,L"Segoe Fluent Icons");
    }
    void tick(float x,float y,uiColor c){
        line(x-4,y,x-1,y+3,c,1.8f);line(x-1,y+3,x+4,y-3,c,1.8f);
    }
    void mark(float x,float y){
        for(int a:{-1,1})for(int b:{-1,1}){
            line(x+a*11,y+b*6,x+a*11,y+b*11,bright,2.4f);
            line(x+a*11,y+b*11,x+a*6,y+b*11,bright,2.4f);
        }
        dot(x,y,6.3f,coral);
    }
    void monitor(float x,float y,bool portrait,bool warm) {
        float w=portrait?28.f:76.f,h=portrait?49.f:43.f;
        float l=x-w/2,t=y-h/2;
        line(x,y+h/2,x,y+h/2+5,dim,3);
        line(x-9,y+h/2+5,x+9,y+h/2+5,muted,2);
        box(l-2,t-2,w+4,h+4,4,0x14161b,warm?0xd3b3a9:0xb7c5da,1.3f);
        auto save=g.Save();
        GraphicsPath clip;rounded(clip,l,t,w,h,2);g.SetClip(&clip);
        LinearGradientBrush sky(PointF(l,t),PointF(l,t+h),color(warm?0xee756d:0x6464cb),color(warm?0xffd58b:0x7de3ef));
        g.FillRectangle(&sky,l,t,w,h);
        dot(l+.68f*w,t+h*.35f,portrait?4.5f:6.2f,warm?0xffefb8:0xd9f6ff);
        for(int i=0;i<3;++i){
            uiColor land[]={0xcc555e,0x933f59,0x502e4b},water[]={0x497fca,0x364f9d,0x282c69};
            float a=t+h*(.42f+i*.17f);
            GraphicsPath ridge;
            ridge.StartFigure();
            ridge.AddBezier(l-1,a+(i%2?10:0),l+w*.36f,a-13,l+w*.47f,a+21,l+w+2,a-2);
            ridge.AddLine(l+w+2,a-2,l+w+2,t+h+1);
            ridge.AddLine(l+w+2,t+h+1,l-1,t+h+1);ridge.CloseFigure();
            SolidBrush b(color(warm?land[i]:water[i]));g.FillPath(&b,&ridge);
        }
        g.Restore(save);
    }
    void play(float x,float y,uiColor c) {
        PointF points[]={{x-3,y-5},{x+5,y},{x-3,y+5}};
        SolidBrush b(color(c));g.FillPolygon(&b,points,3);
    }
};
