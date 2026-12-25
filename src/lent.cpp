#include "lent.h"

// A process is the program's own unless the program says otherwise. Where the program defines
// nothing, the linker of the GNU ABI keeps a weak definition (own_process.cpp), and that of the
// other takes this name for the one that is missing.
#if defined(_MSC_VER)
extern "C" {
extern const int okw_process_is_its_own;
const int okw_process_is_its_own = 0;
}
#pragma comment(linker, "/alternatename:openkal_process_lent=okw_process_is_its_own")
#endif

bool okw::lent() { return openkal_process_lent != 0; }
