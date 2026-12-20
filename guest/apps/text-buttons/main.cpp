// SPDX-License-Identifier: Apache-2.0
//
// Text Buttons: two big buttons that each type a saved text, as a Bluetooth
// keyboard ("CGotchi"), into every computer paired with the Gotchi (up to
// two, for example a Mac mini and a MacBook at once).
//
// Controls: tap a button, or press VOL- for button 1 and VOL+ for button 2.
//
// The texts live on the Gotchi. Change them from either Mac with
// mac/textbuttons.py, which talks to this App over Wi-Fi (TCP port 7335,
// advertised as _cgotchi-text._tcp). Line protocol, one command per line:
//   GET                  -> "1\t<name>\t<text>", "2\t<name>\t<text>", "END"
//   SET <n> <text>       -> "OK"   (\n in the text is Enter, \t Tab, \\ a backslash)
//   NAME <n> <label>     -> "OK"
//   PRESS <n>            -> "OK"   (types it now, as if the button was tapped)
// Only US-keyboard ASCII is typed; other characters are skipped.
#include <stdint.h>

#include <array>
#include <optional>
#include <span>

#include "sdk/micropixel.hpp"
#include "text-buttons_sfx_profiles.hpp"

namespace {

using micropixel::Color;
using micropixel::Duration;
using micropixel::HidKeyUsage;
using micropixel::Point;
using micropixel::Rect;
using micropixel::SystemFont;

constexpr Color kBackground = Color::Rgb(14U, 16U, 22U);
constexpr Color kText = Color::Rgb(238U, 240U, 244U);
constexpr Color kMuted = Color::Rgb(150U, 158U, 172U);
constexpr Color kGood = Color::Rgb(72U, 200U, 120U);
constexpr Color kWarn = Color::Rgb(250U, 166U, 26U);
constexpr Color kActive = Color::Rgb(240U, 72U, 88U);
constexpr std::array<Color, 2U> kButtonColors{Color::Rgb(64U, 120U, 255U), Color::Rgb(150U, 90U, 240U)};

constexpr uint16_t kPort = 7335U;
constexpr uint32_t kButtonCount = 2U;
constexpr uint32_t kMaxText = 600U;
constexpr uint32_t kMaxName = 24U;
constexpr uint32_t kPreviewChars = 17U;
// One key report every tick: press, then release.
constexpr uint64_t kTypeTickMs = 12U;

constexpr std::array<const char*, kButtonCount> kDefaultNames{"Button 1", "Button 2"};
constexpr std::array<const char*, kButtonCount> kDefaultTexts{"Hello from CGotchi!", "Thanks, talk soon."};
constexpr std::array<const char*, kButtonCount> kTextKeys{"text1", "text2"};
constexpr std::array<const char*, kButtonCount> kNameKeys{"name1", "name2"};

uint32_t Length(const char* text) {
    uint32_t length = 0U;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

bool StartsWith(const char* text, const char* prefix) {
    for (; *prefix != '\0'; ++text, ++prefix) {
        if (*text != *prefix) {
            return false;
        }
    }
    return true;
}

// Fixed text buffer with NUL termination; the Guest has no libc strings.
template <uint32_t Capacity>
struct Text final {
    char data[Capacity + 1U]{};
    uint32_t length{};

    void Set(const char* text, uint32_t count) {
        length = 0U;
        for (uint32_t index = 0U; index < count && length < Capacity; ++index) {
            data[length++] = text[index];
        }
        data[length] = '\0';
    }
    void Set(const char* text) { Set(text, Length(text)); }
    void Append(char c) {
        if (length < Capacity) {
            data[length++] = c;
            data[length] = '\0';
        }
    }
    void Append(const char* text) {
        for (; *text != '\0'; ++text) {
            Append(*text);
        }
    }
    void AppendNumber(uint32_t value) {
        char digits[10];
        uint32_t count = 0U;
        do {
            digits[count++] = static_cast<char>('0' + value % 10U);
            value /= 10U;
        } while (value != 0U);
        while (count > 0U) {
            Append(digits[--count]);
        }
    }
};

struct KeyStroke final {
    uint8_t usage{};
    bool shift{};
};

// US layout. Returns usage 0 for characters a US keyboard cannot type.
KeyStroke StrokeFor(char c) {
    if (c >= 'a' && c <= 'z') {
        return {static_cast<uint8_t>(0x04U + (c - 'a')), false};
    }
    if (c >= 'A' && c <= 'Z') {
        return {static_cast<uint8_t>(0x04U + (c - 'A')), true};
    }
    if (c >= '1' && c <= '9') {
        return {static_cast<uint8_t>(0x1EU + (c - '1')), false};
    }
    switch (c) {
        case '0':
            return {0x27U, false};
        case '!':
            return {0x1EU, true};
        case '@':
            return {0x1FU, true};
        case '#':
            return {0x20U, true};
        case '$':
            return {0x21U, true};
        case '%':
            return {0x22U, true};
        case '^':
            return {0x23U, true};
        case '&':
            return {0x24U, true};
        case '*':
            return {0x25U, true};
        case '(':
            return {0x26U, true};
        case ')':
            return {0x27U, true};
        case '\n':
            return {0x28U, false};
        case '\t':
            return {0x2BU, false};
        case ' ':
            return {0x2CU, false};
        case '-':
            return {0x2DU, false};
        case '_':
            return {0x2DU, true};
        case '=':
            return {0x2EU, false};
        case '+':
            return {0x2EU, true};
        case '[':
            return {0x2FU, false};
        case '{':
            return {0x2FU, true};
        case ']':
            return {0x30U, false};
        case '}':
            return {0x30U, true};
        case '\\':
            return {0x31U, false};
        case '|':
            return {0x31U, true};
        case ';':
            return {0x33U, false};
        case ':':
            return {0x33U, true};
        case '\'':
            return {0x34U, false};
        case '"':
            return {0x34U, true};
        case '`':
            return {0x35U, false};
        case '~':
            return {0x35U, true};
        case ',':
            return {0x36U, false};
        case '<':
            return {0x36U, true};
        case '.':
            return {0x37U, false};
        case '>':
            return {0x37U, true};
        case '/':
            return {0x38U, false};
        case '?':
            return {0x38U, true};
        default:
            return {};
    }
}

class TextButtonsApp final {
   public:
    explicit TextButtonsApp(micropixel::Application& app)
        : app_(app),
          keyboard_(app.hid_keyboard()),
          network_(app.network()),
          storage_(app.storage()),
          tones_(app.audio()),
          info_(app.renderer().info()),
          scene_(app.renderer().CreateScene(kBackground).value()),
          poll_(app.timers().Every(Duration::Milliseconds(1000U)).value()) {
        LoadTexts();
        BuildUi();
        if (!keyboard_.Start()) {
            app_.log().Error("Bluetooth keyboard unavailable");
        }
        StartServer();
        Refresh();
    }

    micropixel::EventResult Handle(const micropixel::Event& event) {
        if (typing_timer_ && event.TimerFrom(*typing_timer_) != nullptr) {
            TypeTick();
        } else if (event.TimerFrom(poll_) != nullptr || event.type() == micropixel::EventType::kResume) {
            StartServer();
            Refresh();
        } else if (const auto* network = event.network()) {
            if (network->kind() == micropixel::NetworkEventKind::kReady) {
                OnSocketReady(network->socket());
            } else {
                StartServer();
                Refresh();
            }
        } else if (const auto* touch = event.touch()) {
            if (touch->phase() == micropixel::TouchPhase::kUp) {
                const auto button = ButtonAt(touch->position());
                if (button) {
                    Press(*button);
                }
            }
        } else if (const auto* key = event.key()) {
            if (key->phase() == micropixel::KeyPhase::kDown) {
                if (key->code() == micropixel::KeyCode::kLeft) {
                    Press(0U);
                } else if (key->code() == micropixel::KeyCode::kRight) {
                    Press(1U);
                }
            }
        } else if (event.type() == micropixel::EventType::kStop) {
            StopTyping();
        }
        return micropixel::EventResult::kContinue;
    }

   private:
    // ---- Texts ----

    void LoadTexts() {
        for (uint32_t index = 0U; index < kButtonCount; ++index) {
            Load(kTextKeys[index], texts_[index], kDefaultTexts[index]);
            Load(kNameKeys[index], names_[index], kDefaultNames[index]);
        }
    }

    template <uint32_t Capacity>
    void Load(const char* key, Text<Capacity>& text, const char* fallback) {
        uint8_t bytes[Capacity];
        const auto read = storage_.GetBytes(key, bytes, Capacity);
        if (read && *read > 0U) {
            text.Set(reinterpret_cast<const char*>(bytes), *read);
        } else {
            text.Set(fallback);
        }
    }

    template <uint32_t Capacity>
    void Save(const char* key, const Text<Capacity>& text) {
        if (!storage_.SetBytes(key, reinterpret_cast<const uint8_t*>(text.data), text.length)) {
            app_.log().Warning("could not save text");
        }
    }

    // ---- UI ----

    void BuildUi() {
        width_ = static_cast<int32_t>(info_.width());
        height_ = static_cast<int32_t>(info_.height());
        const int32_t margin = 8;
        (void)scene_.CreateLabel({margin, 6}, "Text Buttons", kText, SystemFont::kMedium).value();
        link_ = scene_.CreateLabel({width_ - 96, 8}, "PAIR", kWarn, SystemFont::kSmall).value();

        const int32_t top = 32;
        const int32_t button_width = (width_ - margin * 3) / 2;
        const int32_t button_height = height_ - top - 44;
        for (uint32_t index = 0U; index < kButtonCount; ++index) {
            const int32_t x = margin + static_cast<int32_t>(index) * (button_width + margin);
            buttons_[index] = Rect{x, top, button_width, button_height};
            micropixel::RoundedRectStyle style{};
            style.fill = kButtonColors[index];
            style.stroke = Color::Mix(Color::White(), kButtonColors[index], 90U);
            style.radius = 16U;
            style.stroke_width = 3U;
            shapes_[index] = scene_.CreateRoundedRect(buttons_[index], style).value();
            (void)scene_.CreateLabel({x + 10, top + 8}, index == 0U ? "1" : "2", Color::White(), SystemFont::kTitle)
                .value();
            name_labels_[index] =
                scene_.CreateLabel({x + 10, top + button_height / 2 - 14}, " ", Color::White(), SystemFont::kMedium)
                    .value();
            preview_labels_[0][index] =
                scene_.CreateLabel({x + 10, top + button_height - 44}, " ", kText, SystemFont::kSmall).value();
            preview_labels_[1][index] =
                scene_.CreateLabel({x + 10, top + button_height - 24}, " ", kText, SystemFont::kSmall).value();
        }
        hint_ = scene_.CreateLabel({margin, height_ - 36}, "Tap a button, or VOL- / VOL+", kMuted, SystemFont::kSmall)
                    .value();
        wifi_ = scene_.CreateLabel({margin, height_ - 18}, " ", kMuted, SystemFont::kSmall).value();
        ShowTexts();
    }

    void ShowTexts() {
        for (uint32_t index = 0U; index < kButtonCount; ++index) {
            name_labels_[index].SetText(names_[index].length > 0U ? names_[index].data : " ");
            // Two lines of the text; Enter and Tab show as spaces.
            const Text<kMaxText>& text = texts_[index];
            for (uint32_t line = 0U; line < 2U; ++line) {
                Text<kPreviewChars + 3U> preview;
                const uint32_t start = line * kPreviewChars;
                for (uint32_t at = start; at < text.length && at < start + kPreviewChars; ++at) {
                    const char c = text.data[at];
                    preview.Append(c == '\n' || c == '\t' ? ' ' : c);
                }
                if (line == 1U && text.length > start + kPreviewChars) {
                    preview.Append("...");
                }
                preview_labels_[line][index].SetText(preview.length > 0U ? preview.data : " ");
            }
        }
        PaintButtons();
    }

    void PaintButtons() {
        for (uint32_t index = 0U; index < kButtonCount; ++index) {
            const bool active = typing_ && typing_button_ == index;
            shapes_[index].SetFillColor(active ? kActive : kButtonColors[index]);
            shapes_[index].SetOpacity(typing_ && !active ? 120U : 255U);
        }
        Present();
    }

    [[nodiscard]] std::optional<uint32_t> ButtonAt(Point point) const {
        for (uint32_t index = 0U; index < kButtonCount; ++index) {
            const Rect& rect = buttons_[index];
            if (point.x >= rect.x && point.x < rect.x + rect.width && point.y >= rect.y &&
                point.y < rect.y + rect.height) {
                return index;
            }
        }
        return std::nullopt;
    }

    void Refresh() {
        const auto state = keyboard_.State();
        const bool available = state && state->available;
        connected_ = available && state->connected;
        link_.SetText(!available ? "NO BLE" : (connected_ ? "CONNECTED" : "PAIR: CGotchi"));
        link_.SetColor(connected_ ? kGood : kWarn);

        Text<48> line;
        const auto net = network_.State();
        if (net && net->station_connected) {
            const uint32_t address = net->station_address;  // Network byte order.
            line.Append("Edit texts from Mac: ");
            for (uint32_t octet = 0U; octet < 4U; ++octet) {
                line.AppendNumber((address >> (octet * 8U)) & 0xFFU);
                if (octet < 3U) {
                    line.Append('.');
                }
            }
        } else {
            line.Append("Join Wi-Fi to edit texts from Mac");
        }
        wifi_.SetText(line.data);
        Present();
    }

    // ---- Typing ----

    void Press(uint32_t button) {
        if (typing_) {
            return;
        }
        if (!connected_ || texts_[button].length == 0U) {
            Sound(text_buttons_sfx::kFail);
            return;
        }
        auto timer = app_.timers().Every(Duration::Milliseconds(kTypeTickMs));
        if (!timer) {
            Sound(text_buttons_sfx::kFail);
            return;
        }
        typing_timer_.emplace(static_cast<micropixel::Timer&&>(*timer));
        typing_ = true;
        typing_button_ = button;
        typing_at_ = 0U;
        key_down_ = false;
        Sound(text_buttons_sfx::kPress);
        PaintButtons();
    }

    // Alternates press and release reports, one per tick, so each character
    // reaches both computers as its own key stroke.
    void TypeTick() {
        if (key_down_) {
            key_down_ = false;
            if (!Send(held_.usage, false) || (held_.shift && !Send(0xE1U, false))) {
                return Fail();
            }
            return;
        }
        const Text<kMaxText>& text = texts_[typing_button_];
        KeyStroke stroke{};
        while (typing_at_ < text.length && stroke.usage == 0U) {
            stroke = StrokeFor(text.data[typing_at_++]);
        }
        if (stroke.usage == 0U) {
            StopTyping();
            Sound(text_buttons_sfx::kRelease);
            return;
        }
        if ((stroke.shift && !Send(0xE1U, true)) || !Send(stroke.usage, true)) {
            return Fail();
        }
        held_ = stroke;
        key_down_ = true;
    }

    bool Send(uint8_t usage, bool pressed) {
        return static_cast<bool>(keyboard_.Key(static_cast<HidKeyUsage>(usage), pressed));
    }

    void Fail() {
        app_.log().Warning("text was not delivered");
        Sound(text_buttons_sfx::kFail);
        StopTyping();
    }

    void StopTyping() {
        if (key_down_) {
            (void)Send(held_.usage, false);
            if (held_.shift) {
                (void)Send(0xE1U, false);
            }
            key_down_ = false;
        }
        typing_timer_.reset();
        typing_ = false;
        PaintButtons();
    }

    // ---- Network ----

    void StartServer() {
        if (listener_ != 0U) {
            return;
        }
        const auto net = network_.State();
        if (!net || !net->station_connected) {
            return;
        }
        auto listener = network_.Listen(kPort);
        if (!listener) {
            app_.log().Error("cannot listen on port 7335");
            return;
        }
        listener_ = *listener;
        // Lets textbuttons.py find the Gotchi without typing its address.
        (void)network_.Advertise("_cgotchi-text", "CGotchi Text Buttons", kPort, nullptr, 0U);
        app_.log().Info("Text Buttons listening on port 7335");
    }

    void OnSocketReady(uint32_t socket) {
        if (socket == listener_ && listener_ != 0U) {
            for (;;) {
                auto accepted = network_.Accept(listener_);
                if (!accepted) {
                    break;
                }
                // One editor at a time; the newest wins.
                if (client_ != 0U) {
                    (void)network_.Close(client_);
                }
                client_ = accepted->socket;
                line_.length = 0U;
            }
        } else if (socket == client_ && client_ != 0U) {
            ReadClient();
        }
    }

    void ReadClient() {
        uint8_t buffer[512];
        for (;;) {
            auto received = network_.Receive(client_, buffer, sizeof(buffer));
            if (!received) {
                if (received.error().code() != micropixel::ErrorCode::kWouldBlock) {
                    DropClient();
                }
                return;
            }
            if (received->closed) {
                DropClient();
                return;
            }
            for (uint32_t index = 0U; index < received->length; ++index) {
                const char c = static_cast<char>(buffer[index]);
                if (c == '\n') {
                    OnLine(line_.data);
                    line_.Set("");
                } else if (c != '\r') {
                    line_.Append(c);
                }
            }
        }
    }

    void DropClient() {
        (void)network_.Close(client_);
        client_ = 0U;
        line_.Set("");
    }

    void Reply(const char* text) {
        if (client_ == 0U) {
            return;
        }
        // Replies are short; a partial send is dropped rather than queued.
        (void)network_.Send(client_, text, Length(text));
    }

    // "<n> rest": returns the button index and points `rest` past the space.
    static std::optional<uint32_t> ParseButton(const char* args, const char*& rest) {
        if ((args[0] != '1' && args[0] != '2') || (args[1] != ' ' && args[1] != '\0')) {
            return std::nullopt;
        }
        rest = args[1] == ' ' ? args + 2 : args + 1;
        return static_cast<uint32_t>(args[0] - '1');
    }

    // Turns \n, \t and \\ escapes into the characters they stand for.
    template <uint32_t Capacity>
    static void Unescape(const char* source, Text<Capacity>& out) {
        out.Set("");
        for (; *source != '\0'; ++source) {
            if (*source == '\\' && source[1] != '\0') {
                ++source;
                out.Append(*source == 'n' ? '\n' : (*source == 't' ? '\t' : *source));
            } else {
                out.Append(*source);
            }
        }
    }

    void OnLine(const char* line) {
        const char* rest = nullptr;
        if (StartsWith(line, "GET")) {
            Text<kMaxText * 2U + kMaxName + 8U> out;
            for (uint32_t index = 0U; index < kButtonCount; ++index) {
                out.Set("");
                out.AppendNumber(index + 1U);
                out.Append('\t');
                out.Append(names_[index].data);
                out.Append('\t');
                for (uint32_t at = 0U; at < texts_[index].length; ++at) {
                    const char c = texts_[index].data[at];
                    if (c == '\n') {
                        out.Append("\\n");
                    } else if (c == '\t') {
                        out.Append("\\t");
                    } else if (c == '\\') {
                        out.Append("\\\\");
                    } else {
                        out.Append(c);
                    }
                }
                out.Append('\n');
                Reply(out.data);
            }
            Reply("END\n");
        } else if (StartsWith(line, "SET ")) {
            const auto button = ParseButton(line + 4, rest);
            if (!button || typing_) {
                Reply(typing_ ? "ERR busy\n" : "ERR use: SET 1 <text>\n");
                return;
            }
            Unescape(rest, texts_[*button]);
            Save(kTextKeys[*button], texts_[*button]);
            ShowTexts();
            Sound(text_buttons_sfx::kRelease);
            Reply("OK\n");
        } else if (StartsWith(line, "NAME ")) {
            const auto button = ParseButton(line + 5, rest);
            if (!button) {
                Reply("ERR use: NAME 1 <label>\n");
                return;
            }
            names_[*button].Set(rest);
            Save(kNameKeys[*button], names_[*button]);
            ShowTexts();
            Reply("OK\n");
        } else if (StartsWith(line, "PRESS ")) {
            const auto button = ParseButton(line + 6, rest);
            if (!button || !connected_) {
                Reply(connected_ ? "ERR use: PRESS 1\n" : "ERR keyboard not connected\n");
                return;
            }
            Press(*button);
            Reply("OK\n");
        } else if (line[0] != '\0') {
            Reply("ERR unknown command\n");
        }
    }

    void Sound(std::span<const micropixel::ToneSpec> effect) { (void)tones_.Play(effect); }

    void Present() { (void)app_.renderer().Present(scene_); }

    micropixel::Application& app_;
    micropixel::HidKeyboard keyboard_;
    micropixel::Network network_;
    micropixel::KVStore storage_;
    micropixel::ToneSequencer<2U> tones_;
    micropixel::RendererInfo info_;
    micropixel::Scene scene_;
    micropixel::Timer poll_;
    std::optional<micropixel::Timer> typing_timer_;
    micropixel::LabelNode link_;
    micropixel::LabelNode hint_;
    micropixel::LabelNode wifi_;
    std::array<micropixel::RoundedRectNode, kButtonCount> shapes_{};
    std::array<micropixel::LabelNode, kButtonCount> name_labels_{};
    std::array<std::array<micropixel::LabelNode, kButtonCount>, 2U> preview_labels_{};
    std::array<Rect, kButtonCount> buttons_{};
    std::array<Text<kMaxText>, kButtonCount> texts_{};
    std::array<Text<kMaxName>, kButtonCount> names_{};
    Text<kMaxText * 2U + 16U> line_;
    int32_t width_{};
    int32_t height_{};
    uint32_t listener_{};
    uint32_t client_{};
    bool connected_{};
    bool typing_{};
    uint32_t typing_button_{};
    uint32_t typing_at_{};
    bool key_down_{};
    KeyStroke held_{};
};

}  // namespace

int main() {
    micropixel::Application app;
    TextButtonsApp text_buttons(app);
    app.log().Info("Text Buttons ready");
    app.Run([&text_buttons](const micropixel::Event& event) { return text_buttons.Handle(event); });
    return 0;
}
