/* src/common/rbset.h - T-578 (F2149): walk the engine's std::set node tree in order, reading only.
 *
 * The shape, Read from the engine's own insert into an object's user set (build/decomp_f7d50.txt: the root is the end node's +0x8,
 * a step goes to +0x0 or +0x10, the end mark is the byte +0x39) and from the purchase room step's first-user read
 * (decomp_7acb20.txt:152-157: the end node's +0x0 is the first node, its value at +0x18):
 *   node +0x0 left, +0x8 parent, +0x10 right, +0x18 the value, +0x39 a byte that is non-zero on the END node (and on the end node only:
 *   a leaf's empty child links point at the end node). The end node's left is the first value, its parent the root.
 * Values reads through the pointers it is given and writes only its own outputs; no allocation and no C++ object, so the plugin calls
 * it inside its own __try (an engine read must be guarded there). The offline suite runs it over a tree built in its own memory.
 * C++03 (VS2010 v100).
 */
#pragma once

#include <cstddef>

namespace rbset {

const std::size_t kLeft = 0x0, kParent = 0x8, kRight = 0x10, kValue = 0x18, kIsEnd = 0x39;

const int kWalkEnd = 1;      /* walked to the end node */
const int kWalkCut = 0;      /* stopped at maxNodes values: more remain */
const int kWalkBroken = -1;  /* a null link, an end node that is not marked, or more steps than such a tree can take */

inline const char* Link(const char* n, std::size_t off) { return *(const char* const*)(n + off); }
inline int IsEnd(const char* n) { return *(const unsigned char*)(n + kIsEnd) != 0 ? 1 : 0; }

/* In order from the first value: vals[i] = the address of value i (node + kValue) for i < cap; *visited = the values met. */
inline int Values(const char* endNode, const char** vals, int cap, int maxNodes, int* visited)
{
    *visited = 0;
    if (endNode == 0 || IsEnd(endNode) == 0) return kWalkBroken;
    long steps = 0;
    const long stepMax = 4L * (long)maxNodes + 64L;
    const char* n = Link(endNode, kLeft);
    while (true)
    {
        if (n == 0) return kWalkBroken;
        if (n == endNode || IsEnd(n) != 0) return (n == endNode) ? kWalkEnd : kWalkBroken;
        if (*visited >= maxNodes) return kWalkCut;
        if (*visited < cap) vals[*visited] = n + kValue;
        ++*visited;
        const char* r = Link(n, kRight);
        if (r == 0) return kWalkBroken;
        if (IsEnd(r) == 0)
        {
            n = r;
            while (true)
            {
                const char* l = Link(n, kLeft);
                if (l == 0 || ++steps > stepMax) return kWalkBroken;
                if (IsEnd(l) != 0) break;
                n = l;
            }
        }
        else
        {
            const char* p = Link(n, kParent);
            while (p != 0 && IsEnd(p) == 0 && n == Link(p, kRight))
            {
                if (++steps > stepMax) return kWalkBroken;
                n = p;
                p = Link(p, kParent);
            }
            n = p;
        }
        if (++steps > stepMax) return kWalkBroken;
    }
}

}   /* namespace rbset */
