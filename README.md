<p align="center">
  <img src="docs/assets/gate-nx-banner.jpg" alt="GATE-nx: неофициальный порт Abiotic Factor для Nintendo Switch" width="100%">
</p>

# GATE-nx

[Русский](#русский) · [English](#english) · [P1 — af-index](P1.md) · [P2 — ARM64](P2.md)

## Русский

**GATE-nx — неофициальный нативный порт Abiotic Factor на Nintendo Switch (Horizon OS).**

Цель: сохранить оригинальный игровой код, мир, механики и контент с помощью автономной статической перекомпиляции AMD64 → ARM64, платформенного слоя libnx и нативного рендерера deko3d. Не эмулятор и не воссоздание игры. Целевой показатель — стабильные 30 FPS на Switch; пока не измерен.

### Статус разработки

| Этап | Результат |
| --- | --- |
| [P1 — индекс оригинального EXE/PDB](P1.md) | Два идентичных локальных прогона, 57/57 контрольных символов и 22/22 теста. |
| [P2 — статическая ARM64-компиляция](P2.md) | В работе. 146 уникальных функций из оригинального EXE (13 игровых, 131 из других модулей и 2 смешанных ICF-идентичности) статически переведены в ARM64 и проверены на Switch на контролируемых тестовых данных. Нативное хранилище 564 областей глобальных данных прошло проверку. Отдельно 10 466 машинных диапазонов игрового кода статически скомпилированы; 225 из них прошли проверку состояния на Switch. Дополнительно 955 диапазонов mapped-memory статически скомпилированы (40/40 выборочных проверок на Switch — PASS), 326 кластеров связаны в ARM64 ELF, выборка 24/24 прошла аппаратную проверку. V10 добавил 2 792 игровых и 799 диапазонов, связанных с путём запуска, статически скомпилированных на ПК; эти новые диапазоны ещё не проверены на Switch. Текущий строгий набор содержит 15 078 исходных внутренних диапазонов. Дополнительные 729 кластеров связаны и оптимизированы offline; аппаратные результаты для них ещё не получены. Это не готовые вызываемые функции и не запуск игры. Полный P2 не закрыт. |
| P3 — платформенный слой | Частично: нативный таймер, ограниченный data-only allocator, SRW EndRead и синхронное/асинхронное чтение, ReOpenFile, ограниченные события и цепочка Seek/Read/Tell/Size/ShrinkBuffers прошли тесты на Switch. Двухбуферный асинхронный загрузчик, ограниченные native capability, IoStore TOC/direct lookup и Archive/PackageReader прошли отдельные аппаратные проверки на контролируемых данных. Полная совместимость пока не доказана. |
| P4–P5 — запуск оригинального движка и графика | Найден статический маршрут от оригинальной точки входа до EngineLoop; CRT-зависимости не связаны, движок не запущен. |
| P6–P8 — функциональность, стабильность, производительность | Предстоит. |

Подробнее: [подтверждённые аппаратные проверки и границы результата](P2.md#development-status--2026-12-24). В `tools/` находится опубликованный базовый инструментарий; последующие исследовательские прототипы ещё не включены в этот публичный коммит. Игровой билд, оригинальное меню и FPS пока не подтверждены. Игровые файлы, PDB, производные отчёты и сгенерированные объекты остаются у владельца игры локально; этот репозиторий не содержит игрового кода или ресурсов.

## English

**GATE-nx is an unofficial native Nintendo Switch (Horizon OS) port of Abiotic Factor.**

The project targets offline static AMD64-to-AArch64 recompilation of the original game, a libnx platform layer and native deko3d rendering. It aims to retain original gameplay and content, not emulate or recreate the game. Stable 30 FPS is the performance goal, not a measured achievement.

- [P1](P1.md): repeatable PE/PDB indexing and candidate discovery; 57/57 landmark checks, 22/22 tests.
- [P2](P2.md): in progress. 146 distinct functions derived from the original executable (13 game-module, 131 other-module and 2 mixed ICF source identities) have been statically translated to ARM64 and tested on physical Switch hardware with controlled inputs. A native sparse store of 564 global data regions passed its checks. Separately, 10,466 game-code machine ranges were compiled offline; 225 passed controlled state/exit tests on Switch. Additionally, 955 mapped-memory ranges were compiled offline (40/40 representative ranges passed on Switch) and 326 clusters were statically linked in an ARM64 ELF (24/24 connected clusters passed on Switch). V10 additionally compiled 2,792 game-only and 799 startup-associated ranges offline; these newer ranges have not been tested on Switch. The current stricter source proof covers 15,078 distinct internal ranges. A further 729 clusters have been statically linked and fused offline; they have not been hardware-tested. These ranges and clusters are not complete callable game functions. The full P2 gate, including clean original Win64 execution equivalence, remains open.
- P3: native active-session timing, restricted data-only allocation, SRW EndRead and synchronous/asynchronous read, ReOpenFile, restricted event fixtures and a Seek/Read/Tell/Size/ShrinkBuffers chain passed on Switch; double-buffered async loading, limited native capabilities, IoStore TOC/direct lookup, and Archive/PackageReader diagnostics passed separate controlled hardware tests; full platform compatibility is not established.
- Further work: real call graph and control-flow coverage, complete loader and event/thread services, the original engine boot, rendering, gameplay parity and on-device performance. A static startup route from the original PE entry to EngineLoop has been identified, but CRT dependencies are unbound. No playable game build, original interactive menu or measured FPS has been established.

The public source tree contains the initial tool baseline; later research prototypes are not yet included in this public commit. See the [dated development status](P2.md#development-status--2026-12-24).

Only project-authored tools, tests and documentation are distributed. Users must supply their own lawfully obtained matching game files locally. No game executable, original game code or assets, generated objects, or proprietary SDK components are included.

Unofficial and not affiliated with the game’s developers, its publisher, Nintendo or Epic Games.
