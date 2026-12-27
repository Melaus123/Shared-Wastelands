/* filequeue.h - the plain files a writer thread has to write, and those it reads ahead.
   Queue: path -> its newest bytes. A file that could not be written is kept and comes up again kRetryMs later, after every other file; a
   newer version of it takes its place. The files are written in the order they were queued, and one that needs others (a squad's, its people's)
   never before those are on the disk. Whoever asks how many wait counts those too, so nobody lets go of bytes that are not on the disk,
   and a reader gets the waiting bytes from Peek. Ahead: a folder's files of one kind, listed and read before anybody asks for them.
   No lock and no Windows call: the owner locks and gives the clock (GetTickCount). Shared by the plugin (ownstore.cpp) and the offline
   suite. */
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace filequeue {

/* one number for a file as it is on the disk: its last write time and its size. Never 0, which stands for no file */
inline unsigned long long FileStamp(unsigned long timeHigh, unsigned long timeLow, unsigned long sizeLow)
{
    return ((((unsigned long long)timeHigh << 32) | (unsigned long long)timeLow) ^ ((unsigned long long)sizeLow << 7)) | 1ULL;
}

const unsigned long kRetryMs = 5000;
/* tell: the queuer's number for this version of the file, not 0 when he wants to hear that it is on the disk (Landed). place: its turn, kept
   when a newer version takes over. needs: the files that go to the disk first */
struct Item { std::vector<char> bytes; unsigned long long tell; unsigned long at; unsigned long long place; std::vector<std::string> needs; Item() : tell(0), at(0), place(0) {} };
struct Queue
{
    std::map<std::string, Item> q, failed;
    int         writing;                     /* 1 = the file `busy` is being written, with the bytes of `now` */
    std::string busy;
    Item        now;
    std::map<std::string, std::pair<unsigned long long, unsigned long long> > landed;   /* path -> the version's number, the file's stamp */
    std::map<unsigned long long, std::string> order;   /* the files of q by their turn */
    unsigned long long places;
    Queue() : writing(0), places(0) {}
    /* 1 = path is not on the disk yet as it was queued last */
    int Waits(const std::string& path) const { return q.count(path) != 0 || failed.count(path) != 0 || (writing != 0 && busy == path) ? 1 : 0; }
    void Add(const std::string& path, const std::vector<char>& bytes, unsigned long long tell = 0, const std::vector<std::string>* needs = 0)
    {
        const std::map<std::string, Item>::const_iterator f = failed.find(path);
        Item& i = q[path];
        if (i.place == 0) { i.place = f != failed.end() ? f->second.place : ++places; order[i.place] = path; }
        i.bytes = bytes; i.tell = tell;
        i.needs.clear();
        for (size_t n = 0; needs != 0 && n < needs->size(); ++n) if ((*needs)[n] != path && Waits((*needs)[n]) != 0) i.needs.push_back((*needs)[n]);
        failed.erase(path); landed.erase(path);
    }
    /* 1 = a file this one needs waits still, a failed one too */
    int Held(const Item& i) const
    {
        for (size_t n = 0; n < i.needs.size(); ++n) if (Waits(i.needs[n]) != 0) return 1;
        return 0;
    }
    /* the next file to write; false = none now */
    bool Take(unsigned long clock, std::string* path, std::vector<char>* bytes, unsigned long long* tell = 0)
    {
        std::map<std::string, Item>* from = &q;
        std::map<std::string, Item>::iterator i = q.end();
        for (std::map<unsigned long long, std::string>::iterator o = order.begin(); o != order.end(); ++o)
        {
            i = q.find(o->second);
            if (Held(i->second) == 0) { order.erase(o); break; }
            i = q.end();
        }
        if (i == q.end())
        {
            from = &failed;
            for (i = failed.begin(); i != failed.end() && (clock - i->second.at < kRetryMs || Held(i->second) != 0); ++i) {}
            if (i == failed.end()) return false;
        }
        writing = 1; busy = i->first;
        now.bytes.swap(i->second.bytes); now.needs.swap(i->second.needs); now.tell = i->second.tell; now.place = i->second.place;
        from->erase(i);
        *path = busy; *bytes = now.bytes;
        if (tell != 0) *tell = now.tell;
        return true;
    }
    /* a taken file is written (fileStamp: the file as it is now), or not: then it is kept, unless a newer version waits by now */
    void Done(const std::string& path, bool ok, std::vector<char>* bytes, unsigned long clock, unsigned long long fileStamp = 0)
    {
        const unsigned long long tell = now.tell, place = now.place;
        std::vector<std::string> needs;
        needs.swap(now.needs);
        writing = 0; busy.clear(); now = Item();
        if (ok) { if (tell != 0) landed[path] = std::make_pair(tell, fileStamp); return; }
        if (q.count(path) != 0) return;
        Item& f = failed[path];
        f.bytes.swap(*bytes); f.needs.swap(needs); f.tell = tell; f.place = place; f.at = clock;
    }
    /* the bytes path will have once nothing waits for it; false = nothing waits, the file itself has them */
    bool Peek(const std::string& path, std::vector<char>* bytes) const
    {
        std::map<std::string, Item>::const_iterator i = q.find(path);
        if (i != q.end()) { *bytes = i->second.bytes; return true; }
        if (writing != 0 && busy == path) { *bytes = now.bytes; return true; }
        i = failed.find(path);
        if (i == failed.end()) return false;
        *bytes = i->second.bytes;
        return true;
    }
    /* somebody else writes or deletes path: what waits for it goes. 1 = it is being written right now and nothing is changed: ask again
       until 0 - a version that was already on its way must not come after the newer one */
    int Stop(const std::string& path)
    {
        if (writing != 0 && busy == path) return 1;
        const std::map<std::string, Item>::iterator i = q.find(path);
        if (i != q.end()) { order.erase(i->second.place); q.erase(i); }
        failed.erase(path);
        return 0;
    }
    /* 1 = version tell of path is on the disk (said once), *fileStamp the file's stamp */
    int Landed(const std::string& path, unsigned long long tell, unsigned long long* fileStamp)
    {
        const std::map<std::string, std::pair<unsigned long long, unsigned long long> >::iterator l = landed.find(path);
        if (l == landed.end() || l->second.first != tell) return 0;
        *fileStamp = l->second.second;
        landed.erase(l);
        return 1;
    }
    /* the failed ones come up at once (the world is left, or the game closes) */
    void RetryNow()
    {
        for (std::map<std::string, Item>::iterator f = failed.begin(); f != failed.end(); ++f)
        {
            Item& i = q[f->first];
            i.bytes.swap(f->second.bytes); i.needs.swap(f->second.needs); i.tell = f->second.tell; i.place = f->second.place;
            order[i.place] = f->first;
        }
        failed.clear();
    }
    size_t Waiting() const { return q.size() + failed.size(); }
};

/* 1 = name is a temporary file of the writer thread (<file>.<process id>.q.tmp): one that lies there while nothing is being written is the rest
   of a process that ended in the middle of a write */
inline int IsWriterTemp(const std::string& name)
{
    const std::string tail = ".q.tmp";
    if (name.size() <= tail.size() || name.compare(name.size() - tail.size(), tail.size(), tail) != 0) return 0;
    size_t i = name.size() - tail.size();
    const size_t end = i;
    while (i > 0 && name[i - 1] >= '0' && name[i - 1] <= '9') --i;
    return end - i >= 1 && end - i <= 10 && i >= 2 && name[i - 1] == '.' ? 1 : 0;
}
/* THE FILES READ AHEAD: Start names a folder and the beginning and end of the wanted names; the thread lists them, then reads one after the
   other. Asked ones (Ask) go first. The reader stops while kAheadHold bytes wait to be taken. A file that does not read comes with no bytes */
const size_t kAheadHold = (size_t)4 << 20;
struct Ahead
{
    std::string dir, head, tail;
    int state, told;                         /* state 0 = nothing to do, 1 = the folder is to be listed, 2 = listed; told: the names were taken */
    std::vector<std::string> names, first, todo;   /* the names listed; paths asked for; paths left to read, the next one last */
    std::vector<std::pair<std::string, std::vector<char> > > got;
    size_t gotBytes;
    int listFailed; unsigned long listFailedAt;   /* the folder could not be listed: nothing is known of its files, and it is listed again after kRetryMs */
    Ahead() : state(0), told(0), gotBytes(0), listFailed(0), listFailedAt(0) {}
    void Start(const std::string& d, const std::string& h, const std::string& t) { *this = Ahead(); dir = d; head = h; tail = t; state = d.empty() ? 0 : 1; }
    void Stop() { *this = Ahead(); }
    bool ListDue(std::string* d, std::string* h, std::string* t, unsigned long clock) const
    {
        if (state != 1 || (listFailed != 0 && clock - listFailedAt < kRetryMs)) return false;
        *d = dir; *h = head; *t = tail;
        return true;
    }
    void ListFailed(const std::string& d, unsigned long clock) { if (state == 1 && d == dir) { listFailed = 1; listFailedAt = clock; } }
    /* the listing of folder d is there; one of another folder is let go */
    void Listed(const std::string& d, const std::vector<std::string>& n)
    {
        if (state != 1 || d != dir) return;
        names = n; told = 0; state = 2;
        todo.clear();
        for (size_t i = n.size(); i > 0; --i) todo.push_back(d + "\\" + n[i - 1]);
    }
    int TakeNames(std::vector<std::string>* out) { if (state != 2 || told != 0) return 0; out->swap(names); names.clear(); told = 1; return 1; }
    void Ask(const std::string& path) { first.push_back(path); }
    bool Next(std::string* path)
    {
        if (gotBytes >= kAheadHold) return false;
        std::vector<std::string>* from = !first.empty() ? &first : &todo;
        if (from->empty()) return false;
        path->swap(from->back()); from->pop_back();
        return true;
    }
    void Got(const std::string& path, std::vector<char>* bytes)
    {
        if (state == 0 || path.compare(0, dir.size() + 1, dir + "\\") != 0) return;
        got.push_back(std::make_pair(path, std::vector<char>()));
        got.back().second.swap(*bytes);
        gotBytes += got.back().second.size();
    }
    /* the files read since, at most `most` of them, the first read first */
    void Take(size_t most, std::vector<std::pair<std::string, std::vector<char> > >* out)
    {
        out->clear();
        const size_t n = got.size() < most ? got.size() : most;
        for (size_t i = 0; i < n; ++i)
        {
            out->push_back(std::make_pair(got[i].first, std::vector<char>()));
            out->back().second.swap(got[i].second);
            gotBytes -= out->back().second.size();
        }
        for (size_t i = n; i < got.size(); ++i) { got[i - n].first.swap(got[i].first); got[i - n].second.swap(got[i].second); }
        got.resize(got.size() - n);
    }
};

}   /* namespace filequeue */
