// settings.h: Wall-Running Unlocked's menu rows. Each row is a list of choices; the chosen index is saved to
// <Documents>\Marvel's Spider-Man Remastered\WallRunningUnlocked\WallRunningUnlocked.ini, section [menu].
#pragma once

namespace settings {
    enum Row { kWallRun, kWallSlide, kSlideSpeed, kCharge, kChargePower, kChargeTime, kRowCount };

    struct RowDef {
        const char* key;               // ini key
        const char* title;             // menu title (upper case)
        const char* help;
        const char* const* labels;
        int count;
        int def;                       // default choice
    };
    const RowDef& Def(int row);
    int Choice(int row);
    void SetChoice(int row, int choice);   // saves the ini
    void Load();

    struct S {
        bool wall_run = true, wall_slide = true, charge = true;
        float charge_power = 1, charge_seconds = 0.7f, slide_rate = 1;
    };
    S Get();                           // thread safe copy
}
