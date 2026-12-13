#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif

#include "invdata.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ================= toolbar / command ids ================= */

#define IDB_SCAN   3001
#define IDB_SAVE   3002
#define IDB_ADD    3003
#define IDB_DUP    3004
#define IDB_DEL    3005
#define IDB_TT     3006
#define IDB_ABOUT  3007
#define IDC_FILTER 3101

#define IDC_TTAREA     3201
#define IDC_TTNAME     3202
#define IDC_TTID       3203
#define IDC_TTANGLE    3204
#define IDC_TTRADIUS   3205
#define IDC_TTICONSIZE 3206
#define IDC_TTICOLOR   3207
#define IDC_TTAPPLY    3208
#define IDC_TTADD      3209
#define IDC_TTDEL      3210
#define IDC_TTOPENINV  3211
#define IDC_TTRESOLVED 3212

#define ID_DETAIL_BASE 4000

#define WM_APP_AUTOSCAN (WM_APP + 10)
#define WM_APP_JUMPINV  (WM_APP + 12)

#define TOOLBAR_H 34
#define STAT_H    22

/* ================= globals ================= */

static HINSTANCE g_inst;
static HWND g_main, g_status;
static HWND g_btnScan, g_btnSave, g_btnAdd, g_btnDup, g_btnDel, g_btnTT, g_btnAbout;
static HWND g_edFilter, g_lblFilter;
static HWND g_pageInv, g_pageTT;
static int g_pageIsTT = 0;

static HFONT g_fontUI, g_fontNode, g_fontId, g_fontRoot;

static ScanData g_sd;
static int g_scanned = 0;
static Section *g_tt;                    /* TechTree section inside g_sd.treeRoot */

/* invention list */
typedef struct { int ti, ri; } FlatEnt;
static FlatEnt g_all[16384];
static int g_nall = 0;
static int g_vis[16384];
static int g_nvis = 0;
static int g_selTi = -1, g_selRi = -1;   /* selected row (table/row index) */

/* detail panel */
typedef struct {
    int kind;        /* 0 = table column, 1 = gametext */
    char lang;       /* gametext */
    char name[260];  /* column name or gametext key */
    HWND lab, ed;
    int h;           /* row height */
    int y;           /* layout y */
} DField;
static DField g_df[600];
static int g_ndf = 0;
static HWND g_detail;
static int g_build = 0;

/* tech tree page state */
static HWND g_ttTree, g_ttCanvas;
static HWND g_ttAreaCombo, g_ttEdName, g_ttEdInvid, g_ttEdAngle, g_ttEdRadius;
static HWND g_ttEdIconSize, g_ttEdIconColor;
static HWND g_ttBtnApply, g_ttBtnAdd, g_ttBtnDel, g_ttBtnOpenInv, g_ttEdResolved;
static HWND g_ttLbl[6];
static Section *g_ttArea;
static Section *g_ttNode;
static double g_ttZoom = 3.0, g_ttOx, g_ttOy;
static Section *g_ttDrag;
static int g_ttPan, g_ttPanX, g_ttPanY;
static char g_jumpId[128];

typedef struct { Section *s; double x, y; int isroot; } TTNP;
static TTNP g_ttnp[4096];
static int g_ttnpn;

static void SetStatus(const char *fmt, ...)
{
    char buf[2048];
    va_list va;
    va_start(va, fmt);
    vsnprintf(buf, sizeof(buf), fmt, va);
    va_end(va);
    SetWindowTextA(g_status, buf);
}

/* forward decls */
static int ieq_static(const char *a, const char *b);
static void tt_insert_node_items(HWND tv, HTREEITEM parent, Section *s);

#define UI_CP 1252   /* maps every byte 0-255, so file bytes roundtrip losslessly */

static int is_dirty(void)
{
    for (int i = 0; i < g_sd.ntables; i++)
        if (g_sd.tables[i].modified) return 1;
    for (int i = 0; i < g_sd.ngt; i++)
        if (g_sd.gt[i].modified) return 1;
    return g_sd.treeModified;
}

static void update_title(void)
{
    wchar_t t[1400];
    swprintf(t, 1400, L"InventionEditor - %ls%s",
             g_scanned ? g_sd.gameRoot : L"(no game scanned)",
             is_dirty() ? L" *" : L"");
    SetWindowTextW(g_main, t);
}

static void update_buttons(void)
{
    EnableWindow(g_btnSave, g_scanned);
    EnableWindow(g_btnAdd, g_scanned);
    EnableWindow(g_btnDup, g_scanned);
    EnableWindow(g_btnDel, g_scanned);
    EnableWindow(g_btnTT, g_scanned);
    EnableWindow(g_edFilter, g_scanned);
    EnableWindow(g_lblFilter, g_scanned);
}

/* ================= invention list ================= */

static const char *cell_trim_static(const char *s)
{
    static char buf[512];
    size_t n = strlen(s);
    if (n >= sizeof(buf)) n = sizeof(buf) - 1;
    memcpy(buf, s, n);
    buf[n] = 0;
    while (n > 0 && (buf[n - 1] == ' ' || buf[n - 1] == '\t')) buf[--n] = 0;
    return buf;
}

static int str_i_has(const char *hay, const char *needle)
{
    if (!needle[0]) return 1;
    for (const char *h = hay; *h; h++)
    {
        const char *a = h, *b = needle;
        for (;;)
        {
            if (!*b) return 1;
            char ca = *a, cb = *b;
            if (ca >= 'a' && ca <= 'z') ca -= 32;
            if (cb >= 'a' && cb <= 'z') cb -= 32;
            if (ca != cb || !*a) break;
            a++; b++;
        }
    }
    return 0;
}

static const char *table_short_name(const InvTable *t)
{
    const wchar_t *p = wcsrchr(t->path, L'\\');
    static char buf[512];
    if (!p) p = t->path;
    snprintf(buf, sizeof(buf), "%ls", p + 1);
    return buf;
}

static void refill_list(void)
{
    HWND lv = GetDlgItem(g_pageInv, 1);
    char filter[512];
    GetWindowTextA(g_edFilter, filter, sizeof(filter));

    g_nall = 0;
    g_nvis = 0;
    for (int i = 0; i < g_sd.ntables; i++)
    {
        InvTable *t = &g_sd.tables[i];
        for (int j = 0; j < t->nrows; j++)
        {
            if (t->rows[j].skipped) continue;
            if (g_nall >= 16384) return;
            g_all[g_nall].ti = i;
            g_all[g_nall].ri = j;
            if (g_nvis < 16384)
            {
                char name[300], area[300];
                inv_row_display_name(&g_sd, t, &t->rows[j], name, sizeof(name));
                snprintf(area, sizeof(area), "%s", cell_trim_static(inv_cell(t, &t->rows[j], "AREA")));
                const char *fname = table_short_name(t);
                if (str_i_has(inv_row_id(t, &t->rows[j]), filter) ||
                    str_i_has(name, filter) ||
                    str_i_has(area, filter) ||
                    str_i_has(fname, filter))
                    g_vis[g_nvis++] = g_nall;
            }
            g_nall++;
        }
    }

    ListView_DeleteAllItems(lv);
    for (int i = 0; i < g_nvis; i++)
    {
        int ai = g_vis[i];
        InvTable *t = &g_sd.tables[g_all[ai].ti];
        InvRow *r = &t->rows[g_all[ai].ri];
        wchar_t wid[128], wname[300], warea[300], wfile[300];
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", inv_row_id(t, r));
        MultiByteToWideChar(UI_CP, 0, buf, -1, wid, 128);
        inv_row_display_name(&g_sd, t, r, buf, sizeof(buf));
        MultiByteToWideChar(UI_CP, 0, buf, -1, wname, 300);
        snprintf(buf, sizeof(buf), "%s", cell_trim_static(inv_cell(t, r, "AREA")));
        MultiByteToWideChar(UI_CP, 0, buf, -1, warea, 300);
        snprintf(buf, sizeof(buf), "%s", table_short_name(t));
        MultiByteToWideChar(UI_CP, 0, buf, -1, wfile, 300);

        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT | LVIF_PARAM;
        it.iItem = i;
        it.pszText = wid;
        it.lParam = ai;
        ListView_InsertItem(lv, &it);
        it.mask = LVIF_TEXT;
        it.pszText = wname; it.iSubItem = 1; ListView_SetItem(lv, &it);
        it.pszText = warea; it.iSubItem = 2; ListView_SetItem(lv, &it);
        it.pszText = wfile; it.iSubItem = 3; ListView_SetItem(lv, &it);
    }

    /* preserve selection */
    int selIdx = -1;
    for (int i = 0; i < g_nvis; i++)
    {
        if (g_all[g_vis[i]].ti == g_selTi && g_all[g_vis[i]].ri == g_selRi)
        {
            selIdx = i;
            break;
        }
    }
    if (selIdx >= 0)
    {
        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.state = LVIS_SELECTED | LVIS_FOCUSED;
        it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(lv, LVM_SETITEMSTATE, selIdx, (LPARAM)&it);
        ListView_EnsureVisible(lv, selIdx, FALSE);
    }
    update_title();
}

/* ================= detail panel ================= */

static void detail_destroy_children(void)
{
    for (int i = 0; i < g_ndf; i++)
    {
        if (g_df[i].lab) DestroyWindow(g_df[i].lab);
        if (g_df[i].ed) DestroyWindow(g_df[i].ed);
    }
    g_ndf = 0;
}

static HWND detail_make_edit(HWND parent, int idx, int x, int y, int w, int h, int multiline, const char *text)
{
    DWORD st = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
    if (multiline)
        st = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL;
    HWND ed = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                              st, x, y, w, h, parent, (HMENU)(INT_PTR)(ID_DETAIL_BASE + idx), g_inst, 0);
    SendMessageW(ed, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    wchar_t wbuf[4096];
    MultiByteToWideChar(UI_CP, 0, text, -1, wbuf, 4096);
    SetWindowTextW(ed, wbuf);
    return ed;
}

static HWND detail_make_label(HWND parent, int x, int y, int w, int h, const char *text)
{
    HWND l = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                             x, y, w, h, parent, 0, g_inst, 0);
    SendMessageW(l, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    wchar_t wbuf[1024];
    MultiByteToWideChar(UI_CP, 0, text, -1, wbuf, 1024);
    SetWindowTextW(l, wbuf);
    return l;
}

static void detail_build(int ti, int ri)
{
    detail_destroy_children();
    g_build = 1;
    g_selTi = ti;
    g_selRi = ri;

    if (ti < 0 || ri < 0 || ti >= g_sd.ntables)
    {
        g_build = 0;
        return;
    }
    InvTable *t = &g_sd.tables[ti];
    InvRow *r = &t->rows[ri];

    int x1 = 8, x2 = 210;
    int y = 4;

    /* info block */
    char info[700];
    snprintf(info, sizeof(info), "File: %ls", t->path);
    g_df[g_ndf].kind = -1;
    g_df[g_ndf].lab = detail_make_label(g_detail, x1, y, 900, 18, info);
    g_df[g_ndf].ed = 0;
    g_df[g_ndf].h = 22; g_df[g_ndf].y = y;
    g_ndf++;
    y += 22;

    snprintf(info, sizeof(info), "Tech tree nodes using this ID: %d  |  %d fields in %ls",
             tech_id_count(&g_sd, inv_row_id(t, r)), t->ncols, table_short_name(t));
    g_df[g_ndf].kind = -1;
    g_df[g_ndf].lab = detail_make_label(g_detail, x1, y, 900, 18, info);
    g_df[g_ndf].ed = 0;
    g_df[g_ndf].h = 22; g_df[g_ndf].y = y;
    g_ndf++;
    y += 24;

    /* gametext block for the three key columns */
    static const char *gtCols[3] = { "SHORT_NAME", "NAME", "DESCRIPTION" };
    static const char *langs[2] = { "EN", "DE" };
    for (int k = 0; k < 3; k++)
    {
        const char *cell = inv_cell(t, r, gtCols[k]);
        const char *mkey = marker_key(cell);
        if (!mkey) continue;
        int multiline = k >= 1;
        int h = multiline ? 52 : 24;
        for (int l = 0; l < 2; l++)
        {
            char lbl[320];
            snprintf(lbl, sizeof(lbl), "GameText %s: [%s]", langs[l], mkey);
            g_df[g_ndf].kind = 1;
            g_df[g_ndf].lang = l == 0 ? 'E' : 'G';
            strncpy(g_df[g_ndf].name, mkey, sizeof(g_df[g_ndf].name) - 1);
            g_df[g_ndf].name[sizeof(g_df[g_ndf].name) - 1] = 0;
            g_df[g_ndf].lab = detail_make_label(g_detail, x1, y, 195, 18, lbl);
            const char *v = gt_lookup(&g_sd, g_df[g_ndf].lang, mkey);
            g_df[g_ndf].ed = detail_make_edit(g_detail, g_ndf, x2, y, 500, h - 2, multiline, v ? v : "");
            g_df[g_ndf].h = h; g_df[g_ndf].y = y;
            g_ndf++;
            y += h + 4;
        }
    }

    /* column block */
    for (int j = 0; j < t->ncols; j++)
    {
        const char *hname = cell_trim_static(t->headers[j]);
        int multiline = 0;
        if (ieq_static(hname, "NAME_TEXT") || ieq_static(hname, "AREA") ||
            ieq_static(hname, "DESCRIPTION_TEXT") || ieq_static(hname, "REMARK"))
            multiline = 1;
        int h = multiline ? 52 : 24;
        g_df[g_ndf].kind = 0;
        g_df[g_ndf].lang = 0;
        strncpy(g_df[g_ndf].name, hname, sizeof(g_df[g_ndf].name) - 1);
        g_df[g_ndf].name[sizeof(g_df[g_ndf].name) - 1] = 0;
        g_df[g_ndf].lab = detail_make_label(g_detail, x1, y, 195, 18, hname);
        g_df[g_ndf].ed = detail_make_edit(g_detail, g_ndf, x2, y, 500, h - 2, multiline,
                                          inv_cell(t, r, hname));
        g_df[g_ndf].h = h; g_df[g_ndf].y = y;
        g_ndf++;
        y += h + 4;
    }

    SCROLLINFO si;
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = y;
    RECT rc;
    GetClientRect(g_detail, &rc);
    si.nPage = rc.bottom - rc.top;
    si.nPos = 0;
    SetScrollInfo(g_detail, SB_VERT, &si, TRUE);

    g_build = 0;
}

static int ieq_static(const char *a, const char *b)
{
    while (*a && *b)
    {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return 0;
        a++; b++;
    }
    while (*a == ' ' || *a == '\t') a++;
    while (*b == ' ' || *b == '\t') b++;
    return *a == 0 && *b == 0;
}

static void detail_apply_field(int idx)
{
    if (g_build || idx < 0 || idx >= g_ndf) return;
    if (g_selTi < 0 || g_selRi < 0) return;
    InvTable *t = &g_sd.tables[g_selTi];
    InvRow *r = &t->rows[g_selRi];
    DField *df = &g_df[idx];

    char buf[4096];
    wchar_t wbuf[4096];
    GetWindowTextW(df->ed, wbuf, 4096);
    WideCharToMultiByte(UI_CP, 0, wbuf, -1, buf, sizeof(buf), 0, 0);
    buf[sizeof(buf) - 1] = 0;
    /* strip trailing \r\n that multiline edits append */
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\r' || buf[n - 1] == '\n')) buf[--n] = 0;

    if (df->kind == 0)
    {
        if (ieq_static(df->name, "ID") && buf[0] == 0)
        {
            SetStatus("ID cannot be empty - change ignored");
            return;
        }
        inv_set_cell(t, r, df->name, buf);
        refill_list();
    }
    else if (df->kind == 1)
    {
        if (!gt_set(&g_sd, df->lang, df->name, buf))
        {
            SetStatus("gametext write failed");
            return;
        }
    }
    else
        return;
    update_title();
}

static LRESULT CALLBACK DetailProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE)
        {
            int idx = LOWORD(wp) - ID_DETAIL_BASE;
            detail_apply_field(idx);
            return 0;
        }
        break;
    case WM_VSCROLL:
    {
        SCROLLINFO si;
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(hwnd, SB_VERT, &si);
        int pos = si.nPos;
        switch (LOWORD(wp))
        {
        case SB_LINEUP: pos -= 22; break;
        case SB_LINEDOWN: pos += 22; break;
        case SB_PAGEUP: pos -= (int)si.nPage; break;
        case SB_PAGEDOWN: pos += (int)si.nPage; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos = si.nTrackPos; break;
        case SB_TOP: pos = 0; break;
        case SB_BOTTOM: pos = si.nMax; break;
        }
        if (pos < 0) pos = 0;
        if (pos > si.nMax - (int)si.nPage + 1) pos = si.nMax - (int)si.nPage + 1;
        if (pos < 0) pos = 0;
        si.fMask = SIF_POS;
        si.nPos = pos;
        SetScrollInfo(hwnd, SB_VERT, &si, TRUE);
        GetScrollInfo(hwnd, SB_VERT, &si);
        for (int i = 0; i < g_ndf; i++)
        {
            int yy = g_df[i].y - si.nPos;
            if (g_df[i].lab) SetWindowPos(g_df[i].lab, 0, 8, yy, 195, 18, SWP_NOZORDER | SWP_NOACTIVATE);
            if (g_df[i].ed) SetWindowPos(g_df[i].ed, 0, 210, yy, 520, g_df[i].h - 2, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
        SendMessageW(hwnd, WM_VSCROLL,
                     (short)HIWORD(wp) > 0 ? SB_LINEUP : SB_LINEDOWN, 0);
        return 0;
    case WM_SIZE:
    {
        SCROLLINFO si;
        si.cbSize = sizeof(si);
        si.fMask = SIF_RANGE | SIF_POS;
        GetScrollInfo(hwnd, SB_VERT, &si);
        for (int i = 0; i < g_ndf; i++)
        {
            int yy = g_df[i].y - si.nPos;
            if (g_df[i].lab) SetWindowPos(g_df[i].lab, 0, 8, yy, 195, 18, SWP_NOZORDER | SWP_NOACTIVATE);
            if (g_df[i].ed) SetWindowPos(g_df[i].ed, 0, 210, yy, 520, g_df[i].h - 2, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ================= inventions page ================= */

static LRESULT CALLBACK InvPageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        HWND lv = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            0, 0, 460, 100, hwnd, (HMENU)1, g_inst, 0);
        SendMessageW(lv, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW col;
        wchar_t hdr[32];
        const wchar_t *cols[4] = { L"ID", L"Name", L"Area", L"File" };
        const int w[4] = { 95, 165, 115, 105 };
        for (int i = 0; i < 4; i++)
        {
            wcscpy(hdr, cols[i]);
            col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            col.pszText = hdr;
            col.cx = w[i];
            col.iSubItem = i;
            ListView_InsertColumn(lv, i, &col);
        }

        g_detail = CreateWindowExW(WS_EX_CLIENTEDGE, L"INVDetail", L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL, 460, 0, 100, 100, hwnd, 0, g_inst, 0);
        return 0;
    }
    case WM_SIZE:
    {
        RECT rc;
        GetClientRect(hwnd, &rc);
        HWND lv = GetDlgItem(hwnd, 1);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        int lw = 480;
        MoveWindow(lv, 0, 0, lw, h, TRUE);
        MoveWindow(g_detail, lw, 0, w - lw, h, TRUE);
        return 0;
    }
    case WM_NOTIFY:
    {
        LPNMHDR hdr = (LPNMHDR)lp;
        if (hdr->idFrom == 1 && hdr->code == LVN_ITEMCHANGED)
        {
            LPNMLISTVIEW pn = (LPNMLISTVIEW)lp;
            if (pn->uChanged & LVIF_STATE && (pn->uNewState & LVIS_SELECTED) &&
                !(pn->uOldState & LVIS_SELECTED))
            {
                if (pn->iItem >= 0 && pn->iItem < g_nvis)
                {
                    int ai = g_vis[pn->iItem];
                    if (g_all[ai].ti != g_selTi || g_all[ai].ri != g_selRi)
                        detail_build(g_all[ai].ti, g_all[ai].ri);
                }
            }
            return 0;
        }
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void select_invention(int ti, int ri)
{
    HWND lv = GetDlgItem(g_pageInv, 1);
    SetWindowTextA(g_edFilter, "");
    refill_list();
    for (int i = 0; i < g_nvis; i++)
    {
        int ai = g_vis[i];
        if (g_all[ai].ti == ti && g_all[ai].ri == ri)
        {
            LVITEMW it;
            memset(&it, 0, sizeof(it));
            it.state = LVIS_SELECTED | LVIS_FOCUSED;
            it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
            SendMessageW(lv, LVM_SETITEMSTATE, i, (LPARAM)&it);
            ListView_EnsureVisible(lv, i, FALSE);
            return;
        }
    }
}

static void jump_to_invention(const char *id)
{
    InvTable *t = 0;
    InvRow *r = inv_find_row(&g_sd, id, &t);
    if (!r)
    {
        SetStatus("invention \"%s\" not found in the scanned tables", id);
        return;
    }
    int ti = (int)(t - g_sd.tables);
    int ri = (int)(r - t->rows);
    ShowWindow(g_pageTT, SW_HIDE);
    ShowWindow(g_pageInv, SW_SHOW);
    g_pageIsTT = 0;
    select_invention(ti, ri);
    SetStatus("jumped to invention \"%s\"", id);
}

/* ================= tech tree page (ported) ================= */

static Section *tt_area_node_section(Section *area)
{
    for (int i = 0; i < area->nsubs; i++)
        if (strcmp(area->subs[i]->name, "Node") == 0) return area->subs[i];
    return 0;
}

static int tt_is_node_section(const Section *s)
{
    if (!s || !s->parent) return 0;
    if (tt_find_item((Section *)s, "InventionID")) return 1;
    return tt_is_node_section(s->parent);
}

static int tt_is_root_node(const Section *s)
{
    return tt_is_node_section(s) && s->parent && s->parent->parent &&
           strcmp(s->parent->name, "Node") == 0;
}

static int tt_is_area(const Section *s)
{
    return g_tt && s && s->parent == g_tt;
}

static Section *tt_area_of(const Section *s)
{
    while (s)
    {
        if (s->parent == g_tt) return (Section *)s;
        s = s->parent;
    }
    return 0;
}

static int tt_orbit_radii(Section *area, double *radii, int maxn)
{
    int n = 0;
    for (int i = 0; i < area->nsubs; i++)
    {
        Section *orbit = area->subs[i];
        if (strcmp(orbit->name, "Orbit") != 0) continue;
        for (int j = 0; j < orbit->nsubs; j++)
        {
            Section *c = orbit->subs[j];
            if (strcmp(c->name, "Circle") != 0) continue;
            if (n < maxn) radii[n++] = tt_item_float(c, "Radius", 0);
        }
    }
    return n;
}

static double tt_area_max_radius(Section *area)
{
    double radii[32];
    double m = 90;
    int n = tt_orbit_radii(area, radii, 32);
    for (int i = 0; i < n; i++) if (radii[i] > m) m = radii[i];
    Section *ns = tt_area_node_section(area);
    if (ns)
        for (int j = 0; j < ns->nsubs; j++)
            for (int k = 0; k < ns->subs[j]->nsubs; k++)
            {
                float r = tt_item_float(ns->subs[j]->subs[k], "Radius", 0);
                if (r > m) m = r;
            }
    return m;
}

static int tt_id_duplicated(const Section *node)
{
    const char *id = tt_item_str(node, "InventionID", 0);
    if (!id || !*id) return 0;
    int cnt = 0;
    for (int a = 0; a < g_tt->nsubs; a++)
    {
        Section *ns = tt_area_node_section(g_tt->subs[a]);
        if (!ns) continue;
        for (int i = 0; i < ns->nsubs; i++)
        {
            Section *stack[512];
            int top = 0;
            stack[top++] = ns->subs[i];
            while (top > 0)
            {
                Section *s = stack[--top];
                if (s != node && ieq_static(tt_item_str(s, "InventionID", ""), id)) cnt++;
                for (int j = 0; j < s->nsubs && top < 512; j++) stack[top++] = s->subs[j];
            }
        }
    }
    return cnt > 0;
}

static int tt_parse_color(const Section *s, COLORREF *rgb)
{
    char csv[128];
    if (!tt_item_csv(s, "IconColor", csv, sizeof(csv))) return 0;
    int v[4] = { 0, 0, 0, 255 };
    int n = 0;
    char *p = csv;
    while (*p && n < 4)
    {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        v[n++] = atoi(p);
        while (*p && *p != ',') p++;
        if (*p) p++;
    }
    *rgb = RGB(v[0], v[1], v[2]);
    return 1;
}

static void tt_canvas_add(Section *s, double x, double y, int isroot)
{
    if (g_ttnpn < 4096)
    {
        g_ttnp[g_ttnpn].s = s;
        g_ttnp[g_ttnpn].x = x;
        g_ttnp[g_ttnpn].y = y;
        g_ttnp[g_ttnpn].isroot = isroot;
        g_ttnpn++;
    }
}

static void tt_canvas_rec(Section *parent)
{
    for (int i = 0; i < parent->nsubs; i++)
    {
        Section *c = parent->subs[i];
        float a = tt_item_float(c, "Angle", 0);
        float r = tt_item_float(c, "Radius", 0);
        double x = g_ttOx + cos(a * 3.141592653589793 / 180.0) * r * g_ttZoom;
        double y = g_ttOy - sin(a * 3.141592653589793 / 180.0) * r * g_ttZoom;
        tt_canvas_add(c, x, y, 0);
        tt_canvas_rec(c);
    }
}

static void tt_canvas_collect(void)
{
    g_ttnpn = 0;
    if (!g_ttArea) return;
    Section *ns = tt_area_node_section(g_ttArea);
    if (!ns) return;
    for (int i = 0; i < ns->nsubs; i++)
    {
        tt_canvas_add(ns->subs[i], g_ttOx, g_ttOy, 1);
        tt_canvas_rec(ns->subs[i]);
    }
}

static void tt_draw_node_box(HDC dc, double x, double y, int w, int h,
                             const Section *s, COLORREF col, int isroot)
{
    RECT rc;
    rc.left = (int)(x - w / 2);
    rc.top = (int)(y - h / 2);
    rc.right = rc.left + w;
    rc.bottom = rc.top + h;

    HBRUSH fill = CreateSolidBrush(RGB(
        (GetRValue(col) * 45 + 14 * 255) / 100,
        (GetGValue(col) * 45 + 16 * 255) / 100,
        (GetBValue(col) * 45 + 24 * 255) / 100));
    FillRect(dc, &rc, fill);
    DeleteObject(fill);

    HPEN pen;
    if (s == g_ttNode)
        pen = CreatePen(PS_SOLID, 3, RGB(255, 220, 60));
    else if (tt_id_duplicated(s))
        pen = CreatePen(PS_SOLID, 2, RGB(230, 40, 40));
    else if (!inv_id_exists(&g_sd, tt_item_str(s, "InventionID", "")))
        pen = CreatePen(PS_SOLID, 2, RGB(240, 140, 30));
    else
        pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(dc, pen);
    HGDIOBJ oldb = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, 8, 8);
    SelectObject(dc, oldb);
    SelectObject(dc, old);
    DeleteObject(pen);

    HFONT f1 = isroot ? g_fontRoot : g_fontNode;
    HFONT f2 = g_fontId;
    HGDIOBJ of = SelectObject(dc, f1);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(238, 238, 238));
    RECT rt = rc;
    rt.top += 3;
    if (isroot)
        DrawTextA(dc, s->name, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    else
    {
        rt.bottom = (rc.top + rc.bottom) / 2;
        DrawTextA(dc, s->name, -1, &rt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        rt.top = rt.bottom;
        rt.bottom = rc.bottom - 3;
        SelectObject(dc, f2);
        SetTextColor(dc, RGB(170, 190, 210));
        DrawTextA(dc, tt_item_str(s, "InventionID", ""), -1, &rt,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, of);
}

static void tt_canvas_paint(HDC dc, RECT rc)
{
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right - rc.left, rc.bottom - rc.top);
    HGDIOBJ ob = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(RGB(14, 16, 24));
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    if (!g_tt)
    {
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(150, 150, 160));
        HGDIOBJ of = SelectObject(mem, g_fontNode);
        DrawTextW(mem, L"Scan the game to load the tech tree.", -1, &rc,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(mem, of);
        BitBlt(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }

    if (!g_ttArea)
    {
        SetBkMode(mem, TRANSPARENT);
        SetTextColor(mem, RGB(150, 150, 160));
        HGDIOBJ of = SelectObject(mem, g_fontNode);
        DrawTextW(mem, L"Select a research area in the tree.", -1, &rc,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(mem, of);
        BitBlt(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob);
        DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }

    double radii[32];
    int nr = tt_orbit_radii(g_ttArea, radii, 32);
    HPEN cpen = CreatePen(PS_SOLID, 1, RGB(60, 70, 100));
    HGDIOBJ oc = SelectObject(mem, cpen);
    HGDIOBJ obr = SelectObject(mem, GetStockObject(NULL_BRUSH));
    for (int i = 0; i < nr; i++)
    {
        int r = (int)(radii[i] * g_ttZoom);
        if (r > 1)
            Ellipse(mem, (int)(g_ttOx - r), (int)(g_ttOy - r), (int)(g_ttOx + r), (int)(g_ttOy + r));
    }
    SelectObject(mem, obr);
    SelectObject(mem, oc);
    DeleteObject(cpen);

    tt_canvas_collect();

    HPEN epen = CreatePen(PS_SOLID, 1, RGB(80, 96, 128));
    HGDIOBJ oe = SelectObject(mem, epen);
    for (int i = 0; i < g_ttnpn; i++)
    {
        if (g_ttnp[i].isroot) continue;
        Section *p = g_ttnp[i].s->parent;
        if (!p) continue;
        for (int j = 0; j < g_ttnpn; j++)
        {
            if (g_ttnp[j].s == p)
            {
                MoveToEx(mem, (int)g_ttnp[i].x, (int)g_ttnp[i].y, 0);
                LineTo(mem, (int)g_ttnp[j].x, (int)g_ttnp[j].y);
                break;
            }
        }
    }
    SelectObject(mem, oe);
    DeleteObject(epen);

    for (int i = 0; i < g_ttnpn; i++)
    {
        COLORREF col = RGB(90, 110, 150);
        tt_parse_color(g_ttnp[i].s, &col);
        tt_draw_node_box(mem, g_ttnp[i].x, g_ttnp[i].y, g_ttnp[i].isroot ? 160 : 128,
                         g_ttnp[i].isroot ? 48 : 38, g_ttnp[i].s, col, g_ttnp[i].isroot);
    }

    BitBlt(dc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, mem, 0, 0, SRCCOPY);
    SelectObject(mem, ob);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static int tt_canvas_hit(int x, int y)
{
    for (int i = g_ttnpn - 1; i >= 0; i--)
    {
        int w = g_ttnp[i].isroot ? 160 : 128;
        int h = g_ttnp[i].isroot ? 48 : 38;
        if (x >= g_ttnp[i].x - w / 2 && x <= g_ttnp[i].x + w / 2 &&
            y >= g_ttnp[i].y - h / 2 && y <= g_ttnp[i].y + h / 2)
            return i;
    }
    return -1;
}

static void tt_fit_view(void)
{
    RECT rc;
    GetClientRect(g_ttCanvas, &rc);
    double m = g_ttArea ? tt_area_max_radius(g_ttArea) : 90;
    double w = rc.right - rc.left, h = rc.bottom - rc.top;
    double z = ((w < h ? w : h) * 0.5 - 70) / (m + 30);
    if (z < 0.25) z = 0.25;
    if (z > 40) z = 40;
    g_ttZoom = z;
    g_ttOx = w / 2.0;
    g_ttOy = h / 2.0;
}

static LRESULT CALLBACK TTCanvasProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        tt_canvas_paint(dc, rc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
    {
        SetFocus(hwnd);
        tt_canvas_collect();
        int i = tt_canvas_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (i >= 0)
        {
            if (!g_ttnp[i].isroot)
                g_ttDrag = g_ttnp[i].s;
            else
                SetStatus("root node - cannot be dragged");
            SendMessageW(GetParent(hwnd), WM_APP + 13, 0, (LPARAM)g_ttnp[i].s);
            SetCapture(hwnd);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if (g_ttDrag)
        {
            double dx = x - g_ttOx, dy = y - g_ttOy;
            double ang = atan2(-dy, dx) * 180.0 / 3.141592653589793;
            double rad = sqrt(dx * dx + dy * dy) / g_ttZoom;
            if (GetKeyState(VK_CONTROL) & 0x8000)
            {
                double radii[32];
                int nr = tt_orbit_radii(g_ttArea, radii, 32);
                double best = rad, bd = 1e9;
                for (int i = 0; i < nr; i++)
                {
                    double d = fabs(radii[i] - rad);
                    if (d < bd) { bd = d; best = radii[i]; }
                }
                rad = best;
            }
            ang = floor(ang * 10 + 0.5) / 10.0;
            rad = floor(rad * 10 + 0.5) / 10.0;
            if (rad < 0.5) rad = 0.5;
            if (rad > 500) rad = 500;
            tt_set_item(g_ttDrag, "Angle", 1, 0, (float)ang);
            tt_set_item(g_ttDrag, "Radius", 1, 0, (float)rad);
            g_sd.treeModified = 1;
            char *f = tt_fmt_float((float)ang);
            SetWindowTextA(g_ttEdAngle, f);
            free(f);
            f = tt_fmt_float((float)rad);
            SetWindowTextA(g_ttEdRadius, f);
            free(f);
            update_title();
            SetStatus("dragging \"%s\": angle %.1f, radius %.1f%s",
                      g_ttDrag->name, ang, rad,
                      (GetKeyState(VK_CONTROL) & 0x8000) ? " (snapped)" : "");
            InvalidateRect(hwnd, 0, FALSE);
        }
        else if (g_ttPan)
        {
            g_ttOx += x - g_ttPanX;
            g_ttOy += y - g_ttPanY;
            g_ttPanX = x;
            g_ttPanY = y;
            InvalidateRect(hwnd, 0, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_ttDrag)
        {
            g_ttDrag = 0;
            ReleaseCapture();
            InvalidateRect(hwnd, 0, FALSE);
        }
        return 0;
    case WM_RBUTTONDOWN:
        g_ttPan = 1;
        g_ttPanX = GET_X_LPARAM(lp);
        g_ttPanY = GET_Y_LPARAM(lp);
        SetCapture(hwnd);
        return 0;
    case WM_RBUTTONUP:
        g_ttPan = 0;
        ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL:
    {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        POINT pt = { x, y };
        ScreenToClient(hwnd, &pt);
        double z1 = g_ttZoom;
        double z2 = z1 * pow(1.12, (short)HIWORD(wp) / 120.0);
        if (z2 < 0.15) z2 = 0.15;
        if (z2 > 80) z2 = 80;
        g_ttOx = pt.x - (pt.x - g_ttOx) * z2 / z1;
        g_ttOy = pt.y - (pt.y - g_ttOy) * z2 / z1;
        g_ttZoom = z2;
        InvalidateRect(hwnd, 0, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_HOME)
        {
            tt_fit_view();
            InvalidateRect(hwnd, 0, FALSE);
            return 0;
        }
        break;
    case WM_LBUTTONDBLCLK:
    {
        tt_canvas_collect();
        int i = tt_canvas_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (i >= 0)
        {
            snprintf(g_jumpId, sizeof(g_jumpId), "%s",
                     tt_item_str(g_ttnp[i].s, "InventionID", ""));
            if (g_jumpId[0])
                SendMessageW(g_main, WM_APP_JUMPINV, 0, 0);
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ----- tt panel ----- */

static void tt_panel_load(void)
{
    BOOL en = g_ttNode && tt_is_node_section(g_ttNode);
    EnableWindow(g_ttEdName, en);
    EnableWindow(g_ttEdInvid, en);
    EnableWindow(g_ttEdAngle, en);
    EnableWindow(g_ttEdRadius, en);
    EnableWindow(g_ttEdIconSize, en);
    EnableWindow(g_ttEdIconColor, en);
    EnableWindow(g_ttBtnApply, en);
    EnableWindow(g_ttBtnDel, en && !tt_is_root_node(g_ttNode));
    EnableWindow(g_ttBtnAdd, g_ttArea != 0);
    EnableWindow(g_ttBtnOpenInv, en);

    if (!g_ttNode)
    {
        SetWindowTextA(g_ttEdName, "");
        SetWindowTextA(g_ttEdInvid, "");
        SetWindowTextA(g_ttEdAngle, "");
        SetWindowTextA(g_ttEdRadius, "");
        SetWindowTextA(g_ttEdIconSize, "");
        SetWindowTextA(g_ttEdIconColor, "");
        SetWindowTextA(g_ttEdResolved, "");
        return;
    }
    SetWindowTextA(g_ttEdName, g_ttNode->name);
    SetWindowTextA(g_ttEdInvid, tt_item_str(g_ttNode, "InventionID", ""));
    char buf[128];
    char *f = tt_fmt_float(tt_item_float(g_ttNode, "Angle", 0));
    SetWindowTextA(g_ttEdAngle, f);
    free(f);
    f = tt_fmt_float(tt_item_float(g_ttNode, "Radius", 0));
    SetWindowTextA(g_ttEdRadius, f);
    free(f);
    tt_item_csv(g_ttNode, "IconSize", buf, sizeof(buf));
    SetWindowTextA(g_ttEdIconSize, buf);
    tt_item_csv(g_ttNode, "IconColor", buf, sizeof(buf));
    SetWindowTextA(g_ttEdIconColor, buf);

    if (tt_is_node_section(g_ttNode))
    {
        const char *id = tt_item_str(g_ttNode, "InventionID", "");
        char res[700];
        snprintf(res, sizeof(res), "Invention \"%s\": %s",
                 id, inv_id_exists(&g_sd, id) ? "found in tables" : "NOT FOUND in tables");
        if (tt_id_duplicated(g_ttNode))
            strncat(res, "  [DUPLICATE ID!]", sizeof(res) - strlen(res) - 1);
        SetWindowTextA(g_ttEdResolved, res);
    }
}

static void tt_node_select(Section *s)
{
    g_ttNode = s;
    g_ttArea = tt_area_of(s);
    if (g_ttArea && g_ttAreaCombo)
    {
        for (int i = 0; i < g_tt->nsubs; i++)
            if (g_tt->subs[i] == g_ttArea)
            {
                SendMessageW(g_ttAreaCombo, CB_SETCURSEL, i, 0);
                break;
            }
    }
    tt_panel_load();
    InvalidateRect(g_ttCanvas, 0, FALSE);
    if (s)
        SetStatus("tech node \"%s\"  id=%s  angle=%.1f  radius=%.1f",
                  s->name, tt_item_str(s, "InventionID", "-"),
                  tt_item_float(s, "Angle", 0), tt_item_float(s, "Radius", 0));
}

static void tt_area_select(Section *s)
{
    g_ttArea = s;
    g_ttNode = 0;
    tt_panel_load();
    tt_fit_view();
    InvalidateRect(g_ttCanvas, 0, FALSE);
    if (s)
    {
        SetStatus("area \"%s\" - drag nodes to move them, Ctrl-drag snaps to orbit rings, "
                  "Home refits, wheel zooms, right-drag pans, double-click opens the invention",
                  s->name);
        if (g_ttAreaCombo)
        {
            for (int i = 0; i < g_tt->nsubs; i++)
                if (g_tt->subs[i] == s)
                {
                    SendMessageW(g_ttAreaCombo, CB_SETCURSEL, i, 0);
                    break;
                }
        }
    }
}

static void tt_tree_fill(void)
{
    TreeView_DeleteAllItems(g_ttTree);
    if (!g_tt) return;
    TV_INSERTSTRUCTW tvis;
    memset(&tvis, 0, sizeof(tvis));
    tvis.hParent = TVI_ROOT;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask = TVIF_TEXT | TVIF_PARAM;
    wchar_t label[64] = L"TechTree";
    tvis.item.pszText = label;
    tvis.item.lParam = (LPARAM)g_tt;
    HTREEITEM root = (HTREEITEM)SendMessageW(g_ttTree, TVM_INSERTITEMW, 0, (LPARAM)&tvis);

    for (int i = 0; i < g_tt->nsubs; i++)
    {
        Section *a = g_tt->subs[i];
        TV_INSERTSTRUCTW ti;
        memset(&ti, 0, sizeof(ti));
        ti.hParent = root;
        ti.hInsertAfter = TVI_LAST;
        ti.item.mask = TVIF_TEXT | TVIF_PARAM;
        wchar_t al[256];
        MultiByteToWideChar(UI_CP, 0, a->name, -1, al, 256);
        ti.item.pszText = al;
        ti.item.lParam = (LPARAM)a;
        HTREEITEM ai = (HTREEITEM)SendMessageW(g_ttTree, TVM_INSERTITEMW, 0, (LPARAM)&ti);

        for (int j = 0; j < a->nsubs; j++)
        {
            Section *s = a->subs[j];
            TV_INSERTSTRUCTW si;
            memset(&si, 0, sizeof(si));
            si.hParent = ai;
            si.hInsertAfter = TVI_LAST;
            si.item.mask = TVIF_TEXT | TVIF_PARAM;
            wchar_t sl[256];
            MultiByteToWideChar(UI_CP, 0, s->name, -1, sl, 256);
            si.item.pszText = sl;
            si.item.lParam = (LPARAM)s;
            HTREEITEM si2 = (HTREEITEM)SendMessageW(g_ttTree, TVM_INSERTITEMW, 0, (LPARAM)&si);
            if (strcmp(s->name, "Node") == 0)
            {
                for (int k = 0; k < s->nsubs; k++)
                {
                    tt_insert_node_items(g_ttTree, si2, s->subs[k]);
                }
            }
        }
        SendMessageW(g_ttTree, TVM_EXPAND, TVE_EXPAND, (LPARAM)ai);
    }
    SendMessageW(g_ttTree, TVM_EXPAND, TVE_EXPAND, (LPARAM)root);
}

static void tt_insert_node_items(HWND tv, HTREEITEM parent, Section *s)
{
    TV_INSERTSTRUCTW tvis;
    memset(&tvis, 0, sizeof(tvis));
    tvis.hParent = parent;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask = TVIF_TEXT | TVIF_PARAM;
    wchar_t label[700];
    const char *id = tt_item_str(s, "InventionID", "");
    if (tt_is_root_node(s))
        swprintf(label, 700, L"%hs  [%hs]  (root)", s->name, id);
    else
        swprintf(label, 700, L"%hs  [%hs]", s->name, id);
    tvis.item.pszText = label;
    tvis.item.lParam = (LPARAM)s;
    HTREEITEM it = (HTREEITEM)SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&tvis);
    for (int i = 0; i < s->nsubs; i++)
        tt_insert_node_items(tv, it, s->subs[i]);
}

static HTREEITEM tt_tree_find(HWND tv, HTREEITEM parent, Section *s)
{
    HTREEITEM it = TreeView_GetChild(tv, parent);
    while (it)
    {
        TV_ITEMW tvi;
        memset(&tvi, 0, sizeof(tvi));
        tvi.hItem = it;
        tvi.mask = TVIF_PARAM;
        SendMessageW(tv, TVM_GETITEMW, 0, (LPARAM)&tvi);
        if ((Section *)tvi.lParam == s) return it;
        HTREEITEM f = tt_tree_find(tv, it, s);
        if (f) return f;
        it = TreeView_GetNextSibling(tv, it);
    }
    return 0;
}

static void tt_panel_apply(void)
{
    if (!g_ttNode) return;
    char buf[1024];

    GetWindowTextA(g_ttEdName, buf, sizeof(buf));
    if (*buf) tt_rename_section(g_ttNode, buf);

    GetWindowTextA(g_ttEdInvid, buf, sizeof(buf));
    tt_set_item(g_ttNode, "InventionID", 0, buf, 0);

    GetWindowTextA(g_ttEdAngle, buf, sizeof(buf));
    char *end;
    float a = strtof(buf, &end);
    if (end != buf) tt_set_item(g_ttNode, "Angle", 1, 0, a);

    GetWindowTextA(g_ttEdRadius, buf, sizeof(buf));
    float r = strtof(buf, &end);
    if (end != buf) tt_set_item(g_ttNode, "Radius", 1, 0, r);

    GetWindowTextA(g_ttEdIconSize, buf, sizeof(buf));
    if (*buf) tt_set_item_csv(g_ttNode, "IconSize", buf);

    GetWindowTextA(g_ttEdIconColor, buf, sizeof(buf));
    if (*buf) tt_set_item_csv(g_ttNode, "IconColor", buf);

    g_sd.treeModified = 1;
    update_title();
    tt_tree_fill();
    if (g_ttArea)
    {
        HTREEITEM it = tt_tree_find(g_ttTree, TreeView_GetRoot(g_ttTree), g_ttArea);
        if (it) TreeView_Select(g_ttTree, it, TVGN_CARET);
        it = tt_tree_find(g_ttTree, TreeView_GetRoot(g_ttTree), g_ttNode);
        if (it)
        {
            TreeView_Select(g_ttTree, it, TVGN_CARET);
            TreeView_EnsureVisible(g_ttTree, it);
        }
    }
    tt_panel_load();
    InvalidateRect(g_ttCanvas, 0, FALSE);
    SetStatus("applied changes to tech node \"%s\"", g_ttNode->name);
}

static void tt_add_node(void)
{
    if (!g_ttArea) { SetStatus("select an area first"); return; }
    Section *parent = 0;
    if (g_ttNode && tt_is_node_section(g_ttNode) && !tt_is_root_node(g_ttNode))
        parent = g_ttNode;
    else
    {
        Section *ns = tt_area_node_section(g_ttArea);
        if (ns && ns->nsubs > 0) parent = ns->subs[0];
    }
    if (!parent) { SetStatus("no root node in this area - cannot add"); return; }

    const Section *tmpl = parent->nsubs > 0 ? parent->subs[parent->nsubs - 1] : parent;
    Section *n = tt_clone_section(tmpl);
    while (n->nsubs > 0)
        tt_remove_section(n, n->subs[n->nsubs - 1]);
    tt_rename_section(n, "New node");
    tt_set_item(n, "InventionID", 0, "new_id", 0);

    double pr = tt_item_float(parent, "Radius", 0);
    double radii[32];
    int nr = tt_orbit_radii(g_ttArea, radii, 32);
    double r = pr + 15;
    for (int i = 0; i < nr; i++)
        if (radii[i] > pr) { r = radii[i]; break; }
    if (r <= pr) r = pr + 15;
    float ang = 30.0f * (parent->nsubs + 1) - 90.0f;
    tt_set_item(n, "Angle", 1, 0, ang);
    tt_set_item(n, "Radius", 1, 0, (float)r);

    parent->subs = realloc(parent->subs, (parent->nsubs + 1) * sizeof(Section *));
    parent->subs[parent->nsubs] = n;
    parent->nsubs++;
    n->parent = parent;

    g_sd.treeModified = 1;
    update_title();
    tt_tree_fill();
    HTREEITEM it = tt_tree_find(g_ttTree, TreeView_GetRoot(g_ttTree), n);
    if (it)
    {
        TreeView_Select(g_ttTree, it, TVGN_CARET);
        TreeView_EnsureVisible(g_ttTree, it);
    }
    tt_node_select(n);
    SetFocus(g_ttEdName);
    SendMessageW(g_ttEdName, EM_SETSEL, 0, -1);
    SetStatus("added tech node under \"%s\" - set its InventionID and press Apply", parent->name);
}

static void tt_delete_node(void)
{
    if (!g_ttNode || !tt_is_node_section(g_ttNode) || tt_is_root_node(g_ttNode))
    {
        SetStatus("cannot delete: select a non-root invention node first");
        return;
    }
    char msg[512];
    snprintf(msg, sizeof(msg), "Delete tech node \"%s\" (%s) and all its children?",
             g_ttNode->name, tt_item_str(g_ttNode, "InventionID", "?"));
    if (MessageBoxA(g_main, msg, "InventionEditor", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    Section *parent = g_ttNode->parent;
    tt_remove_section(parent, g_ttNode);
    g_ttNode = 0;
    g_sd.treeModified = 1;
    update_title();
    tt_tree_fill();
    if (g_ttArea)
    {
        HTREEITEM it = tt_tree_find(g_ttTree, TreeView_GetRoot(g_ttTree), g_ttArea);
        if (it) TreeView_Select(g_ttTree, it, TVGN_CARET);
    }
    tt_panel_load();
    InvalidateRect(g_ttCanvas, 0, FALSE);
    SetStatus("tech node deleted");
}

static void tt_area_combo_fill(void)
{
    SendMessageW(g_ttAreaCombo, CB_RESETCONTENT, 0, 0);
    if (!g_tt) return;
    for (int i = 0; i < g_tt->nsubs; i++)
    {
        wchar_t buf[256];
        MultiByteToWideChar(UI_CP, 0, g_tt->subs[i]->name, -1, buf, 256);
        SendMessageW(g_ttAreaCombo, CB_ADDSTRING, 0, (LPARAM)buf);
    }
}

static void tt_layout(HWND hwnd)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int tw = 260, pw = 300;
    MoveWindow(g_ttTree, 0, 0, tw, h, TRUE);
    MoveWindow(g_ttCanvas, tw, 0, w - tw - pw, h, TRUE);

    int px = w - pw;
    MoveWindow(g_ttAreaCombo, px + 12, 8, pw - 24, 160, TRUE);
    static const int lblRows[6] = { 62, 118, 174, 230, 286, 342 };
    for (int i = 0; i < 6; i++)
        MoveWindow(g_ttLbl[i], px + 12, lblRows[i], pw - 24, 16, TRUE);
    MoveWindow(g_ttEdName, px + 12, 80, pw - 24, 22, TRUE);
    MoveWindow(g_ttEdInvid, px + 12, 136, pw - 24, 22, TRUE);
    MoveWindow(g_ttEdAngle, px + 12, 192, pw - 24, 22, TRUE);
    MoveWindow(g_ttEdRadius, px + 12, 248, pw - 24, 22, TRUE);
    MoveWindow(g_ttEdIconSize, px + 12, 304, pw - 24, 22, TRUE);
    MoveWindow(g_ttEdIconColor, px + 12, 360, pw - 24, 22, TRUE);
    MoveWindow(g_ttBtnApply, px + 12, 396, pw - 24, 28, TRUE);
    MoveWindow(g_ttBtnAdd, px + 12, 434, (pw - 36) / 2, 28, TRUE);
    MoveWindow(g_ttBtnDel, px + 24 + (pw - 36) / 2, 434, (pw - 36) / 2, 28, TRUE);
    MoveWindow(g_ttBtnOpenInv, px + 12, 472, pw - 24, 28, TRUE);
    MoveWindow(g_ttEdResolved, px + 12, 510, pw - 24, 80, TRUE);
}

static LRESULT CALLBACK TTPageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        g_ttTree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
            WS_CHILD | WS_VISIBLE | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT |
            TVS_SHOWSELALWAYS, 0, 0, 260, 100, hwnd, 0, g_inst, 0);
        SendMessageW(g_ttTree, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_ttCanvas = CreateWindowExW(0, L"TTCanvas", L"", WS_CHILD | WS_VISIBLE,
                                     260, 0, 100, 100, hwnd, 0, g_inst, 0);

        g_ttAreaCombo = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 100, 160,
            hwnd, (HMENU)IDC_TTAREA, g_inst, 0);
        SendMessageW(g_ttAreaCombo, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        const wchar_t *lbls[6] = {
            L"Node name", L"InventionID", L"Angle (deg)", L"Radius",
            L"IconSize (csv)", L"IconColor (csv)" };
        for (int i = 0; i < 6; i++)
        {
            g_ttLbl[i] = CreateWindowExW(0, L"STATIC", lbls[i], WS_CHILD | WS_VISIBLE,
                                         0, 0, 100, 16, hwnd, 0, g_inst, 0);
            SendMessageW(g_ttLbl[i], WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        }

        g_ttEdName = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_TTNAME, g_inst, 0);
        g_ttEdInvid = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_TTID, g_inst, 0);
        g_ttEdAngle = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_TTANGLE, g_inst, 0);
        g_ttEdRadius = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_TTRADIUS, g_inst, 0);
        g_ttEdIconSize = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_TTICONSIZE, g_inst, 0);
        g_ttEdIconColor = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_TTICOLOR, g_inst, 0);
        SendMessageW(g_ttEdName, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttEdInvid, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttEdAngle, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttEdRadius, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttEdIconSize, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttEdIconColor, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        g_ttBtnApply = CreateWindowExW(0, L"BUTTON", L"Apply changes", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                       0, 0, 10, 10, hwnd, (HMENU)IDC_TTAPPLY, g_inst, 0);
        g_ttBtnAdd = CreateWindowExW(0, L"BUTTON", L"Add child node", WS_CHILD | WS_VISIBLE,
                                     0, 0, 10, 10, hwnd, (HMENU)IDC_TTADD, g_inst, 0);
        g_ttBtnDel = CreateWindowExW(0, L"BUTTON", L"Delete node", WS_CHILD | WS_VISIBLE,
                                     0, 0, 10, 10, hwnd, (HMENU)IDC_TTDEL, g_inst, 0);
        g_ttBtnOpenInv = CreateWindowExW(0, L"BUTTON", L"Open Invention (edit table row)", WS_CHILD | WS_VISIBLE,
                                         0, 0, 10, 10, hwnd, (HMENU)IDC_TTOPENINV, g_inst, 0);
        g_ttEdResolved = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
                                         0, 0, 10, 10, hwnd, (HMENU)IDC_TTRESOLVED, g_inst, 0);
        SendMessageW(g_ttBtnApply, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttBtnAdd, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttBtnDel, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttBtnOpenInv, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_ttEdResolved, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        tt_layout(hwnd);
        tt_panel_load();
        return 0;
    }
    case WM_SIZE:
        tt_layout(hwnd);
        InvalidateRect(g_ttCanvas, 0, FALSE);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp))
        {
        case IDC_TTAPPLY: tt_panel_apply(); return 0;
        case IDC_TTADD: tt_add_node(); return 0;
        case IDC_TTDEL: tt_delete_node(); return 0;
        case IDC_TTOPENINV:
            if (g_ttNode && tt_is_node_section(g_ttNode))
            {
                snprintf(g_jumpId, sizeof(g_jumpId), "%s",
                         tt_item_str(g_ttNode, "InventionID", ""));
                if (g_jumpId[0])
                    SendMessageW(g_main, WM_APP_JUMPINV, 0, 0);
            }
            return 0;
        case IDC_TTAREA:
            if (HIWORD(wp) == CBN_SELCHANGE)
            {
                int idx = (int)SendMessageW(g_ttAreaCombo, CB_GETCURSEL, 0, 0);
                if (idx >= 0 && g_tt && idx < g_tt->nsubs)
                    tt_area_select(g_tt->subs[idx]);
            }
            return 0;
        }
        break;
    case WM_NOTIFY:
    {
        LPNMHDR hdr = (LPNMHDR)lp;
        if (hdr->hwndFrom == g_ttTree && hdr->code == TVN_SELCHANGEDW)
        {
            LPNMTREEVIEWW pn = (LPNMTREEVIEWW)lp;
            Section *s = (Section *)pn->itemNew.lParam;
            if (s)
            {
                if (tt_is_area(s))
                    tt_area_select(s);
                else if (tt_is_node_section(s))
                    tt_node_select(s);
                else
                {
                    g_ttNode = 0;
                    tt_panel_load();
                    SetStatus("section \"%s\" (kept as-is on save)", s->name);
                }
            }
            return 0;
        }
        break;
    }
    case WM_APP + 13: /* canvas click -> select node */
    {
        Section *s = (Section *)lp;
        if (s)
        {
            tt_node_select(s);
            HTREEITEM it = tt_tree_find(g_ttTree, TreeView_GetRoot(g_ttTree), s);
            if (it)
            {
                TreeView_Select(g_ttTree, it, TVGN_CARET);
                TreeView_EnsureVisible(g_ttTree, it);
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ================= dialogs ================= */

typedef struct {
    HWND dlg, combo, edId, edShort, edName, edDesc;
    int ok;
    char id[128], shortname[512], name[512], desc[4096];
    int target;
} AddDlgState;

static AddDlgState g_add;

static LRESULT CALLBACK AddDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        g_add.dlg = hwnd;
        g_add.combo = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            120, 12, 420, 200, hwnd, 0, g_inst, 0);
        SendMessageW(g_add.combo, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        for (int i = 0; i < g_sd.ntables; i++)
        {
            wchar_t buf[512];
            MultiByteToWideChar(UI_CP, 0, table_short_name(&g_sd.tables[i]), -1, buf, 512);
            SendMessageW(g_add.combo, CB_ADDSTRING, 0, (LPARAM)buf);
        }
        SendMessageW(g_add.combo, CB_SETCURSEL, 0, 0);

        const wchar_t *lbls[4] = { L"Category file:", L"ID:", L"Name (EN):", L"Description (EN):" };
        int ys[4] = { 12, 48, 84, 120 };
        for (int i = 0; i < 4; i++)
        {
            HWND l = CreateWindowExW(0, L"STATIC", lbls[i], WS_CHILD | WS_VISIBLE,
                                     12, ys[i], 100, 18, hwnd, 0, g_inst, 0);
            SendMessageW(l, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        }
        g_add.edId = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 120, 44, 420, 24, hwnd, 0, g_inst, 0);
        g_add.edShort = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 120, 80, 420, 24, hwnd, 0, g_inst, 0);
        g_add.edName = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 120, 116, 420, 24, hwnd, 0, g_inst, 0);
        g_add.edDesc = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL,
            120, 156, 420, 60, hwnd, 0, g_inst, 0);
        SendMessageW(g_add.edId, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_add.edShort, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_add.edName, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_add.edDesc, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        HWND ok = CreateWindowExW(0, L"BUTTON", L"Create Invention", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                                  300, 232, 130, 30, hwnd, (HMENU)1, g_inst, 0);
        HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
                                      440, 232, 100, 30, hwnd, (HMENU)2, g_inst, 0);
        SendMessageW(ok, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(cancel, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SetFocus(g_add.edId);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == 1)
        {
            char id[128];
            GetWindowTextA(g_add.edId, id, sizeof(id));
            char *p = id;
            while (*p == ' ' || *p == '\t') p++;
            if (!*p)
            {
                MessageBoxW(hwnd, L"ID cannot be empty.", L"InventionEditor", MB_OK | MB_ICONWARNING);
                return 0;
            }
            for (char *q = p; *q; q++)
            {
                if (*q == ' ' || *q == '\t' || *q == ',')
                {
                    MessageBoxW(hwnd, L"ID must not contain spaces or commas.", L"InventionEditor",
                                MB_OK | MB_ICONWARNING);
                    return 0;
                }
            }
            if (inv_id_exists(&g_sd, p))
            {
                MessageBoxW(hwnd, L"This ID already exists in the tables.", L"InventionEditor",
                            MB_OK | MB_ICONWARNING);
                return 0;
            }
            snprintf(g_add.id, sizeof(g_add.id), "%s", p);
            GetWindowTextA(g_add.edShort, g_add.shortname, sizeof(g_add.shortname));
            GetWindowTextA(g_add.edName, g_add.name, sizeof(g_add.name));
            GetWindowTextA(g_add.edDesc, g_add.desc, sizeof(g_add.desc));
            g_add.target = (int)SendMessageW(g_add.combo, CB_GETCURSEL, 0, 0);
            if (g_add.target < 0) g_add.target = 0;
            g_add.ok = 1;
            DestroyWindow(hwnd);
            return 0;
        }
        if (LOWORD(wp) == 2)
        {
            g_add.ok = 0;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        g_add.ok = 0;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int modal_add_invention(void)
{
    g_add.ok = 0;
    g_add.id[0] = 0;
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"INVAddDlg", L"Add Invention",
        WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 580, 320, g_main, 0, g_inst, 0);
    RECT rc;
    GetWindowRect(g_main, &rc);
    SetWindowPos(dlg, 0,
                 rc.left + (rc.right - rc.left - 580) / 2,
                 rc.top + (rc.bottom - rc.top - 320) / 2, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER);
    EnableWindow(g_main, FALSE);
    ShowWindow(dlg, SW_SHOW);

    MSG m;
    while (GetMessageW(&m, 0, 0, 0))
    {
        if (!IsDialogMessageW(dlg, &m))
        {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (!IsWindow(dlg)) break;
    }
    EnableWindow(g_main, TRUE);
    SetForegroundWindow(g_main);
    return g_add.ok;
}

static int modal_prompt(const wchar_t *title, const wchar_t *label, char *out, size_t outsz)
{
    static HWND ed;
    static int okv;
    okv = 0;
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"INVPrompt", title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU, 0, 0, 480, 150, g_main, 0, g_inst, 0);
    RECT rc;
    GetWindowRect(g_main, &rc);
    SetWindowPos(dlg, 0,
                 rc.left + (rc.right - rc.left - 480) / 2,
                 rc.top + (rc.bottom - rc.top - 150) / 2, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER);
    HWND lab = CreateWindowExW(0, L"STATIC", label, WS_CHILD | WS_VISIBLE,
                               12, 14, 440, 18, dlg, 0, g_inst, 0);
    SendMessageW(lab, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    ed = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                         12, 40, 440, 24, dlg, 0, g_inst, 0);
    SendMessageW(ed, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                              260, 80, 100, 28, dlg, (HMENU)1, g_inst, 0);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE,
                                  370, 80, 90, 28, dlg, (HMENU)2, g_inst, 0);
    SendMessageW(ok, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    SendMessageW(cancel, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
    SetFocus(ed);

    EnableWindow(g_main, FALSE);
    ShowWindow(dlg, SW_SHOW);

    MSG m;
    while (GetMessageW(&m, 0, 0, 0))
    {
        if (m.message == WM_COMMAND && m.hwnd == dlg && LOWORD(m.wParam) == 1)
        {
            GetWindowTextA(ed, out, (int)outsz);
            okv = 1;
            DestroyWindow(dlg);
            break;
        }
        if (m.message == WM_COMMAND && m.hwnd == dlg && LOWORD(m.wParam) == 2)
        {
            okv = 0;
            DestroyWindow(dlg);
            break;
        }
        if (m.message == WM_KEYDOWN && m.wParam == VK_RETURN)
        {
            GetWindowTextA(ed, out, (int)outsz);
            okv = 1;
            DestroyWindow(dlg);
            break;
        }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE)
        {
            okv = 0;
            DestroyWindow(dlg);
            break;
        }
        if (!IsDialogMessageW(dlg, &m))
        {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    EnableWindow(g_main, TRUE);
    SetForegroundWindow(g_main);
    return okv;
}

/* ================= add / dup / delete actions ================= */

static void do_add(void)
{
    if (!g_scanned) return;
    if (!modal_add_invention()) return;
    if (g_add.target < 0 || g_add.target >= g_sd.ntables) return;
    InvTable *t = &g_sd.tables[g_add.target];

    inv_add_row(t, g_add.id);
    int ri = 0;
    for (int j = 0; j < t->nrows; j++)
        if (!t->rows[j].skipped && strcmp(t->rows[j].cells[0], g_add.id) == 0)
        {
            ri = j;
            break;
        }
    InvRow *r = &t->rows[ri];

    char keybuf[128];
    snprintf(keybuf, sizeof(keybuf), "#iINV_S_%s#", g_add.id);
    inv_set_cell(t, r, "SHORT_NAME", keybuf);
    snprintf(keybuf, sizeof(keybuf), "#iINV_N_%s#", g_add.id);
    inv_set_cell(t, r, "NAME", keybuf);
    snprintf(keybuf, sizeof(keybuf), "#iINV_D_%s#", g_add.id);
    inv_set_cell(t, r, "DESCRIPTION", keybuf);
    if (g_add.name[0]) inv_set_cell(t, r, "NAME_TEXT", g_add.name);
    if (g_add.desc[0]) inv_set_cell(t, r, "DESCRIPTION_TEXT", g_add.desc);

    snprintf(keybuf, sizeof(keybuf), "INV_S_%s", g_add.id);
    gt_set(&g_sd, 'E', keybuf, g_add.shortname[0] ? g_add.shortname : g_add.name);
    snprintf(keybuf, sizeof(keybuf), "INV_N_%s", g_add.id);
    if (g_add.name[0]) gt_set(&g_sd, 'E', keybuf, g_add.name);
    snprintf(keybuf, sizeof(keybuf), "INV_D_%s", g_add.id);
    if (g_add.desc[0]) gt_set(&g_sd, 'E', keybuf, g_add.desc);

    refill_list();
    select_invention(g_add.target, ri);
    SetStatus("created invention \"%s\" in %ls (3 GameText keys added, English)",
              g_add.id, table_short_name(t));
    update_title();
}

static void do_duplicate(void)
{
    if (!g_scanned || g_selTi < 0 || g_selRi < 0) return;
    InvTable *t = &g_sd.tables[g_selTi];
    InvRow *r = &t->rows[g_selRi];
    char oldid[128], newid[128];
    snprintf(oldid, sizeof(oldid), "%s", inv_row_id(t, r));
    snprintf(newid, sizeof(newid), "%s_copy", oldid);
    if (!modal_prompt(L"Duplicate Invention", L"New ID for the copy:", newid, sizeof(newid)))
        return;
    if (!newid[0]) return;
    if (inv_id_exists(&g_sd, newid))
    {
        MessageBoxW(g_main, L"This ID already exists.", L"InventionEditor", MB_OK | MB_ICONWARNING);
        return;
    }
    inv_dup_row(t, r, newid);
    int ri = 0;
    for (int j = 0; j < t->nrows; j++)
        if (!t->rows[j].skipped && strcmp(t->rows[j].cells[0], newid) == 0)
        {
            ri = j;
            break;
        }
    InvRow *n = &t->rows[ri];

    static const char *cols[3] = { "SHORT_NAME", "NAME", "DESCRIPTION" };
    static const char *kpref[3] = { "INV_S_", "INV_N_", "INV_D_" };
    for (int k = 0; k < 3; k++)
    {
        const char *oldcell = inv_cell(t, r, cols[k]);
        const char *oldkey = marker_key(oldcell);
        char nk[160];
        snprintf(nk, sizeof(nk), "%s%s", kpref[k], newid);
        char nb[300];
        snprintf(nb, sizeof(nb), "#i%s#", nk);
        inv_set_cell(t, n, cols[k], nb);
        if (oldkey)
        {
            const char *en = gt_lookup(&g_sd, 'E', oldkey);
            const char *de = gt_lookup(&g_sd, 'G', oldkey);
            if (en) gt_set(&g_sd, 'E', nk, en);
            if (de) gt_set(&g_sd, 'G', nk, de);
        }
    }
    refill_list();
    select_invention(g_selTi, ri);
    SetStatus("duplicated \"%s\" as \"%s\"", oldid, newid);
    update_title();
}

static void do_delete(void)
{
    if (!g_scanned || g_selTi < 0 || g_selRi < 0) return;
    InvTable *t = &g_sd.tables[g_selTi];
    InvRow *r = &t->rows[g_selRi];
    const char *id = inv_row_id(t, r);
    int uses = tech_id_count(&g_sd, id);
    char msg[700];
    snprintf(msg, sizeof(msg),
             "Delete invention \"%s\"?\n\nIt is referenced by %d tech tree node(s).\n"
             "Those nodes will keep their InventionID (they will be marked in the tech tree).",
             id, uses);
    if (MessageBoxA(g_main, msg, "InventionEditor", MB_YESNO | MB_ICONWARNING) != IDYES)
        return;
    inv_delete_row(t, r);
    g_selTi = -1;
    g_selRi = -1;
    detail_build(-1, -1);
    refill_list();
    SetStatus("deleted invention \"%s\"", id);
    update_title();
}

/* ================= scan / save ================= */

static void refresh_all(void)
{
    g_tt = g_sd.treeRoot ? tt_find_section(g_sd.treeRoot, "TechTree") : 0;
    refill_list();
    tt_tree_fill();
    tt_area_combo_fill();
    g_ttArea = 0;
    g_ttNode = 0;
    tt_panel_load();
    if (g_tt && g_tt->nsubs > 0)
        tt_area_select(g_tt->subs[0]);
    InvalidateRect(g_ttCanvas, 0, FALSE);
    g_selTi = -1;
    g_selRi = -1;
    detail_build(-1, -1);
    if (g_nvis > 0)
    {
        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.state = LVIS_SELECTED | LVIS_FOCUSED;
        it.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
        SendMessageW(GetDlgItem(g_pageInv, 1), LVM_SETITEMSTATE, 0, (LPARAM)&it);
    }
}

static void do_scan(const wchar_t *root)
{
    if (g_scanned)
        inv_scan_free(&g_sd);
    g_scanned = 0;
    g_sd.treeRoot = 0;
    g_tt = 0;
    g_selTi = -1;
    g_selRi = -1;
    detail_build(-1, -1);
    ListView_DeleteAllItems(GetDlgItem(g_pageInv, 1));
    tt_tree_fill();
    update_buttons();
    update_title();

    char err[512];
    if (!inv_scan(&g_sd, root, err, sizeof(err)))
    {
        MessageBoxA(g_main, err, "InventionEditor - scan failed", MB_OK | MB_ICONERROR);
        return;
    }
    g_scanned = 1;

    int total = 0;
    for (int i = 0; i < g_sd.ntables; i++)
        total += g_sd.tables[i].nrows - g_sd.tables[i].nskip;

    refresh_all();
    update_buttons();
    update_title();
    SetStatus("scanned \"%ls\": %d inventions in %d category files, %d GameText files, tech tree %s",
              g_sd.gameRoot, total, g_sd.ntables, g_sd.ngt,
              g_tt ? "loaded" : "MISSING");
}

static void do_save_all(void)
{
    if (!g_scanned) return;
    char err[512];
    int wrote = 0;
    if (!inv_save_all(&g_sd, err, sizeof(err), &wrote))
    {
        MessageBoxA(g_main, err, "InventionEditor - save failed", MB_OK | MB_ICONERROR);
        return;
    }
    update_title();
    if (wrote == 0)
        SetStatus("nothing modified - no files written");
    else
        SetStatus("saved %d file(s) into %ls", wrote, g_sd.gameRoot);
}

static void auto_scan_exe_dir(void)
{
    wchar_t exe[1024];
    GetModuleFileNameW(0, exe, 1024);
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) *slash = 0;
    wchar_t probe[1100];
    swprintf(probe, 1100, L"%ls\\Game_Inf", exe);
    DWORD attr = GetFileAttributesW(probe);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
    {
        do_scan(exe);
    }
    else
    {
        SetStatus("not in the game folder (no Game_Inf next to the exe) - press Scan Game "
                  "and pick the game folder");
        update_buttons();
        update_title();
    }
}

static void browse_and_scan(void)
{
    BROWSEINFOW bi;
    memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = g_main;
    bi.lpszTitle = L"Pick the game folder (contains Game_Inf):";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t dir[1024];
    if (SHGetPathFromIDListW(pidl, dir))
        do_scan(dir);
    CoTaskMemFree(pidl);
}

/* ================= main window ================= */

static void layout_main(void)
{
    RECT rc;
    GetClientRect(g_main, &rc);
    int w = rc.right, h = rc.bottom;
    MoveWindow(g_status, 0, h - STAT_H, w, STAT_H, TRUE);
    MoveWindow(g_pageInv, 0, TOOLBAR_H, w, h - TOOLBAR_H - STAT_H, TRUE);
    MoveWindow(g_pageTT, 0, TOOLBAR_H, w, h - TOOLBAR_H - STAT_H, TRUE);

    int x = 8;
    int btnW = 96;
    MoveWindow(g_btnScan, x, 4, btnW, 26, TRUE); x += btnW + 6;
    MoveWindow(g_btnSave, x, 4, btnW, 26, TRUE); x += btnW + 6;
    MoveWindow(g_btnAdd, x, 4, 60, 26, TRUE); x += 66;
    MoveWindow(g_btnDup, x, 4, 70, 26, TRUE); x += 76;
    MoveWindow(g_btnDel, x, 4, 60, 26, TRUE); x += 66;
    MoveWindow(g_btnTT, x, 4, 84, 26, TRUE); x += 90;
    MoveWindow(g_btnAbout, x, 4, 60, 26, TRUE); x += 66;
    MoveWindow(g_lblFilter, x, 8, 44, 18, TRUE); x += 48;
    MoveWindow(g_edFilter, x, 4, w - x - 12, 24, TRUE);
}

static int maybe_save(void)
{
    if (!g_scanned || !is_dirty()) return 1;
    int r = MessageBoxW(g_main, L"Save changes to the game files?", L"InventionEditor",
                        MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return 0;
    if (r == IDYES)
    {
        do_save_all();
        if (is_dirty()) return 0;
    }
    return 1;
}

static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CREATE:
    {
        /* toolbar */
        g_btnScan = CreateWindowExW(0, L"BUTTON", L"Scan Game", WS_CHILD | WS_VISIBLE,
                                    0, 0, 10, 10, hwnd, (HMENU)IDB_SCAN, g_inst, 0);
        g_btnSave = CreateWindowExW(0, L"BUTTON", L"Save All", WS_CHILD | WS_VISIBLE,
                                    0, 0, 10, 10, hwnd, (HMENU)IDB_SAVE, g_inst, 0);
        g_btnAdd = CreateWindowExW(0, L"BUTTON", L"Add", WS_CHILD | WS_VISIBLE,
                                   0, 0, 10, 10, hwnd, (HMENU)IDB_ADD, g_inst, 0);
        g_btnDup = CreateWindowExW(0, L"BUTTON", L"Duplicate", WS_CHILD | WS_VISIBLE,
                                   0, 0, 10, 10, hwnd, (HMENU)IDB_DUP, g_inst, 0);
        g_btnDel = CreateWindowExW(0, L"BUTTON", L"Delete", WS_CHILD | WS_VISIBLE,
                                   0, 0, 10, 10, hwnd, (HMENU)IDB_DEL, g_inst, 0);
        g_btnTT = CreateWindowExW(0, L"BUTTON", L"Tech Tree", WS_CHILD | WS_VISIBLE,
                                  0, 0, 10, 10, hwnd, (HMENU)IDB_TT, g_inst, 0);
        g_btnAbout = CreateWindowExW(0, L"BUTTON", L"About", WS_CHILD | WS_VISIBLE,
                                     0, 0, 10, 10, hwnd, (HMENU)IDB_ABOUT, g_inst, 0);
        g_lblFilter = CreateWindowExW(0, L"STATIC", L"Filter:", WS_CHILD | WS_VISIBLE,
                                      0, 0, 10, 10, hwnd, 0, g_inst, 0);
        g_edFilter = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)IDC_FILTER, g_inst, 0);
        SendMessageW(g_btnScan, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_btnSave, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_btnAdd, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_btnDup, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_btnDel, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_btnTT, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_btnAbout, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_lblFilter, WM_SETFONT, (WPARAM)g_fontUI, TRUE);
        SendMessageW(g_edFilter, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        /* pages */
        g_pageInv = CreateWindowExW(0, L"INVEPage", L"", WS_CHILD | WS_VISIBLE,
                                    0, TOOLBAR_H, 100, 100, hwnd, 0, g_inst, 0);
        g_pageTT = CreateWindowExW(0, L"TTEPage", L"", WS_CHILD,
                                   0, TOOLBAR_H, 100, 100, hwnd, 0, g_inst, 0);

        g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                                   0, 0, 100, STAT_H, hwnd, 0, g_inst, 0);
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_fontUI, TRUE);

        layout_main();
        update_buttons();
        update_title();
        PostMessageW(hwnd, WM_APP_AUTOSCAN, 0, 0);
        return 0;
    }
    case WM_APP_AUTOSCAN:
        auto_scan_exe_dir();
        return 0;
    case WM_APP_JUMPINV:
        jump_to_invention(g_jumpId);
        return 0;
    case WM_SIZE:
        layout_main();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp))
        {
        case IDB_SCAN:
            if (g_scanned)
            {
                do_scan(g_sd.gameRoot);
            }
            else
            {
                wchar_t exe[1024];
                GetModuleFileNameW(0, exe, 1024);
                wchar_t *slash = wcsrchr(exe, L'\\');
                if (slash) *slash = 0;
                wchar_t probe[1100];
                swprintf(probe, 1100, L"%ls\\Game_Inf", exe);
                DWORD attr = GetFileAttributesW(probe);
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
                    do_scan(exe);
                else
                    browse_and_scan();
            }
            return 0;
        case IDB_SAVE: do_save_all(); return 0;
        case IDB_ADD: do_add(); return 0;
        case IDB_DUP: do_duplicate(); return 0;
        case IDB_DEL: do_delete(); return 0;
        case IDB_TT:
            g_pageIsTT = !g_pageIsTT;
            ShowWindow(g_pageTT, g_pageIsTT ? SW_SHOW : SW_HIDE);
            ShowWindow(g_pageInv, g_pageIsTT ? SW_HIDE : SW_SHOW);
            if (g_pageIsTT)
            {
                InvalidateRect(g_ttCanvas, 0, FALSE);
                SetStatus("Tech tree view - double-click a node to open its invention");
            }
            return 0;
        case IDB_ABOUT:
            MessageBoxW(hwnd,
                L"InventionEditor for Haegemonia: Legions of Iron\n\n"
                L"Edits Game_Inf\\Inventions\\*.txt (invention tables),\n"
                L"Game_Inf\\techtree.inf and the GameText files.\n\n"
                L"Scan Game loads everything from the game folder next to this exe\n"
                L"(or from a folder you pick). Save All writes back only the files\n"
                L"you actually changed - untouched files stay byte-identical.\n\n"
                L"Add creates a new invention row + English GameText keys.\n"
                L"Tech Tree view: drag nodes to move them, double-click a node\n"
                L"to open its invention row.",
                L"About InventionEditor", MB_OK | MB_ICONINFORMATION);
            return 0;
        case IDC_FILTER:
            if (HIWORD(wp) == EN_CHANGE)
                refill_list();
            return 0;
        }
        break;
    case WM_CLOSE:
        if (maybe_save())
            DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ================= entry ================= */

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    g_inst = inst;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    g_fontUI = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, L"Segoe UI");
    g_fontNode = CreateFontW(-16, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH, L"Segoe UI");
    g_fontId = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH, L"Segoe UI");
    g_fontRoot = CreateFontW(-18, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH, L"Segoe UI");

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);

    wc.lpszClassName = L"INVEMain";
    wc.lpfnWndProc = MainProc;
    wc.hIcon = LoadIconW(0, (LPCWSTR)IDI_APPLICATION);
    RegisterClassExW(&wc);

    wc.lpszClassName = L"INVEPage";
    wc.lpfnWndProc = InvPageProc;
    wc.hIcon = 0;
    RegisterClassExW(&wc);

    wc.lpszClassName = L"TTEPage";
    wc.lpfnWndProc = TTPageProc;
    RegisterClassExW(&wc);

    wc.lpszClassName = L"TTCanvas";
    wc.lpfnWndProc = TTCanvasProc;
    RegisterClassExW(&wc);

    wc.lpszClassName = L"INVDetail";
    wc.lpfnWndProc = DetailProc;
    RegisterClassExW(&wc);

    wc.lpszClassName = L"INVAddDlg";
    wc.lpfnWndProc = AddDlgProc;
    RegisterClassExW(&wc);

    g_main = CreateWindowExW(0, L"INVEMain", L"InventionEditor",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1460, 880, 0, 0, inst, 0);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);

    MSG m;
    while (GetMessageW(&m, 0, 0, 0))
    {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
