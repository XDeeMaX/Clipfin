// Creates the embedded multi-size tray and application icons from vector paths.
#include "common.h"
#include <objidl.h>
#include <gdiplus.h>
#include <cstdio>
using namespace Gdiplus;
#pragma pack(push,2)
struct Entry { BYTE w,h,pal=0,res=0; WORD planes=1,depth=32; DWORD bytes=0,offset=0; };
#pragma pack(pop)
void saveIcon(const wchar_t* path,bool recording){
    WORD header[]={0,1,7};
    int sizes[]={16,20,24,32,48,64,128};
    Entry table[7]{};
    FILE* f{};_wfopen_s(&f,path,L"wb");
    fwrite(header,sizeof(header),1,f);
    fwrite(table,sizeof(table),1,f);
    for(int idx=0;idx<7;idx++){
        int n=sizes[idx],stride=(n+31)/32*4;
        Entry e{BYTE(n),BYTE(n)};
        e.offset=ftell(f);e.bytes=40+4*n*n+stride*n;table[idx]=e;
        BITMAPINFOHEADER bi{40,n,n*2,1,32,BI_RGB};fwrite(&bi,40,1,f);
        Bitmap b(n,n,PixelFormat32bppARGB);
        {
            Graphics g(&b); g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.ScaleTransform(n/32.f,n/32.f);
            SolidBrush black(Color(255,22,24,31)), coral(Color(255,255,112,86)),white(Color(255,250,250,248)),red(Color(255,249,50,57));
            if(recording){
                g.FillEllipse(&red,0,0,32,32);
                g.FillRectangle(&white,10,10,12,12);
            }else{
                GraphicsPath p;
                p.AddArc(0,0,16,16,180,90);p.AddArc(16,0,16,16,270,90);
                p.AddArc(16,16,16,16,0,90);p.AddArc(0,16,16,16,90,90);p.CloseFigure();
                g.FillPath(&black,&p);
                Pen pen(Color(255,252,247,240),3.f);pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                for(int r=0;r<4;r++){
                    g.DrawLine(&pen,6,11,6,8);g.DrawArc(&pen,6,6,4,4,180.f,90.f);g.DrawLine(&pen,8,6,11,6);
                    g.TranslateTransform(16,16);g.RotateTransform(90);g.TranslateTransform(-16,-16);
                }
                g.FillEllipse(&coral,10,10,12,12);
            }
        }
        for(int y=n-1;y>=0;y--)for(int x=0;x<n;x++){
            Color c;b.GetPixel(x,y,&c);DWORD rgba=c.GetValue();fwrite(&rgba,4,1,f);
        }
        vector<BYTE> mask(stride*n);fwrite(mask.data(),mask.size(),1,f);
    }
    fseek(f,sizeof(header),SEEK_SET);fwrite(table,sizeof(table),1,f);fclose(f);
}
int main(){ GdiplusStartupInput input;ULONG_PTR token;GdiplusStartup(&token,&input,nullptr);
    saveIcon(L"Clipfin.ico",false);saveIcon(L"Live.ico",true);GdiplusShutdown(token);}
