// A program written above openkal that is composed with something which defines `openkal_process_lent' for every program
// it is put in (openkal 0.27.5, clause 10.2): the program defines `openkal_process_own', which stands over it, and its
// process is arranged as any such program's.
#include "../src/win32.h"
#include <openkal/process.h>
#include <openkal/version.h>
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

extern "C" const int openkal_process_lent = 1;
extern "C" const int openkal_process_own = 1;

UTest a_programs_own_statement_stands{"the_process_is_the_programs", [] {
    const kal_uintptr process = kal_props(KAL_IFACE_PROCESS);
    expect((process & KAL_PROCESS_PROP_LENT) == 0) << "it is not another's";
    expect((process & KAL_PROCESS_PROP_STOP_REQUESTED) != 0) << "requests to end are taken";
    expect(kal_props(KAL_IFACE_DEBUG) != 0) << "a fault is reported";
    const auto filter = SetUnhandledExceptionFilter(nullptr);
    expect(filter != nullptr) << "what reports it was put in place before the program began";
    SetUnhandledExceptionFilter(filter);
}};
