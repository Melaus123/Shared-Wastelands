/* src/common/worknum.h - FINDING THE MAKERS' OWN WORK NUMBERS IN A LINE (the offline suite's detector; no program the players get uses it).
 *
 * The mod's lines carry references that mean something only to the people building it: work item numbers
 * ("T-1587"), run ids ("T3463"), finding ids ("F2514"), decision numbers ("decision 52", "owner 2091 a"),
 * review tags ("review-b10"), probe numbers ("P351"), source places ("store.cpp:812") and short plan or step codes
 * ("PP3", "M11a", "E38", "W3-g", "C2-b"; ShortCode below), a "P25" that opens brackets or follows a bracket label
 * (LabelCode) and a step code joined to any of these ("M11 C5", "F1688 D1"; JoinedCode). Scrub() removes them
 * from a line and closes the gap neatly; every other word of the line stays as it was:
 *
 *     "(T-1279)" disappears with the space before it     "(T-1587: contents=3)"  -> "(contents=3)"
 *     "T-1587: the squad is kept" -> "the squad is kept"   "[ZONE] T-1587 KEPT"     -> "[ZONE] KEPT"
 *     "F-T3446-ORIGINSPOT" -> "F-ORIGINSPOT"               "(T-1587 B4-3 M4: x)"    -> "(x)"
 *
 * Left alone on purpose: seat numbers ("owner 0" .. "owner 99"), slot words ("s1"), lower-case world names
 * ("mptest-t1533"), "zone.21.32", "protocol 214", uids, positions, money, squad ids ("Fac_12"), versions, a number that
 * says what it is after the word owner ("ownerUid 4194305", "owner slot 3", "owner at 0000021F3A2B4C50").
 *
 * PROBE LINES carry a word id, never a number: "[PROBE] <WORD> ..." with WORD in capitals (e.g. "[PROBE] BURST"), and a
 * probe's report counter is "probe<Word>[...]" (e.g. "probeDestroyFlag[...]"); tools/readout.py reads probes by that word.
 * The cases both this scanner and tools/worknum_check.py are tested on: src/common/worknum_cases.txt.
 *
 * No line is filtered at write time: the numbers are kept out of the message texts themselves, and every build runs
 * tools/worknum_check.py on the built programs. The offline suite uses Scrub only to find a number (its answer). Cost: a line
 * with no digit leaves at the first look; otherwise one pass, candidates checked only at a few letters.
 *
 * THE LINE LABELS THAT USED TO CARRY NUMBERS (renamed in the source; the tools read the new names):
 *   bracket labels                       probe lines "[PROBE] <word>"      report counters
 *   M1 LIFE      P020 LOOKDATA           P020 SLEEPBYPASS                  recordT1587 recordRebuild
 *   M2 PUPPET    P021 GEARLIST           P021 EYESECTOR                    recordT3463 recordOwnWrite
 *   M2b DECIDE   P022 DEADLOOK           P023 MINEAREA                     orphanT304  orphanHold
 *   M3 ATTACK    P023 ANIMPOS            P025 TOWNALLOW                    campF1753   campRead
 *   M3b HIT      P025 CENSUS             P027 BARFLIES                     campF1622   campUnload
 *   M4 WOUND     P026 COMBATTICK         P028 PEERFACTION                  campF1627   campSelfLay
 *   M5 DRIFT     P028 PUPPETAI           P029 BOXPUBLISH                   campF1630   campMapRead
 *   M6 COMBAT    P029 BOXVT              P116 LOADREFUSAL                  campF1634   campLoadMark
 *   P001 AIWAIT  P030 BUILDPOS           P119 PUTAWAY                      campF1638   campMarkNever
 *   P002 GAMEINIT P031 ROSTER            P120 WORLDWRITE                   probeP169   probeDestroyFlag
 *   P003 OUPTR   P032 WORLDGEN           P133 CHARGEEND                    probeP210   probeFlagMatch
 *   P005 TITLE   P033 ADOPT              P163 RECRUIT                      probeP213   probeSpeechHook
 *   P006 DRIVE   P034 WITHDRAW           P181 FIGHTBYTES                   probeP214   probeSpeechEvent
 *   P008 AIFREEZE P038 WORLDEND          P190 BOXTIME                      talkP26     talkPrompt
 *   P009 CHARREAD P039 FRAMESPEED        P199 LIVEWAIT
 *   P010 ATTACKER P045 COMBATAI          P210 FLAGMATCH                  other numbered labels
 *   P011 SPAWNTIME P046 SETTARGET        P213 SPEECHHOOK                   K1 KOCOPY    K2 KNOCK
 *   P012 EMIT    P048 PROLOGUE           P214 SPEECHEVENT                  R3 REST      PP7 LOADLIST
 *   P013 CHARREF P055 TASKINSTALL        P223 BURST                        H054 PROBEREPORT
 *   P014 MEDICAL P056 READINESS          P303 COPYBODY                     H016 MOVESLOT
 *   P015 PRONEHIT P057 WEAPONTASK        P306 DROP                         H021 ORDERDRIVE
 *   P016 HITIN   P058 AITICK             P323 BLOW                         H012 MEDGATE
 *   P018 CLAMP   P060 DOORSTATE          P361 LANDASK                      C2 KNOCKOUT  S1 BLOOD
 *   P019 LOOKRES P071 PLACE              P362 READUID                      D1 PATHDRIVE G1 GETUP
 *   P072 LEVELDATA P091 MAKEBODY P104 SHOT P10 ANIMAL P11 KOTEST P112 AIMWHY P113 SHAREDHEAD P113L SHAREDLIVE
 *   P139 LANDKEEP P140 CAGEUSE P141 COPYBACK P142 AREAGAP P143 LOSTROW P145 BOXLONE P156 REHANDLE P158 CARRIED
 *   P160 BUYHOLD P165 BUILDSTATE P166 ROAD P169 DESTROYFLAG P214 SPEECHLINE P25 INTERIOR M2c SPARE (a test's unknown label)
 * Line prefixes "B13: ", "M13: " .. "M16: ", "PP3: ", "PP3b/d/e: ", "W2b: ", "W3: ", "P8j: ", "S2: " .. "S4: ", "P25: ",
 * "E38: ", "P14: " were taken off the front of the lines that had them.
 *
 * C++03 (VS2010 v100), header-only, pure: no allocation beyond the output string, no C runtime state.
 */
#ifndef SW_WORKNUM_H
#define SW_WORKNUM_H

#include <string>
#include <cstring>

namespace swworknum
{
inline bool Dig(char c) { return c >= '0' && c <= '9'; }
inline bool Up(char c) { return c >= 'A' && c <= 'Z'; }
inline bool Low(char c) { return c >= 'a' && c <= 'z'; }
inline bool Word(char c) { return Dig(c) || Up(c) || Low(c) || c == '_'; }
inline char At(const std::string& s, size_t i) { return i < s.size() ? s[i] : '\0'; }
/* a place a finding or probe number may start after: the line's start, a space or an opening mark */
inline bool OpenBefore(const std::string& s, size_t i)
{
    if (i == 0) return true;
    const char c = s[i - 1];
    return c == ' ' || c == '(' || c == '[' || c == ',' || c == ';' || c == '/' || c == '\n' || c == '\t';
}
/* digits from i; returns how many */
inline size_t Digits(const std::string& s, size_t i) { size_t k = i; while (k < s.size() && Dig(s[k])) ++k; return k - i; }
inline bool Starts(const std::string& s, size_t i, const char* w) { const size_t n = std::strlen(w); return i + n <= s.size() && s.compare(i, n, w) == 0; }

/* after a decision / owner number: an optional " a" sub-letter (only before ')', ':', ',' or the end) and a list of
   more numbers ("52/53", "2062 / 2073", "1027 and 1028"); returns the end */
inline size_t NumberTail(const std::string& s, size_t j)
{
    for (;;)
    {
        if (At(s, j) == ' ' && Low(At(s, j + 1)) && !Word(At(s, j + 2)))
        {
            const char c = At(s, j + 2);
            if (c == ')' || c == ':' || c == ',' || c == '\0' || c == '\r' || c == '\n') { j += 2; continue; }
        }
        const char* const seps[] = { " / ", "/", ", ", " and " };
        bool more = false;
        for (size_t k = 0; k < sizeof(seps) / sizeof(seps[0]) && !more; ++k)
        {
            const size_t n = std::strlen(seps[k]);
            if (Starts(s, j, seps[k]) && Digits(s, j + n) >= 2 && !Word(At(s, j + n + Digits(s, j + n)))) { j += n + Digits(s, j + n); more = true; }
        }
        if (!more) return j;
    }
}

/* i is inside a memory address as the mod's logs print one: 16 hex digits in comma groups of 3 ("0,000,000,1F0,D36,6D0",
   "0,000,000,0D9,C02,F80_ExitGameButton" - a game widget's name), whose groups "D36" / "C02" read as step codes. */
inline bool Hex(char c) { return Dig(c) || (c >= 'A' && c <= 'F'); }
inline bool InAddress(const std::string& s, size_t i)
{
    size_t a = i, b = i;
    while (a > 0 && (Hex(s[a - 1]) || (s[a - 1] == ',' && a >= 2 && Hex(s[a - 2])))) --a;
    while (b < s.size() && (Hex(s[b]) || (s[b] == ',' && Hex(At(s, b + 1))))) ++b;
    if (b - a != 21 || (a > 0 && Word(s[a - 1]))) return false;
    for (size_t k = a; k < b; ++k)
        if ((k - a) % 4 == 1 ? s[k] != ',' : !Hex(s[k])) return false;
    return true;
}

/* A short plan or step code standing alone after a space or an opening mark: PP3, PP6', M11a, E38, E22b-3, C2-b, S2-62,
   W3-g, K2, L3, R5, Q12, U2, N1b, G1-b (one of the letters below, then 1 or 2 digits, then at most one small letter, a
   "'" and a "-" with one small letter or 1-2 digits). Left alone: a hex byte (A-F with one digit and nothing after it:
   "E0", "C3", "E8"), a group of a printed address (InAddress), function keys and the other letters (F5, P12, H12, B12), and anything a word character follows. */
inline size_t ShortCode(const std::string& s, size_t i)
{
    if (!OpenBefore(s, i)) return i;
    if (i > 0 && s[i - 1] == ',' && InAddress(s, i)) return i;   /* a group of a printed address */
    const char c = s[i];
    size_t j = i + 1;
    if (c == 'P') { if (At(s, i + 1) != 'P') return i; j = i + 2; }
    else if (!(c == 'M' || c == 'E' || c == 'C' || c == 'S' || c == 'K' || c == 'D' || c == 'W' || c == 'L' || c == 'R' || c == 'Q'
               || c == 'U' || c == 'J' || c == 'N' || c == 'G' || c == 'A')) return i;
    const size_t d = Digits(s, j);
    if (d == 0 || d > 2) return i;
    size_t e = j + d;
    bool tail = false;
    if (Low(At(s, e)) && !Word(At(s, e + 1))) { ++e; tail = true; }
    if (At(s, e) == '\'') { ++e; tail = true; }
    if (At(s, e) == '-')
    {
        if (Low(At(s, e + 1)) && !Word(At(s, e + 2))) { e += 2; tail = true; }
        else if (Dig(At(s, e + 1)) && Digits(s, e + 1) <= 2 && !Word(At(s, e + 1 + Digits(s, e + 1)))) { e += 1 + Digits(s, e + 1); tail = true; }
    }
    if (Word(At(s, e))) return i;
    if (j == i + 1 && c >= 'A' && c <= 'F' && d == 1 && !tail) return i;   /* a hex byte */
    return e;
}

/* A plan step "P" with 1 or 2 digits where only a code stands: right after an opening "(" ("(P25)", "(P2: animal drops",
   "(P94 / P109, x)") or right after a bracket label's "] " ("[TALK] P25 req=", "[BUILD] P87 copy list"). Anywhere else
   it stays: "P12" and the crash report's fields P1 .. P8 are real text. */
inline size_t LabelCode(const std::string& s, size_t i)
{
    if (s[i] != 'P' || i == 0) return i;
    if (!(s[i - 1] == '(' || (i >= 2 && s[i - 1] == ' ' && s[i - 2] == ']'))) return i;
    const size_t d = Digits(s, i + 1);
    if (d == 0 || d > 2 || Word(At(s, i + 1 + d))) return i;
    return i + 1 + d;
}

/* A step code joined by a space, ", " or " / " to a reference just found ("M11 C5", "F1688 D1", "M7a A1"): a capital,
   1 or 2 digits and at most one small letter. Standing alone these are hex bytes, keys or real text (E8, F5, C3, H12) and
   stay; Chain() below is the only caller. */
inline size_t JoinedCode(const std::string& s, size_t i)
{
    if (!Up(s[i])) return i;
    const size_t d = Digits(s, i + 1);
    if (d == 0 || d > 2) return i;
    size_t e = i + 1 + d;
    if (Low(At(s, e)) && !Word(At(s, e + 1))) ++e;
    if (Word(At(s, e))) return i;
    return e;
}

/* One work reference starting at i: returns its end, or i when none starts there. */
/* A review finding tag (H-4, L-6, U-13, C-1, M-2, P-16, D-2), a dashed finding id (F-15863), a review round's name
   (READOUT-b, AUD-b), a review rank tag (HIGH-2) (review MED 1, review LOW 5, review 1), and a decision list's leftover sub-letters
   (the "a / 1517 a" of "owner 1512 a / 1517 a", "/ 1513 a"): the end, or i. i is not inside a word. */
inline size_t ExtraTag(const std::string& s, size_t i)
{
    const char c = s[i];
    const char p1 = i > 0 ? s[i - 1] : '\0', p2 = i > 1 ? s[i - 2] : '\0';
    if (!OpenBefore(s, i) && !(Dig(c) && (p1 == '/' || p1 == ' '))) return i;
    if (std::strchr("HLUCMPDF", c) != 0 && c != '\0' && At(s, i + 1) == '-')
    {
        const size_t d = Digits(s, i + 2);
        if (c != 'F' && d >= 1 && d <= 2 && !Word(At(s, i + 2 + d))) return i + 2 + d;
        if (c == 'F' && d >= 4 && d <= 5 && !Word(At(s, i + 2 + d))) return i + 2 + d;
    }
    if (Up(c))
    {
        size_t j = i;
        while (Up(At(s, j))) ++j;
        if (j - i >= 3 && At(s, j) == '-' && Low(At(s, j + 1)) && !Word(At(s, j + 2))) return j + 2;
        const size_t d = Digits(s, j + 1);
        const std::string w = s.substr(i, j - i);
        if ((w == "HIGH" || w == "MED" || w == "LOW") && At(s, j) == '-' && d >= 1 && d <= 2 && !Word(At(s, j + 1 + d))) return j + 1 + d;   /* HIGH-2 */
    }
    if (c == 'r' && Starts(s, i, "review "))
    {
        size_t j = i + 7;
        if (Starts(s, j, "MED ")) j += 4;
        else if (Starts(s, j, "LOW ")) j += 4;
        else if (Starts(s, j, "HIGH ")) j += 5;
        const size_t d = Digits(s, j);
        if (d >= 1 && d <= 2 && !Word(At(s, j + d))) return j + d;
        return i;
    }
    if (Low(c) && !Word(At(s, i + 1)) && Starts(s, i + 1, " / "))
    {
        const size_t d = Digits(s, i + 4);
        if (d < 3 || d > 4) return i;
        size_t j = i + 4 + d;
        if (At(s, j) == ' ' && Low(At(s, j + 1)) && !Word(At(s, j + 2))) j += 2;
        return j;
    }
    if (Dig(c) && p1 == ' ' && p2 == '/')   /* "/ 1513 a" - a plain "50/100 h" stays */
    {
        const size_t d = Digits(s, i);
        if (d >= 3 && d <= 4 && At(s, i + d) == ' ' && Low(At(s, i + d + 1)) && !Word(At(s, i + d + 2))) return i + d + 2;
    }
    return i;
}

inline size_t Token(const std::string& s, size_t i)
{
    const size_t n = s.size();
    const char c = s[i];
    const char prev = i > 0 ? s[i - 1] : ' ';
    if (Word(prev)) return i;
    {
        const size_t sc = ShortCode(s, i);
        if (sc > i) return sc;
        const size_t lc = LabelCode(s, i);
        if (lc > i) return lc;
        const size_t xt = ExtraTag(s, i);
        if (xt > i) return xt;
    }
    if (c == 'T')
    {
        if (At(s, i + 1) == '-')   /* a work item: T-1587, with the sub-tags right after it (" B4-3 M4") */
        {
            const size_t d = Digits(s, i + 2);
            if (d < 2 || d > 5 || Word(At(s, i + 2 + d))) return i;
            size_t j = i + 2 + d;
            for (;;)
            {
                if (At(s, j) != ' ' || !Up(At(s, j + 1)) || !Dig(At(s, j + 2))) break;
                size_t k = j + 2 + Digits(s, j + 2);
                if (At(s, k) == '-' && Dig(At(s, k + 1))) k += 1 + Digits(s, k + 1);
                const char e = At(s, k);
                if (!(e == ' ' || e == ':' || e == ')' || e == ',' || e == ';' || e == '\0' || e == '\r' || e == '\n')) break;
                j = k;
            }
            return j;
        }
        const size_t d = Digits(s, i + 1);   /* a run id: T3463, also inside a tag ("F-T3446-ORIGINSPOT") */
        if (d >= 3 && d <= 5 && !Word(At(s, i + 1 + d)) && (OpenBefore(s, i) || prev == '-')) return i + 1 + d;
        return i;
    }
    if (c == 'F' || c == 'P' || c == 'H')   /* a finding id (F2514), a probe or plan step (P351, P7i, P105g), a hypothesis (H069) */
    {
        const size_t d = Digits(s, i + 1);
        size_t e = i + 1 + d;
        bool ok = c == 'F' ? (d >= 3 && d <= 5) : d == 3;
        if (c == 'P' && d >= 1 && d <= 3 && Low(At(s, e)))   /* one or two small letters right after: P7i, P105g, P8j */
        {
            size_t k = e;
            while (k < e + 2 && Low(At(s, k))) ++k;
            if (!Word(At(s, k))) { e = k; ok = true; }
        }
        if (ok && !Word(At(s, e)) && OpenBefore(s, i)) return e;
        return i;
    }
    if (c == 'd' || c == 'D')   /* "decision 52", "decisions 52/53" */
    {
        size_t j = i;
        if (Starts(s, i + 1, "ecisions ")) j = i + 10;
        else if (Starts(s, i + 1, "ecision ")) j = i + 9;
        else return i;
        const size_t d = Digits(s, j);
        if (d == 0 || (Word(At(s, j + d)) && !Low(At(s, j + d))) || (At(s, j + d) == '-' && Dig(At(s, j + d + 1)))) return i;
        j += d;
        if (Low(At(s, j)) && !Word(At(s, j + 1))) ++j;   /* "owner 97a" style */
        else if (Word(At(s, j))) return i;
        return NumberTail(s, j);
    }
    if (c == 'o' || c == 'O')   /* "owner 2091 a", "owner decision 1807" - a seat number (owner 0 .. owner 99) stays */
    {
        if (!Starts(s, i + 1, "wner ")) return i;
        size_t j = i + 6;
        const bool rule = Starts(s, j, "rule "), dec = Starts(s, j, "decision ") || rule;
        if (dec) j += rule ? 5 : 9;
        const size_t d = Digits(s, j);
        if (d == 0 || (!dec && d < 3) || (At(s, j + d) == '-' && Dig(At(s, j + d + 1)))) return i;
        j += d;
        if (Low(At(s, j)) && !Word(At(s, j + 1))) ++j;
        else if (Word(At(s, j))) return i;
        return NumberTail(s, j);
    }
    if (c == 'r' && Starts(s, i, "review-") && Word(At(s, i + 7)))   /* a review tag: review-b10 */
    {
        size_t j = i + 7;
        while (j < n && (Word(s[j]) || (s[j] == '-' && Word(At(s, j + 1))))) ++j;
        return j;
    }
    if (Word(c) && !Word(prev))   /* a source place: store.cpp:812, coop_log.h:40 */
    {
        size_t j = i;
        while (j < n && Word(s[j])) ++j;
        if (At(s, j) != '.') return i;
        size_t e = j + 1;
        if (Starts(s, e, "cpp:")) e += 4;
        else if (Starts(s, e, "inl:")) e += 4;
        else if (Starts(s, e, "h:")) e += 2;
        else return i;
        const size_t d = Digits(s, e);
        if (d == 0 || Word(At(s, e + d))) return i;
        return e + d;
    }
    return i;
}

/* Another reference joined to the one ending at b ("T-1587/T-1590", "(T-1587, F2514)"): the joined end, or b. */
inline size_t Chain(const std::string& s, size_t b)
{
    for (;;)
    {
        const char* const seps[] = { " / ", "/", ", ", "; ", " and ", " + ", " " };
        bool more = false;
        for (size_t k = 0; k < sizeof(seps) / sizeof(seps[0]) && !more; ++k)
        {
            const size_t m = std::strlen(seps[k]);
            if (!Starts(s, b, seps[k]) || b + m >= s.size()) continue;
            size_t e = Token(s, b + m);
            if (e == b + m && (k == 0 || k == 2 || k == 6)) e = JoinedCode(s, b + m);   /* " / ", ", ", " " */
            if (e > b + m) { b = e; more = true; }
        }
        if (!more) return b;
    }
}

inline bool LineEnd(char c) { return c == '\0' || c == '\r' || c == '\n'; }

/* The part of s to remove for the reference [a, b): the reference itself and the marks around it that would be left over. */
inline void Span(const std::string& s, size_t a, size_t b, size_t* from, size_t* to)
{
    const char L = a > 0 ? s[a - 1] : '\0';
    const char R = At(s, b);
    const char close = L == '(' ? ')' : (L == '[' ? ']' : '\0');
    *from = a; *to = b;
    if (close != '\0')
    {
        if (R == close)
        {
            *from = a - 1; *to = b + 1;
            if (a >= 2 && s[a - 2] == ' ') *from = a - 2;
            else if ((a < 2 || s[a - 2] == '\n') && At(s, b + 1) == ' ') *to = b + 2;
        }
        else if (Starts(s, b, ": ") || Starts(s, b, ", ") || Starts(s, b, "; ")) *to = b + 2;
        else if (Starts(s, b, " - ")) *to = b + 3;
        else if (R == ':' || R == ' ') *to = b + 1;
        return;
    }
    if (R == ')' || R == ']')
    {
        if (a >= 2 && (s.compare(a - 2, 2, ", ") == 0 || s.compare(a - 2, 2, "; ") == 0)) *from = a - 2;
        else if (a >= 3 && s.compare(a - 3, 3, " - ") == 0) *from = a - 3;
        else if (L == ' ') *from = a - 1;
        return;
    }
    if (L == '-' && R == '-') { *to = b + 1; return; }
    if (L == '-') { *from = a - 1; return; }
    if (R == '-' && Word(At(s, b + 1))) { *to = b + 1; return; }
    if (Starts(s, b, ": ") || Starts(s, b, ", ")) { *to = b + 2; return; }
    if (R == ' ' && (L == ' ' || L == '\0' || L == '\n' || L == '\t')) { *to = b + 1; return; }
    if (LineEnd(R) || R == ':')
    {
        if (R == ':') *to = b + 1;
        if (a >= 3 && s.compare(a - 3, 3, " - ") == 0) *from = a - 3;
        else if (a >= 2 && (s.compare(a - 2, 2, ", ") == 0 || s.compare(a - 2, 2, "; ") == 0 || s.compare(a - 2, 2, ": ") == 0)) *from = a - 2;
        else if (L == ' ') *from = a - 1;
        return;
    }
    if (L == ' ') *from = a - 1;
}

/* The line with every work reference taken out, from character `start` on (the part before it - a time stamp, the
   mod's name - is never read). Returns true when anything was removed. */
inline bool Scrub(std::string& s, size_t start = 0)
{
    const size_t n = s.size();
    size_t i = start;
    while (i < n && !Dig(s[i])) ++i;
    if (i >= n) return false;   /* no digit, no number */
    std::string out;
    size_t copied = 0;   /* s[0, copied) is decided */
    bool any = false;
    for (i = start; i < n; )
    {
        const size_t e = Token(s, i);
        if (e == i) { ++i; continue; }
        const size_t b = Chain(s, e);
        size_t from = i, to = b;
        Span(s, i, b, &from, &to);
        if (from < copied) from = copied;
        if (from < start) from = start;
        if (!any) { out.reserve(n); any = true; }
        out.append(s, copied, from - copied);
        copied = to > n ? n : to;
        i = copied > i ? copied : i + 1;
    }
    if (!any) return false;
    out.append(s, copied, n - copied);
    s.swap(out);
    return true;
}
}   /* namespace swworknum */

#endif
