#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* DXT3 -> DXT5 converter for Haegemonia ship textures.
   DXT3 alpha: 16 explicit 4-bit nibbles (value v = 0..15, alpha = v*17).
   DXT5 alpha: a0, a1 endpoints + 6 interpolated values (8-entry palette).
   We pick a0 = vmax*17, a1 = vmin*17 and index each texel to the closest
   palette entry (k = round(7*(vmax-v)/(vmax-vmin))). Endpoints exact. */

static void conv_block(unsigned char* b) {
    unsigned char alpha[16];
    int i, vmin = 15, vmax = 0;
    for (i = 0; i < 8; i++) {
        alpha[i * 2] = b[i] >> 4;
        alpha[i * 2 + 1] = b[i] & 15;
    }
    for (i = 0; i < 16; i++) {
        if (alpha[i] < vmin) vmin = alpha[i];
        if (alpha[i] > vmax) vmax = alpha[i];
    }
    unsigned char a0 = (unsigned char)(vmax * 17);
    unsigned char a1 = (unsigned char)(vmin * 17);
    unsigned char out[8];
    out[0] = a0;
    out[1] = a1;
    memset(out + 2, 0, 6);
    if (vmax > vmin) {
        for (i = 0; i < 16; i++) {
            int k = (7 * (vmax - alpha[i]) + (vmax - vmin) / 2) / (vmax - vmin);
            if (k < 0) k = 0;
            if (k > 7) k = 7;
            out[2 + (i * 3) / 8] |= (unsigned char)(k << ((i * 3) % 8));
        }
    }
    memcpy(b, out, 8);
    /* colors (c0,c1,indices) unchanged: bytes 8..15 */
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: dxt35conv in.dds out.dds\n"); return 1; }
    FILE* f = fopen(argv[1], "rb");
    if (!f) { printf("open fail\n"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* b = (unsigned char*)malloc(n);
    fread(b, 1, n, f); fclose(f);
    if (n < 128 || memcmp(b, "DDS ", 4) != 0) { printf("not DDS\n"); return 1; }
    if (memcmp(b + 84, "DXT3", 4) != 0) { printf("not DXT3 (%.4s)\n", b + 84); return 1; }
    unsigned w = *(unsigned*)(b + 16), h = *(unsigned*)(b + 12);
    unsigned mips = *(unsigned*)(b + 28);
    if (mips < 1 || mips > 16) mips = 1;
    memcpy(b + 84, "DXT5", 4);
    unsigned char* p = b + 128;
    long remaining = n - 128, off = 0;
    long blocks = 0;
    for (unsigned m = 0; m < mips; m++) {
        unsigned mw = w >> m; if (mw < 1) mw = 1;
        unsigned mh = h >> m; if (mh < 1) mh = 1;
        long nb = (long)(((mw + 3) / 4) * ((mh + 3) / 4));
        if (off + nb * 16 > remaining) { printf("mip %u overrun\n", m); break; }
        for (long i = 0; i < nb; i++) conv_block(p + off + i * 16);
        blocks += nb;
        off += nb * 16;
    }
    FILE* o = fopen(argv[2], "wb");
    if (!o) { printf("write fail\n"); return 1; }
    fwrite(b, 1, n, o);
    fclose(o);
    printf("%s -> %s: %ux%u mips=%u blocks=%ld OK\n", argv[1], argv[2], w, h, mips, blocks);
    return 0;
}
