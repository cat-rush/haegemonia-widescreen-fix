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
    BYTE *limit=exe+HGA(0x343693,0x337fd3,0x33f593);
    DWORD old,unused;
    if (memcmp(limit-3,show,sizeof(show)) || memcmp(exe+HGA(0x82a224,0x81382c,0x822d14),"GfxText",8) ||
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

__attribute__((naked,noinline)) static void quality_menu_disc(void) {
    __asm__("movl -0x2e0(%ebp),%ecx; "
            "movl _quality_levels(,%ecx,4),%eax; testl %eax,%eax; jz 1f; "
            "movl %eax,0x10(%ebp); "
            "1: jmp *0x738de4(,%ecx,4)");
}

/* Replace just the five registry queries with constant results. The native
   cString lifetime, settings stores and later renderer setup stay intact. */
static int quality_install(BYTE *exe) {
    const struct { DWORD call; BYTE row,def,field; } reads[]={
        {HGA(0x73399b,0x72849c,0x72f89b),1,1,0x34}, {HGA(0x7339d2,0x7284d3,0x72f8d2),2,2,0x38},
        {HGA(0x733a09,0x72850a,0x72f909),3,2,0x3c}, {HGA(0x733a40,0x728541,0x72f940),4,2,0x40},
        {HGA(0x733aae,0x7285af,0x72f9ae),6,3,0x48}
    };
    static const DWORD cases[]={0x73b784,0x73c03d,0x73c139,0x73c280,0x73c6ea,0x73c7e6,0x73c8ed};
    static const BYTE dispatch[]={0x8b,0x8d,0x20,0xfd,0xff,0xff,0xff,0x24,0x8d,0xe4,0xce,0x73,0};
    static const DWORD cases107[]={0x730238,0x730ae4,0x730bdc,0x730d28,0x73118b,0x731284,0x731387};
    static const BYTE dispatch107[]={0x8b,0x95,0x20,0xfd,0xff,0xff,0xff,0x24,0x95,0x6f,0x19,0x73,0};
    static const DWORD casesDisc[]={0x737684,0x737f3d,0x738039,0x738180,0x7385ea,0x7386e6,0x7387ed};
    static const BYTE dispatchDisc[]={0x8b,0x8d,0x20,0xfd,0xff,0xff,0xff,0x24,0x8d,0xe4,0x8d,0x73,0};
    if (!hg_loi(exe)) return 0;
    BYTE *menu=exe+HGA(0x33b777,0x33022b,0x337677);
    BYTE *defaults=exe+HGA(0x333d01,0x3287fd,0x32fc01);
    if (memcmp(menu,HGA(dispatch,dispatch107,dispatchDisc),sizeof(dispatch)) ||
        memcmp(exe+HGA(0x33cee4,0x33196f,0x338de4),HGA(cases,cases107,casesDisc),sizeof(cases)) ||
        memcmp(defaults,"\xc7\x40\x34\x01\x00\x00\x00",7)) return 0;
    for (unsigned i=0;i<ARRAYSIZE(reads);i++) {
        BYTE *p=(BYTE*)reads[i].call;
        DWORD rel;
        memcpy(&rel,p+1,4);
        if (p[-6]!=0x52 || p[-5]!=0x6a || p[-4]!=reads[i].def ||
            memcmp(p-3,"\x8b\x4d\x80\xe8",4) || reads[i].call+5+rel!=HGA(0x734189,0x728c79,0x730089) ||
            memcmp(p+5,"\x8b\x4d\x80\x89\x41",5) || p[10]!=reads[i].field) return 0;
    }
    /* All queries and the defaults button share a page. Acquire both
       pages before writing anything, synchronously at process attach. */
    BYTE *load=exe+HGA(0x333000,0x328000,0x32f000);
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
        DWORD rel=(DWORD)HGA(quality_menu,quality_menu107,quality_menu_disc)-(DWORD)(menu+5);
        menu[0]=0xe9;
        memcpy(menu+1,&rel,4);
        FlushInstructionCache(GetCurrentProcess(),load,4096);
        FlushInstructionCache(GetCurrentProcess(),menu,5);
        VirtualProtect(menu,5,old_menu,&unused);
    }
    VirtualProtect(load,4096,old_load,&unused);
    return ready;
}
