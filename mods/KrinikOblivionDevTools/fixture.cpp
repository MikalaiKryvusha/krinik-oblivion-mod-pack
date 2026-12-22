// An offscreen render target and real indexed draws. No game installation required.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "capture.hpp"
using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { HRESULT status=(expr); if(FAILED(status)){printf("error line %d hr=%lx\n",__LINE__,status);return 2;} } while(false)
int main() {
    HMODULE mod=LoadLibraryW(L"FixtureTools.dll");
    if (!mod) return 1;
    using Start=bool(*)();
    Start start{};
    auto proc=GetProcAddress(mod,"startFixture");
    memcpy(&start,&proc,sizeof(proc));
    if (!start || !start()) return 3;
    ComPtr<ID3D12Device> dev;
    CHECK(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> alloc;
    CHECK(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
    ComPtr<ID3D12GraphicsCommandList> list;
    CHECK(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
    CHECK(list->Close());
    ComPtr<ID3D12Fence> fence;
    CHECK(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width=desc.Height=64;
    desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> rt;
    CHECK(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&rt)));
    D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;hd.NumDescriptors=1;
    ComPtr<ID3D12DescriptorHeap> views;
    CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&views)));
    auto view=views->GetCPUDescriptorHandleForHeapStart();
    dev->CreateRenderTargetView(rt.Get(),nullptr,view);
    ComPtr<ID3D12Resource> indices;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;desc={};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=12;desc.Height=1;
    desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    CHECK(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&indices)));
    void* dst=nullptr;
    CHECK(indices->Map(0,nullptr,&dst));
    unsigned short data[]={0,1,2,0,2,1};memcpy(dst,data,sizeof(data));indices->Unmap(0,nullptr);
    D3D12_INDEX_BUFFER_VIEW ib={indices->GetGPUVirtualAddress(),12,DXGI_FORMAT_R16_UINT};
    const char hlsl[]="float4 vs(uint i:SV_VertexID):SV_Position{return float4(i==1?1:-1,i==2?1:-1,0,1);}"
                      "float4 ps():SV_Target{return float4(0,1,0,1);}";
    ComPtr<ID3DBlob> vs,ps,rs;
    CHECK(D3DCompile(hlsl,sizeof(hlsl),nullptr,nullptr,nullptr,"vs","vs_5_0",0,0,&vs,nullptr));
    CHECK(D3DCompile(hlsl,sizeof(hlsl),nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&ps,nullptr));
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
    D3D12_ROOT_PARAMETER table{};
    table.ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    table.DescriptorTable={1,&range};
    table.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC rd{};rd.NumParameters=1;rd.pParameters=&table;
    ComPtr<ID3D12DescriptorHeap> master,staging,visible;
    hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&master)));
    CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&staging)));
    hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&visible)));
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format=DXGI_FORMAT_R16_UINT;sd.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
    sd.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;sd.Buffer.NumElements=6;
    dev->CreateShaderResourceView(indices.Get(),&sd,master->GetCPUDescriptorHandleForHeapStart());
    dev->CreateShaderResourceView(nullptr,&sd,staging->GetCPUDescriptorHandleForHeapStart());
    dev->CopyDescriptorsSimple(1,staging->GetCPUDescriptorHandleForHeapStart(),
                               master->GetCPUDescriptorHandleForHeapStart(),hd.Type);
    CHECK(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&rs,nullptr));
    ComPtr<ID3D12RootSignature> root;
    CHECK(dev->CreateRootSignature(0,rs->GetBufferPointer(),rs->GetBufferSize(),IID_PPV_ARGS(&root)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature=root.Get();
    pd.VS={vs->GetBufferPointer(),vs->GetBufferSize()};pd.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
    pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask=15;
    pd.SampleMask=UINT_MAX;pd.SampleDesc.Count=1;
    pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    pd.NumRenderTargets=1;pd.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<ID3D12PipelineState> pso;
    CHECK(dev->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&pso)));
    HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    UINT64 step=0;
    D3D12_VIEWPORT vp={0,0,64,64,0,1};D3D12_RECT scissor={0,0,64,64};
    puts("ready");fflush(stdout);
    for (int c; (c=getchar())!=EOF && c!='q';) {
        if (c!='3' && c!='6') continue;
        CHECK(alloc->Reset());
        CHECK(list->Reset(alloc.Get(),nullptr));
        list->SetGraphicsRootSignature(root.Get());
        ID3D12DescriptorHeap* heaps[]={visible.Get()};
        list->SetDescriptorHeaps(1,heaps);
        auto to=visible->GetCPUDescriptorHandleForHeapStart(),from=staging->GetCPUDescriptorHandleForHeapStart();
        if (c=='3') dev->CopyDescriptorsSimple(1,to,from,hd.Type);
        else dev->CopyDescriptors(1,&to,nullptr,1,&from,nullptr,hd.Type);
        list->SetGraphicsRootDescriptorTable(0,visible->GetGPUDescriptorHandleForHeapStart());
        list->SetPipelineState(pso.Get());
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&scissor);
        list->OMSetRenderTargets(1,&view,FALSE,nullptr);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetIndexBuffer(&ib);
        list->DrawIndexedInstanced(c-'0',1,0,0,0);
        CHECK(list->Close());
        ID3D12CommandList* lists[]={list.Get()};
        queue->ExecuteCommandLists(1,lists);
        CHECK(queue->Signal(fence.Get(),++step));
        CHECK(fence->SetEventOnCompletion(step,done));
        if (WaitForSingleObject(done,5000)!=WAIT_OBJECT_0) return 4;
        puts("done");fflush(stdout);
    }
    CloseHandle(done);
    return 0;
}
