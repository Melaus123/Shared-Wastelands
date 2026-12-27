/* T-1501 part 2 - THE TEST-ONLY `panelshow` LEVER'S PURE PART: which string join of a character panel build is its faction line, and
 * the lever's closing line. No engine types; the plugin (command_channel.cpp panelshow, playerfaction.cpp PanelCapNote) and the
 * offline suite (src/coop-test/test_main.cpp t1501_panelshow_rule) compile this.
 *
 * WHY IT EXISTS: the mod hands a player faction's name on as its shown name (the team's) inside the engine's character panel builder
 * (1.0.65 0x5D37D0) at the string join (0xF4A60). A run has to see that line for ANOTHER player's character, so the lever opens that
 * character's window on this game and watches the joins the builder makes for exactly that character.
 *
 * THE FACTION LINE (Read, playerfaction.cpp's notes on 0x5D3FD2-0x5D400E): for a character outside this game's player faction the
 * builder adds one line = a colour prefix + the character's faction's own name ([character+0x10]+0x1A8), made by the join with that
 * name as its SECOND operand. So the faction line is the join, inside a build for that character, whose second operand equals that
 * name. The engine refreshes the panel while the window is up (Inferred), so a later line replaces an earlier one.
 */
#ifndef SW_PANELCAP_H
#define SW_PANELCAP_H

#include <sstream>
#include <string>

namespace panelcap {

/* the faction line seen so far: how many joins were it, the engine's text (raw), the text the panel got (shown), 1 = they differ */
struct Seen
{
    int lines;
    int swapped;
    std::string raw, shown;
    Seen() : lines(0), swapped(0) {}
};

/* one join of a build for the watched character: operand = its second operand as the engine passed it, factionName = the character's
   faction's own name, handed = the mod's join hands on another text (handedText, the shown name). 1 = it was the faction line (s
   updated), 0 = another line of the panel, or the faction name did not read (empty). */
inline int NoteJoin(Seen* s, const std::string& operand, const std::string& factionName, bool handed, const std::string& handedText)
{
    if (s == 0 || factionName.empty() || operand != factionName) return 0;
    ++s->lines;
    s->raw = operand;
    s->shown = handed ? handedText : operand;
    s->swapped = (handed && handedText != operand) ? 1 : 0;
    return 1;
}

/* why the show proved nothing, the first reason in this order; "" = it proved the line (the window came up with that character as
   its owner, the panel was built for it and built a faction line). cut = the show was cut short (that reason wins). */
inline std::string Why(int window, int at50, bool nameRead, long long builds, const Seen& s, const std::string& cut)
{
    if (!cut.empty()) return cut;
    if (window != 1) return "no window came up";
    if (at50 != 1) return "the window's owner (+0x50) is not that character";
    if (!nameRead) return "the character's faction name did not read";
    if (builds <= 0) return "the panel was not built for that character";
    if (s.lines <= 0) return "the panel built no faction line for it (a character of this game's own faction gets none)";
    return std::string();
}

/* the closing line's body (after "ok panelshow " / "error panelshow "; the log's "[PF] panelshow " line carries the same body) */
inline std::string Body(unsigned int uid, int window, int at50, const Seen& s, long long builds, int closed)
{
    std::ostringstream o;
    o << "uid=" << uid << " window=" << window << " at50=" << at50 << " line='" << s.shown << "' raw='" << s.raw << "' swapped=" << s.swapped
      << " lines=" << s.lines << " builds=" << builds << " closed=" << closed;
    return o.str();
}

/* the status line: "ok panelshow <body>" or "error panelshow <body> (<why>)" */
inline std::string Status(const std::string& body, const std::string& why)
{
    return why.empty() ? "ok panelshow " + body : "error panelshow " + body + " (" + why + ")";
}

/* THE TEST-ONLY `panelshow goal` LEVER: the goal lines the panel of one watched character was given. how: goalshown::kShow*; word: 1 =
   its runner's goal is known here, 0 = a copy with none yet, -1 = not a copy; type: the task type received; shown: the text the panel
   got; own: the engine's own answer for the same character at the same moment. */
struct GoalSeen
{
    long long lines;        /* goal lines given to the panel */
    int changes;            /* times one of the five below changed after the first line */
    int how, word, type;
    std::string shown, own;
    unsigned int saidAt;    /* the tick count of the last line logged */
    GoalSeen() : lines(0), changes(0), how(0), word(-1), type(0), saidAt(0) {}
};
const unsigned int kGoalSayMs = 1000;

/* one goal line given to the panel; 1 = log it (the first one, a changed one, or a second since the last logged) */
inline int NoteGoal(GoalSeen* s, int how, int word, int type, const std::string& shown, const std::string& own, unsigned int now)
{
    const bool first = s->lines == 0;
    const bool changed = !first && (s->how != how || s->word != word || s->type != type || s->shown != shown || s->own != own);
    ++s->lines;
    if (changed) ++s->changes;
    s->how = how; s->word = word; s->type = type; s->shown = shown; s->own = own;
    if (!first && !changed && now - s->saidAt < kGoalSayMs) return 0;
    s->saidAt = now;
    return 1;
}
inline std::string GoalBody(unsigned int uid, const GoalSeen& s)
{
    std::ostringstream o;
    o << "uid=" << uid << " shown='" << s.shown << "' own='" << s.own << "' from=" << (s.how == 2 ? "runner" : s.how == 1 ? "runner-none" : "own")
      << " copy=" << (s.word < 0 ? 0 : 1) << " received=" << (s.word == 1 ? 1 : 0) << " type=" << s.type << " lines=" << s.lines << " changes=" << s.changes;
    return o.str();
}
/* why the watch proved nothing, "" = the panel showed a goal line. cut: the watch was cut short; clicked: 1 = the click was made */
inline std::string GoalWhy(int clicked, long long lines, const std::string& cut)
{
    if (!cut.empty()) return cut;
    if (clicked != 1) return "the click on the character was not made";
    if (lines <= 0) return "the panel built no goal line for that character (the info panel is hidden, or shows another one)";
    return std::string();
}

}   /* namespace panelcap */

#endif
