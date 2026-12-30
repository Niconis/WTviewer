#include "layout.hpp"

namespace wt {
HudSize measureHud(const Layout& l,RECT a,int fields,int engines) {
    const int aw=a.right-a.left,ah=a.bottom-a.top;
    const int size=l.font,rowHeight=size+9;
    HudSize m;
    if(aw<32 || ah<32) return m;
    m.caption=std::max(10,size*2/3);
    m.labelWidth=6*(m.caption+1);
    m.unitWidth=4*m.caption;
    m.colWidth=std::max(int(size*6.1),8*m.caption+8);
    const bool automatic=l.x<0;
    m.scale=std::clamp(ah/1080.f,.82f,1.65f);
    // Leave the upper 30%, lower 32% and the centre of the game view free by default.
    const int maxWidth=automatic?int(aw*.38):aw-2;
    const int maxHeight=automatic?int(ah*.38):ah-2;
    if(l.horizontal) m.cols=std::max(1,std::min(fields,int((maxWidth/m.scale-12)/m.colWidth)));
    const int vertical=m.labelWidth+size*5+m.unitWidth+32;
    const int engineWidth=23*m.caption+(l.has(EnginePower)?0:7*m.caption);
    m.width=std::max({int(size*11.4),l.horizontal?m.colWidth*m.cols+12:vertical,engines?engineWidth:0});
    m.height=size+21+(l.horizontal?(fields+m.cols-1)/m.cols*(size*2+15):fields*rowHeight)
        +engines*rowHeight;
    m.scale=std::min({m.scale,maxWidth/float(m.width),maxHeight/float(m.height)});
    const int pw=std::min(maxWidth,int(std::ceil(m.width*m.scale)));
    const int ph=std::min(maxHeight,int(std::ceil(m.height*m.scale)));
    const int x=a.left+(automatic?int(.016*aw):int((aw-pw)*l.x));
    const int y=a.top+(automatic?int(.49*ah)-ph/2:int((ah-ph)*l.y));
    m.rect={x,y,x+pw,y+ph};
    return m;
}
}
