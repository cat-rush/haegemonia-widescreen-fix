/* On-demand capture at Present, after the game has drawn the HUD. */
#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <gdiplus.h>
#include <wchar.h>
#include "postfx.h"
#include "ui_png.inc"

static HRESULT save_jpeg(UINT width,UINT height,INT pitch,BYTE *pixels,SYSTEMTIME t,WCHAR *filename) {
    static const CLSID jpeg={0x557cf401,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    ULONG quality=95;
    EncoderParameters options={.Count=1};
    options.Parameter[0]=(EncoderParameter){
        {0x1d5be4b5,0xfa4a,0x452d,{0x9c,0xdd,0x5d,0xb3,0x51,0x05,0xe7,0xeb}},
        1,EncoderParameterValueTypeLong,&quality};
    WCHAR dir[MAX_PATH],temp[MAX_PATH];
    DWORD len=GetModuleFileNameW(NULL,dir,MAX_PATH);
    if (!len || len>=MAX_PATH) return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
    WCHAR *leaf=wcsrchr(dir,L'\\');
    if (!leaf || leaf-dir+64>=MAX_PATH) return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
    wcscpy(leaf+1,L"Screenshots");
    if (!CreateDirectoryW(dir,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return HRESULT_FROM_WIN32(GetLastError());
    if (!GetTempFileNameW(dir,L"hgs",0,temp)) return HRESULT_FROM_WIN32(GetLastError());
    GdiplusStartupInput input={.GdiplusVersion=1,.SuppressExternalCodecs=TRUE};
    ULONG_PTR token;
    HRESULT hr=E_FAIL;
    if (GdiplusStartup(&token,&input,NULL)==Ok) {
        GpBitmap *bmp=NULL;
        if (GdipCreateBitmapFromScan0(width,height,pitch,PixelFormat32bppRGB,pixels,&bmp)==Ok) {
            if (GdipSaveImageToFile((GpImage*)bmp,temp,&jpeg,&options)==Ok) hr=S_OK;
            GdipDisposeImage((GpImage*)bmp);
        }
        GdiplusShutdown(token);
    }
    /* Publish only complete JPEGs. Never replace a previous capture. */
    if (SUCCEEDED(hr)) for (unsigned i=0;i<100;i++) {
        swprintf(filename,MAX_PATH,L"%ls\\HG_%04u%02u%02u_%02u%02u%02u_%03u_%02u.jpg",dir,
                 t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,i);
        if (MoveFileW(temp,filename)) return S_OK;
        DWORD error=GetLastError();
        hr=HRESULT_FROM_WIN32(error);
        if (error!=ERROR_FILE_EXISTS && error!=ERROR_ALREADY_EXISTS) break;
    }
    DeleteFileW(temp);
    return hr;
}

/* Two packed frames at most (64 MiB total in this 32-bit process). Jobs
   own CPU pixels only. Never call D3D or wait for a worker from DllMain. */
typedef struct {
    HMODULE module;
    SYSTEMTIME time;
    UINT width,height;
    ScreenshotDone done;
    BYTE pixels[];
} ScreenshotJob;
static volatile LONG pending_shots;

static DWORD WINAPI encode_shot(void *context) {
    ScreenshotJob *job=context;
    HMODULE module=job->module;
    WCHAR name[MAX_PATH]={0};
    HRESULT hr=save_jpeg(job->width,job->height,job->width*4,job->pixels,job->time,name);
    ScreenshotDone done=job->done;
    HeapFree(GetProcessHeap(),0,job);
    done(hr,name);
    InterlockedDecrement(&pending_shots);
    FreeLibraryAndExitThread(module,0);
}

static ScreenshotJob *snapshot_pixels(UINT width,UINT height,D3DLOCKED_RECT pixels,SYSTEMTIME time,ScreenshotDone done) {
    if (!width || !height || width>8192 || height>8192 || width*height>8*1024*1024 ||
        pixels.Pitch<(INT)(width*4)) return NULL;
    if (InterlockedIncrement(&pending_shots)>2) {
        InterlockedDecrement(&pending_shots);
        return NULL;
    }
    ScreenshotJob *job=HeapAlloc(GetProcessHeap(),0,sizeof(*job)+width*height*4);
    if (!job || !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,(LPCSTR)encode_shot,&job->module)) {
        if (job) HeapFree(GetProcessHeap(),0,job);
        InterlockedDecrement(&pending_shots);
        return NULL;
    }
    job->time=time; job->width=width; job->height=height; job->done=done;
    for (UINT y=0;y<height;y++)
        memcpy(job->pixels+y*width*4,(BYTE*)pixels.pBits+y*pixels.Pitch,width*4);
    return job;
}

/* A successful return accepts the capture; done reports the actual write.
   On queue pressure use the original synchronous path instead of dropping it. */
HRESULT fx9_screenshot(IUnknown *wrapper,ScreenshotDone notify) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DSurface9 *back=NULL,*resolved=NULL,*copy=NULL;
    D3DSURFACE_DESC desc;
    D3DLOCKED_RECT pixels;
    ScreenshotJob *job=NULL;
    SYSTEMTIME time;
    WCHAR name[MAX_PATH]={0};
    if (!notify) return E_INVALIDARG;
    GetLocalTime(&time);
    HRESULT hr;
#define SHOT(call) do { hr=(call); if (FAILED(hr)) goto done; } while (0)
    SHOT(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    SHOT(IDirect3DDevice9_GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    SHOT(IDirect3DSurface9_GetDesc(back,&desc));
    if (desc.Format!=D3DFMT_X8R8G8B8 && desc.Format!=D3DFMT_A8R8G8B8) { hr=D3DERR_NOTAVAILABLE; goto done; }
    if (desc.MultiSampleType!=D3DMULTISAMPLE_NONE) {
        SHOT(IDirect3DDevice9_CreateRenderTarget(d,desc.Width,desc.Height,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&resolved,NULL));
        SHOT(IDirect3DDevice9_StretchRect(d,back,NULL,resolved,NULL,D3DTEXF_NONE));
    }
    SHOT(IDirect3DDevice9_CreateOffscreenPlainSurface(d,desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&copy,NULL));
    SHOT(IDirect3DDevice9_GetRenderTargetData(d,resolved ? resolved : back,copy));
    SHOT(IDirect3DSurface9_LockRect(copy,&pixels,NULL,D3DLOCK_READONLY));
    job=snapshot_pixels(desc.Width,desc.Height,pixels,time,notify);
    if (!job) hr=save_jpeg(desc.Width,desc.Height,pixels.Pitch,pixels.pBits,time,name);
    IDirect3DSurface9_UnlockRect(copy);
done:
    if (copy) IDirect3DSurface9_Release(copy);
    if (resolved) IDirect3DSurface9_Release(resolved);
    if (back) IDirect3DSurface9_Release(back);
    if (d) IDirect3DDevice9_Release(d);
    if (job) {
        HANDLE thread=CreateThread(NULL,0,encode_shot,job,0,NULL);
        if (thread) { CloseHandle(thread); return S_OK; }
        hr=save_jpeg(job->width,job->height,job->width*4,job->pixels,time,name);
        FreeLibrary(job->module);
        HeapFree(GetProcessHeap(),0,job);
        InterlockedDecrement(&pending_shots);
    }
    if (SUCCEEDED(hr)) notify(hr,name);
    return hr;
#undef SHOT
}
