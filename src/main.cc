// Welcome (#41): after a person's first sign-in, a few pages to set the desktop up their
// way: their name and keyboard, Wi-Fi, light or dark and a wallpaper, their picture,
// privacy, the taskbar, and the shortcuts worth knowing. Every page can be skipped, and
// everything chosen goes through the services Settings uses, so it can be changed there
// later. Seen once: the shell opens it while "welcome.done" is unset, and it sets it.
// Settings > System > "Run the welcome again" opens it again ("--open again").
#include "flow.h"
#include "shared/icons.h"
#include "shared/protocol.h"
#include "xkit/application.h"
#include "xkit/translator.h"
#include "xkit/file_dialog.h"
#include "xkit/overlay.h"
#include "xkit/sign_in.h"
#include "xkit/widget.h"
#include "xrender/image_decoder.h"
#include <climits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sys/sysctl.h>

using namespace fbx::xkit;
using namespace fbx::shared;
using W = std::shared_ptr<Widget>;
using Widgets = std::vector<W>;

namespace {

XBusClient* g_bus = nullptr;

template <typename T>
void call(const char* service, auto op, const T& payload, std::function<void(const XBusMessage&)> then = nullptr) {
    if (!g_bus) return;
    g_bus->Call(std::string("com.freebsdx.") + service, static_cast<uint32_t>(op),
                {reinterpret_cast<const uint8_t*>(&payload), sizeof(payload)},
                then ? XBusClient::ResponseCallback([then = std::move(then)](const XBusMessage& m) { then(m); })
                     : XBusClient::ResponseCallback(nullptr));
}
template <typename T> T as(const XBusMessage& m) { T t{}; std::memcpy(&t, m.payload_, std::min(sizeof(t), sizeof(m.payload_))); return t; }
template <size_t N> void put(char (&to)[N], const std::string& s) { std::memset(to, 0, N); std::memcpy(to, s.data(), std::min(s.size(), N - 1)); }
template <size_t N> std::string str(const char (&s)[N]) { return std::string(s, ::strnlen(s, N)); }
// "Step 3 of 7", in the desktop's language.
std::string stepShown(welcome::Page p) {
    return fbx::xkit::trf("Step {0} of {1}", {std::to_string(welcome::indexOf(p) + 1), std::to_string(welcome::kCount)});
}
bool is(const XBusMessage& m, const char* service, auto op) {
    return std::strcmp(m.service_name_, (std::string("com.freebsdx.") + service).c_str()) == 0 && m.opcode_ == static_cast<uint32_t>(op);
}

void setConfig(const std::string& key, const std::string& value) {
    ConfigValue kv{};
    put(kv.key_, key);
    put(kv.value_, value);
    call("Configuration", 0x02, kv);
}
void askConfig(const std::string& key, std::function<void(std::string)> then) {
    char k[32]{};
    put(k, key);
    call("Configuration", 0x01, k, [then = std::move(then)](const XBusMessage& m) {
        const char* v = reinterpret_cast<const char*>(m.payload_);
        then(std::string(v, ::strnlen(v, sizeof(ConfigValue{}.value_) - 1)));
    });
}

// ── Looks ────────────────────────────────────────────────────────────────────

// By role: Welcome changes the theme as it goes, and these follow it.
constexpr ThemeRole dim() { return ThemeRole::TextSecondary; }
constexpr ThemeRole card() { return ThemeRole::Surface; }

std::shared_ptr<TextWidget> text(const std::string& s, float size, bool faint = false, uint16_t weight = 400) {
    auto t = std::make_shared<TextWidget>(s, size);
    if (faint) t->setColor(dim());
    if (weight != 400) t->setFontWeight(weight);
    return t;
}
std::shared_ptr<FlexRow> row(Widgets w, float gap = 10) {
    auto r = std::make_shared<FlexRow>(std::move(w));
    r->setGap(gap);
    r->setCrossAxisAlignment(CrossAxisAlignment::Center);
    return r;
}
std::shared_ptr<FlexColumn> column(Widgets w, float gap = 8) {
    auto c = std::make_shared<FlexColumn>(std::move(w));
    c->setGap(gap);
    c->setCrossAxisAlignment(CrossAxisAlignment::Stretch);
    return c;
}
W push() { return std::make_shared<Spacer>(1, 1, true); }
std::shared_ptr<ButtonWidget> button(const std::string& label, std::function<void()> on, bool main = false) {
    auto b = std::make_shared<ButtonWidget>(fbx::xkit::tr(label), std::move(on));
    b->setPadding(10);
    if (main) {
        b->setBackgroundColor(ThemeRole::AccentFill);
        b->setColor(ThemeRole::OnAccent);
    }
    b->setAccessibilityLabel(fbx::xkit::tr(label));
    return b;
}
// A row in a card: what it is, a line saying more, and its control at the right.
W setting(const std::string& title, const std::string& more, W control) {
    auto words = column({text(fbx::xkit::tr(title), textSize(TextRole::Subtitle))}, 2);   // (in the desktop's language)
    if (!more.empty()) words->addChild(text(fbx::xkit::tr(more), textSize(TextRole::Body), true));
    words->setFlexGrow(1.0f);
    auto r = row({words, std::move(control)}, 16);
    r->setPadding(14);
    r->setBackgroundColor(card());
    r->setBorderRadius(radius::card);
    return r;
}
std::shared_ptr<SwitchWidget> toggle(bool on, const std::string& label, std::function<void(bool)> changed) {
    auto s = std::make_shared<SwitchWidget>(on, std::move(changed));
    s->setAccessibilityLabel(fbx::xkit::tr(label));
    return s;
}

// ── The built-in pictures (read before the sandbox: in it no path opens) ─────

struct Face { std::string name, path; std::vector<uint8_t> px; uint32_t w = 0, h = 0; };

std::vector<Face> loadFaces() {
    std::vector<std::string> places;
    char self[PATH_MAX] = {};
    size_t len = sizeof(self) - 1;
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    if (::sysctl(mib, 4, self, &len, nullptr, 0) == 0)
        places.push_back(std::filesystem::path(self).parent_path().string() + "/../share/freebsdx/faces");
    places.push_back("/usr/local/share/freebsdx/faces");
    places.push_back("core/xserver/data/faces");               // (run from the source tree)
    places.push_back("../core/xserver/data/faces");
    std::vector<Face> faces;
    for (const auto& p : places) {
        std::error_code ec;
        if (!std::filesystem::exists(p + "/cat.png", ec)) continue;
        const std::string folder = std::filesystem::weakly_canonical(p, ec).string();
        for (const char* n : {"cat", "cup", "flower", "mountain", "rocket", "tree"}) {
            const std::string path = folder + "/" + n + ".png";
            std::ifstream f(path, std::ios::binary);
            const std::string bytes((std::istreambuf_iterator<char>(f)), {});
            auto d = fbx::xrender::ImageDecoder::decodeBytes(bytes);
            if (!d || d->width_ == 0) continue;
            faces.push_back({n, path, std::move(d->pixels_), d->width_, d->height_});
        }
        break;
    }
    return faces;
}

// ── The app ──────────────────────────────────────────────────────────────────

class Welcome {
public:
    explicit Welcome(std::vector<Face> faces) : faces_(std::move(faces)) {}

    W build() {
        step_ = text("", textSize(TextRole::Body), true);
        title_ = text("", textSize(TextRole::Display), false, 600);
        skip_all_ = button("Skip setup", [this] { finish(); });
        auto top = row({step_, push(), skip_all_});
        body_ = std::make_shared<FlexColumn>();
        body_->setGap(12);
        body_->setCrossAxisAlignment(CrossAxisAlignment::Stretch);
        auto scroll = std::make_shared<ScrollViewWidget>(body_);
        scroll->setFlexGrow(1.0f);
        back_ = button("Back", [this] { go(welcome::back(page_)); });
        skip_ = button("Skip", [this] { go(welcome::next(page_)); });
        next_ = button("Next", [this] { leave(); go(welcome::next(page_)); }, true);
        auto foot = row({back_, push(), skip_, next_});
        auto inside = column({top, title_, scroll, foot}, 16);
        inside->setPadding(32);
        inside->setFlexGrow(1.0f);
        inside_ = inside;
        root_ = column({inside}, 0);
        fit(1200);
        show();
        return root_;
    }

    void start(XBusClient& bus, bool again) {
        g_bus = &bus;
        XApplication::setTitle(fbx::xkit::tr("Welcome"));
        // Seen: whatever happens next (closed, finished, skipped) it doesn't open by itself again.
        if (!again) setConfig(welcome::kDoneKey, "1");
        bus.OnBroadcast([this](const XBusMessage& m) { heard(m); });
        call("Accounts", AccountsOpcode::Me, 0u, [this](const XBusMessage& m) {
            me_ = as<AccountPerson>(m);
            if (name_ && name_->text().empty()) name_->setText(str(me_.full_name_));
            if (page_ == welcome::Page::Picture) show();
            XApplication::requestFrame();
        });
        call("Keymap", KeymapOpcode::GetLayout, 0u, [this](const XBusMessage& m) {
            const auto k = as<KeymapRequest>(m);
            layout_ = welcome::layoutIndex(str(k.layout_), str(k.variant_));
            if (layouts_) layouts_->setSelected(layout_);
            XApplication::requestFrame();
        });
        askConfig("taskbar.weather", [this](std::string v) { weather_button_ = v != "0"; });
        readPins(0);
        askConfig("shell.tiles", [this](std::string v) {
            if (v.empty()) return;                                   // (the shell's first ten)
            tiles_.clear();
            welcome::addPiece(tiles_, v);
        });
        dark_ = ThemeManager::getInstance().isDarkMode();
        XApplication::setOnResize([this](int w, int) { fit(w); });
        int w = 0, h = 0;
        XApplication::windowSize(w, h);
        if (w > 0) fit(w);
        XApplication::setOnFrame([this] {
            // Light or dark chosen: the colours set by hand follow (the rest restyle themselves).
            const bool dark = ThemeManager::getInstance().isDarkMode();
            if (dark != dark_) { dark_ = dark; show(); }
        });
    }

    // What's pinned now, a piece at a time (as the shell keeps them).
    void readPins(size_t i) {
        askConfig(welcome::pieceKey("shell.pinned", i), [this, i](std::string v) {
            welcome::addPiece(pins_, v);
            if (!v.empty() && i + 1 < welcome::kMostPieces) readPins(i + 1);
        });
    }

    // A column as wide as reads well (760), in the middle of a wider window.
    void fit(int window_w) {
        const float side = std::max(0.0f, (static_cast<float>(window_w) - 760.0f) / 2.0f);
        inside_->setMargin(0, side, 0, side);
        XApplication::requestFrame();
    }

    bool key(const InputMessage& e) {
        if (e.type_ != InputEventType::KeyPress || e.value_b_ == 0) return false;
        if (OverlayManager::topmostInteractive(OverlayManager::instance().overlays()) >= 0) return false;   // (a list that's open: Esc closes that)
        if (e.value_a_ == 1) { finish(); return true; }                      // Esc: as Skip setup
        return false;
    }

private:
    // ── Going from page to page ──────────────────────────────────────────────
    void go(welcome::Page p) {
        page_ = p;
        show();
        XApplication::announce(fbx::xkit::tr(welcome::titleOf(p)) + ", " + stepShown(p));
    }

    void show() {
        if (!body_) return;
        step_->setText(stepShown(page_));
        step_->setColor(dim());
        title_->setText(fbx::xkit::tr(welcome::titleOf(page_)));
        body_->clearChildren();
        switch (page_) {
        case welcome::Page::Hello:   hello(); break;
        case welcome::Page::Network: network(); break;
        case welcome::Page::Look:    look(); break;
        case welcome::Page::Picture: picture(); break;
        case welcome::Page::Privacy: privacy(); break;
        case welcome::Page::Taskbar: taskbar(); break;
        case welcome::Page::Done:    done(); break;
        }
        back_->setVisibility(!welcome::first(page_));
        skip_->setVisibility(!welcome::last(page_));
        skip_all_->setVisibility(!welcome::last(page_));
        next_->setText(fbx::xkit::tr(welcome::last(page_) ? "Get going" : "Next"));
        next_->setAccessibilityLabel(fbx::xkit::tr(welcome::last(page_) ? "Get going" : "Next"));
        next_->setOnPressed(welcome::last(page_) ? std::function<void()>([this] { finish(); })
                                                 : std::function<void()>([this] { leave(); go(welcome::next(page_)); }));
        next_->setBackgroundColor(ThemeRole::AccentFill);
        next_->setColor(ThemeRole::OnAccent);
        XApplication::requestFrame();
    }

    // What Next keeps of the page being left (the rest is kept as it's changed).
    void leave() {
        if (page_ == welcome::Page::Hello && name_) {
            const std::string name = welcome::cleanName(name_->text());
            if (!name.empty() && name != str(me_.full_name_)) {
                AccountNameRequest r{};
                put(r.full_name_, name);
                call("Accounts", AccountsOpcode::SetName, r);
                put(me_.full_name_, name);
            }
        }
        if (page_ == welcome::Page::Taskbar && std::exchange(taskbar_touched_, false)) {
            // (Only what was changed here: the rest of them as they were, in their order.)
            setConfig("taskbar.weather", weather_button_ ? "1" : "0");
            auto pieces = welcome::pieces(pins_, sizeof(ConfigValue{}.value_) - 1);
            if (pieces.size() > welcome::kMostPieces) pieces.resize(welcome::kMostPieces);
            pieces.emplace_back();                                   // (an empty one: no more)
            for (size_t i = 0; i < pieces.size(); ++i) setConfig(welcome::pieceKey("shell.pinned", i), pieces[i]);
            setConfig("shell.tiles", welcome::joined(tiles_, sizeof(ConfigValue{}.value_) - 1));
        }
    }

    void finish() {
        leave();
        setConfig(welcome::kDoneKey, "1");
        XApplication::closeWindow();
    }

    void add(W w) { body_->addChild(std::move(w)); }
    // Small cards side by side, as many as fit across.
    static W wrapped(Widgets cards) {
        for (auto& c : cards) {
            c->setFixedSize(222, 56);
            auto gap = std::make_shared<FlexRow>(Widgets{c});
            gap->setPadding(4);
            c = gap;
        }
        auto w = std::make_shared<WrapRowWidget>(std::move(cards));
        w->setCentred(false);
        return w;
    }
    // A sentence or two, in lines that fit the column (text here doesn't wrap by itself).
    void say(const std::string& s) {
        auto lines = column({}, 4);
        for (const auto& line : wrap(fbx::xkit::tr(s), 88)) lines->addChild(text(line, textSize(TextRole::Subtitle), true));
        add(lines);
    }
    // How wide, in Latin letters: a Hangul or other wide one is two.
    static size_t cols(const std::string& s) {
        size_t n = 0;
        for (const unsigned char c : s) n += (c & 0xC0) == 0x80 ? 0 : c >= 0xE0 ? 2 : 1;
        return n;
    }
    static std::vector<std::string> wrap(const std::string& s, size_t most) {
        std::vector<std::string> out;
        std::string line;
        size_t at = 0;
        while (at < s.size()) {
            size_t sp = s.find(' ', at);
            if (sp == std::string::npos) sp = s.size();
            const std::string word = s.substr(at, sp - at);
            if (!line.empty() && cols(line) + 1 + cols(word) > most) { out.push_back(line); line.clear(); }
            line += (line.empty() ? "" : " ") + word;
            at = sp + 1;
        }
        if (!line.empty()) out.push_back(line);
        return out;
    }

    // ── 1: Hello ─────────────────────────────────────────────────────────────
    void hello() {
        say("Let's get your desktop ready. It takes a minute, and every step can be skipped: "
            "all of it can be changed later in Settings.");
        name_ = std::make_shared<TextInputWidget>();
        name_->setPlaceholder(fbx::xkit::tr("Your full name"));
        name_->setAccessibilityLabel(fbx::xkit::tr("Your full name"));
        name_->setText(str(me_.full_name_));
        name_->setFixedSize(300, 36);
        name_->setOnSubmit([this](const std::string&) { XApplication::post([this] { leave(); go(welcome::next(page_)); }); });
        add(setting("Your name", "Shown when you sign in, and on the lock screen", name_));
        std::vector<std::string> names;
        for (const auto& l : welcome::kLayouts) names.emplace_back(fbx::xkit::tr(l.name));
        layouts_ = std::make_shared<DropdownWidget>(names, layout_, [this](int i) {
            if (i < 0 || i >= static_cast<int>(std::size(welcome::kLayouts))) return;
            layout_ = i;
            KeymapRequest r{};
            put(r.layout_, welcome::kLayouts[i].code);
            put(r.variant_, welcome::kLayouts[i].variant);
            call("Keymap", KeymapOpcode::SetLayout, r);
        });
        layouts_->setAccessibilityLabel(fbx::xkit::tr("Keyboard layout"));
        add(setting("Your keyboard", "The layout of the keys you type on", layouts_));
        XApplication::focusWidget(name_);
    }

    // ── 2: Wi-Fi ─────────────────────────────────────────────────────────────
    void network() {
        net_says_ = text(fbx::xkit::tr("Looking…"), textSize(TextRole::Subtitle), true);
        add(net_says_);
        networks_ = column({}, 6);
        add(networks_);
        password_ = std::make_shared<TextInputWidget>();
        password_->setPlaceholder(fbx::xkit::tr("Password"));
        password_->setPasswordMode(true);
        password_->setFixedSize(260, 36);
        password_->setAccessibilityLabel(fbx::xkit::tr("Wi-Fi password"));
        password_->setOnSubmit([this](const std::string&) { XApplication::post([this] { connect(); }); });
        auto join = button("Connect", [this] { connect(); }, true);
        join_row_ = row({text("", textSize(TextRole::Subtitle)), push(), password_, join});
        join_row_->setVisibility(false);
        add(join_row_);
        found_.clear();
        call("Network", NetworkOpcode::GetStatus, 0u, [this](const XBusMessage& m) { status(as<NetworkStatus>(m)); });
    }
    void status(const NetworkStatus& s) {
        if (page_ != welcome::Page::Network || !net_says_) return;
        if (!s.wifi_) {
            net_says_->setText(fbx::xkit::tr(s.is_connected_ ? "You're online, by cable. Nothing to do here."
                                               : "This computer has no Wi-Fi. Plug in a network cable, or skip this step."));
        } else if (s.is_connected_ && !s.current_ssid_[0]) {
            net_says_->setText(fbx::xkit::tr("You're online, by cable. Nothing to do here."));
            scan(0);
        } else if (s.is_connected_) {
            net_says_->setText(fbx::xkit::trf("Connected to {0}. You can pick another network below.", {str(s.current_ssid_)}));
            scan(0);
        } else {
            net_says_->setText(fbx::xkit::tr("Choose a network to connect to."));
            scan(0);
        }
        XApplication::requestFrame();
    }
    void scan(uint32_t page) {
        WifiScanRequest r{};
        r.page_ = page;
        call("Network", NetworkOpcode::Scan, r, [this, page](const XBusMessage& m) {
            if (page_ != welcome::Page::Network || !networks_) return;
            const auto p = as<WifiScanPage>(m);
            if (p.valid_) {
                const WifiNetwork n = p.network_;
                const std::string ssid = str(n.ssid_);
                if (!ssid.empty() && !found_.contains(ssid)) {
                    found_[ssid] = n.is_secure_ != 0;
                    const int bars = n.signal_strength_ > -55 ? 3 : n.signal_strength_ > -70 ? 2 : 1;
                    const std::string says = ssid + (n.is_secure_ ? "  " ICON_LOCK : "") + "   " + fbx::shared::iconAt(ICON_WIFI, bars / 3.0);   // (one icon, its arcs lit up to the signal, as in the taskbar)
                    auto b = button(says, [this, ssid] { pick(ssid); });
                    b->setAccessibilityLabel(fbx::xkit::trf(n.is_secure_ ? "{0}, secured, signal {1} of 3" : "{0}, open, signal {1} of 3", {ssid, std::to_string(bars)}));
                    networks_->addChild(b);
                }
            }
            if (p.has_more_ && page < 40) scan(page + 1);
            else if (found_.empty()) net_says_->setText(fbx::xkit::tr("No networks were found. You can skip this step."));
            XApplication::requestFrame();
        });
    }
    void pick(const std::string& ssid) {
        chosen_ssid_ = ssid;
        if (!found_[ssid]) { connect(); return; }
        auto name = std::static_pointer_cast<TextWidget>(join_row_->children().front());
        name->setText(ssid);
        join_row_->setVisibility(true);
        password_->setText("");
        XApplication::focusWidget(password_);
        XApplication::requestFrame();
    }
    void connect() {
        if (chosen_ssid_.empty()) return;
        WifiConnectRequest r{};
        put(r.ssid_, chosen_ssid_);
        put(r.passphrase_, password_ ? password_->text() : "");
        call("Network", NetworkOpcode::Connect, r);
        if (password_) password_->setText("");
        if (net_says_) net_says_->setText(fbx::xkit::trf("Connecting to {0}…", {chosen_ssid_}));
        XApplication::requestFrame();
    }

    // ── 3: Look ──────────────────────────────────────────────────────────────
    void theme(bool dark, int accent) {
        ThemeSetRequest r{};
        r.dark_mode_ = dark ? 1u : 0u;
        r.accent_idx_ = static_cast<uint32_t>(accent);
        call("Theme", ThemeOpcode::SetTheme, r);
    }
    void look() {
        const bool dark = ThemeManager::getInstance().isDarkMode();
        const int accent = ThemeManager::getInstance().accentIndex();
        auto light_b = button(std::string(dark ? "" : ICON_CHECK " ") + fbx::xkit::tr("Light"), [this, accent] { theme(false, accent); });
        auto dark_b = button(std::string(dark ? ICON_CHECK " " : "") + fbx::xkit::tr("Dark"), [this, accent] { theme(true, accent); });
        light_b->setAccessibilityLabel(fbx::xkit::tr(dark ? "Light" : "Light, chosen"));
        dark_b->setAccessibilityLabel(fbx::xkit::tr(dark ? "Dark, chosen" : "Dark"));
        add(setting("Light or dark", "The colours of windows, menus and the taskbar", row({light_b, dark_b}, 8)));
        Widgets swatches;
        const char* names[3] = {"Blue", "Purple", "Orange"};
        for (int i = 0; i < 3; ++i) {
            auto dot = std::make_shared<FlexRow>();
            dot->setFixedSize(28, 28);
            dot->setBorderRadius(radius::pill(28));
            dot->setBackgroundColor(kAccentPresets[i]);
            auto b = std::make_shared<ButtonWidget>(dot, [this, dark, i] { theme(dark, i); });
            b->setPadding(i == accent ? 3 : 5);
            b->setBorderRadius(radius::pill(36));
            b->setAccessibilityLabel(i == accent ? fbx::xkit::trf("{0}, chosen", {fbx::xkit::tr(names[i])}) : fbx::xkit::tr(names[i]));
            swatches.push_back(b);
        }
        add(setting("Accent colour", "Buttons, switches and what's selected", row(swatches, 6)));
        wallpaper_says_ = text(wallpaper_.empty() ? fbx::xkit::tr("The one there is now") : std::filesystem::path(wallpaper_).filename().string(), textSize(TextRole::Body), true);
        auto choose = button("Choose a picture…", [this] {
            if (!g_bus) return;
            XFileDialog::pickToOpen(*g_bus, fbx::xkit::tr("Choose Your Wallpaper"), "", [this](XFileDialog::Picked p) {
                if (p.cancelled || !p.fd || p.path.empty() || p.path.front() != '/') return;
                WallpaperSetRequest r{};
                put(r.path_, p.path);
                r.fit_mode_ = 0;                                   // Cover
                call("Wallpaper", WallpaperOpcode::SetWallpaper, r);
                wallpaper_ = p.path;
                if (wallpaper_says_) wallpaper_says_->setText(std::filesystem::path(p.path).filename().string());
                XApplication::requestFrame();
            });
        });
        add(setting("Wallpaper", "A picture of yours behind the windows", row({wallpaper_says_, choose}, 10)));
    }

    // ── 4: Your picture ──────────────────────────────────────────────────────
    void setPicture(const std::string& path) {
        AccountPictureRequest r{};
        put(r.path_, path);
        picture_says_ = picture_says_ ? picture_says_ : text("", textSize(TextRole::Body), true);
        picture_says_->setText(fbx::xkit::tr(path.empty() ? "Taking your picture away…" : "Saving your picture…"));
        call("Accounts", AccountsOpcode::SetPicture, r, [this, path](const XBusMessage& m) {
            const int32_t res = as<AccountResult>(m).result_;
            if (res == 0) picked_face_ = path;
            if (picture_says_) picture_says_->setText(fbx::xkit::tr(res == 0 ? (path.empty() ? "No picture: your initial is shown." : "Saved.")
                                                                : "That picture couldn't be used."));
            if (page_ == welcome::Page::Picture) show();
        });
        XApplication::requestFrame();
    }
    void picture() {
        say("It's shown when you sign in and on the lock screen.");
        const std::string name = str(me_.full_name_).empty() ? str(me_.login_) : str(me_.full_name_);
        Widgets faces;
        for (const Face& f : faces_) {
            auto img = std::make_shared<ImageWidget>(f.px, f.w, f.h);
            img->setFitMode(ImageFitMode::Cover);
            img->setFixedSize(72, 72);
            img->setBorderRadius(radius::pill(72));
            auto b = std::make_shared<ButtonWidget>(img, [this, path = f.path] { setPicture(path); });
            b->setPadding(4);
            b->setBorderRadius(radius::pill(80));
            if (f.path == picked_face_) b->setBackgroundColor(ThemeRole::AccentFill);
            else b->setBackgroundColor(kTransparent);
            b->setAccessibilityLabel(fbx::xkit::trf(f.path == picked_face_ ? "Use the {0} picture, chosen" : "Use the {0} picture", {fbx::xkit::tr(f.name)}));
            faces.push_back(b);
        }
        // (The one chosen, big; or their initial.)
        W initial = signin::picture(name.empty() ? "?" : name, 72);
        for (const Face& f : faces_)
            if (f.path == picked_face_) {
                auto big = std::make_shared<ImageWidget>(f.px, f.w, f.h);
                big->setFixedSize(72, 72);
                big->setBorderRadius(radius::pill(72));
                initial = big;
            }
        auto own = button("Choose one of yours…", [this] {
            if (!g_bus) return;
            XFileDialog::pickToOpen(*g_bus, fbx::xkit::tr("Choose Your Picture"), "", [this](XFileDialog::Picked p) {
                if (!p.cancelled && p.fd && !p.path.empty() && p.path.front() == '/') setPicture(p.path);
            });
        });
        auto none = button("No picture", [this] { setPicture(""); });
        auto grid = std::make_shared<WrapRowWidget>(faces);
        grid->setCentred(false);
        add(row({initial, column({text(name, textSize(TextRole::Title), false, 600), text(fbx::xkit::tr("Or your initial, if you choose none"), textSize(TextRole::Body), true)}, 2)}, 16));
        add(grid);
        add(row({own, none}, 10));
        picture_says_ = text(picture_says_ ? picture_says_->text() : "", textSize(TextRole::Body), true);
        add(picture_says_);
    }

    // ── 5: Privacy ───────────────────────────────────────────────────────────
    void privacy() {
        say("You decide what this computer may use. Each can be changed later in Settings.");
        auto location = toggle(location_, "Location", [this](bool on) {
            location_ = on;
            call("LocationServices", LocationOpcode::SetEnabled, LocationEnableRequest{on ? 1u : 0u, {}});
        });
        auto camera = toggle(camera_, "Camera", [this](bool on) {
            camera_ = on;
            call("Privacy", PrivacyOpcode::SetCameraBlocked, PrivacyDeviceRequest{on ? 0u : 1u, {}});
        });
        auto microphone = toggle(microphone_, "Microphone", [this](bool on) {
            microphone_ = on;
            call("Privacy", PrivacyOpcode::SetMicBlocked, PrivacyDeviceRequest{on ? 0u : 1u, {}});
        });
        add(setting("Location", "Weather and Maps may ask where this computer is. Off: no app is told.", location));
        add(setting("Camera", "Apps may ask to use the camera; each one asks you first.", camera));
        add(setting("Microphone", "Apps may ask to use the microphone; each one asks you first.", microphone));
        add(setting("Screen pictures by developer tools", "Off, and stays off unless you turn it on in Settings > System > Developer access.",
                    text(fbx::xkit::tr("Off"), textSize(TextRole::Subtitle), true)));
        call("LocationServices", LocationOpcode::GetState, 0u, [this, location](const XBusMessage& m) {
            location_ = as<LocationState>(m).enabled_ != 0;
            location->setValue(location_);
            XApplication::requestFrame();
        });
        call("Privacy", PrivacyOpcode::GetStatus, 0u, [this, camera, microphone](const XBusMessage& m) {
            const auto s = as<PrivacyStatus>(m);
            camera_ = s.camera_blocked_ == 0;
            microphone_ = s.mic_blocked_ == 0;
            camera->setValue(camera_);
            microphone->setValue(microphone_);
            XApplication::requestFrame();
        });
    }

    // ── 6: Taskbar ───────────────────────────────────────────────────────────
    void taskbar() {
        add(setting("Weather and widgets", "The weather at the left of the taskbar; choose it, or press Super+W, for the widgets board",
                    toggle(weather_button_, "Weather and widgets on the taskbar", [this](bool on) { weather_button_ = on; taskbar_touched_ = true; })));
        add(text(fbx::xkit::tr("Pinned to the taskbar"), textSize(TextRole::Subtitle), false, 600));
        Widgets pins;
        for (const auto& c : welcome::kPinnable) {
            const std::string id = c.id;
            pins.push_back(setting(c.name, "", toggle(std::ranges::find(pins_, id) != pins_.end(), fbx::xkit::trf("Pin {0}", {fbx::xkit::tr(c.name)}),
                                                        [this, id](bool on) { welcome::choose(pins_, id, on); taskbar_touched_ = true; })));
        }
        add(wrapped(pins));
        add(text(fbx::xkit::tr("In Quick Settings"), textSize(TextRole::Subtitle), false, 600));
        Widgets tiles;
        for (const auto& c : welcome::kTiles) {
            const std::string id = c.id;
            tiles.push_back(setting(c.name, "", toggle(std::ranges::find(tiles_, id) != tiles_.end(), fbx::xkit::trf("Show {0}", {fbx::xkit::tr(c.name)}),
                                                         [this, id](bool on) { welcome::choose(tiles_, id, on); taskbar_touched_ = true; })));
        }
        add(wrapped(tiles));
    }

    // ── 7: Done ──────────────────────────────────────────────────────────────
    void done() {
        say("Here are a few keys worth knowing. Settings has everything else, and Super+/ shows every shortcut.");
        for (const auto& s : welcome::kShortcuts) {
            auto keys = text(s.keys, textSize(TextRole::Subtitle), false, 600);
            keys->setFixedSize(130, 22);
            auto r = row({keys, text(fbx::xkit::tr(s.what), textSize(TextRole::Subtitle))}, 14);
            r->setPadding(10);
            r->setBackgroundColor(card());
            r->setBorderRadius(radius::control);
            r->setAccessibilityLabel(std::string(s.keys) + ": " + s.what);
            add(r);
        }
    }

    void heard(const XBusMessage& m) {
        if (is(m, "Network", NetworkOpcode::NetworkChanged)) {
            call("Network", NetworkOpcode::GetStatus, 0u, [this](const XBusMessage& r) {
                const auto s = as<NetworkStatus>(r);
                if (page_ == welcome::Page::Network && net_says_ && s.is_connected_ && s.current_ssid_[0]) {
                    net_says_->setText(fbx::xkit::trf("Connected to {0}.", {str(s.current_ssid_)}));
                    if (join_row_) join_row_->setVisibility(false);
                    XApplication::requestFrame();
                }
            });
        } else if (is(m, "Accounts", AccountsOpcode::Changed)) {
            call("Accounts", AccountsOpcode::Me, 0u, [this](const XBusMessage& r) { me_ = as<AccountPerson>(r); });
        }
    }

    std::vector<Face> faces_;
    welcome::Page page_ = welcome::Page::Hello;
    bool dark_ = true;
    AccountPerson me_{};
    int layout_ = 0;
    bool location_ = false, camera_ = true, microphone_ = true, weather_button_ = true;
    std::vector<std::string> pins_, tiles_ = welcome::defaultTiles();
    bool taskbar_touched_ = false;
    std::string wallpaper_, picked_face_, chosen_ssid_;
    std::map<std::string, bool> found_;                   // networks seen: secured?

    std::shared_ptr<FlexColumn> root_, inside_, body_, networks_;
    std::shared_ptr<FlexRow> join_row_;
    std::shared_ptr<TextWidget> step_, title_, net_says_, wallpaper_says_, picture_says_;
    std::shared_ptr<ButtonWidget> back_, skip_, next_, skip_all_;
    std::shared_ptr<TextInputWidget> name_, password_;
    std::shared_ptr<DropdownWidget> layouts_;
};

}  // namespace

int main(int argc, char** argv) {
    bool again = false;                                   // from Settings: not a first sign-in
    for (int i = 1; i + 1 < argc; ++i)                     // (as the shell starts an app with a file)
        if (std::strcmp(argv[i], "--open") == 0 && std::strcmp(argv[i + 1], "again") == 0) again = true;
    static Welcome app(loadFaces());
    const auto root = app.build();
    return XApplication::Run(root, "/tmp/freebsdx.sock", true, false, [again](XBusClient& bus) {
        XApplication::setOnShortcut([](const InputMessage& e) { return app.key(e); });
        app.start(bus, again);
    });
}
