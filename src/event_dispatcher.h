#pragma once
#include "event.h"
#include "StreamerConsole/StreamerConsoleConnector.h"
#include <vector>
#include <string>

namespace EventDispatcher {

enum class Outcome { Done, Retry };

typedef Outcome (*HandlerFn)(const Event& ev, const char** errOut);

void init();
void startConnector();
void stopConnector();
void pumpOnce();
void sendResponse(const std::string& s);
void addHandler(const char* name, HandlerFn fn);

} // namespace EventDispatcher
