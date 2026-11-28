#include "menu.h"

#include "log.h"
#include "settings.h"

#include "../../common/modmenu/modmenu.h"

#include <atomic>

// The FRESH PERSPECTIVES tab of the shared mod menu. One row per settings::Row; a choice is saved to the ini at once.
namespace menu {
namespace {
    std::atomic<bool> g_rebuild{ false };

    int Rows(void*, int* ids, int max) {
        int n = 0;
        const bool on = settings::Choice(settings::kEnabled) != 0;
        const int vibe = settings::ShownVibe();
        const bool surprise = vibe == settings::kSurprise;
        const bool switching = !surprise && settings::Choice(settings::kStyle) == flight::kSwitch;
        for (int i = 0; i < settings::kRowCount && n < max; i++) {
            if (!on && i != settings::kEnabled && i < settings::kHeadIdle) continue;     // the idle and surface camera rows do not depend on the map flight
            if (i >= settings::kIdleDelay && i <= settings::kIdleBars && !settings::Choice(settings::kIdle)) continue;
            if (i == settings::kShotLength && settings::Choice(settings::kIdleShots) != 0) continue;      // only the variety moves on
            if (i == settings::kWallDwell && !settings::Choice(settings::kWallCam)) continue;
            // THE SWITCH has its own path: the angle, landing style and flair rows do not apply to it
            if (switching && (i == settings::kAngle || i == settings::kLanding || (i >= settings::kHeadFlair && i <= settings::kWind))) continue;
            ids[n++] = i;
        }
        return n;
    }
    void Row(void*, int id, modmenu::Row* out) {
        *out = {};
        if (id < 0 || id >= settings::kRowCount) { out->title = ""; out->heading = 1; return; }
        const settings::RowDef& d = settings::Def(id);
        out->title = d.title;
        out->help = d.help;
        if (!d.labels) { out->heading = 1; return; }
        out->choices = d.labels;
        out->choice_count = d.count;
    }
    int Value(void*, int id) {
        if (id == settings::kVibe) return settings::ShownVibe();
        return (id >= 0 && id < settings::kRowCount) ? settings::Choice(id) : 0;
    }
    int Default(void*, int id) { return (id >= 0 && id < settings::kRowCount) ? settings::Def(id).def : 0; }
    void Set(void*, int id, int choice) {
        settings::SetChoice(id, choice);
        // a vibe changes many rows, and the switches change which rows are shown; a changed flight row may change the shown vibe
        g_rebuild = true;
    }
    void Reset(void*, int id) { if (id >= 0 && id < settings::kRowCount && settings::Def(id).labels) Set(nullptr, id, settings::Def(id).def); }
    void ResetAll(void*) {
        for (int i = 0; i < settings::kRowCount; i++) if (settings::Def(i).labels) settings::SetChoice(i, settings::Def(i).def);
        g_rebuild = true;
    }
    int TakeRebuild(void*) { return g_rebuild.exchange(false) ? 1 : 0; }
    void Closed(void*) {}
    void LogLine(const char* line) { LOG("%s", line); }
}

    uint32_t Install() {
        modmenu::Mod mod{};
        mod.size = sizeof(mod);
        mod.name = "FRESH PERSPECTIVES";
        mod.rows = &Rows;
        mod.row = &Row;
        mod.value = &Value;
        mod.default_choice = &Default;
        mod.set = &Set;
        mod.reset = &Reset;
        mod.reset_all = &ResetAll;
        mod.take_rebuild = &TakeRebuild;
        mod.closed = &Closed;
        const uint32_t code = modmenu::Register(mod, &LogLine);
        if (!code) LOG("menu: FRESH PERSPECTIVES tab registered");
        return code;
    }
}
