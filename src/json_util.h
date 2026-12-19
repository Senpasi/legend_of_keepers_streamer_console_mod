#pragma once
//
// Мини-хелперы для ручной генерации JSON (без managed-библиотек и без
// внешних зависимостей). Всё, что нужно консольному профилю, - чтобы
// каждый sendResponse() был валидным JSON-документом за один WriteFile.
//

#include <string>
#include <cstdio>
#include <cstring>

namespace EventJson
{

// Экранирование строки по RFC 8259. UTF-8 байты (>=0x20) идут как есть -
// это валидный JSON, парсер сам декодирует UTF-8 (кириллица и т.п.).
// Управляющие символы (<0x20) -> \uXXXX.
inline void esc(const char* s, std::string& out)
{
    out += '"';
    if (!s) { out += '"'; return; }
    for (const unsigned char* p = (const unsigned char*)s; *p; ++p)
    {
        unsigned char c = *p;
        switch (c)
        {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            default:
                if (c < 0x20)
                {
                    char u[8];
                    _snprintf_s(u, sizeof(u), _TRUNCATE, "\\u%04X", (unsigned)c);
                    out += u;
                }
                else
                {
                    out += (char)c;
                }
        }
    }
    out += '"';
}

inline std::string qstr(const std::string& s) { std::string o; esc(s.c_str(), o); return o; }
inline std::string qstr(const char* s)        { std::string o; esc(s, o);        return o; }

// float -> JSON number без запятой-как-разделителя-_locale_-проблем
// (printf %.4f всегда использует '.').
inline std::string fnum(float v, int prec = 4)
{
    char buf[32];
    _snprintf_s(buf, sizeof(buf), _TRUNCATE, "%.*f", prec, (double)v);
    // Нормализуем -0.0000 -> 0.0
    if (strcmp(buf, "-0.0000") == 0 || strcmp(buf, "-0.000") == 0 || strcmp(buf, "-0.0") == 0 || strcmp(buf, "-0") == 0)
        return "0.0";
    return buf;
}

inline std::string boolean(bool b) { return b ? "true" : "false"; }

} // namespace EventJson