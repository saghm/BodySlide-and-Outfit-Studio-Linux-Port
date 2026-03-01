/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace MO2 {

namespace fs = std::filesystem;

struct Mod {
	std::string name;
	fs::path path;
	size_t priority = 0; // Higher = wins conflicts (bottom of modlist.txt)
	bool enabled = false;
};

enum class FileOrigin { Vanilla, Mod };

struct FileSource {
	FileOrigin origin = FileOrigin::Vanilla;
	std::string modName;
	fs::path physicalPath;
	size_t priority = 0;
};

class Profile {
public:
	/// Load an MO2 profile from the given paths.
	/// @param profilePath Path to profile dir containing modlist.txt
	/// @param modsDir Path to MO2 mods directory
	/// @param gameDataDir Path to game Data/ directory
	bool Load(const fs::path& profilePath, const fs::path& modsDir, const fs::path& gameDataDir);

	const std::vector<Mod>& GetMods() const { return mods; }
	std::vector<const Mod*> EnabledMods() const;
	const std::vector<std::string>& GetPluginOrder() const { return pluginOrder; }
	const fs::path& GetGameDataDir() const { return gameDataDir; }
	const fs::path& GetModsDir() const { return modsDir; }
	const fs::path& GetProfilePath() const { return profilePath; }

private:
	bool ParseModlist(const fs::path& path);
	bool ParseLoadorder(const fs::path& path);

	fs::path profilePath;
	fs::path modsDir;
	fs::path gameDataDir;
	std::vector<Mod> mods;
	std::vector<std::string> pluginOrder;
};

class VirtualFS {
public:
	/// Build the VFS from a loaded profile.
	/// Performs a fast scan for archives only; full file indexing is deferred
	/// until the first call to GetPhysicalPath/HasFile/GetAllFiles.
	bool Build(const Profile& profile);

	/// Check if a virtual path exists (case-insensitive)
	bool HasFile(const std::string& virtualPath) const;

	/// Resolve a virtual path to a physical file path
	/// Returns empty path if not found
	fs::path GetPhysicalPath(const std::string& virtualPath) const;

	/// Get all BSA/BA2 archive paths from mods + vanilla, ordered by priority
	std::vector<std::string> GetAllArchives() const;

	/// Get all files matching a prefix and extension
	/// e.g., GetAllFiles("meshes/", ".nif")
	std::vector<std::pair<std::string, fs::path>> GetAllFiles(const std::string& folderPrefix, const std::string& extension) const;

	/// Get total file count
	size_t FileCount() const { EnsureFullIndex(); return fileMap.size(); }

	/// Get the source info for a virtual path
	const FileSource* GetFileSource(const std::string& virtualPath) const;

private:
	static std::string NormalizePath(const std::string& path);
	static std::string NormalizePath(const fs::path& path);
	void ScanArchives(const fs::path& dir, size_t priority);
	void IndexVanillaFiles(const fs::path& dataDir);
	void IndexModFiles(const Mod& mod);
	void EnsureFullIndex() const;

	mutable std::unordered_map<std::string, FileSource> fileMap;
	std::vector<std::pair<std::string, size_t>> archivePaths; // path, priority
	mutable bool fullIndexBuilt = false;
	const Profile* cachedProfile = nullptr;
};

/// Global VFS pointer, set by the app when an MO2 profile is active.
/// Used by ResourceLoader and other subsystems to resolve file paths.
extern VirtualFS* g_ActiveVFS;

} // namespace MO2
