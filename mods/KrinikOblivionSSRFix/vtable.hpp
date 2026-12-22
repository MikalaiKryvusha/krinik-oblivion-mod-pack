#pragma once

namespace ssr {
struct Entries {
    void *setPipelineState,*setStencilRef,*setRenderTargets,*resourceBarrier,*execute;
    void *createShaderView,*createDepthView,*copyDescriptors,*createCompute,*createStream;
    void *createWritableView,*executeIndirect;   // diagnostic build
};
// Resolve through a temporary list and queue on the given device. No fixed game or runtime addresses.
bool entries(void* device,Entries& out);
}
