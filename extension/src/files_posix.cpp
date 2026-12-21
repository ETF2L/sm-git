/* Copyright 2026 ETF2L Contributors, Dave
 *
 * The file calls of files.h on Linux. */
#include "files.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <utility>

namespace smgit {

namespace {

std::error_code LastError()
{
	return std::error_code(errno, std::generic_category());
}

std::error_code ErrorOf(int code)
{
	return code == 0 ? std::error_code() : LastError();
}

} // namespace

std::filesystem::path PathOf(const std::string &path)
{
	return std::filesystem::path(path);
}

std::string TextOf(const std::filesystem::path &path)
{
	return path.string();
}

std::string FromSystemEncoding(const std::string &path)
{
	return path;
}

std::string FoldedForComparison(const std::string &path)
{
	return path;
}

File::~File()
{
	if (m_fd >= 0)
		close(m_fd);
}

File::File(File &&other) noexcept : m_fd(std::exchange(other.m_fd, -1)) {}

File &File::operator=(File &&other) noexcept
{
	if (this != &other) {
		if (m_fd >= 0)
			close(m_fd);
		m_fd = std::exchange(other.m_fd, -1);
	}
	return *this;
}

bool File::isOpen() const
{
	return m_fd >= 0;
}

std::optional<size_t> File::Read(void *buffer, size_t size)
{
	for (;;) {
		ssize_t got = read(m_fd, buffer, size);
		if (got >= 0)
			return static_cast<size_t>(got);
		if (errno != EINTR)
			return std::nullopt;
	}
}

std::error_code File::WriteAll(const void *data, size_t size)
{
	const char *next = static_cast<const char *>(data);
	while (size > 0) {
		ssize_t written = write(m_fd, next, size);
		if (written < 0 && errno == EINTR)
			continue;
		if (written < 0)
			return LastError();
		if (written == 0)
			return std::make_error_code(std::errc::io_error);
		next += written;
		size -= static_cast<size_t>(written);
	}
	return {};
}

std::error_code File::SetExecutable(bool isExecutable)
{
	return ErrorOf(fchmod(m_fd, isExecutable ? 0755 : 0644));
}

std::error_code File::Close()
{
	int fd = std::exchange(m_fd, -1);
	return ErrorOf(close(fd));
}

std::optional<RegularFile> OpenRegularFile(const std::string &path)
{
	File file(open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
	if (!file.isOpen())
		return std::nullopt;
	struct stat info;
	if (fstat(file.Native(), &info) != 0 || !S_ISREG(info.st_mode))
		return std::nullopt;
	return RegularFile{std::move(file), static_cast<uint64_t>(info.st_size)};
}

File CreateFileAnew(const std::string &path, std::error_code &failure)
{
	unlink(path.c_str());
	File file(open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
	failure = file.isOpen() ? std::error_code() : LastError();
	return file;
}

bool PathExists(const std::string &path)
{
	struct stat info;
	return lstat(path.c_str(), &info) == 0;
}

time_t ModifiedTime(const std::string &path)
{
	struct stat info;
	return lstat(path.c_str(), &info) == 0 ? info.st_mtime : 0;
}

Replacement MoveOnto(const std::string &from, const std::string &to)
{
	return Replacement{ErrorOf(rename(from.c_str(), to.c_str())), std::nullopt};
}

Replacement DeleteOrSetAside(const std::string &path)
{
	std::error_code failure = Unlink(path);
	if (failure == std::errc::no_such_file_or_directory)
		failure.clear();
	return Replacement{failure, std::nullopt};
}

std::error_code Unlink(const std::string &path)
{
	return ErrorOf(unlink(path.c_str()));
}

std::error_code RemoveEmptyDirectory(const std::string &path)
{
	return ErrorOf(rmdir(path.c_str()));
}

std::error_code RenameDirectory(const std::string &from, const std::string &to)
{
	return ErrorOf(rename(from.c_str(), to.c_str()));
}

std::error_code CreateDirectoryExclusively(const std::string &path)
{
	/* The mode follows the umask, as for every other directory of the
	 * repository. */
	return ErrorOf(mkdir(path.c_str(), 0777));
}

} // namespace smgit
