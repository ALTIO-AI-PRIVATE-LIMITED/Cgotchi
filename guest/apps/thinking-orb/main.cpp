// SPDX-License-Identifier: Apache-2.0
//
// Thinking Orb: a glowing orb that shows what an AI is doing. It breathes
// slowly when idle, sends out ripples while listening, swirls and morphs
// while thinking, and pops green when done.
//
//   Tap / BOOT       next state (idle -> listening -> thinking -> done)
//   Hold 1 s         demo mode: cycles the states on its own (for filming)
//   VOL- / VOL+      change colour (remembered)
#include <stdint.h>

#include <span>

#include "sdk/micropixel.hpp"
#include "thinking-orb_sfx_profiles.hpp"

namespace {

namespace mp = micropixel;
namespace math = micropixel::math;
using mp::Color;

constexpr Color kBackground = Color::Rgb(6U, 6U, 10U);
constexpr Color kDim = Color::Rgb(120U, 124U, 140U);
constexpr Color kDoneTint = Color::Rgb(90U, 240U, 140U);

struct Theme final {
    Color deep;
    Color main;
    Color light;
};

constexpr Theme kThemes[] = {
    {Color::Rgb(120U, 40U, 20U), Color::Rgb(230U, 110U, 60U), Color::Rgb(255U, 200U, 150U)},  // ember
    {Color::Rgb(10U, 60U, 120U), Color::Rgb(40U, 170U, 255U), Color::Rgb(170U, 240U, 255U)},  // sky
    {Color::Rgb(60U, 20U, 120U), Color::Rgb(150U, 80U, 255U), Color::Rgb(230U, 180U, 255U)},  // violet
    {Color::Rgb(20U, 90U, 40U), Color::Rgb(110U, 220U, 90U), Color::Rgb(220U, 255U, 170U)},   // lime
    {Color::Rgb(120U, 20U, 70U), Color::Rgb(255U, 80U, 160U), Color::Rgb(255U, 190U, 225U)},  // rose
};
constexpr uint32_t kThemeCount = sizeof(kThemes) / sizeof(kThemes[0]);

enum class State : uint8_t { kIdle, kListening, kThinking, kDone };

// Motion targets per state; the current values ease toward these.
struct Motion final {
    float breathe_amp;  // size change, fraction of radius
    float breathe_hz;
    float swirl_speed;  // radians per second
    float wobble;       // shape morph, fraction of radius
    float glow;         // 0..1 halo strength
};

constexpr Motion kMotion[] = {
    {0.05F, 0.25F, 0.5F, 0.01F, 0.55F},  // idle
    {0.04F, 0.9F, 1.2F, 0.03F, 0.75F},   // listening
    {0.03F, 1.6F, 4.5F, 0.09F, 1.00F},   // thinking
    {0.10F, 0.6F, 1.0F, 0.02F, 1.00F},   // done
};

constexpr uint32_t kGlowLayers = 6U;
constexpr uint32_t kBlobs = 5U;
constexpr uint32_t kRipples = 3U;
constexpr int32_t kBlobOrbitMult[kBlobs] = {1, 2, -1, 3, -2};
constexpr float kBlobOrbit[kBlobs] = {0.45F, 0.30F, 0.55F, 0.20F, 0.38F};
constexpr float kBlobSize[kBlobs] = {0.42F, 0.34F, 0.30F, 0.26F, 0.36F};

constexpr uint64_t kMs = 1000U;
constexpr uint64_t kDoneUs = 2500U * kMs;
constexpr uint64_t kHoldUs = 900U * kMs;
constexpr uint64_t kHintUs = 5000U * kMs;
constexpr uint64_t kDemoStepUs[] = {3000U * kMs, 3500U * kMs, 6000U * kMs, kDoneUs};

float Approach(float value, float target, float rate) { return value + (target - value) * rate; }

float WrapPhase(float phase) { return phase >= math::kTwoPi ? phase - math::kTwoPi : phase; }

void PlaceCircle(mp::RoundedRectNode& node, float cx, float cy, float width, float height) {
    const int32_t w = math::Max(2, math::RoundToInt(width));
    const int32_t h = math::Max(2, math::RoundToInt(height));
    node.SetRect({math::RoundToInt(cx) - w / 2, math::RoundToInt(cy) - h / 2, w, h});
    node.SetRadius(static_cast<uint32_t>(math::Min(w, h) / 2));
}

class ThinkingOrb final {
   public:
    explicit ThinkingOrb(mp::Application& app)
        : app_(app),
          tones_(app.audio()),
          scene_(app.renderer().CreateScene(kBackground).value()),
          frame_(app.timers().Every(mp::Duration::Milliseconds(33U)).value()) {
        const mp::RendererInfo info = app.renderer().info();
        width_ = static_cast<float>(info.width());
        height_ = static_cast<float>(info.height());
        cx_ = width_ * 0.5F;
        cy_ = height_ * 0.44F;
        radius_ = math::Min(width_, height_) * 0.26F;

        // Back to front: ripples, halo, body, swirl, highlight, text.
        mp::RoundedRectStyle ring{};
        ring.fill = kBackground;
        ring.stroke_width = 2U;
        for (auto& ripple : ripples_) {
            ripple = scene_.CreateRoundedRect({}, ring).value();
            ripple.SetVisible(false);
        }
        mp::RoundedRectStyle disc{};
        for (auto& layer : glow_) {
            layer = scene_.CreateRoundedRect({}, disc).value();
        }
        for (auto& core : core_) {
            core = scene_.CreateRoundedRect({}, disc).value();
        }
        for (auto& blob : blobs_) {
            blob = scene_.CreateRoundedRect({}, disc).value();
        }
        disc.fill = Color::White();
        highlight_ = scene_.CreateRoundedRect({}, disc).value();

        const int32_t label_y = static_cast<int32_t>(height_) - 30;
        label_ =
            scene_.CreateLabel({static_cast<int32_t>(cx_), label_y}, "", kDim, mp::SystemFont::kMedium, true).value();
        hint_ = scene_.CreateLabel({static_cast<int32_t>(cx_), label_y + 18}, "", kDim, mp::SystemFont::kSmall, true)
                    .value();

        theme_ = math::Min(app_.storage().GetU32Or("theme", 0U), kThemeCount - 1U);
        motion_ = kMotion[0];
        started_us_ = Now();
        last_us_ = started_us_;
        Enter(State::kIdle, started_us_, false);
        Frame(started_us_);
    }

    mp::EventResult Handle(const mp::Event& event) {
        const uint64_t now = Now();
        if (event.TimerFrom(frame_) != nullptr) {
            Frame(now);
        } else if (const auto* touch = event.touch()) {
            if (touch->phase() == mp::TouchPhase::kDown) {
                touch_down_us_ = now;
                touching_ = true;
            } else if (touch->phase() == mp::TouchPhase::kUp && touching_) {
                touching_ = false;
                if (now - touch_down_us_ >= kHoldUs) {
                    ToggleDemo(now);
                } else {
                    Next(now);
                }
            }
        } else if (const auto* key = event.key()) {
            if (key->phase() == mp::KeyPhase::kDown) {
                if (key->code() == mp::KeyCode::kLeft) {
                    ChangeTheme(kThemeCount - 1U);
                } else if (key->code() == mp::KeyCode::kRight) {
                    ChangeTheme(1U);
                } else {
                    Next(now);
                }
            }
        }
        return mp::EventResult::kContinue;
    }

   private:
    [[nodiscard]] uint64_t Now() const { return app_.clock().Now().microseconds(); }

    void Enter(State state, uint64_t now, bool sound) {
        state_ = state;
        state_started_us_ = now;
        if (!sound) {
            return;
        }
        switch (state) {
            case State::kIdle:
                Sound(thinking_orb_sfx::kTap);
                break;
            case State::kListening:
                Sound(thinking_orb_sfx::kListen);
                break;
            case State::kThinking:
                Sound(thinking_orb_sfx::kThink);
                break;
            case State::kDone:
                Sound(thinking_orb_sfx::kDone);
                for (uint32_t index = 0U; index < kRipples; ++index) {
                    ripple_age_[index] = -0.12F * static_cast<float>(index);  // burst of three rings
                }
                break;
        }
    }

    void Next(uint64_t now) {
        demo_ = false;
        Enter(static_cast<State>((static_cast<uint32_t>(state_) + 1U) % 4U), now, true);
    }

    void ToggleDemo(uint64_t now) {
        demo_ = !demo_;
        Sound(thinking_orb_sfx::kTap);
        if (demo_) {
            Enter(State::kIdle, now, false);
        }
    }

    void ChangeTheme(uint32_t step) {
        theme_ = (theme_ + step) % kThemeCount;
        (void)app_.storage().SetU32("theme", theme_);
        Sound(thinking_orb_sfx::kTap);
    }

    void Frame(uint64_t now) {
        const float dt = math::Min(static_cast<float>(now - last_us_) * 1e-6F, 0.1F);
        last_us_ = now;
        const uint64_t in_state = now - state_started_us_;

        if (demo_ && in_state >= kDemoStepUs[static_cast<uint32_t>(state_)]) {
            Enter(static_cast<State>((static_cast<uint32_t>(state_) + 1U) % 4U), now, true);
        } else if (!demo_ && state_ == State::kDone && in_state >= kDoneUs) {
            Enter(State::kIdle, now, false);
        }

        const Motion& target = kMotion[static_cast<uint32_t>(state_)];
        const float ease = math::Min(dt * 4.0F, 1.0F);
        motion_.breathe_amp = Approach(motion_.breathe_amp, target.breathe_amp, ease);
        motion_.breathe_hz = Approach(motion_.breathe_hz, target.breathe_hz, ease);
        motion_.swirl_speed = Approach(motion_.swirl_speed, target.swirl_speed, ease);
        motion_.wobble = Approach(motion_.wobble, target.wobble, ease);
        motion_.glow = Approach(motion_.glow, target.glow, ease);
        done_mix_ = Approach(done_mix_, state_ == State::kDone ? 1.0F : 0.0F, math::Min(dt * 6.0F, 1.0F));

        breathe_phase_ = WrapPhase(breathe_phase_ + dt * motion_.breathe_hz * math::kTwoPi);
        swirl_phase_ = WrapPhase(swirl_phase_ + dt * motion_.swirl_speed);
        wobble_phase_ = WrapPhase(wobble_phase_ + dt * 2.3F);

        UpdateRipples(dt);
        Draw(now);
        (void)app_.renderer().Present(scene_);
    }

    void UpdateRipples(float dt) {
        // Listening emits a ring every 0.7 s; done fires its burst once.
        if (state_ == State::kListening) {
            ripple_timer_ += dt;
            if (ripple_timer_ >= 0.7F) {
                ripple_timer_ = 0.0F;
                ripple_age_[next_ripple_] = 0.0F;
                next_ripple_ = (next_ripple_ + 1U) % kRipples;
            }
        }
        for (float& age : ripple_age_) {
            if (age < 2.0F) {
                age += dt;
            }
        }
    }

    [[nodiscard]] Color Tint(Color color) const {
        return Color::Mix(kDoneTint, color, static_cast<uint8_t>(done_mix_ * 170.0F));
    }

    void Draw(uint64_t now) {
        const Theme& theme = kThemes[theme_];
        const Color deep = Tint(theme.deep);
        const Color main = Tint(theme.main);
        const Color light = Tint(theme.light);

        const float breathe = 1.0F + motion_.breathe_amp * math::Sin(breathe_phase_);
        const float r = radius_ * breathe;
        // Morph: width and height wobble out of step, so the orb squishes like a drop.
        const float wob_x = 1.0F + motion_.wobble * math::Sin(wobble_phase_ * 2.0F);
        const float wob_y = 1.0F + motion_.wobble * math::Sin(wobble_phase_ * 3.0F + 1.3F);

        for (uint32_t index = 0U; index < kRipples; ++index) {
            const float age = ripple_age_[index];
            const bool live = age >= 0.0F && age < 1.4F;
            ripples_[index].SetVisible(live);
            if (live) {
                const float grow = r * (1.05F + age * 0.9F);
                PlaceCircle(ripples_[index], cx_, cy_, grow * 2.0F, grow * 2.0F);
                ripples_[index].SetStrokeColor(light);
                ripples_[index].SetOpacity(
                    static_cast<uint8_t>(math::Clamp(200.0F * (1.0F - age / 1.4F), 0.0F, 255.0F)));
            }
        }

        // Halo: soft discs, widest and faintest first.
        for (uint32_t index = 0U; index < kGlowLayers; ++index) {
            const float step = static_cast<float>(kGlowLayers - index);
            const float size = r * (1.0F + 0.11F * step) * 2.0F;
            PlaceCircle(glow_[index], cx_, cy_, size * wob_x, size * wob_y);
            glow_[index].SetFillColor(main);
            glow_[index].SetOpacity(static_cast<uint8_t>((14.0F + 10.0F * static_cast<float>(index)) * motion_.glow));
        }

        // Body: a deep base with lighter cores offset toward the top-left for depth.
        PlaceCircle(core_[0], cx_, cy_, r * 2.0F * wob_x, r * 2.0F * wob_y);
        core_[0].SetFillColor(deep);
        PlaceCircle(core_[1], cx_ - r * 0.10F, cy_ - r * 0.10F, r * 1.6F * wob_x, r * 1.6F * wob_y);
        core_[1].SetFillColor(main);
        core_[1].SetOpacity(200U);
        PlaceCircle(core_[2], cx_ - r * 0.18F, cy_ - r * 0.18F, r * 1.0F * wob_x, r * 1.0F * wob_y);
        core_[2].SetFillColor(Color::Mix(light, main, 140U));
        core_[2].SetOpacity(170U);

        // Swirl: light blobs orbiting inside the body at different speeds.
        for (uint32_t index = 0U; index < kBlobs; ++index) {
            const float angle =
                swirl_phase_ * static_cast<float>(kBlobOrbitMult[index]) + static_cast<float>(index) * 1.2566F;
            const float orbit = r * kBlobOrbit[index] * (1.0F + 0.5F * motion_.wobble);
            const float size = r * kBlobSize[index] * 2.0F;
            PlaceCircle(blobs_[index], cx_ + math::Cos(angle) * orbit, cy_ + math::Sin(angle) * orbit * 0.85F, size,
                        size);
            blobs_[index].SetFillColor(index % 2U == 0U ? light : main);
            blobs_[index].SetOpacity(static_cast<uint8_t>(60.0F + 70.0F * (motion_.swirl_speed / 4.5F)));
        }

        PlaceCircle(highlight_, cx_ - r * 0.36F, cy_ - r * 0.42F, r * 0.42F, r * 0.30F);
        highlight_.SetOpacity(90U);

        SetLabel(now);
        hint_.SetText(now - started_us_ < kHintUs ? "tap: next   hold: demo   -/+: colour" : (demo_ ? "demo" : ""));
    }

    void SetLabel(uint64_t now) {
        switch (state_) {
            case State::kIdle:
                label_.SetText("idle");
                break;
            case State::kListening:
                label_.SetText("listening");
                break;
            case State::kThinking: {
                static constexpr const char* kDots[] = {"thinking", "thinking.", "thinking..", "thinking..."};
                label_.SetText(kDots[(now / (400U * kMs)) % 4U]);
                break;
            }
            case State::kDone:
                label_.SetText("done!");
                break;
        }
    }

    void Sound(std::span<const mp::ToneSpec> effect) { (void)tones_.Play(effect); }

    mp::Application& app_;
    mp::ToneSequencer<4U> tones_;
    mp::Scene scene_;
    mp::Timer frame_;
    mp::RoundedRectNode ripples_[kRipples];
    mp::RoundedRectNode glow_[kGlowLayers];
    mp::RoundedRectNode core_[3];
    mp::RoundedRectNode blobs_[kBlobs];
    mp::RoundedRectNode highlight_;
    mp::LabelNode label_;
    mp::LabelNode hint_;

    float width_{};
    float height_{};
    float cx_{};
    float cy_{};
    float radius_{};

    State state_{State::kIdle};
    Motion motion_{};
    uint32_t theme_{};
    bool demo_{};
    bool touching_{};
    float done_mix_{};
    float breathe_phase_{};
    float swirl_phase_{};
    float wobble_phase_{};
    float ripple_timer_{};
    float ripple_age_[kRipples] = {2.0F, 2.0F, 2.0F};
    uint32_t next_ripple_{};
    uint64_t started_us_{};
    uint64_t state_started_us_{};
    uint64_t touch_down_us_{};
    uint64_t last_us_{};
};

}  // namespace

int main() {
    micropixel::Application app;
    ThinkingOrb orb(app);
    app.log().Info("Thinking Orb ready");
    app.Run([&orb](const micropixel::Event& event) { return orb.Handle(event); });
    return 0;
}
