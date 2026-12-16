#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <locale.h>
#include <setjmp.h>
#include <math.h>
#include <wchar.h>

#define C_RESET  "\033[0m"
#define C_BOLD   "\033[1m"
#define C_RED    "\033[31m"
#define C_GREEN  "\033[32m"
#define C_YELLOW "\033[33m"
#define C_CYAN   "\033[36m"

static int g_vt = 0;
static HANDLE g_heap;
static int g_line;
#define MAX_INF_BYTES (64u * 1024 * 1024)
#define MAX_DEPTH 128
static char g_errmsg[512];
static jmp_buf g_jmp;

static void enable_vt(void)
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode))
    {
        if (SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
            g_vt = 1;
    }
}

#define CC(x) (g_vt ? x : "")

typedef struct { unsigned char type; char *str; float flt; } Value;
typedef struct { char *key; Value *vals; int nvals; } Item;
typedef struct Section Section;
struct Section { char *name; Item *items; int nitems; Section **subs; int nsubs; };

static const uint32_t MAGIC = 0xFFFFA5AD;

/* One allocation lifetime per file, including a failed interactive or batch parse. */
static _Noreturn void die(const char *msg)
{
    if (g_line) snprintf(g_errmsg, sizeof(g_errmsg), "line %d: %s", g_line, msg);
    else snprintf(g_errmsg, sizeof(g_errmsg), "%s", msg);
    longjmp(g_jmp, 1);
}

static void *xmalloc(size_t n)
{
    void *p = HeapAlloc(g_heap, 0, n ? n : 1);
    if (!p) die("out of memory");
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    if (!p) return xmalloc(n);
    void *q = HeapReAlloc(g_heap, 0, p, n);
    if (!q) die("out of memory");
    return q;
}

typedef struct { unsigned char *data; size_t len, cap; } Buf;
static void buf_put(Buf *b, const void *p, size_t n);
static void put_text(Buf *b, const char *text) { buf_put(b, text, strlen(text)); }

/* ---------------- float formatting ---------------- */

static void write_float(Buf *out, float f)
{
    char buf[64];
    for (int p = 1; p <= 9; ++p)
    {
        snprintf(buf, sizeof(buf), "%.*g", p, (double)f);
        float back = strtof(buf, NULL);
        if (memcmp(&back, &f, sizeof(f)) == 0) break;
    }
    char *e = strpbrk(buf, "eE");
    if (!e) { put_text(out, buf); return; }
    /* %g exponential notation always has one digit before the point. */
    int point = 1 + atoi(e + 1);
    char *digits = buf;
    if (*digits == '-') { put_text(out, "-"); digits++; }
    int nd = 0;
    for (char *p = digits; p < e; ++p) if (*p != '.') digits[nd++] = *p;
    if (point <= 0)
    {
        put_text(out, "0.");
        for (int i = point; i < 0; ++i) put_text(out, "0");
        buf_put(out, digits, nd);
    }
    else if (point < nd)
    {
        buf_put(out, digits, point);
        put_text(out, ".");
        buf_put(out, digits + point, nd - point);
    }
    else
    {
        buf_put(out, digits, nd);
        for (int i = nd; i < point; ++i) put_text(out, "0");
    }
}

/* ---------------- text output ---------------- */

static int is_number_like(const char *s)
{
    char *end;
    strtof(s, &end);
    if (*end != 0) return 0;
    if (strpbrk(s, "0123456789") == 0) return 0;
    return 1;
}

static int is_safe_unquoted(const char *s)
{
    if (!*s) return 0;
    if (is_number_like(s)) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++)
    {
        unsigned char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            continue;
        if (c == '_' || c == '.' || c == '/' || c == '\\' || c == '-') continue;
        return 0;
    }
    return 1;
}

static void write_value(Buf *w, const Value *v)
{
    if (v->type == 0)
    {
        if (is_safe_unquoted(v->str))
            put_text(w, v->str);
        else
        {
            put_text(w, "\"");
            for (const char *p = v->str; *p; )
            {
                const char *start = p;
                while (*p == '\\') ++p;
                buf_put(w, start, p - start);
                /* Backslashes are literal in game paths, except next to quotes. */
                if (!*p || *p == '"') buf_put(w, start, p - start);
                if (!*p) break;
                if (*p == '"') put_text(w, "\\");
                buf_put(w, p++, 1);
            }
            put_text(w, "\"");
        }
    }
    else
    {
        write_float(w, v->flt);
    }
}

static void write_items(Buf *w, const Item *items, int n, int depth)
{
    for (int i = 0; i < n; i++)
    {
        for (int d = 0; d < depth; d++) put_text(w, "\t");
        put_text(w, items[i].key);
        put_text(w, "=");
        for (int j = 0; j < items[i].nvals; j++)
        {
            if (j > 0) put_text(w, ",");
            write_value(w, &items[i].vals[j]);
        }
        put_text(w, "\r\n");
    }
}

static void write_sections(Buf *w, Section *const *secs, int n, int depth)
{
    for (int i = 0; i < n; i++)
    {
        for (int d = 0; d < depth; d++) put_text(w, "\t");
        put_text(w, "["); put_text(w, secs[i]->name); put_text(w, "]\r\n");
        for (int d = 0; d < depth; d++) put_text(w, "\t");
        put_text(w, "{\r\n");
        write_items(w, secs[i]->items, secs[i]->nitems, depth + 1);
        write_sections(w, secs[i]->subs, secs[i]->nsubs, depth + 1);
        for (int d = 0; d < depth; d++) put_text(w, "\t");
        put_text(w, "}\r\n");
    }
}

/* ---------------- binary reader ---------------- */

typedef struct { unsigned char *buf; size_t len; size_t pos; } Bin;

static void *b_alloc(Bin *b, size_t n)
{
    if (n > b->len - b->pos) die("truncated binary file");
    void *p = b->buf + b->pos;
    b->pos += n;
    return p;
}

static uint8_t b_u8(Bin *b) { return *(uint8_t *)b_alloc(b, 1); }
static uint16_t b_u16(Bin *b) { uint16_t v; memcpy(&v, b_alloc(b, 2), 2); return v; }
static uint32_t b_u32(Bin *b) { uint32_t v; memcpy(&v, b_alloc(b, 4), 4); return v; }
static float b_f32(Bin *b) { uint32_t v = b_u32(b); float f; memcpy(&f, &v, 4); return f; }

static char **g_strings;
static int g_nstrings;

static char *get_str(uint16_t idx)
{
    if (idx >= g_nstrings) die("string index out of range");
    return g_strings[idx];
}

static Item *read_items(Bin *b, uint32_t count)
{
    if (count > (b->len - b->pos) / 3) die("invalid item count");
    Item *items = count ? xmalloc(count * sizeof(Item)) : NULL;
    for (uint32_t i = 0; i < count; i++)
    {
        items[i].key = get_str(b_u16(b));
        uint8_t nv = b_u8(b);
        items[i].nvals = nv;
        items[i].vals = nv ? xmalloc(nv * sizeof(Value)) : NULL;
        for (int j = 0; j < nv; j++)
        {
            uint8_t type = b_u8(b);
            items[i].vals[j].type = type;
            if (type == 0)
            {
                items[i].vals[j].str = get_str(b_u16(b));
                items[i].vals[j].flt = 0;
            }
            else if (type == 1)
            {
                items[i].vals[j].str = 0;
                items[i].vals[j].flt = b_f32(b);
                if (!isfinite(items[i].vals[j].flt)) die("non-finite number");
            }
            else
                die("unknown value type in binary");
        }
    }
    return items;
}

static Section **read_sections(Bin *b, uint32_t count, int depth)
{
    if (!count) return NULL;
    if (depth > MAX_DEPTH) die("section nesting limit exceeded");
    if (count > (b->len - b->pos) / 10) die("invalid section count");
    Section **secs = xmalloc(count * sizeof(Section *));
    for (uint32_t i = 0; i < count; i++)
    {
        Section *s = xmalloc(sizeof(Section));
        secs[i] = s;
        s->name = get_str(b_u16(b));
        uint32_t ni = b_u32(b);
        uint32_t ns = b_u32(b);
        s->items = read_items(b, ni);
        s->nitems = ni;
        s->subs = read_sections(b, ns, depth + 1);
        s->nsubs = ns;
    }
    return secs;
}

static Section *load_binary(Buf file)
{
    Bin b = { file.data, file.len, 0 };
    if (b_u32(&b) != MAGIC) die("not a binary inf (bad magic)");
    uint32_t dataSize = b_u32(&b);
    uint32_t rootItems = b_u32(&b);
    uint32_t rootSections = b_u32(&b);
    if (dataSize < b.pos || dataSize > file.len - 4) die("invalid string table offset");
    b.len = dataSize;
    Bin table = { file.data, file.len, dataSize };
    uint32_t stringCount = b_u32(&table);
    if (stringCount > 65536 || stringCount > table.len - table.pos) die("invalid string count");
    g_nstrings = stringCount;
    g_strings = xmalloc((stringCount ? stringCount : 1) * sizeof(char *));
    for (uint32_t i = 0; i < stringCount; i++)
    {
        unsigned char *start = table.buf + table.pos;
        unsigned char *end = memchr(start, 0, table.len - table.pos);
        if (!end) die("unterminated string table entry");
        g_strings[i] = (char *)start;
        table.pos += (size_t)(end - start) + 1;
    }
    if (table.pos != table.len) die("extra data after string table");
    Section *root = xmalloc(sizeof(Section));
    root->name = "";
    root->items = read_items(&b, rootItems);
    root->nitems = rootItems;
    root->subs = read_sections(&b, rootSections, 1);
    root->nsubs = rootSections;
    if (b.pos != b.len) die("tree length does not match header");
    return root;
}

/* ---------------- text parser ---------------- */

typedef struct { const char *text; size_t pos; size_t len; } Txt;

static int t_eof(Txt *t) { return t->pos >= t->len; }
static char t_peek(Txt *t) { return t->text[t->pos]; }

static void t_skip_ws(Txt *t)
{
    for (;;)
    {
        if (t_eof(t)) return;
        char c = t_peek(t);
        if (c == '\n') { g_line++; t->pos++; }
        else if (c == '\r' || c == ' ' || c == '\t') t->pos++;
        else if (c == ';')
        {
            while (!t_eof(t) && t_peek(t) != '\n') t->pos++;
        }
        else return;
    }
}

static char *t_token(Txt *t)
{
    size_t start = t->pos;
    while (!t_eof(t))
    {
        char c = t_peek(t);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '=' || c == '{' || c == '}' || c == ';' || c == '[' || c == '"')
            break;
        t->pos++;
    }
    size_t n = t->pos - start;
    char *s = xmalloc(n + 1);
    memcpy(s, t->text + start, n);
    s[n] = 0;
    return s;
}

static char *t_section_name(Txt *t)
{
    t_skip_ws(t);
    if (t_eof(t) || t_peek(t) != '[') die("expected '['");
    t->pos++;
    size_t start = t->pos;
    while (!t_eof(t) && t_peek(t) != ']' && t_peek(t) != '\n') t->pos++;
    if (t_eof(t) || t_peek(t) != ']') die("unterminated section name");
    size_t n = t->pos - start;
    char *s = xmalloc(n + 1);
    memcpy(s, t->text + start, n);
    s[n] = 0;
    t->pos++;
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    return s;
}

static char *t_quoted(Txt *t)
{
    Buf value = {0};
    ++t->pos;
    while (!t_eof(t))
    {
        size_t start = t->pos;
        while (!t_eof(t) && t_peek(t) != '"') {
            if (t_peek(t) == '\n') ++g_line;
            ++t->pos;
        }
        if (t_eof(t)) break;
        size_t end = t->pos;
        while (end > start && t->text[end - 1] == '\\') --end;
        size_t slashes = t->pos - end;
        buf_put(&value, t->text + start, end - start + slashes / 2);
        ++t->pos;
        if (!(slashes & 1)) {
            buf_put(&value, "", 1);
            return (char *)value.data;
        }
        put_text(&value, "\"");
    }
    die("unterminated string");
}

static Value *t_values(Txt *t, int *count)
{
    Value *vals = 0;
    int n = 0, cap = 0;
    while (!t_eof(t) && (t_peek(t) == ' ' || t_peek(t) == '\t')) t->pos++;
    if (t_eof(t) || strchr("\r\n};", t_peek(t)))
    {
        *count = 0;
        return NULL;
    }
    for (;;)
    {
        t_skip_ws(t);
        if (t_eof(t)) die("expected value after comma");
        if (n == UINT8_MAX) die("a key cannot have more than 255 values");
        char c = t_peek(t);
        if (n == cap) { cap = cap ? cap * 2 : 4; vals = xrealloc(vals, cap * sizeof(Value)); }
        if (c == '"')
        {
            vals[n].type = 0;
            vals[n].str = t_quoted(t);
            vals[n].flt = 0;
            n++;
        }
        else
        {
            char *tok = t_token(t);
            if (!*tok) die("expected a value");
            char *end;
            float f = strtof(tok, &end);
            if (*end == 0 && strpbrk(tok, "0123456789") != 0)
            {
                if (!isfinite(f)) die("number out of range");
                vals[n].type = 1;
                vals[n].str = 0;
                vals[n].flt = f;
            }
            else
            {
                vals[n].type = 0;
                vals[n].str = tok;
                vals[n].flt = 0;
            }
            n++;
        }
        t_skip_ws(t);
        if (!t_eof(t) && t_peek(t) == ',') { t->pos++; continue; }
        break;
    }
    *count = n;
    return vals;
}

static Section *t_body(Txt *t, char *name, int depth)
{
    if (depth > MAX_DEPTH) die("section nesting limit exceeded");
    Section *s = xmalloc(sizeof(*s));
    *s = (Section){ .name = name };
    int itemCap = 0, subCap = 0;
    for (;;)
    {
        t_skip_ws(t);
        if (t_eof(t)) {
            if (depth) die("missing '}'");
            return s;
        }
        if (t_peek(t) == '}') {
            if (!depth) die("unexpected '}'");
            ++t->pos;
            return s;
        }
        if (t_peek(t) == '[') {
            char *sub = t_section_name(t);
            t_skip_ws(t);
            if (t_eof(t) || t_peek(t) != '{') die("expected '{' after section name");
            ++t->pos;
            if (s->nsubs == subCap) {
                subCap = subCap ? 2 * subCap : 4;
                s->subs = xrealloc(s->subs, subCap * sizeof(Section *));
            }
            s->subs[s->nsubs++] = t_body(t, sub, depth + 1);
            continue;
        }
        if (t_peek(t) == '#') die("preprocessor directives are not supported");
        char *key = t_token(t);
        if (!*key) die("expected a key or section");
        while (!t_eof(t) && (t_peek(t) == ' ' || t_peek(t) == '\t')) ++t->pos;
        if (t_eof(t) || t_peek(t) != '=') die("expected '=' after key");
        t->pos++;
        if (s->nitems == itemCap) {
            itemCap = itemCap ? 2 * itemCap : 4;
            s->items = xrealloc(s->items, itemCap * sizeof(Item));
        }
        Item *item = &s->items[s->nitems++];
        item->key = key;
        item->vals = t_values(t, &item->nvals);
    }
}

static Section *load_text(Buf file)
{
    if (file.len && memchr(file.data, 0, file.len)) die("NUL in text; use a plain text INF");
    Txt t = { (const char *)file.data, 0, file.len };
    if (file.len >= 3 && !memcmp(file.data, "\xef\xbb\xbf", 3)) t.pos = 3;
    g_line = 1;
    Section *root = t_body(&t, "", 0);
    g_line = 0;
    return root;
}

/* ---------------- binary writer ---------------- */

typedef struct { const char **list; int n, cap; } StrTab;

static uint16_t st_get(StrTab *st, const char *s)
{
    for (int i = 0; i < st->n; i++)
        if (strcmp(st->list[i], s) == 0) return (uint16_t)i;
    if (st->n >= 65536) die("too many strings");
    if (st->n == st->cap) { st->cap = st->cap ? st->cap * 2 : 64; st->list = xrealloc(st->list, st->cap * sizeof(char *)); }
    st->list[st->n++] = s;
    return (uint16_t)(st->n - 1);
}

static void buf_put(Buf *b, const void *p, size_t n)
{
    if (!n) return;
    if (n > MAX_INF_BYTES - b->len) die("output exceeds 64 MiB");
    if (b->len + n > b->cap)
    {
        b->cap = min(MAX_INF_BYTES, (b->len + n) * 2 + 64);
        b->data = xrealloc(b->data, b->cap);
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
}

static void buf_u8(Buf *b, uint8_t v) { buf_put(b, &v, 1); }
static void buf_u16(Buf *b, uint16_t v) { buf_put(b, &v, 2); }
static void buf_u32(Buf *b, uint32_t v) { buf_put(b, &v, 4); }
static void buf_f32(Buf *b, float f) { uint32_t v; memcpy(&v, &f, 4); buf_u32(b, v); }

static void w_items(Buf *b, const Item *items, int n, StrTab *st)
{
    for (int i = 0; i < n; i++)
    {
        buf_u16(b, st_get(st, items[i].key));
        buf_u8(b, (uint8_t)items[i].nvals);
        for (int j = 0; j < items[i].nvals; j++)
        {
            buf_u8(b, items[i].vals[j].type);
            if (items[i].vals[j].type == 0)
                buf_u16(b, st_get(st, items[i].vals[j].str));
            else
                buf_f32(b, items[i].vals[j].flt);
        }
    }
}

static void w_sections(Buf *b, Section *const *secs, int n, StrTab *st)
{
    for (int i = 0; i < n; i++)
    {
        buf_u16(b, st_get(st, secs[i]->name));
        buf_u32(b, (uint32_t)secs[i]->nitems);
        buf_u32(b, (uint32_t)secs[i]->nsubs);
        w_items(b, secs[i]->items, secs[i]->nitems, st);
        w_sections(b, secs[i]->subs, secs[i]->nsubs, st);
    }
}

static Buf save_binary(Section *root)
{
    Buf b = { 0, 0, 0 };
    StrTab st = { 0, 0, 0 };
    buf_u32(&b, MAGIC);
    buf_u32(&b, 0);
    buf_u32(&b, (uint32_t)root->nitems);
    buf_u32(&b, (uint32_t)root->nsubs);
    w_items(&b, root->items, root->nitems, &st);
    w_sections(&b, root->subs, root->nsubs, &st);
    uint32_t dataSize = (uint32_t)b.len;
    buf_u32(&b, (uint32_t)st.n);
    for (int i = 0; i < st.n; i++)
    {
        buf_put(&b, st.list[i], strlen(st.list[i]) + 1);
    }
    memcpy(b.data + 4, &dataSize, 4);
    return b;
}

/* ---------------- commands ---------------- */

static Buf read_file(const wchar_t *path)
{
    FILE *f = _wfopen(path, L"rb");
    if (!f) die("cannot open input");
    long len = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    if (len < 0 || len > (long)MAX_INF_BYTES || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        die("unreadable file or larger than 64 MiB");
    }
    Buf file = { HeapAlloc(g_heap, 0, (size_t)len + 1), (size_t)len, (size_t)len + 1 };
    if (!file.data) { fclose(f); die("out of memory"); }
    size_t rd = fread(file.data, 1, file.len, f);
    if (fclose(f) || rd != file.len) die("read error");
    return file;
}

static void replace_file(const wchar_t *path, Buf output)
{
    wchar_t full[32768], tmp[32768], *name;
    DWORD n = GetFullPathNameW(path, _countof(full), full, &name);
    if (!n || n >= _countof(full) || !name || name - full > 32700) die("invalid output path");
    size_t prefix = name - full;
    wmemcpy(tmp, full, prefix);
    swprintf(tmp + prefix, _countof(tmp) - prefix, L"~inf-%lu-%llu.tmp", GetCurrentProcessId(), GetTickCount64());
    HANDLE file = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) die("cannot create temporary output in destination directory");
    DWORD written = 0;
    BOOL ok = (!output.len || WriteFile(file, output.data, (DWORD)output.len, &written, NULL)) &&
              written == output.len && FlushFileBuffers(file);
    if (!CloseHandle(file)) ok = FALSE;
    if (!ok || !MoveFileExW(tmp, full, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        die("cannot write or replace output; check permissions and file locks");
    }
}

static Buf save_text(Section *root)
{
    Buf out = {0};
    write_items(&out, root->items, root->nitems, 0);
    write_sections(&out, root->subs, root->nsubs, 0);
    return out;
}

static int equal(Buf a, Buf b)
{
    return a.len == b.len && (!a.len || memcmp(a.data, b.data, a.len) == 0);
}

static void count_tree(Section *s, int *items, int *secs)
{
    *items += s->nitems;
    for (int i = 0; i < s->nsubs; i++)
    {
        (*secs)++;
        count_tree(s->subs[i], items, secs);
    }
}

static void print_path(FILE *stream, const wchar_t *path)
{
    HANDLE h = GetStdHandle(stream == stdout ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
    DWORD mode, written;
    fflush(stream);
    if (GetConsoleMode(h, &mode)) WriteConsoleW(h, path, (DWORD)wcslen(path), &written, NULL);
    else {
        int size = WideCharToMultiByte(CP_UTF8, 0, path, -1, NULL, 0, NULL, NULL);
        char *s = malloc(size);
        if (s && WideCharToMultiByte(CP_UTF8, 0, path, -1, s, size, NULL, NULL)) fputs(s, stream);
        free(s);
    }
}

static int has_inf_ext(const wchar_t *name)
{
    size_t n = wcslen(name);
    return n > 4 && (name[n - 4] == L'.') &&
           (name[n - 3] == L'i' || name[n - 3] == L'I') &&
           (name[n - 2] == L'n' || name[n - 2] == L'N') &&
           (name[n - 1] == L'f' || name[n - 1] == L'F');
}

/* Windows console drops deliver Unicode paths; redirected commands use UTF-8. */
static int input_line(wchar_t *line, int capacity)
{
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode, count;
    if (GetConsoleMode(h, &mode)) {
        if (!ReadConsoleW(h, line, capacity - 1, &count, NULL) || !count) return 0;
        line[count] = 0;
        if (!wcschr(line, L'\n') && !wcschr(line, L'\r')) {
            while (ReadConsoleW(h, line, capacity - 1, &count, NULL) && count) {
                line[count] = 0;
                if (wcschr(line, L'\n') || wcschr(line, L'\r')) break;
            }
            return -1;
        }
    } else {
        char bytes[16384];
        if (!fgets(bytes, sizeof(bytes), stdin)) return 0;
        if (!strchr(bytes, '\n') && !feof(stdin)) {
            int ch;
            while ((ch = getchar()) != EOF && ch != '\n') {}
            return -1;
        }
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, -1, line, capacity)) return -1;
    }
    line[wcscspn(line, L"\r\n")] = 0;
    return 1;
}

enum Operation { DECODE, ENCODE, CHECK, ROUNDTRIP, BATCH, DROP };

static int convert(enum Operation mode, const wchar_t *inp, const wchar_t *outp)
{
    Buf file = read_file(inp);
    int binary = file.len >= 4 && !memcmp(file.data, &MAGIC, 4);
    if (mode == BATCH && !binary) return 0;
    if (!binary && (mode == DECODE || mode == ROUNDTRIP)) die("expected a binary INF");
    if (binary && mode == ENCODE) die("file is already binary");
    Section *root = binary ? load_binary(file) : load_text(file);
    if (mode == CHECK || mode == DROP) {
        int items = 0, secs = 0;
        count_tree(root, &items, &secs);
        printf("%s  sections=%d items=%d\n", binary ? "binary" : "text", secs, items);
        if (mode == CHECK) return 1;
        printf("%s this file in place%s? [y/N] ", binary ? "Decode" : "Encode",
               binary ? "" : " (text comments and formatting will be lost)");
        fflush(stdout);
        wchar_t answer[32];
        if (input_line(answer, _countof(answer)) != 1) return 0;
        if (_wcsicmp(answer, L"y") && _wcsicmp(answer, L"yes")) { puts("Unchanged."); return 0; }
        if (!equal(file, read_file(inp))) die("file changed while waiting for confirmation");
    }
    Buf output;
    if (binary) {
        output = save_text(root);
        /* Compare canonical binaries so a different table order cannot hide data loss. */
        Buf back = save_binary(load_text(output));
        if (!equal(save_binary(root), back)) die("conversion would change INF data");
        if (mode == ROUNDTRIP) {
            int same = equal(file, back);
            printf("%s  orig=%zu re-encoded=%zu\n", same ? "IDENTICAL" : "DIFF", file.len, back.len);
            return same ? 1 : -1;
        }
    } else {
        output = save_binary(root);
        if (!equal(save_binary(load_binary(output)), output)) die("binary verification failed");
    }
    replace_file(outp, output);
    if (mode != BATCH) {
        printf("%s%s%s ", CC(C_GREEN), binary ? "decoded" : "encoded", CC(C_RESET));
        print_path(stdout, outp);
        printf(" (%zu bytes)\n", output.len);
    }
    return 1;
}

static int process_file(enum Operation mode, const wchar_t *in, const wchar_t *out)
{
    g_line = 0;
    g_heap = HeapCreate(0, 0, 0);
    if (!g_heap) { fprintf(stderr, "cannot create working heap\n"); return -1; }
    int result;
    if (setjmp(g_jmp) == 0) result = convert(mode, in, out ? out : in);
    else {
        fprintf(stderr, "%serror: %s%s: ", CC(C_RED), g_errmsg, CC(C_RESET));
        print_path(stderr, in);
        fputc('\n', stderr);
        result = -1;
    }
    HeapDestroy(g_heap);
    return result;
}

static int ensure_directory(const wchar_t *path)
{
    if (CreateDirectoryW(path, NULL)) return 1;
    DWORD attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

static void cmd_decodeall_rec(const wchar_t *indir, const wchar_t *outdir, int *ok, int *fail, int *skip)
{
    wchar_t pattern[MAX_PATH * 2];
    if (wcslen(indir) + 3 > _countof(pattern)) { ++*fail; return; }
    swprintf(pattern, _countof(pattern), L"%ls\\*", indir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND) ++*fail;
        return;
    }
    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        wchar_t inpath[MAX_PATH * 2], outpath[MAX_PATH * 2];
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { ++*skip; continue; }
        if (max(wcslen(indir), wcslen(outdir)) + wcslen(fd.cFileName) + 2 > _countof(inpath)) {
            ++*fail;
            continue;
        }
        swprintf(inpath, _countof(inpath), L"%ls\\%ls", indir, fd.cFileName);
        swprintf(outpath, _countof(outpath), L"%ls\\%ls", outdir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (!ensure_directory(outpath)) { ++*fail; continue; }
            cmd_decodeall_rec(inpath, outpath, ok, fail, skip);
        }
        else if (has_inf_ext(fd.cFileName))
        {
            int r = process_file(BATCH, inpath, outpath);
            if (r == 1) (*ok)++;
            else if (r == 0) (*skip)++;
            else (*fail)++;
        }
    } while (FindNextFileW(h, &fd));
    if (GetLastError() != ERROR_NO_MORE_FILES) ++*fail;
    FindClose(h);
}

static int contains_dir(const wchar_t *parent, const wchar_t *path)
{
    size_t n = wcslen(parent);
    while (n && parent[n-1] == L'\\') --n;
    return !_wcsnicmp(parent, path, n) && (!path[n] || path[n] == L'\\');
}

static int cmd_decodeall(const wchar_t *indir, const wchar_t *outdir)
{
    wchar_t in[MAX_PATH * 2], out[MAX_PATH * 2];
    DWORD ni = GetFullPathNameW(indir, _countof(in), in, NULL);
    DWORD no = GetFullPathNameW(outdir, _countof(out), out, NULL);
    if (!ni || ni >= _countof(in) || !no || no >= _countof(out) || contains_dir(in, out) || contains_dir(out, in)) {
        fprintf(stderr, "decodeall requires separate, non-overlapping directories\n");
        return 1;
    }
    DWORD attrs = GetFileAttributesW(in);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || !ensure_directory(out)) {
        fprintf(stderr, "cannot open input directory or create output directory\n");
        return 1;
    }
    int ok = 0, fail = 0, skip = 0;
    cmd_decodeall_rec(in, out, &ok, &fail, &skip);
    printf("%sdecoded%s %d files", CC(C_GREEN), CC(C_RESET), ok);
    if (skip) printf(", %d skipped (not binary or a link)", skip);
    if (fail) printf(", %d failed", fail);
    printf("\n");
    return fail != 0;
}

static void banner(void)
{
    printf("%s%s  Haegemonia InfTool%s\n", CC(C_BOLD), CC(C_CYAN), CC(C_RESET));
    printf("%s  binary <-> text inf converter\n\n%s", CC(C_CYAN), CC(C_RESET));
}

static void usage(void)
{
    printf("%sDrag and drop:%s Drop one .inf file onto inftool.exe or into the inf> prompt.\n", CC(C_YELLOW), CC(C_RESET));
    puts("  InfTool detects text or binary and asks before converting in place.");
    puts("  To inspect only, type check and a space, drag in the file, then press Enter.\n");
    printf("%scommands:%s\n", CC(C_BOLD), CC(C_RESET));
    printf("  %sdecode%s     <file.inf> [out.inf]   binary -> text (in place if no out)\n", CC(C_GREEN), CC(C_RESET));
    printf("  %sencode%s     <file.inf> [out.inf]   text -> binary (in place if no out)\n", CC(C_GREEN), CC(C_RESET));
    printf("  %scheck%s      <file.inf>             parse and show summary\n", CC(C_GREEN), CC(C_RESET));
    printf("  %sdecodeall%s  <indir> <outdir>         decode a directory tree\n", CC(C_GREEN), CC(C_RESET));
    printf("  %sroundtrip%s  <file.inf>              decode + re-encode byte-compare\n", CC(C_GREEN), CC(C_RESET));
    printf("  %shelp%s                              this screen\n", CC(C_GREEN), CC(C_RESET));
    printf("  %sexit%s                              quit interactive mode\n", CC(C_GREEN), CC(C_RESET));
    printf("\n%stip:%s running without arguments opens interactive mode\n", CC(C_YELLOW), CC(C_RESET));
}

static int tokenize(wchar_t *line, wchar_t **toks, int maxtoks)
{
    int n = 0;
    wchar_t *p = line;
    while (*p && n < maxtoks)
    {
        while (*p == L' ' || *p == L'\t' || *p == L'\r') p++;
        if (!*p || *p == L'\n') break;
        if (*p == L'"')
        {
            p++;
            wchar_t *start = p;
            while (*p && *p != L'"' && *p != L'\n') p++;
            if (*p != L'"') return -1;
            *p++ = 0;
            toks[n++] = start;
        }
        else
        {
            wchar_t *start = p;
            while (*p && *p != L' ' && *p != L'\t' && *p != L'\r' && *p != L'\n') p++;
            if (*p) *p++ = 0;
            toks[n++] = start;
        }
    }
    return n == maxtoks ? -1 : n;
}

static int run_command(const wchar_t *cmd, int n, wchar_t **args)
{
    if (has_inf_ext(cmd)) {
        if (n) { fprintf(stderr, "Drop one INF file at a time.\n"); return 1; }
        print_path(stdout, cmd); putchar('\n');
        return process_file(DROP, cmd, NULL) < 0;
    }
    if (n == 2 && !_wcsicmp(cmd, L"decodeall")) return cmd_decodeall(args[0], args[1]);
    if (n == 1 && !_wcsicmp(cmd, L"check")) return process_file(CHECK, args[0], NULL) < 0;
    if (n == 1 && !_wcsicmp(cmd, L"roundtrip")) return process_file(ROUNDTRIP, args[0], NULL) < 0;
    if ((n == 1 || n == 2) && (!_wcsicmp(cmd, L"decode") || !_wcsicmp(cmd, L"encode")))
        return process_file(!_wcsicmp(cmd, L"decode") ? DECODE : ENCODE, args[0], n == 2 ? args[1] : NULL) < 0;
    fprintf(stderr, "invalid command or argument count; type 'help' for usage\n");
    return 1;
}

static void interactive(void)
{
    printf("%stype a command, or 'exit' to quit\n\n%s", CC(C_YELLOW), CC(C_RESET));
    for (;;)
    {
        printf("%sinf> %s", CC(C_CYAN), CC(C_RESET));
        fflush(stdout);
        wchar_t line[4096];
        int read = input_line(line, _countof(line));
        if (!read) { putchar('\n'); break; }
        if (read < 0) { puts("Command too long or invalid UTF-8."); continue; }
        wchar_t *toks[32];
        if (has_inf_ext(line) && GetFileAttributesW(line) != INVALID_FILE_ATTRIBUTES) {
            run_command(line, 0, NULL);
            continue;
        }
        int n = tokenize(line, toks, 32);
        if (n < 0) { puts("Unclosed quote or too many arguments."); continue; }
        if (n == 0) continue;
        if (wcscmp(toks[0], L"exit") == 0 || wcscmp(toks[0], L"quit") == 0) break;
        if (wcscmp(toks[0], L"help") == 0 || wcscmp(toks[0], L"?") == 0)
        {
            usage();
            continue;
        }
        run_command(toks[0], n - 1, toks + 1);
        printf("\n");
    }
    printf("bye\n");
}

int wmain(int argc, wchar_t **argv)
{
    setlocale(LC_NUMERIC, "C");
    enable_vt();
    if (argc < 2)
    {
        banner();
        usage();
        interactive();
        return 0;
    }
    if (wcscmp(argv[1], L"help") == 0 || wcscmp(argv[1], L"--help") == 0 || wcscmp(argv[1], L"-h") == 0)
    {
        banner();
        usage();
        return 0;
    }
    int dropped = has_inf_ext(argv[1]);
    if (dropped) banner();
    int result = run_command(argv[1], argc - 2, argv + 2);
    DWORD pids[2];
    if (dropped && GetConsoleProcessList(pids, 2) == 1) {
        printf("Press Enter to close..."); fflush(stdout);
        wchar_t line[32];
        input_line(line, _countof(line));
    }
    return result;
}
