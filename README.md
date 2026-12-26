<p align="center">
  <img src="docs/assets/gate-nx-banner.jpg" alt="GATE-nx" width="100%">
</p>

# GATE-nx

[Русский](#русский) · [English](#english) · [Platform build guide](platform/BUILD.md) · [CI checks](https://github.com/Vasin228/gate-nx/actions/workflows/platform-ci.yml) · [P1](P1.md) · [P2](P2.md)

## Русский

GATE-nx — исследовательский проект неофициального нативного порта Abiotic Factor на Nintendo Switch.

Цель проекта — нативный ARM64-код, платформенный слой libnx и графика deko3d. Это не готовая игра и не эмулятор.

### Публичные модули

- [Ввод](platform/input/) — собственный адаптер контроллера через libnx.
- [Аудио](platform/audio/) — собственный адаптер PCM-вывода через libnx.
- [Хранилище](platform/save/) — собственный двухслотовый адаптер сохранения данных через libnx.
- [Жизненный цикл приложения](platform/app/) — координация ввода, звука и опционального хранилища.
- [Телеметрия](platform/perf/) — измерение длительности этапов и опциональные показатели памяти самого приложения.
- [Файловый ввод](platform/parts/) — собственный провайдер чтения составных файлов без записи.
- [Снимок тестового файла](platform/fixture_snapshot/) — отдельное хостовое чтение одного собственного сгенерированного файла с точной проверкой размера, EOF и байтов. Результат публикуется только после успешного локального `fclose`; это не подтверждение удалённого закрытия. ARM64/NRO и запуск на консоли не проверены.
- [Бюджет ресурсов](platform/budget/) — логическое планирование размера текстур и буферов.
- [Журнал тестов](platform/diag_journal/) — ограниченная история событий и сводный отчёт.
- [Диспетчер потоков](platform/dispatch/) — синхронизация запросов между рабочим потоком и владельцем данных.
- [Сессионное чтение](platform/session_reader/) — ограниченные логические займы для чтения неизменяемого ресурса. Локальное завершение не подтверждает физическое или удалённое закрытие. Проверено на хосте и слинковано под ARM64; этот модуль не запускался на консоли.
- [Заимствованный FsFile](platform/sr_file/) — адаптер чтения уже открытого неизменяемого файла владельца. Слинкованы только публичные libnx `fsFileRead` и `fsFileGetSize`; без открытия, закрытия, монтирования или запуска этого модуля на консоли.
- [Координатор запуска](platform/boot/) — типизированный запуск собственных этапов приложения и обратный откат подтверждённых обязательств. Завершение только локальное; синтетические проверки на хосте и ARM64-линковка, без запуска оригинального движка.
- [Интеграционный тест чтения и диспетчера](platform/dispatch/qa_parts_dispatch.c) — проверка составного чтения и очереди запросов на синтетических данных, без реальных файлов или игры.
- [Сводный тест](platform/smoke/) — интеграционная проверка собственных платформенных модулей на синтетических данных.
- [Объединённая проверка](platform/combined/) — опциональный запуск двух синтетических интеграционных тестов в одном процессе.
- [Диагностика треугольника deko3d](diagnostics/triangle/) — отдельный собственный homebrew с обычным графическим путём и штатным завершением; собран под ARM64/NRO; видимый цветной треугольник на Switch подтверждён скриншотом владельца проекта. Штатный выход и FPS не подтверждены. Не игра и не подтверждение строгого P5.
- [Диагностика индексированной 3D-графики deko3d](diagnostics/surface/) — отдельный собственный homebrew с индексной геометрией, реальной depth attachment, генерацией и загрузкой своей текстуры, семплером и матричным преобразованием. ARM64/NRO собран против пиннутого `deko3d 373bfd43`; перекрывающиеся 3D-панели с тестом глубины, чёткая 64×64 текстура, 60 Hz и чистый возврат в `hbmenu` без новых краш-репортов подтверждены на Switch (FW `23.6.0`). Не игра и не подтверждение строгого P5.
- [Переиспользуемый графический C ABI](platform/renderer/) — собственный ограниченный модуль deko3d: неизменяемая индексная геометрия, текстура, глубина, отправка кадра и наблюдаемое завершение. Проверен хостовый контракт, выполнена ARM64-линковка и подтверждён реальный вывод/выход через `platform/app_renderer` на Switch. Не игра и не подтверждение строгого P5.
- [Интеграция приложения и рендера](platform/app_renderer/) — собственный координатор жизненного цикла (`gx_app`, `gx_input_nx`, `gx_audio_nx`, `libgx_renderer.a`): завершение уже начатого кадра, затем штатное завершение рендера и приложения. Хостовые тесты, ARM64-линковка и тестовый `.nro` (`--package-nro`) собраны против официальных libnx и пиннутого `deko3d 373bfd43`. На Switch подтверждены перекрывающиеся текстурированные 3D-треугольники (60 Hz) и чистый авто-выход в `hbmenu` после 180 кадров без новых краш-репортов. Не игра, не подтверждение строгого P5 и не восстановление при GPU-сбое.
- [Статический лифтер AMD64 → LLVM IR → AArch64](tools/lifter/) — обобщённый лифтер целых `.pdata`-функций (стек, ветвления, флаги, глобалы, прямые вызовы и IAT-шлюзы; без игрового кода или смещений). Проверен сквозным запуском синтетических тестов через `opt` + `clang -O2` и офлайн-компиляцией под `aarch64-none-elf`.
- [Win32-прослойка старта](platform/win32_compat/) — реальные реализации `GetSystemTimeAsFileTime`, `GetCurrentThreadId`, `GetCurrentProcessId`, `QueryPerformanceCounter`/`Frequency` и `Sleep` поверх `libnx` (Switch) и POSIX (хост), без заглушек. Проверена на хосте (normal + ASan/UBSan) и слинкована под ARM64.
- [Сборка и тестирование](platform/BUILD.md) — команды для хостовых тестов и нативной линковки.

Платформенные модули проверены на искусственных данных; нативная сборка выполнена для тех модулей, где это отдельно указано. Снимок тестового файла проверен только на хосте. Отдельный диагностический NRO с объединёнными синтетическими проверками прошёл запуск на Nintendo Switch (`COMBINED PASS`, результат подтверждён владельцем проекта). Реальные игровые файлы, нативные устройства ввода/вывода, запуск игры, совместимость сохранений и FPS пока не подтверждены.

Исходные материалы проекта: [P1](P1.md), [P2](P2.md).

## English

GATE-nx is an experimental, unofficial native Nintendo Switch port project for Abiotic Factor.

The project targets native ARM64 code, a libnx platform layer, and deko3d graphics. It is not a playable release or an emulator.

### Public modules

- [Input](platform/input/) — project-authored libnx controller adapter.
- [Audio](platform/audio/) — project-authored libnx PCM output adapter.
- [Storage](platform/save/) — project-authored two-slot data storage adapter using libnx.
- [Application lifecycle](platform/app/) — coordination of input, audio and optional owned storage.
- [Telemetry](platform/perf/) — optional elapsed-span telemetry and self-memory counters.
- [Read-only file input](platform/parts/) — project-authored provider for reading multipart files.
- [Generated file snapshot](platform/fixture_snapshot/) — separate host-tested read of one project-generated file with exact length, EOF and byte validation. Output is published only after local `fclose` succeeds; remote release is not confirmed. ARM64/NRO and console execution are unverified.
- [Resource budget](platform/budget/) — logical size planning for textures and buffers.
- [Test journal](platform/diag_journal/) — bounded event history and summary reporting.
- [Thread dispatcher](platform/dispatch/) — bounded requests between a worker and data owner.
- [Session reader](platform/session_reader/) — bounded logical read-only loans over a caller-owned immutable resource. Local retirement does not confirm physical or remote release. Host-tested and ARM64-linked; this module has not run on the console.
- [Borrowed read-only FsFile](platform/sr_file/) — adapter for a caller-held, already-open immutable file. Links public libnx `fsFileRead` and `fsFileGetSize` only; no open, close, mount or console run of this module.
- [Boot transaction coordinator](platform/boot/) — typed project-owned startup stages and reverse rollback of confirmed obligations. Local-only retirement; synthetic host tests and ARM64 link-only, no original engine boot.
- [Parts and dispatcher integration test](platform/dispatch/qa_parts_dispatch.c) — multipart reads and queued requests tested with synthetic data, without real files or game assets.
- [Consolidated smoke test](platform/smoke/) — integration checks of project-authored platform modules with synthetic data.
- [Combined integration check](platform/combined/) — optional single-process run of both synthetic integration tests.
- [deko3d triangle diagnostic](diagnostics/triangle/) — separate project-authored homebrew with a conventional graphics and normal-exit path; ARM64/NRO built; the visible colored triangle on Switch was confirmed by a screenshot from the project owner. Normal exit and FPS remain unverified. Not the game or proof of strict P5 readiness.
- [deko3d indexed 3D diagnostic](diagnostics/surface/) — separate project-authored homebrew with indexed geometry, a depth attachment, generated texture upload, sampler and matrix transform. ARM64/NRO built against pinned `deko3d 373bfd43`; overlapping 3D panels with depth occlusion, crisp 64×64 checker texture, 60 Hz display and clean return to `hbmenu` with no new crash reports confirmed on Switch (FW `23.6.0`). Not the game or proof of strict P5 readiness.
- [Reusable graphics C ABI](platform/renderer/) — bounded project-authored deko3d component for immutable indexed geometry, texture, depth, frame submission and observed retirement. Host contract tested, ARM64-linked, and exercised on Switch via `platform/app_renderer`. Not the game or proof of strict P5 readiness.
- [Application and renderer integration](platform/app_renderer/) — project-authored lifecycle coordinator (`gx_app`, `gx_input_nx`, `gx_audio_nx`, `libgx_renderer.a`): finish an acquired frame, then retire the renderer and app on the normal path. Host tests, ARM64 link and diagnostic `.nro` (`--package-nro`) verified against official libnx and pinned `deko3d 373bfd43`. Switch hardware confirmed overlapping textured 3D triangles (60 Hz) and clean auto-exit back to `hbmenu` after 180 frames with no new crash reports. Not the game, proof of strict P5 readiness, or GPU fault recovery.
- [Generic AMD64 → LLVM IR → AArch64 lifter](tools/lifter/) — whole-function `.pdata` static lifter (stack frames, branches, flags, globals, direct calls, and Win64 IAT thunks; zero game code or offsets). End-to-end verified on synthetic tests via `opt` + `clang -O2` and offline `aarch64-none-elf` compilation.
- [Win32 startup runtime layer](platform/win32_compat/) — real, zero-stub implementations of `GetSystemTimeAsFileTime`, `GetCurrentThreadId`, `GetCurrentProcessId`, `QueryPerformanceCounter`/`Frequency`, and `Sleep` on `libnx` (Switch) and POSIX (host). Host-tested (normal + ASan/UBSan) and ARM64-linked.
- [Build and test](platform/BUILD.md) — host test and native link instructions.

The platform modules have been tested with synthetic inputs; native builds were performed for modules where separately noted. The generated file snapshot is host-tested only. A separate diagnostic NRO containing the combined synthetic checks passed on a physical Switch (`COMBINED PASS`, reported by the project owner). Real game files, native I/O behavior, game boot, save compatibility and FPS remain unverified.

Project documentation: [P1](P1.md), [P2](P2.md).

Only project-authored source, tests and documentation are distributed. No original game files, assets or SDK binaries are included. Users must supply their own lawfully obtained game files locally.

Unofficial and not affiliated with the game’s developers, its publisher, Nintendo or Epic Games.
