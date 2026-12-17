#pragma once
#include "core.hpp"
#include <objidl.h>
#include <gdiplus.h>

namespace wt {
using Ink = unsigned int;
constexpr Ink bg=0x10151D, panel=0x18212D, sub=0x202D3C, line=0x2D3B4B, white=0xF3F7FC,
    gray=0xA6B6CA, quiet=0x8095AE, mint=0x64E1CC, orange=0xFFB870, red=0xFF827B, blue=0x7EBAFF;
constexpr Ink palette[]={mint,white,blue,0xD3F889,orange};
struct Box {
    int x,y,w,h;
    bool has(int px,int py) const {return px>=x && py>=y && px<x+w && py<y+h;}
};
struct Buffer {
    int width=0,height=0;
    void* pixels=nullptr;
    HDC dc=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ old=nullptr;
    void resize(int w,int h);
    void release();
    ~Buffer() { release(); }
};
struct Canvas {
    Gdiplus::Bitmap surface;
    Gdiplus::Graphics g;
    std::array<std::unique_ptr<Gdiplus::Font>,4*36> fonts;
    Canvas(Buffer& buffer,float scale,bool clear=true);
    void fill(Box b,Ink ink,int radius=0,int alpha=255);
    void dot(int x,int y,int radius,Ink color);
    void path(int x1,int y1,int x2,int y2,Ink color,float width=1);
    void text(Box b,const W& s,int size,Ink color=white,int align=0,bool bold=false,bool numeric=false);
    void mark(int x,int y);
};
}
