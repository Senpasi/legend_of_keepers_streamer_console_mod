#pragma once
//
// Обёртка над экспортируемыми функциями IL2CPP из GameAssembly.dll.
// Все нужные нам функции присутствуют в Export Directory (проверено),
// поэтому берём их через GetProcAddress по именам - это надёжнее, чем
// хардкодить RVA из дампа.
//

#include "il2cpp.h"
#include <cstdint>

namespace Il2Cpp {

// Загружает указатели на функции. Вызывать после того, как
// GameAssembly.dll загружен и il2cpp_init отработал.
// Возвращает false, если что-то критичное не найдено.
bool init();

// Готовность API.
bool isReady();

// Возвращает нативный address функции GameAssembly по её экспортируемому имени.
// (для диагностики/логирования)
void* getExport(const char* name);

// ====== Примитивы (тонкие тред-безопасные обёртки) ======

// Найти assembly image по имени файла/assembly (без .dll), напр. "Assembly-CSharp".
const Il2CppImage* getImage(const char* assemblyName);

// Найти класс по namespace + имени. ns = "" для глобального.
Il2CppClass* classFromName(const Il2CppImage* img, const char* ns, const char* cls);

// Найти метод по имени и числу параметров.
MethodInfo* methodFromName(Il2CppClass* klass, const char* name, int params);

// Найти поле по имени (экземплярное или статическое - различаются в рантайме).
FieldInfo* fieldFromName(Il2CppClass* klass, const char* name);

// Прочитать значение статического поля (экземплярные статические синглтоны).
// Для GameModel.instance / SaveManager.m_Instance (смещение 0x00).
void* getStaticField(Il2CppClass* klass, const char* name);

// Создать Il2CppSystem.String из UTF-8.
Il2CppString* newString(const char* utf8);

// Прочитать поле экземпляра (int32/uint32/pointer) из объекта.
void* getFieldInstanceRaw(void* obj, FieldInfo* f);
void  setFieldInstanceRaw(void* obj, FieldInfo* f, void* pData); // pData = &value

// class_of(obj) - для polymorphic вызовов.
Il2CppClass* objectGetClass(void* obj);

// Вызов метода. params = массив указателей на аргументы (каждый элемент -
// указатель на фактические данные: int32*, bool*(как int32*), void** и т.д.).
// Для 0 аргументов - params может быть nullptr.
// Возвращает результат (void* для void-методов) и заполняет *exc при ошибке.
void* invoke(MethodInfo* method, void* obj, void** params, void** exc);

// Нативный address метода (methodPointer из MethodInfo) - для MinHook.
void* methodNativeAddress(MethodInfo* m);

// Attach текущего нативного потока к managed VM. Обязательно перед
// ЛЮБЫМ вызовом il2cpp_* из нашего потока (кроме worker, который сам делает attach).
void attachCurrentThread();

// GC handle, чтобы объект не собирался (для кэшей).
uint32_t makeGCHandle(void* obj, bool strong);

// Освободить GCHandle, созданный makeGCHandle.
void releaseGCHandle(uint32_t handle);

// ====== Управление Boehm GC (изоляция нашего hook-потока от collection) ======
// Пока Boehm collection выключен (il2cpp_gc_disable), он НЕ стартует и НЕ
// сканирует стеки в момент allocation внутри runtime_invoke => консервативный
// stack-scan наших нативных кадров (Hook_Update->pumpOnce->dispatch->handler)
// не происходит. Вызывать СТРОГО парами (Boehm ведёт счётчик отключений);
// надолго GC не держать выключенным (иначе мусор не соберётся -> утечка heap).
void gcDisable();
void gcEnable();

// Диагностика: действительно ли Boehm collection сейчас выключен
// (для проверки, что gcDisable реально подействовал).
bool gcIsDisabled();

// Прочитать поле экземпляра по смещению напрямую (для value-полей
// фиксированного размера). Boehm non-moving => offset стабилен.
inline void* fieldAddrRaw(void* obj, uint32_t offset)
{
    return (void*)((char*)obj + offset);
}

} // namespace Il2Cpp