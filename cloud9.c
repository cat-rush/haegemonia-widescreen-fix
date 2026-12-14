#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d9.h>
#include <string.h>
#include "cloud_shader.h"
#include "cloud.h"

#define DROP(x) do { if (x) { IUnknown_Release((IUnknown *)(x)); (x) = NULL; } } while (0)
#define TRY(call) do { hr = (call); if (FAILED(hr)) { failure = #call; goto done; } } while (0)

/* Pixel shaders survive a D3D9 Reset. Drop the cache on device replacement. */
static IDirect3DPixelShader9 *cloud_ps;
void cloud_reset(void) { DROP(cloud_ps); }

/* Allow two depth steps of rounding at distant planets on this read-only layer. */
static HRESULT planet_overlay_depth(IDirect3DDevice9 *d) {
    const float bias=-2.f/16777216.f;
    DWORD bits;
    memcpy(&bits,&bias,sizeof(bits));
    HRESULT hr=IDirect3DDevice9_SetRenderState(d,D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    if (FAILED(hr)) return hr;
    return IDirect3DDevice9_SetRenderState(d,D3DRS_DEPTHBIAS,bits);
}

HRESULT cloud_begin(IUnknown *wrapper, const float *center, struct CloudState **state) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    const D3DMATRIX identity={.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    HRESULT hr;
    const char *failure=NULL;
    *state=NULL;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    if (!cloud_ps) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_cloudPS,&cloud_ps));
    TRY(IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,&saved));
    TRY(IDirect3DDevice9_SetPixelShader(d,cloud_ps));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,7,center,1));
    TRY(IDirect3DDevice9_SetTextureStageState(d,0,D3DTSS_TEXCOORDINDEX,0));
    TRY(IDirect3DDevice9_SetTextureStageState(d,0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    TRY(IDirect3DDevice9_SetTransform(d,D3DTS_TEXTURE1,&identity));
    TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACEPOSITION));
    TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT3));
    TRY(planet_overlay_depth(d));
    *state=(struct CloudState*)saved;
    saved=NULL;
done:
    (void)failure;
    if (saved) IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    DROP(d);
    return hr;
}

HRESULT cloud_restore(struct CloudState *state) {
    IDirect3DStateBlock9 *saved = (IDirect3DStateBlock9 *)state;
    HRESULT hr = IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    return hr;
}
