/* Copyright 2026 ETF2L Contributors, Dave */
#include "leftovers.h"

#include "files.h"

#include <fstream>

namespace smgit {

namespace {

bool IsLeftoverName(const std::string &path)
{
	size_t nameStart = path.find_last_of('/');
	return path.find(kLeftoverMark, nameStart == std::string::npos ? 0 : nameStart) != std::string::npos;
}

} // namespace

void NoteLeftover(const std::string &list, const std::string &leftover)
{
	std::ofstream(PathOf(list), std::ios::binary | std::ios::app) << leftover << '\n';
}

std::vector<std::string> DeleteLeftovers(const std::string &list)
{
	std::vector<std::string> deleted;
	std::vector<std::string> remaining;
	{
		std::ifstream in(PathOf(list), std::ios::binary);
		if (!in)
			return deleted;
		for (std::string line; std::getline(in, line);) {
			if (!IsLeftoverName(line))
				continue;
			std::error_code failure = Unlink(line);
			if (!failure)
				deleted.push_back(line);
			else if (failure != std::errc::no_such_file_or_directory)
				remaining.push_back(line);
		}
	}

	if (remaining.empty()) {
		Unlink(list);
		return deleted;
	}
	std::ofstream out(PathOf(list), std::ios::binary | std::ios::trunc);
	for (const std::string &leftover : remaining)
		out << leftover << '\n';
	return deleted;
}

} // namespace smgit
