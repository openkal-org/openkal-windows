// Which instructions a program may use (openkal 0.27.13, clause 7.33).
//
// THIS SYSTEM NUMBERS EACH PART OF THE ARCHITECTURE and says of each whether a program may use it
// (IsProcessorFeaturePresent). What it says is written into the fields the architecture has for it, and where several numbers
// are of one field the greatest stands. A number the system does not know yet is a part it says nothing of.
//
// NOT SAID HERE: the instructions upon vectors and matrices of a size a program asks for (SVE, SME). Each has a register of its
// own that says which of them there are, and the numbers of this system do not fill it.
#include "win.h"
#include "interface.h"
#include <openkal/task.h>

#if defined(_M_ARM64) || defined(__aarch64__)
namespace {

enum : unsigned char { pfr0 = 0x20, isar0 = 0x30, isar1 = 0x31, mmfr2 = 0x3a };
struct part { unsigned char number, word, at, value; };
constexpr part kParts[] = {
    { 67 /* V82_FP16 */, pfr0, 16, 1 },   { 67, pfr0, 20, 1 },
    { 30 /* V8_CRYPTO */, isar0, 4, 2 },  { 30, isar0, 8, 1 },  { 30, isar0, 12, 1 },   // AES and PMULL, SHA1, SHA256
    { 65 /* SHA512 */, isar0, 12, 2 },    { 31 /* V8_CRC32 */, isar0, 16, 1 },
    { 34 /* V81_ATOMIC */, isar0, 20, 2 },{ 64 /* SHA3 */, isar0, 32, 1 },  { 43 /* V82_DP */, isar0, 44, 1 },
    { 44 /* V83_JSCVT */, isar1, 12, 1 }, { 45 /* V83_LRCPC */, isar1, 20, 1 },
    { 68 /* V86_BF16 */, isar1, 44, 1 },  { 69 /* V86_EBF16 */, isar1, 44, 2 }, { 66 /* V82_I8MM */, isar1, 52, 1 },
    { 62 /* LSE2 */, mmfr2, 32, 1 },
};

}  // namespace
#endif

extern "C" int kal_task_instructions(kal_uintptr word, kal_u64* out) {
#if defined(_M_ARM64) || defined(__aarch64__)
    if (!out || word < 0xc020 || word > 0xc03f) return kal_err_invalid;
    // A program runs without privilege, and in 64-bit state alone.
    kal_u64 value = word == (0xc000 | pfr0) ? 0x11 : 0;
    for (const part& p : kParts) {
        if ((0xc000u | p.word) != word || (value >> p.at & 15) >= p.value || !IsProcessorFeaturePresent(p.number)) continue;
        value = (value & ~(kal_u64{15} << p.at)) | kal_u64{p.value} << p.at;
    }
    *out = value;
    return kal_ok;
#else
    (void)word; (void)out;
    return kal_err_not_supported;   // this processor answers a program itself
#endif
}
