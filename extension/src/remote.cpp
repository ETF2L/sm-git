/* Copyright 2026 ETF2L Contributors, Dave */
#include "remote.h"

#include "files.h"

#include <ctype.h>
#include <string.h>

#include <filesystem>

namespace smgit {

namespace {

namespace fs = std::filesystem;

const char kScheme[] = "https://";
const char kGitDirectoryName[] = ".git";
const size_t kSchemeLength = sizeof(kScheme) - 1;
/* What Windows takes for a device wherever it stands in a path, also with
 * an extension: "nul.txt" is NUL. */
const char *const kWindowsDeviceNames[] = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
/* Followed by a digit, or a superscript one, two or three in UTF-8. */
const char *const kWindowsNumberedDevices[] = {"COM", "LPT"};
const char *const kWindowsDeviceNumbers[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
                                             "\xC2\xB9", "\xC2\xB2", "\xC2\xB3"};
const char kWindowsForbiddenChars[] = "\\:*?\"<>|";

bool IsHostChar(char c)
{
	return isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-';
}

bool IsPathChar(char c)
{
	return isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' || c == '~';
}

bool EndsWith(const std::string &text, const std::string &suffix)
{
	return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool EqualsIgnoringCase(const std::string &a, const char *b)
{
	size_t length = strlen(b);
	if (a.size() != length)
		return false;
	for (size_t i = 0; i < length; i++) {
		if (toupper(static_cast<unsigned char>(a[i])) != toupper(static_cast<unsigned char>(b[i])))
			return false;
	}
	return true;
}

/* The path with "." and ".." resolved, "/" between its parts and without a
 * trailing slash, unless it is the top of the file system ("/", "C:/"). */
std::string NormalizedPath(const std::string &path)
{
	fs::path normalPath = PathOf(path).lexically_normal();
	std::string normal = TextOf(normalPath);
	std::string top = TextOf(normalPath.root_path());
	while (normal.size() > top.size() && normal.back() == '/')
		normal.pop_back();
	return normal;
}

/* Whether Windows takes the name for a device. */
bool IsWindowsDeviceName(const std::string &name)
{
	std::string stem = name.substr(0, name.find('.'));
	while (!stem.empty() && stem.back() == ' ')
		stem.pop_back();
	for (const char *device : kWindowsDeviceNames) {
		if (EqualsIgnoringCase(stem, device))
			return true;
	}
	for (const char *device : kWindowsNumberedDevices) {
		for (const char *number : kWindowsDeviceNumbers) {
			if (EqualsIgnoringCase(stem, (std::string(device) + number).c_str()))
				return true;
		}
	}
	return false;
}

/* "host" or "host:port", lower-cased; empty when it is neither. */
std::string ParseAuthority(const std::string &authority)
{
	size_t colon = authority.find(':');
	std::string host = authority.substr(0, colon);
	if (host.empty() || host.front() == '.' || host.front() == '-')
		return {};
	for (char &c : host) {
		if (!IsHostChar(c))
			return {};
		c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
	}
	if (colon == std::string::npos)
		return host;

	std::string port = authority.substr(colon + 1);
	if (port.empty() || port.size() > 5)
		return {};
	for (char c : port) {
		if (!isdigit(static_cast<unsigned char>(c)))
			return {};
	}
	return host + ":" + port;
}

} // namespace

bool IsSafeEntryName(const std::string &name)
{
	if (name.empty() || name == "." || name == ".." || EqualsIgnoringCase(name, kGitDirectoryName))
		return false;
	return name.find('/') == std::string::npos && name.find('\0') == std::string::npos;
}

bool IsWindowsSafeName(const std::string &name)
{
	if (name.empty() || name.back() == '.' || name.back() == ' ' || IsWindowsDeviceName(name))
		return false;
	for (char c : name) {
		if (static_cast<unsigned char>(c) < 0x20 || strchr(kWindowsForbiddenChars, c))
			return false;
	}
	return true;
}

bool IsAtOrBelow(const std::string &path, const std::string &directory)
{
	std::string place = FoldedForComparison(NormalizedPath(path));
	std::string bound = FoldedForComparison(NormalizedPath(directory));
	if (bound.empty() || place.compare(0, bound.size(), bound) != 0)
		return false;
	return place.size() == bound.size() || bound.back() == '/' || place[bound.size()] == '/';
}

std::optional<std::string> PathBelow(const std::string &directory, const std::string &relative)
{
	std::string joined = directory + "/" + relative;
	if (!IsAtOrBelow(joined, directory))
		return std::nullopt;
	return joined;
}

std::optional<Remote> ParseRemoteUrl(const std::string &url, std::string &error)
{
	if (url.compare(0, kSchemeLength, kScheme) != 0) {
		error = "only https:// URLs are accepted";
		return std::nullopt;
	}
	size_t pathStart = url.find('/', kSchemeLength);
	if (pathStart == std::string::npos) {
		error = "the URL names no repository path";
		return std::nullopt;
	}
	std::string authority = ParseAuthority(url.substr(kSchemeLength, pathStart - kSchemeLength));
	if (authority.empty() || EndsWith(authority.substr(0, authority.find(':')), ".git")) {
		error = "the URL's host must be a plain host name, optionally with a port";
		return std::nullopt;
	}

	std::string path = url.substr(pathStart + 1);
	while (!path.empty() && path.back() == '/')
		path.pop_back();
	/* Without its ".git", a last part of only ".git" would name another
	 * remote: "owner/.git" would become "owner". */
	if (path == kGitDirectoryName || EndsWith(path, std::string("/") + kGitDirectoryName)) {
		error = "the URL's path must name a repository, not end in a part \".git\"";
		return std::nullopt;
	}
	if (EndsWith(path, kGitDirectoryName))
		path.erase(path.size() - (sizeof(kGitDirectoryName) - 1));
	for (char c : path) {
		if (c != '/' && !IsPathChar(c)) {
			error = "the URL's path may only hold letters, digits, '.', '-', '_', '~' and '/'";
			return std::nullopt;
		}
	}
	std::optional<std::string> repoPath = ParseRepoPath(path);
	if (!repoPath || repoPath->empty()) {
		error = "the URL's path must name a repository, without empty, \".\" or \"..\" segments";
		return std::nullopt;
	}

	/* A part ending in ".git" would put this repository inside the directory
	 * of another one. */
	if (EndsWith(*repoPath, ".git") || repoPath->find(".git/") != std::string::npos) {
		error = "no part of the URL's path may end in \".git\", except the last";
		return std::nullopt;
	}

	std::string name = authority + "/" + *repoPath;
	return Remote{kScheme + name, name};
}

std::optional<std::string> ParseGamePath(const std::string &path)
{
	if (path.find('\\') != std::string::npos)
		return std::nullopt;
	std::optional<std::string> parsed = ParseRepoPath(path);
	if (!parsed || parsed->empty())
		return std::nullopt;
	return parsed;
}

std::optional<std::string> ParseRepoPath(const std::string &path)
{
	std::string trimmed = path;
	if (!trimmed.empty() && trimmed.back() == '/')
		trimmed.pop_back();
	if (trimmed.empty())
		return trimmed;

	for (size_t start = 0; ; ) {
		size_t end = trimmed.find('/', start);
		std::string segment = trimmed.substr(start, end == std::string::npos ? end : end - start);
		if (!IsSafeEntryName(segment))
			return std::nullopt;
		if (end == std::string::npos)
			return trimmed;
		start = end + 1;
	}
}

} // namespace smgit
