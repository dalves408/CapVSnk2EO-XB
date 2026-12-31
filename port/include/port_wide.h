/* The rest of Windows that CvS2's own files use and MvC2's did not: wide names over the UTF-8 ones, min and max, DIB sections. */
#ifndef CVS2_PORT_WIDE_H
#define CVS2_PORT_WIDE_H
#include "port_user.h"
#ifndef __cplusplus
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* ---- pictures ---- */
typedef struct { BITMAP dsBm; } DIBSECTION;             /* the first member of Windows' own, all that is read of it */
#define OBJ_BITMAP 7
#define ERROR 0
#define GetObject GetObjectA
HGDIOBJ GetCurrentObject(HDC dc, UINT kind);            /* the bitmap only */

/* ---- windows and messages: one kind of text, UTF-8 ---- */
#define SendMessageW      SendMessageA
#define PostMessageW      PostMessageA
#define GetMessageW       GetMessageA
#define DispatchMessageW  DispatchMessageA
#define CallWindowProcW   CallWindowProcA
#define GetWindowLongPtrW GetWindowLongPtrA
#define SetWindowLongPtrW SetWindowLongPtrA
#define LoadCursorW(m, id) LoadCursorA((m), (LPCSTR)(id))
#define LoadIconW(m, id)   LoadIconA((m), (LPCSTR)(id))
int  GetWindowTextW(HWND h, WCHAR *out, int n);
BOOL SetWindowTextW(HWND h, const WCHAR *t);
static inline BOOL IsZoomed(HWND h) { (void)h; return FALSE; }
#define MB_ERR_INVALID_CHARS 8u
#ifndef MB_SETFOREGROUND
#define MB_SETFOREGROUND 0x10000u
#endif

/* ---- the process, keys and files ---- */
DWORD GetEnvironmentVariableW(const WCHAR *name, WCHAR *out, DWORD n);
DWORD GetFullPathNameA(LPCSTR p, DWORD n, LPSTR out, LPSTR *file);
int   port_key_name(int vk, char *out, size_t n);
static inline LONG InterlockedXor(volatile LONG *p, LONG v) { return __atomic_fetch_xor(p, v, __ATOMIC_SEQ_CST); }
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#ifndef VK_LSHIFT
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#endif
#ifndef VK_LMENU
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#endif
#ifdef __cplusplus
}
#endif
#endif
