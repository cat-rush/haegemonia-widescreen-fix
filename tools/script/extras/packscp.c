/* packscp.c - pack a text .scp into the game's packed format:
   u32 size + 0x78 0xDA + DEFLATE stored blocks + ADLER32 (zlib trailer -
   the game's zlib inflate REQUIRES it; without it the game logs
   "ZLib Error" and the script fails to load). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static uint32_t adler32v(const uint8_t* d, size_t n) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; i++) {
        a = (a + d[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static uint8_t* read_file(const char* path, size_t* n) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* buf = (uint8_t*)malloc(sz + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, sz, f) != (size_t)sz) { fclose(f); free(buf); return NULL; }
    fclose(f);
    *n = (size_t)sz;
    return buf;
}

static int write_file(const char* path, const uint8_t* buf, size_t n) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(buf, 1, n, f) == n;
    fclose(f);
    return ok;
}

int main(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: packscp <text.scp> <out.scp>\n");
        return 2;
    }
    size_t n = 0;
    uint8_t* text = read_file(argv[1], &n);
    if (!text) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }

    uint8_t* out = (uint8_t*)malloc(n + (n / 65535 + 2) * 5 + 6);
    if (!out) { free(text); return 1; }
    size_t o = 0;
    out[o++] = (uint8_t)(n & 0xFF);
    out[o++] = (uint8_t)((n >> 8) & 0xFF);
    out[o++] = (uint8_t)((n >> 16) & 0xFF);
    out[o++] = (uint8_t)((n >> 24) & 0xFF);
    out[o++] = 0x78;
    out[o++] = 0xDA;
    size_t off = 0;
    while (off < n) {
        size_t chunk = n - off;
        int last = 0;
        if (chunk > 65535) chunk = 65535;
        else last = 1;
        out[o++] = (uint8_t)(last ? 0x01 : 0x00);
        uint16_t len = (uint16_t)chunk;
        out[o++] = (uint8_t)(len & 0xFF);
        out[o++] = (uint8_t)(len >> 8);
        uint16_t nlen = (uint16_t)(~len);
        out[o++] = (uint8_t)(nlen & 0xFF);
        out[o++] = (uint8_t)(nlen >> 8);
        memcpy(out + o, text + off, chunk);
        o += chunk;
        off += chunk;
    }
    uint32_t ad = adler32v(text, n);
    out[o++] = (uint8_t)(ad >> 24);
    out[o++] = (uint8_t)(ad >> 16);
    out[o++] = (uint8_t)(ad >> 8);
    out[o++] = (uint8_t)ad;
    if (!write_file(argv[2], out, o)) { fprintf(stderr, "cannot write %s\n", argv[2]); free(out); free(text); return 1; }
    printf("packed: %u -> %u bytes\n", (unsigned)n, (unsigned)o);
    free(out);
    free(text);
    return 0;
}
