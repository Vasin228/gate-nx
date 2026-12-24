#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>





namespace gatenx::office_wire::prog {

constexpr uint32_t MaxFlags = 320;
constexpr uint32_t FlagWords = MaxFlags / 64;
constexpr uint32_t MaxEvents = 128;
constexpr uint32_t EventWords = MaxEvents / 64;
constexpr uint32_t MaxQuests = 128;

enum MapId : uint32_t {
    Map_None = 0,
    Map_Facility_Office1 = 1,
};



constexpr uint32_t ContentVersion = 2;


enum FlagId : uint16_t {
    Flag_None = 0,
    Flag_CafeteriaQuestStarted = 1,
    Flag_CafeteriaUnlocked = 2,
    Flag_TalkedToWarren = 3,
    Flag_ForkliftFound = 4,
    Flag_InformationFound = 5,
    Flag_MapRevealManufacturing = 6,
};


enum QuestId : uint16_t {
    Quest_None = 0,
    Quest_CafeteriaDoor = 1,
    Quest_FindOfficer = 2,
    Quest_EvacuateOffices = 3,
    Quest_OfficePowerCell = 4,
};


enum EventId : uint16_t {
    Evt_None = 0,

    Evt_CafeteriaApproach = 1,

    Evt_CafeteriaUnlock = 2,

    Evt_TalkJager = 3,

    Evt_TalkWarren = 4,
};

enum QuestStatus : uint8_t {
    Unavailable = 0,
    Active = 1,
    Completed = 2,
};

enum class EventResult : uint8_t {
    Fired = 0,
    Invalid = 1,
    AlreadyConsumed = 2,
    MissingPrerequisite = 3,
    WrongMap = 4,
};

enum class Provenance : uint8_t {
    CookedData = 0,
    PrototypeProxy = 1,
};

struct FlagDef {
    FlagId id;
    const char* key;
};

struct QuestDef {
    QuestId id;
    const char* key;
    const char* title;
    const char* detail;
    FlagId startFlag;
    FlagId completionFlag;
    FlagId extraRequiredFlag;
    QuestId requiredQuest;
    uint16_t priority;
};

struct EventDef {
    EventId id;
    const char* key;
    MapId map;
    FlagId requiredFlag;
    QuestId requiredQuestActive;
    FlagId setFlag;
    FlagId extraSetFlag;
    bool oneShot;
    bool hasZone;
    float minX, maxX, minY, maxY, minZ, maxZ;
    bool requireGrounded;
    Provenance provenance;
};


constexpr FlagDef kFlags[] = {
    {Flag_CafeteriaQuestStarted, "OfficeStep1"},
    {Flag_CafeteriaUnlocked, "OfficeStep2"},
    {Flag_TalkedToWarren, "OfficeStep3"},
    {Flag_ForkliftFound, "OfficeStep4"},
    {Flag_InformationFound, "OfficeStep5"},
    {Flag_MapRevealManufacturing, "OfficeStep6"},
};

constexpr QuestDef kQuests[] = {
    {
        Quest_CafeteriaDoor,
        "OfficeStep7",
        "OfficeStep8",
        "OfficeStep9",
        Flag_CafeteriaQuestStarted,
        Flag_CafeteriaUnlocked,
        Flag_None,
        Quest_None,
        10,
    },
    {
        Quest_FindOfficer,
        "OfficeStep10",
        "OfficeStep11",
        "OfficeStep12",
        Flag_CafeteriaUnlocked,
        Flag_TalkedToWarren,
        Flag_None,
        Quest_None,
        20,
    },
    {
        Quest_EvacuateOffices,
        "OfficeStep13",
        "OfficeStep14",
        "OfficeStep15",
        Flag_TalkedToWarren,
        Flag_ForkliftFound,
        Flag_None,
        Quest_None,
        30,
    },
    {
        Quest_OfficePowerCell,
        "OfficeStep16",
        "OfficeStep17",
        "OfficeStep18",
        Flag_ForkliftFound,
        Flag_InformationFound,
        Flag_None,
        Quest_None,
        40,
    },
};

constexpr EventDef kEvents[] = {

    {
        Evt_CafeteriaApproach,
        "OfficeStep19",
        Map_Facility_Office1,
        Flag_None,
        Quest_None,
        Flag_CafeteriaQuestStarted,
        Flag_None,
        true,
        false,
        0, 0, 0, 0, 0, 0,
        false,
        Provenance::PrototypeProxy,
    },


    {
        Evt_CafeteriaUnlock,
        "OfficeStep20",
        Map_Facility_Office1,
        Flag_CafeteriaQuestStarted,
        Quest_CafeteriaDoor,
        Flag_CafeteriaUnlocked,
        Flag_None,
        true,
        false,
        0, 0, 0, 0, 0, 0,
        false,
        Provenance::CookedData,
    },

    {
        Evt_TalkJager,
        "OfficeStep21",
        Map_Facility_Office1,
        Flag_None,
        Quest_None,
        Flag_CafeteriaQuestStarted,
        Flag_None,
        true,
        false,
        0, 0, 0, 0, 0, 0,
        false,
        Provenance::CookedData,
    },

    {
        Evt_TalkWarren,
        "OfficeStep22",
        Map_Facility_Office1,
        Flag_CafeteriaUnlocked,
        Quest_FindOfficer,
        Flag_TalkedToWarren,
        Flag_MapRevealManufacturing,
        true,
        false,
        0, 0, 0, 0, 0, 0,
        false,
        Provenance::CookedData,
    },
};

struct SaveState {
    uint64_t flags[FlagWords]{};
    uint64_t events[EventWords]{};
    uint8_t quests[MaxQuests]{};
};
static_assert(sizeof(SaveState) == 184);

struct State {
    uint32_t mapId = Map_Facility_Office1;
    uint32_t trackedQuest = Quest_None;
    SaveState data{};

    static constexpr size_t flagCount() { return sizeof(kFlags) / sizeof(kFlags[0]); }
    static constexpr size_t questCount() { return sizeof(kQuests) / sizeof(kQuests[0]); }
    static constexpr size_t eventCount() { return sizeof(kEvents) / sizeof(kEvents[0]); }

    static const FlagDef* findFlag(uint32_t id) {
        if (!id || id >= MaxFlags) return nullptr;
        for (const auto& f : kFlags) if (f.id == id) return &f;
        return nullptr;
    }
    static const QuestDef* findQuest(uint32_t id) {
        if (!id || id >= MaxQuests) return nullptr;
        for (const auto& q : kQuests) if (q.id == id) return &q;
        return nullptr;
    }
    static const EventDef* findEvent(uint32_t id) {
        if (!id || id >= MaxEvents) return nullptr;
        for (const auto& e : kEvents) if (e.id == id) return &e;
        return nullptr;
    }

    static bool validateDefs() {
        for (size_t i = 0; i < flagCount(); ++i) {
            const auto& f = kFlags[i];
            if (!f.id || f.id >= MaxFlags || !f.key || !f.key[0]) return false;
            for (size_t j = 0; j < i; ++j) if (kFlags[j].id == f.id) return false;
        }
        for (size_t i = 0; i < questCount(); ++i) {
            const auto& q = kQuests[i];
            if (!q.id || q.id >= MaxQuests || !q.key || !q.title || !q.detail) return false;
            if (q.startFlag && !findFlag(q.startFlag)) return false;
            if (q.completionFlag && !findFlag(q.completionFlag)) return false;
            if (q.extraRequiredFlag && !findFlag(q.extraRequiredFlag)) return false;
            if (q.requiredQuest && !findQuest(q.requiredQuest)) return false;
            for (size_t j = 0; j < i; ++j) if (kQuests[j].id == q.id) return false;
        }
        for (size_t i = 0; i < eventCount(); ++i) {
            const auto& e = kEvents[i];
            if (!e.id || e.id >= MaxEvents || !e.key || !e.map) return false;
            if (e.requiredFlag && !findFlag(e.requiredFlag)) return false;
            if (e.requiredQuestActive && !findQuest(e.requiredQuestActive)) return false;
            if (e.setFlag && !findFlag(e.setFlag)) return false;
            if (e.extraSetFlag && !findFlag(e.extraSetFlag)) return false;
            if (e.hasZone && !(e.minX <= e.maxX && e.minY <= e.maxY && e.minZ <= e.maxZ)) return false;
            for (size_t j = 0; j < i; ++j) if (kEvents[j].id == e.id) return false;
        }
        return true;
    }

    static bool testBit(const uint64_t* words, uint32_t id) {
        return (words[id / 64] & (uint64_t(1) << (id % 64))) != 0;
    }
    static void putBit(uint64_t* words, uint32_t id) {
        words[id / 64] |= uint64_t(1) << (id % 64);
    }

    void reset(uint32_t map = Map_Facility_Office1) {
        mapId = map;
        trackedQuest = Quest_None;
        data = SaveState{};
    }

    bool hasFlag(uint32_t id) const {
        return findFlag(id) && testBit(data.flags, id);
    }
    bool isEventConsumed(uint32_t id) const {
        return findEvent(id) && testBit(data.events, id);
    }
    QuestStatus questStatus(uint32_t id) const {
        return findQuest(id) ? QuestStatus(data.quests[id]) : Unavailable;
    }

    bool canActivate(const QuestDef& q) const {
        if (q.startFlag && !hasFlag(q.startFlag)) return false;
        if (q.extraRequiredFlag && !hasFlag(q.extraRequiredFlag)) return false;
        if (q.requiredQuest && questStatus(q.requiredQuest) != Completed) return false;
        return true;
    }



    uint32_t evaluate() {
        uint32_t changes = 0;
        for (size_t pass = 0; pass <= questCount() * 2; ++pass) {
            bool moved = false;
            for (const auto& q : kQuests) {
                auto& s = data.quests[q.id];
                if (s == Unavailable && canActivate(q)) {
                    s = Active;
                    ++changes;
                    moved = true;
                }
                if (s == Active && q.completionFlag && hasFlag(q.completionFlag)) {
                    s = Completed;
                    ++changes;
                    moved = true;
                }
            }
            if (!moved) break;
        }
        if (trackedQuest && questStatus(trackedQuest) != Active) trackedQuest = Quest_None;
        if (!trackedQuest) {
            const QuestDef* best = nullptr;
            for (const auto& q : kQuests) {
                if (data.quests[q.id] == Active && (!best || q.priority < best->priority)) best = &q;
            }
            if (best) trackedQuest = best->id;
        }
        return changes;
    }

    bool setFlag(uint32_t id) {
        if (!findFlag(id) || testBit(data.flags, id)) return false;
        putBit(data.flags, id);
        evaluate();
        return true;
    }

    EventResult triggerEvent(uint32_t id) {
        const auto* e = findEvent(id);
        if (!e) return EventResult::Invalid;
        if (e->map != mapId) return EventResult::WrongMap;
        if (e->oneShot && testBit(data.events, e->id)) return EventResult::AlreadyConsumed;
        if (e->requiredFlag && !hasFlag(e->requiredFlag)) return EventResult::MissingPrerequisite;
        if (e->requiredQuestActive && questStatus(e->requiredQuestActive) != Active) {
            return EventResult::MissingPrerequisite;
        }
        if (e->oneShot) putBit(data.events, e->id);
        if (e->setFlag) putBit(data.flags, e->setFlag);
        if (e->extraSetFlag) putBit(data.flags, e->extraSetFlag);
        evaluate();
        return EventResult::Fired;
    }


    EventId evaluateZones(double x, double y, double z, bool grounded) {
        for (const auto& e : kEvents) {
            if (!e.hasZone || e.map != mapId) continue;
            if (e.oneShot && testBit(data.events, e.id)) continue;
            if (e.requireGrounded && !grounded) continue;
            if (x < e.minX || x > e.maxX || y < e.minY || y > e.maxY || z < e.minZ || z > e.maxZ) continue;
            if (triggerEvent(e.id) == EventResult::Fired) return e.id;
        }
        return Evt_None;
    }

    const QuestDef* activeQuest() const {
        if (const auto* q = findQuest(trackedQuest)) {
            if (data.quests[q->id] == Active) return q;
        }
        const QuestDef* best = nullptr;
        for (const auto& q : kQuests) {
            if (data.quests[q.id] == Active && (!best || q.priority < best->priority)) best = &q;
        }
        return best;
    }

    uint32_t flagsSetCount() const {
        uint32_t n = 0;
        for (const auto& f : kFlags) if (testBit(data.flags, f.id)) ++n;
        return n;
    }
    uint32_t completedCount() const {
        uint32_t n = 0;
        for (const auto& q : kQuests) if (data.quests[q.id] == Completed) ++n;
        return n;
    }
    uint32_t activeCount() const {
        uint32_t n = 0;
        for (const auto& q : kQuests) if (data.quests[q.id] == Active) ++n;
        return n;
    }


    bool validateSave(const SaveState& s, uint32_t tracked, uint32_t map) const {
        if (map != Map_Facility_Office1) return false;
        uint64_t allowedFlags[FlagWords]{};
        for (const auto& f : kFlags) putBit(allowedFlags, f.id);
        for (uint32_t i = 0; i < FlagWords; ++i) {
            if (s.flags[i] & ~allowedFlags[i]) return false;
        }
        uint64_t allowedEvents[EventWords]{};
        for (const auto& e : kEvents) putBit(allowedEvents, e.id);
        for (uint32_t i = 0; i < EventWords; ++i) {
            if (s.events[i] & ~allowedEvents[i]) return false;
        }
        uint8_t isDefinedQuest[MaxQuests]{};
        for (const auto& q : kQuests) isDefinedQuest[q.id] = 1;
        for (uint32_t id = 0; id < MaxQuests; ++id) {
            if (!isDefinedQuest[id] && s.quests[id] != 0) return false;
            if (s.quests[id] > Completed) return false;
        }
        for (const auto& q : kQuests) {
            bool startOk = (!q.startFlag || testBit(s.flags, q.startFlag)) &&
                           (!q.extraRequiredFlag || testBit(s.flags, q.extraRequiredFlag)) &&
                           (!q.requiredQuest || s.quests[q.requiredQuest] == Completed);
            bool endOk = (!q.completionFlag || testBit(s.flags, q.completionFlag));
            uint8_t st = s.quests[q.id];
            if (st == Unavailable && startOk) return false;
            if (st == Active && (!startOk || (q.completionFlag && endOk))) return false;
            if (st == Completed && (!startOk || !endOk)) return false;
        }
        for (const auto& e : kEvents) {
            if (e.oneShot && testBit(s.events, e.id)) {
                if (e.setFlag && !testBit(s.flags, e.setFlag)) return false;
                if (e.extraSetFlag && !testBit(s.flags, e.extraSetFlag)) return false;
            }
        }
        if (tracked) {
            const auto* tq = findQuest(tracked);
            if (!tq || s.quests[tq->id] != Active) return false;
        }
        return true;
    }

    bool applySave(const SaveState& s, uint32_t tracked, uint32_t map) {
        if (!validateSave(s, tracked, map)) return false;
        mapId = map;
        data = s;
        trackedQuest = tracked;
        evaluate();
        return true;
    }
};

}
