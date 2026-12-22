/* Steam LOI H2: identify the draw without depending on which textures the
   loader found. research/ship_maps.py <game> --corvette-keys; omit the four
   tuples shared with cruiser material 3. Sorted by vertex count. */
static int corvette_section(UINT min,UINT vertices,UINT start,UINT triangles) {
    static const WORD keys[][4]={
        {0,18,1614,10},{1,18,7266,8},{0,19,23067,9},{0,21,25617,10},{0,22,1572,14},{0,22,7374,10},
        {0,26,23028,13},{0,30,7218,16},{0,31,7326,16},{0,32,1506,22},{0,36,1428,26},
        {0,36,7272,18},{0,40,7134,28},{0,44,22947,27},{0,44,25539,26},{0,52,1302,42},
        {0,52,7032,34},{0,63,7140,44},{0,64,25419,40},{0,65,22830,39},{0,67,6900,44},
        {0,68,1146,52},{0,72,6984,52},{0,88,936,70},{0,88,6774,70},{0,88,22656,58},
        {0,91,6690,70},{0,96,25242,59},{0,107,22440,72},{0,120,6462,104},{0,129,6366,108},
        {0,144,24969,91},{0,150,5982,128},{0,151,6060,134},{0,158,22104,112},{0,177,5508,158},
        {0,181,5568,164},{0,182,24594,125},{0,206,4920,196},{0,211,4956,204},{0,229,4230,230},
        {0,231,4260,232},{0,247,24075,173},{0,248,3462,256},{0,252,3468,264},{0,264,2622,280},
        {0,264,2628,280},{0,265,21510,198},{0,269,1758,288},{0,271,1758,290},{0,272,882,292},
        {0,274,0,294},{0,346,23277,266},{0,366,20682,276},{0,441,19617,355},{0,447,22170,369},
        {0,516,18312,435},{0,521,20844,442},{0,615,19170,558},{0,616,16608,568},{0,673,14673,645},
        {0,675,17217,651},{0,735,15033,728},{0,737,12489,728},{0,779,12672,787},{0,781,10128,787},
        {0,801,10221,817},{0,805,7659,823},{0,813,7719,834},{0,817,5139,840},{0,823,5169,850},
        {0,824,2586,851},{0,830,2586,861},{0,831,0,862}
    };
    if (min>1 || vertices<18 || vertices>831 || triangles>862 || start>25617) return 0;
    unsigned lo=0,hi=ARRAYSIZE(keys);
    while (lo<hi) {
        unsigned mid=(lo+hi)/2;
        if (keys[mid][1]<vertices) lo=mid+1; else hi=mid;
    }
    for (;lo<ARRAYSIZE(keys) && keys[lo][1]==vertices;lo++)
        if (keys[lo][0]==min && keys[lo][2]==start && keys[lo][3]==triangles) return 1;
    return 0;
}

/* Hash only compressed texel bytes, excluding driver row padding. A failed
   lock is unknown, not evidence that the texture is absent or corrupted. */
static const char *corvette_map(IDirect3DBaseTexture8 *base,const D3DSURFACE_DESC *desc,DWORD *hash) {
    static const DWORD diffuse[]={0x6a602ac7,0x640dcfee,0x4fb9b67f,0x5f25f9d3};
    static const DWORD gloss[]={0xac1adbbd,0x199277c6,0xdb05d7dd,0x0a1c6576};
    if (!base) return "none";
    unsigned mip=0;
    while (mip<ARRAYSIZE(diffuse) && desc->Width!=(512u>>mip)) ++mip;
    if (mip==ARRAYSIZE(diffuse) || desc->Height!=desc->Width || desc->Pool!=D3DPOOL_MANAGED ||
        (desc->Format!=D3DFMT_DXT3 && desc->Format!=D3DFMT_DXT1)) return "unknown";
    IDirect3DTexture8 *t=(IDirect3DTexture8*)base;
    D3DLOCKED_RECT lock;
    if (FAILED(IDirect3DTexture8_LockRect(t,0,&lock,NULL,D3DLOCK_READONLY))) return "unreadable";
    int bytes=desc->Width*(desc->Format==D3DFMT_DXT3 ? 4 : 2);
    DWORD h=2166136261u;
    int valid=lock.pBits && lock.Pitch>=bytes;
    if (valid) for (unsigned y=0;y<desc->Height/4;y++) {
        const BYTE *row=(const BYTE*)lock.pBits+y*lock.Pitch;
        for (int x=0;x<bytes;x++) h=(h^row[x])*16777619u;
    }
    if (FAILED(IDirect3DTexture8_UnlockRect(t,0)) || !valid) return "unreadable";
    *hash=h;
    if (desc->Format==D3DFMT_DXT3 && h==diffuse[mip]) return "diffuse";
    if (desc->Format==D3DFMT_DXT1 && h==gloss[mip]) return "gloss";
    return "different";
}

static int corvette_draw(IDirect3DDevice8 *dev,UINT min,UINT vertices,UINT start,UINT triangles,HRESULT *hr) {
    DWORD fvf=0,lit=0,alpha=1,blend=1,write=0,source=~0u;
    D3DMATERIAL8 mat={0};
    DWORD op[3]={0},uv[3]={0},arg[3]={0};
    IDirect3DBaseTexture8 *tex[3]={0};
    D3DSURFACE_DESC desc[3]={0};
    int ok=SUCCEEDED(IDirect3DDevice8_GetVertexShader(dev,&fvf)) &&
           SUCCEEDED(IDirect3DDevice8_GetMaterial(dev,&mat)) &&
           SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_LIGHTING,&lit)) &&
           SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ALPHATESTENABLE,&alpha)) &&
           SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ALPHABLENDENABLE,&blend)) &&
           SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZWRITEENABLE,&write)) &&
           SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_AMBIENTMATERIALSOURCE,&source));
    for (int i=0;i<3;i++) {
        if (FAILED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_COLOROP,&op[i])) ||
            FAILED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_COLORARG1,&arg[i])) ||
            FAILED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_TEXCOORDINDEX,&uv[i])) ||
            FAILED(IDirect3DDevice8_GetTexture(dev,i,&tex[i]))) ok=0;
        if (tex[i] && (IDirect3DBaseTexture8_GetType(tex[i])!=D3DRTYPE_TEXTURE ||
            FAILED(IDirect3DTexture8_GetLevelDesc((IDirect3DTexture8*)tex[i],0,&desc[i])))) ok=0;
    }
    int world=fx_scene && fx_scene==fx_star && reflect_active() && fx9_tile_mask();
    int hull=ok && world && fvf==0x112 && lit && !alpha && write;
    int paired=hull && op[0]==D3DTOP_ADD && arg[0]==(D3DTA_TEXTURE|D3DTA_ALPHAREPLICATE) &&
               op[1]==D3DTOP_MODULATE && arg[1]==D3DTA_CURRENT && !uv[0] && !uv[1];
    /* The shaded H2 hull enables both blending and depth writes. Keep
       this exception narrow to exclude transparent effects and other hulls. */
    DWORD z=0,zfunc=0;
    int blended=blend && paired && tex[0] && tex[1] && tex[2] &&
        desc[0].Format==D3DFMT_DXT3 && desc[0].Width==512 && desc[0].Height==512 &&
        desc[1].Format==D3DFMT_DXT3 && desc[1].Width==512 && desc[1].Height==512 &&
        desc[2].Format==D3DFMT_DXT1 && desc[2].Width==512 && desc[2].Height==512 &&
        op[2]==D3DTOP_MODULATE && arg[2]==D3DTA_TEXTURE && !uv[2] &&
        SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZENABLE,&z)) &&
        (z==D3DZB_TRUE || z==D3DZB_USEW) &&
        SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZFUNC,&zfunc)) &&
        (zfunc==D3DCMP_LESS || zfunc==D3DCMP_LESSEQUAL);
    int eligible=hull && (!blend || blended);
    int repair=-1,filled=0;
    /* Only repair a demonstrably missing half of the two-sampler material.
       Never assume that a non-stock/custom texture is wrong. */
    if (!blend && paired && (!tex[0] != !tex[1])) {
        int have=tex[0] ? 0 : 1;
        DWORD hash=0;
        if (!strcmp(corvette_map(tex[have],&desc[have],&hash),"diffuse") &&
            SUCCEEDED(IDirect3DDevice8_SetTexture(dev,1-have,tex[have]))) repair=1-have;
    }
    int base=repair==0 ? 1 : 0;
    if (eligible && tex[base] && !uv[0] && desc[base].Format==D3DFMT_DXT3 &&
        desc[base].Width==512 && desc[base].Height==512 && source==D3DMCS_MATERIAL &&
        !mat.Ambient.r && !mat.Ambient.g && !mat.Ambient.b) {
        D3DMATERIAL8 adjusted=mat;
        adjusted.Ambient.r=adjusted.Ambient.g=adjusted.Ambient.b=150.f/255;
        filled=SUCCEEDED(IDirect3DDevice8_SetMaterial(dev,&adjusted));
    }
    int handled=filled || repair>=0 || blended;
    if (handled) {
        /* The paired paint slot can be empty until the repair above. */
        FilterState saved;
        int filtered=surface_filter_begin(dev,&saved);
        if (!reflect_hull(dev,min,vertices,start,triangles,blended,hr))
            *hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
        if (filtered) surface_filter_end(&saved);
        HRESULT a=filled ? IDirect3DDevice8_SetMaterial(dev,&mat) : S_OK;
        HRESULT b=repair>=0 ? IDirect3DDevice8_SetTexture(dev,repair,NULL) : S_OK;
        if (FAILED(a) || FAILED(b)) {
            reflect_failed=1;
            log_line("FX H2 restore failed; bypass until reset\n");
        }
    }
    for (int i=0;i<3;i++) if (tex[i]) IDirect3DBaseTexture8_Release(tex[i]);
    return handled;
}
