/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#include "MO2AutoDetect.h"

#include <wx/log.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace MO2 {

std::string AutoDetect::ConvertWinePath(const std::string& winePath) {
	std::string path = winePath;

	// Remove @ByteArray(...) wrapper if present
	if (path.size() > 12 && path.substr(0, 11) == "@ByteArray(") {
		path = path.substr(11);
		if (!path.empty() && path.back() == ')')
			path.pop_back();
	}

	// Replace double backslashes with single (MO2 sometimes escapes them)
	std::string cleaned;
	cleaned.reserve(path.size());
	for (size_t i = 0; i < path.size(); i++) {
		if (path[i] == '\\' && i + 1 < path.size() && path[i + 1] == '\\') {
			cleaned.push_back('\\');
			i++; // skip second backslash
		}
		else {
			cleaned.push_back(path[i]);
		}
	}
	path = cleaned;

	// Convert backslashes to forward slashes
	for (auto& c : path)
		if (c == '\\')
			c = '/';

	// Strip Wine drive letter prefix (Z:, C:, D:, etc.)
	// Z: maps to Linux root, other drives also just strip the prefix
	if (path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':') {
		path = path.substr(2);
	}

	// Remove trailing slash
	while (path.size() > 1 && path.back() == '/')
		path.pop_back();

	return path;
}

int AutoDetect::MapGameName(const std::string& gameName) {
	// Map MO2 game names to BodySlide TargetGame enum values
	// enum TargetGame { FO3=0, FONV=1, SKYRIM=2, FO4=3, SKYRIMSE=4, FO4VR=5, SKYRIMVR=6, FO76=7, OB=8, SF=9 }
	std::string lower = gameName;
	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });

	if (lower == "oblivion")
		return 8;
	if (lower == "fallout 3" || lower == "fallout3")
		return 0;
	if (lower == "fallout new vegas" || lower == "falloutnv" || lower == "new vegas" || lower == "falloutnewvegas" || lower == "ttw")
		return 1;
	if (lower == "skyrim")
		return 2;
	if (lower == "fallout 4" || lower == "fallout4")
		return 3;
	if (lower == "skyrim special edition" || lower == "skyrimse")
		return 4;
	if (lower == "fallout 4 vr" || lower == "fallout4vr")
		return 5;
	if (lower == "skyrim vr" || lower == "skyrimvr")
		return 6;
	if (lower == "fallout 76" || lower == "fallout76")
		return 7;
	if (lower == "starfield")
		return 9;

	return -1;
}

bool AutoDetect::ParseInstance(const fs::path& instanceDir, InstanceInfo& instance) {
	fs::path iniPath = instanceDir / "ModOrganizer.ini";
	std::ifstream file(iniPath);
	if (!file.is_open())
		return false;

	instance.instanceDir = instanceDir;
	std::string currentSection;
	std::string line;

	while (std::getline(file, line)) {
		// Trim
		while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
			line.pop_back();

		if (line.empty())
			continue;

		// Section header
		if (line.front() == '[' && line.back() == ']') {
			currentSection = line.substr(1, line.size() - 2);
			continue;
		}

		// Key=Value
		auto eqPos = line.find('=');
		if (eqPos == std::string::npos)
			continue;

		std::string key = line.substr(0, eqPos);
		std::string value = line.substr(eqPos + 1);

		if (currentSection == "General") {
			if (key == "gameName") {
				instance.gameName = value;
			}
			else if (key == "gamePath") {
				instance.gameDir = fs::path(ConvertWinePath(value));
			}
			else if (key == "selected_profile") {
				// Handle @ByteArray(...) wrapper
				instance.activeProfile = ConvertWinePath(value);
			}
		}
		else if (currentSection == "Settings") {
			if (key == "mod_directory") {
				instance.modsDir = fs::path(ConvertWinePath(value));
			}
		}
	}

	// Default mods dir if not specified in settings
	if (instance.modsDir.empty())
		instance.modsDir = instance.instanceDir / "mods";

	// Build game data dir
	if (!instance.gameDir.empty()) {
		// Most Bethesda games use "Data" subfolder
		instance.gameDataDir = instance.gameDir / "Data";

		// For some games, the game root IS the data dir
		if (!fs::exists(instance.gameDataDir)) {
			instance.gameDataDir = instance.gameDir;
		}
	}

	// Find available profiles
	instance.profiles = FindProfiles(instance.instanceDir);

	wxLogMessage("MO2: Parsed instance: game=%s, dir=%s, profiles=%zu",
				 instance.gameName, instance.instanceDir.string(), instance.profiles.size());

	return !instance.gameName.empty();
}

std::vector<std::string> AutoDetect::FindProfiles(const fs::path& instanceDir) {
	std::vector<std::string> profiles;
	std::error_code ec;

	fs::path profilesDir = instanceDir / "profiles";
	if (!fs::exists(profilesDir, ec) || !fs::is_directory(profilesDir, ec))
		return profiles;

	for (auto& entry : fs::directory_iterator(profilesDir, ec)) {
		if (!entry.is_directory())
			continue;

		// Verify it has a modlist.txt
		if (fs::exists(entry.path() / "modlist.txt", ec))
			profiles.push_back(entry.path().filename().string());
	}

	return profiles;
}

} // namespace MO2
