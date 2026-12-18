// Welcome (#41): the pages' order, the show-once rule and what's kept.
#include "../src/flow.h"
#include <gtest/gtest.h>

using namespace welcome;

TEST(WelcomeFlow, PagesGoForwardAndBackAndStopAtTheEnds) {
    EXPECT_EQ(next(Page::Hello), Page::Network);
    EXPECT_EQ(next(Page::Taskbar), Page::Done);
    EXPECT_EQ(next(Page::Done), Page::Done);
    EXPECT_EQ(back(Page::Network), Page::Hello);
    EXPECT_EQ(back(Page::Hello), Page::Hello);
    Page p = Page::Hello;
    size_t steps = 0;
    while (!last(p)) { p = next(p); ++steps; }
    EXPECT_EQ(steps, kCount - 1);
}

TEST(WelcomeFlow, StepsAreCountedFromOne) {
    EXPECT_EQ(stepOf(Page::Hello), "Step 1 of 7");
    EXPECT_EQ(stepOf(Page::Done), "Step 7 of 7");
    for (Page q : kPages) EXPECT_STRNE(titleOf(q), "");
}

TEST(WelcomeFlow, OpensBySelfOnlyBeforeItsBeenSeen) {
    EXPECT_TRUE(opensBySelf(""));
    EXPECT_FALSE(opensBySelf("1"));
    EXPECT_FALSE(opensBySelf("0"));    // (any value: it was seen)
}

TEST(WelcomeFlow, ChoicesKeepTheirOrderAndTheOnesNotOffered) {
    std::vector<std::string> pins{"com.freebsdx.terminal", "~/notes.txt", "com.freebsdx.files"};
    choose(pins, "com.freebsdx.mail", true);
    choose(pins, "com.freebsdx.mail", true);                  // (twice: once)
    choose(pins, "com.freebsdx.terminal", false);
    EXPECT_EQ(pins, (std::vector<std::string>{"~/notes.txt", "com.freebsdx.files", "com.freebsdx.mail"}));
    auto tiles = defaultTiles();
    EXPECT_EQ(tiles.size(), 10u);
    EXPECT_EQ(tiles.front(), "wifi");
    EXPECT_EQ(tiles.back(), "capture");
}

TEST(WelcomeFlow, LongListsGoInPiecesAsTheShellKeepsThem) {
    std::vector<std::string> all;
    for (const Choice& c : kPinnable) all.emplace_back(c.id);
    const auto p = pieces(all, 127);
    ASSERT_GE(p.size(), 2u);
    ASSERT_LE(p.size(), kMostPieces);
    std::vector<std::string> back;
    for (const auto& one : p) { EXPECT_LE(one.size(), 127u); addPiece(back, one); }
    EXPECT_EQ(back, all);
    EXPECT_EQ(pieceKey("shell.pinned", 0), "shell.pinned");
    EXPECT_EQ(pieceKey("shell.pinned", 2), "shell.pinned.2");
}

TEST(WelcomeFlow, ListsAreJoinedAsTheShellReadsThem) {
    EXPECT_EQ(joined({"a", "b", "c"}, 100), "a,b,c");
    EXPECT_EQ(joined({"abc", "def", "ghi"}, 7), "abc,def");     // (never half an id)
    EXPECT_EQ(joined({"", "x,y", "z"}, 10), "z");
    EXPECT_EQ(joined({}, 10), "");
    std::vector<std::string> all;
    for (const Choice& c : kPinnable) all.emplace_back(c.id);
    EXPECT_LE(joined(all, 127).size(), 127u);
}

TEST(WelcomeFlow, NamesAreKeptAsTheAccountsFileCan) {
    EXPECT_EQ(cleanName("  Sam Lee  "), "Sam Lee");
    EXPECT_EQ(cleanName("Sam:Lee,Jr"), "SamLeeJr");
    EXPECT_EQ(cleanName("a\tb\nc"), "abc");
    EXPECT_EQ(cleanName("   "), "");
    EXPECT_EQ(cleanName(std::string(80, 'x')).size(), 63u);
    const std::string korean = "가나다라마바사아자차카타파하가나다라마바사";   // 3 bytes each
    const std::string kept = cleanName(korean);
    EXPECT_LE(kept.size(), 63u);
    EXPECT_EQ(kept.size() % 3, 0u);                                     // (whole letters)
    EXPECT_EQ(cleanName(std::string(62, 'x') + "  y"), std::string(62, 'x'));
}

TEST(WelcomeFlow, LayoutsAreFoundOrEnglish) {
    EXPECT_EQ(layoutIndex("us", ""), 0);
    EXPECT_STREQ(kLayouts[layoutIndex("kr", "")].name, "Korean");
    EXPECT_STREQ(kLayouts[layoutIndex("us", "dvorak")].name, "English (US, Dvorak)");
    EXPECT_EQ(layoutIndex("xx", ""), 0);
}

TEST(WelcomeFlow, TheTourHasEveryShortcutOnce) {
    std::vector<std::string> keys;
    for (const Shortcut& s : kShortcuts) keys.emplace_back(s.keys);
    std::ranges::sort(keys);
    EXPECT_EQ(std::ranges::adjacent_find(keys), keys.end());
    EXPECT_GE(keys.size(), 5u);
}
