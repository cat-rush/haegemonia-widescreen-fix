#ifndef INVDATA_H
#define INVDATA_H

#include <wchar.h>
#include <stddef.h>
#include "ttcore.h"

/* one row of a tab-separated invention table */
typedef struct InvRow {
    char **cells; int ncells;   /* tab-split cells, trailing empties preserved */
    char *raw;                  /* non-NULL for skipped rows (kept verbatim) */
    int skipped;
} InvRow;

typedef struct InvTable {
    wchar_t path[1024];         /* full path */
    char *title;                /* first line, raw (no EOL) */
    char *hdrline;              /* display-header line, raw ("" if none) */
    char **headers; int ncols;  /* field-header cells, RAW (may have spaces) */
    InvRow *rows; int nrows;
    int nskip;                  /* number of trailing skipped rows */
    const char *eol;            /* "\r\n" or "\n" */
    int modified;
} InvTable;

typedef struct GtSection { char *key; char *content; } GtSection;

typedef struct GameTextFile {
    wchar_t path[1024];
    char lang;                  /* 'E' or 'G' */
    char *preamble;             /* raw bytes before the first section ("" if none) */
    const char *eol;
    int hadFinalEol;            /* original file ended with a newline */
    GtSection *secs; int nsecs;
    int modified;
} GameTextFile;

typedef struct ScanData {
    wchar_t gameRoot[1024];
    InvTable *tables; int ntables;
    GameTextFile gt[8]; int ngt;    /* load order; later files have higher precedence */
    Section *treeRoot;              /* techtree.inf */
    wchar_t treePath[1024];
    int treeModified;
} ScanData;

void inv_scan_free(ScanData *sd);
int inv_scan(ScanData *sd, const wchar_t *gameRoot, char *err, size_t errsz);
int inv_save_all(ScanData *sd, char *err, size_t errsz, int *wrote);

const char *inv_row_id(const InvTable *t, const InvRow *r);
const char *inv_cell(const InvTable *t, const InvRow *r, const char *col);
void inv_set_cell(InvTable *t, InvRow *r, const char *col, const char *val);
InvRow *inv_find_row(ScanData *sd, const char *id, InvTable **tbl);
int inv_row_display_name(const ScanData *sd, const InvTable *t, const InvRow *r,
                         char *out, size_t n);

const char *gt_lookup(const ScanData *sd, char lang, const char *key);
GameTextFile *gt_owner(const ScanData *sd, char lang, const char *key);
int gt_set(ScanData *sd, char lang, const char *key, const char *text);
const char *marker_key(const char *cell);   /* "#iKEY#" -> "KEY", else NULL */

int inv_add_row(InvTable *t, const char *id);
int inv_dup_row(InvTable *t, const InvRow *r, const char *newid);
int inv_delete_row(InvTable *t, InvRow *r);

int tech_id_count(ScanData *sd, const char *id);
int inv_id_exists(ScanData *sd, const char *id);

#endif
