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
| [P2 — статическая ARM64-компиляция](P2.md) | В работе. 130 уникальных функций из оригинального EXE (13 игровых и 117 из других модулей) статически переведены в ARM64 и проверены на Switch на контролируемых тестовых данных. Нативное хранилище 564 областей глобальных данных прошло проверку. Отдельно 10 466 машинных диапазонов игрового кода статически скомпилированы; 225 из них прошли проверку состояния на Switch. Это не готовые вызываемые функции. Полный P2 не закрыт. |
| P3 — платформенный слой | Частично: нативный таймер активной сессии и ограниченный data-only allocator прошли тесты на Switch. Полная совместимость пока не доказана. |
| P4–P5 — запуск оригинального движка и графика | Не проверены. |
| P6–P8 — функциональность, стабильность, производительность | Предстоит. |

Подробнее: [подтверждённые аппаратные проверки и границы результата](P2.md#development-status--2026-12-24). В `tools/` находится опубликованный базовый инструментарий; последующие исследовательские прототипы ещё не включены в этот публичный коммит. Игровой билд, оригинальное меню и FPS пока не подтверждены. Игровые файлы, PDB, производные отчёты и сгенерированные объекты остаются у владельца игры локально; этот репозиторий не содержит игрового кода или ресурсов.

## English

**GATE-nx is an unofficial native Nintendo Switch (Horizon OS) port of Abiotic Factor.**

The project targets offline static AMD64-to-AArch64 recompilation of the original game, a libnx platform layer and native deko3d rendering. It aims to retain original gameplay and content, not emulate or recreate the game. Stable 30 FPS is the performance goal, not a measured achievement.

- [P1](P1.md): repeatable PE/PDB indexing and candidate discovery; 57/57 landmark checks, 22/22 tests.
- [P2](P2.md): in progress. 130 distinct functions derived from the original executable (13 game-module functions and 117 from other modules) have been statically translated to ARM64 and tested on physical Switch hardware with controlled inputs. A native sparse store of 564 global data regions passed its checks. Separately, 10,466 game-code machine ranges were compiled offline; 225 passed controlled state/exit tests on Switch. These ranges are not complete callable game functions. The full P2 gate, including clean original Win64 execution equivalence, remains open.
- P3: native active-session timing and restricted data-only allocation tests passed on Switch; full platform compatibility is not established.
- Further work: real call graph and control-flow coverage, async storage services, the original engine boot, rendering, gameplay parity and on-device performance. No playable game build, original interactive menu or measured FPS has been established.

The public source tree contains the initial tool baseline; later research prototypes are not yet included in this public commit. See the [dated development status](P2.md#development-status--2026-12-24).

Only project-authored tools, tests and documentation are distributed. Users must supply their own lawfully obtained matching game files locally. No game executable, original game code or assets, generated objects, or proprietary SDK components are included.

Unofficial and not affiliated with the game’s developers, its publisher, Nintendo or Epic Games.
