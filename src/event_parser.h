#pragma once
#include "event.h"
#include <string>

namespace EventParser {

// Парсит строку вида "add_monster;name=Vasia;forceRare=1".
// Возвращает false, если строка пустая/без имени события.
bool parse(const char* raw, Event& out);

} // namespace EventParser
