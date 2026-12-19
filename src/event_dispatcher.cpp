#include "event_dispatcher.h"
#include "event_parser.h"
#include "json_util.h"
#include "log.h"
#include <unordered_map>
#include <deque>

namespace EventDispatcher {

// Обработчики зарегистрированы вне, через addHandler (см. handlers.cpp).
static std::unordered_map<std::string, HandlerFn> g_handlers;

// pending: события, которые handler вернул Retry (модель ещё не готова -
// например событие пришло в главном меню). Храним raw + число попыток.
struct PendingItem
{
    Event   ev;
    int     retries;
    int     frames;
};
static std::deque<PendingItem> g_pending;

static OpenXcom::StreamerConsoleConnector g_connector;
static bool g_inited = false;

// Сколько кадров максимум ждём готовности матча (60fps -> ~30с). Свыше - отбрасываем.
static const int MAX_FRAMES = 1800;

// Простые JSON-обёртки для авто-ответов диспетчера (см. handlers.cpp
// где есть полноценный jsonEsc для строк пользователя).
static std::string jsonErr(const std::string& cmd, const std::string& msg)
{
    std::string out = "{\"cmd\":";
    out += EventJson::qstr(cmd);
    out += ",\"ok\":false,\"error\":";
    out += EventJson::qstr(msg);
    out += "}";
    return out;
}
static std::string jsonOk(const std::string& cmd)
{
    std::string out = "{\"cmd\":";
    out += EventJson::qstr(cmd);
    out += ",\"ok\":true}";
    return out;
}

void init()
{
    if (g_inited) return;
    g_inited = true;
    Log::info("dispatcher init");
}

void addHandler(const char* name, HandlerFn fn)
{
    g_handlers[name] = fn;
}

void startConnector()
{
    Log::info("starting streamer console connector");
    g_connector.start();
}

void stopConnector()
{
    g_connector.stop();
}

void sendResponse(const std::string& s)
{
    if (g_connector.isStarted())
        g_connector.sendData(s);
}

void pumpOnce()
{
    if (!g_inited) return;

    // 1) Забираем всё из очереди коннектора и парсим.
    char* raw = nullptr;
    while (g_connector.tryGetReceivedData(&raw))
    {
        Event ev;
        if (EventParser::parse(raw, ev))
        {
            PendingItem it; it.ev = ev; it.retries = 0; it.frames = 0;
            g_pending.push_back(it);
        }
        else
        {
            Log::warn("bad event payload: %s", raw ? raw : "(null)");
            sendResponse(jsonErr("", "bad_format"));
        }
        delete[] raw; // коннектор аллоцирует через new char[]
        raw = nullptr;
    }

    if (g_pending.empty()) return;

    // 2) Исполняем pending по порядку, сохраняя Retry на следующий кадр.
    std::deque<PendingItem> keep;
    for (PendingItem& it : g_pending)
    {
        auto h = g_handlers.find(it.ev.name);
        if (h == g_handlers.end())
        {
            Log::warn("unknown event: %s", it.ev.name.c_str());
            sendResponse(jsonErr(it.ev.name, "unknown_command"));
            continue;
        }

        const char* err = nullptr;
        Outcome o = h->second(it.ev, &err);

        if (o == Outcome::Retry)
        {
            it.retries++;
            it.frames++;
            if (it.frames > MAX_FRAMES)
            {
                Log::warn("event %s dropped (timeout waiting for match)", it.ev.name.c_str());
                sendResponse(jsonErr(it.ev.name, "timeout_waiting_for_match"));
            }
            else
            {
                keep.push_back(it);
            }
        }
        else if (o == Outcome::Responded)
        {
            // handler сам отправил JSON-ответ через sendResponse() -
            // диспетчер ничего не добавляет.
            (void)err;
        }
        else
        {
            if (err && *err)
                sendResponse(jsonErr(it.ev.name, err));
            else
                sendResponse(jsonOk(it.ev.name));
        }
    }
    g_pending.swap(keep);
}

} // namespace EventDispatcher

