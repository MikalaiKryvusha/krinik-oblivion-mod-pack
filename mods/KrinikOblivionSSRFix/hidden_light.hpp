#pragma once
// The finished color of the frame with the hidden world in place of the models. The water trace of the next frame reads it.
// survey  before the water: material, slope and distance of the visible surfaces, in cells of 8 by 8 pixels.
// finish  after the last pass that changes the color: light of every cell, then the hidden pixels.
#include "hidden_layer.hpp"
#include "survey.h"
#include "collect.h"
#include "relight.h"

namespace ssr {
class HiddenLight {
    static constexpr UINT inputs=7,results=3,set=inputs+results;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> surveyPass,collectPass,relightPass;
    static constexpr State readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,writable=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

    // A state that already allows the read stays. The engine often combines several read states.
    static State reading(State s) { return (s&readable)?s:readable; }
    void run(const Lists::Work& w,ID3D12PipelineState* pass,UINT first,UINT width,UINT height) const {
        w.list->SetPipelineState(pass);
        w.list->SetComputeRootDescriptorTable(0,lists.gpu(w,first));
        w.list->SetComputeRootDescriptorTable(1,lists.gpu(w,first+inputs));
        w.list->Dispatch((width+7)/8,(height+7)/8,1);
    }
    void begin(const Lists::Work& w,const Layer& l) const {
        const UINT c[4]={UINT(l.layout.width),l.layout.height,l.cellsWide,l.cellsHigh};
        w.list->SetComputeRootSignature(root.Get());
        w.list->SetComputeRoot32BitConstants(2,4,c,0);
    }
public:
    Timing surveyCost,finishCost;

    // Preparation thread.
    bool start(ID3D12Device* d) {
        D3D12_DESCRIPTOR_RANGE ranges[2]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,inputs,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,results,0,0,0}};
        D3D12_ROOT_PARAMETER p[3]{};
        p[0].ParameterType=p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[0].DescriptorTable={1,&ranges[0]}; p[1].DescriptorTable={1,&ranges[1]};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[2].Constants={0,0,4};
        D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters=3; rd.pParameters=p;
        ComPtr<ID3DBlob> blob;
        if (FAILED(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr)) ||
            FAILED(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        auto create=[&](const D3D12_SHADER_BYTECODE& code,ComPtr<ID3D12PipelineState>& out) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC pd{}; pd.pRootSignature=root.Get(); pd.CS=code;
            return SUCCEEDED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&out)));
        };
        device=d;
        return create({g_survey,sizeof(g_survey)},surveyPass) && create({g_collect,sizeof(g_collect)},collectPass) && create({g_relight,sizeof(g_relight)},relightPass);
    }
    // water is the depth the trace reads, so compute shaders can read it here. The layer textures rest readable.
    void survey(const Lists::Work& w,const Layer& l,const Surface& color,const Surface& normal,const Surface& depth,ID3D12Resource* water) {
        lists.read(w,0,color.resource,l.layout.color[l.surfaceColor]); lists.read(w,1,normal.resource,l.layout.color[l.surfaceNormal]);
        lists.read(w,2,depth.resource,depthRead); lists.read(w,3,water,depthRead); lists.read(w,4,l.worldDepth.Get(),depthRead);
        lists.write(w,inputs,l.cellKinds.Get(),DXGI_FORMAT_R32_UINT); lists.write(w,inputs+1,l.cellColor.Get(),cellFormat); lists.write(w,inputs+2,l.cellShape.Get(),cellFormat);
        Barriers b;
        b.add(color.resource,all,color.state,reading(color.state)); b.add(normal.resource,all,normal.state,reading(normal.state));
        b.add(depth.resource,0,depth.state,reading(depth.state)); b.add(l.worldDepth.Get(),0,D3D12_RESOURCE_STATE_DEPTH_WRITE,readable);
        for (auto r:{l.cellKinds.Get(),l.cellColor.Get(),l.cellShape.Get()}) b.add(r,all,readable,writable);
        b.put(w.list);
        begin(w,l);
        run(w,surveyPass.Get(),0,l.cellsWide,l.cellsHigh);
        b.add(color.resource,all,reading(color.state),color.state); b.add(normal.resource,all,reading(normal.state),normal.state);
        b.add(depth.resource,0,reading(depth.state),depth.state); b.add(l.worldDepth.Get(),0,readable,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        for (auto r:{l.cellKinds.Get(),l.cellColor.Get(),l.cellShape.Get()}) b.add(r,all,writable,readable);
        b.put(w.list);
    }
    void finish(const Lists::Work& w,const Layer& l,const Surface& color) {
        const auto surface=l.color[l.surfaceColor].Get(),normal=l.color[l.surfaceNormal].Get();
        const auto finished=l.layout.color[0];
        lists.read(w,0,color.resource,finished); lists.read(w,1,l.cellKinds.Get(),DXGI_FORMAT_R32_UINT); lists.read(w,3,l.cellShape.Get(),cellFormat);
        lists.write(w,inputs,l.cellLight.Get(),cellFormat);
        lists.read(w,set,color.resource,finished); lists.read(w,set+1,surface,l.layout.color[l.surfaceColor]); lists.read(w,set+2,normal,l.layout.color[l.surfaceNormal]);
        lists.read(w,set+3,l.cellShape.Get(),cellFormat); lists.read(w,set+4,l.worldDepth.Get(),depthRead); lists.read(w,set+5,l.cellLight.Get(),cellFormat); lists.read(w,set+6,l.cellColor.Get(),cellFormat);
        lists.write(w,set+inputs,l.previous.Get(),finished);
        const auto target=D3D12_RESOURCE_STATE_RENDER_TARGET;
        Barriers b;
        b.add(color.resource,all,color.state,reading(color.state)); b.add(l.worldDepth.Get(),0,D3D12_RESOURCE_STATE_DEPTH_WRITE,readable);
        b.add(surface,all,target,readable); b.add(normal,all,target,readable);
        b.add(l.cellLight.Get(),all,readable,writable); b.add(l.previous.Get(),all,readable,writable);
        b.put(w.list);
        begin(w,l);
        run(w,collectPass.Get(),0,l.cellsWide,l.cellsHigh);
        b.add(l.cellLight.Get(),all,writable,readable); b.put(w.list);
        run(w,relightPass.Get(),set,UINT(l.layout.width),l.layout.height);
        b.add(color.resource,all,reading(color.state),color.state); b.add(l.worldDepth.Get(),0,readable,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        b.add(surface,all,readable,target); b.add(normal,all,readable,target); b.add(l.previous.Get(),all,writable,readable);
        b.put(w.list);
    }
    // A frame without covered pixels only needs a copy.
    void copy(const Lists::Work& w,const Surface& from,ID3D12Resource* to) const {
        Barriers b;
        b.add(from.resource,all,from.state,D3D12_RESOURCE_STATE_COPY_SOURCE); b.add(to,all,readable,D3D12_RESOURCE_STATE_COPY_DEST); b.put(w.list);
        w.list->CopyResource(to,from.resource);
        b.add(from.resource,all,D3D12_RESOURCE_STATE_COPY_SOURCE,from.state); b.add(to,all,D3D12_RESOURCE_STATE_COPY_DEST,readable); b.put(w.list);
    }
};
inline HiddenLight light;
}
