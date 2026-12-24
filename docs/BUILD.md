# Сборка и проверка порта / Port build and verification

**Целевая платформа / Target platform:** Nintendo Switch (Horizon OS). Linux и Win64 — среды разработки и проверок, приведённые ниже команды не собирают Switch-релиз. A working console build pipeline and on-device launch are not yet verified.

## Без движка / Without Unreal

On a native Linux machine, install nothing through this project. You need Python 3.10+ and a working C++20 toolchain on your own build machine (`c++`, or set `CXX`). From the repository root:

```sh
python3 -B tests/public_suite.py
python3 -B tests/public_suite.py --ubsan
```

Первая команда читает описание проекта и собирает четыре маленькие тестовые программы во временном каталоге. Вторая использует UBSan; она требует компилятора с этой возможностью. Обе запускаются без файлов игры и без Unreal Editor. Для одного только структурного отчёта: `python3 -B tools/ue54_accept.py`. Поле `native_ue_executed: false` здесь ожидаемо.

## Native Ubuntu / Linux with an existing Unreal Engine 5.4.4

Use a separately provisioned native Linux build host and its licensed, complete engine installation. Replace both example paths below with paths on that host. First verify the engine identity without building. Then choose a **new output directory outside both the repository and engine**, under an existing writable parent:

```sh
python3 -B tools/ue54_accept.py --engine /opt/UnrealEngine-5.4.4
python3 -B tools/ue54_accept.py --engine /opt/UnrealEngine-5.4.4 --run --output /work/gate-nx-check-01
```

The runner validates `Engine/Build/Build.version`, stages only allowed public source, invokes UBT for `GateNXUEEditor Linux Development` and `GateNXUE Linux Development`, then starts headless engine automation with sound and rendering disabled. It requires fresh matching target receipts and a complete named automation report. A missing engine, missing report or wrong engine version is a rejection, not a pass. Output artifacts/logs stay in the new output directory. It does not stage local content or private profile fragments.

## Win64: среда разработки / Development host

На отдельно подготовленной машине с **UE 5.4.4** и подходящим C++-тулчейном откройте `GateNXUE.uproject` либо используйте пример ниже в PowerShell. Переменная `UE54_ROOT` должна указывать на уже установленный движок 5.4.4. Не запускайте на машине, для которой политика хранения не допускает системные кеши редактора/SDK. Скрипт Linux не устанавливает движок и не предназначен для Windows или WSL.

```powershell
$project = (Resolve-Path .\GateNXUE.uproject).Path
$build = Join-Path $env:UE54_ROOT 'Engine\Build\BatchFiles\Build.bat'
& $build GateNXUEEditor Win64 Development "-Project=$project" -WaitMutex
if ($LASTEXITCODE -ne 0) { throw 'Editor target failed' }
& $build GateNXUE Win64 Development "-Project=$project" -WaitMutex
if ($LASTEXITCODE -ne 0) { throw 'Game target failed' }
```

These are instructions for an actual engine host, not a claim that Win64 targets have already compiled. The checkout has no packaged level. To test real traversal you must privately import and validate legally obtained scene resources, provide matching local binding profiles, then open the corresponding level and run PIE. Do not upload that material or personal saves here. The generic `tools/check_scene.py` can inventory a local self-contained GLB; it does not import it, prove identity, or make it redistributable.
