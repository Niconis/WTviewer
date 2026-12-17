#include "draw.hpp"
namespace wt {
using namespace Gdiplus;
static Color color(Ink rgb,int alpha=255) { return Color((unsigned(alpha)<<24)|rgb); }
void Buffer::release() {
    if(dc) { SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); }
    dc=nullptr; pixels=nullptr; width=height=0;
}
void Buffer::resize(int w,int h) {
    if(w==width && h==height && pixels) return;
    release();
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w; info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    dc=CreateCompatibleDC(nullptr);
    bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!dc || !bitmap || !pixels) throw std::runtime_error("surface");
    old=SelectObject(dc,bitmap);
    width=w; height=h;
}
Canvas::Canvas(Buffer& b,float scale,bool clear)
 :surface(b.width,b.height,b.width*4,PixelFormat32bppPARGB,static_cast<BYTE*>(b.pixels)),g(&surface) {
    g.Clear(clear?Color(0,0,0,0):color(bg));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(scale,scale);
}
void Canvas::fill(Box b,Ink ink,int r,int alpha) {
    SolidBrush brush(color(ink,alpha));
    if(r<1) { g.FillRectangle(&brush,b.x,b.y,b.w,b.h); return; }
    GraphicsPath shape;
    int d=std::min({2*r,b.w,b.h});
    shape.AddArc(b.x,b.y,d,d,180,90);
    shape.AddArc(b.x+b.w-d,b.y,d,d,270,90);
    shape.AddArc(b.x+b.w-d,b.y+b.h-d,d,d,0,90);
    shape.AddArc(b.x,b.y+b.h-d,d,d,90,90);
    shape.CloseFigure(); g.FillPath(&brush,&shape);
}
void Canvas::dot(int x,int y,int radius,Ink c) {
    SolidBrush brush(color(c)); g.FillEllipse(&brush,x-radius,y-radius,radius*2,radius*2);
}
void Canvas::path(int x1,int y1,int x2,int y2,Ink c,float thickness) {
    Pen pen(color(c),thickness); g.DrawLine(&pen,x1,y1,x2,y2);
}
void Canvas::text(Box b,const W& s,int size,Ink c,int align,bool bold,bool numeric) {
    if(s.empty() || b.w<=0 || b.h<=0) return;
    size=std::clamp(size,1,35);
    auto& font=fonts[size+36*int(bold)+72*int(numeric)];
    if(!font) font=std::make_unique<Font>(numeric?L"Segoe UI":L"Microsoft YaHei UI",float(size),
        bold?FontStyleBold:FontStyleRegular,UnitPixel);
    SolidBrush brush(color(c));
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    fmt.SetAlignment(align==0?StringAlignmentNear:align==1?StringAlignmentCenter:StringAlignmentFar);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    g.DrawString(s.c_str(),int(s.size()),font.get(),RectF(float(b.x),float(b.y),float(b.w),float(b.h)),&fmt,&brush);
}
void Canvas::mark(int x,int y) {
    SolidBrush brush(color(mint));
    Gdiplus::Point left[]={{x,y+7},{x+17,y+13},{x+17,y+24},{x+11,y+16},{x+3,y+13}};
    Gdiplus::Point right[]={{x+20,y+13},{x+39,y},{x+34,y+10},{x+26,y+15},{x+20,y+24}};
    g.FillPolygon(&brush,left,5); g.FillPolygon(&brush,right,5);
}
}
