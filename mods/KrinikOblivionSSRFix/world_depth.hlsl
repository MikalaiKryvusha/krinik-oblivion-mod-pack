// Depth for the water ray, and its nearest-surface pyramid. The first-person models are replaced with the world behind them.
// Depth is reversed. 0 is infinitely far, a larger value is nearer.
Texture2D<float> SceneDepth:register(t0);
Texture2D<float> HiddenDepth:register(t1);    // 1 where no model covers the world
RWTexture2D<float> Source:register(u0);
RWTexture2D<float> Target:register(u1);
cbuffer Constants:register(b0)
{
    uint Hidden;                              // 0 in a frame without a hidden layer
    uint Unused;
    uint2 Size;
};

[numthreads(8,8,1)]
void uncover(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=Size)) return;
    const float world=Hidden?HiddenDepth[p]:1;
    Source[p]=world<1?world:SceneDepth[p];
}

[numthreads(8,8,1)]
void reduce(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=(Size+1)/2)) return;
    uint2 a=min(p*2,Size-1);
    uint2 b=min(p*2+1,Size-1);
    Target[p]=max(max(Source[a],Source[uint2(b.x,a.y)]),max(Source[uint2(a.x,b.y)],Source[b]));
}

// First level of the engine's second pyramid, the furthest surface of four pixels. The distant march looks for far shores in it.
[numthreads(8,8,1)]
void furthest(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=(Size+1)/2)) return;
    uint2 a=min(p*2,Size-1);
    uint2 b=min(p*2+1,Size-1);
    Target[p]=min(min(Source[a],Source[uint2(b.x,a.y)]),min(Source[uint2(a.x,b.y)],Source[b]));
}
