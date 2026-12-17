#include "chrtool.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    GenParams p;
    ChrDoc d;
    char err[256] = "";
    doc_init(&d);
    memset(&p, 0, sizeof(p));
    strcpy(p.family, "Arial");
    p.designPx = 24;
    p.cellH = 0;
    p.hpad = 0;
    p.vpad = 1;
    p.S = 2;
    p.firstChar = 33;
    p.count = 222;
    if (!gen_build(&d, &p, err, sizeof(err))) { printf("FAIL: %s\n", err); return 1; }
    printf("pages=%d pageDims=%dx%d cellW=%u cellH=%u\n", (int)d.nameCount,
           (int)d.imgW[0], (int)d.imgH[0], d.cellW, d.cellH);
    {
        int i, xmin[8], xmax[8];
        for (i = 0; i < 8; i++) { xmin[i] = 999; xmax[i] = -1; }
        for (i = 0; i < (int)d.recordCount; i++) {
            int X = d.glyphs[i].X;
            if (X < 0 || X >= (int)d.nameCount) { printf("BAD X=%d at glyph %d\n", X, i); return 1; }
            if (X < xmin[X]) xmin[X] = X;
            if (X > xmax[X]) xmax[X] = X;
        }
        for (i = 0; i < (int)d.nameCount; i++)
            printf("page %d: name=%s glyphs=%d..%d\n", i, d.names[i], xmin[i], xmax[i]);
    }
    {
        int i, ok2 = 1;
        for (i = 0; i < (int)d.nameCount; i++) {
            char fn[64];
            snprintf(fn, sizeof(fn), "genpages_%d.tga", i);
            if (!chr_save_tga(&d, i, fn, err, sizeof(err))) { printf("save fail: %s\n", err); ok2 = 0; }
        }
        chr_save(&d, "genpages.chr", err, sizeof(err));
        if (!ok2) return 1;
    }
    printf("saved ok\n");
    doc_free(&d);
    return 0;
}
