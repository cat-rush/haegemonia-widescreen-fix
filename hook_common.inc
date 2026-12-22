/* Shared by the LOI base and optional gameplay DLL. Each module supplies
   log_line; neither imports patch or configuration functions from the other. */
typedef enum { HG_UNKNOWN, HG_STEAM, HG_GOG, HG_RU107, HG_DISC } HgEdition;

/* Steam and GOG have the same PE tuple. Check the flare tail, sound
   argument setup and loading-screen copy, all outside our writes. The
   add-on must still recognize the image after early setup. No filename
   test: Hgm.exe is also the Steam launcher and the unrelated 1.07 game. */
static HgEdition hg_loi_image(const BYTE *exe) {
    const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)exe;
    if (dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || dos->e_lfanew>0xe00) return HG_UNKNOWN;
    const IMAGE_NT_HEADERS *nt=(const IMAGE_NT_HEADERS*)(exe+dos->e_lfanew);
    if (nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC || nt->OptionalHeader.ImageBase!=0x400000) return HG_UNKNOWN;
    /* Russian 1C disc. Check the stack arguments and both device calls
       beyond the six-byte prologues, and the untouched sound/F11 sites. */
    if (nt->FileHeader.TimeDateStamp==0x3e350779 && nt->OptionalHeader.SizeOfImage==0x86d000 &&
        nt->OptionalHeader.AddressOfEntryPoint==0x6bbbc6 &&
        !memcmp(exe+0x473b4,"\x8b\x45\x08\x50\x8b\x0d\x8c\x26\xc5\x00",10) &&
        !memcmp(exe+0x47460,"\x8b\x15\x8c\x26\xc5\x00\x8b\x02\x8b\x0d\x8c\x26\xc5\x00",14) &&
        !memcmp(exe+0x180ee1,"\x8d\x95\x00\xfe\xff\xff\x52\x8b\x85\xfc\xfd\xff\xff\x50",14) &&
        !memcmp(exe+0x395453,"\x88\x8a\x10\x01\x00\x00",6)) return HG_DISC;
    /* The 1.07 register spills, device load
       and sound arguments survive the entry jumps and runtime call patch. */
    if (nt->FileHeader.TimeDateStamp==0x504d6947 && nt->OptionalHeader.SizeOfImage==0x864000 &&
        nt->OptionalHeader.AddressOfEntryPoint==0x6ad166 &&
        !memcmp(exe+0x4752f,"\x89\x55\xec\x89\x4d\xf0",6) &&
        !memcmp(exe+0x4754c,"\x8b\x0d\x4c\x33\xc4\x00",6) &&
        !memcmp(exe+0x475cf,"\x89\x55\xec\x89\x4d\xf0",6) &&
        !memcmp(exe+0x17f05b,"\x8d\x95\x00\xfe\xff\xff\x52\x8b\x85\xfc\xfd\xff\xff\x50",14) &&
        !memcmp(exe+0x38d181,"\x88\x8a\x10\x01\x00\x00",6)) return HG_RU107;
    if (nt->FileHeader.TimeDateStamp!=0x3e83bd3b || nt->OptionalHeader.SizeOfImage!=0x873000 ||
        nt->OptionalHeader.AddressOfEntryPoint!=0x6c0896) return HG_UNKNOWN;
    if (!memcmp(exe+0x4052a,"\x8b\xe5\x5d\xc3",4) &&
        !memcmp(exe+0x182d31,"\x8d\x95\x00\xfe\xff\xff\x52\x8b\x85\xfc\xfd\xff\xff\x50",14) &&
        !memcmp(exe+0x31722f,"\x90\x90\x8b\xc8\x83\xe1\x03\x90\x90",9)) return HG_STEAM;
    if (!memcmp(exe+0x4052a,"\x8a\x51\x02\x8b",4) &&
        !memcmp(exe+0x182d31,"\x90\x90\x90\x90\x90\x90\x90\x90\x90\x90\x90\x90\x90\x90",14) &&
        !memcmp(exe+0x31722f,"\xf3\xa5\x8b\xc8\x83\xe1\x03\xf3\xa4",9)) return HG_GOG;
    return HG_UNKNOWN;
}

static HgEdition hg_loi(const BYTE *exe) {
    return (DWORD)exe==0x400000 ? hg_loi_image(exe) : HG_UNKNOWN;
}

/* Shared by the Fix before LoadLibrary and by the Remaster entry point. */
static inline int nx_edition(HgEdition edition) {
    return edition==HG_STEAM || edition==HG_GOG;
}

/* Resolve game files relative to the executable, never the working directory. */
static inline int game_file(char path[MAX_PATH],const char *name) {
    char exe[MAX_PATH];
    DWORD n=GetModuleFileNameA(NULL,exe,sizeof(exe));
    if (!n || n>=sizeof(exe)) return 0;
    char *leaf=strrchr(exe,'\\');
    if (!leaf) return 0;
    size_t dir=leaf+1-exe;
    if (dir+strlen(name)>=MAX_PATH) return 0;
    memcpy(path,exe,dir);
    strcpy(path+dir,name);
    return 1;
}

/* A present section owns all its defaults, including when it is empty. */
static const char *cfg_section(const char *file,const char *section,const char *old) {
    char names[1024];
    DWORD n=GetPrivateProfileSectionNamesA(names,sizeof(names),file);
    if (n>=sizeof(names)-2) return section;
    for (const char *s=names;s<names+n;s+=strlen(s)+1)
        if (!_stricmp(s,section)) return section;
    return old;
}

/* Verify the full expected span, then replace only its first five bytes. */
static inline void patch_mid(void *exe,DWORD va,void *stub,const BYTE *want,int len,const char *name) {
    BYTE *p=(BYTE*)exe+(va-0x400000);
    DWORD old,unused;
    char msg[160];
    if (p[0]==0xe9) return;
    if (len<5 || memcmp(p,want,len)) {
        snprintf(msg,sizeof(msg),"== midpatch %s bytes mismatch ==\n",name);
    } else if (!VirtualProtect(p,5,PAGE_EXECUTE_READWRITE,&old)) {
        snprintf(msg,sizeof(msg),"== midpatch %s protection failed ==\n",name);
    } else {
        DWORD rel=(DWORD)stub-(DWORD)(p+5);
        memcpy(p+1,&rel,4);
        p[0]=0xe9;
        FlushInstructionCache(GetCurrentProcess(),p,5);
        VirtualProtect(p,5,old,&unused);
        snprintf(msg,sizeof(msg),"== midpatch %s installed (0x%lX) ==\n",name,va);
    }
    log_line(msg);
}
