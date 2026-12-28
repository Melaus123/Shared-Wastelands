/* src/common/bodymatch.h - DOES THE BODY DRAWN FIT THE PERSON'S RACE AND SEX ON RECORD? (log only, no repair)
 *
 * Nothing in here reads engine memory or calls the operating system, so the offline suite drives it directly.
 *
 * WHAT IS COMPARED. The name of the mesh the game really draws as a person's body, against the race record's own two body files
 * (its "male mesh" / "female mesh" file fields) and its string id - so a race a mod adds is judged by its own data, with no list
 * of names. The engine draws a body under one of two kinds of name (0x7C030):
 *   <body file>.mesh, sometimes with an ending ('human_male.mesh_morph_3')            - a file name
 *   <race id>_<whole number>_<Male|Female><number>, sometimes with 'SLAVE' at the end - a shared body made for a race and a sex
 * A file name tells the sex and the body, not the race: many races share the human files, and a person of one of them drawn as
 * another reads as fitting. The other kind names both.
 *
 * A race with one file for both sexes looks the same either way, so its sex is not judged. A race with no file for the sex on
 * record gets the engine's own choice of file (0x52C290), so a file name cannot be judged there.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef COOP_COMMON_BODYMATCH_H
#define COOP_COMMON_BODYMATCH_H

#include <string>
#include <sstream>
#include <locale>

namespace bodymatch {

enum { kFits = 0, kDiffers = 1, kCannotTell = 2 };
enum { kWhatRace = 1, kWhatSex = 2, kWhatFile = 4 };            /* what differs (a sum) */
enum { kNameNone = 0, kNameFile = 1, kNameShared = 2, kNameUnknown = 3 };

/* The lines of one kind a game writes; after that they are only counted (the bodyCheck counts on the look report line). */
enum { kLineCap = 40, kLineCapOthers = 10 };                     /* a player's people / everyone else (record changes only) */
/* A body asked about is looked at this often until it stands built, and given up after kGiveUpMs (asked again at its next build). */
enum { kLookGapMs = 250, kGiveUpMs = 60000 };

struct MeshName
{
    int kind;             /* kName* */
    std::string race;     /* kNameShared: the race id in the name */
    int female;           /* kNameShared: 1 / 0 */
    std::string file;     /* kNameFile: the body file, ending taken off, lower case */
    MeshName() : kind(kNameNone), female(-1) {}
};

inline std::string Lower(const std::string& s)
{
    std::string r = s;
    for (size_t i = 0; i < r.size(); ++i) if (r[i] >= 'A' && r[i] <= 'Z') r[i] = (char)(r[i] - 'A' + 'a');
    return r;
}

/* The file's own name, lower case: ".\data\character\meshes\bone\bone_male.mesh" -> "bone_male.mesh" */
inline std::string FileOf(const std::string& path)
{
    const size_t at = path.find_last_of("/\\");
    return Lower(at == std::string::npos ? path : path.substr(at + 1));
}

/* Takes `word` off the end of *s when it is there (case kept). */
inline bool CutEnd(std::string* s, const char* word)
{
    const std::string w(word);
    if (s->size() < w.size() || s->compare(s->size() - w.size(), w.size(), w) != 0) return false;
    s->erase(s->size() - w.size());
    return true;
}

inline MeshName ParseMesh(const std::string& drawn)
{
    MeshName m;
    if (drawn.empty()) return m;
    m.kind = kNameUnknown;
    /* read from the end: a race id may hold '_' and digits itself */
    std::string t = drawn;
    CutEnd(&t, "SLAVE");
    size_t e = t.size();
    while (e > 0 && t[e - 1] >= '0' && t[e - 1] <= '9') --e;
    if (e < t.size())
    {
        t.erase(e);
        const int female = CutEnd(&t, "_Female") ? 1 : (CutEnd(&t, "_Male") ? 0 : -1);
        const size_t us = (female >= 0) ? t.rfind('_') : std::string::npos;
        if (us != std::string::npos && us > 0 && us + 1 < t.size()
            && t.find_first_not_of("0123456789+-.e", us + 1) == std::string::npos)
        {
            m.kind = kNameShared; m.race = t.substr(0, us); m.female = female;
            return m;
        }
    }
    const std::string low = Lower(drawn);
    const std::string ext(".mesh");
    for (size_t at = low.find(ext); at != std::string::npos; at = low.find(ext, at + 1))
    {
        const size_t end = at + ext.size();
        if (at == 0 || (end < low.size() && low[end] != '_')) continue;
        m.kind = kNameFile; m.file = FileOf(low.substr(0, end));
        return m;
    }
    return m;
}

/* The decision. drawn = the drawn mesh's name ("" = none or unreadable); raceId / female = the person's race id and sex on record
   ("" / -1 = unread); maleFile / femaleFile = the race record's two body files (paths; "" = none). *what: kWhat* of a kDiffers. */
inline int Judge(const std::string& drawn, const std::string& raceId, int female, const std::string& maleFile,
                 const std::string& femaleFile, int* what)
{
    *what = 0;
    if (raceId.empty() || (female != 0 && female != 1)) return kCannotTell;
    const MeshName m = ParseMesh(drawn);
    const std::string own = FileOf(female == 1 ? femaleFile : maleFile), other = FileOf(female == 1 ? maleFile : femaleFile);
    if (m.kind == kNameShared)
    {
        const bool oneFile = !own.empty() && own == other;
        if (m.race != raceId) *what |= kWhatRace;
        if (m.female != female && !oneFile) *what |= kWhatSex;
        return *what != 0 ? kDiffers : kFits;
    }
    if (m.kind != kNameFile || own.empty()) return kCannotTell;
    if (m.file == own) return kFits;
    *what = (m.file == other) ? kWhatSex : kWhatFile;
    return kDiffers;
}

/* ONE LINE PER PERSON AND STATE. `said` = the state last written ("" = it was right). A name's counting number is not part of a
   state: a rebuild that draws the same wrong body again writes nothing. */
struct SayState
{
    std::string said;
};
enum { kSayNothing = 0, kSayWrong = 1, kSayRighted = 2 };
inline int SayStep(SayState* s, int verdict, const std::string& drawn, const std::string& raceId, int female)
{
    if (verdict == kCannotTell) return kSayNothing;
    if (verdict == kFits)
    {
        if (s->said.empty()) return kSayNothing;
        s->said.clear();
        return kSayRighted;
    }
    const MeshName m = ParseMesh(drawn);
    const std::string now = raceId + (female == 1 ? "|f|" : "|m|") + m.race + m.file + (m.female == 1 ? "|f" : m.female == 0 ? "|m" : "|");
    if (now == s->said) return kSayNothing;
    s->said = now;
    return kSayWrong;
}

/* THE RACE AND SEX ON RECORD, followed per person from their first look on. RecordStep: 1 = it changed since (and is remembered);
   0 = the same, unread, or the first one seen - a fresh copy's template may have rolled another sex or race, that is ordinary. */
struct RecordSeen
{
    bool known;
    std::string race;
    int female;
    RecordSeen() : known(false), female(-1) {}
};
inline int RecordStep(RecordSeen* s, const std::string& race, int female)
{
    if (race.empty() || (female != 0 && female != 1)) return 0;
    const bool changed = s->known && (s->race != race || s->female != female);
    s->known = true; s->race = race; s->female = female;
    return changed ? 1 : 0;
}

/* The engine takes a look's race from this game's own records; a look with no race, or one this game does not know, gets Human
   (Greenlander) for good (0x5378D0). lookRace = the race id the look names, onRecord = the race id held once it was put on. */
inline bool FellBack(const std::string& lookRace, const std::string& onRecord)
{
    return !onRecord.empty() && lookRace != onRecord;
}

inline std::string Num(long long v)
{
    std::stringstream ss;
    ss.imbue(std::locale::classic());
    ss << v;
    return ss.str();
}
inline std::string SexWord(int female) { return female == 1 ? "female" : female == 0 ? "male" : "sex unread"; }
inline std::string AgoWords(long long ms) { return ms < 0 ? std::string("not seen here") : Num(ms) + " ms ago"; }

/* What one line says; the caller fills it in. */
struct Facts
{
    unsigned int uid;
    std::string whose, name, tmpl;          /* "another player's" / "this game's own" / "not a player's"; the shown name; the template */
    std::string raceName, raceId;           /* on record on this game */
    int female;
    std::string maleFile, femaleFile, drawn;
    long long madeMs, lookMs;               /* since the copy was made / since the last look came (own: was sent); -1 = not seen */
    std::string lookRace;                   /* the race id that look named */
    int lookFemale;
    bool lookWaits;                         /* a look that came is not put on yet */
    bool own;
    Facts() : uid(0), female(-1), madeMs(-1), lookMs(-1), lookFemale(-1), lookWaits(false), own(false) {}
};

inline std::string WhoWords(const Facts& f)
{
    std::string s = "uid=" + Num((long long)f.uid);
    s += " (" + f.whose;
    s += ") name='" + f.name;
    s += "' template='" + f.tmpl + "'";
    return s;
}
inline std::string RecordWords(const Facts& f)
{
    std::string s = "race='" + f.raceName;
    s += "' (" + f.raceId;
    s += ") " + SexWord(f.female);
    return s;
}

/* line = how many of this kind were written, this one included; cap: the last one says so */
inline std::string LastWords(unsigned int line, unsigned int cap) { return line >= cap ? "; the last line of this kind, more are only counted" : ""; }

inline std::string WrongLine(const Facts& f, int what, unsigned int line)
{
    std::string s = "[LOOKRES] body check " + WhoWords(f);
    s += " is DRAWN WRONG: on record " + RecordWords(f);
    s += ", drawn '" + f.drawn + "' =";
    if ((what & kWhatRace) != 0) s += " another race's body";
    if ((what & kWhatSex) != 0) s += (what & kWhatRace) != 0 ? " of the other sex" : " the other sex's body";
    if ((what & kWhatFile) != 0) s += " not a body file of that race";
    s += " (that race's files: male '" + FileOf(f.maleFile);
    s += "' female '" + FileOf(f.femaleFile) + "'";
    if (ParseMesh(f.drawn).kind == kNameFile) s += "; a file name tells the sex and the body, not the race, since races share files";
    s += "); ";
    if (!f.own) s += "copy made " + AgoWords(f.madeMs) + "; ";
    s += std::string("last look ") + (f.own ? "sent " : "came ") + AgoWords(f.lookMs);
    if (f.lookMs >= 0) s += " and said race " + (f.lookRace.empty() ? std::string("none") : f.lookRace) + " " + SexWord(f.lookFemale);
    if (f.lookWaits) s += ", not put on yet";
    return s + LastWords(line, kLineCap);
}
inline std::string RightedLine(const Facts& f, unsigned int line)
{
    std::string s = "[LOOKRES] body check " + WhoWords(f);
    s += " is drawn right again: on record " + RecordWords(f);
    s += ", drawn '" + f.drawn + "'";
    return s + LastWords(line, kLineCap);
}
/* wasRace / wasFemale -> f's race and sex; road = how it came about */
inline std::string RecordLine(const Facts& f, const std::string& wasRace, int wasFemale, const char* road, unsigned int line, unsigned int cap)
{
    std::string s = "[LOOKRES] race/sex on record CHANGED " + WhoWords(f);
    s += ": from " + wasRace + " " + SexWord(wasFemale);
    s += " to " + RecordWords(f);
    s += std::string(" by ") + road;
    return s + LastWords(line, cap);
}
inline std::string FellBackLine(const Facts& f, const std::string& lookRace, const char* road, unsigned int line, unsigned int cap)
{
    std::string s = "[LOOKRES] race/sex on record NOT THE LOOK'S " + WhoWords(f);
    s += ": the look names race " + (lookRace.empty() ? std::string("none") : lookRace);
    s += " and this game holds " + RecordWords(f);
    s += std::string(", seen at ") + road + " - a race the game does not know becomes Human";
    return s + LastWords(line, cap);
}

struct Counts
{
    long checked, wrong, righted, unknownMesh, gaveUp, recordChanges, fellBack;
    Counts() : checked(0), wrong(0), righted(0), unknownMesh(0), gaveUp(0), recordChanges(0), fellBack(0) {}
};
inline std::string CountsToken(const Counts& c, long wrongNow, long waitingNow)
{
    std::string s = " bodyCheck[checked,wrong,righted,wrongNow,unknownMesh,gaveUp,waitingNow,recordChanges,fellBack]=";
    s += Num(c.checked) + "," + Num(c.wrong);
    s += "," + Num(c.righted) + "," + Num(wrongNow);
    s += "," + Num(c.unknownMesh) + "," + Num(c.gaveUp);
    s += "," + Num(waitingNow) + "," + Num(c.recordChanges);
    s += "," + Num(c.fellBack);
    return s;
}

}   /* namespace bodymatch */
#endif
