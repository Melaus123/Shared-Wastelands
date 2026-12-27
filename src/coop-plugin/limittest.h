// limittest.h - TEST-ONLY, DEV build only: a fixed limit made small for a run, so "one too many" takes the shipped road after a few
// events instead of hundreds. A release build has none of this.
#ifndef SW_LIMITTEST_H
#define SW_LIMITTEST_H
#ifdef SW_DEV_BUILD
#include <string>
namespace coop {
enum { kLtQueue = 0, kLtCount = 1 };   /* queue: the entries the outage journal file takes */
int LimitTestCap(int which, int real);               /* ANY THREAD: the limit in force - `real` unless a smaller one is set */
std::string LimitTestCommand(const std::string& arg); /* MAIN THREAD: the `limittest` command's answer */
} // namespace coop
#endif
#endif
