// SPDX-License-Identifier: Apache-2.0
//
// Orb Breathe: a glowing orb that guides your breathing. It grows as you
// breathe in, glows while you hold, and shrinks as you breathe out.
//
//   Tap / BOOT       start, pause, resume
//   VOL- / VOL+      pick a pattern: Calm 4-4-6, Box 4-4-4-4, Relax 4-7-8 (remembered)
#include <stdint.h>

#include <span>

#include "orb-breathe_sfx_profiles.hpp"
#include "sdk/micropixel.hpp"

namespace {

namespace mp = micropixel;
namespace math = micropixel::math;
using mp::Color;

constexpr Color kBackground = Color::Rgb(4U, 6U, 14U);
constexpr Color kText = Color::Rgb(230U, 236U, 248U);
constexpr Color kDim = Color::Rgb(110U, 120U, 145U);
constexpr Color kGuide = Color::Rgb(40U, 52U, 80U);
constexpr Color kInColor = Color::Rgb(90U, 230U, 220U);  // teal when full
constexpr Color kOutColor = Color::Rgb(90U, 90U, 230U);  // indigo when empty
constexpr Color kCore = Color::Rgb(220U, 250U, 255U);
constexpr Color kCount = Color::Rgb(16U, 24U, 56U);  // dark digit on the bright orb

struct Pattern final {
    const char* name;
    uint32_t seconds[4];  // inhale, hold, exhale, rest
};

constexpr Pattern kPatterns[] = {
    {"Calm 4-4-6", {4U, 4U, 6U, 0U}},
    {"Box 4-4-4-4", {4U, 4U, 4U, 4U}},
    {"Relax 4-7-8", {4U, 7U, 8U, 0U}},
};
constexpr uint32_t kPatternCount = sizeof(kPatterns) / sizeof(kPatterns[0]);
constexpr const char* kPhaseNames[] = {"Breathe in", "Hold", "Breathe out", "Hold"};

constexpr uint64_t kSecond = 1'000'000U;
constexpr uint32_t kGlowLayers = 6U;
constexpr float kSmall = 0.50F;  // orb size when empty, fraction of full

void PlaceCircle(mp::RoundedRectNode& node, float cx, float cy, float size) {
    const int32_t s = math::Max(2, math::RoundToInt(size));
    node.SetRect({math::RoundToInt(cx) - s / 2, math::RoundToInt(cy) - s / 2, s, s});
    node.SetRadius(static_cast<uint32_t>(s / 2));
}

class OrbBreathe final {
   public:
    explicit OrbBreathe(mp::Application& app)
        : app_(app),
          tones_(app.audio()),
          scene_(app.renderer().CreateScene(kBackground).value()),
          frame_(app.timers().Every(mp::Duration::Milliseconds(33U)).value()) {
        const mp::RendererInfo info = app.renderer().info();
        const float width = static_cast<float>(info.width());
        const float height = static_cast<float>(info.height());
        cx_ = width * 0.5F;
        cy_ = height * 0.40F;
        full_ = math::Min(width, height) * 0.58F;

        mp::RoundedRectStyle guide{};
        guide.fill = kBackground;
        guide.stroke = kGuide;
        guide.stroke_width = 1U;
        guide_ = scene_.CreateRoundedRect({}, guide).value();
        PlaceCircle(guide_, cx_, cy_, full_ * 1.04F);

        mp::RoundedRectStyle disc{};
        for (auto& layer : glow_) {
            layer = scene_.CreateRoundedRect({}, disc).value();
        }
        body_ = scene_.CreateRoundedRect({}, disc).value();
        disc.fill = kCore;
        core_ = scene_.CreateRoundedRect({}, disc).value();

        const int32_t x = static_cast<int32_t>(cx_);
        const int32_t bottom = static_cast<int32_t>(height);
        const int32_t below_orb = static_cast<int32_t>(cy_ + full_ * 0.5F) + 18;
        phase_label_ = scene_.CreateLabel({x, below_orb}, "", kText, mp::SystemFont::kLarge, true).value();
        count_label_ =
            scene_.CreateLabel({x, static_cast<int32_t>(cy_)}, "", kCount, mp::SystemFont::kTitle, true).value();
        info_label_ = scene_.CreateLabel({x, bottom - 28}, "", kDim, mp::SystemFont::kMedium, true).value();
        hint_label_ = scene_.CreateLabel({x, bottom - 11}, "", kDim, mp::SystemFont::kSmall, true).value();

        pattern_ = math::Min(app_.storage().GetU32Or("pattern", 0U), kPatternCount - 1U);
        last_us_ = Now();
        Frame(last_us_);
    }

    mp::EventResult Handle(const mp::Event& event) {
        if (event.TimerFrom(frame_) != nullptr) {
            Frame(Now());
        } else if (const auto* touch = event.touch()) {
            if (touch->phase() == mp::TouchPhase::kDown) {
                Toggle();
            }
        } else if (const auto* key = event.key()) {
            if (key->phase() == mp::KeyPhase::kDown) {
                if (key->code() == mp::KeyCode::kLeft) {
                    ChangePattern(kPatternCount - 1U);
                } else if (key->code() == mp::KeyCode::kRight) {
                    ChangePattern(1U);
                } else {
                    Toggle();
                }
            }
        }
        return mp::EventResult::kContinue;
    }

   private:
    [[nodiscard]] uint64_t Now() const { return app_.clock().Now().microseconds(); }

    void Toggle() {
        Sound(orb_breathe_sfx::kTap);
        if (!started_) {
            started_ = true;
            running_ = true;
            phase_ = 0U;
            phase_elapsed_us_ = 0U;
            breaths_ = 0U;
            Sound(orb_breathe_sfx::kInhale);
        } else {
            running_ = !running_;
        }
    }

    void ChangePattern(uint32_t step) {
        pattern_ = (pattern_ + step) % kPatternCount;
        (void)app_.storage().SetU32("pattern", pattern_);
        Sound(orb_breathe_sfx::kTap);
        started_ = false;
        running_ = false;
        level_ = kSmall;
    }

    [[nodiscard]] uint64_t PhaseUs(uint32_t phase) const {
        return static_cast<uint64_t>(kPatterns[pattern_].seconds[phase]) * kSecond;
    }

    void Advance(uint64_t delta_us) {
        phase_elapsed_us_ += delta_us;
        while (phase_elapsed_us_ >= PhaseUs(phase_)) {
            phase_elapsed_us_ -= PhaseUs(phase_);
            phase_ = (phase_ + 1U) % 4U;
            if (phase_ == 0U) {
                ++breaths_;
            }
            if (PhaseUs(phase_) == 0U) {
                continue;  // patterns without a rest skip it
            }
            switch (phase_) {
                case 0U:
                    Sound(orb_breathe_sfx::kInhale);
                    break;
                case 2U:
                    Sound(orb_breathe_sfx::kExhale);
                    break;
                default:
                    Sound(orb_breathe_sfx::kHold);
                    break;
            }
        }
    }

    void Frame(uint64_t now) {
        const uint64_t delta = math::Min<uint64_t>(now - last_us_, 100'000U);
        last_us_ = now;
        const float dt = static_cast<float>(delta) * 1e-6F;
        if (running_) {
            Advance(delta);
        }
        shimmer_ += dt * math::kTwoPi * 0.7F;
        if (shimmer_ >= math::kTwoPi) {
            shimmer_ -= math::kTwoPi;
        }

        // Size follows the breath: ease up on inhale, down on exhale.
        float target = kSmall;
        if (started_) {
            const float t = PhaseUs(phase_) == 0U
                                ? 1.0F
                                : static_cast<float>(phase_elapsed_us_) / static_cast<float>(PhaseUs(phase_));
            switch (phase_) {
                case 0U:
                    target = math::Lerp(kSmall, 1.0F, math::SmoothStep(t));
                    break;
                case 1U:
                    target = 1.0F;
                    break;
                case 2U:
                    target = math::Lerp(1.0F, kSmall, math::SmoothStep(t));
                    break;
                default:
                    target = kSmall;
                    break;
            }
        } else {
            target = kSmall + 0.04F * math::Sin(shimmer_ * 0.5F);
        }
        level_ += (target - level_) * math::Min(dt * 10.0F, 1.0F);

        Draw();
        (void)app_.renderer().Present(scene_);
    }

    void Draw() {
        const float fill = (level_ - kSmall) / (1.0F - kSmall);  // 0 empty .. 1 full
        const Color color =
            Color::Mix(kInColor, kOutColor, static_cast<uint8_t>(math::Clamp(fill, 0.0F, 1.0F) * 255.0F));
        const bool holding = started_ && (phase_ == 1U || phase_ == 3U);
        const float shimmer = holding ? 0.5F + 0.5F * math::Sin(shimmer_ * 2.0F) : 0.0F;
        const float size = full_ * level_;
        const float dim = running_ || !started_ ? 1.0F : 0.5F;

        for (uint32_t index = 0U; index < kGlowLayers; ++index) {
            const float grow = 1.0F + (0.08F + 0.03F * shimmer) * static_cast<float>(kGlowLayers - index);
            PlaceCircle(glow_[index], cx_, cy_, size * grow);
            glow_[index].SetFillColor(color);
            glow_[index].SetOpacity(static_cast<uint8_t>((10.0F + 9.0F * static_cast<float>(index)) * dim));
        }
        PlaceCircle(body_, cx_, cy_, size);
        body_.SetFillColor(color);
        body_.SetOpacity(static_cast<uint8_t>(210.0F * dim));
        PlaceCircle(core_, cx_, cy_, size * (0.45F + 0.05F * shimmer));
        core_.SetOpacity(static_cast<uint8_t>((50.0F + 40.0F * fill) * dim));

        const Pattern& pattern = kPatterns[pattern_];
        if (!started_) {
            phase_label_.SetText("Tap to start");
            count_label_.SetText("");
        } else {
            phase_label_.SetText(running_ ? kPhaseNames[phase_] : "Paused");
            const uint64_t left = PhaseUs(phase_) - phase_elapsed_us_;
            char count[4] = {};
            const uint32_t seconds = static_cast<uint32_t>((left + kSecond - 1U) / kSecond);
            count[0] = static_cast<char>('0' + math::Min(seconds, 9U));
            count_label_.SetText(running_ ? count : "");
        }

        char info[40] = {};
        uint32_t pos = 0U;
        for (const char* c = pattern.name; *c != '\0' && pos < 20U; ++c) {
            info[pos++] = *c;
        }
        if (started_) {
            const char* sep = "  |  ";
            for (const char* c = sep; *c != '\0'; ++c) {
                info[pos++] = *c;
            }
            const uint32_t b = math::Min(breaths_, 999U);
            if (b >= 100U) {
                info[pos++] = static_cast<char>('0' + b / 100U);
            }
            if (b >= 10U) {
                info[pos++] = static_cast<char>('0' + (b / 10U) % 10U);
            }
            info[pos++] = static_cast<char>('0' + b % 10U);
            const char* word = b == 1U ? " breath" : " breaths";
            for (const char* c = word; *c != '\0'; ++c) {
                info[pos++] = *c;
            }
        }
        info_label_.SetText(info);
        hint_label_.SetText(started_ ? "tap: pause" : "-/+: pattern");
    }

    void Sound(std::span<const mp::ToneSpec> effect) { (void)tones_.Play(effect); }

    mp::Application& app_;
    mp::ToneSequencer<4U> tones_;
    mp::Scene scene_;
    mp::Timer frame_;
    mp::RoundedRectNode guide_;
    mp::RoundedRectNode glow_[kGlowLayers];
    mp::RoundedRectNode body_;
    mp::RoundedRectNode core_;
    mp::LabelNode phase_label_;
    mp::LabelNode count_label_;
    mp::LabelNode info_label_;
    mp::LabelNode hint_label_;

    float cx_{};
    float cy_{};
    float full_{};
    float level_{kSmall};
    float shimmer_{};
    uint32_t pattern_{};
    uint32_t phase_{};
    uint32_t breaths_{};
    bool started_{};
    bool running_{};
    uint64_t phase_elapsed_us_{};
    uint64_t last_us_{};
};

}  // namespace

int main() {
    micropixel::Application app;
    OrbBreathe breathe(app);
    app.log().Info("Orb Breathe ready");
    app.Run([&breathe](const micropixel::Event& event) { return breathe.Handle(event); });
    return 0;
}
