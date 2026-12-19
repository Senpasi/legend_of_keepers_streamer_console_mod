#pragma once
#include "event.h"
#include "StreamerConsole/StreamerConsoleConnector.h"
#include <vector>
#include <string>

namespace EventDispatcher {

// Retry   - состояние игры ещё не готово, повторить на следующем кадре.
// Responded - обработчик сам отправил ответ (JSON) через sendResponse();
//             диспетчер НЕ добавляет авто-ответ OK/ERR.
enum class Outcome { Done, Retry, Responded };

typedef Outcome (*HandlerFn)(const Event& ev, const char** errOut);

void init();
void startConnector();
void stopConnector();
void pumpOnce();
void sendResponse(const std::string& s);
void addHandler(const char* name, HandlerFn fn);

} // namespace EventDispatcher
