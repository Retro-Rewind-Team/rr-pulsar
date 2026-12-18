#ifndef _PULSAR_FST_INDEX_
#define _PULSAR_FST_INDEX_

#include <kamek.hpp>

namespace Pulsar {
namespace FSTIndex {

// DVD::ConvertPathToEntryNum, answered from an index of the disc FST when one is available.
s32 ConvertPathToEntryNum(const char *path);

}  // namespace FSTIndex
}  // namespace Pulsar

#endif
