#pragma once

namespace Pump {

// Патчит managed SaveManager.Update через MinHook. Идемпотентно; если
// SaveManager.Update ещё не резолвится — вернёт false (worker ретраит).
// ВАЖНО: il2cpp на x86 компилирует managed-методы в __cdecl
// (this = первый параметр стека, НЕ ecx/thiscall) — хук тоже __cdecl.
bool install();

bool isInstalled();

// Снять хук при выгрузке.
void uninstall();

} // namespace Pump
