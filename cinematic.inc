/* Steam LOI ScreenShotMode (799237) toggles the squad HUD byte +110h.
   Both status paths test pause before speed. In F11 mode take the normal
   unpaused 1x branch, which still checks for network notices. */
static DWORD cinema_menu_test __attribute__((used))=0x719f98;
static DWORD cinema_menu_clear __attribute__((used))=0x71a0c5;
static DWORD cinema_squad_test __attribute__((used))=0x77fcb2;
static DWORD cinema_squad_clear __attribute__((used))=0x77fe72;
static DWORD cinema_follow_test __attribute__((used))=0x780021;
static DWORD cinema_fly_test __attribute__((used))=0x714890;
static DWORD cinema_ring_test __attribute__((used))=0x77d8a6;
static DWORD cinema_ring_skip __attribute__((used))=0x77e4c2;
static DWORD cinema_hud __attribute__((used))=0xc68274;

__attribute__((naked,noinline)) static void cinema_menu(void) {
    __asm__("movl _cinema_hud,%edx; movl (%edx),%edx; testl %edx,%edx; jz 1f; "
            "cmpb $0,0x110(%edx); je 1f; "
            "xorl %edx,%edx; jmp *_cinema_menu_clear; "
            "1: movzbl 0x11(%ecx),%edx; testl %edx,%edx; jmp *_cinema_menu_test");
}

__attribute__((naked,noinline)) static void cinema_squad(void) {
    __asm__("movl -0x4dc(%ebp),%ecx; cmpb $0,0x110(%ecx); je 1f; "
            "xorl %ecx,%ecx; jmp *_cinema_squad_clear; "
            "1: movzbl 0x11(%eax),%ecx; jmp *_cinema_squad_test");
}

/* 1.07 uses MOVZX + TEST (six bytes), rejoin at the conditional jump. */
__attribute__((naked,noinline)) static void cinema_squad107(void) {
    __asm__("movl -0x4d0(%ebp),%ecx; cmpb $0,0x110(%ecx); je 1f; "
            "xorl %ecx,%ecx; jmp *_cinema_squad_clear; "
            "1: movzbl 0x11(%eax),%ecx; testl %ecx,%ecx; jmp *_cinema_squad_test");
}

/* The disc HUD saves this at the 1.07 offset but passes the status in
   EDX and consumes EAX. Resume at TEST EAX,EAX. */
__attribute__((naked,noinline)) static void cinema_squad_disc(void) {
    __asm__("movl -0x4d0(%ebp),%eax; cmpb $0,0x110(%eax); je 1f; "
            "xorl %eax,%eax; jmp *_cinema_squad_clear; "
            "1: movzbl 0x11(%edx),%eax; jmp *_cinema_squad_test");
}

/* Rejoin the native JNE before the camera caption is constructed. Only
   extend the animation test for a live follow target (C_STARMAP_46),
   leaving the special-camera caption and the camera state alone. */
__attribute__((naked,noinline)) static void cinema_follow(void) {
    __asm__("movzbl 0x10(%edx),%eax; cmpl $0,0xa0(%edx); jle 1f; "
            "cmpl $0,0x58(%edx); je 1f; orb 0x110(%edx),%al; "
            "1: testl %eax,%eax; jmp *_cinema_follow_test");
}

__attribute__((naked,noinline)) static void cinema_follow107(void) {
    __asm__("movzbl 0x10(%eax),%ecx; cmpl $0,0xa0(%eax); jle 1f; "
            "cmpl $0,0x58(%eax); je 1f; orb 0x110(%eax),%cl; "
            "1: testl %ecx,%ecx; jmp *_cinema_follow_test");
}

/* EDX is the HUD from 76BB6E. Present the empty-row case to the widget
   visibility test so it hides existing text and still ages the queue. */
__attribute__((naked,noinline)) static void cinema_fly(void) {
    __asm__("xorl %ecx,%ecx; cmpb $0,0x110(%edx); jne 1f; "
            "movzbl -0x11(%ebp),%ecx; 1: testl %ecx,%ecx; jmp *_cinema_fly_test");
}

/* Replay the HUD load. Use the game's own no-ring path before it builds
   the segments, leaving the selection and normal MSAA draw site intact. */
__attribute__((naked,noinline)) static void cinema_ring(void) {
    __asm__("movl -0x2c4(%ebp),%edx; cmpb $0,0x110(%edx); jne 1f; "
            "jmp *_cinema_ring_test; 1: jmp *_cinema_ring_skip");
}

static void patch_cinematic(BYTE *exe) {
    if (!hg_loi(exe)) return;
    if (g_ru107) {
        static const BYTE menu[]={0x0f,0xb6,0x51,0x11,0x85,0xd2,0x75,0x0d};
        static const BYTE squad[]={0x0f,0xb6,0x48,0x11,0x85,0xc9,0x75,0x0d};
        static const BYTE follow[]={0x0f,0xb6,0x48,0x10,0x85,0xc9,0x0f,0x85,0x5c,3,0,0};
        static const BYTE fly[]={0x0f,0xb6,0x4d,0xef,0x85,0xc9,0x0f,0x84,0x88,1,0,0};
        static const BYTE ring[]={0x8b,0x95,0x3c,0xfd,0xff,0xff,0x83,0x7a,0x0c,1,0x0f,0x84,0xf6,0x0b,0,0};
        if (memcmp(exe+0x30f097,"\x0f\x8e\x17\x01\0\0",6) ||
            memcmp(exe+0x373f1e,"\x0f\x8e\xaa\x01\0\0",6) ||
            memcmp(exe+0x373341,"\x89\x8d\x30\xfb\xff\xff",6)) return;
        cinema_hud=0xc51960;
        cinema_menu_test=0x70f08e; cinema_menu_clear=0x70f1b4;
        cinema_squad_test=0x773f15; cinema_squad_clear=0x7740ce;
        cinema_follow_test=0x774276;
        cinema_fly_test=0x709a78;
        cinema_ring_test=0x771c40; cinema_ring_skip=0x772840;
        patch_mid(exe,0x70f088,cinema_menu,menu,sizeof(menu),"cinematic menu status");
        patch_mid(exe,0x773f0f,cinema_squad107,squad,sizeof(squad),"cinematic squad status");
        patch_mid(exe,0x774270,cinema_follow107,follow,sizeof(follow),"cinematic follow status");
        patch_mid(exe,0x709a72,cinema_fly,fly,sizeof(fly),"cinematic floating text");
        patch_mid(exe,0x771c3a,cinema_ring,ring,sizeof(ring),"cinematic selection rings");
        return;
    }
    static const BYTE menu[]={0x33,0xd2,0x8a,0x51,0x11,0x85,0xd2,0x75,0x0d};
    static const BYTE squad[]={0x33,0xc9,0x8a,0x48,0x11,0x85,0xc9,0x75,0x0d};
    static const BYTE follow[]={0x33,0xc0,0x8a,0x42,0x10,0x85,0xc0,0x0f,0x85,0x68,3,0,0};
    static const BYTE fly[]={0x8b,0x4d,0xef,0x81,0xe1,0xff,0,0,0,0x85,0xc9,0x0f,0x84,0x88,1,0,0};
    static const BYTE ring[]={0x8b,0x95,0x3c,0xfd,0xff,0xff,0x83,0x7a,0x0c,1,0x0f,0x84,0x12,0x0c,0,0};
    if (g_disc) {
        static const BYTE disc_squad[]={0x33,0xc0,0x8a,0x42,0x11,0x85,0xc0,0x75,0x0d};
        static const BYTE disc_follow[]={0x33,0xc9,0x8a,0x48,0x10,0x85,0xc9,0x0f,0x85,0x66,3,0,0};
        if (memcmp(exe+0x31617e,"\x0f\x8e\x1c\x01\0\0",6) ||
            memcmp(exe+0x37bdb6,"\x0f\x8e\xaf\x01\0\0",6) ||
            memcmp(exe+0x37b1c6,"\x89\x8d\x30\xfb\xff\xff",6)) return;
        cinema_hud=0xc60ca0;
        cinema_menu_test=0x716173; cinema_menu_clear=0x7162a0;
        cinema_squad_test=0x77bdab; cinema_squad_clear=0x77bf6b;
        cinema_follow_test=0x77c11b;
        cinema_fly_test=0x710aa0;
        cinema_ring_test=0x779a86; cinema_ring_skip=0x77a6a2;
        patch_mid(exe,0x71616e,cinema_menu,menu,sizeof(menu),"cinematic menu status");
        patch_mid(exe,0x77bda6,cinema_squad_disc,disc_squad,sizeof(disc_squad),"cinematic squad status");
        patch_mid(exe,0x77c114,cinema_follow107,disc_follow,sizeof(disc_follow),"cinematic follow status");
        patch_mid(exe,0x710a97,cinema_fly,fly,sizeof(fly),"cinematic floating text");
        patch_mid(exe,0x779a80,cinema_ring,ring,sizeof(ring),"cinematic selection rings");
        return;
    }
    if (memcmp(exe+0x399268,"\x88\x8a\x10\x01\x00\x00",6) ||
        memcmp(exe+0x319f93,menu,sizeof(menu)) || memcmp(exe+0x319fa3,"\x0f\x8e\x1c\x01\x00\x00",6) ||
        memcmp(exe+0x37fcad,squad,sizeof(squad)) || memcmp(exe+0x37fcbd,"\x0f\x8e\xaf\x01\x00\x00",6) ||
        memcmp(exe+0x314887,fly,sizeof(fly))) {
        log_line("Cinematic HUD: unexpected layout\n");
        return;
    }
    patch_mid(exe,0x719f93,cinema_menu,menu,sizeof(menu),"cinematic menu status");
    patch_mid(exe,0x77fcad,cinema_squad,squad,sizeof(squad),"cinematic squad status");
    patch_mid(exe,0x78001a,cinema_follow,follow,sizeof(follow),"cinematic follow status");
    patch_mid(exe,0x714887,cinema_fly,fly,sizeof(fly),"cinematic floating text");
    patch_mid(exe,0x77d8a0,cinema_ring,ring,sizeof(ring),"cinematic selection rings");
}
