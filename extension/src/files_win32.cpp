/* Copyright 2026 ETF2L Contributors, Dave
 *
 * The file calls of files.h on Windows, through the wide-character API:
 * paths arrive as UTF-8 and are converted once per call. A link (symlink or
 * junction) at the file itself is never followed: files are opened with
 * FILE_FLAG_OPEN_REPARSE_POINT and deleted or renamed as themselves. */
#include "files.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <random>
#include <utility>
#include <vector>

namespace smgit {

namespace {

const char kRandomChars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
const int kRandomLength = 6;
const int kLeftoverAttempts = 100;
/* Seconds between 1601, where FILETIME starts, and 1970. */
const int64_t kFileTimeEpochOffset = 11644473600LL;
const int64_t kFileTimeTicksPerSecond = 10000000LL;

std::wstring WidenFrom(UINT codePage, const std::string &text)
{
	if (text.empty())
		return {};
	int length = MultiByteToWideChar(codePage, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
	std::wstring wide(static_cast<size_t>(length), L'\0');
	MultiByteToWideChar(codePage, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
	return wide;
}

std::wstring Widen(const std::string &text)
{
	return WidenFrom(CP_UTF8, text);
}

std::string Narrow(const std::wstring &wide)
{
	if (wide.empty())
		return {};
	int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr,
	                                 nullptr);
	std::string text(static_cast<size_t>(length), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), text.data(), length, nullptr,
	                    nullptr);
	return text;
}

std::error_code LastError()
{
	return std::error_code(static_cast<int>(GetLastError()), std::system_category());
}

std::error_code ErrorUnless(BOOL succeeded)
{
	return succeeded ? std::error_code() : LastError();
}

HANDLE HandleOf(void *handle)
{
	return static_cast<HANDLE>(handle);
}

std::string RandomSuffix()
{
	std::random_device random;
	std::uniform_int_distribution<size_t> pick(0, sizeof(kRandomChars) - 2);
	std::string suffix;
	for (int i = 0; i < kRandomLength; i++)
		suffix += kRandomChars[pick(random)];
	return suffix;
}

/* Whether Windows refused a change to a file because a process has it
 * open, the case where it may still be moved aside. */
bool IsInUse(const std::error_code &failure)
{
	return failure.value() == ERROR_ACCESS_DENIED || failure.value() == ERROR_SHARING_VIOLATION;
}

/* Whether a regular file, not a directory or a link, is at path. */
bool IsRegularFileAt(const std::wstring &path)
{
	DWORD attributes = GetFileAttributesW(path.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES &&
	       (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0;
}

/* Moves the file at path to a new <path>.git-old-XXXXXX, hidden; the new
 * name, or none when no free name was found or the move failed. */
std::optional<std::wstring> SetAside(const std::wstring &path, std::error_code &failure)
{
	for (int attempt = 0; attempt < kLeftoverAttempts; attempt++) {
		std::wstring leftover = path + Widen(kLeftoverMark + RandomSuffix());
		if (MoveFileExW(path.c_str(), leftover.c_str(), 0)) {
			/* Replaces every other attribute: a read-only one would keep
			 * the leftover from being deleted. */
			SetFileAttributesW(leftover.c_str(), FILE_ATTRIBUTE_HIDDEN);
			return leftover;
		}
		failure = LastError();
		if (failure != std::errc::file_exists)
			return std::nullopt;
	}
	return std::nullopt;
}

/* The leftover once deleting it was tried: none when it is gone already. */
std::optional<std::string> UnlessDeleted(const std::wstring &leftover)
{
	if (DeleteFileW(leftover.c_str()))
		return std::nullopt;
	return Narrow(leftover);
}

} // namespace

std::filesystem::path PathOf(const std::string &path)
{
	return std::filesystem::path(Widen(path));
}

std::string TextOf(const std::filesystem::path &path)
{
	return Narrow(path.generic_wstring());
}

std::string FromSystemEncoding(const std::string &path)
{
	return Narrow(WidenFrom(CP_ACP, path));
}

std::string FoldedForComparison(const std::string &path)
{
	std::wstring wide = Widen(path);
	if (wide.empty())
		return path;
	std::vector<wchar_t> folded(wide.size());
	int length = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide.data(), static_cast<int>(wide.size()),
	                           folded.data(), static_cast<int>(folded.size()), nullptr, nullptr, 0);
	if (length <= 0)
		return path;
	return Narrow(std::wstring(folded.data(), static_cast<size_t>(length)));
}

File::~File()
{
	if (isOpen())
		CloseHandle(HandleOf(m_handle));
}

File::File(File &&other) noexcept : m_handle(std::exchange(other.m_handle, INVALID_HANDLE_VALUE)) {}

File &File::operator=(File &&other) noexcept
{
	if (this != &other) {
		if (isOpen())
			CloseHandle(HandleOf(m_handle));
		m_handle = std::exchange(other.m_handle, INVALID_HANDLE_VALUE);
	}
	return *this;
}

bool File::isOpen() const
{
	return HandleOf(m_handle) != INVALID_HANDLE_VALUE && m_handle != nullptr;
}

std::optional<size_t> File::Read(void *buffer, size_t size)
{
	DWORD got = 0;
	DWORD wanted = static_cast<DWORD>(std::min<size_t>(size, MAXDWORD));
	if (!ReadFile(HandleOf(m_handle), buffer, wanted, &got, nullptr))
		return std::nullopt;
	return static_cast<size_t>(got);
}

std::error_code File::WriteAll(const void *data, size_t size)
{
	const char *next = static_cast<const char *>(data);
	while (size > 0) {
		DWORD written = 0;
		DWORD piece = static_cast<DWORD>(std::min<size_t>(size, MAXDWORD));
		if (!WriteFile(HandleOf(m_handle), next, piece, &written, nullptr))
			return LastError();
		if (written == 0)
			return std::make_error_code(std::errc::io_error);
		next += written;
		size -= written;
	}
	return {};
}

std::error_code File::SetExecutable(bool)
{
	return {};
}

std::error_code File::Close()
{
	HANDLE handle = HandleOf(std::exchange(m_handle, INVALID_HANDLE_VALUE));
	return ErrorUnless(CloseHandle(handle));
}

std::optional<RegularFile> OpenRegularFile(const std::string &path)
{
	File file(CreateFileW(Widen(path).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
	                      nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
	if (!file.isOpen())
		return std::nullopt;
	BY_HANDLE_FILE_INFORMATION info;
	if (GetFileType(HandleOf(file.Native())) != FILE_TYPE_DISK ||
	    !GetFileInformationByHandle(HandleOf(file.Native()), &info) ||
	    (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0)
		return std::nullopt;
	uint64_t size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
	return RegularFile{std::move(file), size};
}

File CreateFileAnew(const std::string &path, std::error_code &failure)
{
	std::wstring wide = Widen(path);
	DeleteFileW(wide.c_str());
	File file(CreateFileW(wide.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
	                      FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
	failure = file.isOpen() ? std::error_code() : LastError();
	return file;
}

bool PathExists(const std::string &path)
{
	return GetFileAttributesW(Widen(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

time_t ModifiedTime(const std::string &path)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExW(Widen(path).c_str(), GetFileExInfoStandard, &data))
		return 0;
	int64_t ticks = (static_cast<int64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
	                data.ftLastWriteTime.dwLowDateTime;
	return static_cast<time_t>(ticks / kFileTimeTicksPerSecond - kFileTimeEpochOffset);
}

Replacement MoveOnto(const std::string &from, const std::string &to)
{
	std::wstring source = Widen(from);
	std::wstring target = Widen(to);
	if (MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
		return {};
	std::error_code failure = LastError();
	if (!IsInUse(failure) || !IsRegularFileAt(target))
		return Replacement{failure, std::nullopt};

	std::optional<std::wstring> leftover = SetAside(target, failure);
	if (!leftover)
		return Replacement{failure, std::nullopt};
	if (!MoveFileExW(source.c_str(), target.c_str(), 0)) {
		failure = LastError();
		MoveFileExW(leftover->c_str(), target.c_str(), 0);
		return Replacement{failure, std::nullopt};
	}
	return Replacement{{}, UnlessDeleted(*leftover)};
}

Replacement DeleteOrSetAside(const std::string &path)
{
	std::wstring wide = Widen(path);
	if (DeleteFileW(wide.c_str()))
		return {};
	std::error_code failure = LastError();
	if (failure == std::errc::no_such_file_or_directory)
		return {};
	if (!IsInUse(failure) || !IsRegularFileAt(wide))
		return Replacement{failure, std::nullopt};

	std::optional<std::wstring> leftover = SetAside(wide, failure);
	if (!leftover)
		return Replacement{failure, std::nullopt};
	return Replacement{{}, UnlessDeleted(*leftover)};
}

std::error_code Unlink(const std::string &path)
{
	return ErrorUnless(DeleteFileW(Widen(path).c_str()));
}

std::error_code RemoveEmptyDirectory(const std::string &path)
{
	return ErrorUnless(RemoveDirectoryW(Widen(path).c_str()));
}

std::error_code RenameDirectory(const std::string &from, const std::string &to)
{
	return ErrorUnless(MoveFileExW(Widen(from).c_str(), Widen(to).c_str(), 0));
}

std::error_code CreateDirectoryExclusively(const std::string &path)
{
	return ErrorUnless(CreateDirectoryW(Widen(path).c_str(), nullptr));
}

} // namespace smgit
