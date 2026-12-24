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
| [P2 — статическая ARM64-компиляция](P2.md) | Первый объект AArch64 сгенерирован из одной оригинальной функции; 13/13 тестов, без запуска на консоли. |
| P3–P5 — платформа, память, хранилище, запуск движка, графика | Не проверены. |
| P6–P8 — функциональность, стабильность, производительность | Предстоит. |

Исходники инструментов находятся в `tools/`, инструкции и ограничения — в документах P1 и P2. Игровые файлы, PDB, производные отчёты и сгенерированные объекты остаются у владельца игры локально; этот репозиторий не содержит игрового кода или ресурсов.

## English

**GATE-nx is an unofficial native Nintendo Switch (Horizon OS) port of Abiotic Factor.**

The project targets offline static AMD64-to-AArch64 recompilation of the original game, a libnx platform layer and native deko3d rendering. It aims to retain original gameplay and content, not emulate or recreate the game. Stable 30 FPS is the performance goal, not a measured achievement.

- [P1](P1.md): repeatable PE/PDB indexing and candidate discovery; 57/57 landmark checks, 22/22 tests.
- [P2](P2.md): the first original function was statically compiled to an AArch64 object, with 13/13 tool tests. Runtime equivalence, an NRO and Switch execution are not yet established.
- Further work: native ABI and platform services, storage and memory, the original engine boot, rendering, gameplay parity and on-device performance.

Only project-authored tools, tests and documentation are distributed. Users must supply their own lawfully obtained matching game files locally. No game executable, original game code or assets, generated objects, or proprietary SDK components are included.

Unofficial and not affiliated with the game’s developers, its publisher, Nintendo or Epic Games.
