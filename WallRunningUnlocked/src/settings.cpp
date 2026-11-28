#include "settings.h"

#include "log.h"

#include <Windows.h>
#include <ShlObj.h>
#include <cstdio>
#include <mutex>
#include <string>

namespace settings {
    namespace {
        const char* const kOffOn[] = { "OFF", "ON" };

        const RowDef kRows[kRowCount] = {
            { "wall_run", "FREE WALL RUN", "Wall-run in any direction, downward too: the stick steers relative to the camera. OFF gives the game's own wall running, sideways animations and all.", kOffOn, 2, 1 },
            { "wall_slide", "WALL SLIDE", "Hold DODGE while clinging or running on a wall to slide down it; move to steer. JUMP leaps off at any moment of it. Dodge then no longer jumps off walls (JUMP still does).", kOffOn, 2, 1 },
        };

        int g_choice[kRowCount] = { 1, 1 };
        std::mutex g_lock;

        std::string IniPath() {
            char docs[MAX_PATH] = {};
            if (!SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs)) || !docs[0]) return "";
            return std::string(docs) + "\\Marvel's Spider-Man Remastered\\WallRunningUnlocked\\WallRunningUnlocked.ini";
        }

        void Save(int row) {
            const std::string path = IniPath();
            if (path.empty()) return;
            CreateDirectoryA(path.substr(0, path.find_last_of('\\')).c_str(), nullptr);
            char v[16];
            snprintf(v, sizeof(v), "%d", g_choice[row]);
            WritePrivateProfileStringA("menu", kRows[row].key, v, path.c_str());
        }
    }

    const RowDef& Def(int row) { return kRows[row]; }
    int Choice(int row) { std::lock_guard<std::mutex> g(g_lock); return g_choice[row]; }

    void SetChoice(int row, int choice) {
        std::lock_guard<std::mutex> g(g_lock);
        if (row < 0 || row >= kRowCount || choice < 0 || choice >= kRows[row].count) return;
        g_choice[row] = choice;
        Save(row);
        LOG("settings: %s -> %s", kRows[row].title, kRows[row].labels[choice]);
    }

    void Load() {
        std::lock_guard<std::mutex> g(g_lock);
        const std::string path = IniPath();
        if (path.empty() || GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        for (int i = 0; i < kRowCount; i++) {
            const int v = (int)GetPrivateProfileIntA("menu", kRows[i].key, kRows[i].def, path.c_str());
            g_choice[i] = (v >= 0 && v < kRows[i].count) ? v : kRows[i].def;
        }
    }

    S Get() {
        std::lock_guard<std::mutex> g(g_lock);
        S s;
        s.wall_run = g_choice[kWallRun] != 0;
        s.wall_slide = g_choice[kWallSlide] != 0;
        return s;
    }
}
