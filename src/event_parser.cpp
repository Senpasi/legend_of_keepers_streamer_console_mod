#include "event_parser.h"
#include <cstring>
#include <cctype>

namespace EventParser {

static inline void trim(std::string& s)
{
    while (!s.empty() && isspace((unsigned char)s.front())) s.erase(s.begin());
    while (!s.empty() && isspace((unsigned char)s.back()))  s.pop_back();
}

bool parse(const char* raw, Event& out)
{
    if (!raw || !*raw) return false;

    std::string s(raw);
    size_t pos = 0;
    bool nameSet = false;

    while (pos <= s.size())
    {
        size_t semi = s.find(';', pos);
        std::string seg = (semi == std::string::npos) ? s.substr(pos) : s.substr(pos, semi - pos);
        trim(seg);

        if (!seg.empty())
        {
            size_t eq = seg.find('=');
            if (eq == std::string::npos)
            {
                if (!nameSet)
                {
                    out.name = seg;
                    nameSet = true;
                }
                // одиночный токен без значения - игнорируем
            }
            else
            {
                std::string k = seg.substr(0, eq);
                std::string v = seg.substr(eq + 1);
                trim(k);
                trim(v);
                if (!k.empty()) out.args[k] = v;
            }
        }
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }

    return nameSet;
}

} // namespace EventParser
