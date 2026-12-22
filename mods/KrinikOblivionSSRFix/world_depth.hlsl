// Depth of the world without the first-person models, and its nearest-surface pyramid.
// Depth is reversed. 0 is infinitely far, a larger value is nearer.
Texture2D<float> SceneDepth:register(t0);
Texture2D<float> MarkedDepth:register(t1);
Texture2D<uint2> MarkedStencil:register(t2);
RWTexture2D<float> Source:register(u0);
RWTexture2D<float> Target:register(u1);
cbuffer Constants:register(b0)
{
    uint Marker;
    uint Masked;
    uint2 Size;
};

// The custom depth pass repeats the same mesh with its own vertex shader. Allow rounding, never a different surface.
static const float SameSurface=0.998;

[numthreads(8,8,1)]
void remove_marked(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=Size)) return;
    float depth=SceneDepth[p];
    // A marked model behind a wall is not the visible surface here. The wall stays.
    if (Masked && MarkedStencil[p].g==Marker && MarkedDepth[p]>=depth*SameSurface) depth=-1;
    Source[p]=depth;
}

// A removed pixel is -1 until it is filled. Depth is linear on the screen along any straight line, for a surface and for a
// ray alike. A ray that is in front of both edges of a gap is therefore in front of the straight line between them, so the
// filling never blocks a visible target beyond the gap. A ray that ends inside the gap meets the line.
// KNOWN DEFECT, seen in the game on 22 December 2026: the trace accepts such a hit and reads the color of the model there.
// The filling has to give way to the real depth and color of the hidden world, plan 143 of the pack repository.
// Rays on water run close to the vertical, so columns decide. A gap that reaches the screen edge uses its row.
[numthreads(64,1,1)]
void fill_columns(uint id:SV_DispatchThreadID)
{
    if (id>=Size.x) return;
    int start=-1;
    float before=-1;
    for (uint y=0;y<=Size.y;++y) {
        const bool end=y==Size.y;
        const float depth=end?-1:Source[uint2(id,y)];
        if (!end && depth<0) { if (start<0) start=int(y); continue; }
        if (start>=0) {
            const bool whole=!end && before>=0;
            const float from=before>=0?before:max(depth,0),to=end?from:depth;
            const float scale=1.0/float(int(y)-start+1);
            for (int k=start;k<int(y);++k) {
                const float value=lerp(from,to,float(k-start+1)*scale);
                Source[uint2(id,k)]=whole?value:-2-value;     // -2 and below, one edge only
            }
            start=-1;
        }
        before=depth;
    }
}
[numthreads(1,64,1)]
void fill_rows(uint2 id:SV_DispatchThreadID)
{
    if (id.y>=Size.y) return;
    int start=-1;
    float before=-1;
    for (uint x=0;x<=Size.x;++x) {
        const bool end=x==Size.x;
        const float depth=end?-1:Source[uint2(x,id.y)];
        if (!end && depth<0) { if (start<0) start=int(x); continue; }
        if (start>=0) {
            const bool whole=!end && before>=0;
            const float scale=1.0/float(int(x)-start+1);
            for (int k=start;k<int(x);++k)
                Source[uint2(k,id.y)]=whole?lerp(before,depth,float(k-start+1)*scale):-2-Source[uint2(k,id.y)];
            start=-1;
        }
        before=depth;
    }
}

#ifdef SSR_DIAGNOSTIC
RWStructuredBuffer<float4> Dump:register(u2);
[numthreads(8,8,1)]
void dump(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=Size)) return;
    Dump[p.y*Size.x+p.x]=float4(SceneDepth[p],Masked?MarkedDepth[p]:-1,Masked?float(MarkedStencil[p].g):-1,Source[p]);
}
#endif

[numthreads(8,8,1)]
void reduce(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=(Size+1)/2)) return;
    uint2 a=min(p*2,Size-1);
    uint2 b=min(p*2+1,Size-1);
    Target[p]=max(max(Source[a],Source[uint2(b.x,a.y)]),max(Source[uint2(a.x,b.y)],Source[b]));
}
