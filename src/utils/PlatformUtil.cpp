/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#include "PlatformUtil.h"

#ifndef _WINDOWS
#include <dirent.h>
#include <mutex>
#include <strings.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#endif

namespace {
std::string backslash_to_slash(const std::string& s) {
	std::string sc(s);
	size_t len = sc.length();
	for (size_t i = 0; i < len; ++i)
		if (sc[i] == '\\')
			sc[i] = '/';
	return sc;
}

#ifndef _WINDOWS
bool strcasecmp_equal(const std::string& a, const std::string& b) {
	return a.size() == b.size() && strcasecmp(a.c_str(), b.c_str()) == 0;
}

// Directory listing cache: maps a directory path to its entry names.
static std::mutex s_dirCacheMutex;
static std::unordered_map<std::string, std::vector<std::string>> s_dirCache;

const std::vector<std::string>& getCachedDirEntries(const std::string& dirPath) {
	std::lock_guard<std::mutex> lock(s_dirCacheMutex);
	auto it = s_dirCache.find(dirPath);
	if (it != s_dirCache.end())
		return it->second;

	std::vector<std::string> entries;
	DIR* d = opendir(dirPath.c_str());
	if (d) {
		struct dirent* ent;
		while ((ent = readdir(d)) != nullptr) {
			if (ent->d_name[0] == '.' && (ent->d_name[1] == '\0' || (ent->d_name[1] == '.' && ent->d_name[2] == '\0')))
				continue;
			entries.emplace_back(ent->d_name);
		}
		closedir(d);
	}

	auto [inserted, _] = s_dirCache.emplace(dirPath, std::move(entries));
	return inserted->second;
}
#endif
} // namespace

namespace PlatformUtil {
#ifdef _WINDOWS
// ACP wide to multibyte
std::string WideToMultiByteACP(const std::wstring& wstr) {
	if (wstr.empty())
		return std::string();

	int size_needed = WideCharToMultiByte(CP_ACP, 0, &wstr[0], (int)wstr.size(), nullptr, 0, nullptr, nullptr);
	std::string strTo(size_needed, 0);
	WideCharToMultiByte(CP_ACP, 0, &wstr[0], (int)wstr.size(), &strTo[0], size_needed, nullptr, nullptr);
	return strTo;
}

// UTF-8 multibyte to wide
std::wstring MultiByteToWideUTF8(const std::string& str) {
	if (str.empty())
		return std::wstring();

	int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), nullptr, 0);
	std::wstring wstrTo(size_needed, 0);
	MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
	return wstrTo;
}
#endif

#ifndef _WINDOWS
std::string ResolveCaseInsensitivePath(const std::string& path) {
	std::string p = backslash_to_slash(path);
	if (p.empty())
		return p;

	// Split into components
	std::string resolved;
	size_t start = 0;

	// Handle absolute path
	if (p[0] == '/') {
		resolved = "/";
		start = 1;
	}

	while (start < p.size()) {
		size_t end = p.find('/', start);
		if (end == std::string::npos)
			end = p.size();

		std::string component = p.substr(start, end - start);
		start = end + 1;

		if (component.empty())
			continue;

		// Build candidate path (avoid double slash after root "/")
		std::string candidate;
		if (resolved.empty())
			candidate = component;
		else if (resolved == "/")
			candidate = "/" + component;
		else
			candidate = resolved + "/" + component;

		// Try exact match first (fast path)
		if (access(candidate.c_str(), F_OK) == 0) {
			resolved = candidate;
			continue;
		}

		// Scan directory for case-insensitive match
		std::string dirToScan = resolved.empty() ? "." : resolved;
		const auto& entries = getCachedDirEntries(dirToScan);

		bool found = false;
		for (const auto& entry : entries) {
			if (strcasecmp_equal(entry, component)) {
				if (resolved.empty())
					resolved = entry;
				else if (resolved == "/")
					resolved = "/" + entry;
				else
					resolved = resolved + "/" + entry;
				found = true;
				break;
			}
		}

		if (!found) {
			// No match found, use the component as-is and append the rest
			resolved = candidate;
			// Append remaining components unchanged
			if (start < p.size()) {
				resolved += "/" + p.substr(start);
			}
			return resolved;
		}
	}

	return resolved;
}
#endif

void OpenFileStream(std::fstream& file, const std::string& fileName, std::ios_base::openmode mode) {
#ifdef _WINDOWS
	// Convert to std::wstring on Windows only
	file.open(MultiByteToWideUTF8(fileName).c_str(), mode);
#else
	std::string fn_nobs = ResolveCaseInsensitivePath(fileName);
	file.open(fn_nobs.c_str(), mode);
#endif
}

bool FileExists(const std::string& fileName) {
	std::fstream file;
	PlatformUtil::OpenFileStream(file, fileName, std::ios::in | std::ios::binary);

	if (!file)
		return false;

	return true;
}

// Provide std::wstring function for Windows
#ifdef _WINDOWS
void OpenFileStream(std::fstream& file, const std::wstring& fileName, unsigned int mode) {
	file.open(fileName.c_str(), mode);
}

bool FileExists(const std::wstring& fileName) {
	std::fstream file;
	PlatformUtil::OpenFileStream(file, fileName, std::ios::in | std::ios::binary);

	if (!file)
		return false;

	return true;
}
#endif
} // namespace PlatformUtil
