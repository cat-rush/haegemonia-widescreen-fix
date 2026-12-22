/* Steam LOI: the no-recipient path destroys the pending save transfer,
   but unlike normal completion (7CD108) leaves it visible to 7CCCD0.
   Detach it before the native destructor, keeping its argument in EDX. */
enum { LOBBY_DETACH=0x7bce8d };
static const BYTE lobby_load[]={0x8b,0x91,0xc4,0x0a,0,0,0x89,0x95,0x64,0xfb,0xff,0xff};
static int lobby_transfer_site(const BYTE *exe) {
    const BYTE *p=exe+(LOBBY_DETACH-0x400000);
    return !memcmp(exe+0x3bccf9,"\x0f\x84\x88\x01\0\0",6) && /* empty list -> 7BCE87 */
           !memcmp(p-8,"\xeb\x4b\x8b\x8d\xd0\xfa\xff\xff",8) && /* send path jumps over deletion */
           !memcmp(p,lobby_load,sizeof(lobby_load)) &&
           !memcmp(exe+0x3bcebe,"\xff\x12\x89\x85\x58\xfa\xff\xff",8);
}

__attribute__((used)) static DWORD lobby_resume=LOBBY_DETACH+6;
__attribute__((naked)) static void lobby_detach(void) {
    __asm__ volatile (
        "movl 0xac4(%ecx),%edx\n"
        "movl $0,0xac4(%ecx)\n"
        "jmp *_lobby_resume\n");
}

#ifndef HG_NPC_TEST
static void patch_lobby_transfer(BYTE *exe) {
    if (!hg_loi(exe)) return;
    if (g_ru107 || g_disc) {
        DWORD va=g_disc?0x7b8f20:0x7b0705;
        BYTE *p=exe+(va-0x400000);
        if (memcmp(p-(g_disc?0x194:0x190),g_disc?"\x0f\x84\x88\x01\0\0":"\x0f\x84\x84\x01\0\0",6) ||
            memcmp(p-8,"\xeb\x4b\x8b\x8d\xd0\xfa\xff\xff",8) ||
            memcmp(p+0x31,"\xff\x12\x89\x85\x58\xfa\xff\xff",8)) return;
        lobby_resume=va+6;
        patch_mid(exe,va,lobby_detach,lobby_load,sizeof(lobby_load),"lobby transfer cleanup");
        return;
    }
    if (!lobby_transfer_site(exe)) {
        log_line("== Lobby transfer cleanup: unexpected game code ==\n");
        return;
    }
    patch_mid(exe,LOBBY_DETACH,lobby_detach,lobby_load,sizeof(lobby_load),"lobby transfer cleanup");
}
#endif
