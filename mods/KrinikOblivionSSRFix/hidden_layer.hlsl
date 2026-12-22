// The world behind the first-person models. Depth is reversed. 0 is infinitely far, a larger value is nearer.
// Every pass is one triangle over the whole screen. Row and column of a pixel are the same in every texture.
cbuffer Constants:register(b0) { float Height; };
float4 screen(uint i:SV_VertexID):SV_Position { return float4(i==1?3:-1,i==2?-3:1,Height,1); }

// Step 1. The scene depth does not know the models yet. Keep it where a model will cover it. 1 stays everywhere else.
Texture2D<float> SceneDepth:register(t0);
Texture2D<float> ModelDepth:register(t1);
float world(float4 p:SV_Position):SV_Depth
{
    const float scene=SceneDepth[uint2(p.xy)];
    if (ModelDepth[uint2(p.xy)]<=scene) discard;
    return scene;
}
// Step 2. The models enter the scene depth with their own rasterized values. The depth test decides as usual.
float models(float4 p:SV_Position):SV_Depth
{
    const float model=ModelDepth[uint2(p.xy)];
    if (model<=0) discard;
    return model;
}
// Only when the frame takes another order than expected: the covered pixels lose their Nanite material, so nothing is
// shaded over the models. 0 is no material.
float forget(float4 p:SV_Position):SV_Depth
{
    if (SceneDepth[uint2(p.xy)]>=1) discard;
    return 0;
}
// Step 3. The covered pixels hold the shaded world until the models are drawn again. The depth test against the world
// depth of step 1 selects them.
Texture2D<float4> Color[8]:register(t0);
struct Kept { float4 c0:SV_Target0,c1:SV_Target1,c2:SV_Target2,c3:SV_Target3,c4:SV_Target4,c5:SV_Target5; };
Kept keep(float4 p:SV_Position)
{
    const uint3 at=uint3(p.xy,0);
    Kept k;
    k.c0=Color[0].Load(at); k.c1=Color[1].Load(at); k.c2=Color[2].Load(at); k.c3=Color[3].Load(at);
    k.c4=Color[4].Load(at); k.c5=Color[5].Load(at);
    return k;
}
// Step 4. The motion of the models returns, and the covered pixels no longer count as Nanite.
struct Restored { float4 velocity:SV_Target0; uint mask:SV_Target1; };
Restored restore(float4 p:SV_Position)
{
    Restored r;
    r.velocity=Color[0].Load(uint3(p.xy,0));
    r.mask=0;
    return r;
}
