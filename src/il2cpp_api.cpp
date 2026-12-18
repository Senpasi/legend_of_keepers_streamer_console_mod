#include "il2cpp_api.h"
#include "log.h"
#include <windows.h>
#include <cstring>

namespace Il2Cpp {

// ---- typedef'ы экспортируемых функций (cdecl на x86 IL2CPP) ----
typedef Il2CppDomain* (*f_domain_get)();
typedef void          (*f_thread_attach)(Il2CppDomain*);
typedef const Il2CppAssembly** (*f_domain_get_assemblies)(Il2CppDomain*, int32_t*);
typedef const Il2CppImage* (*f_assembly_get_image)(const Il2CppAssembly*);
typedef Il2CppClass*  (*f_class_from_name)(const Il2CppImage*, const char*, const char*);
typedef MethodInfo*   (*f_class_get_method_from_name)(Il2CppClass*, const char*, int);
typedef FieldInfo*    (*f_class_get_field_from_name)(Il2CppClass*, const char*);
typedef void*         (*f_object_get_class)(void*);
typedef Il2CppString* (*f_string_new)(const char*);
typedef void          (*f_field_get_value)(void*, FieldInfo*, void*);
typedef void          (*f_field_set_value)(void*, FieldInfo*, void*);
typedef void          (*f_field_static_get_value)(FieldInfo*, void*);
typedef void          (*f_class_get_static_field_data)(Il2CppClass*, void*);
typedef void*         (*f_runtime_invoke)(MethodInfo*, void*, void**, void**);
typedef uint32_t      (*f_gchandle_new)(void*, int32_t);
typedef void          (*f_gchandle_free)(uint32_t);
typedef const char*   (*f_image_get_name)(const Il2CppImage*);
typedef void          (*f_gc_disable)();
typedef void          (*f_gc_enable)();
typedef int32_t       (*f_gc_is_disabled)();

static HMODULE s_ga = nullptr;
static f_domain_get                       p_domain_get;
static f_thread_attach                    p_thread_attach;
static f_domain_get_assemblies            p_domain_get_assemblies;
static f_assembly_get_image               p_assembly_get_image;
static f_class_from_name                  p_class_from_name;
static f_class_get_method_from_name       p_class_get_method_from_name;
static f_class_get_field_from_name        p_class_get_field_from_name;
static f_object_get_class                 p_object_get_class;
static f_string_new                       p_string_new;
static f_field_get_value                  p_field_get_value;
static f_field_set_value                  p_field_set_value;
static f_field_static_get_value           p_field_static_get_value;
static f_class_get_static_field_data      p_class_get_static_field_data;
static f_runtime_invoke                   p_runtime_invoke;
static f_gchandle_new                    p_gchandle_new;
static f_gchandle_free                   p_gchandle_free;
static f_image_get_name                   p_image_get_name;
static f_gc_disable                       p_gc_disable;
static f_gc_enable                        p_gc_enable;
static f_gc_is_disabled                   p_gc_is_disabled;

static bool s_ready = false;

static FARPROC P(const char* n) { return (FARPROC)GetProcAddress(s_ga, n); }

bool init()
{
    if (s_ready) return true;
    s_ga = GetModuleHandleA("GameAssembly.dll");
    if (!s_ga) { Log::warn("GameAssembly.dll not loaded yet"); return false; }

    p_domain_get                  = (f_domain_get)               P("il2cpp_domain_get");
    p_thread_attach               = (f_thread_attach)            P("il2cpp_thread_attach");
    p_domain_get_assemblies       = (f_domain_get_assemblies)    P("il2cpp_domain_get_assemblies");
    p_assembly_get_image          = (f_assembly_get_image)       P("il2cpp_assembly_get_image");
    p_class_from_name             = (f_class_from_name)          P("il2cpp_class_from_name");
    p_class_get_method_from_name  = (f_class_get_method_from_name) P("il2cpp_class_get_method_from_name");
    p_class_get_field_from_name   = (f_class_get_field_from_name)P("il2cpp_class_get_field_from_name");
    p_object_get_class            = (f_object_get_class)         P("il2cpp_object_get_class");
    p_string_new                  = (f_string_new)               P("il2cpp_string_new");
    p_field_get_value             = (f_field_get_value)          P("il2cpp_field_get_value");
    p_field_set_value             = (f_field_set_value)          P("il2cpp_field_set_value");
    p_field_static_get_value      = (f_field_static_get_value)   P("il2cpp_field_static_get_value");
    p_class_get_static_field_data = (f_class_get_static_field_data) P("il2cpp_class_get_static_field_data");
    p_runtime_invoke              = (f_runtime_invoke)           P("il2cpp_runtime_invoke");
    p_gchandle_new               = (f_gchandle_new)            P("il2cpp_gchandle_new");
    p_gchandle_free              = (f_gchandle_free)           P("il2cpp_gchandle_free");
    p_image_get_name              = (f_image_get_name)           P("il2cpp_image_get_name");
    p_gc_disable                  = (f_gc_disable)               P("il2cpp_gc_disable");
    p_gc_enable                   = (f_gc_enable)                P("il2cpp_gc_enable");
    p_gc_is_disabled              = (f_gc_is_disabled)           P("il2cpp_gc_is_disabled");

    if (!p_gc_disable || !p_gc_enable)
        Log::warn("il2cpp_gc_disable/enable not found (GC isolate disabled)");

    if (!p_domain_get || !p_thread_attach || !p_runtime_invoke ||
        !p_class_from_name || !p_class_get_method_from_name || !p_string_new)
    {
        Log::warn("critical il2cpp exports missing");
        return false;
    }
    s_ready = true;
    Log::info("il2cpp API ready");
    return true;
}

bool isReady() { return s_ready; }

void* getExport(const char* name) { return s_ga ? (void*)GetProcAddress(s_ga, name) : nullptr; }

static bool imageMatches(const char* imgName, const char* want)
{
    if (!imgName || !want) return false;
    // Игнорируем возможный .dll суффикс в image->name.
    size_t wlen = strlen(want);
    if (_strnicmp(imgName, want, wlen) == 0)
    {
        const char* rest = imgName + wlen;
        return rest[0] == 0 || _stricmp(rest, ".dll") == 0;
    }
    return false;
}

const Il2CppImage* getImage(const char* assemblyName)
{
    Il2CppDomain* d = p_domain_get();
    if (!d || !p_domain_get_assemblies || !p_assembly_get_image || !p_image_get_name)
        return nullptr;
    int32_t count = 0;
    const Il2CppAssembly** ass = p_domain_get_assemblies(d, &count);
    if (!ass) return nullptr;
    for (int32_t i = 0; i < count; ++i)
    {
        const Il2CppImage* img = p_assembly_get_image(ass[i]);
        if (!img) continue;
        const char* nm = p_image_get_name(img);
        if (imageMatches(nm, assemblyName)) return img;
    }
    return nullptr;
}

Il2CppClass* classFromName(const Il2CppImage* img, const char* ns, const char* cls)
{
    if (!img || !p_class_from_name) return nullptr;
    return p_class_from_name(img, ns, cls);
}

MethodInfo* methodFromName(Il2CppClass* klass, const char* name, int params)
{
    if (!klass || !p_class_get_method_from_name) return nullptr;
    return p_class_get_method_from_name(klass, name, params);
}

FieldInfo* fieldFromName(Il2CppClass* klass, const char* name)
{
    if (!klass || !p_class_get_field_from_name) return nullptr;
    return p_class_get_field_from_name(klass, name);
}

void* getStaticField(Il2CppClass* klass, const char* name)
{
    FieldInfo* f = fieldFromName(klass, name);
    if (!f || !p_field_static_get_value) return nullptr;
    void* val = nullptr;
    p_field_static_get_value(f, &val);
    return val;
}

Il2CppString* newString(const char* utf8)
{
    if (!p_string_new) return nullptr;
    return p_string_new(utf8);
}

void* getFieldInstanceRaw(void* obj, FieldInfo* f)
{
    // Для УКАЗАТЕЛЬНЫХ полей (string, object, list): вернём сам указатель.
    void* val = nullptr;
    if (obj && f && p_field_get_value) p_field_get_value(obj, f, &val);
    return val;
}
void setFieldInstanceRaw(void* obj, FieldInfo* f, void* pData)
{
    // pValue = указатель НА данные (не сами данные).
    //   - для указательных полей передавать &ptrVar
    //   - для int/bool/enum     передавать &intVar
    if (obj && f && p_field_set_value) p_field_set_value(obj, f, pData);
}

Il2CppClass* objectGetClass(void* obj)
{
    if (!obj || !p_object_get_class) return nullptr;
    return (Il2CppClass*)p_object_get_class(obj);
}

void* invoke(MethodInfo* m, void* obj, void** params, void** exc)
{
    if (!m || !p_runtime_invoke) return nullptr;
    void* e = nullptr;
    void** excPtr = exc ? exc : &e;
    void* ret = p_runtime_invoke(m, obj, params, excPtr);
    return ret;
}

void* methodNativeAddress(MethodInfo* m)
{
    return m ? *(void**)m : nullptr; // methodPointer = первый член структуры
}

void attachCurrentThread()
{
    Il2CppDomain* d = p_domain_get();
    if (d && p_thread_attach) p_thread_attach(d);
}

uint32_t makeGCHandle(void* obj, bool strong)
{
    if (!obj || !p_gchandle_new) return 0;
    return p_gchandle_new(obj, strong ? 1 : 0);
}
void releaseGCHandle(uint32_t handle)
{
    if (handle && p_gchandle_free) p_gchandle_free(handle);
}

void gcDisable()
{
    if (p_gc_disable) p_gc_disable();
}
void gcEnable()
{
    if (p_gc_enable) p_gc_enable();
}
bool gcIsDisabled()
{
    if (!p_gc_is_disabled) return false;
    return p_gc_is_disabled() != 0;
}

} // namespace Il2Cpp