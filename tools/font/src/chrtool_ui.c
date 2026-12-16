#include "chrtool.h"
#include <commdlg.h>
#include <commctrl.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#define ID_OPEN       101
#define ID_SAVECHR    102
#define ID_SAVETGA    103
#define ID_EXPORT     104
#define ID_IMGCOMBO   105
#define ID_ZOOMCOMBO  106
#define ID_NAMES      107
#define ID_NAMESOK    108
#define ID_CELLW      109
#define ID_CELLH      110
#define ID_FIRST      111
#define ID_COUNT      112
#define ID_HDRAPPLY   113
#define ID_GX         114
#define ID_GU0        115
#define ID_GV0        116
#define ID_GU1        117
#define ID_GV1        118
#define ID_GLYPHAPPLY 119
#define ID_FONTCOMBO  120
#define ID_SIZE       121
#define ID_BOLD       122
#define ID_ITAL       123
#define ID_PADH       124
#define ID_PADV       125
#define ID_CELLH2     126
#define ID_SCALECOMBO 127
#define ID_BUILD      128
#define ID_SAMPLE     129
#define ID_PREVCOMBO  130
#define ID_SELINFO    131

#define ATLAS_BG RGB(26, 34, 47)
#define PREVIEW_BG RGB(16, 23, 34)
#define PANEL_MARGIN 14

static ChrDoc g_doc;
static HWND g_main, g_atlas, g_panel, g_prev, g_status;
static HWND g_pageLabel, g_zoomLabel, g_previewLabel, g_previewScaleLabel;
static HWND g_ctl[256];
static HFONT g_uiFont, g_headingFont;
static int g_line, g_row, g_panelWidth, g_panelHeight, g_panelScroll;
static int g_zoomIdx = 0;
static const float g_ztab[9] = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f };
static int g_drag = 0;
static int g_dragX0, g_dragY0;
static uint16_t g_origU0, g_origV0, g_origU1, g_origV1;
static int g_prevScale = 2;

static void SetStatus(const char *fmt, ...);
static void fill_img_combo(void);
static void update_glyph_fields(void);
static void update_scroll(void);

typedef struct {
    int idx;
    GlyphRec before, after;
    int nudge;
} UndoEnt;

#define UNDO_MAX 256
static UndoEnt g_undo[UNDO_MAX];
static int g_undo_n = 0;

static void undo_push(int idx, const GlyphRec *before, const GlyphRec *after, int nudge)
{
    if (before->X == after->X && before->u0 == after->u0 && before->v0 == after->v0 &&
        before->u1 == after->u1 && before->v1 == after->v1) return;
    if (g_undo_n < UNDO_MAX) {
        g_undo_n++;
    } else {
        memmove(&g_undo[0], &g_undo[1], (UNDO_MAX - 1) * sizeof(UndoEnt));
    }
    g_undo[g_undo_n - 1].idx = idx;
    g_undo[g_undo_n - 1].before = *before;
    g_undo[g_undo_n - 1].after = *after;
    g_undo[g_undo_n - 1].nudge = nudge;
}

static void undo_pop(void)
{
    UndoEnt e;
    if (g_undo_n <= 0) { SetStatus("nothing to undo"); return; }
    e = g_undo[g_undo_n - 1];
    g_undo_n--;
    if (e.idx >= 0 && e.idx < (int)g_doc.recordCount) {
        g_doc.glyphs[e.idx] = e.before;
        g_doc.sel = e.idx;
        g_doc.curImg = e.before.X;
        fill_img_combo();
        update_glyph_fields();
        InvalidateRect(g_atlas, NULL, TRUE);
        InvalidateRect(g_prev, NULL, TRUE);
        SetStatus("undone glyph %d", e.idx);
    }
}

static void SetStatus(const char *fmt, ...)
{
    char buf[512];
    va_list va;
    va_start(va, fmt);
    vsnprintf(buf, sizeof(buf), fmt, va);
    va_end(va);
    SendMessageA(g_status, SB_SETTEXTA, 0, (LPARAM)buf);
}

static int get_int(int id)
{
    char b[64];
    GetWindowText(g_ctl[id], b, sizeof(b));
    return atoi(b);
}

static void set_int(int id, int v)
{
    char b[64];
    snprintf(b, sizeof(b), "%d", v);
    SetWindowText(g_ctl[id], b);
}

static HWND MakeButton(HWND parent, const char *t, int id, int x, int y, int w, int h)
{
    HWND hw = CreateWindow("BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                           x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessage(hw, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    return hw;
}

static HWND MakeEdit(HWND parent, int id, int x, int y, int w, int h)
{
    HWND hw = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                           x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessage(hw, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    return hw;
}

static HWND MakeLabel(HWND parent, const char *t, int x, int y, int w, int h)
{
    HWND hw = CreateWindow("STATIC", t, WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_CENTERIMAGE | SS_ENDELLIPSIS,
                           x, y, w, h, parent, NULL, NULL, NULL);
    SendMessage(hw, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    return hw;
}

static HWND MakeCombo(HWND parent, int id, int x, int y, int w, int h, int dropdown)
{
    HWND hw = CreateWindow("COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                           (dropdown ? CBS_DROPDOWNLIST : CBS_DROPDOWN) | WS_VSCROLL,
                           x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessage(hw, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    return hw;
}

static HWND MakeCheck(HWND parent, const char *t, int id, int x, int y, int w, int h)
{
    HWND hw = CreateWindow("BUTTON", t, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                           x, y, w, h, parent, (HMENU)(INT_PTR)id, NULL, NULL);
    SendMessage(hw, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
    return hw;
}

static void fill_img_combo(void)
{
    int i;
    char summary[128] = "";
    HWND c = g_ctl[ID_IMGCOMBO];
    SendMessage(c, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < (int)g_doc.nameCount; i++) {
        char b[96];
        snprintf(b, sizeof(b), "%d: %s", i, g_doc.names[i]);
        SendMessage(c, CB_ADDSTRING, 0, (LPARAM)b);
    }
    if (g_doc.nameCount) SendMessage(c, CB_SETCURSEL, g_doc.curImg, 0);
    if (g_doc.recordCount)
        snprintf(summary, sizeof(summary), "%u glyph%s    |    %u page%s    |    %.2gx atlas",
                 g_doc.recordCount, g_doc.recordCount == 1 ? "" : "s",
                 g_doc.nameCount, g_doc.nameCount == 1 ? "" : "s", g_doc.S);
    SendMessageA(g_status, SB_SETTEXTA, 1, (LPARAM)summary);
}

static void update_header_fields(void)
{
    char b[512];
    int i, n = 0;
    set_int(ID_CELLW, (int)g_doc.cellW);
    set_int(ID_CELLH, (int)g_doc.cellH);
    set_int(ID_FIRST, (int)g_doc.firstChar);
    set_int(ID_COUNT, (int)g_doc.recordCount);
    b[0] = 0;
    for (i = 0; i < (int)g_doc.nameCount; i++) {
        n += snprintf(b + n, sizeof(b) - n, "%s%s", i ? "," : "", g_doc.names[i]);
        if (n >= (int)sizeof(b)) break;
    }
    SetWindowText(g_ctl[ID_NAMES], b);
    fill_img_combo();
}

static void update_glyph_fields(void)
{
    int s = g_doc.sel, id;
    BOOL selected = s >= 0 && s < (int)g_doc.recordCount;
    for (id = ID_GX; id <= ID_GLYPHAPPLY; ++id) EnableWindow(g_ctl[id], selected);
    if (s >= 0 && s < (int)g_doc.recordCount) {
        GlyphRec *g = &g_doc.glyphs[s];
        char b[64];
        set_int(ID_GX, g->X);
        set_int(ID_GU0, g->u0);
        set_int(ID_GV0, g->v0);
        set_int(ID_GU1, g->u1);
        set_int(ID_GV1, g->v1);
        unsigned code = g_doc.firstChar + s;
        snprintf(b, sizeof(b), "Glyph %d    |    %c  (0x%02X)    |    %d x %d px", s,
                 code >= 32 && code <= 255 ? (char)code : ' ', code, g->u1 - g->u0, g->v1 - g->v0);
        SetWindowText(g_ctl[ID_SELINFO], b);
    } else {
        for (id = ID_GX; id <= ID_GV1; ++id) SetWindowText(g_ctl[id], "");
        SetWindowText(g_ctl[ID_SELINFO], "Select a glyph in the atlas.");
    }
}

static void refresh_all(void)
{
    update_header_fields();
    update_glyph_fields();
    update_scroll();
    InvalidateRect(g_atlas, NULL, TRUE);
    InvalidateRect(g_prev, NULL, TRUE);
}

static void font_title(void)
{
    char title[MAX_PATH + 64];
    const char *name = strrchr(g_doc.srcPath, '\\');
    name = name ? name + 1 : g_doc.srcPath;
    snprintf(title, sizeof(title), "%s%sHaegemonia Font Editor", name, *name ? "  -  " : "");
    SetWindowText(g_main, title);
}

static int CALLBACK EnumFamProc(const LOGFONTA *lf, const TEXTMETRICA *tm, DWORD type, LPARAM lParam)
{
    HWND cb = (HWND)lParam;
    char last[128];
    (void)tm; (void)type;
    if (!lf) return 1;
    if (SendMessage(cb, CB_GETCOUNT, 0, 0) > 0) {
        SendMessage(cb, CB_GETLBTEXT, SendMessage(cb, CB_GETCOUNT, 0, 0) - 1, (LPARAM)last);
        if (strcmp(last, lf->lfFaceName) == 0) return 1;
    }
    SendMessage(cb, CB_ADDSTRING, 0, (LPARAM)lf->lfFaceName);
    return 1;
}

static void fill_font_combo(void)
{
    HWND cb = g_ctl[ID_FONTCOMBO];
    LOGFONTA lf;
    HDC dc = GetDC(NULL);
    memset(&lf, 0, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    strcpy(lf.lfFaceName, "");
    EnumFontFamiliesExA(dc, &lf, (FONTENUMPROCA)EnumFamProc, (LPARAM)cb, 0);
    ReleaseDC(NULL, dc);
    if (SendMessage(cb, CB_GETCOUNT, 0, 0) > 0) {
        SendMessage(cb, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)"Arial");
        if (SendMessage(cb, CB_GETCURSEL, 0, 0) < 0) SendMessage(cb, CB_SETCURSEL, 0, 0);
    }
}

static void do_open(void)
{
    OPENFILENAMEA ofn;
    char path[MAX_PATH] = "";
    char err[256] = "";
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "CHR font metrics (*.chr)\0*.chr\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameA(&ofn)) return;
    ChrDoc next;
    doc_init(&next);
    if (!chr_load(&next, path, err, sizeof(err))) {
        doc_free(&next);
        MessageBox(g_main, err, "Load failed", MB_ICONERROR);
        SetStatus("load failed: %s", err);
        return;
    }
    doc_free(&g_doc);
    g_doc = next;
    g_undo_n = 0;
    refresh_all();
    font_title();
    SetStatus("%s%s", g_doc.srcPath, err[0] ? " (partial)" : "");
    if (err[0]) MessageBox(g_main, err, "Load warning", MB_ICONWARNING);
    SetFocus(g_atlas);
}

static void track_saved_path(const char *path)
{
    const char *p, *q, *s;
    size_t dn;
    strncpy(g_doc.srcPath, path, MAX_PATH - 1);
    g_doc.srcPath[MAX_PATH - 1] = 0;
    p = strrchr(path, '\\');
    q = strrchr(path, '/');
    s = p > q ? p : q;
    if (!s) { strcpy(g_doc.srcDir, "."); return; }
    dn = (size_t)(s - path);
    if (dn == 0) { strcpy(g_doc.srcDir, "\\"); return; }
    if (dn >= MAX_PATH) dn = MAX_PATH - 1;
    memcpy(g_doc.srcDir, path, dn);
    g_doc.srcDir[dn] = 0;
}

static void do_save_chr(void)
{
    OPENFILENAMEA ofn;
    char path[MAX_PATH];
    char err[256];
    snprintf(path, sizeof(path), "%s", g_doc.srcPath[0] ? g_doc.srcPath : "font.chr");
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "CHR font metrics (*.chr)\0*.chr\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.lpstrDefExt = "chr";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameA(&ofn)) return;
    if (!chr_save(&g_doc, path, err, sizeof(err))) {
        MessageBox(g_main, err, "Save failed", MB_ICONERROR);
        return;
    }
    track_saved_path(path);
    font_title();
    SetStatus("saved %s", path);
}

static void do_save_tga(void)
{
    OPENFILENAMEA ofn;
    char path[MAX_PATH];
    char err[256];
    if (g_doc.curImg >= (int)g_doc.nameCount) { SetStatus("no atlas page"); return; }
    if (!g_doc.srcDir[0]) strcpy(g_doc.srcDir, ".");
    snprintf(path, sizeof(path), "%s\\%s", g_doc.srcDir, g_doc.names[g_doc.curImg]);
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "TGA image (*.tga)\0*.tga\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = sizeof(path);
    ofn.lpstrDefExt = "tga";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameA(&ofn)) return;
    if (!chr_save_tga(&g_doc, g_doc.curImg, path, err, sizeof(err))) {
        MessageBox(g_main, err, "Save failed", MB_ICONERROR);
        return;
    }
    SetStatus("saved %s", path);
}

static void backup_if_needed(const char *path)
{
    char bak[MAX_PATH];
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return;
    snprintf(bak, sizeof(bak), "%s.bakMOD", path);
    if (GetFileAttributesA(bak) == INVALID_FILE_ATTRIBUTES) CopyFileA(path, bak, TRUE);
}

static void do_export(void)
{
    char msg[768];
    int i, n = 0;
    if (!g_doc.srcDir[0] || !g_doc.srcPath[0]) { SetStatus("open or save a .chr first (export goes to its folder)"); return; }
    if (!g_doc.nameCount) { SetStatus("nothing to export"); return; }
    n += snprintf(msg + n, sizeof(msg) - n, "Export to the folder of the loaded font?\n\n%s\n\nFiles:\n  %s\n",
                  g_doc.srcDir, g_doc.srcPath);
    for (i = 0; i < (int)g_doc.nameCount && g_doc.imgLoaded[i]; i++) {
        n += snprintf(msg + n, sizeof(msg) - n, "  %s\\%s\n", g_doc.srcDir, g_doc.names[i]);
    }
    n += snprintf(msg + n, sizeof(msg) - n, "\nExisting files are backed up as .bakMOD.");
    if (MessageBox(g_main, msg, "Export to game folder", MB_YESNO | MB_ICONWARNING) != IDYES) return;
    backup_if_needed(g_doc.srcPath);
    for (i = 0; i < (int)g_doc.nameCount && g_doc.imgLoaded[i]; i++) {
        char p[MAX_PATH];
        snprintf(p, sizeof(p), "%s\\%s", g_doc.srcDir, g_doc.names[i]);
        backup_if_needed(p);
    }
    {
        char err[256];
        if (!chr_save(&g_doc, g_doc.srcPath, err, sizeof(err))) {
            MessageBox(g_main, err, "Export failed", MB_ICONERROR);
            return;
        }
        for (i = 0; i < (int)g_doc.nameCount && g_doc.imgLoaded[i]; i++) {
            char p[MAX_PATH];
            snprintf(p, sizeof(p), "%s\\%s", g_doc.srcDir, g_doc.names[i]);
            if (!chr_save_tga(&g_doc, i, p, err, sizeof(err))) {
                MessageBox(g_main, err, "Export failed", MB_ICONERROR);
                return;
            }
        }
    }
    SetStatus("exported to %s", g_doc.srcDir);
}

static void do_apply_header(void)
{
    uint32_t cw = (uint32_t)max(1, get_int(ID_CELLW));
    uint32_t ch = (uint32_t)max(1, get_int(ID_CELLH));
    uint32_t first = (uint32_t)max(0, get_int(ID_FIRST));
    uint32_t count = (uint32_t)max(0, get_int(ID_COUNT));
    if (count != g_doc.recordCount) {
        GlyphRec *ng = realloc(g_doc.glyphs, (count ? count : 1) * sizeof(GlyphRec));
        if (!ng && count) { SetStatus("oom"); return; }
        g_doc.glyphs = ng;
        if (count > g_doc.recordCount) memset(g_doc.glyphs + g_doc.recordCount, 0, (count - g_doc.recordCount) * sizeof(GlyphRec));
        g_doc.recordCount = count;
    }
    g_doc.cellW = cw;
    g_doc.cellH = ch;
    g_doc.firstChar = first;
    if (g_doc.sel >= (int)count) g_doc.sel = count ? (int)count - 1 : -1;
    refresh_all();
    SetStatus("header applied: cell %ux%u, chars %u..%u (%u glyphs)", cw, ch, first, first + count, count);
}

static void do_apply_glyph(void)
{
    GlyphRec *g;
    int s = g_doc.sel;
    if (s < 0 || s >= (int)g_doc.recordCount) { SetStatus("select a glyph first"); return; }
    g = &g_doc.glyphs[s];
    g->X = (uint16_t)max(0, get_int(ID_GX));
    g->u0 = (uint16_t)max(0, get_int(ID_GU0));
    g->v0 = (uint16_t)max(0, get_int(ID_GV0));
    g->u1 = (uint16_t)max(0, get_int(ID_GU1));
    g->v1 = (uint16_t)max(0, get_int(ID_GV1));
    if ((int)g->X < (int)g_doc.nameCount && g_doc.imgLoaded[g->X]) {
        if (g->u1 > g_doc.imgW[g->X]) g->u1 = (uint16_t)g_doc.imgW[g->X];
        if (g->v1 > g_doc.imgH[g->X]) g->v1 = (uint16_t)g_doc.imgH[g->X];
        if (g->u0 > g->u1) g->u0 = g->u1;
        if (g->v0 > g->v1) g->v0 = g->v1;
    }
    g_doc.curImg = g->X;
    fill_img_combo();
    update_glyph_fields();
    InvalidateRect(g_atlas, NULL, TRUE);
    InvalidateRect(g_prev, NULL, TRUE);
}

static void do_apply_names(void)
{
    char b[512];
    char *p, *ctx = NULL;
    int n = 0;
    GetWindowText(g_ctl[ID_NAMES], b, sizeof(b));
    p = strtok_s(b, ",;", &ctx);
    while (p && n < MAX_IMG) {
        while (*p == ' ') p++;
        if (*p) {
            strncpy(g_doc.names[n], p, 63);
            g_doc.names[n][63] = 0;
            n++;
        }
        p = strtok_s(NULL, ",;", &ctx);
    }
    g_doc.nameCount = n;
    if (g_doc.curImg >= n) g_doc.curImg = n ? n - 1 : 0;
    fill_img_combo();
    SetStatus("names: %d", n);
}

static void do_build(void)
{
    GenParams gp;
    char err[256];
    char fam[128];
    int scIdx;
    GetWindowText(g_ctl[ID_FONTCOMBO], fam, sizeof(fam));
    if (!fam[0]) { SetStatus("pick a font family first"); return; }
    memset(&gp, 0, sizeof(gp));
    strncpy(gp.family, fam, sizeof(gp.family) - 1);
    gp.designPx = get_int(ID_SIZE);
    if (gp.designPx <= 0) gp.designPx = 10;
    gp.bold = SendMessage(g_ctl[ID_BOLD], BM_GETCHECK, 0, 0) == BST_CHECKED;
    gp.italic = SendMessage(g_ctl[ID_ITAL], BM_GETCHECK, 0, 0) == BST_CHECKED;
    gp.hpad = get_int(ID_PADH);
    gp.vpad = get_int(ID_PADV);
    if (gp.hpad < 0) gp.hpad = 0;
    if (gp.vpad < 0) gp.vpad = 0;
    gp.cellH = get_int(ID_CELLH2);
    scIdx = (int)SendMessage(g_ctl[ID_SCALECOMBO], CB_GETCURSEL, 0, 0);
    gp.S = (scIdx == 0) ? 1.0f : (scIdx == 1) ? 2.0f : 4.0f;
    gp.firstChar = max(0, get_int(ID_FIRST));
    gp.count = get_int(ID_COUNT);
    if (gp.count <= 0) gp.count = 222;
    if (!gen_build(&g_doc, &gp, err, sizeof(err))) {
        MessageBox(g_main, err, "Build failed", MB_ICONERROR);
        return;
    }
    g_undo_n = 0;
    refresh_all();
    font_title();
    SetStatus("built %s: %d glyphs, %d page(s) %dx%d, cell %ux%u, S=%.0f", fam, (int)g_doc.recordCount,
              (int)g_doc.nameCount, (int)g_doc.imgW[0], (int)g_doc.imgH[0],
              (int)g_doc.cellW, (int)g_doc.cellH, g_doc.S);
}

static float atlas_zoom(HWND hw, float *ox, float *oy)
{
    RECT rc;
    int iw, ih;
    float z;
    int sx = 0, sy = 0;
    SCROLLINFO si;
    GetClientRect(hw, &rc);
    si.cbSize = sizeof(si);
    si.fMask = SIF_POS;
    if (GetScrollInfo(hw, SB_HORZ, &si)) sx = si.nPos;
    if (GetScrollInfo(hw, SB_VERT, &si)) sy = si.nPos;
    z = g_ztab[g_zoomIdx];
    if (g_doc.curImg < (int)g_doc.nameCount && g_doc.imgLoaded[g_doc.curImg]) {
        float dw, dh;
        iw = (int)g_doc.imgW[g_doc.curImg];
        ih = (int)g_doc.imgH[g_doc.curImg];
        if (z <= 0.0f) {
            z = min((float)(rc.right - 10) / iw, (float)(rc.bottom - 10) / ih);
            if (z <= 0.0f) z = 0.1f;
        }
        dw = iw * z;
        dh = ih * z;
        *ox = (dw < rc.right) ? (rc.right - dw) * 0.5f : (float)(-sx);
        *oy = (dh < rc.bottom) ? (rc.bottom - dh) * 0.5f : (float)(-sy);
    } else {
        z = 1.0f;
        *ox = *oy = 8.0f;
    }
    return z;
}

static void get_scroll(int *sx, int *sy)
{
    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask = SIF_POS;
    GetScrollInfo(g_atlas, SB_HORZ, &si);
    *sx = si.nPos;
    GetScrollInfo(g_atlas, SB_VERT, &si);
    *sy = si.nPos;
}

static void set_bar(int bar, int content, int page, int pos)
{
    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_ALL | SIF_DISABLENOSCROLL;
    si.nMin = 0;
    si.nMax = max(content, 1);
    si.nPage = page;
    si.nPos = max(0, min(pos, max(0, content - page)));
    SetScrollInfo(g_atlas, bar, &si, FALSE);
}

static void update_scroll(void)
{
    RECT rc;
    float z, ox, oy;
    int iw = 0, ih = 0, sx, sy;
    if (!g_atlas) return;
    GetClientRect(g_atlas, &rc);
    z = atlas_zoom(g_atlas, &ox, &oy);
    if (g_doc.curImg < (int)g_doc.nameCount && g_doc.imgLoaded[g_doc.curImg]) {
        iw = (int)(g_doc.imgW[g_doc.curImg] * z + 0.5f);
        ih = (int)(g_doc.imgH[g_doc.curImg] * z + 0.5f);
    }
    get_scroll(&sx, &sy);
    set_bar(SB_HORZ, iw, rc.right, sx);
    set_bar(SB_VERT, ih, rc.bottom, sy);
}

static void zoom_at(int wheel, int mx, int my)
{
    int old = g_zoomIdx, nz = old;
    RECT rc;
    float z0, z1, ox, oy;
    int iw, ih;
    if (wheel > 0) { if (nz < 8) nz++; }
    else { if (nz > 0) nz--; }
    if (nz == old) return;
    z0 = atlas_zoom(g_atlas, &ox, &oy);
    {
        float imgX = (mx - ox) / z0;
        float imgY = (my - oy) / z0;
        g_zoomIdx = nz;
        z1 = atlas_zoom(g_atlas, &ox, &oy);
        GetClientRect(g_atlas, &rc);
        if (g_doc.curImg < (int)g_doc.nameCount && g_doc.imgLoaded[g_doc.curImg]) {
            iw = (int)(g_doc.imgW[g_doc.curImg] * z1 + 0.5f);
            ih = (int)(g_doc.imgH[g_doc.curImg] * z1 + 0.5f);
            set_bar(SB_HORZ, iw, rc.right, (int)(imgX * z1 - mx + 0.5f));
            set_bar(SB_VERT, ih, rc.bottom, (int)(imgY * z1 - my + 0.5f));
            SetStatus("Atlas: %.2gx    |    %d x %d px    |    View: %ld x %ld px", z1, iw, ih, rc.right, rc.bottom);
        }
    }
    update_scroll();
    SendMessage(g_ctl[ID_ZOOMCOMBO], CB_SETCURSEL, nz, 0);
    InvalidateRect(g_atlas, NULL, TRUE);
}

static void empty_hint(HDC dc, HWND hw, const char *heading, const char *hint)
{
    RECT rc;
    GetClientRect(hw, &rc);
    int mid = rc.bottom / 2;
    HGDIOBJ old = SelectObject(dc, g_headingFont);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(221, 231, 245));
    rc.top = mid - g_line - 6; rc.bottom = mid - 2;
    DrawTextA(dc, heading, -1, &rc, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, g_uiFont);
    SetTextColor(dc, RGB(160, 179, 203));
    rc.top = mid + 2; rc.bottom = mid + g_line + 6;
    DrawTextA(dc, hint, -1, &rc, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

static void paint_atlas(HWND hw)
{
    PAINTSTRUCT ps;
    HDC dc;
    float z, ox, oy;
    int i;
    HBRUSH br;
    update_scroll();
    dc = BeginPaint(hw, &ps);
    br = CreateSolidBrush(ATLAS_BG);
    FillRect(dc, &ps.rcPaint, br);
    DeleteObject(br);
    z = atlas_zoom(hw, &ox, &oy);
    if (g_doc.curImg < (int)g_doc.nameCount && g_doc.imgLoaded[g_doc.curImg] && g_doc.pix[g_doc.curImg]) {
        int iw = (int)g_doc.imgW[g_doc.curImg];
        int ih = (int)g_doc.imgH[g_doc.curImg];
        int dw = (int)(iw * z + 0.5f), dh = (int)(ih * z + 0.5f);
        BITMAPINFO bi;
        void *pv = NULL;
        HBITMAP dib;
        HDC mem;
        HGDIOBJ os;
        BLENDFUNCTION bf;
        memset(&bi, 0, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = iw;
        bi.bmiHeader.biHeight = -ih;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &pv, NULL, 0);
        mem = CreateCompatibleDC(dc);
        os = SelectObject(mem, dib);
        memcpy(pv, g_doc.prem[g_doc.curImg], (size_t)iw * ih * 4);
        GdiFlush();
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat = AC_SRC_ALPHA;
        AlphaBlend(dc, (int)ox, (int)oy, dw, dh, mem, 0, 0, iw, ih, bf);
        SelectObject(mem, os);
        DeleteDC(mem);
        DeleteObject(dib);
        /* Paint the selection last so neighboring glyphs cannot obscure its handles. */
        for (i = 0; i <= (int)g_doc.recordCount; i++) {
            int selected = i == (int)g_doc.recordCount;
            if (selected && (g_doc.sel < 0 || g_doc.sel >= i)) break;
            if (!selected && i == g_doc.sel) continue;
            GlyphRec *g = &g_doc.glyphs[selected ? g_doc.sel : i];
            int x0, y0, x1, y1;
            HPEN pen;
            HGDIOBJ op;
            if (g->X != g_doc.curImg) continue;
            x0 = (int)(ox + g->u0 * z);
            y0 = (int)(oy + g->v0 * z);
            x1 = (int)(ox + g->u1 * z);
            y1 = (int)(oy + g->v1 * z);
            pen = CreatePen(PS_SOLID, selected ? 2 : 1, selected ? RGB(255, 194, 80) : RGB(71, 110, 145));
            op = SelectObject(dc, pen);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, x0, y0, x1, y1);
            SelectObject(dc, op);
            DeleteObject(pen);
            if (selected) {
                HBRUSH cb2 = CreateSolidBrush(RGB(255, 222, 139));
                RECT r2;
                r2.left = x0 - 3; r2.top = y0 - 3; r2.right = x0 + 3; r2.bottom = y0 + 3;
                FillRect(dc, &r2, cb2);
                r2.left = x1 - 3; r2.right = x1 + 3;
                FillRect(dc, &r2, cb2);
                r2.top = y1 - 3; r2.bottom = y1 + 3;
                FillRect(dc, &r2, cb2);
                r2.left = x0 - 3; r2.right = x0 + 3;
                FillRect(dc, &r2, cb2);
                DeleteObject(cb2);
            }
        }
    } else {
        empty_hint(dc, hw, "Font atlas", g_doc.nameCount ? "Image unavailable. Check the page name and folder."
                   : "Open a CHR file or build a font from the right panel.");
    }
    EndPaint(hw, &ps);
}

static int hit_glyph(int mx, int my, int tol, int *corner)
{
    float z, ox, oy;
    int i;
    z = atlas_zoom(g_atlas, &ox, &oy);
    *corner = 0;
    for (i = (int)g_doc.recordCount - 1; i >= 0; i--) {
        GlyphRec *g = &g_doc.glyphs[i];
        float x0, y0, x1, y1;
        if (g->X != g_doc.curImg) continue;
        x0 = ox + g->u0 * z;
        y0 = oy + g->v0 * z;
        x1 = ox + g->u1 * z;
        y1 = oy + g->v1 * z;
        if (i == g_doc.sel) {
            if (mx >= x1 - tol && mx <= x1 + tol && my >= y1 - tol && my <= y1 + tol) { *corner = 1; return i; }
            if (mx >= x0 - tol && mx <= x0 + tol && my >= y1 - tol && my <= y1 + tol) { *corner = 2; return i; }
            if (mx >= x1 - tol && mx <= x1 + tol && my >= y0 - tol && my <= y0 + tol) { *corner = 3; return i; }
            if (mx >= x0 - tol && mx <= x0 + tol && my >= y0 - tol && my <= y0 + tol) { *corner = 4; return i; }
            if (mx >= x1 - tol && mx <= x1 + tol && my >= y0 - tol && my <= y1 + tol) { *corner = 5; return i; }
            if (mx >= x0 - tol && mx <= x0 + tol && my >= y0 - tol && my <= y1 + tol) { *corner = 6; return i; }
            if (my >= y1 - tol && my <= y1 + tol && mx >= x0 - tol && mx <= x1 + tol) { *corner = 7; return i; }
            if (my >= y0 - tol && my <= y0 + tol && mx >= x0 - tol && mx <= x1 + tol) { *corner = 8; return i; }
        }
        if (mx >= x0 - tol && mx <= x1 + tol && my >= y0 - tol && my <= y1 + tol) return i;
    }
    return -1;
}

static void atlas_mouse(LPARAM lParam, int down, int up)
{
    int mx = GET_X_LPARAM(lParam), my = GET_Y_LPARAM(lParam);
    if (up) {
        if (g_drag) {
            GlyphRec *g = &g_doc.glyphs[g_doc.sel];
            GlyphRec before;
            before.X = g->X;
            before.u0 = g_origU0;
            before.v0 = g_origV0;
            before.u1 = g_origU1;
            before.v1 = g_origV1;
            undo_push(g_doc.sel, &before, g, 0);
            g_drag = 0;
            update_glyph_fields();
            InvalidateRect(g_atlas, NULL, TRUE);
            InvalidateRect(g_prev, NULL, TRUE);
            SetStatus("glyph rect edited (Ctrl+Z to undo)");
        }
        return;
    }
    if (down) {
        int corner = 0;
        int hit = hit_glyph(mx, my, 6, &corner);
        g_drag = 0;
        if (hit >= 0) {
            g_doc.sel = hit;
            g_doc.curImg = g_doc.glyphs[hit].X;
            fill_img_combo();
            update_glyph_fields();
            g_origU0 = g_doc.glyphs[hit].u0;
            g_origV0 = g_doc.glyphs[hit].v0;
            g_origU1 = g_doc.glyphs[hit].u1;
            g_origV1 = g_doc.glyphs[hit].v1;
            g_dragX0 = mx;
            g_dragY0 = my;
            g_drag = corner ? corner : 1;
            SetCapture(g_atlas);
            InvalidateRect(g_atlas, NULL, TRUE);
        }
    } else {
        if (g_drag) {
            float z, ox, oy;
            GlyphRec *g = &g_doc.glyphs[g_doc.sel];
            int dx = (int)((mx - g_dragX0) / atlas_zoom(g_atlas, &ox, &oy));
            int dy = (int)((my - g_dragY0) / atlas_zoom(g_atlas, &ox, &oy));
            int minw = 1;
            (void)z;
            if (g_drag == 1) {
                g->u0 = (uint16_t)max(0, g_origU0 + dx);
                g->v0 = (uint16_t)max(0, g_origV0 + dy);
                g->u1 = (uint16_t)max(g->u0 + minw, g_origU1 + dx);
                g->v1 = (uint16_t)max(g->v0 + minw, g_origV1 + dy);
            } else if (g_drag == 4) {
                g->u0 = (uint16_t)max(0, g_origU0 + dx);
                g->v0 = (uint16_t)max(0, g_origV0 + dy);
            } else if (g_drag == 3) {
                g->u1 = (uint16_t)max(g->u0 + minw, g_origU1 + dx);
                g->v0 = (uint16_t)max(0, g_origV0 + dy);
            } else if (g_drag == 2) {
                g->u0 = (uint16_t)max(0, g_origU0 + dx);
                g->v1 = (uint16_t)max(g->v0 + minw, g_origV1 + dy);
            } else if (g_drag == 5) {
                g->u1 = (uint16_t)max(g->u0 + minw, g_origU1 + dx);
            } else if (g_drag == 6) {
                g->u0 = (uint16_t)max(0, min((int)g->u1 - minw, g_origU0 + dx));
            } else if (g_drag == 7) {
                g->v1 = (uint16_t)max(g->v0 + minw, g_origV1 + dy);
            } else if (g_drag == 8) {
                g->v0 = (uint16_t)max(0, min((int)g->v1 - minw, g_origV0 + dy));
            } else {
                g->u1 = (uint16_t)max(g->u0 + minw, g_origU1 + dx);
                g->v1 = (uint16_t)max(g->v0 + minw, g_origV1 + dy);
            }
            update_glyph_fields();
            InvalidateRect(g_atlas, NULL, TRUE);
            InvalidateRect(g_prev, NULL, TRUE);
        }
    }
}

static void atlas_key(WPARAM w)
{
    GlyphRec *g;
    GlyphRec before;
    int s = g_doc.sel;
    int n = (GetKeyState(VK_SHIFT) & 0x8000) ? 5 : 1;
    if (s < 0 || s >= (int)g_doc.recordCount) return;
    g = &g_doc.glyphs[s];
    before = *g;
    switch (w) {
    case VK_LEFT:  if (g->u0 >= n) { g->u0 -= n; g->u1 -= n; } break;
    case VK_RIGHT: g->u0 += n; g->u1 += n; break;
    case VK_UP:    if (g->v0 >= n) { g->v0 -= n; g->v1 -= n; } break;
    case VK_DOWN:  g->v0 += n; g->v1 += n; break;
    case VK_PRIOR: if (s > 0) g_doc.sel = s - 1; break;
    case VK_NEXT:  if (s < (int)g_doc.recordCount - 1) g_doc.sel = s + 1; break;
    }
    if (w == VK_LEFT || w == VK_RIGHT || w == VK_UP || w == VK_DOWN) {
        if (g_undo_n > 0 && g_undo[g_undo_n - 1].idx == s && g_undo[g_undo_n - 1].nudge) {
            g_undo[g_undo_n - 1].after = *g;
        } else {
            undo_push(s, &before, g, 1);
        }
    }
    update_glyph_fields();
    InvalidateRect(g_atlas, NULL, TRUE);
    InvalidateRect(g_prev, NULL, TRUE);
}

static LRESULT CALLBACK AtlasProc(HWND hw, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg) {
    case WM_PAINT:
        paint_atlas(hw);
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hw);
        atlas_mouse(l, 1, 0);
        return 0;
    case WM_LBUTTONUP:
        atlas_mouse(l, 0, 1);
        ReleaseCapture();
        return 0;
    case WM_MOUSEMOVE:
        atlas_mouse(l, 0, 0);
        return 0;
    case WM_KEYDOWN:
        if ((GetKeyState(VK_CONTROL) & 0x8000) && w == 'Z') {
            undo_pop();
            return 0;
        }
        atlas_key(w);
        return 0;
    case WM_MOUSEWHEEL: {
        POINT pt;
        RECT rc;
        int d = GET_WHEEL_DELTA_WPARAM(w);
        pt.x = GET_X_LPARAM(l);
        pt.y = GET_Y_LPARAM(l);
        ScreenToClient(hw, &pt);
        GetClientRect(hw, &rc);
        if (pt.x >= 0 && pt.x < rc.right && pt.y >= 0 && pt.y < rc.bottom)
            zoom_at(d, pt.x, pt.y);
        return 0;
    }
    case WM_VSCROLL:
    case WM_HSCROLL: {
        SCROLLINFO si;
        int pos, page, maxp;
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(hw, (msg == WM_VSCROLL) ? SB_VERT : SB_HORZ, &si);
        pos = si.nPos;
        page = si.nPage;
        switch (LOWORD(w)) {
        case SB_LINEUP: pos -= 20; break;
        case SB_LINEDOWN: pos += 20; break;
        case SB_PAGEUP: pos -= page; break;
        case SB_PAGEDOWN: pos += page; break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = si.nMax; break;
        }
        maxp = si.nMax - (int)si.nPage;
        if (pos < 0) pos = 0;
        if (pos > maxp) pos = maxp;
        if (pos != si.nPos) {
            si.fMask = SIF_POS;
            si.nPos = pos;
            SetScrollInfo(hw, (msg == WM_VSCROLL) ? SB_VERT : SB_HORZ, &si, FALSE);
            InvalidateRect(hw, NULL, TRUE);
        }
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) {
            POINT pt;
            int corner = 0;
            int hit;
            LPCSTR cur = IDC_CROSS;
            GetCursorPos(&pt);
            ScreenToClient(hw, &pt);
            hit = hit_glyph(pt.x, pt.y, 6, &corner);
            if (hit >= 0) {
                if (corner == 5 || corner == 6) cur = IDC_SIZEWE;
                else if (corner == 7 || corner == 8) cur = IDC_SIZENS;
                else if (corner == 1 || corner == 4) cur = IDC_SIZENWSE;
                else if (corner == 2 || corner == 3) cur = IDC_SIZENESW;
                else cur = IDC_SIZEALL;
            }
            SetCursor(LoadCursor(NULL, cur));
            return TRUE;
        }
        break;
    }
    return DefWindowProc(hw, msg, w, l);
}

static void paint_preview(HWND hw)
{
    PAINTSTRUCT ps;
    RECT rc;
    HDC dc = BeginPaint(hw, &ps);
    char sample[512];
    int i, n;
    float z = (float)g_prevScale;
    int x = 8, y = 8;
    int lineH = (int)(g_doc.cellH * z);
    HBRUSH br = CreateSolidBrush(PREVIEW_BG);
    HDC pages[MAX_IMG] = {0};
    HBITMAP bitmaps[MAX_IMG] = {0};
    FillRect(dc, &ps.rcPaint, br);
    DeleteObject(br);
    if (lineH < 4) lineH = 4;
    GetClientRect(hw, &rc);
    if (!g_doc.recordCount) {
        empty_hint(dc, hw, "Live preview", "Your sample text will appear here.");
        EndPaint(hw, &ps);
        return;
    }
    GetWindowText(g_ctl[ID_SAMPLE], sample, sizeof(sample));
    if (!sample[0]) strcpy(sample, "The quick brown fox 0123456789");
    n = (int)strlen(sample);
    for (i = 0; i < n; i++) {
        int c = (unsigned char)sample[i];
        int idx, page, sw, sh, dw, dh;
        GlyphRec *g;
        if (c == '\r') continue;
        if (c == '\n') { x = 8; y += lineH; continue; }
        idx = c - (int)g_doc.firstChar;
        if (idx < 0 || idx >= (int)g_doc.recordCount) { x += (int)(g_doc.cellW * z); continue; }
        g = &g_doc.glyphs[idx];
        page = g->X;
        sw = g->u1 - g->u0;
        sh = g->v1 - g->v0;
        dw = (int)((sw / g_doc.S + 1.0f) * z + 0.5f);
        dh = (int)(sh * z / g_doc.S + 0.5f);
        if (x + dw > rc.right - 8) { x = 8; y += lineH; }
        if (y >= rc.bottom) break;
        if (page < (int)g_doc.nameCount && g_doc.imgLoaded[page] && g_doc.prem[page] && sw > 0 && sh > 0) {
            /* A sample often uses the same multi-megabyte page for every glyph. */
            if (!pages[page]) {
                int iw = (int)g_doc.imgW[page], ih = (int)g_doc.imgH[page];
                BITMAPINFO bi = {0};
                void *pv = NULL;
                bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi.bmiHeader.biWidth = iw;
                bi.bmiHeader.biHeight = -ih;
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                bi.bmiHeader.biCompression = BI_RGB;
                pages[page] = CreateCompatibleDC(dc);
                bitmaps[page] = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &pv, NULL, 0);
                if (!pages[page] || !bitmaps[page] || !pv) break;
                memcpy(pv, g_doc.prem[page], (size_t)iw * ih * 4);
                SelectObject(pages[page], bitmaps[page]);
            }
            BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            AlphaBlend(dc, x, y, dw, dh, pages[page], g->u0, g->v0, sw, sh, bf);
        }
        x += dw;
    }
    for (i = 0; i < MAX_IMG; i++) {
        if (pages[i]) DeleteDC(pages[i]);
        if (bitmaps[i]) DeleteObject(bitmaps[i]);
    }
    EndPaint(hw, &ps);
}

static LRESULT CALLBACK PrevProc(HWND hw, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg) {
    case WM_PAINT:
        paint_preview(hw);
        return 0;
    }
    return DefWindowProc(hw, msg, w, l);
}

static int text_width(const char *text, HFONT font)
{
    SIZE size = {0};
    HDC dc = GetDC(g_main);
    HGDIOBJ old = SelectObject(dc, font);
    GetTextExtentPoint32A(dc, text, (int)strlen(text), &size);
    SelectObject(dc, old);
    ReleaseDC(g_main, dc);
    return size.cx;
}

static int section(const char *title, int y, int width)
{
    int x = PANEL_MARGIN, labelWidth = text_width(title, g_headingFont) + 8;
    HWND heading = MakeLabel(g_panel, title, x, y, labelWidth, g_row);
    SendMessage(heading, WM_SETFONT, (WPARAM)g_headingFont, TRUE);
    CreateWindow("STATIC", "", WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
                 x + labelWidth, y + g_row / 2, max(1, width - labelWidth), 2, g_panel, NULL, NULL, NULL);
    return y + g_row + 6;
}

static void field(int id, const char *label, int x, int y, int width)
{
    MakeLabel(g_panel, label, x, y, width, g_line + 2);
    g_ctl[id] = MakeEdit(g_panel, id, x, y + g_line + 5, width, g_row);
}

static void make_inspector(void)
{
    const char *metrics[] = { "Cell W", "Cell H", "First char", "Count" };
    const char *coords[] = { "Page", "Left", "Top", "Right", "Bottom" };
    int x = PANEL_MARGIN, gap = 8;
    int width = g_panelWidth - 2 * x - GetSystemMetrics(SM_CXVSCROLL);
    int row = g_line + 5 + g_row + gap, col, i;
    int y = section("Font metrics", 8, width);
    int apply = max(70, text_width("Apply", g_uiFont) + 24);
    field(ID_NAMES, "Atlas files (comma-separated)", x, y, width - apply - gap);
    g_ctl[ID_NAMESOK] = MakeButton(g_panel, "Apply", ID_NAMESOK, x + width - apply, y + g_line + 5, apply, g_row);
    y += row;
    col = (width + gap) / 4;
    for (i = 0; i < 4; i++) field(ID_CELLW + i, metrics[i], x + i * col, y, col - gap);
    y += row;
    g_ctl[ID_HDRAPPLY] = MakeButton(g_panel, "Apply metrics", ID_HDRAPPLY, x, y, width, g_row + 2);

    y = section("Selected glyph", y + g_row + 20, width);
    g_ctl[ID_SELINFO] = MakeLabel(g_panel, "", x, y, width, g_line + 4);
    y += g_line + 12;
    col = (width + gap) / 5;
    for (i = 0; i < 5; i++) field(ID_GX + i, coords[i], x + i * col, y, col - gap);
    y += row;
    g_ctl[ID_GLYPHAPPLY] = MakeButton(g_panel, "Apply glyph", ID_GLYPHAPPLY, x, y, width, g_row + 2);
    y += g_row + 10;
    MakeLabel(g_panel, "Drag edges to resize. Arrows nudge.", x, y, width, g_line + 3);
    y += g_line + 4;
    MakeLabel(g_panel, "PgUp / PgDn: select     Ctrl+Z: undo", x, y, width, g_line + 3);

    y = section("Generate font", y + g_line + 20, width);
    g_ctl[ID_FONTCOMBO] = MakeCombo(g_panel, ID_FONTCOMBO, x, y, width, 400, 1);
    y += g_row + 10;
    col = (width + gap) / 4;
    field(ID_SIZE, "Size (px)", x, y, col - gap);
    MakeLabel(g_panel, "Scale", x + col, y, col - gap, g_line + 2);
    g_ctl[ID_SCALECOMBO] = MakeCombo(g_panel, ID_SCALECOMBO, x + col, y + g_line + 5, col - gap, 200, 1);
    g_ctl[ID_BOLD] = MakeCheck(g_panel, "Bold", ID_BOLD, x + 2 * col, y + g_line + 5, col - gap, g_row);
    g_ctl[ID_ITAL] = MakeCheck(g_panel, "Italic", ID_ITAL, x + 3 * col, y + g_line + 5, col - gap, g_row);
    y += row;
    field(ID_PADH, "Pad X", x, y, col - gap);
    field(ID_PADV, "Pad Y", x + col, y, col - gap);
    field(ID_CELLH2, "Line height (0 = auto)", x + 2 * col, y, width - 2 * col);
    y += row + 4;
    g_ctl[ID_BUILD] = MakeButton(g_panel, "Build font", ID_BUILD, x, y, width, g_row + 6);
    g_panelHeight = y + g_row + 20;
    set_int(ID_SIZE, 10); set_int(ID_PADH, 0); set_int(ID_PADV, 2); set_int(ID_CELLH2, 12);
    update_glyph_fields();
    fill_font_combo();
}

static void scroll_inspector(int pos)
{
    RECT rc;
    SCROLLINFO si = {0};
    GetClientRect(g_panel, &rc);
    pos = max(0, min(pos, g_panelHeight - rc.bottom));
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMax = g_panelHeight - 1;
    si.nPage = rc.bottom;
    si.nPos = pos;
    SetScrollInfo(g_panel, SB_VERT, &si, TRUE);
    if (pos != g_panelScroll) {
        int dy = g_panelScroll - pos;
        g_panelScroll = pos;
        for (HWND c = GetWindow(g_panel, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
            RECT r;
            GetWindowRect(c, &r);
            MapWindowPoints(NULL, g_panel, (POINT *)&r, 2);
            SetWindowPos(c, NULL, r.left, r.top + dy, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE);
        }
        RedrawWindow(g_panel, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

static void layout_children(void)
{
    RECT rc, status;
    int buttons[] = {ID_OPEN, ID_SAVECHR, ID_SAVETGA, ID_EXPORT};
    int x = 8, y = 7, h = g_row + 4;
    if (!g_status || IsIconic(g_main)) return;
    GetClientRect(g_main, &rc);
    SendMessage(g_status, WM_SIZE, 0, 0);
    GetClientRect(g_status, &status);
    int parts[] = {rc.right - max(310, g_line * 16), -1};
    SendMessage(g_status, SB_SETPARTS, 2, (LPARAM)parts);
    for (int i = 0; i < 4; ++i) {
        char text[64];
        GetWindowTextA(g_ctl[buttons[i]], text, sizeof(text));
        int w = text_width(text, g_uiFont) + 28;
        MoveWindow(g_ctl[buttons[i]], x, y, w, h, TRUE);
        x += w + 6;
    }
    int page = text_width("Atlas page", g_uiFont) + 10, zoom = text_width("Zoom", g_uiFont) + 10;
    x += 18;
    if (x + page + zoom + 260 > rc.right) { x = 8; y += h + 6; }
    int list = min(300, rc.right - x - page - zoom - 120);
    MoveWindow(g_pageLabel, x, y, page, h, TRUE);
    MoveWindow(g_ctl[ID_IMGCOMBO], x + page, y + 2, list, 300, TRUE);
    x += page + list + 16;
    MoveWindow(g_zoomLabel, x, y, zoom, h, TRUE);
    MoveWindow(g_ctl[ID_ZOOMCOMBO], x + zoom, y + 2, 90, 300, TRUE);

    int top = y + h + 7, bottom = rc.bottom - status.bottom;
    int left = rc.right - g_panelWidth, width = left - 12;
    int sample = g_line * 2 + 12, preview = min(158, max(70, (bottom - top) / 5));
    int split = bottom - preview - sample - h - 22;
    MoveWindow(g_panel, left, top, g_panelWidth, bottom - top, TRUE);
    scroll_inspector(g_panelScroll);
    MoveWindow(g_atlas, 8, top, width, max(1, split - top), TRUE);
    MoveWindow(g_previewLabel, 8, split + 4, width - 185, h, TRUE);
    MoveWindow(g_previewScaleLabel, left - 180, split + 4, 82, h, TRUE);
    MoveWindow(g_ctl[ID_PREVCOMBO], left - 94, split + 6, 90, 200, TRUE);
    MoveWindow(g_ctl[ID_SAMPLE], 8, split + h + 8, width, sample, TRUE);
    MoveWindow(g_prev, 8, bottom - preview - 6, width, preview, TRUE);
}

static LRESULT CALLBACK PanelProc(HWND hw, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_COMMAND) return SendMessage(g_main, WM_COMMAND, w, l);
    if (msg == WM_MOUSEWHEEL) {
        scroll_inspector(g_panelScroll - MulDiv(GET_WHEEL_DELTA_WPARAM(w), g_row * 3, WHEEL_DELTA));
        return 0;
    }
    if (msg == WM_VSCROLL) {
        SCROLLINFO si = {0};
        si.cbSize = sizeof(si); si.fMask = SIF_ALL;
        GetScrollInfo(hw, SB_VERT, &si);
        int pos = g_panelScroll;
        switch (LOWORD(w)) {
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = g_panelHeight; break;
        case SB_LINEUP: pos -= g_row; break;
        case SB_LINEDOWN: pos += g_row; break;
        case SB_PAGEUP: pos -= si.nPage; break;
        case SB_PAGEDOWN: pos += si.nPage; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos = si.nTrackPos; break;
        }
        scroll_inspector(pos);
        return 0;
    }
    return DefWindowProc(hw, msg, w, l);
}

static LRESULT CALLBACK MainProc(HWND hw, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg) {
    case WM_CREATE: {
        g_main = hw;
        g_atlas = CreateWindow("ChrToolAtlas", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | WS_HSCROLL,
                               0, 0, 100, 100, hw, NULL, NULL, NULL);
        g_prev = CreateWindow("ChrToolPreview", "", WS_CHILD | WS_VISIBLE | WS_BORDER,
                              0, 0, 100, 100, hw, NULL, NULL, NULL);
        g_panel = CreateWindow("ChrToolPanel", "", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL,
                               0, 0, g_panelWidth, 100, hw, NULL, NULL, NULL);
        g_status = CreateWindow(STATUSCLASSNAMEA, "", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                0, 0, 100, g_row, hw, NULL, NULL, NULL);
        SendMessage(g_status, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
        SendMessage(g_status, SB_SETMINHEIGHT, g_line + 5, 0);

        g_ctl[ID_OPEN] = MakeButton(hw, "Open CHR...", ID_OPEN, 0, 0, 0, 0);
        g_ctl[ID_SAVECHR] = MakeButton(hw, "Save CHR...", ID_SAVECHR, 0, 0, 0, 0);
        g_ctl[ID_SAVETGA] = MakeButton(hw, "Save TGA...", ID_SAVETGA, 0, 0, 0, 0);
        g_ctl[ID_EXPORT] = MakeButton(hw, "Export...", ID_EXPORT, 0, 0, 0, 0);
        g_pageLabel = MakeLabel(hw, "Atlas page", 0, 0, 0, 0);
        g_ctl[ID_IMGCOMBO] = MakeCombo(hw, ID_IMGCOMBO, 0, 0, 140, 300, 1);
        g_zoomLabel = MakeLabel(hw, "Zoom", 0, 0, 0, 0);
        g_ctl[ID_ZOOMCOMBO] = MakeCombo(hw, ID_ZOOMCOMBO, 0, 0, 110, 300, 1);
        {
            static const char *zl[9] = { "fit", "1x", "2x", "3x", "4x", "6x", "8x", "12x", "16x" };
            int zi;
            for (zi = 0; zi < 9; zi++) SendMessage(g_ctl[ID_ZOOMCOMBO], CB_ADDSTRING, 0, (LPARAM)zl[zi]);
        }
        SendMessage(g_ctl[ID_ZOOMCOMBO], CB_SETCURSEL, 0, 0);

        make_inspector();
        SendMessage(g_ctl[ID_SCALECOMBO], CB_ADDSTRING, 0, (LPARAM)"1x");
        SendMessage(g_ctl[ID_SCALECOMBO], CB_ADDSTRING, 0, (LPARAM)"2x");
        SendMessage(g_ctl[ID_SCALECOMBO], CB_ADDSTRING, 0, (LPARAM)"4x");
        SendMessage(g_ctl[ID_SCALECOMBO], CB_SETCURSEL, 1, 0);

        g_previewLabel = MakeLabel(hw, "Preview text", 0, 0, 0, 0);
        SendMessage(g_previewLabel, WM_SETFONT, (WPARAM)g_headingFont, TRUE);
        g_previewScaleLabel = MakeLabel(hw, "Scale", 0, 0, 0, 0);
        g_ctl[ID_SAMPLE] = CreateWindow("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP |
                                        ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL,
                                        0, 0, 0, 0, hw, (HMENU)(INT_PTR)ID_SAMPLE, NULL, NULL);
        SendMessage(g_ctl[ID_SAMPLE], WM_SETFONT, (WPARAM)g_uiFont, TRUE);
        SendMessage(g_ctl[ID_SAMPLE], EM_SETLIMITTEXT, 511, 0);
        SetWindowText(g_ctl[ID_SAMPLE], "The quick brown fox jumps over the lazy dog\r\n0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ");
        g_ctl[ID_PREVCOMBO] = MakeCombo(hw, ID_PREVCOMBO, 0, 0, 90, 200, 1);
        SendMessage(g_ctl[ID_PREVCOMBO], CB_ADDSTRING, 0, (LPARAM)"1x");
        SendMessage(g_ctl[ID_PREVCOMBO], CB_ADDSTRING, 0, (LPARAM)"2x");
        SendMessage(g_ctl[ID_PREVCOMBO], CB_ADDSTRING, 0, (LPARAM)"4x");
        SendMessage(g_ctl[ID_PREVCOMBO], CB_SETCURSEL, 1, 0);

        SetStatus("Open a CHR file or choose a system font and click Build font.");
        return 0;
    }
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize = (POINT){g_panelWidth + 410, 540};
        return 0;
    case WM_SIZE:
        layout_children();
        update_scroll();
        InvalidateRect(g_atlas, NULL, TRUE);
        return 0;
    case WM_CTLCOLORLISTBOX:
        if (g_uiFont) SelectObject((HDC)w, g_uiFont);
        return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_OPEN: do_open(); return 0;
        case ID_SAVECHR: do_save_chr(); return 0;
        case ID_SAVETGA: do_save_tga(); return 0;
        case ID_EXPORT: do_export(); return 0;
        case ID_NAMESOK: do_apply_names(); return 0;
        case ID_HDRAPPLY: do_apply_header(); return 0;
        case ID_GLYPHAPPLY: do_apply_glyph(); return 0;
        case ID_BUILD: do_build(); return 0;
        case ID_SAMPLE:
            if (HIWORD(w) == EN_CHANGE) InvalidateRect(g_prev, NULL, FALSE);
            return 0;
        case ID_IMGCOMBO:
            if (HIWORD(w) == CBN_SELCHANGE) {
                g_doc.curImg = (int)SendMessage(g_ctl[ID_IMGCOMBO], CB_GETCURSEL, 0, 0);
                if (g_doc.curImg < 0) g_doc.curImg = 0;
                update_scroll();
                InvalidateRect(g_atlas, NULL, TRUE);
            }
            return 0;
        case ID_ZOOMCOMBO:
            if (HIWORD(w) == CBN_SELCHANGE) {
                g_zoomIdx = (int)SendMessage(g_ctl[ID_ZOOMCOMBO], CB_GETCURSEL, 0, 0);
                if (g_zoomIdx < 0) g_zoomIdx = 0;
                update_scroll();
                InvalidateRect(g_atlas, NULL, TRUE);
            }
            return 0;
        case ID_PREVCOMBO:
            if (HIWORD(w) == CBN_SELCHANGE) {
                static const int psTab[3] = { 1, 2, 4 };
                int ci = (int)SendMessage(g_ctl[ID_PREVCOMBO], CB_GETCURSEL, 0, 0);
                if (ci >= 0 && ci < 3) g_prevScale = psTab[ci];
                InvalidateRect(g_prev, NULL, TRUE);
            }
            return 0;
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hw, msg, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    WNDCLASSA wc;
    MSG msg;
    HWND hw;
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    NONCLIENTMETRICSW metrics = {0};
    LOGFONTW heading = {0};
    TEXTMETRICW text = {0};
    MONITORINFO monitor = {0};
    (void)prev; (void)cmdline;
    InitCommonControlsEx(&icc);
    doc_init(&g_doc);
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        g_uiFont = CreateFontIndirectW(&metrics.lfMessageFont);
    if (!g_uiFont) g_uiFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                         DEFAULT_PITCH, L"Segoe UI");
    if (!g_uiFont) g_uiFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    GetObjectW(g_uiFont, sizeof(heading), &heading);
    heading.lfWeight = FW_BOLD;
    g_headingFont = CreateFontIndirectW(&heading);
    HDC dc = GetDC(NULL);
    HGDIOBJ old = SelectObject(dc, g_uiFont);
    GetTextMetricsW(dc, &text);
    SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    g_line = max(16, text.tmHeight);
    g_row = max(26, g_line + 8);
    g_panelWidth = max(390, min(510, g_line * 19 + 30));

    memset(&wc, 0, sizeof(wc));
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "ChrToolMain";
    RegisterClassA(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = AtlasProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_CROSS);
    wc.lpszClassName = "ChrToolAtlas";
    RegisterClassA(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = PrevProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "ChrToolPreview";
    RegisterClassA(&wc);

    memset(&wc, 0, sizeof(wc));
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = PanelProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "ChrToolPanel";
    RegisterClassA(&wc);

    hw = CreateWindowA("ChrToolMain", "Haegemonia Font Editor",
                       WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1440, 900,
                       NULL, NULL, inst, NULL);
    if (!hw) return 1;
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(hw, MONITOR_DEFAULTTONEAREST), &monitor)) {
        RECT r = monitor.rcWork;
        int width = min(1440, r.right - r.left), height = min(900, r.bottom - r.top);
        SetWindowPos(hw, NULL, (r.left + r.right - width) / 2, (r.top + r.bottom - height) / 2,
                     width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    layout_children();
    ShowWindow(hw, show);
    UpdateWindow(hw);
    while (GetMessage(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    doc_free(&g_doc);
    if (g_headingFont) DeleteObject(g_headingFont);
    if (g_uiFont && g_uiFont != (HFONT)GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(g_uiFont);
    return (int)msg.wParam;
}
