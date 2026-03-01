/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#include "MO2ProfileParser.h"

#include <wx/log.h>

#include <cctype>
#include <sstream>

namespace MO2 {

VirtualFS* g_ActiveVFS = nullptr;

// ===== Profile =====

bool Profile::Load(const fs::path& profilePath_, const fs::path& modsDir_, const fs::path& gameDataDir_) {
	profilePath = profilePath_;
	modsDir = modsDir_;
	gameDataDir = gameDataDir_;

	wxLogMessage("MO2: Loading profile from: %s", profilePath.string());
	wxLogMessage("MO2: Mods directory: %s", modsDir.string());
	wxLogMessage("MO2: Game data directory: %s", gameDataDir.string());

	fs::path modlistPath = profilePath / "modlist.txt";
	if (!ParseModlist(modlistPath))
		return false;

	fs::path loadorderPath = profilePath / "loadorder.txt";
	if (fs::exists(loadorderPath))
		ParseLoadorder(loadorderPath);

	int enabledCount = 0;
	for (auto& m : mods)
		if (m.enabled)
			enabledCount++;

	wxLogMessage("MO2: Loaded %zu mods (%d enabled)", mods.size(), enabledCount);
	return true;
}

std::vector<const Mod*> Profile::EnabledMods() const {
	std::vector<const Mod*> result;
	for (auto& m : mods)
		if (m.enabled)
			result.push_back(&m);
	return result;
}

bool Profile::ParseModlist(const fs::path& path) {
	std::ifstream file(path);
	if (!file.is_open()) {
		wxLogWarning("MO2: Failed to open modlist.txt: %s", path.string());
		return false;
	}

	mods.clear();
	size_t priority = 0;
	std::string line;

	while (std::getline(file, line)) {
		// Trim whitespace
		while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
			line.pop_back();
		while (!line.empty() && line.front() == ' ')
			line.erase(line.begin());

		if (line.empty())
			continue;

		char prefix = line[0];
		std::string name = line.substr(1);

		// Skip separators
		if (name.length() >= 10 && name.substr(name.length() - 10) == "_separator")
			continue;

		bool enabled = false;
		if (prefix == '+')
			enabled = true;
		else if (prefix == '-' || prefix == '*')
			enabled = false;
		else
			continue; // Invalid line

		Mod mod;
		mod.name = name;
		mod.path = modsDir / name;
		mod.priority = priority;
		mod.enabled = enabled;
		mods.push_back(std::move(mod));
		priority++;
	}

	return true;
}

bool Profile::ParseLoadorder(const fs::path& path) {
	std::ifstream file(path);
	if (!file.is_open())
		return false;

	pluginOrder.clear();
	std::string line;

	while (std::getline(file, line)) {
		while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
			line.pop_back();
		while (!line.empty() && line.front() == ' ')
			line.erase(line.begin());

		if (line.empty() || line[0] == '#')
			continue;

		// Handle "*Plugin.esp" format
		if (line[0] == '*')
			line = line.substr(1);

		pluginOrder.push_back(line);
	}

	wxLogMessage("MO2: Parsed %zu plugins from loadorder.txt", pluginOrder.size());
	return true;
}

// ===== VirtualFS =====

std::string VirtualFS::NormalizePath(const std::string& path) {
	std::string result;
	result.reserve(path.size());
	for (char c : path) {
		if (c == '\\')
			result.push_back('/');
		else
			result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
	}
	return result;
}

std::string VirtualFS::NormalizePath(const fs::path& path) {
	return NormalizePath(path.string());
}

bool VirtualFS::Build(const Profile& profile) {
	fileMap.clear();
	archivePaths.clear();
	fullIndexBuilt = false;
	cachedProfile = &profile;

	wxLogMessage("MO2: Scanning for archives...");

	// Fast pass: only find BSA/BA2 files (non-recursive, top-level of each dir)
	ScanArchives(profile.GetGameDataDir(), 0);

	auto enabledMods = profile.EnabledMods();
	for (auto* mod : enabledMods)
		ScanArchives(mod->path, mod->priority);

	wxLogMessage("MO2: Found %zu archives (full file index deferred)", archivePaths.size());
	return true;
}

void VirtualFS::ScanArchives(const fs::path& dir, size_t priority) {
	std::error_code ec;
	if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec))
		return;

	// Only scan top-level for BSA/BA2 files (no recursion needed)
	for (auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
		if (!entry.is_regular_file())
			continue;

		std::string ext = entry.path().extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
		if (ext == ".bsa" || ext == ".ba2")
			archivePaths.push_back({entry.path().string(), priority});
	}
}

void VirtualFS::EnsureFullIndex() const {
	if (fullIndexBuilt || !cachedProfile)
		return;

	wxLogMessage("MO2: Building full VFS file index (deferred)...");

	auto* self = const_cast<VirtualFS*>(this);
	self->IndexVanillaFiles(cachedProfile->GetGameDataDir());

	auto enabledMods = cachedProfile->EnabledMods();
	for (auto* mod : enabledMods)
		self->IndexModFiles(*mod);

	self->fullIndexBuilt = true;
	wxLogMessage("MO2: Full VFS index built with %zu file entries", fileMap.size());
}

void VirtualFS::IndexVanillaFiles(const fs::path& dataDir) {
	if (!fs::exists(dataDir) || !fs::is_directory(dataDir)) {
		wxLogMessage("MO2: Game data directory not found: %s", dataDir.string());
		return;
	}

	size_t count = 0;
	std::error_code ec;
	for (auto& entry : fs::recursive_directory_iterator(dataDir, fs::directory_options::skip_permission_denied, ec)) {
		if (!entry.is_regular_file())
			continue;

		auto relPath = fs::relative(entry.path(), dataDir, ec);
		if (ec)
			continue;

		std::string normalized = NormalizePath(relPath);

		FileSource source;
		source.origin = FileOrigin::Vanilla;
		source.physicalPath = entry.path();
		source.priority = 0;

		fileMap[normalized] = std::move(source);
		count++;
	}

	wxLogMessage("MO2: Indexed %zu vanilla files", count);
}

void VirtualFS::IndexModFiles(const Mod& mod) {
	if (!fs::exists(mod.path) || !fs::is_directory(mod.path))
		return;

	size_t count = 0;
	std::error_code ec;
	for (auto& entry : fs::recursive_directory_iterator(mod.path, fs::directory_options::skip_permission_denied, ec)) {
		if (!entry.is_regular_file())
			continue;

		auto relPath = fs::relative(entry.path(), mod.path, ec);
		if (ec)
			continue;

		std::string normalized = NormalizePath(relPath);

		// Higher priority overwrites lower
		auto it = fileMap.find(normalized);
		if (it == fileMap.end() || mod.priority >= it->second.priority) {
			FileSource source;
			source.origin = FileOrigin::Mod;
			source.modName = mod.name;
			source.physicalPath = entry.path();
			source.priority = mod.priority;
			fileMap[normalized] = std::move(source);
		}

		count++;
	}
}

bool VirtualFS::HasFile(const std::string& virtualPath) const {
	EnsureFullIndex();
	return fileMap.find(NormalizePath(virtualPath)) != fileMap.end();
}

fs::path VirtualFS::GetPhysicalPath(const std::string& virtualPath) const {
	EnsureFullIndex();
	auto it = fileMap.find(NormalizePath(virtualPath));
	if (it != fileMap.end())
		return it->second.physicalPath;
	return {};
}

std::vector<std::string> VirtualFS::GetAllArchives() const {
	// Sort by priority (lowest first — FSManager processes them in order,
	// and later archives can override earlier ones)
	auto sorted = archivePaths;
	std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second < b.second; });

	std::vector<std::string> result;
	result.reserve(sorted.size());
	for (auto& p : sorted)
		result.push_back(p.first);
	return result;
}

std::vector<std::pair<std::string, fs::path>> VirtualFS::GetAllFiles(const std::string& folderPrefix, const std::string& extension) const {
	EnsureFullIndex();
	std::string normPrefix = NormalizePath(folderPrefix);
	std::string normExt = NormalizePath(extension);

	std::vector<std::pair<std::string, fs::path>> result;
	for (auto& [vpath, source] : fileMap) {
		if (vpath.size() >= normPrefix.size() && vpath.compare(0, normPrefix.size(), normPrefix) == 0) {
			if (normExt.empty() || (vpath.size() >= normExt.size() && vpath.compare(vpath.size() - normExt.size(), normExt.size(), normExt) == 0)) {
				result.emplace_back(vpath, source.physicalPath);
			}
		}
	}
	return result;
}

const FileSource* VirtualFS::GetFileSource(const std::string& virtualPath) const {
	EnsureFullIndex();
	auto it = fileMap.find(NormalizePath(virtualPath));
	if (it != fileMap.end())
		return &it->second;
	return nullptr;
}

} // namespace MO2
