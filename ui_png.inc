/* Same-stem PNGs in GFX\Interface and GFX\Textures. Keep the native extension
   and supply a seekable, delete-on-close stream in the requested format. */
#include <stdio.h>

static HANDLE ui_temp_file(void) {
    static volatile LONG serial;
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    DWORD len = GetTempPathW(MAX_PATH, dir);
    if (!len || len + 32 >= MAX_PATH) return INVALID_HANDLE_VALUE;
    swprintf(path, MAX_PATH, L"%lshgui-%08lx-%08lx.tmp", dir, GetCurrentProcessId(),
             (DWORD)InterlockedIncrement(&serial));
    return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
}

static int ui_write(HANDLE file, const void *bytes, DWORD size) {
    DWORD actual;
    return WriteFile(file, bytes, size, &actual, NULL) && actual == size;
}

/* Extend visible colors into zero-alpha neighbors for straight-alpha edges. */
static DWORD ui_box(const DWORD *pixels,UINT stride,UINT w,UINT h) {
    unsigned a=0,r=0,g=0,b=0;
    for (UINT y=0;y<h;y++) for (UINT x=0;x<w;x++) {
        DWORD c=pixels[y*stride+x], weight=c>>24;
        a+=weight;
        r+=((c>>16)&255)*weight;
        g+=((c>>8)&255)*weight;
        b+=(c&255)*weight;
    }
    if (!a) return 0;
    return (((r+a/2)/a)<<16) | (((g+a/2)/a)<<8) | ((b+a/2)/a);
}

/* Sample the same grid before upload and at first draw. */
static DWORD panel_tags[3];
static DWORD panel_hash(const BYTE *pixels,UINT pitch,UINT side) {
    DWORD hash=2166136261u ^ side;
    UINT step=max(1u,side/32);
    for (UINT y=0;y<side;y+=step) for (UINT x=0;x<side;x+=step)
        hash=(hash^((const DWORD*)(pixels+y*pitch))[x])*16777619u;
    return hash ? hash : 1;
}

int ui_panel_match(const BYTE *pixels,UINT pitch,UINT side) {
    DWORD hash=panel_hash(pixels,pitch,side);
    for (unsigned i=0;i<ARRAYSIZE(panel_tags);i++) if (panel_tags[i]==hash) return i+1;
    return 0;
}

static int ui_write_panel(HANDLE file,const BitmapData *data,const WCHAR *path) {
    UINT w=data->Width,h=data->Height;
    const WCHAR *leaf=wcsrchr(path,L'\\');
    DWORD *pixels=HeapAlloc(GetProcessHeap(),0,w*h*sizeof(DWORD));
    if (!pixels) return 0;
    for (UINT y=0;y<h;y++) memcpy(pixels+y*w,(BYTE*)data->Scan0+(INT)y*data->Stride,w*4);
    for (UINT y=0;y<h;y++) for (UINT x=0;x<w;x++) {
        if (pixels[y*w+x]>>24) continue;
        UINT left=x ? x-1 : 0, top=y ? y-1 : 0;
        pixels[y*w+x]=ui_box(pixels+top*w+left,w,min(w,x+2)-left,min(h,y+2)-top);
    }
    int ok=ui_write(file,pixels,w*h*4);
    if (ok && leaf && w==h && !_wcsnicmp(leaf+1,L"Ship_0",6) &&
        leaf[7]>=L'1' && leaf[7]<=L'3' && !_wcsicmp(leaf+8,L".png"))
        panel_tags[leaf[7]-L'1']=panel_hash((BYTE*)pixels,w*4,w);
    HeapFree(GetProcessHeap(),0,pixels);
    return ok;
}

static int ui_write_texture(HANDLE file, const BitmapData *data, int dds, const WCHAR *panel) {
    UINT w = data->Width, h = data->Height;
    if (dds) {
        /* One full-resolution A8R8G8B8 level for every UI override. */
        DWORD header[32] = {0x20534444,124,0x100f,h,w,w*4,0,1,
            [19]=32,0x41,0,32,0xff0000,0xff00,0xff,0xff000000,0x1000};
        if (!ui_write(file, header, sizeof(header))) return 0;
        if (panel && min(w,h)>=8) return ui_write_panel(file,data,panel) &&
                                         SetFilePointer(file,0,NULL,FILE_BEGIN)==0;
    } else {
        BYTE header[18] = {[2]=2,[12]=w,w>>8,h,h>>8,32,8};
        if (!ui_write(file, header, sizeof(header))) return 0;
    }
    /* Both formats use BGRA byte order. Stock TGAs are bottom-up. */
    for (INT y=0; y<(INT)h; ++y) {
        INT row = dds ? y : (INT)h-1-y;
        if (!ui_write(file, (BYTE*)data->Scan0 + row*data->Stride, w*4)) return 0;
    }
    return SetFilePointer(file, 0, NULL, FILE_BEGIN) == 0;
}

/* BMOD names the source artwork (often .tga even for a DDS request).
   Match by local stem and follow TEXT index -> MATE texture source 1.
   These stock materials use ONE/INVSRCALPHA; other or mixed bindings
   keep the previous DDS behavior. See research/menu_glow.py for layout. */
enum { UI_PREMULT = 1, UI_OTHER = 2, UI_PANEL = 4 };

static DWORD ui_word(const BYTE *p) {
    DWORD value;
    memcpy(&value,p,sizeof(value));
    return value;
}

static int ui_model_blend(const BYTE *data, DWORD size, const char *stem) {
    if (size < 16 || memcmp(data,"OMOD",4)) return 0;
    size_t len = strlen(stem);
    DWORD index = 0;
    int found = 0, modes = 0;
    for (DWORD pos=0; pos<=size-16; ++pos) {
        const BYTE *chunk = data+pos;
        if (*chunk!='T' && *chunk!='M') continue;
        int texture = !memcmp(chunk,"TEXT",4);
        if (!texture && memcmp(chunk,"MATE",4)) continue;
        DWORD bytes = ui_word(chunk+4), chars = ui_word(chunk+12);
        if (bytes<16 || bytes>size-pos || !chars || chars>bytes-16) continue;
        const char *name = (const char*)chunk+16;
        if (texture) {
            if (chars==len+4 && name[len]=='.' && !_strnicmp(name,stem,len)) {
                index = ui_word(chunk+8);
                found = 1;
            }
        } else if (found && bytes-16-chars>=4) {
            const BYTE *entries = chunk+16+chars;
            DWORD count = ui_word(entries);
            if (count > (bytes-20-chars)/20) return UI_OTHER;
            for (DWORD i=0; i<count; ++i) {
                const BYTE *entry = entries+4+i*20;
                if (ui_word(entry)!=index || ui_word(entry+16)!=1) continue;
                static const char *const premult[]={"hologram.mat","hologram4.mat","alphalevelnolight.mat"};
                int mode = UI_OTHER;
                if (chars==sizeof("AGrad_NL.mat")-1 && !_strnicmp(name,"AGrad_NL.mat",chars)) mode=UI_PANEL;
                for (unsigned k=0; k<ARRAYSIZE(premult); ++k)
                    if (chars==strlen(premult[k]) && !_strnicmp(name,premult[k],chars)) mode=UI_PREMULT;
                modes |= mode;
            }
        }
        pos += bytes-1;
    }
    return modes;
}

/* Usually the model is beside the override. The shared Back atlas is
   bound by ScreenSelect's model in a different directory. */
static int ui_texture_blend(const WCHAR *png, size_t root) {
    const WCHAR *leaf = wcsrchr(png,L'\\');
    if (!leaf) return 0;
    WCHAR path[MAX_PATH];
    char stem[MAX_PATH];
    if (!WideCharToMultiByte(CP_ACP,0,leaf+1,-1,stem,MAX_PATH,NULL,NULL)) return 0;
    char *ext = strrchr(stem,'.');
    if (!ext) return 0;
    *ext=0;
    int back = !_wcsicmp(png+root,L"GFX\\Textures\\back.png");
    const WCHAR *pattern = back ? L"GFX\\Interface\\ScreenSelect\\back.BMOD" : L"*.bmod";
    size_t prefix = back ? root : (size_t)(leaf+1-png);
    if (prefix+wcslen(pattern)>=MAX_PATH) return 0;
    wmemcpy(path,png,prefix);
    wcscpy(path+prefix,pattern);
    size_t base = wcsrchr(path,L'\\')+1-path;
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(path,&entry);
    if (search==INVALID_HANDLE_VALUE) return 0;
    int modes=0;
    do {
        if (entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        DWORD n=entry.nFileSizeLow;
        if (entry.nFileSizeHigh || n<16 || n>2*1024*1024 || base+wcslen(entry.cFileName)>=MAX_PATH) continue;
        wcscpy(path+base,entry.cFileName);
        HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if (file==INVALID_HANDLE_VALUE) continue;
        BYTE *data=HeapAlloc(GetProcessHeap(),0,n);
        DWORD got;
        if (data && ReadFile(file,data,n,&got,NULL) && got==n) modes |= ui_model_blend(data,n,stem);
        if (data) HeapFree(GetProcessHeap(),0,data);
        CloseHandle(file);
        if (modes & UI_OTHER) break;
    } while (FindNextFileW(search,&entry));
    FindClose(search);
    return modes;
}

static HANDLE ui_decode_png(const WCHAR *path, int dds, int blend) {
    GdiplusStartupInput input = {.GdiplusVersion=1,.SuppressExternalCodecs=TRUE};
    ULONG_PTR token;
    HANDLE file = INVALID_HANDLE_VALUE;
    GpBitmap *bmp = NULL;
    UINT w=0,h=0;
    GUID format;
    if (GdiplusStartup(&token, &input, NULL) != Ok) return file;
    if (GdipCreateBitmapFromFile(path, &bmp) == Ok &&
        GdipGetImageRawFormat((GpImage*)bmp, &format) == Ok &&
        IsEqualGUID(&format, &ImageFormatPNG) &&
        GdipGetImageWidth((GpImage*)bmp,&w) == Ok && GdipGetImageHeight((GpImage*)bmp,&h) == Ok &&
        w && h && w<=4096 && h<=4096 && w*h<=8*1024*1024 &&
        (!dds || (!(w & (w-1)) && !(h & (h-1))))) {
        GpRect bounds={0,0,w,h};
        BitmapData data={0};
        PixelFormat pixels = blend==UI_PREMULT ? PixelFormat32bppPARGB : PixelFormat32bppARGB;
        if (GdipBitmapLockBits(bmp,&bounds,ImageLockModeRead,pixels,&data)==Ok) {
            file = ui_temp_file();
            if (file != INVALID_HANDLE_VALUE && !ui_write_texture(file, &data, dds, blend==UI_PANEL ? path : NULL)) {
                CloseHandle(file);
                file = INVALID_HANDLE_VALUE;
            }
            GdipBitmapUnlockBits(bmp,&data);
        }
    }
    if (bmp) GdipDisposeImage((GpImage*)bmp);
    GdiplusShutdown(token);
    return file;
}

HANDLE ui_png_override(const char *name, void (*log)(const char *)) {
    const char *ext = strrchr(name,'.');
    if (!ext) return INVALID_HANDLE_VALUE;
    int dds = !_stricmp(ext,".dds");
    if (!dds && _stricmp(ext,".tga")) return INVALID_HANDLE_VALUE;
    WCHAR root[MAX_PATH], relative[MAX_PATH], path[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL,root,MAX_PATH);
    if (!len || len>=MAX_PATH) return INVALID_HANDLE_VALUE;
    WCHAR *leaf = wcsrchr(root,L'\\');
    if (!leaf || !MultiByteToWideChar(CP_ACP,0,name,-1,relative,MAX_PATH)) return INVALID_HANDLE_VALUE;
    len = GetFullPathNameW(relative,MAX_PATH,path,NULL);
    size_t base = leaf+1-root;
    if (len>=MAX_PATH || len<=base || _wcsnicmp(root,path,base)) return INVALID_HANDLE_VALUE;
    static const WCHAR ui_dir[]=L"GFX\\Interface\\", texture_dir[]=L"GFX\\Textures\\";
    const WCHAR *asset=path+base;
    int textures=!_wcsnicmp(asset,texture_dir,ARRAYSIZE(texture_dir)-1);
    if (!textures && _wcsnicmp(asset,ui_dir,ARRAYSIZE(ui_dir)-1)) return INVALID_HANDLE_VALUE;
    const WCHAR *file_name=wcsrchr(asset,L'\\')+1;
    if (path+len-file_name<5) return INVALID_HANDLE_VALUE;
    wcscpy(path+len-4,L".png");
    if (GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES) return INVALID_HANDLE_VALUE;
    /* Only interface TGAs assume image.mat. Unbound world textures keep
       straight alpha and must never register as starmap ship panels. */
    int blend = (dds || textures) ? ui_texture_blend(path,base) : UI_PREMULT;
    if (textures && blend==UI_PANEL) blend=UI_OTHER;
    HANDLE file = ui_decode_png(path,dds,blend);
    if (log && file==INVALID_HANDLE_VALUE) {
        char msg[MAX_PATH+64];
        snprintf(msg,sizeof(msg),"UI PNG: override failed, using original %s\n",name);
        log(msg);
    }
    return file;
}
