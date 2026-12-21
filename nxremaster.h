#ifndef NX_REMASTER_H
#define NX_REMASTER_H

#include <windows.h>

/* Public Fix extension contract (Win32). The release and V1 entry point
   determine compatibility, independently of both internal build counters.
   Rejection must return NULL without changes. A successful table and
   the host logger remain valid until exit. */
#define NX_FIX_VERSION "1.2"
#define NX_REMASTER_DLL "nxremaster.dll"
typedef void (__cdecl *NxLog)(const char *line);
typedef struct {
    DWORD revision;
    BOOL stable;
    void (__cdecl *install)(BYTE *exe);
    void (__cdecl *retry)(BYTE *exe);
} NxRemaster;
typedef const NxRemaster *(__cdecl *NxRemasterInit)(const char *release,const char *ini,int new_ini,NxLog log);

#endif
