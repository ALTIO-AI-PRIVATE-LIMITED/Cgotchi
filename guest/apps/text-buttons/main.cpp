// SPDX-License-Identifier: Apache-2.0
//
// Text Buttons: big buttons (two by default, up to six) that each type a saved text, as a Bluetooth
// keyboard ("CGotchi"), into every computer paired with the Gotchi (up to
// two, for example a Mac mini and a MacBook at once).
//
// Controls: tap a button, or press VOL- for button 1 and VOL+ for button 2.
// Each press types the text and then presses Enter.
//
// The texts live on the Gotchi. Change them from either Mac with
// mac/textbuttons.py, which talks to this App over Wi-Fi (TCP port 7335,
// advertised as _cgotchi-text._tcp). Line protocol, one command per line:
//   GET                  -> "<n>\t<name>\t<text>" per button, then "END"
//   COUNT <n>            -> "OK"   (1..6 buttons; texts of removed buttons are kept)
//   SET <n> <text>       -> "OK"   (\n in the text is Enter, \t Tab, \\ a backslash)
//   NAME <n> <label>     -> "OK"
//   PRESS <n>            -> "OK"   (types it now, as if the button was tapped)
//   FORGET               -> "OK"   (forgets every paired computer)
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
constexpr std::array<Color, 6U> kButtonColors{Color::Rgb(64U, 120U, 255U), Color::Rgb(150U, 90U, 240U),
                                              Color::Rgb(0U, 160U, 150U),  Color::Rgb(236U, 120U, 40U),
                                              Color::Rgb(220U, 70U, 150U), Color::Rgb(60U, 170U, 80U)};

constexpr uint16_t kPort = 7335U;
constexpr uint32_t kMaxButtons = 6U;
constexpr uint32_t kDefaultCount = 2U;
constexpr uint32_t kMaxText = 600U;
constexpr uint32_t kMaxName = 24U;
constexpr uint32_t kMaxPreviewChars = 40U;
// One key report every tick: press, then release.
constexpr uint64_t kTypeTickMs = 12U;

constexpr std::array<const char*, kMaxButtons> kDefaultNames{"Button 1", "Button 2", "Button 3",
                                                             "Button 4", "Button 5", "Button 6"};
constexpr std::array<const char*, kMaxButtons> kDefaultTexts{"Hello from CGotchi!", "Thanks, talk soon.", "", "", "",
                                                             ""};
constexpr std::array<const char*, kMaxButtons> kTextKeys{"text1", "text2", "text3", "text4", "text5", "text6"};
constexpr std::array<const char*, kMaxButtons> kNameKeys{"name1", "name2", "name3", "name4", "name5", "name6"};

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

constexpr int32_t kMargin = 8;

// One on-screen button; hidden when it is past the current count.
struct Cell final {
    micropixel::ContainerNode box;
    micropixel::RoundedRectNode shape;
    micropixel::LabelNode number;
    micropixel::LabelNode name;
    std::array<micropixel::LabelNode, 2U> preview{};
    Rect rect{};
};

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
        count_ = storage_.GetU32Or("count", kDefaultCount);
        if (count_ < 1U || count_ > kMaxButtons) {
            count_ = kDefaultCount;
        }
        for (uint32_t index = 0U; index < kMaxButtons; ++index) {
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
        (void)scene_.CreateLabel({kMargin, 6}, "Text Buttons", kText, SystemFont::kMedium).value();
        link_ = scene_.CreateLabel({width_ - 96, 8}, "PAIR", kWarn, SystemFont::kSmall).value();
        const auto sample = app_.renderer().MeasureText("abcdefghijklmnopqrstuvwxyz", SystemFont::kSmall);
        char_width_ = sample && sample->width > 0U ? static_cast<int32_t>(sample->width) / 26 + 1 : 8;

        for (uint32_t index = 0U; index < kMaxButtons; ++index) {
            Cell& cell = cells_[index];
            cell.box = scene_.CreateContainer().value();
            micropixel::RoundedRectStyle style{};
            style.fill = kButtonColors[index];
            style.stroke = Color::Mix(Color::White(), kButtonColors[index], 90U);
            style.radius = 14U;
            style.stroke_width = 3U;
            cell.shape = cell.box.CreateRoundedRect({0, 0, 10, 10}, style).value();
            const char number[2] = {static_cast<char>('1' + index), '\0'};
            cell.number = cell.box.CreateLabel({8, 6}, number, Color::White(), SystemFont::kTitle).value();
            cell.name = cell.box.CreateLabel({8, 40}, " ", Color::White(), SystemFont::kMedium).value();
            cell.preview[0] = cell.box.CreateLabel({8, 60}, " ", kText, SystemFont::kSmall).value();
            cell.preview[1] = cell.box.CreateLabel({8, 78}, " ", kText, SystemFont::kSmall).value();
        }
        hint_ = scene_.CreateLabel({kMargin, height_ - 36}, "Tap a button, or VOL- / VOL+", kMuted, SystemFont::kSmall)
                    .value();
        wifi_ = scene_.CreateLabel({kMargin, height_ - 18}, " ", kMuted, SystemFont::kSmall).value();
        Layout();
    }

    // Grid for the current count: 1-2 side by side, 3-4 in 2x2, 5-6 in 3x2.
    void Layout() {
        const uint32_t columns = count_ <= 2U ? count_ : (count_ <= 4U ? 2U : 3U);
        const uint32_t rows = (count_ + columns - 1U) / columns;
        const int32_t top = 30;
        const int32_t area_height = height_ - top - 42;
        const int32_t cell_width = (width_ - kMargin * static_cast<int32_t>(columns + 1U)) / static_cast<int32_t>(columns);
        const int32_t cell_height =
            (area_height - kMargin * static_cast<int32_t>(rows - 1U)) / static_cast<int32_t>(rows);
        const bool small = rows > 1U;
        for (uint32_t index = 0U; index < kMaxButtons; ++index) {
            Cell& cell = cells_[index];
            if (index >= count_) {
                cell.box.SetVisible(false);
                cell.rect = {};
                continue;
            }
            const int32_t x = kMargin + static_cast<int32_t>(index % columns) * (cell_width + kMargin);
            const int32_t y = top + static_cast<int32_t>(index / columns) * (cell_height + kMargin);
            cell.rect = Rect{x, y, cell_width, cell_height};
            cell.box.SetVisible(true);
            cell.box.SetTranslation({x, y});
            cell.shape.SetRect({0, 0, cell_width, cell_height});
            cell.number.SetFont(small ? SystemFont::kMedium : SystemFont::kTitle);
            cell.number.SetPosition({8, small ? 4 : 8});
            cell.name.SetFont(small ? SystemFont::kSmall : SystemFont::kMedium);
            cell.name.SetPosition(small ? Point{30, 6} : Point{10, cell_height / 2 - 14});
            cell.preview[0].SetPosition({8, small ? cell_height - 40 : cell_height - 44});
            cell.preview[1].SetPosition({8, small ? cell_height - 22 : cell_height - 24});
        }
        preview_chars_ = static_cast<uint32_t>((cell_width - 16) / char_width_);
        if (preview_chars_ > kMaxPreviewChars) {
            preview_chars_ = kMaxPreviewChars;
        }
        ShowTexts();
    }

    // Takes up to `limit` characters from `text` at `at`, breaking after the
    // last space when the line is full, so words are not cut in half.
    static uint32_t TakeLine(const char* text, uint32_t length, uint32_t at, uint32_t limit, Text<kMaxPreviewChars + 3U>& out) {
        out.Set("");
        while (at < length && text[at] == ' ') {
            ++at;
        }
        uint32_t end = at + limit < length ? at + limit : length;
        if (end < length && text[end] != ' ') {
            uint32_t space = end;
            while (space > at && text[space] != ' ') {
                --space;
            }
            if (space > at) {
                end = space;
            }
        }
        for (uint32_t index = at; index < end; ++index) {
            const char c = text[index];
            out.Append(c == '\n' || c == '\t' ? ' ' : c);
        }
        return end;
    }

    void ShowTexts() {
        for (uint32_t index = 0U; index < count_; ++index) {
            Cell& cell = cells_[index];
            cell.name.SetText(names_[index].length > 0U ? names_[index].data : " ");
            const Text<kMaxText>& text = texts_[index];
            Text<kMaxPreviewChars + 3U> line;
            uint32_t at = TakeLine(text.data, text.length, 0U, preview_chars_, line);
            cell.preview[0].SetText(line.length > 0U ? line.data : (text.length == 0U ? "(empty)" : " "));
            const uint32_t room = preview_chars_ > 3U ? preview_chars_ - 3U : preview_chars_;
            const uint32_t next = TakeLine(text.data, text.length, at, room, line);
            if (next < text.length) {
                line.Append("...");
            }
            cell.preview[1].SetText(line.length > 0U ? line.data : " ");
        }
        PaintButtons();
    }

    void PaintButtons() {
        for (uint32_t index = 0U; index < count_; ++index) {
            const bool active = typing_ && typing_button_ == index;
            cells_[index].shape.SetFillColor(active ? kActive : kButtonColors[index]);
            cells_[index].shape.SetOpacity(typing_ && !active ? 120U : 255U);
        }
        Present();
    }

    [[nodiscard]] std::optional<uint32_t> ButtonAt(Point point) const {
        for (uint32_t index = 0U; index < count_; ++index) {
            const Rect& rect = cells_[index].rect;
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
        if (button >= count_ || !connected_ || texts_[button].length == 0U) {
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
        // Every press ends with Enter, unless the text already ends with one.
        const Text<kMaxText>& text = texts_[button];
        enter_pending_ = text.length == 0U || text.data[text.length - 1U] != '\n';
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
        if (stroke.usage == 0U && enter_pending_) {
            enter_pending_ = false;
            stroke = StrokeFor('\n');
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
    [[nodiscard]] std::optional<uint32_t> ParseButton(const char* args, const char*& rest) const {
        if (args[0] < '1' || args[0] > static_cast<char>('0' + count_) || (args[1] != ' ' && args[1] != '\0')) {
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
            for (uint32_t index = 0U; index < count_; ++index) {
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
        } else if (StartsWith(line, "COUNT ")) {
            const char c = line[6];
            if (c < '1' || c > static_cast<char>('0' + kMaxButtons) || line[7] != '\0' || typing_) {
                Reply(typing_ ? "ERR busy\n" : "ERR use: COUNT 1..6\n");
                return;
            }
            count_ = static_cast<uint32_t>(c - '0');
            if (!storage_.SetU32("count", count_)) {
                app_.log().Warning("could not save button count");
            }
            Layout();
            Reply("OK\n");
        } else if (StartsWith(line, "SET ")) {
            const auto button = ParseButton(line + 4, rest);
            if (!button || typing_) {
                Reply(typing_ ? "ERR busy\n" : "ERR use: SET <button> <text>\n");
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
                Reply("ERR use: NAME <button> <label>\n");
                return;
            }
            names_[*button].Set(rest);
            Save(kNameKeys[*button], names_[*button]);
            ShowTexts();
            Reply("OK\n");
        } else if (StartsWith(line, "PRESS ")) {
            const auto button = ParseButton(line + 6, rest);
            if (!button || !connected_) {
                Reply(connected_ ? "ERR use: PRESS <button>\n" : "ERR keyboard not connected\n");
                return;
            }
            Press(*button);
            Reply("OK\n");
        } else if (StartsWith(line, "FORGET") && line[6] == '\0') {
            // Drops every saved pairing so the Macs can pair again from scratch.
            Reply(keyboard_.ForgetBonds() ? "OK\n" : "ERR could not forget pairings\n");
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
    std::array<Cell, kMaxButtons> cells_{};
    std::array<Text<kMaxText>, kMaxButtons> texts_{};
    std::array<Text<kMaxName>, kMaxButtons> names_{};
    uint32_t count_{kDefaultCount};
    uint32_t preview_chars_{16U};
    int32_t char_width_{8};
    Text<kMaxText * 2U + 16U> line_;
    int32_t width_{};
    int32_t height_{};
    uint32_t listener_{};
    uint32_t client_{};
    bool connected_{};
    bool typing_{};
    uint32_t typing_button_{};
    uint32_t typing_at_{};
    bool enter_pending_{};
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
