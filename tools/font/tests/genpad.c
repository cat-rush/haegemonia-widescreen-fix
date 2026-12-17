#include "chrtool.h"
#include <stdio.h>
#include <string.h>

static int ink_top(ChrDoc *d, int ci)
{
    int v0 = d->glyphs[ci].v0, v1 = d->glyphs[ci].v1;
    int u0 = d->glyphs[ci].u0, u1 = d->glyphs[ci].u1;
    int w = (int)d->imgW[0], h = (int)d->imgH[0];
    const uint8_t *p = d->pix[0];
    int x, y;
    for (y = v0; y < v1; y++) {
        for (x = u0; x < u1; x++) {
            if (p[((size_t)y * w + x) * 4 + 3] > 0) return y - v0;
        }
    }
    return -1;
}

int main(void)
{
    GenParams p;
    ChrDoc d;
    char err[256] = "";
    int i;
    int vp[2] = { 1, 4 };
    int tops[2];
    for (i = 0; i < 2; i++) {
        doc_init(&d);
        memset(&p, 0, sizeof(p));
        strcpy(p.family, "Arial");
        p.designPx = 24;
        p.cellH = 30;
        p.hpad = 0;
        p.vpad = vp[i];
        p.S = 2;
        p.firstChar = 33;
        p.count = 222;
        if (!gen_build(&d, &p, err, sizeof(err))) { printf("FAIL padV=%d: %s\n", vp[i], err); return 1; }
        tops[i] = ink_top(&d, 32);
        printf("padV=%d cellH=30: 'A' inkTop=%d atlas px (expect ~%d)\n", vp[i], tops[i], vp[i] * 2);
        doc_free(&d);
    }
    printf("delta=%d (expect 6)\n", tops[1] - tops[0]);
    return (tops[1] - tops[0] == 6) ? 0 : 1;
}
