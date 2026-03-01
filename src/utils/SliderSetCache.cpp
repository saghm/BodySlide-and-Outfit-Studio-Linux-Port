/*
BodySlide and Outfit Studio
See the included LICENSE file
*/

#ifndef _WINDOWS

#include "SliderSetCache.h"

#include <wx/log.h>

#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <sys/stat.h>

SliderSetCache::SliderSetCache() {}

SliderSetCache::~SliderSetCache() {
	Close();
}

bool SliderSetCache::Open(const std::string& dbPath) {
	if (db)
		Close();

	int rc = sqlite3_open(dbPath.c_str(), &db);
	if (rc != SQLITE_OK) {
		wxLogWarning("SliderSetCache: Failed to open %s: %s", dbPath, sqlite3_errmsg(db));
		sqlite3_close(db);
		db = nullptr;
		return false;
	}

	// Performance pragmas
	sqlite3_exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr);
	sqlite3_exec(db, "PRAGMA synchronous=NORMAL", nullptr, nullptr, nullptr);
	sqlite3_exec(db, "PRAGMA foreign_keys=ON", nullptr, nullptr, nullptr);

	CreateSchema();

	wxLogMessage("SliderSetCache: Opened %s", dbPath);
	return true;
}

void SliderSetCache::Close() {
	if (db) {
		sqlite3_close(db);
		db = nullptr;
	}
}

void SliderSetCache::CreateSchema() {
	const char* sql = R"(
		CREATE TABLE IF NOT EXISTS cache_meta (
			key   TEXT PRIMARY KEY,
			value TEXT
		);
		CREATE TABLE IF NOT EXISTS scanned_files (
			file_path TEXT PRIMARY KEY,
			mtime     INTEGER NOT NULL,
			file_size INTEGER NOT NULL,
			file_type TEXT NOT NULL
		);
		CREATE TABLE IF NOT EXISTS slider_sets (
			outfit_name   TEXT NOT NULL,
			source_file   TEXT NOT NULL REFERENCES scanned_files(file_path) ON DELETE CASCADE,
			outfit_order  INTEGER NOT NULL,
			has_zap       INTEGER NOT NULL,
			out_file_path TEXT,
			PRIMARY KEY (source_file, outfit_name)
		);
		CREATE TABLE IF NOT EXISTS groups (
			group_name  TEXT NOT NULL,
			member_name TEXT NOT NULL,
			source_file TEXT NOT NULL REFERENCES scanned_files(file_path) ON DELETE CASCADE,
			PRIMARY KEY (source_file, group_name, member_name)
		);
		CREATE TABLE IF NOT EXISTS categories (
			category_name TEXT NOT NULL,
			slider_name   TEXT NOT NULL,
			display_name  TEXT,
			is_hidden     INTEGER NOT NULL DEFAULT 0,
			source_file   TEXT NOT NULL REFERENCES scanned_files(file_path) ON DELETE CASCADE,
			PRIMARY KEY (source_file, category_name, slider_name)
		);
	)";

	char* err = nullptr;
	if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
		wxLogWarning("SliderSetCache: Schema creation failed: %s", err ? err : "unknown");
		sqlite3_free(err);
	}
}

std::string SliderSetCache::ComputeFileHash(const std::string& filePath) {
	std::ifstream file(filePath, std::ios::binary);
	if (!file.is_open())
		return "";

	std::ostringstream ss;
	ss << file.rdbuf();
	std::string content = ss.str();

	// Simple hash — not crypto, just for change detection
	size_t h = std::hash<std::string>{}(content);
	return std::to_string(h);
}

bool SliderSetCache::ModlistChanged(const std::string& modlistPath) {
	std::string currentHash = ComputeFileHash(modlistPath);
	if (currentHash.empty())
		return true;

	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db, "SELECT value FROM cache_meta WHERE key='modlist_hash'", -1, &stmt, nullptr);
	bool changed = true;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		const char* storedHash = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		if (storedHash && currentHash == storedHash)
			changed = false;
	}
	sqlite3_finalize(stmt);
	return changed;
}

void SliderSetCache::UpdateModlistHash(const std::string& modlistPath) {
	std::string hash = ComputeFileHash(modlistPath);
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO cache_meta (key, value) VALUES ('modlist_hash', ?)", -1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, hash.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_step(stmt);
	sqlite3_finalize(stmt);
}

bool SliderSetCache::IsFileFresh(const std::string& filePath) {
	struct stat st;
	if (stat(filePath.c_str(), &st) != 0)
		return false;

	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db, "SELECT mtime, file_size FROM scanned_files WHERE file_path=?", -1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, filePath.c_str(), -1, SQLITE_TRANSIENT);

	bool fresh = false;
	if (sqlite3_step(stmt) == SQLITE_ROW) {
		int64_t cachedMtime = sqlite3_column_int64(stmt, 0);
		int64_t cachedSize = sqlite3_column_int64(stmt, 1);
		fresh = (cachedMtime == static_cast<int64_t>(st.st_mtime) && cachedSize == static_cast<int64_t>(st.st_size));
	}
	sqlite3_finalize(stmt);
	return fresh;
}

void SliderSetCache::PurgeStaleFiles(const std::vector<std::string>& currentFiles, const std::string& fileType) {
	// Get all cached files of this type
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db, "SELECT file_path FROM scanned_files WHERE file_type=?", -1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, fileType.c_str(), -1, SQLITE_TRANSIENT);

	std::vector<std::string> cachedFiles;
	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char* path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		if (path)
			cachedFiles.push_back(path);
	}
	sqlite3_finalize(stmt);

	// Build set of current files for fast lookup
	std::set<std::string> currentSet(currentFiles.begin(), currentFiles.end());

	// Delete entries not in current set (CASCADE cleans child tables)
	for (auto& cached : cachedFiles) {
		if (currentSet.find(cached) == currentSet.end()) {
			DeleteFile(cached);
		}
	}
}

void SliderSetCache::DeleteFile(const std::string& filePath) {
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db, "DELETE FROM scanned_files WHERE file_path=?", -1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, filePath.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_step(stmt);
	sqlite3_finalize(stmt);
}

void SliderSetCache::InsertFileRecord(const std::string& filePath, int64_t mtime, int64_t fileSize, const std::string& fileType) {
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO scanned_files (file_path, mtime, file_size, file_type) VALUES (?,?,?,?)", -1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, filePath.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_int64(stmt, 2, mtime);
	sqlite3_bind_int64(stmt, 3, fileSize);
	sqlite3_bind_text(stmt, 4, fileType.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_step(stmt);
	sqlite3_finalize(stmt);
}

void SliderSetCache::BeginTransaction() {
	sqlite3_exec(db, "BEGIN TRANSACTION", nullptr, nullptr, nullptr);
}

void SliderSetCache::CommitTransaction() {
	sqlite3_exec(db, "COMMIT", nullptr, nullptr, nullptr);
}

// --- SliderSet cache ---

std::vector<SliderSetCache::CachedOutfit> SliderSetCache::GetCachedOutfits(const std::string& sourceFile) {
	std::vector<CachedOutfit> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT outfit_name, outfit_order, has_zap, out_file_path FROM slider_sets WHERE source_file=? ORDER BY outfit_order",
		-1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, sourceFile.c_str(), -1, SQLITE_TRANSIENT);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		CachedOutfit o;
		const char* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		o.outfitName = name ? name : "";
		o.sourceFile = sourceFile;
		o.outfitOrder = sqlite3_column_int(stmt, 1);
		o.hasZap = sqlite3_column_int(stmt, 2) != 0;
		const char* outPath = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
		o.outFilePath = outPath ? outPath : "";
		results.push_back(std::move(o));
	}
	sqlite3_finalize(stmt);
	return results;
}

void SliderSetCache::StoreOutfits(const std::string& sourceFile, int64_t mtime, int64_t fileSize,
								  const std::vector<CachedOutfit>& outfits) {
	// Delete old entries for this file (CASCADE)
	DeleteFile(sourceFile);
	InsertFileRecord(sourceFile, mtime, fileSize, "sliderset");

	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"INSERT INTO slider_sets (outfit_name, source_file, outfit_order, has_zap, out_file_path) VALUES (?,?,?,?,?)",
		-1, &stmt, nullptr);

	for (auto& o : outfits) {
		sqlite3_bind_text(stmt, 1, o.outfitName.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 2, sourceFile.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_int(stmt, 3, o.outfitOrder);
		sqlite3_bind_int(stmt, 4, o.hasZap ? 1 : 0);
		sqlite3_bind_text(stmt, 5, o.outFilePath.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_step(stmt);
		sqlite3_reset(stmt);
	}
	sqlite3_finalize(stmt);
}

// --- Group cache ---

std::vector<SliderSetCache::CachedGroupMember> SliderSetCache::GetCachedGroups(const std::string& sourceFile) {
	std::vector<CachedGroupMember> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT group_name, member_name FROM groups WHERE source_file=?",
		-1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, sourceFile.c_str(), -1, SQLITE_TRANSIENT);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		CachedGroupMember m;
		const char* gn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		const char* mn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
		m.groupName = gn ? gn : "";
		m.memberName = mn ? mn : "";
		results.push_back(std::move(m));
	}
	sqlite3_finalize(stmt);
	return results;
}

void SliderSetCache::StoreGroups(const std::string& sourceFile, int64_t mtime, int64_t fileSize,
								 const std::vector<CachedGroupMember>& members) {
	DeleteFile(sourceFile);
	InsertFileRecord(sourceFile, mtime, fileSize, "group");

	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"INSERT INTO groups (group_name, member_name, source_file) VALUES (?,?,?)",
		-1, &stmt, nullptr);

	for (auto& m : members) {
		sqlite3_bind_text(stmt, 1, m.groupName.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 2, m.memberName.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 3, sourceFile.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_step(stmt);
		sqlite3_reset(stmt);
	}
	sqlite3_finalize(stmt);
}

// --- Category cache ---

std::vector<SliderSetCache::CachedCategorySlider> SliderSetCache::GetCachedCategories(const std::string& sourceFile) {
	std::vector<CachedCategorySlider> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT category_name, slider_name, display_name, is_hidden FROM categories WHERE source_file=?",
		-1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, sourceFile.c_str(), -1, SQLITE_TRANSIENT);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		CachedCategorySlider c;
		const char* cn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		const char* sn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
		const char* dn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
		c.categoryName = cn ? cn : "";
		c.sliderName = sn ? sn : "";
		c.displayName = dn ? dn : "";
		c.isHidden = sqlite3_column_int(stmt, 3) != 0;
		results.push_back(std::move(c));
	}
	sqlite3_finalize(stmt);
	return results;
}

void SliderSetCache::StoreCategories(const std::string& sourceFile, int64_t mtime, int64_t fileSize,
									  const std::vector<CachedCategorySlider>& sliders) {
	DeleteFile(sourceFile);
	InsertFileRecord(sourceFile, mtime, fileSize, "category");

	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"INSERT INTO categories (category_name, slider_name, display_name, is_hidden, source_file) VALUES (?,?,?,?,?)",
		-1, &stmt, nullptr);

	for (auto& c : sliders) {
		sqlite3_bind_text(stmt, 1, c.categoryName.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 2, c.sliderName.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_text(stmt, 3, c.displayName.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_bind_int(stmt, 4, c.isHidden ? 1 : 0);
		sqlite3_bind_text(stmt, 5, sourceFile.c_str(), -1, SQLITE_TRANSIENT);
		sqlite3_step(stmt);
		sqlite3_reset(stmt);
	}
	sqlite3_finalize(stmt);
}

// --- Bulk operations ---

std::map<std::string, SliderSetCache::CachedFileInfo> SliderSetCache::GetCachedFiles(const std::string& fileType) {
	std::map<std::string, CachedFileInfo> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT file_path, mtime, file_size FROM scanned_files WHERE file_type=?",
		-1, &stmt, nullptr);
	sqlite3_bind_text(stmt, 1, fileType.c_str(), -1, SQLITE_TRANSIENT);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		const char* path = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		if (path) {
			CachedFileInfo info;
			info.mtime = sqlite3_column_int64(stmt, 1);
			info.fileSize = sqlite3_column_int64(stmt, 2);
			results[path] = info;
		}
	}
	sqlite3_finalize(stmt);
	return results;
}

std::vector<SliderSetCache::CachedOutfit> SliderSetCache::GetAllCachedOutfits() {
	std::vector<CachedOutfit> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT outfit_name, source_file, outfit_order, has_zap, out_file_path "
		"FROM slider_sets ORDER BY source_file, outfit_order",
		-1, &stmt, nullptr);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		CachedOutfit o;
		const char* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		const char* src = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
		o.outfitName = name ? name : "";
		o.sourceFile = src ? src : "";
		o.outfitOrder = sqlite3_column_int(stmt, 2);
		o.hasZap = sqlite3_column_int(stmt, 3) != 0;
		const char* outPath = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 4));
		o.outFilePath = outPath ? outPath : "";
		results.push_back(std::move(o));
	}
	sqlite3_finalize(stmt);
	return results;
}

std::vector<SliderSetCache::CachedGroupMember> SliderSetCache::GetAllCachedGroups() {
	std::vector<CachedGroupMember> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT group_name, member_name, source_file FROM groups",
		-1, &stmt, nullptr);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		CachedGroupMember m;
		const char* gn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		const char* mn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
		const char* sf = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
		m.groupName = gn ? gn : "";
		m.memberName = mn ? mn : "";
		m.sourceFile = sf ? sf : "";
		results.push_back(std::move(m));
	}
	sqlite3_finalize(stmt);
	return results;
}

std::vector<SliderSetCache::CachedCategorySlider> SliderSetCache::GetAllCachedCategories() {
	std::vector<CachedCategorySlider> results;
	sqlite3_stmt* stmt = nullptr;
	sqlite3_prepare_v2(db,
		"SELECT category_name, slider_name, display_name, is_hidden, source_file FROM categories",
		-1, &stmt, nullptr);

	while (sqlite3_step(stmt) == SQLITE_ROW) {
		CachedCategorySlider c;
		const char* cn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
		const char* sn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
		const char* dn = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
		const char* sf = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 4));
		c.categoryName = cn ? cn : "";
		c.sliderName = sn ? sn : "";
		c.displayName = dn ? dn : "";
		c.isHidden = sqlite3_column_int(stmt, 3) != 0;
		c.sourceFile = sf ? sf : "";
		results.push_back(std::move(c));
	}
	sqlite3_finalize(stmt);
	return results;
}

#endif // _WINDOWS
