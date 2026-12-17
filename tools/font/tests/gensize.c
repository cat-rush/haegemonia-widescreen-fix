#include "chrtool.h"
#include <stdio.h>
#include <string.h>

static int ink_top(ChrDoc *d, int ci)
{
    GlyphRec *g = &d->glyphs[ci];
    int v0 = g->v0, v1 = g->v1, u0 = g->u0, u1 = g->u1;
    int w = (int)d->imgW[g->X], h = (int)d->imgH[g->X];
    const uint8_t *p = d->pix[g->X];
    int x, y;
    for (y = v0; y < v1; y++)
        for (x = u0; x < u1; x++)
            if (p[((size_t)y * w + x) * 4 + 3] > 0) return y - v0;
    return -1;
}

static int ink_bot(ChrDoc *d, int ci)
{
    GlyphRec *g = &d->glyphs[ci];
    int v0 = g->v0, v1 = g->v1, u0 = g->u0, u1 = g->u1;
    int w = (int)d->imgW[g->X], h = (int)d->imgH[g->X];
    const uint8_t *p = d->pix[g->X];
    int x, y, best = -1;
    for (y = v0; y < v1; y++)
        for (x = u0; x < u1; x++)
            if (p[((size_t)y * w + x) * 4 + 3] > 0 && y > best) best = y;
    return best < 0 ? -1 : best - v0;
}

int main(void)
{
    GenParams p;
    ChrDoc d;
    char err[256] = "";
    int sizes[3] = { 10, 12, 14 };
    int i;
    for (i = 0; i < 3; i++) {
        doc_init(&d);
        memset(&p, 0, sizeof(p));
        strcpy(p.family, "Arial");
        p.designPx = sizes[i];
        p.cellH = 0;
        p.hpad = 0;
        p.vpad = 2;
        p.S = 2;
        p.firstChar = 33;
        p.count = 222;
        if (!gen_build(&d, &p, err, sizeof(err))) { printf("FAIL size=%d: %s\n", sizes[i], err); return 1; }
        printf("size=%d: pages=%d pageDims=%dx%d cellW=%u cellH=%u names=%s\n",
               sizes[i], (int)d.nameCount, (int)d.imgW[0], (int)d.imgH[0],
               d.cellW, d.cellH, d.names[0]);
        printf("  'A' inkTop=%d inkBot=%d  ',' inkTop=%d inkBot=%d  'g' inkTop=%d inkBot=%d (v-span=%d)\n",
               ink_top(&d, 32), ink_bot(&d, 32),
               ink_top(&d, 11), ink_bot(&d, 11),
               ink_top(&d, 70), ink_bot(&d, 70),
               d.glyphs[32].v1 - d.glyphs[32].v0);
        doc_free(&d);
    }
    return 0;
}
