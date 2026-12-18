#pragma once
//
// Внутреннее представление распарсенного события.
// Формат со стороны консоли (plain text):
//   add_monster;name=Vasia
//   add_monster;name=Bob;forceRare=1
// Первый сегмент - имя события, дальше ключ=пары через ';'.
//

#include <string>
#include <unordered_map>

struct Event
{
    std::string name;
    std::unordered_map<std::string, std::string> args;

    const char* getArg(const char* key, const char* def = "") const
    {
        auto it = args.find(key);
        return it != args.end() ? it->second.c_str() : def;
    }
    int getArgInt(const char* key, int def) const
    {
        auto it = args.find(key);
        if (it == args.end()) return def;
        try { return std::stoi(it->second); } catch (...) { return def; }
    }
    bool getArgBool(const char* key, bool def) const
    {
        auto it = args.find(key);
        if (it == args.end()) return def;
        return it->second == "1" || it->second == "true" || it->second == "True";
    }
};
