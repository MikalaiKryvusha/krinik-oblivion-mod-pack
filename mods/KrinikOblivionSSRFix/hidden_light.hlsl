// Light on the hidden world. Its material and depth are real. The light comes from visible surfaces at a similar distance
// and with a similar slope: the sum of their finished colors divided by the sum of their surface colors. Sun, sky, fog and night are already in it.
// Works on cells of 8 by 8 pixels, with sixteen samples each. Depth is reversed, 0 is the sky.
cbuffer Constants:register(b0) { uint2 Size; uint2 Cells; };
static const uint Cell=8,Samples=16;
uint2 sample_at(uint2 cell,uint i) { return cell*Cell+uint2(i%4,i/4)*2+(i/4&1); }
static const float Sky=-64;                   // logarithm of the depth in cells that show the sky

Texture2D<float4> A:register(t0);
Texture2D<float4> B:register(t1);
Texture2D<float> SceneDepth:register(t2);
Texture2D<float> WaterDepth:register(t3);
Texture2D<float> HiddenDepth:register(t4);
RWTexture2D<uint> Kinds:register(u0);         // two bits per sample: 0 water or covered, 1 surface, 2 sky
RWTexture2D<float4> CellColor:register(u1);   // surface color, share of usable pixels
RWTexture2D<float4> CellShape:register(u2);   // normal, logarithm of the depth

// Before the water: A is the surface color, B the normal.
[numthreads(8,8,1)]
void survey(uint2 cell:SV_DispatchThreadID)
{
    if (any(cell>=Cells)) return;
    float3 color=0,normal=0; float depth=0,surfaces=0,skies=0;
    uint kinds=0;
    for (uint i=0;i<Samples;++i) {
        const uint2 p=sample_at(cell,i);
        if (any(p>=Size)) continue;
        const float z=SceneDepth[p];
        uint kind=0;
        if (HiddenDepth[p]>=1 && WaterDepth[p]<=z) {
            if (z>0) { kind=1; ++surfaces; color+=A[p].rgb; normal+=B[p].xyz*2-1; depth+=log2(z); }
            else { kind=2; ++skies; }
        }
        kinds|=kind<<(i*2);
    }
    Kinds[cell]=kinds;
    if (surfaces>=max(skies/3,1)) {
        CellColor[cell]=float4(color/surfaces,surfaces/Samples);
        CellShape[cell]=float4(normal/surfaces,depth/surfaces);
    } else {
        CellColor[cell]=float4(1,1,1,skies/Samples);
        CellShape[cell]=float4(0,0,0,Sky);
    }
}

Texture2D<uint> KindsRead:register(t1);
Texture2D<float4> CellShapeRead:register(t3);
RWTexture2D<float4> CellLight:register(u0);
// After the frame is finished: A is its color.
[numthreads(8,8,1)]
void collect(uint2 cell:SV_DispatchThreadID)
{
    if (any(cell>=Cells)) return;
    const uint kind=CellShapeRead[cell].w>Sky?1:2;
    const uint kinds=KindsRead[cell];
    float3 color=0; float n=0;
    for (uint i=0;i<Samples;++i) if ((kinds>>(i*2)&3)==kind) { color+=A[sample_at(cell,i)].rgb; ++n; }
    CellLight[cell]=float4(n>0?color/n:0,n/Samples);
}

Texture2D<float4> HiddenColor:register(t1);
Texture2D<float4> HiddenNormal:register(t2);
Texture2D<float4> CellLightRead:register(t5);
Texture2D<float4> CellColorRead:register(t6);
RWTexture2D<float4> Result:register(u0);
[numthreads(8,8,1)]
void relight(uint2 p:SV_DispatchThreadID)
{
    if (any(p>=Size)) return;
    const float hidden=HiddenDepth[p];
    if (hidden>=1) { Result[p]=A[p]; return; }
    const bool sky=hidden<=0;
    const float depth=sky?Sky:log2(hidden);
    const float3 normal=HiddenNormal[p].xyz*2-1;
    float3 light=0,color=0;
    // Eight directions, every step half again as far. The last step reaches across half of the screen.
    [loop] for (uint i=0;i<96;++i) {
        const float angle=(float(i%8)+float(i/8)*.38)*.7853982;
        const float reach=1.4*pow(1.42,float(i/8));
        const int2 cell=int2(p/Cell)+int2(round(float2(cos(angle),sin(angle))*reach));
        if (any(cell<0) || any(cell>=int2(Cells))) continue;
        const float4 there=CellLightRead[cell],shape=CellShapeRead[cell];
        if (there.w<=0) continue;
        const float near=exp2(-5*min(abs(shape.w-depth),6));
        const float slope=sky?1:.1+.9*pow(saturate(dot(normal,shape.xyz)),2);
        const float weight=there.w*near*slope/(reach*reach);
        light+=there.rgb*weight; color+=CellColorRead[cell].rgb*weight;
    }
    const float3 surface=sky?1:HiddenColor[p].rgb;
    Result[p]=float4(surface*light/max(color,1e-12),A[p].a);
}
