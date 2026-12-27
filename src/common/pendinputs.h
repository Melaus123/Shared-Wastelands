#pragma once
// WHEN THE TOWNS' PENDING NOTES ARE LISTED AGAIN. store.cpp PublishPendingTowns builds the list towngen.cpp asks (townpending.h) from
// many places: the notes, the records, the deleted marks, the squads seen here, the area map, the roster. The list is built again on
// the first frame after one of them changed, and kept otherwise; PumpLink asks once a frame (Gate::Due).
//
// Each input either counts its own changes (Map and Set: the only ways to write to them count) or is written at places that call
// Count::Bump beside the write. A missed one leaves the list wrong for up to 118 frames, and a squad missing from the list can be made
// a second time by its town: a new writer of anything PendBuild reads counts here.
//
// ONE header compiled into the plugin and the offline suite.
#include <map>
#include <set>
#include <string>
#include <utility>

extern "C" long _InterlockedIncrement(long volatile* Addend);
#pragma intrinsic(_InterlockedIncrement)

namespace pendinputs {

// A change counter. Interlocked: a world teardown can clear a container off the main thread. Only "is it the number it was" is asked.
struct Count
{
    volatile long n;
    Count() : n(0) {}
    void Bump() { _InterlockedIncrement(&n); }
    long Now() const { return n; }
};

template <class V> struct BySame { static bool Is(const V& a, const V& b) { return a == b; } };
template <class V> struct NeverSame { static bool Is(const V&, const V&) { return false; } };   // a value with no ==: every write counts

// std::map by text id that counts: a key that appears or goes, a value that is replaced by another. It hands out const iterators
// only, and [] can only be assigned to, so nothing writes to it uncounted. No lock: used on the threads the plain map was used on.
template <class V, class Same = BySame<V> > class Map
{
public:
    typedef std::map<std::string, V> Plain;
    typedef typename Plain::const_iterator const_iterator;
    class Put
    {
    public:
        Put(Map* m, const std::string& k) : m_(m), k_(k) {}
        void operator=(const V& v) { m_->Set(k_, v); }
    private:
        Put& operator=(const Put&);
        Map* m_; const std::string& k_;
    };
    Map() {}
    Put operator[](const std::string& k) { return Put(this, k); }
    void Set(const std::string& k, const V& v)
    {
        const typename Plain::iterator it = m_.find(k);
        if (it == m_.end()) m_.insert(std::make_pair(k, v));
        else if (Same::Is(it->second, v)) return;
        else it->second = v;
        c_.Bump();
    }
    const_iterator find(const std::string& k) const { return m_.find(k); }
    const_iterator begin() const { return m_.begin(); }
    const_iterator end() const { return m_.end(); }
    size_t count(const std::string& k) const { return m_.count(k); }
    size_t size() const { return m_.size(); }
    bool empty() const { return m_.empty(); }
    void erase(const_iterator it) { m_.erase(it); c_.Bump(); }
    size_t erase(const std::string& k) { const size_t n = m_.erase(k); if (n != 0) c_.Bump(); return n; }
    void clear() { if (m_.empty()) return; m_.clear(); c_.Bump(); }
    long Changes() const { return c_.Now(); }
private:
    Plain m_; Count c_;
};

// std::set of text ids that counts: an id that appears or goes.
class Set
{
public:
    typedef std::set<std::string>::const_iterator const_iterator;
    Set() {}
    std::pair<const_iterator, bool> insert(const std::string& k)
    {
        const std::pair<std::set<std::string>::iterator, bool> r = s_.insert(k);
        if (r.second) c_.Bump();
        return std::pair<const_iterator, bool>(r.first, r.second);
    }
    size_t count(const std::string& k) const { return s_.count(k); }
    size_t size() const { return s_.size(); }
    size_t erase(const std::string& k) { const size_t n = s_.erase(k); if (n != 0) c_.Bump(); return n; }
    void clear() { if (s_.empty()) return; s_.clear(); c_.Bump(); }
    long Changes() const { return c_.Now(); }
private:
    std::set<std::string> s_; Count c_;
};

// The inputs as they stand at one moment.
const int kNotes = 0;         // the notes: squad id -> home town
const int kTestNotes = 1;     // TEST-ONLY notes
const int kHere = 2;          // the squads seen here
const int kPlaceFailed = 3;   // creations that failed here
const int kMarks = 4;         // Count::Bump beside the write: a record's fields, deleted marks, the roster, an engine answer
const int kRecords = 5;       // records added, replaced, deleted (slaveblock.h RecLog::seq)
const int kMapSeq = 6;        // the area map's arrival number
const int kMapFresh = 7;      // the area map still counts (it stops 5 s after its arrival, with no event)
const int kLinkUp = 8;
const int kLinkGen = 9;
const int kMySlot = 10;
const int kInputs = 11;
struct Snapshot
{
    long long v[kInputs];
    Snapshot() { for (int i = 0; i < kInputs; ++i) v[i] = 0; }
    bool Changed(const Snapshot& now) const
    {
        for (int i = 0; i < kInputs; ++i) if (v[i] != now.v[i]) return true;
        return false;
    }
};

// Is the list built again now? Begin: a build starts, the inputs noted BEFORE they are read, so a change during the build counts
// for the next frame. Owe: an answer the list needs was not given (an engine look-up refused) - the next frame builds again.
struct Gate
{
    Snapshot at; int have, owed;
    Gate() : have(0), owed(0) {}
    void Begin(const Snapshot& now) { at = now; have = 1; owed = 0; }
    void Owe() { owed = 1; }
    int Due(const Snapshot& now) const { return (have == 0 || owed != 0 || at.Changed(now)) ? 1 : 0; }
};

}   // namespace pendinputs
