/*
 * OpenXcom3D session diagnostics. GPL-3.0-or-later.
 *
 * The engine flushes each log entry, including fatal errors and stack traces.
 * Do recovery on the next launch, when allocating memory and touching the
 * filesystem are safe again. An interrupted session can also mean a power
 * loss or a forced quit. It does not by itself prove a game bug.
 */
#pragma once

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace OpenXcom
{
namespace SessionLog
{
namespace fs = std::filesystem;
constexpr char Started[] = "OpenXcom3D session started\n";
constexpr char Finished[] = "OpenXcom3D session closed\n";
constexpr size_t Keep = 3;
constexpr size_t Head = 16 * 1024;
constexpr size_t Limit = 256 * 1024;
constexpr char Omitted[] = "\n[... middle omitted ...]\n";

/// Match only names we generate. Never prune other .log files or directories.
inline bool reportName(const std::string &name)
{
	constexpr char pattern[] = "openxcom-crash-########-######-##.log";
	if (name.size() != sizeof(pattern) - 1) return false;
	for (size_t i = 0; i < name.size(); ++i)
	{
		if (pattern[i] == '#' ? name[i] < '0' || name[i] > '9' : name[i] != pattern[i])
			return false;
	}
	return true;
}

/// Keep the new report even if the user moved the clock backwards.
inline void prune(const fs::path &latest)
{
	std::vector<std::pair<fs::file_time_type, fs::path>> older;
	for (const auto &entry : fs::directory_iterator(latest.parent_path()))
	{
		if (entry.path() != latest && reportName(entry.path().filename().u8string())
			&& fs::is_regular_file(entry.symlink_status()))
			older.emplace_back(entry.last_write_time(), entry.path());
	}
	std::sort(older.rbegin(), older.rend());
	std::error_code ec;
	for (size_t i = Keep - 1; i < older.size(); ++i)
		fs::remove(older[i].second, ec);
}

/// Read just the header and footer on an ordinary restart. Logs from
/// earlier builds have no markers and are kept as the previous session.
inline bool interrupted(std::ifstream &in, std::streamoff size)
{
	if (size < std::streamoff(sizeof(Started) - 1)) return false;
	std::string header(sizeof(Started) - 1, ' '), footer(sizeof(Finished) - 1, ' ');
	in.seekg(0);
	in.read(header.data(), header.size());
	in.seekg(size - std::streamoff(footer.size()));
	in.read(footer.data(), footer.size());
	return in && header == Started && footer != Finished;
}

/// For long verbose logs retain the build/mod context and the most recent
/// events, including the trace. The previous session remains intact.
inline void recover(const fs::path &previous, std::time_t lastWrite)
{
	std::ifstream in(previous, std::ios::binary | std::ios::ate);
	const std::streamoff size = in.tellg();
	if (!interrupted(in, size)) return;

	const bool large = size > std::streamoff(Limit);
	std::string report(large ? Limit : size_t(size), ' ');
	const size_t offset = large ? Head + sizeof(Omitted) - 1 : 0;
	if (large)
	{
		in.seekg(0);
		in.read(report.data(), Head);
		report.replace(Head, sizeof(Omitted) - 1, Omitted);
	}
	const std::streamoff count = report.size() - offset;
	in.seekg(size - count);
	if (!in.read(report.data() + offset, count)) return;

	// Use the last event's local time, not the time of this restart. Never
	// overwrite a report from another launch in the same second.
	char stamp[32];
	const auto *local = std::localtime(&lastWrite);
	if (!local || !std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", local)) return;
	for (int index = 0; index < 100; ++index)
	{
		char name[64];
		std::snprintf(name, sizeof(name), "openxcom-crash-%s-%02d.log", stamp, index);
		const auto path = previous.parent_path() / name;
		if (fs::exists(fs::symlink_status(path))) continue;
#ifdef _WIN32
		auto *out = _wfopen(path.c_str(), L"wbx");
#else
		auto *out = std::fopen(path.c_str(), "wbx");
#endif
		if (!out) return;
		const bool written = std::fwrite(report.data(), 1, report.size(), out) == report.size();
		if (std::fclose(out) == 0 && written)
			prune(path);
		else
			fs::remove(path);
		return;
	}
}

/// Rotate in the same directory. If rotation fails, append to the existing
/// log rather than erasing the only evidence. Logging must never block play.
inline bool begin(const std::string &name, std::time_t lastWrite) noexcept
{
	try
	{
		const auto path = fs::absolute(fs::u8path(name));
		const auto status = fs::symlink_status(path);
		if (fs::exists(status))
		{
			if (!fs::is_regular_file(status)) return false;
			const auto previous = path.parent_path() / "openxcom.previous.log";
			std::error_code ec;
			fs::rename(path, previous, ec);
			if (ec) return true;
			// Failure to archive must not prevent the next session starting.
			try { recover(previous, lastWrite); }
			catch (const fs::filesystem_error &) {}
		}
		std::ofstream(path, std::ios::binary | std::ios::app) << Started;
	}
	catch (const std::exception &) { return false; }
	return true;
}

/// Called only on normal exits, after teardown. An atexit hook would also
/// run on the engine's exit(EXIT_FAILURE) path and mask a crash.
inline void finish(const std::string &name) noexcept
{
	try
	{
		if (!name.empty()) std::ofstream(fs::u8path(name), std::ios::binary | std::ios::app) << Finished;
	}
	catch (const std::exception &) {}
}
}
}
