// A PROCESS IS THE PROGRAM'S OWN UNLESS THE PROGRAM SAYS OTHERWISE (openkal 0.27.5, clause 10.2):
// its definition, where it has one, is the one the linker keeps. Where it has none, the name
// stands for this constant: by a weak definition under the GNU ABI, and under the other, whose
// linker has none, by what lent.cpp tells it.
//
// THE WEAK NAME IS ANOTHER NAME OF A CONSTANT, AND NOT ONE ITSELF. In an object of this system a
// weak definition is a reference with a default beside it, and GNU ld's --gc-sections does not
// see that the default is used: it removes the default's section, and the name is then read at
// zero (binutils 2.47). The constant is asked for by its own name as well (lent.cpp).
//
// NOTHING ELSE IS IN THIS FILE. A compiler takes a constant whose value it has seen for that
// value, weak or not (GCC 16, at every level of optimisation), so whatever read the name here
// would be compiled as though no program ever defined it.
#include <openkal/process.h>

extern "C" {
extern const int okw_process_is_its_own;
const int okw_process_is_its_own = 0;
}
#if !defined(_MSC_VER)
extern "C" [[gnu::weak, gnu::alias("okw_process_is_its_own")]] const int openkal_process_lent;
// The program's own word, where what it is composed with has defined the other.
extern "C" [[gnu::weak, gnu::alias("okw_process_is_its_own")]] const int openkal_process_own;
#endif
