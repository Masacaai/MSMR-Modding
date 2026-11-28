#include "idlecam.h"

#include <algorithm>
#include <cmath>

namespace idlecam {
    namespace {
        using flight::Cross;
        using flight::Dot;
        using flight::Norm;

        constexpr float kRad = 3.14159265f / 180;

        // In each place: 0 = the circling view, 1 = low / near the surface, 2 = wide, 3 = close.
        const Shot kShots[kPlaceCount][kShotCount] = {
            // on the ground: the low and close shots stay near chest height, so the camera does not go under the floor
            { { "orbit", 28, 35, 8, 0 }, { "low angle", 4.5f, -6, 6, 140 }, { "skyline", 70, 12, 4, 40 }, { "close up", 2.8f, 4, 6, 180 } },
            // on a perch there is air below: look up from further under, and further out over the city
            { { "high overlook", 20, 35, 6, 0 }, { "low angle", 6, -22, 5, 150 }, { "vista", 45, 6, 4, 30 }, { "close up", 3.2f, 4, 6, 180 } },
            // on a wall the wall is the floor: every shot stays well out from it
            { { "wall orbit", 20, 40, 8, 0 }, { "along the wall", 6, 18, 6, 90 }, { "wide", 45, 55, 4, 40 }, { "close up", 3.5f, 32, 5, -90 } },
        };

        float Smoother(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * t * (t * (t * 6 - 15) + 10); }
        float Mix(float a, float b, float t) { return a + (b - a) * t; }
        V Mix(V a, V b, float t) { return a + (b - a) * t; }
        V Flat(V v, V up) { return v - up * Dot(v, up); }
    }

    const Shot& ShotOf(Place place, int index) { return kShots[place][std::clamp(index, 0, kShotCount - 1)]; }

    void Director::Start(const flight::View& saved, V up, Place place, int mode, float shot_seconds) {
        saved_ = saved;
        up_ = Norm(up);
        place_ = place;
        mode_ = std::clamp(mode, 0, int(kModeCount) - 1);
        shot_ = previous_ = mode_ == kVariety ? 0 : mode_ - kOrbit;
        shot_seconds_ = std::max(shot_seconds, kGlideSeconds + 1);
        since_ = kGlideSeconds;
        orbit_ = 0;
        turn_ = 0;
        turned_ = false;
        left_ = false;
        // "behind" = against the view's heading along the surface; looking straight at the surface, against whatever is most upright on it
        V ahead = Flat(saved.forward, up_);
        if (Dot(ahead, ahead) < 0.04f) ahead = Flat({ 0, 1, 0 }, up_);
        if (Dot(ahead, ahead) < 0.04f) ahead = Flat(saved.up, up_);
        back_ = Norm(ahead) * -1.0f;
        side_ = Norm(Cross(up_, back_));
        hand_ = Dot(Cross(saved.up, saved.forward), saved.right) >= 0 ? 1.0f : -1.0f;
    }

    flight::Pose Director::Step(V game_position, V pivot, float h, float dt, bool leaving) {
        h = std::clamp(h, 0.0f, 1.0f);
        if (!leaving) {
            since_ += dt;
            if (mode_ == kVariety && since_ >= shot_seconds_) {
                previous_ = shot_;
                shot_ = (shot_ + 1) % kShotCount;
                since_ = 0;
            }
        }
        const Shot &a = ShotOf(place_, previous_), &b = ShotOf(place_, shot_);
        const float glide = Smoother(since_ / kGlideSeconds);
        if (!leaving) orbit_ += Mix(a.orbit, b.orbit, glide) * h * dt;
        const float distance = a.distance * std::pow(b.distance / a.distance, glide);
        const float elevation = Mix(a.elevation, b.elevation, glide) * kRad;
        // the shot's starting angle changes the short way round between two shots
        const float around = (a.ahead + std::remainder(b.ahead - a.ahead, 360.0f) * glide + orbit_) * kRad;
        if (h <= 0) return { saved_, game_position };

        // from the game's camera to the shot, both told as distance, height and angle about the point circled: the way there is an arc, never through Spider-Man
        const V rel = game_position - pivot;
        const float game_distance = std::max(0.5f, std::sqrt(Dot(rel, rel)));
        const float game_elevation = std::asin(std::clamp(Dot(rel, up_) / game_distance, -1.0f, 1.0f));
        const V flat = Flat(rel, up_);
        const float game_around = Dot(flat, flat) > 1e-4f ? std::atan2(Dot(flat, side_), Dot(flat, back_)) : 0.0f;
        // unwrapped, so that a full circle never makes the camera jump on the way home
        const float raw = around - game_around;
        turn_ = turned_ ? turn_ + std::remainder(raw - turn_, 360 * kRad) : std::remainder(raw, 360 * kRad);
        turned_ = true;

        const float k = Smoother(h);
        // heading home from fully out: whole circles made while idle are dropped, so the way back is the short one (at k = 1 the position is the same either way)
        if (leaving && !left_ && k > 0.95f) turn_ = std::remainder(turn_, 360 * kRad);
        left_ = leaving;
        const float d = game_distance * std::pow(distance / game_distance, k);
        const float e = Mix(game_elevation, elevation, k), r = game_around + turn_ * k;
        const V out = back_ * (std::cos(e) * std::cos(r)) + side_ * (std::cos(e) * std::sin(r)) + up_ * std::sin(e);
        const V position = pivot + out * d;

        // look from the remembered direction toward the point circled, with the surface's up taking over from the view's own
        const V forward = Norm(Mix(saved_.forward, out * -1.0f, std::min(1.0f, k * 1.6f)));
        V up = Flat(Mix(saved_.up, up_, k), forward);
        if (Dot(up, up) < 1e-4f) up = Flat(saved_.up, forward);
        up = Norm(up);
        const V right = Norm(Cross(up, forward)) * hand_;
        return { { right, up, forward }, position };
    }
}
