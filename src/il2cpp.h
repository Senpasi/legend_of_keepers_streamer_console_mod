#pragma once
//
// Минимально достаточный набор структур/типов IL2CPP для x86-хоста.
// Внутренности Il2CppClass/MethodInfo/... намеренно неполные:
// нам нужны только поля methodPointer, name, parameter_count и offsets.
//

#include <cstdint>

// Базовый managed-объект. klass = Il2CppClass*, monitor = синхронизация.
struct Il2CppObject
{
    void* klass;   // Il2CppClass*
    void* monitor;
};

// System.String. length в UTF-16 code units, chars за ним.
struct Il2CppString
{
    Il2CppObject obj;
    int32_t    length;
    uint16_t   chars[1]; // variable length
};

// System.Array (для List<T> не нужен напрямую, но держим).
struct Il2CppArray
{
    Il2CppObject obj;
    void*    bounds;
    int32_t  max_length;
    int32_t  vec[1];
};

// Оpaque-указатели на runtime-структуры IL2CPP.
struct Il2CppClass;
struct Il2CppImage;
struct Il2CppAssembly;
struct Il2CppDomain;
struct Il2CppReflectionType;

// MethodInfo - нам важны methodPointer (native entry) и параметрические поля.
// Порядок полей соответствует типичной раскладке v24.x; читаем только
// methodPointer (смещение 0x00) и, если понадобится, parameter_count/flags.
struct MethodInfo
{
    void*        methodPointer;      // 0x00 - native код метода (это и патчим)
    void*        invoker_method;     // 0x04
    const char*  name;               // 0x08
    Il2CppClass* klass;              // 0x0C
    void*        return_type;        // 0x10
    void*        parameters;         // 0x14
    // ... далее flags/slot/parameter_count - не трогаем
};

struct FieldInfo
{
    const char*  name;               // 0x00
    Il2CppClass* type;               // 0x04
    int32_t      offset;             // 0x08 (или указатель на static data)
    void*        parent;             // Il2CppClass* 0x0C
};

// bool в IL2CPP лежит как int32 (4 байта) в аргументах runtime_invoke.
// ulong = System.UInt64. enum = int32.