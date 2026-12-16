// The editor uses the D tile's RGB as a fixed backdrop. The game's star layer
// and sphere UVs are separate; alpha is not canvas transparency.
struct SkyTile {
    int width=0, height=0;
    std::vector<DWORD> pixels;

    bool load(const std::wstring& path) {
        pixels.clear();
        width=height=0;
        std::unique_ptr<FILE,decltype(&fclose)> file(_wfopen(path.c_str(),L"rb"),fclose);
        DWORD header[32];
        if (!file || fread(header,1,sizeof header,file.get())!=sizeof header ||
            memcmp(header,"DDS ",4) || header[1]!=124 || header[19]!=32 || !(header[20]&4)) return false;
        const int w=(int)header[4],h=(int)header[3];
        if (w<=0 || h<=0 || w>4096 || h>4096 || w%4 || h%4) return false;
        const char* fmt=(const char*)&header[21];
        const bool bc1=!memcmp(fmt,"DXT1",4);
        if (!bc1 && memcmp(fmt,"DXT3",4) && memcmp(fmt,"DXT5",4)) return false;
        const int stride=bc1?8:16;
        std::vector<unsigned char> blocks((w/4)*(h/4)*stride);
        if (fread(blocks.data(),1,blocks.size(),file.get())!=blocks.size()) return false;
        width=w; height=h;
        pixels.resize(w*h);
        // In BC2/3 the eight alpha bytes precede the RGB565 endpoints and indices.
        const auto* block=blocks.data()+stride-8;
        for (int y=0;y<h;y+=4) for (int x=0;x<w;x+=4) {
            WORD a,b;
            DWORD indices;
            memcpy(&a,block,2); memcpy(&b,block+2,2); memcpy(&indices,block+4,4);
            DWORD palette[4]={};
            for (int channel=0;channel<3;channel++) {
                int shift=channel==2?11:channel*5, mask=channel==1?63:31;
                int u=(((a>>shift)&mask)*255+mask/2)/mask;
                int v=(((b>>shift)&mask)*255+mask/2)/mask;
                bool three=bc1 && a<=b;
                int colors[]={u,v,three?(u+v)/2:(2*u+v)/3,three?0:(u+2*v)/3};
                for (int k=0;k<4;k++) palette[k]|=(DWORD)colors[k]<<(8*channel);
            }
            for (int j=0;j<4;j++) for (int i=0;i<4;i++,indices>>=2)
                pixels[(y+j)*w+x+i]=palette[indices&3];
            if (x+4<w || y+4<h) block+=stride;
        }
        return true;
    }
};

static int skyNumber(App* a) {
    if (!a->doc || !a->curSys) return 0;
    auto* entities=a->curSys->sub("Entities");
    if (!entities) return 0;
    int first=0;
    for (auto* e:entities->secs) {
        auto base=lower(e->val("Base"));
        if (base.rfind("background",0)!=0) continue;
        int n;
        if (!intValue(base.substr(10),1,13,n)) continue;
        if (a->sel==e) return n;
        if (!first) first=n;
    }
    return first;
}

static std::wstring skyFile(int n) {
    wchar_t path[64];
    swprintf(path,ARRAYSIZE(path),L"\\GFX\\SpaceEntity\\Backgrnd_%02d\\d.dds",n);
    return std::wstring(kGameDir)+path;
}

// Retain only the current decoded tile and one canvas-sized copy. Panning,
// zooming and dragging need only a blit. Cache missing files as well.
struct SkyUnderlay {
    SkyTile tile;
    std::wstring path;
    HBITMAP scaled=nullptr;
    int width=0,height=0;
    ~SkyUnderlay() { if (scaled) DeleteObject(scaled); }
    bool draw(HDC dc,int w,int h,int n) {
        if (!n || w<=0 || h<=0) return false;
        auto file=skyFile(n);
        if (file!=path) {
            path=file;
            if (scaled) {DeleteObject(scaled); scaled=nullptr;}
            if (!tile.load(path)) return false;
            // Double the previous 75% preview brightness, clamping each channel.
            auto brighten=[](unsigned c) { return std::min(255u,2*(c-c/4)); };
            for (auto& pixel:tile.pixels)
                pixel=RGB(brighten(GetRValue(pixel)),brighten(GetGValue(pixel)),brighten(GetBValue(pixel)));
        }
        if (tile.pixels.empty()) return false;
        if (scaled && (width!=w || height!=h)) {DeleteObject(scaled); scaled=nullptr;}
        HDC src=CreateCompatibleDC(dc);
        if (!src) return false;
        bool resize=!scaled;
        if (resize) scaled=CreateCompatibleBitmap(dc,w,h);
        if (!scaled) {DeleteDC(src); return false;}
        HGDIOBJ old=SelectObject(src,scaled);
        bool ok=true;
        if (resize) {
            width=w; height=h;
            BITMAPINFO bi{};
            bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth=tile.width; bi.bmiHeader.biHeight=-tile.height;
            bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32;
            // Cover the client rectangle without distorting a square texture.
            double factor=std::min((double)tile.width/w,(double)tile.height/h);
            int sw=std::max(1,(int)std::round(w*factor)),sh=std::max(1,(int)std::round(h*factor));
            SetStretchBltMode(src,HALFTONE); SetBrushOrgEx(src,0,0,nullptr);
            ok=StretchDIBits(src,0,0,w,h,(tile.width-sw)/2,(tile.height-sh)/2,sw,sh,
                tile.pixels.data(),&bi,DIB_RGB_COLORS,SRCCOPY)>0;
        }
        if (ok) ok=BitBlt(dc,0,0,w,h,src,0,0,SRCCOPY)!=FALSE;
        SelectObject(src,old); DeleteDC(src);
        if (!ok) {DeleteObject(scaled); scaled=nullptr;}
        return ok;
    }
};
