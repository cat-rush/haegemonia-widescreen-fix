/* Steam Effects/Engine/Class01..04/line.inf. Keep the native Jet fade
   interpolation; only change its two far endpoints in the read buffer. */
enum { TRAIL_BYTES=1545, TRAIL_HIDE=0x154, TRAIL_VISIBLE=0x15c };
enum { TRAIL_START_DEFAULT=10000, TRAIL_END_DEFAULT=20000 };
static float trail_start=TRAIL_START_DEFAULT,trail_end=TRAIL_END_DEFAULT;

static void trail_config(const char *file) {
    const char *section=cfg_section(file,"Graphics","QoL");
    trail_start=fx_value(file,section,"EngineTrailFadeStart",TRAIL_START_DEFAULT,0,1000000.f);
    trail_end=fx_value(file,section,"EngineTrailFadeEnd",TRAIL_END_DEFAULT,0,1000000.f);
    if (!(trail_end>trail_start)) {
        trail_start=TRAIL_START_DEFAULT;
        trail_end=TRAIL_END_DEFAULT;
        log_line("Engine trail fade: End must exceed Start; using defaults\n");
    }
}

static int trail_apply(BYTE *data,DWORD size) {
    /* Fingerprint the complete stock INF, not a cached file handle that
       can be recycled. Offsets and hashes: research/trail_assets.py. */
    static const DWORD hashes[]={0xc26625a0,0x474467f9,0x532f1eb2,0x3e4f10c2};
    static const BYTE far_items[]={0x1c,0,1,1,0,0x40,0x9c,0x45, 0x1d,0,1,1,0,0,0x7a,0x44};
    if (size!=TRAIL_BYTES || memcmp(data,"\xad\xa5\xff\xff\xa7\x03\0\0",8) ||
        memcmp(data+TRAIL_HIDE-4,far_items,sizeof(far_items))) return 0;
    DWORD hash=2166136261u;
    for (DWORD j=0;j<size;j++) hash=(hash^data[j])*16777619u;
    for (unsigned i=0;i<ARRAYSIZE(hashes);i++) if (hash==hashes[i]) {
        memcpy(data+TRAIL_HIDE,&trail_end,sizeof(trail_end));
        memcpy(data+TRAIL_VISIBLE,&trail_start,sizeof(trail_start));
        return 1;
    }
    return 0;
}
