/* Stock MainMenu models: Dummy01 owns the probe and both small flares.
   Translate only this root and its position keys, leaving the sibling UI
   and the animation timeline intact. See research/menu_visibility.py. */
static int menu_probe_hidden;

static void menu_visibility_config(const char *file) {
    char value[16];
    GetPrivateProfileStringA("QoL","MainMenuProbeEnabled","1",value,sizeof(value),file);
    menu_probe_hidden=!strcmp(value,"0");
}

static DWORD menu_u32(const BYTE *p) {
    DWORD v;
    memcpy(&v,p,sizeof(v));
    return v;
}

static int hide_menu_probe(BYTE *data,DWORD size) {
    static const struct { DWORD size,hash,keys; } stock[]={
        {415331,0x07ccd981,18}, {390888,0x7a171bcd,18}, {381185,0xa758a522,12},
        {382261,0x649fa4b7,12}, {387724,0xe00dfb00,18}, {446334,0xa02a40f3,18},
        {387137,0xf722e4d9,18}, {427236,0x799a5dd6,12}, {423015,0xb5715c0c,12},
        {398218,0xeebc6ced,18}
    };
    if (size<381185 || size>446334 || memcmp(data,"OMOD",4) || memcmp(data+12,"DUMY",4) ||
        menu_u32(data+20)!=0 || menu_u32(data+24)!=7 || memcmp(data+28,"Dummy01",7)) return 0;
    unsigned i=0;
    while (i<ARRAYSIZE(stock) && stock[i].size!=size) i++;
    if (i==ARRAYSIZE(stock)) return 0;
    DWORD hash=2166136261u;
    for (DWORD j=0;j<size;j++) hash=(hash^data[j])*16777619u;
    if (hash!=stock[i].hash) return 0;

    // Collect first; a partial or unrecognized model must pass through intact.
    DWORD offsets[19]={43}, count=1, end=menu_u32(data+16);
    if (end>size-12) return 0;
    end+=12;
    for (DWORD p=103;p+24<=end && !memcmp(data+p,"ASEC",4);) {
        DWORD bytes=menu_u32(data+p+4), n=menu_u32(data+p+20);
        if (bytes<24 || bytes>end-p || memcmp(data+p+12,"TRPS",4) || n>ARRAYSIZE(offsets)-count ||
            menu_u32(data+p+16)!=12+36*n || 24+36*n>bytes) return 0;
        for (DWORD j=0;j<n;j++) offsets[count++]=p+48+36*j;
        p+=bytes;
    }
    if (count!=1+stock[i].keys) return 0;
    const float offscreen=100000.f;
    for (DWORD j=0;j<count;j++) memcpy(data+offsets[j],&offscreen,sizeof(offscreen));
    char msg[96];
    snprintf(msg,sizeof(msg),"Main menu probe hidden: model=%08lx positions=%lu\n",hash,count);
    log_line(msg);
    return 1;
}
