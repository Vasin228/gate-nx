<p align="center"><img src="docs/assets/gate-nx-banner.jpg" alt="GATE NX" width="100%"></p>

# GATE NX

[Русский](#русский) · [English](#english) · [Статус / Status](docs/STATUS.md) · [Проверка / Build](docs/BUILD.md) · [Планы / Roadmap](docs/ROADMAP.md)

## Русский

**GATE NX** — неофициальная реконструкция *Abiotic Factor* на **Unreal Engine 5.4.4**, сначала для ПК. Основной проект в этом репозитории теперь [`GateNXUE.uproject`](GateNXUE.uproject). Это собственная реализация механик, а не оригинальные исходники игры, не статическая рекомпиляция и не прежний самостоятельный рендерер.

В исходниках есть логика обучения **V_Intro**, а для **Office1** — выбор карьеры, инвентарь, верстак, подключение питания, потребности и сохранение/продолжение. При отсутствии привязок к реальной сцене код не подменяет её тестовой картой. Самих уровней, текстур и реплик здесь нет.

**Что сейчас можно сделать:** из чистого клона проверить код без игровых файлов командой `python3 -B tests/public_suite.py` на Linux с Python 3.10+ и компилятором C++20. Эта команда не запускает Unreal. Готового билда для ПК или Switch, подтверждённого запуска в редакторе и замеров FPS для этой ветки пока нет. [Как собрать с UE 5.4.4 →](docs/BUILD.md)

[Прежняя версия на собственном C++-рантайме и её скриншоты](https://github.com/Vasin228/gate-nx/tree/cecf3f2227f27e576bd94c58bb70db0e6d1190b0) остаются доступны по ссылке на исторический снимок. Они не показывают текущий UE-проект.

## English

**GATE NX** is an unofficial, PC-first *Abiotic Factor* reconstruction targeting **Unreal Engine 5.4.4**. Start at [`GateNXUE.uproject`](GateNXUE.uproject). This is project-authored gameplay code, not the original game's source, a static recompilation, or the older standalone renderer.

The source covers the **V_Intro** training sequence and **Office1** systems: career selection, inventory, workbench and power cable, vitals, and save/continue. Local scene bindings and lawfully obtained inputs are separate. Missing bindings are rejected, not replaced by a pretend game level.

**Try it:** run `python3 -B tests/public_suite.py` from the repository root on Linux with Python 3.10+ and a C++20 compiler. This verifies portable code, not Unreal itself. There is no verified playable build, editor run, Switch release, or FPS result for this branch. See [build instructions](docs/BUILD.md) and [verification scope](docs/STATUS.md).

The [prior native runtime and its screenshots](https://github.com/Vasin228/gate-nx/tree/cecf3f2227f27e576bd94c58bb70db0e6d1190b0) are historical. The repository and project keep the name **GATE NX**; `GateNXUE` is the Unreal project's internal identifier.

*Unofficial and not affiliated with the game’s developers, its publisher, Epic Games, or Nintendo. No game assets, original game binaries, or licensed engine/console SDK are distributed here.*
