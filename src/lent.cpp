#include "lent.h"

// Where the program defines nothing, the linker of the MSVC ABI takes the default for the name
// that is missing; that of the GNU ABI keeps a weak definition (own_process.cpp).
extern "C" const int okw_process_is_its_own;
#if defined(_MSC_VER)
#pragma comment(linker, "/alternatename:openkal_process_lent=okw_process_is_its_own")
#pragma comment(linker, "/alternatename:openkal_process_own=okw_process_is_its_own")
#endif

bool okw::lent() {
    return openkal_process_lent != okw_process_is_its_own && openkal_process_own == okw_process_is_its_own;
}
