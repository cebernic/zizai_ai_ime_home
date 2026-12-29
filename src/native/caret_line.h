#pragma once
#include <array>
#include <cmath>

namespace zizai {
// All coordinates are local to the client bitmap. The TSF extent may end
// at the candidate window, a line spacing below the actual blinking caret.
struct CaretLine {
    int left=0,top=0,right=0,bottom=0,background=0;
    int width()const{return right-left;}
    int height()const{return bottom-top;}
    explicit operator bool()const{return width()>0&&height()>0;}
};

inline int intensity(const BYTE* p){return (p[0]+2*p[1]+p[2])/4;}

// Compare possible CJK cell pitches by how much ink the proposed cuts
// would slice through. A one-pixel change in glyph height should not
// shift every subsequent cut on a long line.
inline std::vector<int> cellCuts(const BYTE* pixels,int stride,CaretLine r){
    int w=r.width(),h=r.height();
    int cols=std::max(1,int(std::round(double(w)/(h+.5))));
    std::vector<int> cost(w);
    for(int y=r.top;y<r.bottom;y++){
        const BYTE* p=pixels+4*(stride*y+r.left);
        int last=std::abs(intensity(p)-r.background);
        for(int i=1;i<w;i++){
            int v=std::abs(intensity(p+4*i)-r.background);
            cost[i]+=std::min(v,last);last=v;
        }
    }
    if(cols>=5){
        double best=1e30;
        int nominal=cols;
        for(int n=std::max(3,nominal-nominal/6);n<=std::min(w,nominal+nominal/6);n++){
            double total=0;
            for(int i=1;i<n;i++)total+=cost[(i*w+n-1)/n];
            double mean=total/(n-1);
            if(mean<best){best=mean;cols=n;}
        }
    }
    std::vector<int> cuts;
    for(int i=1;i<cols;i++){
        int cut=(i*w+cols-1)/cols;
        if(h>=10&&cut>1&&cut+1<w){
            int nominal=cut;
            for(int k:{nominal-1,nominal+1})
                if(cost[k]<cost[cut])cut=k;
        }
        cuts.push_back(cut);
    }
    return cuts;
}

inline int lineDepth(RECT caret,int em){
    return std::clamp(std::max(3*em,int(caret.bottom-caret.top)+em),32,256);
}

inline CaretLine locateLine(const BYTE* pixels,int w,int h,RECT caret,int em){
    int right=std::clamp<int>(caret.left,0,w),end=std::clamp<int>(caret.bottom,0,h);
    if(right<6||end<6||em<6)return {};
    int top=std::max(0,end-lineDepth(caret,em)),start=std::max(0,right-6*em);
    auto gray=[&](int x,int y){return intensity(pixels+4*(y*w+x));};
    // Estimate the dominant background locally, independent of theme.
    std::array<int,256> histogram{};
    for(int y=top;y<end;y++)for(int x=start;x<right;x++)++histogram[gray(x,y)];
    int bg=int(std::max_element(histogram.begin(),histogram.end())-histogram.begin());
    auto ink=[&](int x,int y){return std::abs(gray(x,y)-bg)>38;};
    auto occupied=[&](int y){
        int n=0;
        // A blinking caret can add a tall 2-4 px stroke at the boundary.
        // Estimate the baseline without it before walking the full width.
        int stop=right-std::clamp(em/4,2,6);
        for(int x=start;x<stop;x++)n+=ink(x,y);
        return n>=3&&n*10<(right-start)*9;
    };
    // Find text baselines from the anchor upward, rejecting horizontal
    // rules and distant rows. Choose the nearest row that reaches the caret.
    int y=end-1;
    while(y>=top){
        while(y>=top&&!occupied(y))--y;
        if(y<top||end-1-y>em*3/2)break;
        int bottom=y+1,first=y;
        for(--y;y>=top&&first-y<=std::max(2,em/7);--y)
            if(occupied(y))first=y;
        int height=bottom-first;
        if(height<std::max(5,em/3)||height>em*2)continue;
        // For glyphs on one baseline the distance between boxes reduces
        // to the horizontal gap. Scale it by the measured ink height.
        int gap=std::max(5,height*4/5);
        int left=right,edge=right,limit=0;
        for(int x=right-1;x>=limit&&left-x<=gap+1;--x){
            int count=0;
            for(int row=first;row<bottom;row++)count+=ink(x,row);
            if(!count)continue;
            if(count==height&&first>top&&ink(x,first-1)&&bottom<end&&ink(x,bottom)){
                if(right-x<=std::max(3,height/4))continue; // caret
                break; // widget divider
            }
            if(left==right)edge=x+1;
            left=x;
        }
        if(edge-left<std::max(5,height/3))continue;
        return {left,first,edge,bottom,bg};
    }
    return {};
}
}

