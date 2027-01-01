#pragma once
#include <d3d9.h>
namespace sdgo::graphics {
// The renderer binds these objects before submitting the matching draw.
// Keep the binding and its offsets per command, without synchronously asking
// the runtime for another COM reference at every triangle batch.
struct Bindings {
    IDirect3DVertexBuffer9* vb{};
    IDirect3DIndexBuffer9* ib{};
    IDirect3DBaseTexture9* tex{};
    IDirect3DVertexDeclaration9* decl{};
    UINT stride{}, offset{};
    bool hasTexture{}, knownVS{}, vs{};
};
struct DrawCall {
    D3DPRIMITIVETYPE type;
    UINT count;
    INT base;
    UINT minVertex, vertices, start;
    const void* data;
    const void* indices;
    UINT stride;
    D3DFORMAT format;
    bool indexed;
    Bindings state{};
    bool offscreen=false; // for the shadow map only; the camera does not see it
    bool moving=false;    // falling debris: never at the same place twice
    static DrawCall Make(D3DPRIMITIVETYPE t,UINT start,UINT n) {
        return {t,n,0,0,0,start,nullptr,nullptr,0,D3DFMT_UNKNOWN,false};
    }
    static DrawCall Make(D3DPRIMITIVETYPE t,INT base,UINT minV,UINT v,UINT start,UINT n) {
        return {t,n,base,minV,v,start,nullptr,nullptr,0,D3DFMT_UNKNOWN,true};
    }
    static DrawCall Make(D3DPRIMITIVETYPE t,UINT n,const void* data,UINT stride) {
        return {t,n,0,0,0,0,data,nullptr,stride,D3DFMT_UNKNOWN,false};
    }
    static DrawCall Make(D3DPRIMITIVETYPE t,UINT minV,UINT v,UINT n,const void* ix,D3DFORMAT fmt,const void* data,UINT stride) {
        return {t,n,0,minV,v,0,data,ix,stride,fmt,true};
    }
    HRESULT Draw(IDirect3DDevice9* dev) const {
        if (data) return indexed ? dev->DrawIndexedPrimitiveUP(type,minVertex,vertices,count,indices,format,data,stride)
                                 : dev->DrawPrimitiveUP(type,count,data,stride);
        return indexed ? dev->DrawIndexedPrimitive(type,base,minVertex,vertices,start,count)
                       : dev->DrawPrimitive(type,start,count);
    }
};

// A borrowed facade for the renderer's world passes. The runtime device and
// all resources retain their original COM identity. No driver methods change.
class WorldDevice final : public IDirect3DDevice9 {
public:
    using Handler = HRESULT(*)(IDirect3DDevice9*,const DrawCall&);
    bool Begin(void* renderer, IDirect3DDevice9* device, Handler handler) {
        if (!renderer || !device || !handler || slot_ || device==this) return false;
        auto slot = reinterpret_cast<IDirect3DDevice9**>(static_cast<BYTE*>(renderer)+8);
        if (*slot != device) return false;
        real_=device; handler_=handler; slot_=slot; state_={};
        *slot_=this;
        return true;
    }
    void End() {
        if (slot_ && *slot_ == this) *slot_=real_;
        slot_=nullptr;
        handler_=nullptr;
    }
    IDirect3DDevice9* Real() const { return real_; }
    // Lets another reader see the draws of one short submission.
    Handler Swap(Handler handler) { const auto old=handler_; handler_=handler; return old; }
    bool Attached() const { return slot_!=nullptr; }
    // The bindings were changed behind this facade; ask the device again.
    void Forget() { state_={}; }
    // A run of separate triangles in the bound buffers that moves every frame.
    HRESULT DrawMoving(INT first,UINT vertices) {
        auto call=DrawCall::Make(D3DPT_TRIANGLELIST,first,0,vertices,0,vertices/3);
        call.moving=true;
        return Submit(call);
    }
private:
    Bindings state_;
    HRESULT Submit(DrawCall call) {
        call.state=state_;
        HRESULT hr=handler_ ? handler_(real_,call) : call.Draw(real_);
        if(call.data) {
            state_.vb=nullptr;
            if(call.indexed)state_.ib=nullptr;
        }
        return hr;
    }
    IDirect3DDevice9* real_{};
    IDirect3DDevice9** slot_{};
    Handler handler_{};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID a0, void** a1) override { return real_->QueryInterface(a0, a1); }
    ULONG STDMETHODCALLTYPE AddRef() override { return real_->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return real_->Release(); }
    HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override { return real_->TestCooperativeLevel(); }
    UINT STDMETHODCALLTYPE GetAvailableTextureMem() override { return real_->GetAvailableTextureMem(); }
    HRESULT STDMETHODCALLTYPE EvictManagedResources() override { return real_->EvictManagedResources(); }
    HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3D9** a0) override { return real_->GetDirect3D(a0); }
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(D3DCAPS9* a0) override { return real_->GetDeviceCaps(a0); }
    HRESULT STDMETHODCALLTYPE GetDisplayMode(UINT a0, D3DDISPLAYMODE* a1) override { return real_->GetDisplayMode(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS * a0) override { return real_->GetCreationParameters(a0); }
    HRESULT STDMETHODCALLTYPE SetCursorProperties(UINT a0, UINT a1, IDirect3DSurface9* a2) override { return real_->SetCursorProperties(a0, a1, a2); }
    void STDMETHODCALLTYPE SetCursorPosition(int a0, int a1, DWORD a2) override { return real_->SetCursorPosition(a0, a1, a2); }
    BOOL STDMETHODCALLTYPE ShowCursor(BOOL a0) override { return real_->ShowCursor(a0); }
    HRESULT STDMETHODCALLTYPE CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS* a0, IDirect3DSwapChain9** a1) override { return real_->CreateAdditionalSwapChain(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetSwapChain(UINT a0, IDirect3DSwapChain9** a1) override { return real_->GetSwapChain(a0, a1); }
    UINT STDMETHODCALLTYPE GetNumberOfSwapChains() override { return real_->GetNumberOfSwapChains(); }
    HRESULT STDMETHODCALLTYPE Reset(D3DPRESENT_PARAMETERS* a0) override { return real_->Reset(a0); }
    HRESULT STDMETHODCALLTYPE Present(CONST RECT* a0, CONST RECT* a1, HWND a2, CONST RGNDATA* a3) override { return real_->Present(a0, a1, a2, a3); }
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT a0, UINT a1, D3DBACKBUFFER_TYPE a2, IDirect3DSurface9** a3) override { return real_->GetBackBuffer(a0, a1, a2, a3); }
    HRESULT STDMETHODCALLTYPE GetRasterStatus(UINT a0, D3DRASTER_STATUS* a1) override { return real_->GetRasterStatus(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetDialogBoxMode(BOOL a0) override { return real_->SetDialogBoxMode(a0); }
    void STDMETHODCALLTYPE SetGammaRamp(UINT a0, DWORD a1, CONST D3DGAMMARAMP* a2) override { return real_->SetGammaRamp(a0, a1, a2); }
    void STDMETHODCALLTYPE GetGammaRamp(UINT a0, D3DGAMMARAMP* a1) override { return real_->GetGammaRamp(a0, a1); }
    HRESULT STDMETHODCALLTYPE CreateTexture(UINT a0, UINT a1, UINT a2, DWORD a3, D3DFORMAT a4, D3DPOOL a5, IDirect3DTexture9** a6, HANDLE* a7) override { return real_->CreateTexture(a0, a1, a2, a3, a4, a5, a6, a7); }
    HRESULT STDMETHODCALLTYPE CreateVolumeTexture(UINT a0, UINT a1, UINT a2, UINT a3, DWORD a4, D3DFORMAT a5, D3DPOOL a6, IDirect3DVolumeTexture9** a7, HANDLE* a8) override { return real_->CreateVolumeTexture(a0, a1, a2, a3, a4, a5, a6, a7, a8); }
    HRESULT STDMETHODCALLTYPE CreateCubeTexture(UINT a0, UINT a1, DWORD a2, D3DFORMAT a3, D3DPOOL a4, IDirect3DCubeTexture9** a5, HANDLE* a6) override { return real_->CreateCubeTexture(a0, a1, a2, a3, a4, a5, a6); }
    HRESULT STDMETHODCALLTYPE CreateVertexBuffer(UINT a0, DWORD a1, DWORD a2, D3DPOOL a3, IDirect3DVertexBuffer9** a4, HANDLE* a5) override { return real_->CreateVertexBuffer(a0, a1, a2, a3, a4, a5); }
    HRESULT STDMETHODCALLTYPE CreateIndexBuffer(UINT a0, DWORD a1, D3DFORMAT a2, D3DPOOL a3, IDirect3DIndexBuffer9** a4, HANDLE* a5) override { return real_->CreateIndexBuffer(a0, a1, a2, a3, a4, a5); }
    HRESULT STDMETHODCALLTYPE CreateRenderTarget(UINT a0, UINT a1, D3DFORMAT a2, D3DMULTISAMPLE_TYPE a3, DWORD a4, BOOL a5, IDirect3DSurface9** a6, HANDLE* a7) override { return real_->CreateRenderTarget(a0, a1, a2, a3, a4, a5, a6, a7); }
    HRESULT STDMETHODCALLTYPE CreateDepthStencilSurface(UINT a0, UINT a1, D3DFORMAT a2, D3DMULTISAMPLE_TYPE a3, DWORD a4, BOOL a5, IDirect3DSurface9** a6, HANDLE* a7) override { return real_->CreateDepthStencilSurface(a0, a1, a2, a3, a4, a5, a6, a7); }
    HRESULT STDMETHODCALLTYPE UpdateSurface(IDirect3DSurface9* a0, CONST RECT* a1, IDirect3DSurface9* a2, CONST POINT* a3) override { return real_->UpdateSurface(a0, a1, a2, a3); }
    HRESULT STDMETHODCALLTYPE UpdateTexture(IDirect3DBaseTexture9* a0, IDirect3DBaseTexture9* a1) override { return real_->UpdateTexture(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetRenderTargetData(IDirect3DSurface9* a0, IDirect3DSurface9* a1) override { return real_->GetRenderTargetData(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetFrontBufferData(UINT a0, IDirect3DSurface9* a1) override { return real_->GetFrontBufferData(a0, a1); }
    HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DSurface9* a0, CONST RECT* a1, IDirect3DSurface9* a2, CONST RECT* a3, D3DTEXTUREFILTERTYPE a4) override { return real_->StretchRect(a0, a1, a2, a3, a4); }
    HRESULT STDMETHODCALLTYPE ColorFill(IDirect3DSurface9* a0, CONST RECT* a1, D3DCOLOR a2) override { return real_->ColorFill(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE CreateOffscreenPlainSurface(UINT a0, UINT a1, D3DFORMAT a2, D3DPOOL a3, IDirect3DSurface9** a4, HANDLE* a5) override { return real_->CreateOffscreenPlainSurface(a0, a1, a2, a3, a4, a5); }
    HRESULT STDMETHODCALLTYPE SetRenderTarget(DWORD a0, IDirect3DSurface9* a1) override { return real_->SetRenderTarget(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetRenderTarget(DWORD a0, IDirect3DSurface9** a1) override { return real_->GetRenderTarget(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DSurface9* a0) override { return real_->SetDepthStencilSurface(a0); }
    HRESULT STDMETHODCALLTYPE GetDepthStencilSurface(IDirect3DSurface9** a0) override { return real_->GetDepthStencilSurface(a0); }
    HRESULT STDMETHODCALLTYPE BeginScene() override { return real_->BeginScene(); }
    HRESULT STDMETHODCALLTYPE EndScene() override { return real_->EndScene(); }
    HRESULT STDMETHODCALLTYPE Clear(DWORD a0, CONST D3DRECT* a1, DWORD a2, D3DCOLOR a3, float a4, DWORD a5) override { return real_->Clear(a0, a1, a2, a3, a4, a5); }
    HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE a0, CONST D3DMATRIX* a1) override { return real_->SetTransform(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetTransform(D3DTRANSFORMSTATETYPE a0, D3DMATRIX* a1) override { return real_->GetTransform(a0, a1); }
    HRESULT STDMETHODCALLTYPE MultiplyTransform(D3DTRANSFORMSTATETYPE a0, CONST D3DMATRIX* a1) override { return real_->MultiplyTransform(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetViewport(CONST D3DVIEWPORT9* a0) override { return real_->SetViewport(a0); }
    HRESULT STDMETHODCALLTYPE GetViewport(D3DVIEWPORT9* a0) override { return real_->GetViewport(a0); }
    HRESULT STDMETHODCALLTYPE SetMaterial(CONST D3DMATERIAL9* a0) override { return real_->SetMaterial(a0); }
    HRESULT STDMETHODCALLTYPE GetMaterial(D3DMATERIAL9* a0) override { return real_->GetMaterial(a0); }
    HRESULT STDMETHODCALLTYPE SetLight(DWORD a0, CONST D3DLIGHT9* a1) override { return real_->SetLight(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetLight(DWORD a0, D3DLIGHT9* a1) override { return real_->GetLight(a0, a1); }
    HRESULT STDMETHODCALLTYPE LightEnable(DWORD a0, BOOL a1) override { return real_->LightEnable(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetLightEnable(DWORD a0, BOOL* a1) override { return real_->GetLightEnable(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetClipPlane(DWORD a0, CONST float* a1) override { return real_->SetClipPlane(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetClipPlane(DWORD a0, float* a1) override { return real_->GetClipPlane(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE a0, DWORD a1) override { return real_->SetRenderState(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetRenderState(D3DRENDERSTATETYPE a0, DWORD* a1) override { return real_->GetRenderState(a0, a1); }
    HRESULT STDMETHODCALLTYPE CreateStateBlock(D3DSTATEBLOCKTYPE a0, IDirect3DStateBlock9** a1) override { return real_->CreateStateBlock(a0, a1); }
    HRESULT STDMETHODCALLTYPE BeginStateBlock() override { return real_->BeginStateBlock(); }
    HRESULT STDMETHODCALLTYPE EndStateBlock(IDirect3DStateBlock9** a0) override {
        state_={};
        return real_->EndStateBlock(a0);
    }
    HRESULT STDMETHODCALLTYPE SetClipStatus(CONST D3DCLIPSTATUS9* a0) override { return real_->SetClipStatus(a0); }
    HRESULT STDMETHODCALLTYPE GetClipStatus(D3DCLIPSTATUS9* a0) override { return real_->GetClipStatus(a0); }
    HRESULT STDMETHODCALLTYPE GetTexture(DWORD a0, IDirect3DBaseTexture9** a1) override { return real_->GetTexture(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetTexture(DWORD a0, IDirect3DBaseTexture9* a1) override {
        const HRESULT result=real_->SetTexture(a0, a1);
        if(SUCCEEDED(result)){if(!a0) {state_.tex=a1;state_.hasTexture=true;}}
        return result;
    }
    HRESULT STDMETHODCALLTYPE GetTextureStageState(DWORD a0, D3DTEXTURESTAGESTATETYPE a1, DWORD* a2) override { return real_->GetTextureStageState(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD a0, D3DTEXTURESTAGESTATETYPE a1, DWORD a2) override { return real_->SetTextureStageState(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetSamplerState(DWORD a0, D3DSAMPLERSTATETYPE a1, DWORD* a2) override { return real_->GetSamplerState(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetSamplerState(DWORD a0, D3DSAMPLERSTATETYPE a1, DWORD a2) override { return real_->SetSamplerState(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE ValidateDevice(DWORD* a0) override { return real_->ValidateDevice(a0); }
    HRESULT STDMETHODCALLTYPE SetPaletteEntries(UINT a0, CONST PALETTEENTRY* a1) override { return real_->SetPaletteEntries(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetPaletteEntries(UINT a0, PALETTEENTRY* a1) override { return real_->GetPaletteEntries(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetCurrentTexturePalette(UINT a0) override { return real_->SetCurrentTexturePalette(a0); }
    HRESULT STDMETHODCALLTYPE GetCurrentTexturePalette(UINT * a0) override { return real_->GetCurrentTexturePalette(a0); }
    HRESULT STDMETHODCALLTYPE SetScissorRect(CONST RECT* a0) override { return real_->SetScissorRect(a0); }
    HRESULT STDMETHODCALLTYPE GetScissorRect(RECT* a0) override { return real_->GetScissorRect(a0); }
    HRESULT STDMETHODCALLTYPE SetSoftwareVertexProcessing(BOOL a0) override { return real_->SetSoftwareVertexProcessing(a0); }
    BOOL STDMETHODCALLTYPE GetSoftwareVertexProcessing() override { return real_->GetSoftwareVertexProcessing(); }
    HRESULT STDMETHODCALLTYPE SetNPatchMode(float a0) override { return real_->SetNPatchMode(a0); }
    float STDMETHODCALLTYPE GetNPatchMode() override { return real_->GetNPatchMode(); }
    HRESULT STDMETHODCALLTYPE DrawPrimitive(D3DPRIMITIVETYPE a0, UINT a1, UINT a2) override { return Submit(DrawCall::Make(a0, a1, a2)); }
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(D3DPRIMITIVETYPE a0, INT a1, UINT a2, UINT a3, UINT a4, UINT a5) override { return Submit(DrawCall::Make(a0, a1, a2, a3, a4, a5)); }
    HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(D3DPRIMITIVETYPE a0, UINT a1, CONST void* a2, UINT a3) override { return Submit(DrawCall::Make(a0, a1, a2, a3)); }
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE a0, UINT a1, UINT a2, UINT a3, CONST void* a4, D3DFORMAT a5, CONST void* a6, UINT a7) override { return Submit(DrawCall::Make(a0, a1, a2, a3, a4, a5, a6, a7)); }
    HRESULT STDMETHODCALLTYPE ProcessVertices(UINT a0, UINT a1, UINT a2, IDirect3DVertexBuffer9* a3, IDirect3DVertexDeclaration9* a4, DWORD a5) override { return real_->ProcessVertices(a0, a1, a2, a3, a4, a5); }
    HRESULT STDMETHODCALLTYPE CreateVertexDeclaration(CONST D3DVERTEXELEMENT9* a0, IDirect3DVertexDeclaration9** a1) override { return real_->CreateVertexDeclaration(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetVertexDeclaration(IDirect3DVertexDeclaration9* a0) override {
        const HRESULT result=real_->SetVertexDeclaration(a0);
        if(SUCCEEDED(result)){state_.decl=a0;}
        return result;
    }
    HRESULT STDMETHODCALLTYPE GetVertexDeclaration(IDirect3DVertexDeclaration9** a0) override { return real_->GetVertexDeclaration(a0); }
    HRESULT STDMETHODCALLTYPE SetFVF(DWORD a0) override {
        const HRESULT result=real_->SetFVF(a0);
        if(SUCCEEDED(result)){state_.decl=nullptr;}
        return result;
    }
    HRESULT STDMETHODCALLTYPE GetFVF(DWORD* a0) override { return real_->GetFVF(a0); }
    HRESULT STDMETHODCALLTYPE CreateVertexShader(CONST DWORD* a0, IDirect3DVertexShader9** a1) override { return real_->CreateVertexShader(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DVertexShader9* a0) override {
        const HRESULT result=real_->SetVertexShader(a0);
        if(SUCCEEDED(result)){state_.knownVS=true;state_.vs=a0!=nullptr;}
        return result;
    }
    HRESULT STDMETHODCALLTYPE GetVertexShader(IDirect3DVertexShader9** a0) override { return real_->GetVertexShader(a0); }
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantF(UINT a0, CONST float* a1, UINT a2) override { return real_->SetVertexShaderConstantF(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantF(UINT a0, float* a1, UINT a2) override { return real_->GetVertexShaderConstantF(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantI(UINT a0, CONST int* a1, UINT a2) override { return real_->SetVertexShaderConstantI(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantI(UINT a0, int* a1, UINT a2) override { return real_->GetVertexShaderConstantI(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantB(UINT a0, CONST BOOL* a1, UINT a2) override { return real_->SetVertexShaderConstantB(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantB(UINT a0, BOOL* a1, UINT a2) override { return real_->GetVertexShaderConstantB(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetStreamSource(UINT a0, IDirect3DVertexBuffer9* a1, UINT a2, UINT a3) override {
        const HRESULT result=real_->SetStreamSource(a0, a1, a2, a3);
        if(SUCCEEDED(result)){if(!a0){state_.vb=a1;state_.offset=a2;state_.stride=a3;}}
        return result;
    }
    HRESULT STDMETHODCALLTYPE GetStreamSource(UINT a0, IDirect3DVertexBuffer9** a1, UINT* a2, UINT* a3) override { return real_->GetStreamSource(a0, a1, a2, a3); }
    HRESULT STDMETHODCALLTYPE SetStreamSourceFreq(UINT a0, UINT a1) override { return real_->SetStreamSourceFreq(a0, a1); }
    HRESULT STDMETHODCALLTYPE GetStreamSourceFreq(UINT a0, UINT* a1) override { return real_->GetStreamSourceFreq(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetIndices(IDirect3DIndexBuffer9* a0) override {
        const HRESULT result=real_->SetIndices(a0);
        if(SUCCEEDED(result)){state_.ib=a0;}
        return result;
    }
    HRESULT STDMETHODCALLTYPE GetIndices(IDirect3DIndexBuffer9** a0) override { return real_->GetIndices(a0); }
    HRESULT STDMETHODCALLTYPE CreatePixelShader(CONST DWORD* a0, IDirect3DPixelShader9** a1) override { return real_->CreatePixelShader(a0, a1); }
    HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DPixelShader9* a0) override { return real_->SetPixelShader(a0); }
    HRESULT STDMETHODCALLTYPE GetPixelShader(IDirect3DPixelShader9** a0) override { return real_->GetPixelShader(a0); }
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantF(UINT a0, CONST float* a1, UINT a2) override { return real_->SetPixelShaderConstantF(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantF(UINT a0, float* a1, UINT a2) override { return real_->GetPixelShaderConstantF(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantI(UINT a0, CONST int* a1, UINT a2) override { return real_->SetPixelShaderConstantI(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantI(UINT a0, int* a1, UINT a2) override { return real_->GetPixelShaderConstantI(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantB(UINT a0, CONST BOOL* a1, UINT a2) override { return real_->SetPixelShaderConstantB(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantB(UINT a0, BOOL* a1, UINT a2) override { return real_->GetPixelShaderConstantB(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE DrawRectPatch(UINT a0, CONST float* a1, CONST D3DRECTPATCH_INFO* a2) override { return real_->DrawRectPatch(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE DrawTriPatch(UINT a0, CONST float* a1, CONST D3DTRIPATCH_INFO* a2) override { return real_->DrawTriPatch(a0, a1, a2); }
    HRESULT STDMETHODCALLTYPE DeletePatch(UINT a0) override { return real_->DeletePatch(a0); }
    HRESULT STDMETHODCALLTYPE CreateQuery(D3DQUERYTYPE a0, IDirect3DQuery9** a1) override { return real_->CreateQuery(a0, a1); }
};
}
