#include "handlers.h"
#include "event_dispatcher.h"
#include "il2cpp_api.h"
#include "log.h"
#include <cstring>
#include <cstdlib>
#include <ctime>

using EventDispatcher::Outcome;
using EventDispatcher::HandlerFn;

static const char* ASM       = "Assembly-CSharp";
static const char* CLS_MODEL = "GameModel";
static const char* CLS_SAVE  = "SaveManager";

// Offsets полей (Il2CppInspector dump Assembly-CSharp):
// Monster: id@0x78(ulong) type@0x84(int) level@0x90(int) baseMonsterId@0x9C(int)
//          firstName@0xAC(string) wip@0xB1(bool) renamed@0xD0(bool)
// Card:    monster@0x10(Monster*)  - в карточке это НАШ клон (не прототип)
// Save:    inventory@0x10(Inventory*), stock@0x14(Stock*)   (гарнизон=stock)
// Inventory/Stock: monsterCardList@0x0C(List<MonsterCard>*)
static const uint32_t OFF_MON_ID         = 0x78;
static const uint32_t OFF_MON_TYPE       = 0x84;
static const uint32_t OFF_MON_LVL        = 0x90;
static const uint32_t OFF_MON_BASE_ID    = 0x9C;
static const uint32_t OFF_MON_FIRSTNAME  = 0xAC;
static const uint32_t OFF_MON_WIP        = 0xB1;
static const uint32_t OFF_MON_RENAMED    = 0xD0;
static const uint32_t OFF_CARD_MONSTER   = 0x10;
static const uint32_t OFF_SAVE_INVENTORY = 0x10;
static const uint32_t OFF_SAVE_STOCK     = 0x14;
static const uint32_t OFF_LIST_MONCARDS  = 0x0C; // у Inventory и Stock одинаково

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

// container = Inventory* или Stock*; вернуть List<MonsterCard>* по offset 0x0C.
static void* cardListOf(void* container)
{
    if (!container) return nullptr;
    return *(void**)((char*)container + OFF_LIST_MONCARDS);
}

// count элемента List<T> через get_Count (boxed Int32 -> +8). -1 если не удалось.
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

// последняя карточка List<MonsterCard> через get_Item(count-1) либо nullptr.
static void* listLast(void* list)
{
    if (!list) return nullptr;
    Il2CppClass* cls = Il2Cpp::objectGetClass(list);
    if (!cls) return nullptr;
    MethodInfo* mGetItem = Il2Cpp::methodFromName(cls, "get_Item", 1);
    if (!mGetItem) return nullptr;
    int cnt = listCount(list);
    if (cnt <= 0) return nullptr;
    int32_t idx = cnt - 1;
    void* p[1] = { &idx };
    void* exc = nullptr;
    void* item = Il2Cpp::invoke(mGetItem, list, p, &exc);
    if (exc) return nullptr;
    return item;
}

// add_monster;name=Vasia[;type=N][;id=N][;seed=N][;fromStartingDeck=1][;level=N]
//
// Путь без getRandomMonster (тот детерминированно падает в FindAll(Predicate)
// ->Monster.GetWip). get_monsterList()+get_Item(i) живы (Boehm managed-путь
// подтверждён). Собираем ВСЕХ валидных (id!=0 && !wip, опц. фильтр type) и
// выбираем СЛУЧАЙНОГО (ранее брали голову списка -> один и тот же монстр).
//   ;type=N - только данного типа (Monster.type@0x84)
//   ;id=N   - конкретный по id (переопределяет рандом)
//   ;seed=N - детерминированный псевдорандом (для повтора, отладка)
// Далее штатный FromId(id@0x78). Имя ставим ПОСЛЕ FromId в тот список
// (inventory ИЛИ stock/гарнизон), куда реально легла карточка.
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

    Il2CppClass* listCls = Il2Cpp::objectGetClass(list);
    if (!listCls) { if (errOut) *errOut = "objectGetClass(list) null"; return Outcome::Done; }

    MethodInfo* mCount = Il2Cpp::methodFromName(listCls, "get_Count", 0);
    if (!mCount) { if (errOut) *errOut = "get_Count not found on List<Monster>"; return Outcome::Done; }
    void* excC = nullptr;
    void* cntBox = Il2Cpp::invoke(mCount, list, nullptr, &excC);
    if (excC) { if (errOut) *errOut = "get_Count threw"; return Outcome::Done; }
    int count = cntBox ? *(int*)((char*)cntBox + 8) : 0;
    if (count < 0 || count > 4096) count = 4096;

    MethodInfo* mGetItem = Il2Cpp::methodFromName(listCls, "get_Item", 1);
    if (!mGetItem) { if (errOut) *errOut = "get_Item not found on List<Monster>"; return Outcome::Done; }

    // ---- собираем всех валидных (ранее: head-of-list + break => один и тот же)
    static const int MAXPICK = 1024;
    void*    validMon[MAXPICK];
    uint64_t validId [MAXPICK];
    int validN = 0;
    int filterType = ev.getArgInt("type", -1);

    for (int i = 0; i < count; ++i)
    {
        int32_t idx = i;
        void* iparams[1] = { &idx };
        void* exc1 = nullptr;
        void* mon = Il2Cpp::invoke(mGetItem, list, iparams, &exc1);
        if (exc1) break;                 // за реальным размером
        if (!mon) continue;

        uint64_t id      = *(uint64_t*)Il2Cpp::fieldAddrRaw(mon, OFF_MON_ID);
        int32_t  type    = *(int32_t*) Il2Cpp::fieldAddrRaw(mon, OFF_MON_TYPE);
        int32_t  wipFlag = *(int8_t*)  Il2Cpp::fieldAddrRaw(mon, OFF_MON_WIP);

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

    void*    picked     = validMon[chosen];
    uint64_t pickedId   = validId[chosen];
    int      pickedIndex= chosen;
    Log::info("add_monster: pick[%d/%d] id=%llu", chosen, validN,
              (unsigned long long)pickedId);

    const char* wantName = ev.getArg("name", "");

    Il2CppClass* saveCls = Il2Cpp::objectGetClass(currentSave);
    MethodInfo* mAdd = saveCls ? Il2Cpp::methodFromName(saveCls, "AddNewMonsterInInventoryFromId", 3) : nullptr;
    if (!mAdd)
    {
        Log::warn("AddNewMonsterInInventoryFromId not found (3-arg)");
        if (errOut) *errOut = "AddNewMonsterInInventoryFromId not found";
        return Outcome::Done;
    }

    void* invList   = cardListOf(*(void**)((char*)currentSave + OFF_SAVE_INVENTORY));
    void* stockList = cardListOf(*(void**)((char*)currentSave + OFF_SAVE_STOCK));
    int invBefore   = listCount(invList);
    int stockBefore = listCount(stockList);
    Log::info("add_monster: BEFORE inv=%d stock(garrison)=%d", invBefore, stockBefore);

    int32_t p_fromStart = ev.getArgBool("fromStartingDeck", false) ? 1 : 0;
    int32_t p_level     = ev.getArgInt("level", -1);
    void* addParams[3] = { &pickedId, &p_fromStart, &p_level };

    void* exc2 = nullptr;
    Il2Cpp::invoke(mAdd, currentSave, addParams, &exc2);

    int invAfter   = listCount(invList);
    int stockAfter = listCount(stockList);
    Log::info("add_monster: AFTER inv=%d stock(garrison)=%d (deltaInv=%d deltaStock=%d)",
              invAfter, stockAfter, invAfter - invBefore, stockAfter - stockBefore);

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
                Log::info("add_monster: NAME set '%s' on %s monster %p",
                          wantName,
                          (targetList == invList) ? "inventory" : "garrison", mon);
            }
            else { Log::warn("add_monster: newString failed, name NOT set"); }
        }
        else { Log::warn("add_monster: cloned monster not found -> skip name"); }
    }
    else if (!targetList)
    {
        Log::warn("add_monster: no list grew -> monster NOT added (name skipped)");
    }

    if (exc2) { if (errOut) *errOut = "AddNewMonsterInInventoryFromId threw"; return Outcome::Done; }

    Log::info("add_monster OK via monsterList[%d]+FromId id=%llu name='%s'",
              pickedIndex, (unsigned long long)pickedId, wantName ? wantName : "");
    return Outcome::Done;
}

static Outcome handlePing(const Event& ev, const char** errOut)
{
    (void)ev; (void)errOut;
    Log::info("ping from console");
    return Outcome::Done;
}

namespace Handlers {

void registerAll()
{
    EventDispatcher::addHandler("add_monster", (HandlerFn)&handleAddMonster);
    EventDispatcher::addHandler("ping",        (HandlerFn)&handlePing);
    Log::info("handlers registered");
}

} // namespace Handlers