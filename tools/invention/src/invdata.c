#include "invdata.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* ---------------- small helpers ---------------- */

static char g_err[512];

static void *xm(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) { strcpy(g_err, "out of memory"); }
    return p;
}

static char *xd(const char *s)
{
    char *p = xm(strlen(s) + 1);
    if (p) strcpy(p, s);
    return p;
}

static char *xdn(const char *s, size_t n)
{
    char *p = xm(n + 1);
    if (p) { memcpy(p, s, n); p[n] = 0; }
    return p;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    return s;
}

static int ieq(const char *a, const char *b)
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

static void norm_path(const char *in, wchar_t *out, size_t n)
{
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 1 < n; i++)
    {
        out[j++] = in[i] == '/' ? L'\\' : (wchar_t)(unsigned char)in[i];
    }
    out[j] = 0;
}

static int read_all(const wchar_t *path, char **out, size_t *outsz)
{
    FILE *f = _wfopen(path, L"rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = xm(sz + 1);
    if (!buf) { fclose(f); return 0; }
    if (fread(buf, 1, sz, f) != (size_t)sz) { free(buf); fclose(f); return 0; }
    fclose(f);
    buf[sz] = 0;
    *out = buf;
    *outsz = sz;
    return 1;
}

/* split a raw buffer into lines (without EOL). eol = "\r\n" if seen else "\n" */
static char **split_lines(char *buf, size_t sz, int *nlines, const char **eol)
{
    int cap = 64, n = 0;
    char **lines = xm(cap * sizeof(char *));
    *eol = "\n";
    for (size_t i = 0; i < sz; i++)
        if (buf[i] == '\r') { *eol = "\r\n"; break; }
    size_t start = 0;
    for (size_t i = 0; i <= sz; i++)
    {
        if (i == sz || buf[i] == '\n')
        {
            size_t end = i;
            if (end > start && buf[end - 1] == '\r') end--;
            if (n == cap) { cap *= 2; lines = realloc(lines, cap * sizeof(char *)); }
            lines[n++] = xdn(buf + start, end - start);
            start = i + 1;
        }
    }
    /* drop a trailing empty line produced by a final newline */
    if (n > 0 && lines[n - 1][0] == 0)
    {
        free(lines[n - 1]);
        n--;
    }
    *nlines = n;
    return lines;
}

static void free_lines(char **lines, int n)
{
    for (int i = 0; i < n; i++) free(lines[i]);
    free(lines);
}

/* tab-split a line into cells (raw, untrimmed) */
static char **split_cells(char *line, int *ncells)
{
    int cap = 16, n = 0;
    char **cells = xm(cap * sizeof(char *));
    char *p = line;
    for (;;)
    {
        char *start = p;
        while (*p && *p != '\t') p++;
        if (n == cap) { cap *= 2; cells = realloc(cells, cap * sizeof(char *)); }
        cells[n++] = xdn(start, p - start);
        if (!*p) break;
        p++;
    }
    *ncells = n;
    return cells;
}

static void free_cells(char **cells, int n)
{
    for (int i = 0; i < n; i++) free(cells[i]);
    free(cells);
}

static int looks_like_id(const char *s)
{
    for (const char *p = s; *p; p++)
    {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))
            return 1;
    }
    return 0;
}

/* ---------------- invention tables ---------------- */

static int table_load(InvTable *t, char *err, size_t errsz)
{
    char *buf; size_t sz;
    if (!read_all(t->path, &buf, &sz))
    {
        snprintf(err, errsz, "cannot read %ls", t->path);
        return 0;
    }
    int nlines; const char *eol;
    char **lines = split_lines(buf, sz, &nlines, &eol);
    free(buf);
    t->eol = eol;
    t->modified = 0;

    if (nlines == 0)
    {
        t->title = xd("");
        t->hdrline = xd("");
        t->headers = 0; t->ncols = 0;
        t->rows = 0; t->nrows = 0; t->nskip = 0;
        free_lines(lines, nlines);
        return 1;
    }

    t->title = xd(lines[0]);

    /* find the field-header line: first line whose first cell is "ID";
       if the NEXT line also starts with "ID", that one is the field header. */
    int hidx = -1;
    for (int i = 1; i < nlines; i++)
    {
        int nc; char **c = split_cells(lines[i], &nc);
        int isid = nc > 0 && ieq(trim(c[0]), "ID");
        free_cells(c, nc);
        if (isid)
        {
            if (i + 1 < nlines)
            {
                int nc2; char **c2 = split_cells(lines[i + 1], &nc2);
                int isid2 = nc2 > 0 && ieq(trim(c2[0]), "ID");
                free_cells(c2, nc2);
                if (isid2)
                {
                    t->hdrline = xd(lines[i]);
                    hidx = i + 1;
                    break;
                }
            }
            t->hdrline = xd("");
            hidx = i;
            break;
        }
    }

    if (hidx < 0)
    {
        /* no header - treat whole file as title-only */
        t->hdrline = xd("");
        t->headers = 0; t->ncols = 0;
        t->rows = 0; t->nrows = 0; t->nskip = 0;
        for (int i = 1; i < nlines; i++)
        {
            t->rows = realloc(t->rows, (t->nrows + 1) * sizeof(InvRow));
            InvRow *r = &t->rows[t->nrows];
            r->skipped = 1;
            r->cells = 0; r->ncells = 0;
            r->raw = xd(lines[i]);
            t->nrows++; t->nskip++;
        }
        free_lines(lines, nlines);
        return 1;
    }

    t->headers = split_cells(lines[hidx], &t->ncols);

    int rcap = 32; t->nrows = 0; t->nskip = 0;
    t->rows = xm(rcap * sizeof(InvRow));
    for (int i = hidx + 1; i < nlines; i++)
    {
        int nc; char **c = split_cells(lines[i], &nc);
        char *id = trim(c[0]);
        int isdata = nc > 0 && looks_like_id(id);
        if (t->nrows == rcap) { rcap *= 2; t->rows = realloc(t->rows, rcap * sizeof(InvRow)); }
        InvRow *r = &t->rows[t->nrows];
        if (isdata)
        {
            r->skipped = 0;
            r->cells = c; r->ncells = nc;
            r->raw = 0;
        }
        else
        {
            r->skipped = 1;
            r->cells = 0; r->ncells = 0;
            r->raw = xd(lines[i]);
            free_cells(c, nc);
            t->nskip++;
        }
        t->nrows++;
    }
    free_lines(lines, nlines);
    return 1;
}

static int table_save(InvTable *t, char *err, size_t errsz)
{
    FILE *f = _wfopen(t->path, L"wb");
    if (!f)
    {
        snprintf(err, errsz, "cannot write %ls", t->path);
        return 0;
    }
    fprintf(f, "%s%s", t->title, t->eol);
    if (t->hdrline && t->hdrline[0])
        fprintf(f, "%s%s", t->hdrline, t->eol);
    if (t->ncols > 0)
    {
        for (int j = 0; j < t->ncols; j++)
        {
            if (j > 0) fputc('\t', f);
            fputs(t->headers[j], f);
        }
        fprintf(f, "%s", t->eol);
    }
    for (int i = 0; i < t->nrows; i++)
    {
        InvRow *r = &t->rows[i];
        if (r->skipped)
        {
            fprintf(f, "%s%s", r->raw, t->eol);
        }
        else
        {
            for (int j = 0; j < r->ncells; j++)
            {
                if (j > 0) fputc('\t', f);
                fputs(r->cells[j], f);
            }
            fprintf(f, "%s", t->eol);
        }
    }
    fclose(f);
    t->modified = 0;
    return 1;
}

/* ---------------- GameText ---------------- */

static int gt_load(GameTextFile *gt, char lang, const wchar_t *path, char *err, size_t errsz)
{
    wcscpy(gt->path, path);
    gt->lang = lang;
    gt->modified = 0;
    gt->preamble = 0;
    gt->secs = 0; gt->nsecs = 0;

    char *buf; size_t sz;
    if (!read_all(path, &buf, &sz))
    {
        snprintf(err, errsz, "cannot read %ls", path);
        return 0;
    }
    gt->eol = "\n";
    for (size_t i = 0; i + 1 < sz; i++)
        if (buf[i] == '\r') { gt->eol = "\r\n"; break; }
    gt->hadFinalEol = sz > 0 && buf[sz - 1] == '\n';

    /* preamble: bytes before the first line starting with '[' */
    size_t pos = 0;
    while (pos < sz)
    {
        if (buf[pos] == '[') break;
        pos++;
    }
    gt->preamble = xdn(buf, pos);

    int cap = 64;
    gt->secs = xm(cap * sizeof(GtSection));
    while (pos < sz && buf[pos] == '[')
    {
        /* key */
        size_t kend = pos + 1;
        while (kend < sz && buf[kend] != ']' && buf[kend] != '\n' && buf[kend] != '\r') kend++;
        if (kend >= sz || buf[kend] != ']')
        {
            snprintf(err, errsz, "bad GameText section in %ls", path);
            return 0;
        }
        char *key = xdn(buf + pos + 1, kend - pos - 1);
        /* skip to end of the key line */
        size_t lp = kend + 1;
        while (lp < sz && buf[lp] != '\n') lp++;
        size_t content = (lp < sz) ? lp + 1 : lp;
        /* find next section start: next line that begins with '[' */
        size_t scan = content;
        size_t cend = sz;
        while (scan < sz)
        {
            if (buf[scan] == '[') { cend = scan; break; }
            while (scan < sz && buf[scan] != '\n') scan++;
            if (scan < sz) scan++;
        }
        if (gt->nsecs == cap) { cap *= 2; gt->secs = realloc(gt->secs, cap * sizeof(GtSection)); }
        gt->secs[gt->nsecs].key = key;
        gt->secs[gt->nsecs].content = xdn(buf + content, cend - content);
        gt->nsecs++;
        pos = cend;
    }
    free(buf);
    return 1;
}

static int gt_save(GameTextFile *gt, char *err, size_t errsz)
{
    FILE *f = _wfopen(gt->path, L"wb");
    if (!f)
    {
        snprintf(err, errsz, "cannot write %ls", gt->path);
        return 0;
    }
    if (gt->preamble) fputs(gt->preamble, f);
    for (int i = 0; i < gt->nsecs; i++)
    {
        fprintf(f, "[%s]%s%s", gt->secs[i].key, gt->eol, gt->secs[i].content);
    }
    fclose(f);
    gt->modified = 0;
    return 1;
}

static const GtSection *gt_find(const GameTextFile *gt, const char *key)
{
    for (int i = 0; i < gt->nsecs; i++)
        if (strcmp(gt->secs[i].key, key) == 0) return &gt->secs[i];
    return 0;
}

static GameTextFile *gt_preferred_target(ScanData *sd, char lang)
{
    GameTextFile *fallback = 0;
    for (int i = sd->ngt - 1; i >= 0; i--)
    {
        if (sd->gt[i].lang != lang) continue;
        if (wcsstr(sd->gt[i].path, L"PATCH")) return &sd->gt[i];
        if (wcsstr(sd->gt[i].path, L"NEW")) fallback = &sd->gt[i];
        if (!fallback) fallback = &sd->gt[i];
    }
    return fallback;
}

/* ---------------- public API ---------------- */

const char *inv_row_id(const InvTable *t, const InvRow *r)
{
    if (!r || r->skipped || r->ncells < 1) return "";
    return r->cells[0];
}

const char *inv_cell(const InvTable *t, const InvRow *r, const char *col)
{
    if (!r || r->skipped) return "";
    for (int j = 0; j < t->ncols; j++)
    {
        if (ieq(t->headers[j], col))
            return j < r->ncells ? r->cells[j] : "";
    }
    return "";
}

void inv_set_cell(InvTable *t, InvRow *r, const char *col, const char *val)
{
    if (!r || r->skipped) return;
    int idx = -1;
    for (int j = 0; j < t->ncols; j++)
        if (ieq(t->headers[j], col)) { idx = j; break; }
    if (idx < 0) return;
    if (idx >= r->ncells)
    {
        int old = r->ncells;
        r->cells = realloc(r->cells, (idx + 1) * sizeof(char *));
        for (int j = old; j <= idx; j++) r->cells[j] = xd("");
        r->ncells = idx + 1;
    }
    free(r->cells[idx]);
    r->cells[idx] = xd(val ? val : "");
    t->modified = 1;
}

const char *marker_key(const char *cell)
{
    if (!cell || cell[0] != '#' || cell[1] != 'i') return 0;
    size_t n = strlen(cell);
    if (n < 4 || cell[n - 1] != '#') return 0;
    static char key[256];
    size_t k = n - 3;
    if (k >= sizeof(key)) k = sizeof(key) - 1;
    memcpy(key, cell + 2, k);
    key[k] = 0;
    return key;
}

const char *gt_lookup(const ScanData *sd, char lang, const char *key)
{
    static char g_lk[2][4096];
    static int g_lki = 0;
    g_lki ^= 1;
    char *out = g_lk[g_lki];
    for (int i = sd->ngt - 1; i >= 0; i--)
    {
        if (sd->gt[i].lang != lang) continue;
        const GtSection *s = gt_find(&sd->gt[i], key);
        if (s)
        {
            size_t n = strlen(s->content);
            while (n > 0 && (s->content[n - 1] == '\n' || s->content[n - 1] == '\r'))
                n--;
            if (n >= 4096) n = 4095;
            memcpy(out, s->content, n);
            out[n] = 0;
            return out;
        }
    }
    return 0;
}

GameTextFile *gt_owner(const ScanData *sd, char lang, const char *key)
{
    for (int i = sd->ngt - 1; i >= 0; i--)
    {
        if (sd->gt[i].lang != lang) continue;
        if (gt_find(&sd->gt[i], key)) return (GameTextFile *)&sd->gt[i];
    }
    return 0;
}

int gt_set(ScanData *sd, char lang, const char *key, const char *text)
{
    if (!key || !*key) return 0;
    GameTextFile *t = gt_owner(sd, lang, key);
    if (!t)
    {
        t = gt_preferred_target(sd, lang);
        if (!t) return 0;
        if (gt_find(t, key))
        {
            /* can only happen if preferred file was skipped by gt_owner */
            t = (GameTextFile *)gt_owner(sd, lang, key);
            if (!t) return 0;
        }
        else
        {
            /* append a new section */
            if (!t->hadFinalEol && t->nsecs > 0)
            {
                GtSection *last = &t->secs[t->nsecs - 1];
                size_t n = strlen(last->content);
                if (n == 0 || last->content[n - 1] != '\n')
                {
                    last->content = realloc(last->content, n + 4);
                    strcat(last->content, t->eol);
                }
            }
            t->secs = realloc(t->secs, (t->nsecs + 1) * sizeof(GtSection));
            t->secs[t->nsecs].key = xd(key);
            t->secs[t->nsecs].content = xd(text ? text : "");
            size_t n = strlen(t->secs[t->nsecs].content);
            t->secs[t->nsecs].content = realloc(t->secs[t->nsecs].content, n + 4);
            strcat(t->secs[t->nsecs].content, t->eol);
            t->nsecs++;
            t->hadFinalEol = 1;
            t->modified = 1;
            return 1;
        }
    }
    GtSection *s = (GtSection *)gt_find(t, key);
    if (!s) return 0;
    free(s->content);
    s->content = xd(text ? text : "");
    size_t n = strlen(s->content);
    s->content = realloc(s->content, n + 4);
    strcat(s->content, t->eol);
    t->modified = 1;
    return 1;
}

int inv_row_display_name(const ScanData *sd, const InvTable *t, const InvRow *r,
                         char *out, size_t n)
{
    const char *name = inv_cell(t, r, "NAME");
    const char *txt = inv_cell(t, r, "NAME_TEXT");
    if (name[0])
    {
        const char *key = marker_key(name);
        if (key)
        {
            const char *v = gt_lookup(sd, 'E', key);
            if (v && v[0]) { snprintf(out, n, "%s", v); return 1; }
        }
        else
        {
            snprintf(out, n, "%s", name);
            return 1;
        }
    }
    if (txt[0]) { snprintf(out, n, "%s", txt); return 1; }
    snprintf(out, n, "%s", inv_row_id(t, r));
    return 1;
}

InvRow *inv_find_row(ScanData *sd, const char *id, InvTable **tbl)
{
    for (int i = 0; i < sd->ntables; i++)
    {
        InvTable *t = &sd->tables[i];
        for (int j = 0; j < t->nrows; j++)
        {
            if (t->rows[j].skipped) continue;
            if (ieq(t->rows[j].cells[0], id))
            {
                if (tbl) *tbl = t;
                return &t->rows[j];
            }
        }
    }
    return 0;
}

int inv_id_exists(ScanData *sd, const char *id)
{
    return inv_find_row(sd, id, 0) != 0;
}

int inv_add_row(InvTable *t, const char *id)
{
    /* insert before trailing skipped rows */
    int idx = t->nrows - t->nskip;
    t->rows = realloc(t->rows, (t->nrows + 1) * sizeof(InvRow));
    memmove(&t->rows[idx + 1], &t->rows[idx], (t->nrows - idx) * sizeof(InvRow));
    InvRow *r = &t->rows[idx];
    r->skipped = 0;
    r->raw = 0;
    r->ncells = t->ncols > 0 ? t->ncols : 1;
    r->cells = xm(r->ncells * sizeof(char *));
    for (int j = 0; j < r->ncells; j++) r->cells[j] = xd("");
    free(r->cells[0]);
    r->cells[0] = xd(id ? id : "new_invention");
    t->nrows++;
    t->modified = 1;
    return 1;
}

int inv_dup_row(InvTable *t, const InvRow *r, const char *newid)
{
    if (!r || r->skipped) return 0;
    int idx = -1;
    for (int j = 0; j < t->nrows; j++)
        if (&t->rows[j] == r) { idx = j; break; }
    if (idx < 0) return 0;
    t->rows = realloc(t->rows, (t->nrows + 1) * sizeof(InvRow));
    memmove(&t->rows[idx + 1], &t->rows[idx], (t->nrows - idx) * sizeof(InvRow));
    InvRow *n = &t->rows[idx + 1];
    n->skipped = 0;
    n->raw = 0;
    n->ncells = r->ncells;
    n->cells = xm((n->ncells ? n->ncells : 1) * sizeof(char *));
    for (int j = 0; j < n->ncells; j++) n->cells[j] = xd(r->cells[j]);
    free(n->cells[0]);
    n->cells[0] = xd(newid ? newid : "");
    t->nrows++;
    t->modified = 1;
    return 1;
}

int inv_delete_row(InvTable *t, InvRow *r)
{
    for (int j = 0; j < t->nrows; j++)
    {
        if (&t->rows[j] != r) continue;
        if (r->skipped)
            free(r->raw);
        else
        {
            for (int k = 0; k < r->ncells; k++) free(r->cells[k]);
            free(r->cells);
        }
        memmove(&t->rows[j], &t->rows[j + 1], (t->nrows - j - 1) * sizeof(InvRow));
        t->nrows--;
        t->modified = 1;
        return 1;
    }
    return 0;
}

int tech_id_count(ScanData *sd, const char *id)
{
    if (!sd->treeRoot) return 0;
    Section *tt = tt_find_section(sd->treeRoot, "TechTree");
    if (!tt) return 0;
    int cnt = 0;
    for (int a = 0; a < tt->nsubs; a++)
    {
        Section *area = tt->subs[a];
        for (int i = 0; i < area->nsubs; i++)
        {
            Section *ns = area->subs[i];
            if (strcmp(ns->name, "Node") != 0) continue;
            for (int j = 0; j < ns->nsubs; j++)
            {
                Section *stack[512];
                int top = 0;
                stack[top++] = ns->subs[j];
                while (top > 0)
                {
                    Section *s = stack[--top];
                    if (ieq(tt_item_str(s, "InventionID", ""), id)) cnt++;
                    for (int k = 0; k < s->nsubs && top < 512; k++) stack[top++] = s->subs[k];
                }
            }
        }
    }
    return cnt;
}

/* ---------------- scan ---------------- */

void inv_scan_free(ScanData *sd)
{
    for (int i = 0; i < sd->ntables; i++)
    {
        InvTable *t = &sd->tables[i];
        free(t->title);
        free(t->hdrline);
        for (int j = 0; j < t->ncols; j++) free(t->headers[j]);
        free(t->headers);
        for (int j = 0; j < t->nrows; j++)
        {
            if (t->rows[j].skipped) free(t->rows[j].raw);
            else free_cells(t->rows[j].cells, t->rows[j].ncells);
        }
        free(t->rows);
    }
    free(sd->tables);
    sd->tables = 0; sd->ntables = 0;

    for (int i = 0; i < sd->ngt; i++)
    {
        GameTextFile *gt = &sd->gt[i];
        free(gt->preamble);
        for (int j = 0; j < gt->nsecs; j++)
        {
            free(gt->secs[j].key);
            free(gt->secs[j].content);
        }
        free(gt->secs);
    }
    sd->ngt = 0;

    if (sd->treeRoot) tt_free(sd->treeRoot);
    sd->treeRoot = 0;
    sd->treeModified = 0;
}

int inv_scan(ScanData *sd, const wchar_t *gameRoot, char *err, size_t errsz)
{
    memset(sd, 0, sizeof(*sd));
    wcscpy(sd->gameRoot, gameRoot);

    /* invention areas -> table files */
    wchar_t ap[1100];
    swprintf(ap, 1100, L"%ls\\Game_Inf\\inventionareas.inf", gameRoot);
    Section *areas = tt_load_file(ap, err, errsz);
    if (!areas)
    {
        snprintf(err, errsz, "cannot load inventionareas.inf from\n%ls", ap);
        return 0;
    }

    int cap = 16;
    sd->tables = xm(cap * sizeof(InvTable));
    /* collect FileName entries (dedupe) */
    for (int i = 0; i < areas->nsubs; i++)
    {
        Section *cat = areas->subs[i];
        for (int j = 0; j < cat->nsubs; j++)
        {
            Section *slot = cat->subs[j];
            Item *fn = tt_find_item(slot, "FileName");
            if (!fn || fn->nvals < 1 || fn->vals[0].type != 0) continue;
            wchar_t rel[900], full[1100];
            norm_path(fn->vals[0].str, rel, 900);
            swprintf(full, 1100, L"%ls\\%ls", gameRoot, rel);
            int dup = 0;
            for (int k = 0; k < sd->ntables; k++)
                if (wcscmp(sd->tables[k].path, full) == 0) { dup = 1; break; }
            if (dup) continue;
            if (sd->ntables == cap) { cap *= 2; sd->tables = realloc(sd->tables, cap * sizeof(InvTable)); }
            InvTable *t = &sd->tables[sd->ntables];
            memset(t, 0, sizeof(*t));
            wcscpy(t->path, full);
            if (!table_load(t, err, errsz))
            {
                inv_scan_free(sd);
                tt_free(areas);
                return 0;
            }
            sd->ntables++;
        }
    }
    tt_free(areas);

    /* tech tree */
    swprintf(sd->treePath, 1024, L"%ls\\Game_Inf\\techtree.inf", gameRoot);
    sd->treeRoot = tt_load_file(sd->treePath, err, errsz);
    if (!sd->treeRoot)
    {
        inv_scan_free(sd);
        return 0;
    }

    /* GameText (load order = precedence: E, NEW, PATCH) */
    static const wchar_t *names[2][3] = {
        { L"GAMETEXT_E.txt", L"GAMETEXT_NEW_E.txt", L"GAMETEXT_PATCH_E.txt" },
        { L"GAMETEXT_G.txt", L"GAMETEXT_NEW_G.txt", L"GAMETEXT_PATCH_G.txt" }
    };
    static const char langs[2] = { 'E', 'G' };
    static const wchar_t *dirs[2] = { L"English", L"German" };
    sd->ngt = 0;
    for (int l = 0; l < 2; l++)
    {
        for (int f = 0; f < 3; f++)
        {
            wchar_t p[1100];
            swprintf(p, 1100, L"%ls\\Game_Inf\\GameText\\%ls\\%ls", gameRoot, dirs[l], names[l][f]);
            char tmp[512];
            if (gt_load(&sd->gt[sd->ngt], langs[l], p, tmp, sizeof(tmp)))
                sd->ngt++;
        }
    }

    return 1;
}

int inv_save_all(ScanData *sd, char *err, size_t errsz, int *wrote)
{
    int w = 0;
    for (int i = 0; i < sd->ntables; i++)
    {
        if (!sd->tables[i].modified) continue;
        if (!table_save(&sd->tables[i], err, errsz)) return 0;
        w++;
    }
    for (int i = 0; i < sd->ngt; i++)
    {
        if (!sd->gt[i].modified) continue;
        if (!gt_save(&sd->gt[i], err, errsz)) return 0;
        w++;
    }
    if (sd->treeModified && sd->treeRoot)
    {
        if (!tt_save_text(sd->treePath, sd->treeRoot, err, errsz)) return 0;
        sd->treeModified = 0;
        w++;
    }
    if (wrote) *wrote = w;
    return 1;
}
