# Legend of Keepers — Universal Streamer Console Mod

[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%20x86-lightgrey)]()
[![Status](https://img.shields.io/badge/status-early--alpha-orange)]()

Нативный C++ мод для **Legend of Keepers: Career of a Dungeon Master**,
интегрирующий игру с
[**Universal Streamer Console**](https://github.com/Senpasi/StreamerConsole/releases)
(Senpasi). Мод работает как нативная DLL и напрямую ходит в IL2CPP-структуры
игры через `il2cpp` API — без Harmony, BepInEx и MelonLoader.

> **Статус:** ранняя альфа. Пока реализована только одна осмысленная команда —
> `add_monster` (добавление именованного монстра в инвентарь/гарнизон).
> Инфраструктура для новых команд готова и расширяется одним обработчиком
> в `src/handlers.cpp`.

---

## Возможности

### Сейчас
| Команда        | Аргументы                                                                                                                                                       | Описание                                                                                                                                       |
|----------------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------|
| `ping`         | —                                                                                                                                                               | Проверка связи (логирует `ping from console`).                                                                                                  |
| `add_monster`  | `name=<строка>` — имя монстра<br>`type=<int>` — фильтр по типу `Monster.type`<br>`id=<int>` — конкретный id (переопределяет рандом)<br>`seed=<int>` — детерминированный выбор (для отладки/повторов)<br>`level=<int>` — уровень<br>`fromStartingDeck=<0\|1>` — помечать как стартовую колоду | Собирает валидных монстров из `GameModel.monsterList` (пропуская `id==0` и `wip==true`), выбирает случайного (или по `id`/`seed`), вызывает `SaveManager.AddNewMonsterInInventoryFromId(id, fromStartingDeck, level)` и переименоывает получившуюся карточку. |

### Формат события
Мод получает события из консоли как plain-text:
```
add_monster;name=Vasia
add_monster;name=Толя;type=3;level=5
add_monster;name=Kliksha;id=42;fromStartingDeck=1
ping
```
Первый сегмент — имя обработчика, дальше пары `ключ=значение`, разделённые `;`.
Парсер: `src/event_parser.cpp`, внутреннее представление — `struct Event` (`src/event.h`).

### В планах
- `ingure_rnd_monster`, `rename_monster`, `heal_monster` — работа с уже заведёнными карточками.
- `add_trap` / `brake_trap` — аналогично с `Stock`/ловушками.
- `give_resources` — выдача золота/слез
- `set_morale` — мотивация гарнизона.
- `list_*` — инспекция текущего сейва (для обогащения контекста консоли и ИИ-модов).
- Ответы обратно в консоль (сейчас канал для этого уже есть, но хендлеры его не пишут, только лог).

---

## Установка

1. Скачай **Universal Streamer Console** с
   [releases консоли](https://github.com/Senpasi/StreamerConsole/releases).
2. Скачай последний релиз мода с
   [releases этого репозитория](https://github.com/Senpasi/legend_of_keepers_streamer_console_mod/releases).
3. **Просто распакуй содержимое архива в папку игры** (туда, где лежит
   `LegendOfKeepers.exe`). Мод использует подмену нативной DLL и подхватывается
   механизмом подгрузки игры.
4. В Universal Streamer Console добавь профиль игры `Legend of Keepers` —
   json-файл лежащий рядом с релизом.
5. Запусти игру.

### Транспорт

Мод общается с консолью через **two-way Windows named pipes**
(реализация — `src/StreamerConsole/StreamerConsoleConnector.cpp`):

| Канал                                  | Назначение                    |
|----------------------------------------|-------------------------------|
| `\\.\pipe\game-event-pipe`             | входящие события (консоль → игра) |
| `\\.\pipe\game-event-pipe-response`    | ответы (игра → консоль)        |

Оба канала — `PIPE_ACCESS_DUPLEX` / `PIPE_TYPE_BYTE`, мод выступает сервером
(`CreateNamedPipeW`).

### Где логи
`%USERPROFILE%\AppData\LocalLow\Goblinz Studio\Legend of Keepers\Player.log`
(плюс собственный `Log::info` мода). При проблемах ищи строки, начинающиеся с
`add_monster:`.

---

## Сборка из исходников

Требования: Windows 10+, Visual Studio 2019+/MSVC, CMake 3.20+,
PowerShell для `build.ps1`.

```powershell
./build.ps1
```

Результат — `build/Release/version.dll` (x86; игра 32-битная).

### Структура
```
src/
├─ handlers.cpp              # регистрация и реализации команд (add_monster, ping)
├─ event.h                   # структура Event + хелперы getArg/Int/Bool
├─ event_parser.{h,cpp}      # парсер "name;key=val;key=val"
├─ event_dispatcher.{h,cpp}  # очередь событий, реестр хендлеров, Outcome
├─ il2cpp_api.{h,cpp}        # обёртка над il2cpp-экспортами (getImage, methodFromName, invoke…)
├─ pump.{h,cpp}              # MinHook-хук SaveManager.Update → pumpOnce() каждый кадр
├─ worker.{h,cpp}            # фоновый тред инициализации/стопа
├─ log.h                     # мини-логгер (Player.log)
├─ StreamerConsole/          # коннектор к консоли (named pipe / named pipe response)
└─ minhook/                  # vendored MinHook
```

### Как устроено исполнение
1. **DllMain → `Worker::spawn()`** стартует фоновый тред, который:
   - ждёт загрузки `global-metadata.dat` и резолва нужных `Il2CppImage*`;
   - инициализирует `EventDispatcher` и `Handlers::registerAll()`;
   - поднимает коннектор к консоли (`StreamerConsoleConnector`).
2. **`Pump::install()`** вешает MinHook-хук на managed `SaveManager.Update`
   (на x86 — `__cdecl`, т.к. il2cpp так компилирует managed-методы). Каждый
   кадр хук дергает `EventDispatcher::pumpOnce()`.
3. `pumpOnce()` выгребает одно событие из очереди коннектора, ищет хендлер
   по имени, вызывает. Возврат `Outcome::Retry` оставляет событие в очереди
   на следующий кадр (например, если `currentSave` ещё `null`).
4. Хендлеры работают над managed-объектами через `Il2Cpp::invoke` /
   `fieldAddrRaw` — см. константы `OFF_*` в `src/handlers.cpp`.
   Смещения взяты из **Il2CppInspector dump** Assembly-CSharp и перечислены
   в `ConsoleMod_offsets.txt`.

---

## Конфигурация

Мод не требует своего конфиг-файла — все настройки делаются на стороне
Universal Streamer Console (профиль игры). Смещения
полей захардкожены в `src/handlers.cpp`; при обновлении игры пересними
dump и обнови константы `OFF_*` / `ConsoleMod_offsets.txt`.

### Полезные скрипты
| Файл                    | Что делает                                                                                                  |
|-------------------------|-------------------------------------------------------------------------------------------------------------|
| `build.ps1`             | CMake configure + build Release.                                                                            |
| `check_exports.ps1`     | Проверка, что экспорты из `version.def` реально видны в собранной DLL (`dumpbin /exports`).                |
| `dump_offset.ps1`       | Помощник по снятию/обновлению смещений полей из Il2CppInspector dump.                                       |
| `ConsoleMod_offsets.txt`| Актуальные смещения полей и сигнатуры методов (документация для `handlers.cpp`).                           |

---

## Известные ограничения

- **x86 (32-bit) только.** Игра на момент поддержки — IL2CPP x86; конвенции
  вызова managed-методов (`__cdecl`, `this` как первый параметр) зашиты
  в хуке. Порт на x64 потребует правки `pump.cpp` и части `il2cpp_api`.
- **Только Boehm-GC managed-путь.** Методы вроде `get_monsterList()`
  и `get_Item()` работают, но `getRandomMonster()` детерминированно падает
  в `FindAll(Predicate)` → `Monster.GetWip`, поэтому выбор монстра собран
  вручную на C++-стороне.
- **`add_monster` переименовывает только последнюю добавленную карточку**
  в том списке, который реально вырос (инвентарь или гарнизон) — чтобы
  корректно работать и с `fromStartingDeck=1`.
- **`name` в UTF-8.** `Il2Cpp::newString` принимает UTF-8; парсер событий
  **не поддерживает экранирование** `;` и `=` внутри значений аргументов —
  следи за этим на стороне консоли.
- **Ответов в консоль пока нет**, только лог (канал для ответа уже создан).

---

## Лицензия
MIT. См. [LICENSE](LICENSE).

MinHook (vendored) — его собственная лицензия, см. `src/minhook/LICENSE.txt`.

---

## Ссылки
- [Universal Streamer Console](https://github.com/Senpasi/StreamerConsole)
- [Релизы этого мода](https://github.com/Senpasi/legend_of_keepers_streamer_console_mod/releases)
- [Il2CppInspector](https://github.com/djkaty/Il2CppInspector) — dump для offsets
- [MinHook](https://github.com/TsudaKageyu/minhook)
- [Legend of Keepers: Career of a Dungeon Master](https://store.steampowered.com/app/1348740/) — Goblinz Studio
- [Youtube video](https://youtu.be/5Hp7JEkiDGA)