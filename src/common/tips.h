/* src/common/tips.h - the mod's four tips in Kenshi's own tutorial list (the rows at the left edge of the screen): their words, which of
 * them show, in which order the list's rows stand, and the small file that keeps the ones the player closed (tips.cfg).
 * src/coop-plugin/tips.cpp lays them in and takes them out.
 *
 * Pure: no Windows, no MyGUI, no game. src/coop-test/suite_part8.cpp tests it. C++03 (VS2010).
 */
#pragma once

#include <string>

namespace tips {

/* the order they stand in, below every row of Kenshi's own: the list fills from the bottom of its panel upward and shows about 21
   rows, so the first rows of a longer list are off the screen */
enum Tip { kChat = 0, kTrade = 1, kMap = 2, kUnstuck = 3, kCount = 4 };

/* THE WORDS. Title: the row's caption and the opened page's caption (a row is about 32 letters wide). */
inline const char* Title(int i)
{
    static const char* const t[kCount] = { "Chat with other players", "Trade with a player", "See friends on the map", "Stuck? Get out" };
    return (i >= 0 && i < kCount) ? t[i] : "";
}
/* The page behind the row. chatKey: the name of the key that opens the chat. */
inline std::string Text(int i, const std::string& chatKey)
{
    switch (i)
    {
    case kChat:    return "Press " + chatKey + " to chat. Type /help to see all commands.";
    case kTrade:   return "Stand next to another player's character, hold right-click on them and choose Trade.";
    case kMap:     return "Players in the same faction see each other on the map. To invite someone, pick them in the PLAYERS tab and press INVITE TO FACTION.";
    case kUnstuck: return "If a character is trapped, select them, open the chat and type /unstuck.";
    }
    return std::string();
}

/* THE FILE: one line "closed=<word> <word> ...", a word for each tip the player closed. */
inline const char* Word(int i)
{
    static const char* const w[kCount] = { "chat", "trade", "map", "unstuck" };
    return (i >= 0 && i < kCount) ? w[i] : "";
}
struct Closed
{
    bool on[kCount];
    Closed() { for (int i = 0; i < kCount; ++i) on[i] = false; }
};
inline std::string Format(const Closed& c)
{
    std::string t = "closed=";
    bool any = false;
    for (int i = 0; i < kCount; ++i)
        if (c.on[i]) { t += (any ? " " : ""); t += Word(i); any = true; }
    return t + "\r\n";
}
/* Every whole word of a "closed=" line that names a tip closes it; anything else in the file is passed over, so a damaged file
   costs at most the words it lost. */
inline Closed Parse(const std::string& text)
{
    Closed c;
    const std::string key = "closed=";
    size_t at = 0;
    while (at < text.size())
    {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        if (line.compare(0, key.size(), key) != 0) continue;
        size_t p = key.size();
        while (p < line.size())
        {
            while (p < line.size() && (line[p] == ' ' || line[p] == '\r' || line[p] == '\t')) ++p;
            size_t q = p;
            while (q < line.size() && line[q] != ' ' && line[q] != '\r' && line[q] != '\t') ++q;
            const std::string w = line.substr(p, q - p);
            for (int i = 0; i < kCount; ++i) if (w == Word(i)) c.on[i] = true;
            p = q;
        }
    }
    return c;
}

/* the closed ones' titles, for a log line; "none" when there is none */
inline std::string ClosedTitles(const Closed& c)
{
    std::string t;
    for (int i = 0; i < kCount; ++i)
        if (c.on[i]) t += (t.empty() ? "'" : ", '") + std::string(Title(i)) + "'";
    return t.empty() ? std::string("none") : t;
}

/* WHEN. In: a world is running, it is a multiplayer world, no load is under way. */
inline bool Wanted(bool worldRunning, bool multiplayer, bool loading) { return worldRunning && multiplayer && !loading; }
/* A world that runs and is no multiplayer world has none of them (the title screen takes them out on its own). */
inline bool Unwanted(bool worldRunning, bool multiplayer, bool loading) { return worldRunning && !multiplayer && !loading; }

/* WHICH are laid in now, in their order: Kenshi's tutorials are on, the player did not close it, its row is not there yet.
   out holds kCount; the answer is how many. */
inline int ToLay(bool tutorialsOn, const Closed& c, const bool* there, int* out)
{
    int n = 0;
    if (!tutorialsOn) return 0;
    for (int i = 0; i < kCount; ++i) if (!c.on[i] && !there[i]) out[n++] = i;
    return n;
}

/* THE ORDER of the list's rows, from the top: tipOf[r] = which tip row r is, -1 for a row of Kenshi's. out[k] = the row that stands
   k-th: every row of Kenshi's in the order it had, then the tips in theirs. The answer: 1 = some row has to move. */
inline int Order(const int* tipOf, int rows, int* out)
{
    int k = 0, moved = 0;
    for (int r = 0; r < rows; ++r) if (tipOf[r] < 0 || tipOf[r] >= kCount) out[k++] = r;
    for (int i = 0; i < kCount; ++i)
        for (int r = 0; r < rows; ++r) if (tipOf[r] == i) out[k++] = r;
    for (int r = 0; r < rows; ++r) if (out[r] != r) moved = 1;
    return moved;
}

}   /* namespace tips */
