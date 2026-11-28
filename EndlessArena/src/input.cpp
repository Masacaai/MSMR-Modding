#include "input.h"

#include "actions.h"
#include "log.h"
#include "psinput.h"
#include "settings.h"

#include <Windows.h>
#include <atomic>

namespace input {
    static std::atomic<Device> g_last = Device::Keyboard;
    static bool g_prev[5] = {};

    struct PadState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };

    static bool XPad(PadState& out) {
        using GetStateFn = DWORD(WINAPI*)(DWORD, PadState*);
        static GetStateFn get = [] {
            HMODULE m = LoadLibraryA("xinput1_4.dll");
            if (!m) m = LoadLibraryA("xinput9_1_0.dll");
            return m ? (GetStateFn)GetProcAddress(m, "XInputGetState") : nullptr;
        }();
        if (!get) return false;
        for (DWORD i = 0; i < 4; i++)
            if (get(i, &out) == ERROR_SUCCESS) return true;
        return false;
    }

    // Every read below is gated on the game being the foreground window. A Steam Deck player reports the Interact press does nothing
    // (2026-11); under Proton and gamescope the foreground window may not belong to the game process. Two aids, both untested on a Deck:
    // the setting "INPUT: IGNORE WINDOW FOCUS" (off by default) skips the gate, and a few log lines say what the gate saw when it said no.
    static bool Focused() {
        if (settings::On("ignore_focus")) return true;
        HWND w = GetForegroundWindow();
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        const bool ok = pid == GetCurrentProcessId();
        if (!ok) {
            static int shown = 0;
            static DWORD last = 0;
            DWORD now = GetTickCount();
            if (shown < 4 && now - last > 20000) {
                last = now;
                shown++;
                LOG("input: the game is not the foreground window (foreground hwnd %p belongs to pid %lu, we are %lu); input is ignored. "
                    "If the game does have focus, turn on the setting INPUT: IGNORE WINDOW FOCUS.", (void*)w, (unsigned long)pid, (unsigned long)GetCurrentProcessId());
            }
        }
        return ok;
    }

    // A controller press the game's action layer saw (any device, Steam Input included), keyboard and mouse excluded: those answer the same
    // actions (left click is kMelee) and have their own keys below.
    static bool PadAction(uint32_t hash) { return actions::Down(hash) && !actions::KeyboardOrMouseHeld(); }

    void Update() {
        if (!Focused()) return;
        // PlayStation pads also show up through Steam Input as XInput; HID activity wins when it's recent.
        unsigned ps = psinput::LastActivityTick();
        if (ps && GetTickCount() - ps < 1500) { g_last = Device::PlayStation; return; }
        PadState s{};
        if (XPad(s)) {
            bool active = s.buttons != 0 || s.lt > 30 || s.rt > 30 || abs(s.lx) > 12000 || abs(s.ly) > 12000 ||
                          abs(s.rx) > 12000 || abs(s.ry) > 12000;
            if (active) { g_last = psinput::Connected() ? Device::PlayStation : Device::Xbox; return; }
        }
        // Steam Input: the pad is invisible to XInput and HID, only the game's actions show it. Its button icons come from the game's [BTN_*]
        // tokens, so the family only matters for Name().
        for (uint32_t a : { actions::kInteract, actions::kMelee, actions::kRoll, actions::kJump })
            if (PadAction(a)) { g_last = psinput::Connected() ? Device::PlayStation : Device::Xbox; return; }
        static const int keys[] = { 'W', 'A', 'S', 'D', 'F', 'E', 'Q', VK_SPACE, VK_SHIFT, VK_LBUTTON, VK_RBUTTON, '1', '2', '3' };
        for (int k : keys)
            if (GetAsyncKeyState(k) & 0x8000) { g_last = Device::Keyboard; return; }
    }

    Device Last() { return g_last; }

    bool Down(Action a) {
        if (!Focused()) return false;
        PadState s{};
        bool x = XPad(s);
        auto xb = [&](WORD m) { return x && (s.buttons & m); };
        switch (a) {
        case Action::Interact:   // also the game's own Interact action, on any device and on whatever key the player bound it to
            return (GetAsyncKeyState('F') & 0x8000) || xb(0x8000 /* Y */) || psinput::Down(psinput::kTriangle) || actions::Down(actions::kInteract);
        // Reward picks on the face buttons (user, 2026-10-13): Square / Triangle / Circle / Cross = Xbox X / Y / B / A.
        case Action::Choice1:
            return (GetAsyncKeyState('1') & 0x8000) || xb(0x4000 /* X */) || psinput::Down(psinput::kSquare) || PadAction(actions::kMelee);
        case Action::Choice2:
            return (GetAsyncKeyState('2') & 0x8000) || xb(0x8000 /* Y */) || psinput::Down(psinput::kTriangle) || PadAction(actions::kInteract);
        case Action::Choice3:
            return (GetAsyncKeyState('3') & 0x8000) || xb(0x2000 /* B */) || psinput::Down(psinput::kCircle) || PadAction(actions::kRoll);
        case Action::Choice4:
            return (GetAsyncKeyState('4') & 0x8000) || xb(0x1000 /* A */) || psinput::Down(psinput::kCross) || PadAction(actions::kJump);
        }
        return false;
    }

    bool Pressed(Action a) {
        int i = (int)a;
        bool d = Down(a);
        bool p = d && !g_prev[i];
        g_prev[i] = d;
        return p;
    }

    const char* Name(Action a) {
        Device d = g_last;
        switch (a) {
        case Action::Interact: return d == Device::Keyboard ? "F" : d == Device::Xbox ? "Y" : "Triangle";
        case Action::Choice1: return d == Device::Keyboard ? "1" : d == Device::Xbox ? "X" : "Square";
        case Action::Choice2: return d == Device::Keyboard ? "2" : d == Device::Xbox ? "Y" : "Triangle";
        case Action::Choice3: return d == Device::Keyboard ? "3" : d == Device::Xbox ? "B" : "Circle";
        case Action::Choice4: return d == Device::Keyboard ? "4" : d == Device::Xbox ? "A" : "Cross";
        }
        return "?";
    }

    const char* Glyph(Action a) {
        // The game's own button tokens (Xbox-named; drawn as the active controller's icon). Keyboard: plain keys.
        if (g_last == Device::Keyboard) {
            switch (a) {
            case Action::Interact: return "[F]";
            case Action::Choice1: return "[1]";
            case Action::Choice2: return "[2]";
            case Action::Choice3: return "[3]";
            case Action::Choice4: return "[4]";
            }
        }
        switch (a) {
        case Action::Interact: return "[BTN_Y]";
        case Action::Choice1: return "[BTN_X]";
        case Action::Choice2: return "[BTN_Y]";
        case Action::Choice3: return "[BTN_B]";
        case Action::Choice4: return "[BTN_A]";
        }
        return "";
    }
}
