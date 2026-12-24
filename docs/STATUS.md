# Статус порта / Port status

**Цель / Target:** Nintendo Switch (Horizon OS). UE 5.4.4 — текущая основа проекта; тесты на ПК относятся только к разработке порта. Switch is the release target, and host tests do not establish console compatibility.

| Система / Area | Что есть в исходниках / Source scope |
| --- | --- |
| UE project | Game + Editor targets, primary `GateNXUE` module, four runtime plugins. The descriptor uses UE family `5.4`; native acceptance requires **5.4.4**. |
| V_Intro | Character/controller, inputs, progression and dialogue-page gating, and hooks for collision, interactions, and returning to the menu. The public checkout contains neither the map nor dialogue text. |
| Office1 career | Two wired career choices, four selectable needs traits and a disabled melee-dependent row. Choosing a career does not create a world until scene checks succeed. |
| Inventory/workbench | Backpack capacity, material accounting, cancellation, crafting, local source checks, placement, cable and power states. No globally unlocked crafting or assumed sockets. |
| Save/continue and vitals | Two-slot validation, profile/world flags, inventory, clock, food, water and health. Public tests use synthetic positions and temporary save files, not user saves. |

**Проверено в публичной копии.** Тесты исходников и переносимого C++20-кода без файлов игры: рюкзак, крафт, потребности, холодное чтение слота, выбранная карьера, защита от битых записей, отказ без локальных привязок. Прогон публичной копии: 23 теста обвязки, 125 528 проверок инвентаря, 5 690 верстака, 4 794 потребностей/сохранения и 362 совмещённые проверки публичного профиля. Эти числа относятся к тестовым утверждениям на подготовленных входах, не к числу игровых сцен. Это не прохождение уровня.

**Switch status:** no verified console build, on-device launch, or FPS measurement yet. Switch-specific packaging, rendering, memory behaviour and controller adaptation remain to be validated. On the development host, UHT/UBT compilation, editor import, PIE and continuous real-level gameplay have not yet been verified either. A green host suite is not a game build.

**Почему в клоне нет карты.** Публичная копия не включает исходные ресурсы игры, привязки координат/компонентов, реплики, экспорт каталога, личные сохранения и собранные бинарники. Для интеграции необходимы свои легально доступные материалы; сборка модулей сама по себе уровень не создаёт.

The former standalone implementation is preserved at [`legacy-native-runtime`](https://github.com/Vasin228/gate-nx/tree/legacy-native-runtime) ([immutable migration baseline](https://github.com/Vasin228/gate-nx/commit/cecf3f2227f27e576bd94c58bb70db0e6d1190b0)). Its gallery, test claims and old milestones are not evidence about the Unreal branch.
