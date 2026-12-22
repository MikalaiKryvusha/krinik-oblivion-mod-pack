#pragma once

namespace ssr {
struct Entries {
    void *reset,*setPipelineState,*setStencilRef,*setRenderTargets,*setIndexBuffer,*drawIndexed,*resourceBarrier,*clearTarget,*clearDepth,*execute;
    void *createShaderView,*createTargetView,*createDepthView,*copyDescriptors,*createCompute,*createGraphics,*createStream;
    void *createWritableView,*executeIndirect;   // diagnostic build
};
// Resolve through a temporary list and queue on the given device. No fixed game or runtime addresses.
bool entries(void* device,Entries& out);
}
