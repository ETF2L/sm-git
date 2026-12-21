/* Copyright 2026 ETF2L Contributors, Dave
 *
 * The file system calls the core makes that std::filesystem has no safe
 * form of, for Linux (files_posix.cpp) and Windows (files_win32.cpp): files
 * opened and created without following a link at the file itself, renames
 * that replace or never replace, exclusive directories. Paths are UTF-8 on
 * both systems; errors are std::error_code, which compare with std::errc on
 * both. Knows neither git nor SourceMod. */
#ifndef SMGIT_FILES_H
#define SMGIT_FILES_H

#include <stdint.h>
#include <time.h>

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

namespace smgit {

#ifdef _WIN32
const bool kIsWindows = true;
#else
const bool kIsWindows = false;
#endif

/* The std::filesystem path of a UTF-8 path, and the UTF-8 path of one, with
 * "/" between its parts on both systems. */
std::filesystem::path PathOf(const std::string &path);
std::string TextOf(const std::filesystem::path &path);

/* A path from the system's own char API in UTF-8: as it is on Linux,
 * converted from the ANSI code page on Windows, where SourceMod's paths are
 * in it. */
std::string FromSystemEncoding(const std::string &path);

/* The path as the file system compares names: as it is on Linux, upper-cased
 * on Windows, whose file names ignore case. */
std::string FoldedForComparison(const std::string &path);

/* An open file, closed when it goes out of scope. */
class File {
public:
	File() = default;
	~File();
	File(File &&other) noexcept;
	File &operator=(File &&other) noexcept;
	File(const File &) = delete;
	File &operator=(const File &) = delete;

	bool isOpen() const;

	/* Reads at most size bytes; the number read, 0 at the end, or none on
	 * an error. */
	std::optional<size_t> Read(void *buffer, size_t size);

	/* Writes all size bytes. */
	std::error_code WriteAll(const void *data, size_t size);

	/* Lets the file be executed on Linux; nothing on Windows. */
	std::error_code SetExecutable(bool isExecutable);

	/* Closes the file, with the error a delayed write may only report here. */
	std::error_code Close();

#ifdef _WIN32
	explicit File(void *handle) : m_handle(handle) {}
	void *Native() const { return m_handle; }

private:
	void *m_handle = reinterpret_cast<void *>(-1);
#else
	explicit File(int fd) : m_fd(fd) {}
	int Native() const { return m_fd; }

private:
	int m_fd = -1;
#endif
};

/* The regular file at path, opened for reading, with its size; none when
 * there is nothing, a link (never followed), a FIFO (never waited on) or
 * anything else but a regular file. */
struct RegularFile {
	File file;
	uint64_t size;
};
std::optional<RegularFile> OpenRegularFile(const std::string &path);

/* Creates the file anew, only readable and writable by its owner. Whatever
 * has its name, a file or a link, is deleted first, which never follows a
 * link, and the file is only created when nothing took the name in
 * between. */
File CreateFileAnew(const std::string &path, std::error_code &failure);

/* Whether anything is at path, a link counted as itself. */
bool PathExists(const std::string &path);

/* When what is at path last changed, a link counted as itself; 0 when that
 * is unknown. */
time_t ModifiedTime(const std::string &path);

/* What MoveOnto or DeleteOrSetAside did. */
struct Replacement {
	std::error_code failure;
	/* Windows only: where the old file was moved because it was open, for
	 * example a loaded extension, and could not be deleted yet. */
	std::optional<std::string> leftover;
};

/* Moves the file from onto to, replacing what is there. Where Windows
 * refuses to replace an open file, the old one is moved aside to
 * <to>.git-old-XXXXXX first (see kLeftoverMark), and back when the move of
 * the new one fails. */
Replacement MoveOnto(const std::string &from, const std::string &to);

/* Deletes the file at path, never what a link there leads to. Where Windows
 * refuses to delete an open file, it is moved aside like in MoveOnto.
 * Nothing at path is no failure. */
Replacement DeleteOrSetAside(const std::string &path);

/* Deletes the file at path, never what a link there leads to; nothing more. */
std::error_code Unlink(const std::string &path);

/* Deletes the directory at path when it is empty. */
std::error_code RemoveEmptyDirectory(const std::string &path);

/* Renames the directory from to to. Fails when a directory with entries is
 * at to; an empty one is replaced on Linux, and anything there makes it
 * fail on Windows. */
std::error_code RenameDirectory(const std::string &from, const std::string &to);

/* Creates the directory at path; std::errc::file_exists when anything is
 * there already, so of several processes exactly one creates it. */
std::error_code CreateDirectoryExclusively(const std::string &path);

/* The mark in the name of a file MoveOnto or DeleteOrSetAside moved aside. */
const char kLeftoverMark[] = ".git-old-";

} // namespace smgit

#endif // SMGIT_FILES_H
