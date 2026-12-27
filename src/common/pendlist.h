/* src/common/pendlist.h - the pieces waiting to be made, in the order they came, however many.
 *
 * T has a member m with a std::string key, and the key of an entry never changes while it is in the list. Has() answers from a table of
 * the keys, so asking for every arriving piece whether it already waits does not read the whole list each time. The list holds
 * addresses: taking the first entry out moves those and not the entries, and an entry stays where it is while others come and go.
 * PURE C++03 (VS2010 v100), header-only. Swept by the offline suite (t1643_pend_list). */
#ifndef PENDLIST_H_INCLUDED
#define PENDLIST_H_INCLUDED
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pendlist {

template <class T> class PendList
{
public:
    PendList() {}
    ~PendList() { clear(); }
    size_t size() const { return at.size(); }
    bool empty() const { return at.empty(); }
    T& operator[](size_t i) { return *at[i]; }
    const T& operator[](size_t i) const { return *at[i]; }
    bool Has(const std::string& key) const { return keys.find(key) != keys.end(); }
    void push_back(const T& v)
    {
        std::auto_ptr<T> p(new T(v));
        at.push_back(p.get());
        T* const e = p.release();
        ++keys[e->m.key];
    }
    void EraseAt(size_t i)
    {
        T* const e = at[i];
        at.erase(at.begin() + (std::ptrdiff_t)i);
        std::map<std::string, int>::iterator k = keys.find(e->m.key);
        if (k != keys.end() && --k->second <= 0) keys.erase(k);
        delete e;
    }
    void clear()
    {
        for (size_t i = 0; i < at.size(); ++i) delete at[i];
        at.clear();
        keys.clear();
    }
private:
    PendList(const PendList&);
    void operator=(const PendList&);
    std::vector<T*> at;
    std::map<std::string, int> keys;   /* key -> how many entries carry it */
};

}   /* namespace pendlist */
#endif
