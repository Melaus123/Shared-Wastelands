/* setowed.h - a squad's stored set that is taken now and laid into the squad's file later, and the persons a game keeps, in memory.
   A big squad's set is put together only when somebody reads the squad's file, or a little in each frame: an awake squad's file is
   seldom read before its next write replaces it. Shared by the plugin (store.cpp) and the offline suite. */
#pragma once
#include "personrec.h"
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace personrec {

/* the uid of a kept person's file name, chr.<uid>.person; 0 = another file */
inline unsigned int KeptFileUid(const std::string& name)
{
    const std::string head = "chr.", tail = ".person";
    if (name.size() <= head.size() + tail.size() || name.compare(0, head.size(), head) != 0 || name.compare(name.size() - tail.size(), tail.size(), tail) != 0) return 0;
    unsigned long long u = 0;
    for (size_t i = head.size(); i < name.size() - tail.size(); ++i)
    {
        if (name[i] < '0' || name[i] > '9') return 0;
        u = u * 10 + (unsigned long long)(name[i] - '0');
        if (u > 0xFFFFFFFFULL) return 0;
    }
    return name == PersonId((unsigned int)u) + tail ? (unsigned int)u : 0;
}
/* THE PERSONS THIS GAME KEEPS (chr.<uid>.person), in memory after the first read or write, so that no lay reads their files. A row with
   no bytes: looked for on the disk, none there. Put before the file is written, so a read after a write has the new bytes whether the
   file is written yet or not. A file read ahead fills a row only where there is none (PutRead): what was put since is newer. `disk` has
   the files with no row; once the folder is listed, somebody in neither has no file, and nothing is looked for. Over a limit the parts
   used longest ago are let go of (Trim), their stamp stays in `disk`. Forget drops every row (they are read from the disk again): only
   while no file of them waits to be written */
enum { kFileNone = 0, kFileStamped = 1, kFileNotRead = 2, kFileNotListed = 3 };   /* On: no file; a file with this stamp; a file not read yet; the folder is not listed yet */
struct KeptParts
{
    std::map<unsigned int, SetPerson> rows;
    unsigned long long                bytes;
    std::map<unsigned int, std::pair<int, long long> > disk;   /* uid -> 1 and his stamp, or 0: not read yet */
    std::map<unsigned int, unsigned long long>         used;
    unsigned long long                uses;
    int                               listed;
    KeptParts() : bytes(0), uses(0), listed(0) {}
    void Touch(unsigned int uid) { used[uid] = ++uses; }
    void Listed(const std::vector<unsigned int>& uids)
    {
        for (size_t i = 0; i < uids.size(); ++i) if (uids[i] != 0 && rows.count(uids[i]) == 0) disk.insert(std::make_pair(uids[i], std::make_pair(0, 0LL)));
        listed = 1;
    }
    /* what is known of a file of uid's while he has no row (kFile*) */
    int On(unsigned int uid, long long* at) const
    {
        const std::map<unsigned int, std::pair<int, long long> >::const_iterator d = disk.find(uid);
        if (d == disk.end()) return listed != 0 ? kFileNone : kFileNotListed;
        *at = d->second.second;
        return d->second.first != 0 ? kFileStamped : kFileNotRead;
    }
    void PutRead(unsigned int uid, const SetPerson& p) { if (rows.count(uid) == 0) (void)Put(uid, p); }
    /* over `most` bytes: the rows used longest ago go until three quarters are left */
    void Trim(unsigned long long most)
    {
        if (bytes <= most) return;
        std::vector<std::pair<unsigned long long, unsigned int> > o;
        for (std::map<unsigned int, SetPerson>::const_iterator r = rows.begin(); r != rows.end(); ++r)
            if (!r->second.bytes.empty()) { const std::map<unsigned int, unsigned long long>::const_iterator u = used.find(r->first); o.push_back(std::make_pair(u != used.end() ? u->second : 0ULL, r->first)); }
        std::sort(o.begin(), o.end());
        for (size_t i = 0; i < o.size() && bytes > most / 4 * 3; ++i)
        {
            const std::map<unsigned int, SetPerson>::iterator r = rows.find(o[i].second);
            disk[r->first] = std::make_pair(1, r->second.writtenAt);
            bytes -= r->second.bytes.size();
            used.erase(r->first); rows.erase(r);
        }
    }
    const SetPerson* Find(unsigned int uid) const   /* 0 = not looked for yet */
    {
        const std::map<unsigned int, SetPerson>::const_iterator r = rows.find(uid);
        return r != rows.end() ? &r->second : 0;
    }
    const SetPerson* Put(unsigned int uid, const SetPerson& p)
    {
        SetPerson& r = rows[uid];
        bytes -= r.bytes.size();
        r = p; r.uid = uid;
        bytes += r.bytes.size();
        disk.erase(uid); Touch(uid);
        return &r;
    }
    void Forget() { rows.clear(); disk.clear(); used.clear(); bytes = 0; listed = 0; }
};

/* what a lay asks the running game */
struct LayFacts
{
    virtual ~LayFacts() {}
    virtual void Uids(const std::string& worldId, const RecordSet& s, std::set<unsigned int>* elsewhere) = 0;   /* the listed people alive here in another squad */
    virtual void Handle(const std::string& worldId, const RecordSet& s, const std::vector<uidkeep::Entry>& lh, size_t i, std::set<unsigned int>* elsewhere) = 0;   /* the same by the handle of listed entry i */
    virtual bool Kept(unsigned int uid, SetPerson* p) = 0;   /* the part this game keeps of him */
};
enum { kLayStart = 0, kLayJudge = 1, kLayOrder = 2, kLayAdd = 3, kLayFinish = 4, kLayDone = 5 };
/* an arrival as it came, for a set that turns out to be waiting for somebody: it is held and laid again like one found waiting at once */
struct LayArrival
{
    std::string squadSid, factionName; float x, y, z; int owner; unsigned recFlags; unsigned long long seq; std::vector<char> bytes;
    LayArrival() : x(0), y(0), z(0), owner(0), recFlags(0), seq(0) {}
    void Swap(LayArrival* o)
    {
        squadSid.swap(o->squadSid); factionName.swap(o->factionName); bytes.swap(o->bytes);
        std::swap(x, o->x); std::swap(y, o->y); std::swap(z, o->z); std::swap(owner, o->owner); std::swap(recFlags, o->recFlags); std::swap(seq, o->seq);
    }
};
/* one set being laid. Not copied once its work has begun (run points into it) */
struct LayJob
{
    LayArrival                        came;
    int                               on;                  /* 1 = this set waits to be laid (the caller's mark) */
    int                               queued;              /* 1 = put together, and the writer thread has its file to write; it waits until that is on the disk */
    std::vector<unsigned int>         wants;               /* listed people whose kept part is being read from the disk: no work on it before they are there */
    std::string                       worldId;
    long long                         writtenAt, prevAt;   /* the arriving record's stamp; the stamp of the record whose bytes the file holds until then */
    unsigned long long                prevSeq, stamp;      /* that record's version; this job's own number (LayBook) */
    RecordSet                         s;
    int                               stage, frames;       /* frames: how many frames worked on it (the caller's count) */
    double                            ms;                  /* the work's time (the caller's count) */
    std::vector<uidkeep::Entry>       listed;
    size_t                            judged;
    std::set<unsigned int>            elsewhere;
    std::vector<unsigned int>         order, missing;
    std::vector<SetPerson>            ps;
    LayCount                          count;
    AsmRun                            run;
    int                               result, detail;
    unsigned int                      which;
    std::vector<char>                 whole;               /* the squad's file, when result is kOk */
    LayJob() : on(0), queued(0), writtenAt(0), prevAt(0), prevSeq(0), stamp(0), stage(kLayStart), frames(0), ms(0), judged(0), result(kOk), detail(0), which(0) {}
};
inline void SwapSets(RecordSet* a, RecordSet* b)
{
    a->shell.swap(b->shell); a->shellUids.swap(b->shellUids); a->persons.swap(b->persons); a->gone.swap(b->gone);
}
/* the listed people the set carries no bytes of */
inline std::vector<unsigned int> NotCarried(const RecordSet& s)
{
    std::set<unsigned int> has;
    for (size_t i = 0; i < s.persons.size(); ++i) if (!s.persons[i].bytes.empty()) has.insert(s.persons[i].uid);
    std::vector<unsigned int> out;
    for (size_t i = 0; i < s.shellUids.size(); ++i) if (s.shellUids[i] != 0 && has.count(s.shellUids[i]) == 0) out.push_back(s.shellUids[i]);
    return out;
}
/* 1 = this set may be laid later: nobody it lists can turn out to be missing (unknown: the listed people with no bytes in the set nor
   here), and what can be seen wrong with it now is not (a 0 uid, a uid twice, a shell that is no empty squad file). Else it is laid at once,
   which holds it or refuses it as it arrives */
inline int LayMayWait(const RecordSet& s, size_t unknown)
{
    if (unknown != 0 || s.shellUids.empty()) return 0;
    std::set<unsigned int> seen;
    for (size_t i = 0; i < s.shellUids.size(); ++i) if (s.shellUids[i] == 0 || !seen.insert(s.shellUids[i]).second) return 0;
    return EmptySquadFile(s.shell);
}
/* one part of a job's work: one listed person judged, the order made, one person added, or the file written out. 1 = more to do,
   0 = done (result; whole when kOk) */
inline int LayStep(LayJob* j, LayFacts* f)
{
    if (j->stage == kLayStart)
    {
        f->Uids(j->worldId, j->s, &j->elsewhere);
        if (!j->s.shell.empty()) j->listed = ListedUids(&j->s.shell[0], j->s.shell.size());
        j->judged = 0; j->stage = kLayJudge;
        return 1;
    }
    if (j->stage == kLayJudge)
    {
        if (j->judged < j->listed.size()) { f->Handle(j->worldId, j->s, j->listed, j->judged, &j->elsewhere); ++j->judged; return 1; }
        j->stage = kLayOrder;
        return 1;
    }
    if (j->stage == kLayOrder)
    {
        std::map<unsigned int, SetPerson> kept;
        const std::vector<unsigned int> away = NotCarried(j->s);
        for (size_t i = 0; i < away.size(); ++i)
        {
            SetPerson k;
            if (j->elsewhere.count(away[i]) == 0 && f->Kept(away[i], &k)) kept[away[i]] = k;
        }
        j->result = LayOrder(j->s, kept, j->elsewhere, &j->order, &j->ps, &j->count, &j->missing, &j->which);
        std::vector<SetPerson>().swap(j->s.persons);   /* their bytes are in ps now */
        if (j->result == kOk) { j->result = j->run.Begin(j->s.shell, j->order, j->ps); j->which = j->run.which; j->detail = j->run.detail; }
        j->stage = j->result != kOk ? kLayDone : kLayAdd;
        return j->stage == kLayDone ? 0 : 1;
    }
    if (j->stage == kLayAdd && j->run.More()) j->result = j->run.AddNext();
    else if (j->stage == kLayAdd) { j->stage = kLayFinish; return 1; }
    else if (j->stage == kLayFinish) { j->result = j->run.Finish(&j->whole); j->stage = kLayDone; }
    j->which = j->run.which; j->detail = j->run.detail;
    if (j->result != kOk) j->stage = kLayDone;
    return j->stage == kLayDone ? 0 : 1;
}

/* THE SETS WAITING TO BE LAID, by the path of the file each belongs in. While one waits, the file holds the record before it: whoever reads
   the file has the set laid first, and whoever writes the file drops it. The file's list and squad record are in the set's shell, so those are
   read there (Shell) with nothing laid. A stamp stands for the file's own time while its set waits, and after it is laid (Laid) for as
   long as the file is that one, so what was read from the shell is not read again from the file */
struct LayBook
{
    std::map<std::string, LayJob> jobs;
    std::map<std::string, std::pair<unsigned long long, unsigned long long> > laid;   /* path -> the file's own stamp when laid, the job's */
    unsigned long long next;
    LayBook() : next(0) {}
    LayJob* Find(const std::string& path)
    {
        const std::map<std::string, LayJob>::iterator j = jobs.find(path);
        return j != jobs.end() ? &j->second : 0;
    }
    /* set `from` waits for path; a set waiting there before it is replaced (the file still holds what it held under that one). 1 = replaced one */
    int Put(const std::string& path, LayJob* from)
    {
        const LayJob* was = Find(path);
        const int had = was != 0 ? 1 : 0;
        const long long prevAt = had != 0 ? was->prevAt : from->prevAt;
        const unsigned long long prevSeq = had != 0 ? was->prevSeq : from->prevSeq;
        jobs.erase(path);
        LayJob& j = jobs[path];
        j.on = 1; j.worldId = from->worldId; j.writtenAt = from->writtenAt; j.prevAt = prevAt; j.prevSeq = prevSeq;
        SwapSets(&j.s, &from->s);
        j.wants.swap(from->wants); j.came.Swap(&from->came);
        j.stamp = 0x8000000000000000ULL | ++next;
        return had;
    }
    int Drop(const std::string& path) { return jobs.erase(path) != 0 ? 1 : 0; }
    std::string Oldest() const
    {
        std::string p; unsigned long long lo = 0;
        for (std::map<std::string, LayJob>::const_iterator j = jobs.begin(); j != jobs.end(); ++j) if (lo == 0 || j->second.stamp < lo) { lo = j->second.stamp; p = j->first; }
        return p;
    }
    /* the oldest set with work to do now: not one the writer has, nor one whose people are still being read; empty = none */
    std::string NextToDo() const
    {
        std::string p; unsigned long long lo = 0;
        for (std::map<std::string, LayJob>::const_iterator j = jobs.begin(); j != jobs.end(); ++j)
            if (j->second.queued == 0 && j->second.wants.empty() && (lo == 0 || j->second.stamp < lo)) { lo = j->second.stamp; p = j->first; }
        return p;
    }
    /* people came from the disk: whoever has a row in k is no longer waited for */
    void Came(const KeptParts& k)
    {
        for (std::map<std::string, LayJob>::iterator j = jobs.begin(); j != jobs.end(); ++j)
        {
            std::vector<unsigned int>& w = j->second.wants;
            size_t left = 0;
            for (size_t i = 0; i < w.size(); ++i) if (k.Find(w[i]) == 0) w[left++] = w[i];
            w.resize(left);
        }
    }
    void Laid(const std::string& path, unsigned long long fileStamp, unsigned long long jobStamp)
    {
        if (laid.size() >= 65536) laid.clear();
        laid[path] = std::make_pair(fileStamp, jobStamp);
    }
    /* the stamp a reader keeps for path, whose file's own is fileStamp (0 none) */
    unsigned long long Stamp(const std::string& path, unsigned long long fileStamp)
    {
        const LayJob* j = Find(path);
        if (j != 0) return j->stamp;
        const std::map<std::string, std::pair<unsigned long long, unsigned long long> >::const_iterator l = laid.find(path);
        return (l != laid.end() && fileStamp != 0 && l->second.first == fileStamp) ? l->second.second : fileStamp;
    }
};

/* THE SQUADS THAT RELY ON FILES NOT WRITTEN YET, by record id: the files of the people a set listed that waited for the writer thread when it
   came. Until they are on the disk the squad is in no table of kept records: a table that listed it would have the world server send only its
   header after a crash, while this game's copy of somebody in it is an old one. Waiting keeps the paths that still wait and says how many */
struct FilesOwed
{
    typedef int (*Waiting)(std::vector<std::string>* paths);
    std::map<std::string, std::vector<std::string> > rows;
    void Note(const std::string& id, const std::vector<std::string>& paths, Waiting w)
    {
        std::vector<std::string> all(paths);
        const std::map<std::string, std::vector<std::string> >::const_iterator r = rows.find(id);
        if (r != rows.end()) all.insert(all.end(), r->second.begin(), r->second.end());
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
        if (all.empty() || w(&all) == 0) rows.erase(id); else rows[id].swap(all);
    }
    int Has(const std::string& id, Waiting w)
    {
        const std::map<std::string, std::vector<std::string> >::iterator r = rows.find(id);
        if (r == rows.end()) return 0;
        if (w(&r->second) != 0) return 1;
        rows.erase(r);
        return 0;
    }
};

/* the bytes a waiting set has of listed person uid, at any stage of its work; 0 none */
inline const std::vector<char>* JobPart(const LayJob& j, unsigned int uid)
{
    if (uid == 0) return 0;
    for (size_t i = 0; i < j.s.persons.size(); ++i) if (j.s.persons[i].uid == uid && !j.s.persons[i].bytes.empty()) return &j.s.persons[i].bytes;
    for (size_t i = 0; i < j.ps.size(); ++i) if (j.ps[i].uid == uid && !j.ps[i].bytes.empty()) return &j.ps[i].bytes;
    return 0;
}
/* the save handles of the listed people, as the squad's file names its characters: 1 = every one is known whole. 0 = nobody is listed, or an old
   entry has no index or no handle: only the file itself can say then */
inline int ListedHands(const std::vector<uidkeep::Entry>& e, std::vector<std::string>* out)
{
    out->clear();
    for (size_t i = 0; i < e.size(); ++i)
    {
        if (e[i].placeholder != 0) continue;
        if (e[i].serial == 0 || e[i].hasIndex == 0) { out->clear(); return 0; }
        out->push_back(gdc::EntryHandId(e[i]));
    }
    return out->empty() ? 0 : 1;
}
/* the template (names 0) or the name (names 1) the squad's file will have for listed entry x, read from his own part alone */
inline std::string PartEntryText(const std::vector<char>& part, const uidkeep::Entry& x, int names)
{
    std::map<std::string, std::string> byHand;
    if (part.empty() || !(names != 0 ? gdc::GdcCharNames(&part[0], part.size(), &byHand) : gdc::GdcCharTemplates(&part[0], part.size(), &byHand))) return std::string();
    return gdc::EntryTemplateIn(byHand, x);
}

/* WHAT A SQUAD'S RECORD WAS BEFORE ITS WAITING SET WAS TAKEN, by the squad's file: a set that cannot be laid after all puts it back whole.
   R is the plugin's record (its writtenAt, posAt, x, y, z, gone, file) */
template <class R> struct LayBefore
{
    int had; R rec;                      /* had 0: there was no record of the squad here */
    int hadKept; long long keptAt;       /* the stamp noted for the squad's next wake, when there was one */
    LayBefore() : had(0), hadKept(0), keptAt(0) {}
};
template <class R> struct LayBeforeBook
{
    std::map<std::string, LayBefore<R> > rows;
    /* replaced 1: the set takes the place of one still waiting - the file still holds what it held before that one */
    void Put(const std::string& path, int replaced, const LayBefore<R>& b) { if (replaced == 0 || rows.count(path) == 0) rows[path] = b; }
    void Drop(const std::string& path) { rows.erase(path); }
    int  Take(const std::string& path, LayBefore<R>* out)
    {
        const typename std::map<std::string, LayBefore<R> >::iterator r = rows.find(path);
        if (r == rows.end()) return 0;
        *out = r->second; rows.erase(r);
        return 1;
    }
};
/* 1 = record id is still the one that came with the set stamped at for path: only then is the set's file written, or the record put back. A stamp
   set to 0 since (an earlier write of this game's was refused: any next version is taken) leaves the set the newest known here */
template <class R> int RecordNamesSet(const std::map<std::string, R>& records, const std::string& id, const std::string& path, long long at)
{
    const typename std::map<std::string, R>::const_iterator r = records.find(id);
    return (r != records.end() && r->second.gone == 0 && (r->second.writtenAt == at || r->second.writtenAt == 0) && r->second.file == path) ? 1 : 0;
}
/* record id as it was before the set stamped at; a position noted since stays, and so does a stamp set to 0. 1 = put back, 2 = there was none: its stamp is 0 now and the
   caller takes it out where nobody walks the records, 0 = no such record */
template <class R> int RecordPutBack(std::map<std::string, R>* records, const std::string& id, const LayBefore<R>& b, long long at)
{
    const typename std::map<std::string, R>::iterator r = records->find(id);
    if (r == records->end()) return 0;
    if (b.had == 0) { r->second.writtenAt = 0; return 2; }
    const R now = r->second;
    r->second = b.rec;
    if (now.writtenAt == 0) { r->second.writtenAt = 0; r->second.posAt = 0; }
    if (now.posAt > at) { r->second.x = now.x; r->second.y = now.y; r->second.z = now.z; r->second.posAt = now.posAt; }
    return 1;
}

}   /* namespace personrec */
