#pragma once
// Welcome (#41): what's shown after a first sign-in, page by page, and what it keeps.
// Nothing here draws or talks to the desktop: main.cc does that (and the tests use this).
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace welcome {

enum class Page { Hello, Network, Look, Picture, Privacy, Taskbar, Done };
inline constexpr std::array kPages = {Page::Hello, Page::Network, Page::Look, Page::Picture,
                                      Page::Privacy, Page::Taskbar, Page::Done};
inline constexpr size_t kCount = kPages.size();

inline size_t indexOf(Page p) noexcept { return static_cast<size_t>(p); }
inline Page next(Page p) noexcept { return p == Page::Done ? p : kPages[indexOf(p) + 1]; }
inline Page back(Page p) noexcept { return p == Page::Hello ? p : kPages[indexOf(p) - 1]; }
inline bool first(Page p) noexcept { return p == Page::Hello; }
inline bool last(Page p) noexcept { return p == Page::Done; }

// "Step 3 of 7"
inline std::string stepOf(Page p) {
    return "Step " + std::to_string(indexOf(p) + 1) + " of " + std::to_string(kCount);
}

inline const char* titleOf(Page p) noexcept {
    switch (p) {
    case Page::Hello:   return "Welcome";
    case Page::Network: return "Get connected";
    case Page::Look:    return "Make it yours";
    case Page::Picture: return "Your picture";
    case Page::Privacy: return "Your privacy";
    case Page::Taskbar: return "Your taskbar";
    case Page::Done:    return "You're all set";
    }
    return "";
}

// The config key that says it's been seen (finished or skipped). Unset: a first sign-in.
inline constexpr const char* kDoneKey = "welcome.done";
// Opened by itself only when that's unset; from Settings ("--again") always.
inline bool opensBySelf(std::string_view done_value) noexcept { return done_value.empty(); }

// ── The taskbar ──────────────────────────────────────────────────────────────

struct Choice { const char* id; const char* name; };

// Apps offered to pin, in the order shown. The first three are chosen to start with.
inline constexpr Choice kPinnable[] = {
    {"com.freebsdx.files", "Files"},       {"com.freebsdx.browser", "Web Browser"},
    {"com.freebsdx.terminal", "Terminal"}, {"com.freebsdx.texteditor", "Text Editor"},
    {"com.freebsdx.mail", "Mail"},         {"com.freebsdx.notes", "Notes"},
    {"com.freebsdx.calendar", "Calendar"}, {"com.freebsdx.musicplayer", "Music"},
    {"com.freebsdx.settings", "Settings"},
};

// Quick Settings tiles offered (the shell's ids and order, shell_quick.cc). The shell starts
// with the first ten.
inline constexpr Choice kTiles[] = {
    {"wifi", "Wi-Fi"},             {"bluetooth", "Bluetooth"},      {"airplane", "Airplane Mode"},
    {"dnd", "Do Not Disturb"},     {"nightlight", "Night Light"},   {"dark", "Dark Mode"},
    {"saver", "Battery Saver"},    {"microphone", "Microphone"},    {"awake", "Keep Awake"},
    {"capture", "Screen Capture"}, {"motion", "Reduce Motion"},     {"textsize", "Text Size"},
};
inline std::vector<std::string> defaultTiles() {
    std::vector<std::string> v;
    for (size_t i = 0; i < 10; ++i) v.emplace_back(kTiles[i].id);
    return v;
}

// On or off in a list: a new one goes at the end; the rest (and any not offered here)
// stay as they are, in their order.
inline void choose(std::vector<std::string>& chosen, const std::string& id, bool on) {
    const bool has = std::ranges::find(chosen, id) != chosen.end();
    if (on && !has) chosen.push_back(id);
    if (!on) std::erase(chosen, id);
}

// As the shell keeps a long list (shell_windows.h): pieces of ids with commas between,
// each at most `most` long, in settings "<key>", "<key>.1", "<key>.2"…, then an empty one.
inline constexpr size_t kMostPieces = 4;
inline std::vector<std::string> pieces(const std::vector<std::string>& ids, size_t most) {
    std::vector<std::string> out;
    for (const auto& id : ids) {
        if (id.empty() || id.size() > most || id.find(',') != std::string::npos) continue;
        if (out.empty() || out.back().size() + 1 + id.size() > most) out.push_back(id);
        else out.back() += "," + id;
    }
    return out;
}
inline void addPiece(std::vector<std::string>& ids, std::string_view piece) {
    for (size_t at = 0; at < piece.size();) {
        const size_t comma = std::min(piece.find(',', at), piece.size());
        std::string id(piece.substr(at, comma - at));
        if (!id.empty() && std::ranges::find(ids, id) == ids.end()) ids.push_back(std::move(id));
        at = comma + 1;
    }
}
inline std::string pieceKey(const std::string& key, size_t i) { return i ? key + "." + std::to_string(i) : key; }

// As the shell keeps a list in one setting: ids with commas between, at most `most` long
// (the rest left out, never cut in the middle of an id).
inline std::string joined(const std::vector<std::string>& ids, size_t most) {
    std::string out;
    for (const auto& id : ids) {
        if (id.empty() || id.find(',') != std::string::npos) continue;
        const size_t more = out.empty() ? id.size() : id.size() + 1;
        if (out.size() + more > most) break;
        if (!out.empty()) out += ',';
        out += id;
    }
    return out;
}

// ── The last page ────────────────────────────────────────────────────────────

struct Shortcut { const char* keys; const char* what; };
inline constexpr Shortcut kShortcuts[] = {
    {"Super+Space", "Search: apps, files and settings"},
    {"Super+W", "Widgets: weather, calendar, notes and more"},
    {"Super+V", "What you copied lately"},
    {"Super+.", "Emoji"},
    {"Super+Z", "Snap a window into a layout"},
    {"Super+L", "Lock the screen"},
};

// ── Your keyboard (as Settings offers them) ──────────────────────────────────

struct Layout { const char* code; const char* variant; const char* name; };
inline constexpr Layout kLayouts[] = {
    {"us", "", "English (US)"}, {"us", "dvorak", "English (US, Dvorak)"}, {"us", "colemak", "English (US, Colemak)"},
    {"gb", "", "English (UK)"}, {"kr", "", "Korean"}, {"jp", "", "Japanese"}, {"de", "", "German"},
    {"ch", "", "Swiss"}, {"fr", "", "French"}, {"es", "", "Spanish"}, {"it", "", "Italian"},
    {"pt", "", "Portuguese"}, {"br", "", "Portuguese (Brazil)"}, {"se", "", "Swedish"}, {"no", "", "Norwegian"},
    {"dk", "", "Danish"}, {"fi", "", "Finnish"}, {"pl", "", "Polish"}, {"tr", "", "Turkish"},
    {"ru", "", "Russian"}, {"ua", "", "Ukrainian"},
};
// Which one that is, or 0 (English (US)) if none.
inline int layoutIndex(std::string_view code, std::string_view variant) noexcept {
    for (size_t i = 0; i < std::size(kLayouts); ++i)
        if (code == kLayouts[i].code && variant == kLayouts[i].variant) return static_cast<int>(i);
    return 0;
}

// ── Your name ────────────────────────────────────────────────────────────────

// A full name as it may be kept (the broker's validFullName): trimmed, no control
// characters, colons or commas (the accounts file uses them), at most 63 bytes. "" when
// nothing's left.
inline std::string cleanName(std::string_view s) {
    std::string out;
    for (char c : s)
        if (c != ':' && c != ',' && static_cast<unsigned char>(c) >= 0x20 && c != 0x7f) out += c;
    const auto a = out.find_first_not_of(' ');
    if (a == std::string::npos) return "";
    out = out.substr(a, out.find_last_not_of(' ') - a + 1);
    if (out.size() > 63) {
        size_t n = 63;
        while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) --n;   // (whole letters)
        out.resize(n);
        while (!out.empty() && out.back() == ' ') out.pop_back();
    }
    return out;
}

}  // namespace welcome
