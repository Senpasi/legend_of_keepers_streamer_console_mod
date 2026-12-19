#include "handlers.h"
#include "event_dispatcher.h"
#include "json_util.h"
#include "il2cpp_api.h"
#include "log.h"
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <string>
#include <windows.h>

using EventDispatcher::Outcome;
using EventDispatcher::HandlerFn;

static const char* ASM       = "Assembly-CSharp";
static const char* CLS_MODEL = "GameModel";
static const char* CLS_SAVE  = "SaveManager";

// ============================================================
// Смещения полей (Il2CppInspector dump Assembly-CSharp).
// Monster:extends CaractObject. Card:extends object.
// ============================================================
// --- CaractObject (base для Monster) ---
static const uint32_t OFF_CO_LIFE          = 0x0C; // float
static const uint32_t OFF_CO_MAXLIFE       = 0x10; // float
static const uint32_t OFF_CO_MORALE        = 0x18; // float
static const uint32_t OFF_CO_MAXMORALE     = 0x1C; // float
static const uint32_t OFF_CO_POWER         = 0x24; // float
static const uint32_t OFF_CO_SPEED         = 0x28; // float
static const uint32_t OFF_CO_ARMOR         = 0x2C; // float
static const uint32_t OFF_CO_MAXMOTIVATION = 0x40; // float
// --- Monster ---
static const uint32_t OFF_MON_ID           = 0x78; // ulong
static const uint32_t OFF_MON_NAME         = 0x80; // string (вид/species)
static const uint32_t OFF_MON_TYPE         = 0x84; // int
static const uint32_t OFF_MON_ELEM         = 0x88; // int
static const uint32_t OFF_MON_LVL          = 0x90; // int
static const uint32_t OFF_MON_BASE_ID      = 0x9C; // int
static const uint32_t OFF_MON_FIRSTNAME    = 0xAC; // string (имя игрока)
static const uint32_t OFF_MON_RARE         = 0xB0; // bool
static const uint32_t OFF_MON_WIP          = 0xB1; // bool
static const uint32_t OFF_MON_RENAMED      = 0xD0; // bool
// --- Card (base для MonsterCard/TrapCard) ---
static const uint32_t OFF_CARD_ID          = 0x08; // int
static const uint32_t OFF_CARD_MONSTER     = 0x10; // Monster*
static const uint32_t OFF_CARD_TRAP        = 0x14; // Trap*
static const uint32_t OFF_CARD_LOCKED      = 0x1C; // bool
static const uint32_t OFF_CARD_INJURED     = 0x1D; // bool
static const uint32_t OFF_CARD_STARTING    = 0x25; // bool
// --- MonsterCard ---
static const uint32_t OFF_MCARD_MOTIVATION = 0x2C; // int
static const uint32_t OFF_MCARD_BURNOUT    = 0x30; // bool
// --- Trap ---
static const uint32_t OFF_TRAP_ID          = 0x08; // int
static const uint32_t OFF_TRAP_NAME        = 0x0C; // string
static const uint32_t OFF_TRAP_LVL         = 0x14; // int
static const uint32_t OFF_TRAP_RARE        = 0x92; // bool
static const uint32_t OFF_TRAP_WIP         = 0x94; // bool
// --- Inventory / Stock ---
static const uint32_t OFF_LIST_MONCARDS    = 0x0C; // List<MonsterCard>*
static const uint32_t OFF_LIST_TRAPCARDS   = 0x10; // List<TrapCard>*
// --- Save ---
static const uint32_t OFF_SAVE_INVENTORY   = 0x10; // Inventory*
static const uint32_t OFF_SAVE_STOCK       = 0x14; // Stock*
static const uint32_t OFF_SAVE_PLAYER      = 0x18; // Player*
static const uint32_t OFF_SAVE_PERSISTENT  = 0x20; // PersistentDataBetweenRuns*
// --- Player ---
static const uint32_t OFF_P_CLASSID        = 0x0C; // int
static const uint32_t OFF_P_DAY            = 0x10; // int
static const uint32_t OFF_P_YEAR           = 0x14; // int
static const uint32_t OFF_P_GOLD           = 0x88; // int
static const uint32_t OFF_P_BLOOD          = 0x8C; // int
static const uint32_t OFF_P_TEAR           = 0x90; // int
static const uint32_t OFF_P_FRAG           = 0x94; // int
static const uint32_t OFF_P_ARCANE         = 0xC8; // int
// --- Master (босс/управляющий) ---
static const uint32_t OFF_MSTR_MONSTER     = 0x08; // Monster*
static const uint32_t OFF_MSTR_LEVEL       = 0x10; // int
static const uint32_t OFF_MSTR_XP          = 0x14; // int
static const uint32_t OFF_MSTR_TALENTS     = 0x1C; // int (availableTalentPoints)

static const int LIST_CAP = 4096;

// ============================================================
// Мелкие ридеры полей по смещению (Boehm non-moving => стабильно).
// ============================================================
static int      getInt  (void* o, uint32_t off) { return o ? *(int*)     ((char*)o + off) : 0; }
static uint64_t getU64  (void* o, uint32_t off) { return o ? *(uint64_t*)((char*)o + off) : 0; }
static float    getFlt  (void* o, uint32_t off) { return o ? *(float*)   ((char*)o + off) : 0.f; }
static int      getBool (void* o, uint32_t off) { return o ? (int)*(int8_t*)((char*)o + off) : 0; }

// managed System.String (UTF-16) -> UTF-8 в буфер.
static void readUtf16ToUtf8(const Il2CppString* s, char* out, size_t cap)
{
    out[0] = 0;
    if (!s || cap == 0) return;
    int len = s->length;
    if (len < 0) return;
    if (len > 2048) len = 2048;
    if (len == 0) return;
    int need = WideCharToMultiByte(CP_UTF8, 0, (LPCWCH)s->chars, len,
                                   nullptr, 0, nullptr, nullptr);
    if (need <= 0) return;
    if (need > (int)cap - 1) need = (int)cap - 1;
    WideCharToMultiByte(CP_UTF8, 0, (LPCWCH)s->chars, len, out, need,
                        nullptr, nullptr);
    out[need] = 0;
}

static std::string strField(void* obj, uint32_t offset)
{
    char buf[256] = {0};
    if (!obj) return buf;
    Il2CppString* s = *(Il2CppString**)((char*)obj + offset);
    readUtf16ToUtf8(s, buf, sizeof(buf));
    return buf;
}

static void* resolveCurrentSave(const char** errOut)
{
    const Il2CppImage* img = Il2Cpp::getImage(ASM);
    if (!img) return nullptr;

    Il2CppClass* smCls = Il2Cpp::classFromName(img, "", CLS_SAVE);
    if (!smCls) { if (errOut) *errOut = "SaveManager class not found"; return nullptr; }

    void* smInst = Il2Cpp::getStaticField(smCls, "m_Instance");
    if (!smInst)
    {
        MethodInfo* g = Il2Cpp::methodFromName(smCls, "get_Instance", 0);
        if (g) smInst = Il2Cpp::invoke(g, nullptr, nullptr, nullptr);
    }
    if (!smInst) return nullptr;

    FieldInfo* fCur = Il2Cpp::fieldFromName(smCls, "currentSave");
    if (!fCur) return nullptr;
    return Il2Cpp::getFieldInstanceRaw(smInst, fCur);
}

static void* getModelInstance(const char** errOut)
{
    const Il2CppImage* img = Il2Cpp::getImage(ASM);
    if (!img) { if (errOut) *errOut = "Assembly-CSharp image not found"; return nullptr; }
    Il2CppClass* modelCls = Il2Cpp::classFromName(img, "", CLS_MODEL);
    if (!modelCls) { if (errOut) *errOut = "GameModel class not found"; return nullptr; }
    void* mi = Il2Cpp::getStaticField(modelCls, "instance");
    if (!mi)
    {
        MethodInfo* g = Il2Cpp::methodFromName(modelCls, "get_Instance", 0);
        if (g) mi = Il2Cpp::invoke(g, nullptr, nullptr, nullptr);
    }
    if (!mi && errOut) *errOut = "GameModel.Instance null";
    return mi;
}

// container(Inventory*/Stock*) -> список карточек.
static void* monsterListOf(void* container) { return container ? *(void**)((char*)container + OFF_LIST_MONCARDS)  : nullptr; }
static void* trapListOf   (void* container) { return container ? *(void**)((char*)container + OFF_LIST_TRAPCARDS) : nullptr; }

// count List<T> через get_Count (boxed Int32 -> +8). -1 если не удалось.
static int listCount(void* list)
{
    if (!list) return -1;
    Il2CppClass* cls = Il2Cpp::objectGetClass(list);
    if (!cls) return -1;
    MethodInfo* mCount = Il2Cpp::methodFromName(cls, "get_Count", 0);
    if (!mCount) return -1;
    void* exc = nullptr;
    void* box = Il2Cpp::invoke(mCount, list, nullptr, &exc);
    if (exc || !box) return -1;
    return *(int*)((char*)box + 8);
}
static int listCountClamp(void* list) { int c = listCount(list); return c < 0 ? 0 : c; }

static MethodInfo* getItemMethod(void* list)
{
    if (!list) return nullptr;
    Il2CppClass* cls = Il2Cpp::objectGetClass(list);
    return cls ? Il2Cpp::methodFromName(cls, "get_Item", 1) : nullptr;
}
static void* listItem(void* list, MethodInfo* mGetItem, int i)
{
    if (!list || !mGetItem) return nullptr;
    int32_t ix = i; void* p[1] = { &ix }; void* exc = nullptr;
    void* it = Il2Cpp::invoke(mGetItem, list, p, &exc);
    return exc ? nullptr : it;
}

// последняя карточка List<T> через get_Item(count-1).
static void* listLast(void* list)
{
    if (!list) return nullptr;
    MethodInfo* m = getItemMethod(list);
    int cnt = listCount(list);
    if (cnt <= 0) return nullptr;
    return listItem(list, m, cnt - 1);
}

// ============================================================
// Формирование JSON-объектов.
// ============================================================
static void pushMonsterJson(std::string& out, const char* scope, int idx, void* card, bool first)
{
    void* mon = card ? *(void**)((char*)card + OFF_CARD_MONSTER) : nullptr;
    if (!first) out += ',';
    out += "{\"scope\":";        out += EventJson::qstr(scope);
    out += ",\"idx\":";          out += std::to_string(idx);
    out += ",\"cardId\":";       out += std::to_string(getInt(card, OFF_CARD_ID));
    out += ",\"name\":";         out += EventJson::qstr(strField(mon, OFF_MON_FIRSTNAME));
    out += ",\"species\":";      out += EventJson::qstr(strField(mon, OFF_MON_NAME));
    out += ",\"monsterId\":";    out += std::to_string((unsigned long long)getU64(mon, OFF_MON_ID));
    out += ",\"type\":";         out += std::to_string(getInt(mon, OFF_MON_TYPE));
    out += ",\"elem\":";         out += std::to_string(getInt(mon, OFF_MON_ELEM));
    out += ",\"lvl\":";          out += std::to_string(getInt(mon, OFF_MON_LVL));
    out += ",\"motivation\":";   out += std::to_string(getInt(card, OFF_MCARD_MOTIVATION));
    out += ",\"maxMotivation\":";out += EventJson::fnum(getFlt(mon, OFF_CO_MAXMOTIVATION));
    out += ",\"life\":";         out += EventJson::fnum(getFlt(mon, OFF_CO_LIFE));
    out += ",\"maxLife\":";      out += EventJson::fnum(getFlt(mon, OFF_CO_MAXLIFE));
    out += ",\"morale\":";       out += EventJson::fnum(getFlt(mon, OFF_CO_MORALE));
    out += ",\"maxMorale\":";    out += EventJson::fnum(getFlt(mon, OFF_CO_MAXMORALE));
    out += ",\"power\":";        out += EventJson::fnum(getFlt(mon, OFF_CO_POWER));
    out += ",\"armor\":";        out += EventJson::fnum(getFlt(mon, OFF_CO_ARMOR));
    out += ",\"startingDeck\":"; out += EventJson::boolean(getBool(card, OFF_CARD_STARTING));
    out += ",\"injured\":";      out += EventJson::boolean(getBool(card, OFF_CARD_INJURED));
    out += ",\"locked\":";       out += EventJson::boolean(getBool(card, OFF_CARD_LOCKED));
    out += ",\"burnout\":";      out += EventJson::boolean(getBool(card, OFF_MCARD_BURNOUT));
    out += ",\"rare\":";         out += EventJson::boolean(getBool(mon, OFF_MON_RARE));
    out += "}";
}

static void pushTrapJson(std::string& out, const char* scope, int idx, void* card, bool first)
{
    void* tr = card ? *(void**)((char*)card + OFF_CARD_TRAP) : nullptr;
    if (!first) out += ',';
    out += "{\"scope\":";        out += EventJson::qstr(scope);
    out += ",\"idx\":";          out += std::to_string(idx);
    out += ",\"cardId\":";       out += std::to_string(getInt(card, OFF_CARD_ID));
    out += ",\"name\":";         out += EventJson::qstr(strField(tr, OFF_TRAP_NAME));
    out += ",\"trapId\":";       out += std::to_string(getInt(tr, OFF_TRAP_ID));
    out += ",\"lvl\":";          out += std::to_string(getInt(tr, OFF_TRAP_LVL));
    out += ",\"startingDeck\":"; out += EventJson::boolean(getBool(card, OFF_CARD_STARTING));
    out += ",\"injured\":";      out += EventJson::boolean(getBool(card, OFF_CARD_INJURED));
    out += ",\"locked\":";       out += EventJson::boolean(getBool(card, OFF_CARD_LOCKED));
    out += ",\"rare\":";         out += EventJson::boolean(getBool(tr, OFF_TRAP_RARE));
    out += "}";
}


// add_monster;name=Vasia[;type=N][;id=N][;seed=N][;fromStartingDeck=1][;level=N]
static Outcome handleAddMonster(const Event& ev, const char** errOut)
{
    Log::info("add_monster ENTER");

    void* currentSave = resolveCurrentSave(errOut);
    if (!currentSave) { Log::info("add_monster: no currentSave -> Retry"); return Outcome::Retry; }

    const Il2CppImage* img = Il2Cpp::getImage(ASM);
    if (!img) { if (errOut) *errOut = "Assembly-CSharp image not found"; return Outcome::Done; }

    Il2CppClass* modelCls = Il2Cpp::classFromName(img, "", CLS_MODEL);
    if (!modelCls) { if (errOut) *errOut = "GameModel class not found"; return Outcome::Done; }

    void* modelInst = Il2Cpp::getStaticField(modelCls, "instance");
    if (!modelInst)
    {
        MethodInfo* g = Il2Cpp::methodFromName(modelCls, "get_Instance", 0);
        if (g) modelInst = Il2Cpp::invoke(g, nullptr, nullptr, nullptr);
    }
    if (!modelInst) { if (errOut) *errOut = "GameModel.Instance null"; return Outcome::Retry; }

    MethodInfo* mMonsterList = Il2Cpp::methodFromName(modelCls, "get_monsterList", 0);
    if (!mMonsterList) { if (errOut) *errOut = "get_monsterList method not found"; return Outcome::Done; }

    void* exc0 = nullptr;
    void* list = Il2Cpp::invoke(mMonsterList, modelInst, nullptr, &exc0);
    if (exc0) { if (errOut) *errOut = "get_monsterList threw"; return Outcome::Done; }
    if (!list)  { if (errOut) *errOut = "get_monsterList null"; return Outcome::Done; }

    int count = listCount(list);
    if (count < 0 || count > LIST_CAP) count = LIST_CAP;

    MethodInfo* mGetItem = getItemMethod(list);
    if (!mGetItem) { if (errOut) *errOut = "get_Item not found on List<Monster>"; return Outcome::Done; }

    // Собираем валидных (id!=0 && !wip, опц. фильтр type).
    static const int MAXPICK = 1024;
    void*    validMon[MAXPICK];
    uint64_t validId [MAXPICK];
    int validN = 0;
    int filterType = ev.getArgInt("type", -1);

    for (int i = 0; i < count && i < LIST_CAP; ++i)
    {
        void* mon = listItem(list, mGetItem, i);
        if (!mon) continue;

        uint64_t id      = getU64(mon, OFF_MON_ID);
        int32_t  type    = getInt (mon, OFF_MON_TYPE);
        int32_t  wipFlag = getBool(mon, OFF_MON_WIP);

        if (id == 0 || wipFlag != 0) continue;
        if (filterType >= 0 && type != filterType) continue;

        if (validN < MAXPICK) { validMon[validN] = mon; validId[validN] = id; ++validN; }
    }
    Log::info("add_monster: valid=%d of %d (filterType=%d)", validN, count, filterType);
    if (validN == 0) { if (errOut) *errOut = "no valid monster in monsterList"; return Outcome::Done; }

    // ---- выбор: конкретный id -> иначе детерм. seed -> иначе случайный
    int chosen = 0;
    long long wantId = (long long)ev.getArgInt("id", -1);
    if (wantId >= 0)
    {
        int found = -1;
        for (int k = 0; k < validN; ++k) if ((long long)validId[k] == wantId) { found = k; break; }
        if (found < 0) { Log::warn("add_monster: id=%lld not in valid set -> random", wantId); }
        else chosen = found;
    }
    if (wantId < 0 || chosen == 0)
    {
        int seedArg = ev.getArgInt("seed", -1);
        static bool seeded = false;
        if (!seeded) { srand((unsigned)time(nullptr)); seeded = true; }
        unsigned r;
        if (seedArg >= 0)
            r = (unsigned)(((unsigned long long)(unsigned)seedArg * 2654435761u) & 0xFFFFFFFFu);
        else
            r = (unsigned)rand();
        chosen = (int)(r % (unsigned)validN);
    }

    uint64_t pickedId = validId[chosen];
    Log::info("add_monster: pick[%d/%d] id=%llu", chosen, validN, (unsigned long long)pickedId);

    const char* wantName = ev.getArg("name", "");

    Il2CppClass* saveCls = Il2Cpp::objectGetClass(currentSave);
    MethodInfo* mAdd = saveCls ? Il2Cpp::methodFromName(saveCls, "AddNewMonsterInInventoryFromId", 3) : nullptr;
    if (!mAdd) { if (errOut) *errOut = "AddNewMonsterInInventoryFromId not found"; return Outcome::Done; }

    void* invList   = monsterListOf(*(void**)((char*)currentSave + OFF_SAVE_INVENTORY));
    void* stockList = monsterListOf(*(void**)((char*)currentSave + OFF_SAVE_STOCK));
    int invBefore   = listCount(invList);
    int stockBefore = listCount(stockList);

    int32_t p_fromStart = ev.getArgBool("fromStartingDeck", false) ? 1 : 0;
    int32_t p_level     = ev.getArgInt("level", -1);
    void* addParams[3] = { &pickedId, &p_fromStart, &p_level };

    void* exc2 = nullptr;
    Il2Cpp::invoke(mAdd, currentSave, addParams, &exc2);

    int invAfter   = listCount(invList);
    int stockAfter = listCount(stockList);
    Log::info("add_monster: AFTER inv=%d stock=%d", invAfter, stockAfter);

    void* targetList = nullptr;
    if (invAfter > invBefore)          targetList = invList;
    else if (stockAfter > stockBefore) targetList = stockList;

    if (targetList && wantName && wantName[0])
    {
        void* card = listLast(targetList);
        void* mon  = card ? *(void**)((char*)card + OFF_CARD_MONSTER) : nullptr;
        if (mon)
        {
            Il2CppString* nm = Il2Cpp::newString(wantName);
            if (nm)
            {
                *(Il2CppString**)((char*)mon + OFF_MON_FIRSTNAME) = nm;
                *(int32_t*)((char*)mon + OFF_MON_RENAMED) = 1;
            }
        }
    }

    if (exc2)        { if (errOut) *errOut = "AddNewMonsterInInventoryFromId threw"; return Outcome::Done; }
    if (!targetList) { if (errOut) *errOut = "monster_not_added";                     return Outcome::Done; }

    std::string out = "{\"cmd\":\"add_monster\",\"ok\":true,\"monsterId\":";
    out += std::to_string((unsigned long long)pickedId);
    out += ",\"name\":";
    out += EventJson::qstr(wantName ? wantName : "");
    out += ",\"scope\":";
    out += EventJson::qstr(targetList == invList ? "inventory" : "garrison");
    out += "}";
    EventDispatcher::sendResponse(out);
    return Outcome::Responded;
}

static Outcome handlePing(const Event& ev, const char** errOut)
{
    (void)ev; (void)errOut;
    Log::info("ping from console");
    return Outcome::Done;
}

// ============================================================
// list_monsters[;scope=inv|stock|all][;detailed=0|1]
// ============================================================
static Outcome handleListMonsters(const Event& ev, const char** errOut)
{
    void* save = resolveCurrentSave(errOut);
    if (!save) return Outcome::Retry;

    std::string scope = ev.getArg("scope", "all");
    bool doInv  = (scope == "inv"   || scope == "all");
    bool doStk  = (scope == "stock" || scope == "all");

    void* invList   = doInv ? monsterListOf(*(void**)((char*)save + OFF_SAVE_INVENTORY)) : nullptr;
    void* stockList = doStk ? monsterListOf(*(void**)((char*)save + OFF_SAVE_STOCK))     : nullptr;

    int nI = listCountClamp(invList);
    int nS = listCountClamp(stockList);
    MethodInfo* mI = getItemMethod(invList);
    MethodInfo* mS = getItemMethod(stockList);

    std::string out = "{\"cmd\":\"list_monsters\",\"scope\":";
    out += EventJson::qstr(scope);
    out += ",\"counts\":{\"inventory\":" + std::to_string(nI) + ",\"stock\":" + std::to_string(nS) + "}";
    out += ",\"monsters\":[";
    bool first = true;
    if (invList && mI) for (int i = 0; i < nI && i < LIST_CAP; ++i)
    {
        void* c = listItem(invList, mI, i);
        if (c) { pushMonsterJson(out, "inventory", i, c, first); first = false; }
    }
    if (stockList && mS) for (int i = 0; i < nS && i < LIST_CAP; ++i)
    {
        void* c = listItem(stockList, mS, i);
        if (c) { pushMonsterJson(out, "stock", i, c, first); first = false; }
    }
    out += "]}";

    EventDispatcher::sendResponse(out);
    return Outcome::Responded;
}

// ============================================================
// list_traps[;scope=inv|stock|all]
// ============================================================
static Outcome handleListTraps(const Event& ev, const char** errOut)
{
    void* save = resolveCurrentSave(errOut);
    if (!save) return Outcome::Retry;

    std::string scope = ev.getArg("scope", "all");
    bool doInv  = (scope == "inv"   || scope == "all");
    bool doStk  = (scope == "stock" || scope == "all");

    void* invList   = doInv ? trapListOf(*(void**)((char*)save + OFF_SAVE_INVENTORY)) : nullptr;
    void* stockList = doStk ? trapListOf(*(void**)((char*)save + OFF_SAVE_STOCK))     : nullptr;

    int nI = listCountClamp(invList);
    int nS = listCountClamp(stockList);
    MethodInfo* mI = getItemMethod(invList);
    MethodInfo* mS = getItemMethod(stockList);

    std::string out = "{\"cmd\":\"list_traps\",\"scope\":";
    out += EventJson::qstr(scope);
    out += ",\"counts\":{\"inventory\":" + std::to_string(nI) + ",\"stock\":" + std::to_string(nS) + "}";
    out += ",\"traps\":[";
    bool first = true;
    if (invList && mI) for (int i = 0; i < nI && i < LIST_CAP; ++i)
    {
        void* c = listItem(invList, mI, i);
        if (c) { pushTrapJson(out, "inventory", i, c, first); first = false; }
    }
    if (stockList && mS) for (int i = 0; i < nS && i < LIST_CAP; ++i)
    {
        void* c = listItem(stockList, mS, i);
        if (c) { pushTrapJson(out, "stock", i, c, first); first = false; }
    }
    out += "]}";

    EventDispatcher::sendResponse(out);
    return Outcome::Responded;
}

// ============================================================
// list_resources  (золото/слезы/кровь/осколки/аркана + дата + класс)
// ============================================================
static Outcome handleListResources(const Event& ev, const char** errOut)
{
    (void)ev;
    void* save = resolveCurrentSave(errOut);
    if (!save) return Outcome::Retry;

    void* player = *(void**)((char*)save + OFF_SAVE_PLAYER);
    if (!player) { if (errOut) *errOut = "Player null"; return Outcome::Done; }

    std::string out = "{\"cmd\":\"list_resources\",\"ok\":true";
    out += ",\"classId\":";       out += std::to_string(getInt(player, OFF_P_CLASSID));
    out += ",\"day\":";           out += std::to_string(getInt(player, OFF_P_DAY));
    out += ",\"year\":";          out += std::to_string(getInt(player, OFF_P_YEAR));
    out += ",\"gold\":";          out += std::to_string(getInt(player, OFF_P_GOLD));
    out += ",\"blood\":";         out += std::to_string(getInt(player, OFF_P_BLOOD));
    out += ",\"tears\":";         out += std::to_string(getInt(player, OFF_P_TEAR));
    out += ",\"fragments\":";     out += std::to_string(getInt(player, OFF_P_FRAG));
    out += ",\"arcanePoints\":";  out += std::to_string(getInt(player, OFF_P_ARCANE));
    out += "}";

    EventDispatcher::sendResponse(out);
    return Outcome::Responded;
}

// ============================================================
// list_master  (босс/управляющий: уровень + его статы)
// ============================================================
static Outcome handleListMaster(const Event& ev, const char** errOut)
{
    (void)ev;
    void* save = resolveCurrentSave(errOut);
    if (!save) return Outcome::Retry;

    Il2CppClass* saveCls = Il2Cpp::objectGetClass(save);
    MethodInfo* mCur = saveCls ? Il2Cpp::methodFromName(saveCls, "GetCurrentMaster", 0) : nullptr;
    void* master = nullptr;
    if (mCur)
    {
        void* exc = nullptr;
        master = Il2Cpp::invoke(mCur, save, nullptr, &exc);
    }

    std::string out = "{\"cmd\":\"list_master\",\"ok\":true,\"master\":";
    if (!master)
    {
        out += "null}";
        EventDispatcher::sendResponse(out);
        return Outcome::Responded;
    }

    void* mon = *(void**)((char*)master + OFF_MSTR_MONSTER);
    out += "{";
    out += "\"level\":";          out += std::to_string(getInt(master, OFF_MSTR_LEVEL));
    out += ",\"xp\":";            out += std::to_string(getInt(master, OFF_MSTR_XP));
    out += ",\"availableTalentPoints\":"; out += std::to_string(getInt(master, OFF_MSTR_TALENTS));
    out += ",\"name\":";          out += EventJson::qstr(strField(mon, OFF_MON_FIRSTNAME));
    out += ",\"species\":";       out += EventJson::qstr(strField(mon, OFF_MON_NAME));
    out += ",\"monsterId\":";     out += std::to_string((unsigned long long)getU64(mon, OFF_MON_ID));
    out += ",\"type\":";          out += std::to_string(getInt(mon, OFF_MON_TYPE));
    out += ",\"life\":";          out += EventJson::fnum(getFlt(mon, OFF_CO_LIFE));
    out += ",\"maxLife\":";       out += EventJson::fnum(getFlt(mon, OFF_CO_MAXLIFE));
    out += ",\"morale\":";        out += EventJson::fnum(getFlt(mon, OFF_CO_MORALE));
    out += ",\"maxMorale\":";     out += EventJson::fnum(getFlt(mon, OFF_CO_MAXMORALE));
    out += ",\"power\":";         out += EventJson::fnum(getFlt(mon, OFF_CO_POWER));
    out += ",\"armor\":";         out += EventJson::fnum(getFlt(mon, OFF_CO_ARMOR));
    out += "}}";

    EventDispatcher::sendResponse(out);
    return Outcome::Responded;
}

// ============================================================
// list_catalog[;kind=monsters|traps|all][;filter=<type>]
// Все валидные (id!=0 && !wip) прототипы игры.
// ============================================================
static Outcome handleListCatalog(const Event& ev, const char** errOut)
{
    void* model = getModelInstance(errOut);
    if (!model) return Outcome::Retry;

    std::string kind = ev.getArg("kind", "all");
    bool doMon  = (kind == "monsters" || kind == "all");
    bool doTrap = (kind == "traps"    || kind == "all");
    int  filterType = ev.getArgInt("filter", -1);

    int nMon = 0, nTrap = 0;

    // Считаем сначала (для counts), потом пишем entries за один проход-массив.
    std::string monArr, trapArr;
    bool mFirst = true, tFirst = true;

    if (doMon)
    {
        MethodInfo* m = Il2Cpp::methodFromName(Il2Cpp::objectGetClass(model), "get_monsterList", 0);
        void* list = m ? Il2Cpp::invoke(m, model, nullptr, nullptr) : nullptr;
        MethodInfo* gi = getItemMethod(list);
        int cnt = listCountClamp(list);
        for (int i = 0; gi && i < cnt && i < LIST_CAP; ++i)
        {
            void* mon = listItem(list, gi, i);
            if (!mon) continue;
            uint64_t id = getU64(mon, OFF_MON_ID);
            int type    = getInt (mon, OFF_MON_TYPE);
            if (id == 0 || getBool(mon, OFF_MON_WIP)) continue;
            if (filterType >= 0 && type != filterType) continue;
            if (!mFirst) monArr += ',';
            monArr += "{\"kind\":\"monster\"";
            monArr += ",\"id\":";       monArr += std::to_string((unsigned long long)id);
            monArr += ",\"name\":";     monArr += EventJson::qstr(strField(mon, OFF_MON_NAME));
            monArr += ",\"type\":";     monArr += std::to_string(type);
            monArr += ",\"lvl\":";      monArr += std::to_string(getInt(mon, OFF_MON_LVL));
            monArr += ",\"rare\":";     monArr += EventJson::boolean(getBool(mon, OFF_MON_RARE));
            monArr += "}";
            mFirst = false; ++nMon;
        }
    }

    if (doTrap)
    {
        MethodInfo* m = Il2Cpp::methodFromName(Il2Cpp::objectGetClass(model), "get_trapList", 0);
        void* list = m ? Il2Cpp::invoke(m, model, nullptr, nullptr) : nullptr;
        MethodInfo* gi = getItemMethod(list);
        int cnt = listCountClamp(list);
        for (int i = 0; gi && i < cnt && i < LIST_CAP; ++i)
        {
            void* tr = listItem(list, gi, i);
            if (!tr) continue;
            int id = getInt(tr, OFF_TRAP_ID);
            if (id == 0 || getBool(tr, OFF_TRAP_WIP)) continue;
            if (!tFirst) trapArr += ',';
            trapArr += "{\"kind\":\"trap\"";
            trapArr += ",\"id\":";   trapArr += std::to_string(id);
            trapArr += ",\"name\":"; trapArr += EventJson::qstr(strField(tr, OFF_TRAP_NAME));
            trapArr += ",\"lvl\":";  trapArr += std::to_string(getInt(tr, OFF_TRAP_LVL));
            trapArr += ",\"rare\":"; trapArr += EventJson::boolean(getBool(tr, OFF_TRAP_RARE));
            trapArr += "}";
            tFirst = false; ++nTrap;
        }
    }

    std::string out = "{\"cmd\":\"list_catalog\",\"kind\":";
    out += EventJson::qstr(kind);
    out += ",\"filterType\":" + std::to_string(filterType);
    out += ",\"counts\":{\"monsters\":" + std::to_string(nMon) + ",\"traps\":" + std::to_string(nTrap) + "}";
    out += ",\"entries\":[" + monArr;
    if (!monArr.empty() && !trapArr.empty()) out += ',';
    out += trapArr + "]}";

    EventDispatcher::sendResponse(out);
    return Outcome::Responded;
}

namespace Handlers {

void registerAll()
{
    EventDispatcher::addHandler("add_monster",    (HandlerFn)&handleAddMonster);
    EventDispatcher::addHandler("ping",           (HandlerFn)&handlePing);
    EventDispatcher::addHandler("list_monsters",  (HandlerFn)&handleListMonsters);
    EventDispatcher::addHandler("list_traps",     (HandlerFn)&handleListTraps);
    EventDispatcher::addHandler("list_resources", (HandlerFn)&handleListResources);
    EventDispatcher::addHandler("list_master",    (HandlerFn)&handleListMaster);
    EventDispatcher::addHandler("list_catalog",   (HandlerFn)&handleListCatalog);
    Log::info("handlers registered");
}

} // namespace Handlers