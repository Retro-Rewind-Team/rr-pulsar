#ifndef _WIISZS_
#define _WIISZS_

#include <types.hpp>

namespace Pulsar {
namespace WiiSZS {

bool DecodeArchive(const u8 *src, u32 size, u8 *dest, u32 expandedSize);
u32 Decode(const void *src, void *dest);

}  // namespace WiiSZS
}  // namespace Pulsar

#endif
