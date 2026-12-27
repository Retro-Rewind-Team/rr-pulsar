#include <IO/IO.hpp>
#include <IO/RRTag.hpp>

namespace Pulsar {
namespace RRTag {

static const char folder[] = "/RRTag";
static const char path[] = "/RRTag/RRTag.pul";
static IO *tagIO;
alignas(32) static Profile profile;
static u32 offset;
static bool dirty;

void Init(IO &io) {
    tagIO = &io;
    if (io.OpenFile(path, FILE_MODE_READ)) {
        io.Close();
        return;
    }
    if (!io.FolderExists(folder) && !io.CreateFolder(folder))
        return;
    if (io.CreateAndOpen(path, FILE_MODE_WRITE)) {
        alignas(32) const Header header = {magic, version, sizeof(Profile)};
        io.Write(sizeof(header), &header);
        io.Close();
    }
}

const RaceCount *RecordRace(u32 pid, u32 crc32, u32 id, bool win) {
    alignas(32) static RaceCount entry;
    char file[32];
    snprintf(file, sizeof(file), "/RRTag/%08x.bin", pid);
    if (!tagIO->OpenFile(file, FILE_MODE_READ_WRITE) && !tagIO->CreateAndOpen(file, FILE_MODE_READ_WRITE))
        return nullptr;
    const s32 size = tagIO->GetFileSize();
    if (size < 0 || size % sizeof(entry)) {
        tagIO->Close();
        return nullptr;
    }
    s32 pos = 0;
    for (; pos < size; pos += sizeof(entry)) {
        if (tagIO->Read(sizeof(entry), &entry) != sizeof(entry)) {
            tagIO->Close();
            return nullptr;
        }
        // Vehicle IDs are 0-35, expanded course IDs start at 0x100.
        if (entry.crc32 == crc32 && (crc32 || entry.id == id))
            break;
    }
    if (pos == size) {
        entry.crc32 = crc32;
        entry.races = entry.wins = 0;
    }
    entry.id = id;
    if (entry.races != 0xffffffff)
        ++entry.races;
    if (win && entry.wins != 0xffffffff)
        ++entry.wins;
    tagIO->Seek(pos);
    const bool saved = tagIO->Write(sizeof(entry), &entry) == sizeof(entry);
    tagIO->Close();
    if (!saved)
        return nullptr;
    return &entry;
}

bool Save() {
    dirty = true;
    if (!tagIO->OpenFile(path, FILE_MODE_READ_WRITE))
        return false;
    tagIO->Seek(offset);
    dirty = tagIO->Write(sizeof(profile), &profile) != sizeof(profile);
    tagIO->Close();
    return !dirty;
}

Profile *Load(u32 pid) {
    if (pid == 0 || tagIO == nullptr)
        return nullptr;
    if (profile.pid == pid)
        return &profile;
    if ((dirty && !Save()) || !tagIO->OpenFile(path, FILE_MODE_READ))
        return nullptr;
    alignas(32) Header header;
    const s32 size = tagIO->GetFileSize();
    if (size < static_cast<s32>(sizeof(header)) || (size - sizeof(header)) % sizeof(profile) != 0 || tagIO->Read(sizeof(header), &header) != sizeof(header) || header.magic != magic
      || header.version != version || header.recordSize != sizeof(profile)) {
        tagIO->Close();
        return nullptr;
    }
    profile.pid = 0;
    for (offset = sizeof(header); offset < size; offset += sizeof(profile)) {
        alignas(32) u32 prefix[8];
        tagIO->Seek(offset);
        if (tagIO->Read(sizeof(prefix), prefix) != sizeof(prefix)) {
            tagIO->Close();
            return nullptr;
        }
        if (prefix[0] != pid)
            continue;
        tagIO->Seek(offset);
        const s32 read = tagIO->Read(sizeof(profile), &profile);
        tagIO->Close();
        if (read == sizeof(profile))
            return &profile;
        profile.pid = 0;
        return nullptr;
    }
    tagIO->Close();
    memset(&profile, 0, sizeof(profile));
    profile.pid = pid;
    return &profile;
}

}  // namespace RRTag
}  // namespace Pulsar
