#include "pump.h"
#include "event_dispatcher.h"
#include "worker.h"
#include "il2cpp_api.h"
#include "log.h"
#include "minhook/include/MinHook.h"
#include <windows.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

// RVA метода SaveManager.Update из дампа Il2CppInspector.
// dump: 0x103EA780, OriginalImageBase (dumpbin): 0x10000000 => RVA 0x003EA780.
// Используем нативно, чтобы worker НЕ делал managed-вызовов
// (Boehm GC ещё не инициализирован на этапе worker -> иначе
// "Fatal error in GC. Collecting from unknown thread").
static const uintptr_t RVA_SAVE_MANAGER_UPDATE = 0x003EA780;

namespace {

// Managed-инициализация кэша. Выполняется ОДИН раз из main managed
// потока (Hook_Update), где Boehm GC уже жив.
static volatile LONG g_managedInited = 0;
static void managedInit()
{
    Il2Cpp::attachCurrentThread();
    Log::info("pump: managed init (attach done from Update)");
}

// IL2CPP x86: managed-метод = __cdecl, this = первый параметр стека.
typedef void (__cdecl *fn_void_instance)(void* self);

static fn_void_instance g_origUpdate = nullptr;
static void*            g_targetAddr = nullptr;
static volatile LONG    g_busy       = 0;
static bool             g_installed  = false;

// Кэш резолва RVA - worker может ретраить Pump::install многократно,
// а SHA-256 на 200МБ занимает ~секунду. Резолвим ровно один раз.
static bool      s_rvaResolved = false;
static uintptr_t s_rvaResult   = RVA_SAVE_MANAGER_UPDATE;

// Раз в кадр из main managed-потока Unity.
void __cdecl Hook_Update(void* self)
{
    // Ленивая managed-инициализация (при первом вызове Boehm уже готов).
    if (InterlockedCompareExchange(&g_managedInited, 1, 0) == 0)
        managedInit();

    // Сначала оригинал (движок обновляет save-менеджер как обычно).
    if (g_origUpdate) g_origUpdate(self);

    // Не трогаем managed-код во время teardown процесса.
    if (!Worker::isRunning()) return;

    // Reentrancy guard.
    if (InterlockedCompareExchange(&g_busy, 1, 0) == 0)
    {
        EventDispatcher::pumpOnce();
        InterlockedExchange(&g_busy, 0);
    }
}

// ==== Layer 1: RVA через хэш-таблицу ====

// SHA-256 файла модуля. Результат - lowercase hex[64]+0. true на успех.
static bool sha256Module(HMODULE mod, char outHex[65])
{
    outHex[0] = 0;

    char path[MAX_PATH];
    if (!GetModuleFileNameA(mod, path, MAX_PATH)) return false;

    HANDLE h = CreateFileA(
        path, GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    BCRYPT_ALG_HANDLE  alg = nullptr;
    BCRYPT_HASH_HANDLE hh  = nullptr;
    PUCHAR             hash = nullptr;
    ULONG              hlen = 0, resLen = 0;
    bool               ok   = false;

    BYTE buf[64 * 1024];
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
        BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hlen, 4, &resLen, 0) == 0 &&
        (hash = (PUCHAR)LocalAlloc(LPTR, hlen)) != nullptr &&
        BCryptCreateHash(alg, &hh, nullptr, 0, nullptr, 0, 0) == 0)
    {
        bool ioFail = false;
        for (;;)
        {
            DWORD got = 0;
            if (!ReadFile(h, buf, sizeof(buf), &got, nullptr)) { ioFail = true; break; }
            if (got == 0) break; // EOF
            if (BCryptHashData(hh, buf, got, 0) != 0) { ioFail = true; break; }
        }
        if (!ioFail && BCryptFinishHash(hh, hash, hlen, 0) == 0)
        {
            for (ULONG i = 0; i < hlen; ++i)
                sprintf(outHex + i * 2, "%02x", hash[i]);
            ok = true;
        }
    }

    if (hh)   BCryptDestroyHash(hh);
    if (alg)  BCryptCloseAlgorithmProvider(alg, 0);
    if (hash) LocalFree(hash);
    CloseHandle(h);
    return ok;
}

// Ищем путь к таблице RVA рядом с GameAssembly.dll (ConsoleMod_offsets.txt).
// Формат строк: sha256=<hex64> update_rva=<hex>
static bool loadOffsetsFile(char outPath[MAX_PATH])
{
    outPath[0] = 0;

    char dll[MAX_PATH];
    if (!GetModuleFileNameA(GetModuleHandleA("GameAssembly.dll"), dll, MAX_PATH))
        return false;

    strcpy(outPath, dll);
    char* slash = strrchr(outPath, '\\');
    if (!slash) return false;
    strcpy(slash + 1, "ConsoleMod_offsets.txt");

    // Проверяем, что файл существует.
    DWORD attr = GetFileAttributesA(outPath);
    return (attr != INVALID_FILE_ATTRIBUTES);
}

// Парсим строку вида "sha256=<hex> update_rva=<hex> [comment...]"
static bool parseOffsetLine(char* line, char hashOut[65], uintptr_t& rvaOut)
{
    char sh[128] = {0}, rv[64] = {0};
    if (sscanf(line, " sha256=%127s update_rva=%63s", sh, rv) != 2)
        return false;
    if (strlen(sh) != 64) return false;
    strcpy(hashOut, sh);
    rvaOut = strtoul(rv, nullptr, 16);
    return rvaOut != 0;
}

// Ищем RVA в таблице по SHA-256. Если таблица отсутствует или хэш не
// найден - возвращаем дефолт RVA_SAVE_MANAGER_UPDATE.
static uintptr_t computeUpdateRva()
{
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return RVA_SAVE_MANAGER_UPDATE;

    char sha[65] = {0};
    if (!sha256Module(ga, sha))
    {
        Log::warn("Pump: SHA-256 failed, using default RVA");
        return RVA_SAVE_MANAGER_UPDATE;
    }
    Log::info("Pump: GameAssembly.dll SHA256=%s", sha);

    char offsetsPath[MAX_PATH];
    if (!loadOffsetsFile(offsetsPath))
    {
        Log::info("Pump: offsets file not found at %s, using default", offsetsPath);
        return RVA_SAVE_MANAGER_UPDATE;
    }

    FILE* f = fopen(offsetsPath, "r");
    if (!f)
    {
        Log::warn("Pump: cannot open %s, using default", offsetsPath);
        return RVA_SAVE_MANAGER_UPDATE;
    }

    uintptr_t result = RVA_SAVE_MANAGER_UPDATE;
    char      line[256];
    bool      found = false;
    while (fgets(line, sizeof(line), f))
    {
        char hash[65] = {0}; uintptr_t rva = 0;
        if (parseOffsetLine(line, hash, rva) && _stricmp(hash, sha) == 0)
        {
            result = rva;
            found = true;
            break;
        }
    }
    fclose(f);

    if (found)
        Log::info("Pump: RVA 0x%08X found in offsets table", (unsigned)result);
    else
        Log::warn("Pump: SHA-256 %s not in %s, using default RVA 0x%08X",
                  sha, offsetsPath, (unsigned)RVA_SAVE_MANAGER_UPDATE);

    return result;
}

// Валидация: адрес внутри GameAssembly.dll на исполняемой странице.
static uintptr_t gaSizeOfImage()
{
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return 0;
    auto dos = (PIMAGE_DOS_HEADER)ga;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    auto nt = (PIMAGE_NT_HEADERS)((BYTE*)ga + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    return nt->OptionalHeader.SizeOfImage;
}

static bool isHookable(void* addr)
{
    if (!addr) return false;
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return false;
    uintptr_t base = (uintptr_t)ga;
    uintptr_t size = gaSizeOfImage();
    if (!size) return false;

    uintptr_t a = (uintptr_t)addr;
    if (a < base || a >= base + size) return false;

    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(addr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;

    DWORD executable =
        PAGE_EXECUTE | PAGE_EXECUTE_READ |
        PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!(mbi.Protect & executable)) return false;

    return true;
}

// Кэш-обёртка: SHA + чтение таблицы - ровно один раз за процесс.
static uintptr_t resolveUpdateRvaFromData()
{
    if (!s_rvaResolved)
    {
        s_rvaResult   = computeUpdateRva();
        s_rvaResolved = true;
    }
    return s_rvaResult;
}

// Нативно резолвим address SaveManager.Update через базу модуля + RVA
// из таблицы (fallback: хардкод). Валидация адреса перед хуком.
static void* resolveUpdateNativeAddress()
{
    HMODULE ga = GetModuleHandleA("GameAssembly.dll");
    if (!ga) return nullptr;

    uintptr_t rva = resolveUpdateRvaFromData();
    void* addr = (void*)((uintptr_t)ga + rva);

    if (!isHookable(addr))
    {
        Log::warn("Pump: addr %p (RVA 0x%08X) not hookable -> staying dormant",
                  addr, (unsigned)rva);
        return nullptr;
    }

    return addr;
}

} // namespace

namespace Pump {

bool install()
{
    if (g_installed) return true;
    if (!Il2Cpp::isReady()) return false;

    void* addr = resolveUpdateNativeAddress();
    if (!addr)
    {
        Log::warn("Pump: cannot resolve Update address");
        return false;
    }

    g_targetAddr = addr;

    if (MH_Initialize() != MH_OK)
    {
        Log::warn("Pump: MH_Initialize failed");
        return false;
    }

    MH_STATUS s = MH_CreateHook(g_targetAddr, (void*)&Hook_Update, (void**)&g_origUpdate);
    if (s != MH_OK)
    {
        Log::warn("Pump: MH_CreateHook failed status=%d", (int)s);
        return false;
    }

    s = MH_EnableHook(g_targetAddr);
    if (s != MH_OK)
    {
        Log::warn("Pump: MH_EnableHook failed status=%d", (int)s);
        return false;
    }

    g_installed = true;
    Log::info("Pump: hooked SaveManager.Update at %p (RVA 0x%08X)",
              g_targetAddr,
              (unsigned)((uintptr_t)g_targetAddr - (uintptr_t)GetModuleHandleA("GameAssembly.dll")));
    return true;
}

bool isInstalled() { return g_installed; }

void uninstall()
{
    if (!g_installed) return;
    if (g_targetAddr) MH_DisableHook(g_targetAddr);
    MH_Uninitialize();
    g_installed    = false;
    g_origUpdate   = nullptr;
    g_targetAddr   = nullptr;
    InterlockedExchange(&g_managedInited, 0);
}

} // namespace Pump
