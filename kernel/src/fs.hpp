// NT path names and the host file system.
//
// Drive C: is the Windows root directory; drive Z: is the host's "/"; more may be given with --drive. NT paths such as
// \??\C:\Windows, \SystemRoot\System32 and \Device\HarddiskVolume1\... all resolve here.
// Lookups are case-insensitive, like NTFS, even though the host file system is not.
#pragma once
#include <string>
#include <sys/stat.h>
#include <vector>

#include "nt.hpp"

namespace pn {

void fs_init(const std::string& root);
const std::string& fs_root();

struct Volume {
    char16_t letter;
    u32 number;  // of \Device\HarddiskVolume, and the end of the volume's name
    std::string host;  // its directory, without a slash at the end
    std::u16string label;
    bool removable;  // no recycle bin on it
    bool listed;     // among the drives; the others can be used all the same
    bool optical = false;  // the drive for disc images (nt/disc.cpp), which is there while it has one

    std::u16string drive() const { return {letter, u':'}; }
    std::u16string device() const;
    std::u16string name() const;  // Volume{...}
};
const std::vector<Volume>& volumes();
// LETTER=DIRECTORY, or LETTER=DIRECTORY=LABEL. The first one takes the place of Z: in the list of drives.
bool add_drive(const std::string& spec, bool optical = false);
const Volume* volume_of(const std::string& host);
// \Device\HarddiskVolume3\... of C:\... or \??\C:\..., anything else as it is.
std::u16string device_path(const std::u16string& path);

enum class PathKind { File, Device, Unknown };

struct ResolvedPath {
    std::string host;       // host path; final component may not exist yet
    bool exists = false;
    bool parent_exists = false;
    std::u16string device;  // set for devices such as \Device\Null, CONOUT$
};

// If out.exists, info receives the metadata of the resolved host file.
// Resolves an NT path. Returns OBJECT_PATH_SYNTAX_BAD / OBJECT_PATH_NOT_FOUND on failure.
NTSTATUS resolve_nt_path(const std::u16string& nt, ResolvedPath& out, struct stat* info = nullptr);
// "C:\\Windows\\System32\\x.dll" form of a host path, empty if outside any drive.
std::u16string host_to_dos(const std::string& host);
// \??\C:\... form of a DOS path.
inline std::u16string dos_to_nt(const std::u16string& dos) { return u"\\??\\" + dos; }

}  // namespace pn
