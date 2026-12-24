# Планы / Roadmap

1. **Собрать код в Unreal / Build in Unreal.** Verify both native targets and run the matching engine automation on UE 5.4.4. Record receipts and exact failures; portable unit tests do not satisfy this gate.
2. **Проверить существующие сцены на ПК / Validate existing scenes on PC.** Import privately supplied V_Intro and Office1 data, check component identity, floor/contact, collisions, and movement against those scenes. Exercise the prologue in PIE with ordinary input, including a real return to the menu; no new map is planned.
3. **Пройти Office1 на ПК / Exercise Office1 end to end.** Choose a career, start in Office1, collect supplies, place and power the bench, craft/equip the backpack, save, exit and resume. Verify that inventory, vitals, world rules and interaction states survive. Publish only original, authorized evidence from the **UE** build.
4. **Только потом Switch / Switch comes later.** After a repeatable PC run, evaluate rendering, memory and supported platform tooling. Neither an NRO nor target frame rate is promised.
