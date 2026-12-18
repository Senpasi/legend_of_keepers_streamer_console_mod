#pragma once

namespace Worker {

// Запускает фоновый поток инициализации (вызывается из DllMain ATTACH).
void spawn();

// Останавливает коннектор и снимает хук (DllMain DETACH).
void shutdown();

// Только поднимает stop-флаг, не дожидаясь потоков. Безопасно из
// DllMain(DLL_PROCESS_DETACH) при завершении процесса (loader lock).
void signalStop();

// Готовность для внешних проверок.
bool isRunning();

} // namespace Worker
