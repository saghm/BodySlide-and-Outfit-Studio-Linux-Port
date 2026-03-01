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

/// Parsed MO2/Fluorine instance data
struct InstanceInfo {
	std::string gameName;      // e.g., "Skyrim Special Edition"
	fs::path instanceDir;      // MO2 instance root (contains mods/, profiles/)
	fs::path gameDir;          // Game install directory
	fs::path gameDataDir;      // Game Data/ directory
	fs::path modsDir;          // Mods directory
	std::string activeProfile; // Currently selected profile name
	std::vector<std::string> profiles; // Available profile names
};

/// Utilities for parsing MO2/Fluorine instance directories
class AutoDetect {
public:
	/// Convert a Wine path (Z:\home\...) to a native Linux path (/home/...)
	static std::string ConvertWinePath(const std::string& winePath);

	/// Map an MO2 game name to a BodySlide target game index, or -1 if unsupported
	static int MapGameName(const std::string& gameName);

	/// Parse a ModOrganizer.ini from an instance directory
	static bool ParseInstance(const fs::path& instanceDir, InstanceInfo& instance);

	/// Find available profiles in an instance directory
	static std::vector<std::string> FindProfiles(const fs::path& instanceDir);
};

} // namespace MO2
