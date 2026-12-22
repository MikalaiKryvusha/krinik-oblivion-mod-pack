// Addresses of the public Direct3D 12 methods. Only this file uses the C interface.
#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#include <windows.h>
#include <d3d12.h>
#include "vtable.hpp"

namespace ssr {
bool entries(void* any,Entries& out) {
    auto unknown=static_cast<IUnknown*>(any);
    ID3D12Device4* device=nullptr;
    if (FAILED(unknown->lpVtbl->QueryInterface(unknown,IID_ID3D12Device4,reinterpret_cast<void**>(&device)))) return false;
    ID3D12GraphicsCommandList* list=nullptr;
    ID3D12CommandQueue* queue=nullptr;
    D3D12_COMMAND_QUEUE_DESC desc{};
    bool ok=SUCCEEDED(device->lpVtbl->CreateCommandList1(device,0,D3D12_COMMAND_LIST_TYPE_DIRECT,D3D12_COMMAND_LIST_FLAG_NONE,
                          IID_ID3D12GraphicsCommandList,reinterpret_cast<void**>(&list)))
         && SUCCEEDED(device->lpVtbl->CreateCommandQueue(device,&desc,IID_ID3D12CommandQueue,reinterpret_cast<void**>(&queue)));
    if (ok) {
        out.reset=reinterpret_cast<void*>(list->lpVtbl->Reset);
        out.setPipelineState=reinterpret_cast<void*>(list->lpVtbl->SetPipelineState);
        out.setStencilRef=reinterpret_cast<void*>(list->lpVtbl->OMSetStencilRef);
        out.setRenderTargets=reinterpret_cast<void*>(list->lpVtbl->OMSetRenderTargets);
        out.setIndexBuffer=reinterpret_cast<void*>(list->lpVtbl->IASetIndexBuffer);
        out.drawIndexed=reinterpret_cast<void*>(list->lpVtbl->DrawIndexedInstanced);
        out.clearTarget=reinterpret_cast<void*>(list->lpVtbl->ClearRenderTargetView);
        out.clearDepth=reinterpret_cast<void*>(list->lpVtbl->ClearDepthStencilView);
        out.resourceBarrier=reinterpret_cast<void*>(list->lpVtbl->ResourceBarrier);
        out.execute=reinterpret_cast<void*>(queue->lpVtbl->ExecuteCommandLists);
        out.createShaderView=reinterpret_cast<void*>(device->lpVtbl->CreateShaderResourceView);
        out.createTargetView=reinterpret_cast<void*>(device->lpVtbl->CreateRenderTargetView);
        out.createDepthView=reinterpret_cast<void*>(device->lpVtbl->CreateDepthStencilView);
        out.copyDescriptors=reinterpret_cast<void*>(device->lpVtbl->CopyDescriptors);
        out.createCompute=reinterpret_cast<void*>(device->lpVtbl->CreateComputePipelineState);
        out.createGraphics=reinterpret_cast<void*>(device->lpVtbl->CreateGraphicsPipelineState);
        out.createStream=reinterpret_cast<void*>(device->lpVtbl->CreatePipelineState);
        out.createWritableView=reinterpret_cast<void*>(device->lpVtbl->CreateUnorderedAccessView);
        out.executeIndirect=reinterpret_cast<void*>(list->lpVtbl->ExecuteIndirect);
    }
    if (queue) queue->lpVtbl->Release(queue);
    if (list) list->lpVtbl->Release(list);
    device->lpVtbl->Release(device);
    return ok;
}
}
