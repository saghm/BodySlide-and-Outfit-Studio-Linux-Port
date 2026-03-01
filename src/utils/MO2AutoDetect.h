/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace MO2 {

namespace fs = std::filesystem;

/// Detected MO2/Fluorine instance
struct DetectedInstance {
	std::string gameName;      // e.g., "Skyrim Special Edition"
	fs::path instanceDir;      // MO2 instance root (contains mods/, profiles/)
	fs::path gameDir;          // Game install directory
	fs::path gameDataDir;      // Game Data/ directory
	fs::path modsDir;          // Mods directory
	std::string activeProfile; // Currently selected profile name
	std::vector<std::string> profiles; // Available profile names
};

/// Auto-detect MO2/Fluorine instances on the system
class AutoDetect {
public:
	/// Scan for all MO2/Fluorine instances
	static std::vector<DetectedInstance> FindInstances();

	/// Convert a Wine path (Z:\home\...) to a native Linux path (/home/...)
	static std::string ConvertWinePath(const std::string& winePath);

	/// Map an MO2 game name to a BodySlide target game index, or -1 if unsupported
	static int MapGameName(const std::string& gameName);

private:
	/// Scan for ModOrganizer.ini files in common locations
	static std::vector<fs::path> FindMO2IniFiles();

	/// Parse a single ModOrganizer.ini file
	static bool ParseMO2Ini(const fs::path& iniPath, DetectedInstance& instance);

	/// Find available profiles in an instance
	static std::vector<std::string> FindProfiles(const fs::path& instanceDir);
};

} // namespace MO2
