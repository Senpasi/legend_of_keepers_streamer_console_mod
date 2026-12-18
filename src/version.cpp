#include <windows.h>
#include "worker.h"
#include "log.h"

// ============================================================================
// version.dll proxy для Legend of Keepers.
//
// Игра (или её зависимости) вызывает функции version API. Мы:
//   1. грузим "C:\Windows\System32\version.dll" напрямую (без рекурсии);
//   2. транслируем вызовы в него;
//   3. запускаем worker, который ждёт готовности IL2CPP VM и патчит Update.
//
// Удаление version.dll -> игра живёт как обычно.
// ============================================================================

typedef BOOL (WINAPI *fp_GetFileVersionInfoA)(LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *fp_GetFileVersionInfoByHandle)(HANDLE, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *fp_GetFileVersionInfoExA)(DWORD, LPCSTR, DWORD, DWORD, LPVOID);
typedef BOOL (WINAPI *fp_GetFileVersionInfoExW)(DWORD, LPCWSTR, DWORD, DWORD, LPVOID);
typedef DWORD (WINAPI *fp_GetFileVersionInfoSizeA)(LPCSTR, LPDWORD);
typedef DWORD (WINAPI *fp_GetFileVersionInfoSizeExA)(DWORD, LPCSTR, LPDWORD);
typedef DWORD (WINAPI *fp_GetFileVersionInfoSizeExW)(DWORD, LPCWSTR, LPDWORD);
typedef DWORD (WINAPI *fp_GetFileVersionInfoSizeW)(LPCWSTR, LPDWORD);
typedef BOOL (WINAPI *fp_GetFileVersionInfoW)(LPCWSTR, DWORD, DWORD, LPVOID);
typedef DWORD (WINAPI *fp_VerFindFileA)(UINT, LPCSTR, LPCSTR, LPCSTR, LPSTR, PUINT, LPSTR, PUINT);
typedef DWORD (WINAPI *fp_VerFindFileW)(UINT, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, PUINT, LPWSTR, PUINT);
typedef DWORD (WINAPI *fp_VerInstallFileA)(UINT, LPCSTR, LPCSTR, LPCSTR, LPSTR, LPSTR, UINT, LPSTR, PUINT);
typedef DWORD (WINAPI *fp_VerInstallFileW)(UINT, LPCWSTR, LPCWSTR, LPCWSTR, LPWSTR, LPWSTR, UINT, LPWSTR, PUINT);
typedef BOOL (WINAPI *fp_VerQueryValueA)(LPCVOID, LPCSTR, LPVOID*, PUINT);
typedef BOOL (WINAPI *fp_VerQueryValueW)(LPCVOID, LPCWSTR, LPVOID*, PUINT);

static HMODULE g_real = nullptr;
static FARPROC g_p[16]; // индексы 1..15 по номерам экспортов (0 и 9 не несут смысла)

static void ensureReal()
{
    if (g_real) return;
    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);
    strcat_s(path, MAX_PATH, "\\version.dll");
    g_real = LoadLibraryA(path);
    if (!g_real)
    {
        // Если по какой-то причине не удалось — функции вернут заглушки.
        return;
    }
    g_p[0]  = GetProcAddress(g_real, "GetFileVersionInfoA");
    g_p[1]  = GetProcAddress(g_real, "GetFileVersionInfoByHandle");
    g_p[2]  = GetProcAddress(g_real, "GetFileVersionInfoExA");
    g_p[3]  = GetProcAddress(g_real, "GetFileVersionInfoExW");
    g_p[4]  = GetProcAddress(g_real, "GetFileVersionInfoSizeA");
    g_p[5]  = GetProcAddress(g_real, "GetFileVersionInfoSizeExA");
    g_p[6]  = GetProcAddress(g_real, "GetFileVersionInfoSizeExW");
    g_p[7]  = GetProcAddress(g_real, "GetFileVersionInfoSizeW");
    g_p[8]  = GetProcAddress(g_real, "GetFileVersionInfoW");
    g_p[10] = GetProcAddress(g_real, "VerFindFileA");
    g_p[11] = GetProcAddress(g_real, "VerFindFileW");
    g_p[12] = GetProcAddress(g_real, "VerInstallFileA");
    g_p[13] = GetProcAddress(g_real, "VerInstallFileW");
    g_p[14] = GetProcAddress(g_real, "VerQueryValueA");
    g_p[15] = GetProcAddress(g_real, "VerQueryValueW");
    // 9 (VerFindFileA/W index mismatch) — см. карту ниже.
    g_p[9]  = g_p[0]; // placeholder
}

// ===== Экспортируемые заглушки/прокси =====

extern "C" {

BOOL WINAPI _GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d)
{
    ensureReal();
    if (g_p[0]) return ((fp_GetFileVersionInfoA)g_p[0])(a, b, c, d);
    return FALSE;
}
BOOL WINAPI _GetFileVersionInfoByHandle(HANDLE a, DWORD b, DWORD c, LPVOID d)
{
    ensureReal();
    if (g_p[1]) return ((fp_GetFileVersionInfoByHandle)g_p[1])(a, b, c, d);
    return FALSE;
}
BOOL WINAPI _GetFileVersionInfoExA(DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e)
{
    ensureReal();
    if (g_p[2]) return ((fp_GetFileVersionInfoExA)g_p[2])(a, b, c, d, e);
    return FALSE;
}
BOOL WINAPI _GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e)
{
    ensureReal();
    if (g_p[3]) return ((fp_GetFileVersionInfoExW)g_p[3])(a, b, c, d, e);
    return FALSE;
}
DWORD WINAPI _GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b)
{
    ensureReal();
    if (g_p[4]) return ((fp_GetFileVersionInfoSizeA)g_p[4])(a, b);
    if (b) *b = 0; return 0;
}
DWORD WINAPI _GetFileVersionInfoSizeExA(DWORD a, LPCSTR b, LPDWORD c)
{
    ensureReal();
    if (g_p[5]) return ((fp_GetFileVersionInfoSizeExA)g_p[5])(a, b, c);
    if (c) *c = 0; return 0;
}
DWORD WINAPI _GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c)
{
    ensureReal();
    if (g_p[6]) return ((fp_GetFileVersionInfoSizeExW)g_p[6])(a, b, c);
    if (c) *c = 0; return 0;
}
DWORD WINAPI _GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b)
{
    ensureReal();
    if (g_p[7]) return ((fp_GetFileVersionInfoSizeW)g_p[7])(a, b);
    if (b) *b = 0; return 0;
}
BOOL WINAPI _GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d)
{
    ensureReal();
    if (g_p[8]) return ((fp_GetFileVersionInfoW)g_p[8])(a, b, c, d);
    return FALSE;
}
DWORD WINAPI _VerFindFileA(UINT a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h)
{
    ensureReal();
    if (g_p[10]) return ((fp_VerFindFileA)g_p[10])(a,b,c,d,e,f,g,h);
    return 0;
}
DWORD WINAPI _VerFindFileW(UINT a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h)
{
    ensureReal();
    if (g_p[11]) return ((fp_VerFindFileW)g_p[11])(a,b,c,d,e,f,g,h);
    return 0;
}
DWORD WINAPI _VerInstallFileA(UINT a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, LPSTR f, UINT g, LPSTR h, PUINT i)
{
    ensureReal();
    if (g_p[12]) return ((fp_VerInstallFileA)g_p[12])(a,b,c,d,e,f,g,h,i);
    return 0;
}
DWORD WINAPI _VerInstallFileW(UINT a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, LPWSTR f, UINT g, LPWSTR h, PUINT i)
{
    ensureReal();
    if (g_p[13]) return ((fp_VerInstallFileW)g_p[13])(a,b,c,d,e,f,g,h,i);
    return 0;
}
BOOL WINAPI _VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID* c, PUINT d)
{
    ensureReal();
    if (g_p[14]) return ((fp_VerQueryValueA)g_p[14])(a,b,c,d);
    return FALSE;
}
BOOL WINAPI _VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d)
{
    ensureReal();
    if (g_p[15]) return ((fp_VerQueryValueW)g_p[15])(a,b,c,d);
    return FALSE;
}

} // extern C

// ============================================================================

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinst);
        ensureReal();
        OutputDebugStringA("[ConsoleMod] version.dll attached\n");
        Worker::spawn();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        // lpReserved == NULL -> завершение процесса (ExitProcess).
        // Loader lock держится, чужие потоки не должны ждать - иначе дедлок.
        // Просто поднимаем stop-флаг; потоки умрут вместе с процессом.
        Worker::signalStop();
    }
    return TRUE;
}
