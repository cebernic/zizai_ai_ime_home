#pragma once
#include "caret_line.h"

namespace zizai {
// Coordinates in the captured client rectangle. UIA is authoritative when
// it supplies an editor-sized rectangle containing the insertion point.
struct DraftLayout {
    RECT box{};
    int historyLeft=0;
    bool bounded=false;
};

inline DraftLayout draftLayout(const BYTE* pixels,int w,int h,RECT caret,int em,int panel,RECT editor){
    int x=std::clamp<int>(caret.left,0,w),y=std::clamp<int>(caret.bottom,0,h);
    int left=std::clamp(panel,0,std::max(0,w-1));
    if(editor.right>editor.left&&editor.bottom>editor.top&&editor.left<=x&&editor.right>=x&&
       editor.top<=y&&editor.bottom+em>=y&&editor.bottom-editor.top<=h){
        RECT client{0,0,w,h},clipped{};
        if(IntersectRect(&clipped,&client,&editor))return {clipped,clipped.left,true};
    }
    // A long horizontal contrast edge crossing the pane is a much better
    // boundary than the caret's baseline. Ignore glyphs and short bubbles.
    auto value=[&](int u,int v){return intensity(pixels+4*(v*w+u));};
    int top=-1;
    int step=std::max(1,(w-left)/160);
    for(int v=y-std::max(3,em/2);v>0;--v){
        int n=0,up=0,down=0;
        for(int u=left;u<w;u+=step){
            int diff=value(u,v)-value(u,v-1);
            up+=diff>=10;down+=diff<=-10;n++;
        }
        if(n>=12&&std::max(up,down)*4>=n*3){top=v;break;}
    }
    if(top<0){
        // No structural evidence: allow the anchored row only. In
        // particular, do not interpret the whole window as a draft.
        return {{0,std::max(0,y-lineDepth(caret,em)),w,y},left,false};
    }
    // Walk the top border towards the left until the continuous edge
    // ends. Rounded corners leave a short gap before the true left edge.
    int edge=std::min(w-1,std::max(x,left)),gap=0;
    for(int u=edge;u>=0;--u){
        if(std::abs(value(u,top)-value(u,top-1))>=10){edge=u;gap=0;}
        else if(++gap>em)break;
    }
    int begin=std::max(0,std::min(x,edge-em/2));
    // The toolbar occupies the bottom of a tall input pane. Preserve
    // the current line even when the window is unusually short.
    int end=std::max(y,h-2*em);
    return {{begin,top+1,w,end},begin,true};
}

// Look from the same insertion point in both directions. Mirror only a
// shallow strip of pixels and translate the detected bounds back.
inline CaretLine rightOfCaret(const BYTE* pixels,int width,int height,RECT caret,int em,RECT editor){
    int x=std::clamp<int>(caret.left,0,width);
    int w=std::min(width,int(editor.right))-x;
    int end=std::clamp<int>(caret.bottom,0,height);
    int top=std::max<int>(editor.top,end-lineDepth(caret,em)),h=end-top;
    if(w<6||h<6)return {};
    std::vector<BYTE> strip(w*h*4);
    for(int y=0;y<h;y++)for(int i=0;i<w;i++)
        memcpy(strip.data()+4*(y*w+i),pixels+4*((top+y)*width+x+w-1-i),4);
    auto found=locateLine(strip.data(),w,h,{w,caret.top-top,w,h},em);
    if(!found)return {};
    return {x+w-found.right,top+found.top,x+w-found.left,top+found.bottom,found.background};
}

// Find nearby draft rows independently of how Windows OCR groups paragraphs.
// This also handles a line whose first glyph starts far from the caret.
inline std::vector<CaretLine> draftRows(const BYTE* pixels,int w,RECT area,int em){
    std::vector<CaretLine> rows;
    if(area.bottom<=area.top||area.right-area.left<em)return rows;
    std::array<int,256> histogram{};
    auto value=[&](int x,int y){return intensity(pixels+4*(y*w+x));};
    for(int y=area.top;y<area.bottom;y+=2)
        for(int x=area.left;x<area.right;x+=3)++histogram[value(x,y)];
    int bg=int(std::max_element(histogram.begin(),histogram.end())-histogram.begin());
    CaretLine line{};
    auto finish=[&](){
        if(line.height()>=em/2&&line.height()<=em*2&&line.width()>=em/2)rows.push_back(line);
        line={};
    };
    for(int y=area.top;y<area.bottom;y++){
        int lo=area.right,hi=area.left,n=0;
        for(int x=area.left;x<area.right;x++)if(std::abs(value(x,y)-bg)>38){
            lo=std::min(lo,x);hi=x+1;++n;
        }
        if(n<3||n*10>=(area.right-area.left)*9)continue;
        if(line&&y-line.bottom>std::max(2,em/6))finish();
        if(!line)line={lo,y,hi,y+1,bg};
        else{line.left=std::min(line.left,lo);line.right=std::max(line.right,hi);line.bottom=y+1;}
    }
    finish();
    return rows;
}

// The popup anchor can be displaced from the insertion bar. A narrow
// vertical stroke of a distinct colour provides a second independent
// anchor. Do not rely on a particular theme, colour or blink phase.
inline bool visibleCaret(const BYTE* p,int w,int h,RECT& caret,RECT box,int em){
    double best=1e30;
    RECT hit{};
    int y0=std::max<int>(box.top,caret.bottom-4*em),y1=std::min<int>(h,caret.bottom+em);
    int x0=std::max<int>(box.left,caret.left-em*4),x1=std::min<int>(w,caret.left+em*4);
    auto colored=[&](int x,int y){
        auto c=p+4*(y*w+x);
        return std::max({c[0],c[1],c[2]})-std::min({c[0],c[1],c[2]})>50;
    };
    for(int x=x0;x<x1;x++){
        int first=-1;
        for(int y=y0;y<=y1;y++){
            if(y<y1&&colored(x,y)){if(first<0)first=y;continue;}
            if(first<0)continue;
            int top=first;first=-1;
            if(y-top<em*3/4||y-top>em*2)continue;
            int mid=(y+top)/2;
            if(x>0&&colored(x-1,mid))continue;
            int end=x+1;
            while(end<w&&end-x<=em/3&&colored(end,mid))++end;
            if(end-x>std::max(2,em/4))continue;
            double d=std::hypot(double(caret.left-x),double(caret.bottom-y));
            if(d<best){best=d;hit={x,top,end,y};}
        }
    }
    if(best>em*4||hit.bottom<=caret.top||hit.top>=caret.bottom)return false;
    caret=hit;return true;
}

// If the bar is hidden, find the nearest text band across the editor
// rather than assuming the last glyph touches the popup's x coordinate.
inline bool findDraftRow(const BYTE* p,int w,int h,RECT caret,DraftLayout layout,int em,
                         CaretLine& left,CaretLine& right){
    RECT area=layout.box;
    area.top=std::max<int>(area.top,caret.bottom-4*em);
    area.bottom=std::min<int>(area.bottom,caret.bottom+em);
    if(!layout.bounded){
        area.left=std::max<int>(area.left,layout.historyLeft);
        area.bottom=std::min<int>(h,caret.bottom+em);
    }
    if(area.top>=area.bottom)return false;
    auto rows=draftRows(p,w,area,em);
    double best=1e30;
    CaretLine row{};
    for(const auto& r:rows){
        long dx=std::max({0L,r.left-caret.left,caret.left-r.right});
        long dy=std::max({0L,r.top-caret.bottom,caret.top-r.bottom});
        if(dx>4*em||r.bottom<=caret.top||r.top>=caret.bottom)continue;
        double distance=std::hypot(double(dx),2.*dy)+std::abs(caret.bottom-r.bottom)*.25;
        if(distance<best){best=distance;row=r;}
    }
    if(!row)return false;
    int x=std::clamp<int>(caret.left,row.left,row.right);
    if(x-row.left<row.height()/2)x=row.left;
    if(row.right-x<row.height()/2)x=row.right;
    if(x>row.left){left=row;left.right=x;}
    if(x<row.right){right=row;right.left=x;}
    return left||right;
}
}
