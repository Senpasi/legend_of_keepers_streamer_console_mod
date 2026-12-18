#include "worker.h"
#include "il2cpp_api.h"
#include "pump.h"
#include "event_dispatcher.h"
#include "handlers.h"
#include "log.h"
#include <windows.h>

namespace {

volatile LONG g_running = 0;
HANDLE        g_thread  = nullptr;

// Ждём пока GameAssembly.dll загружен в процесс.
// ВАЖНО: worker НЕ делает НИ ОДНОГО managed-вызова - Boehm GC
// ещё не инициализирован, и ранний il2cpp_thread_attach роняет процесс
// с "Fatal error in GC. Collecting from unknown thread".
// Весь managed код выполняется позже, из Hook_Update в main managed
// потоке Unity, где Boehm уже готов.
static bool waitForGameAssembly()
{
    for (int i = 0; i < 20000; ++i) // ~60с при 3мс sleep
    {
        if (GetModuleHandleA("GameAssembly.dll") != nullptr)
        {
            // Даем Unity ещё немного времени на полную инициализацию.
            Sleep(1500);
            return true;
        }
        Sleep(3);
    }
    Log::warn("worker: GameAssembly.dll not loaded in time");
    return false;
}

static DWORD WINAPI ThreadProc(LPVOID)
{
    Log::info("worker: started");

    if (!waitForGameAssembly())
    {
        Log::err("worker: giving up");
        InterlockedExchange(&g_running, 0);
        return 1;
    }
    Log::info("worker: GameAssembly.dll present");

    // Нативная загрузка адресов il2cpp_* экспортов (только GetProcAddress,
    // managed ничего не дергает).
    if (!Il2Cpp::init())
    {
        Log::err("worker: Il2Cpp::init failed");
        InterlockedExchange(&g_running, 0);
        return 1;
    }

    EventDispatcher::init();
    Handlers::registerAll();

    // Патчим SaveManager.Update по RVA из дампа. Без managed вызовов.
    int tries = 0;
    while (!Pump::install() && InterlockedCompareExchange(&g_running, 1, 1) == 1)
    {
        Sleep(500);
        if (++tries > 240) { Log::err("worker: pump install failed"); break; }
    }

    EventDispatcher::startConnector();
    Log::info("worker: ready, connector started");

    while (InterlockedCompareExchange(&g_running, 1, 1) == 1)
        Sleep(250);

    Log::info("worker: shutting down");
    EventDispatcher::stopConnector();
    Pump::uninstall();
    return 0;
}

} // namespace

namespace Worker {

void spawn()
{
    if (InterlockedCompareExchange(&g_running, 1, 0) != 0)
        return;
    g_thread = CreateThread(nullptr, 0, ThreadProc, nullptr, 0, nullptr);
}

void signalStop()
{
    InterlockedExchange(&g_running, 0);
}

void shutdown()
{
    signalStop();
    if (g_thread)
    {
        WaitForSingleObject(g_thread, 3000);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }
}

bool isRunning()
{
    return InterlockedCompareExchange(&g_running, 1, 1) == 1;
}

} // namespace Worker
