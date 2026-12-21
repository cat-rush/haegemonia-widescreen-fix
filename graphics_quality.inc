/* Steam LOI graphics rows, in 73CEE4 dispatch order. Zero is pass-through
   for resolution and antialiasing, which have their own controls. */
static const DWORD quality_levels[] __attribute__((used))={
    0, 3, 2, 2, 2, 0, 3  /* mode, filter, textures, LOD, material LOD, AA, particles */
};
static int quality_installed;

/* Only show resolution and, when bound, our Graphics page input strip. */
static void quality_hide_rows(BYTE *exe) {
    const BYTE show[]={0x83,0x7d,0xd8,7,0x0f,0x8f,HG(0x98,0x77),4,0,0,
                              0x83,0x7d,0xd8,6,0x75,2,0xeb,0xe5};
    if (!quality_installed) return;
    BYTE *limit=exe+HG(0x343693,0x337fd3);
    DWORD old,unused;
    if (memcmp(limit-3,show,sizeof(show)) || memcmp(exe+HG(0x82a224,0x81382c),"GfxText",8) ||
        !VirtualProtect(limit,1,PAGE_EXECUTE_READWRITE,&old)) {
        log_line("Graphics: cannot hide locked options\n");
        return;
    }
    *limit=graphics_installed ? 2 : 1;
    FlushInstructionCache(GetCurrentProcess(),limit,1);
    VirtualProtect(limit,1,old,&unused);
}

/* Only the Graphics switch reaches this point, after cancel and bounds
   checks. Set the index before the game labels the row and applies it. */
__attribute__((naked,noinline)) static void quality_menu(void) {
    __asm__("movl -0x2e0(%ebp),%ecx; "
            "movl _quality_levels(,%ecx,4),%eax; testl %eax,%eax; jz 1f; "
            "movl %eax,0x10(%ebp); "
            "1: jmp *0x73cee4(,%ecx,4)");
}

__attribute__((naked,noinline)) static void quality_menu107(void) {
    __asm__("movl -0x2e0(%ebp),%edx; "
            "movl _quality_levels(,%edx,4),%eax; testl %eax,%eax; jz 1f; "
            "movl %eax,0x10(%ebp); "
            "1: jmp *0x73196f(,%edx,4)");
}

/* Replace just the five registry queries with constant results. The native
   cString lifetime, settings stores and later renderer setup stay intact. */
static int quality_install(BYTE *exe) {
    const struct { DWORD call; BYTE row,def,field; } reads[]={
        {HG(0x73399b,0x72849c),1,1,0x34}, {HG(0x7339d2,0x7284d3),2,2,0x38},
        {HG(0x733a09,0x72850a),3,2,0x3c}, {HG(0x733a40,0x728541),4,2,0x40},
        {HG(0x733aae,0x7285af),6,3,0x48}
    };
    static const DWORD cases[]={0x73b784,0x73c03d,0x73c139,0x73c280,0x73c6ea,0x73c7e6,0x73c8ed};
    static const BYTE dispatch[]={0x8b,0x8d,0x20,0xfd,0xff,0xff,0xff,0x24,0x8d,0xe4,0xce,0x73,0};
    static const DWORD cases107[]={0x730238,0x730ae4,0x730bdc,0x730d28,0x73118b,0x731284,0x731387};
    static const BYTE dispatch107[]={0x8b,0x95,0x20,0xfd,0xff,0xff,0xff,0x24,0x95,0x6f,0x19,0x73,0};
    if (!hg_loi(exe)) return 0;
    BYTE *menu=exe+HG(0x33b777,0x33022b);
    BYTE *defaults=exe+HG(0x333d01,0x3287fd);
    if (memcmp(menu,HG(dispatch,dispatch107),sizeof(dispatch)) ||
        memcmp(exe+HG(0x33cee4,0x33196f),HG(cases,cases107),sizeof(cases)) ||
        memcmp(defaults,"\xc7\x40\x34\x01\x00\x00\x00",7)) return 0;
    for (unsigned i=0;i<ARRAYSIZE(reads);i++) {
        BYTE *p=(BYTE*)reads[i].call;
        DWORD rel;
        memcpy(&rel,p+1,4);
        if (p[-6]!=0x52 || p[-5]!=0x6a || p[-4]!=reads[i].def ||
            memcmp(p-3,"\x8b\x4d\x80\xe8",4) || reads[i].call+5+rel!=HG(0x734189,0x728c79) ||
            memcmp(p+5,"\x8b\x4d\x80\x89\x41",5) || p[10]!=reads[i].field) return 0;
    }
    /* All queries and the defaults button share a page. Acquire both
       pages before writing anything, synchronously at process attach. */
    BYTE *load=exe+HG(0x333000,0x328000);
    DWORD old_load,old_menu,unused;
    if (!VirtualProtect(load,4096,PAGE_EXECUTE_READWRITE,&old_load)) return 0;
    int ready=VirtualProtect(menu,5,PAGE_EXECUTE_READWRITE,&old_menu);
    if (ready) {
        for (unsigned i=0;i<ARRAYSIZE(reads);i++) {
            BYTE *p=(BYTE*)reads[i].call;
            memset(p-6,0x90,6); /* omit both pushes and the this load */
            p[0]=0xb8; /* mov eax, index */
            memcpy(p+1,&quality_levels[reads[i].row],4);
        }
        defaults[3]=(BYTE)quality_levels[1]; /* other four defaults already at maximum */
        DWORD rel=(DWORD)HG(quality_menu,quality_menu107)-(DWORD)(menu+5);
        menu[0]=0xe9;
        memcpy(menu+1,&rel,4);
        FlushInstructionCache(GetCurrentProcess(),load,4096);
        FlushInstructionCache(GetCurrentProcess(),menu,5);
        VirtualProtect(menu,5,old_menu,&unused);
    }
    VirtualProtect(load,4096,old_load,&unused);
    return ready;
}
