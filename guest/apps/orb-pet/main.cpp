// SPDX-License-Identifier: Apache-2.0
//
// Orb Pet: a squishy glowing orb with a face that lives on your desk.
//
//   Tilt the Gotchi   the orb rolls around and bonks off the edges
//   Shake             it gets dizzy
//   Tap the orb       it giggles and squishes
//   Touch elsewhere   it follows your finger
//   BOOT              jump
//   VOL- / VOL+       change colour (remembered)
//   Leave it alone    it yawns and falls asleep; any input wakes it
#include <stdint.h>

#include <span>

#include "orb-pet_sfx_profiles.hpp"
#include "sdk/micropixel.hpp"

namespace {

namespace mp = micropixel;
namespace math = micropixel::math;
using mp::Color;

constexpr Color kBackground = Color::Rgb(8U, 8U, 14U);
constexpr Color kEyeWhite = Color::Rgb(250U, 250U, 255U);
constexpr Color kPupil = Color::Rgb(20U, 20U, 34U);
constexpr Color kCheek = Color::Rgb(255U, 120U, 150U);
constexpr Color kDim = Color::Rgb(150U, 156U, 176U);

struct Theme final {
    Color body;
    Color light;
};

constexpr Theme kThemes[] = {
    {Color::Rgb(70U, 170U, 255U), Color::Rgb(180U, 230U, 255U)},  // sky
    {Color::Rgb(240U, 120U, 60U), Color::Rgb(255U, 205U, 160U)},  // ember
    {Color::Rgb(150U, 90U, 255U), Color::Rgb(220U, 190U, 255U)},  // violet
    {Color::Rgb(90U, 210U, 110U), Color::Rgb(200U, 255U, 190U)},  // mint
    {Color::Rgb(255U, 90U, 160U), Color::Rgb(255U, 195U, 225U)},  // rose
};
constexpr uint32_t kThemeCount = sizeof(kThemes) / sizeof(kThemes[0]);

constexpr uint32_t kGlowLayers = 3U;
constexpr uint64_t kMs = 1000U;
constexpr uint64_t kSleepAfterUs = 25000U * kMs;
constexpr uint64_t kDizzyUs = 2500U * kMs;
constexpr uint64_t kBlinkUs = 150U * kMs;
constexpr float kTiltAccel = 900.0F;  // px/s^2 at full tilt
constexpr float kShakeJerk = 14.0F;   // m/s^2 change between samples that counts as a shake
constexpr float kBonkSpeed = 140.0F;  // px/s impact that makes a sound

void PlaceCircle(mp::RoundedRectNode& node, float cx, float cy, float width, float height) {
    const int32_t w = math::Max(2, math::RoundToInt(width));
    const int32_t h = math::Max(2, math::RoundToInt(height));
    node.SetRect({math::RoundToInt(cx) - w / 2, math::RoundToInt(cy) - h / 2, w, h});
    node.SetRadius(static_cast<uint32_t>(math::Min(w, h) / 2));
}

class OrbPet final {
   public:
    explicit OrbPet(mp::Application& app)
        : app_(app),
          tones_(app.audio()),
          scene_(app.renderer().CreateScene(kBackground).value()),
          frame_(app.timers().Every(mp::Duration::Milliseconds(33U)).value()) {
        const mp::RendererInfo info = app.renderer().info();
        width_ = static_cast<float>(info.width());
        height_ = static_cast<float>(info.height());
        radius_ = math::Min(width_, height_) * 0.22F;
        x_ = width_ * 0.5F;
        y_ = height_ * 0.5F;

        mp::RoundedRectStyle disc{};
        for (auto& layer : glow_) {
            layer = scene_.CreateRoundedRect({}, disc).value();
        }
        body_ = scene_.CreateRoundedRect({}, disc).value();
        shade_ = scene_.CreateRoundedRect({}, disc).value();
        disc.fill = Color::White();
        highlight_ = scene_.CreateRoundedRect({}, disc).value();
        disc.fill = kCheek;
        for (auto& cheek : cheeks_) {
            cheek = scene_.CreateRoundedRect({}, disc).value();
        }
        disc.fill = kEyeWhite;
        for (auto& eye : eyes_) {
            eye = scene_.CreateRoundedRect({}, disc).value();
        }
        disc.fill = kPupil;
        for (auto& pupil : pupils_) {
            pupil = scene_.CreateRoundedRect({}, disc).value();
        }
        mouth_ = scene_.CreateRoundedRect({}, disc).value();
        zzz_ = scene_.CreateLabel({}, "", kDim, mp::SystemFont::kMedium, true).value();

        auto accel = app_.sensors().OpenFirst<mp::Acceleration>(app_.devices(), mp::Duration::Milliseconds(20U));
        if (accel.has_value()) {
            accelerometer_ = static_cast<mp::Accelerometer&&>(accel.value());
            tilt_.Recalibrate();
        }

        theme_ = math::Min(app_.storage().GetU32Or("theme", 0U), kThemeCount - 1U);
        last_us_ = Now();
        last_input_us_ = last_us_;
        Frame(last_us_);
    }

    mp::EventResult Handle(const mp::Event& event) {
        const uint64_t now = Now();
        if (event.TimerFrom(frame_) != nullptr) {
            Frame(now);
        } else if (const auto* touch = event.touch()) {
            const float tx = static_cast<float>(touch->x());
            const float ty = static_cast<float>(touch->y());
            if (touch->phase() == mp::TouchPhase::kDown) {
                Wake(now);
                touching_ = true;
                const float dx = tx - x_;
                const float dy = ty - y_;
                if (dx * dx + dy * dy <= radius_ * radius_ * 1.2F) {
                    squash_ = 0.28F;
                    giggle_until_us_ = now + 900U * kMs;
                    Sound(orb_pet_sfx::kGiggle);
                } else {
                    Sound(orb_pet_sfx::kTap);
                }
            } else if (touch->phase() == mp::TouchPhase::kUp) {
                touching_ = false;
            }
            finger_x_ = tx;
            finger_y_ = ty;
        } else if (const auto* key = event.key()) {
            if (key->phase() == mp::KeyPhase::kDown) {
                Wake(now);
                if (key->code() == mp::KeyCode::kLeft) {
                    ChangeTheme(kThemeCount - 1U);
                } else if (key->code() == mp::KeyCode::kRight) {
                    ChangeTheme(1U);
                } else {
                    vy_ -= 520.0F;
                    squash_ = -0.22F;
                    Sound(orb_pet_sfx::kJump);
                }
            }
        }
        return mp::EventResult::kContinue;
    }

   private:
    [[nodiscard]] uint64_t Now() const { return app_.clock().Now().microseconds(); }

    void Wake(uint64_t now) {
        last_input_us_ = now;
        if (asleep_) {
            asleep_ = false;
            squash_ = 0.2F;
        }
    }

    void ChangeTheme(uint32_t step) {
        theme_ = (theme_ + step) % kThemeCount;
        (void)app_.storage().SetU32("theme", theme_);
        Sound(orb_pet_sfx::kTap);
    }

    void ReadSensor(uint64_t now) {
        if (!accelerometer_.valid()) {
            return;
        }
        auto sample = accelerometer_.Read();
        if (!sample.has_value()) {
            return;
        }
        const mp::Vector3 a = sample->value.meters_per_second_squared;
        if (have_last_accel_) {
            const float jerk =
                math::Abs(a.x - last_accel_.x) + math::Abs(a.y - last_accel_.y) + math::Abs(a.z - last_accel_.z);
            shake_energy_ = shake_energy_ * 0.85F + (jerk > kShakeJerk ? 1.0F : 0.0F);
            if (shake_energy_ > 2.5F && now >= dizzy_until_us_) {
                Wake(now);
                dizzy_until_us_ = now + kDizzyUs;
                Sound(orb_pet_sfx::kDizzy);
            }
        }
        last_accel_ = a;
        have_last_accel_ = true;
        (void)tilt_.Sample(sample->value, sample->timestamp);
    }

    void Frame(uint64_t now) {
        const float dt = math::Min(static_cast<float>(now - last_us_) * 1e-6F, 0.05F);
        last_us_ = now;
        ReadSensor(now);

        if (!asleep_ && now - last_input_us_ >= kSleepAfterUs) {
            asleep_ = true;
            Sound(orb_pet_sfx::kYawn);
        }

        Step(dt, now);

        if (now >= next_blink_us_) {
            blink_started_us_ = now;
            next_blink_us_ = now + 2000U * kMs + static_cast<uint64_t>(app_.random().Below(3500U)) * kMs;
        }
        breathe_ += dt * (asleep_ ? 0.35F : 0.8F) * math::kTwoPi;
        if (breathe_ >= math::kTwoPi) {
            breathe_ -= math::kTwoPi;
        }
        spin_ += dt * 9.0F;
        if (spin_ >= math::kTwoPi) {
            spin_ -= math::kTwoPi;
        }
        squash_ += (0.0F - squash_) * math::Min(dt * 7.0F, 1.0F);

        Draw(now);
        (void)app_.renderer().Present(scene_);
    }

    void Step(float dt, uint64_t now) {
        float ax = 0.0F;
        float ay = 0.0F;
        const bool tilting = tilt_.calibrated() && !asleep_;
        if (tilting) {
            ax += tilt_.x() * kTiltAccel;
            ay += tilt_.y() * kTiltAccel;
        }
        if (touching_) {
            ax += (finger_x_ - x_) * 18.0F;
            ay += (finger_y_ - y_) * 18.0F;
        } else if (!tilting || (math::Abs(tilt_.x()) < 0.02F && math::Abs(tilt_.y()) < 0.02F)) {
            // No tilt: drift home to the middle, with a lazy hover.
            const float hover = math::Sin(breathe_) * 6.0F;
            ax += (width_ * 0.5F - x_) * 4.0F;
            ay += (height_ * 0.5F + hover - y_) * 4.0F;
        }
        if (now < giggle_until_us_) {
            ax += math::Sin(static_cast<float>(now % 1000000U) * 1e-6F * 40.0F) * 300.0F;
        }

        const float damping = touching_ ? 6.0F : 1.6F;
        vx_ += (ax - vx_ * damping) * dt;
        vy_ += (ay - vy_ * damping) * dt;
        x_ += vx_ * dt;
        y_ += vy_ * dt;

        const float r = radius_ * 1.05F;
        Bounce(x_, vx_, r, width_ - r, true);
        Bounce(y_, vy_, r, height_ - r, false);
    }

    void Bounce(float& position, float& velocity, float low, float high, bool horizontal) {
        float impact = 0.0F;
        if (position < low) {
            position = low;
            impact = -velocity;
        } else if (position > high) {
            position = high;
            impact = velocity;
        }
        if (impact <= 0.0F) {
            return;
        }
        velocity = -velocity * 0.45F;
        // Flatten against the wall it hit.
        const float amount = math::Min(impact / 1400.0F, 0.3F);
        squash_ = horizontal ? -amount : amount;
        if (impact > kBonkSpeed) {
            Sound(orb_pet_sfx::kBonk);
        }
    }

    void Draw(uint64_t now) {
        const Theme& theme = kThemes[theme_];
        const Color body = asleep_ ? Color::Mix(theme.body, kBackground, 170U) : theme.body;
        const float breathe = 1.0F + 0.03F * math::Sin(breathe_);
        // squash_ > 0: wide and short; < 0: tall and thin.
        const float w = radius_ * 2.0F * breathe * (1.0F + squash_);
        const float h = radius_ * 2.0F * breathe * (1.0F - squash_);

        for (uint32_t index = 0U; index < kGlowLayers; ++index) {
            const float grow = 1.0F + 0.14F * static_cast<float>(kGlowLayers - index);
            PlaceCircle(glow_[index], x_, y_, w * grow, h * grow);
            glow_[index].SetFillColor(body);
            glow_[index].SetOpacity(static_cast<uint8_t>((asleep_ ? 10U : 22U) + 18U * index));
        }
        PlaceCircle(body_, x_, y_, w, h);
        body_.SetFillColor(body);
        PlaceCircle(shade_, x_ - w * 0.08F, y_ - h * 0.1F, w * 0.72F, h * 0.68F);
        shade_.SetFillColor(theme.light);
        shade_.SetOpacity(asleep_ ? 40U : 90U);
        PlaceCircle(highlight_, x_ - w * 0.22F, y_ - h * 0.30F, w * 0.22F, h * 0.14F);
        highlight_.SetOpacity(asleep_ ? 40U : 120U);

        const bool dizzy = now < dizzy_until_us_;
        const bool giggling = now < giggle_until_us_;
        const float eye_dx = w * 0.20F;
        const float eye_y = y_ - h * 0.06F;

        // Where to look: the finger, else the way it is moving, else a slow wander.
        float look_x = math::Clamp(vx_ / 400.0F, -1.0F, 1.0F);
        float look_y = math::Clamp(vy_ / 400.0F, -1.0F, 1.0F);
        if (touching_) {
            const float dx = finger_x_ - x_;
            const float dy = finger_y_ - y_;
            const float len = math::Max(math::Sqrt(dx * dx + dy * dy), 1.0F);
            look_x = dx / len;
            look_y = dy / len;
        } else if (math::Abs(vx_) + math::Abs(vy_) < 30.0F) {
            look_x = math::Sin(breathe_ * 0.5F) * 0.6F;
            look_y = 0.0F;
        }

        float open = 1.0F;
        if (now - blink_started_us_ < kBlinkUs) {
            const float half = static_cast<float>(kBlinkUs) * 0.5F;
            open = math::Abs(static_cast<float>(now - blink_started_us_) - half) / half;
        }
        if (asleep_) {
            open = 0.0F;
        } else if (giggling) {
            open = 0.25F;  // happy squint
        }

        const float eye_w = w * 0.20F;
        const float eye_h = math::Max(h * 0.26F * open, 3.0F);
        for (uint32_t index = 0U; index < 2U; ++index) {
            const float side = index == 0U ? -1.0F : 1.0F;
            const float ex = x_ + side * eye_dx;
            PlaceCircle(eyes_[index], ex, eye_y, eye_w, eye_h);
            eyes_[index].SetFillColor(asleep_ ? Color::Mix(kEyeWhite, body, 90U) : kEyeWhite);

            float px = ex + look_x * eye_w * 0.22F;
            float py = eye_y + look_y * eye_h * 0.22F;
            if (dizzy) {
                const float a = spin_ * side;
                px = ex + math::Cos(a) * eye_w * 0.22F;
                py = eye_y + math::Sin(a) * eye_h * 0.22F;
            }
            const float pupil = eye_w * 0.5F;
            pupils_[index].SetVisible(open > 0.35F);
            PlaceCircle(pupils_[index], px, py, pupil, math::Min(pupil, eye_h * 0.8F));

            PlaceCircle(cheeks_[index], x_ + side * w * 0.30F, y_ + h * 0.14F, w * 0.14F, h * 0.08F);
            cheeks_[index].SetOpacity(giggling ? 170U : 70U);
        }

        // Mouth: a small smile pill, an "o" when dizzy, a tiny dot when asleep.
        float mouth_w = w * 0.16F;
        float mouth_h = h * 0.05F;
        if (dizzy) {
            mouth_w = w * 0.09F;
            mouth_h = h * 0.10F;
        } else if (giggling) {
            mouth_w = w * 0.20F;
            mouth_h = h * 0.10F;
        } else if (asleep_) {
            mouth_w = w * 0.05F;
            mouth_h = h * 0.03F;
        }
        PlaceCircle(mouth_, x_, y_ + h * 0.20F, mouth_w, mouth_h);

        if (asleep_) {
            const uint32_t step = static_cast<uint32_t>((now / (700U * kMs)) % 3U);
            static constexpr const char* kZ[] = {"z", "z Z", "z Z z"};
            zzz_.SetText(kZ[step]);
            zzz_.SetPosition({math::RoundToInt(x_ + w * 0.55F), math::RoundToInt(y_ - h * 0.65F)});
        } else {
            zzz_.SetText("");
        }
    }

    void Sound(std::span<const mp::ToneSpec> effect) { (void)tones_.Play(effect); }

    mp::Application& app_;
    mp::ToneSequencer<4U> tones_;
    mp::Scene scene_;
    mp::Timer frame_;
    mp::Accelerometer accelerometer_{};
    mp::TiltFilter tilt_{};
    mp::RoundedRectNode glow_[kGlowLayers];
    mp::RoundedRectNode body_;
    mp::RoundedRectNode shade_;
    mp::RoundedRectNode highlight_;
    mp::RoundedRectNode cheeks_[2];
    mp::RoundedRectNode eyes_[2];
    mp::RoundedRectNode pupils_[2];
    mp::RoundedRectNode mouth_;
    mp::LabelNode zzz_;

    float width_{};
    float height_{};
    float radius_{};
    float x_{};
    float y_{};
    float vx_{};
    float vy_{};
    float squash_{};
    float breathe_{};
    float spin_{};
    float finger_x_{};
    float finger_y_{};
    float shake_energy_{};
    mp::Vector3 last_accel_{};
    bool have_last_accel_{};
    bool touching_{};
    bool asleep_{};
    uint32_t theme_{};
    uint64_t last_us_{};
    uint64_t last_input_us_{};
    uint64_t dizzy_until_us_{};
    uint64_t giggle_until_us_{};
    uint64_t blink_started_us_{};
    uint64_t next_blink_us_{};
};

}  // namespace

int main() {
    micropixel::Application app;
    OrbPet pet(app);
    app.log().Info("Orb Pet ready");
    app.Run([&pet](const micropixel::Event& event) { return pet.Handle(event); });
    return 0;
}
