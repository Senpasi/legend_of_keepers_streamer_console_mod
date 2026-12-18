#pragma once
//
// Тонкий логгер в OutputDebugString. Смотреть DebugView (Sysinternals),
// фильтр "ConsoleMod".
//

#include <windows.h>
#include <cstdio>
#include <cstdarg>

namespace Log {

inline void vwrite(const char* level, const char* fmt, va_list ap)
{
    char buf[1024];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "[ConsoleMod][%s] ", level);
    int n = (int)strlen(buf);
    _vsnprintf_s(buf + n, sizeof(buf) - n, _TRUNCATE, fmt, ap);
    strcat_s(buf, sizeof(buf), "\n");
    OutputDebugStringA(buf);
}

inline void info(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vwrite("info", fmt, ap); va_end(ap); }
inline void warn(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vwrite("warn", fmt, ap); va_end(ap); }
inline void err(const char* fmt, ...)  { va_list ap; va_start(ap, fmt); vwrite("ERR ", fmt, ap); va_end(ap); }

} // namespace Log