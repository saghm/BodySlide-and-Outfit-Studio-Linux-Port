/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#pragma once
#ifndef _WINDOWS

#include <sqlite3.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class SliderSetCache {
public:
	SliderSetCache();
	~SliderSetCache();

	bool Open(const std::string& dbPath);
	void Close();
	bool IsOpen() const { return db != nullptr; }

	// Modlist validation
	bool ModlistChanged(const std::string& modlistPath);
	void UpdateModlistHash(const std::string& modlistPath);

	// File-level freshness check (compares mtime + size)
	bool IsFileFresh(const std::string& filePath);

	// Remove cached data for files not in the current set
	void PurgeStaleFiles(const std::vector<std::string>& currentFiles, const std::string& fileType);

	// Transaction helpers
	void BeginTransaction();
	void CommitTransaction();

	// --- SliderSet cache ---
	struct CachedOutfit {
		std::string outfitName;
		std::string sourceFile;
		int outfitOrder = 0;
		bool hasZap = false;
		std::string outFilePath;
	};
	std::vector<CachedOutfit> GetCachedOutfits(const std::string& sourceFile);
	void StoreOutfits(const std::string& sourceFile, int64_t mtime, int64_t fileSize,
					  const std::vector<CachedOutfit>& outfits);

	// --- Group cache ---
	struct CachedGroupMember {
		std::string groupName;
		std::string memberName;
		std::string sourceFile;
	};
	std::vector<CachedGroupMember> GetCachedGroups(const std::string& sourceFile);
	void StoreGroups(const std::string& sourceFile, int64_t mtime, int64_t fileSize,
					 const std::vector<CachedGroupMember>& members);

	// --- Category cache ---
	struct CachedCategorySlider {
		std::string categoryName;
		std::string sliderName;
		std::string displayName;
		bool isHidden = false;
		std::string sourceFile;
	};
	std::vector<CachedCategorySlider> GetCachedCategories(const std::string& sourceFile);
	void StoreCategories(const std::string& sourceFile, int64_t mtime, int64_t fileSize,
						 const std::vector<CachedCategorySlider>& sliders);

	// --- Bulk operations (replace N+1 per-file queries with 2 bulk queries) ---
	struct CachedFileInfo {
		int64_t mtime;
		int64_t fileSize;
	};
	std::map<std::string, CachedFileInfo> GetCachedFiles(const std::string& fileType);
	std::vector<CachedOutfit> GetAllCachedOutfits();
	std::vector<CachedGroupMember> GetAllCachedGroups();
	std::vector<CachedCategorySlider> GetAllCachedCategories();

private:
	sqlite3* db = nullptr;
	void CreateSchema();
	std::string ComputeFileHash(const std::string& filePath);
	void DeleteFile(const std::string& filePath);
	void InsertFileRecord(const std::string& filePath, int64_t mtime, int64_t fileSize, const std::string& fileType);
};

#endif // _WINDOWS
