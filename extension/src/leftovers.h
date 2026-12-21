/* Copyright 2026 ETF2L Contributors, Dave
 *
 * The files a write-out moved aside on Windows because they were open (see
 * MoveOnto in files.h), listed one per line in a file of the server's own,
 * so that they are deleted once they are free: at the next load at the
 * latest. Knows neither git nor SourceMod. */
#ifndef SMGIT_LEFTOVERS_H
#define SMGIT_LEFTOVERS_H

#include <string>
#include <vector>

namespace smgit {

/* Adds the leftover to the list file, which is created when missing. */
void NoteLeftover(const std::string &list, const std::string &leftover);

/* Deletes every listed leftover that is free by now, and keeps the others
 * listed; the list file goes when none is left. Only names carrying
 * kLeftoverMark are deleted, whatever else the file lists. Returns what
 * was deleted. */
std::vector<std::string> DeleteLeftovers(const std::string &list);

} // namespace smgit

#endif // SMGIT_LEFTOVERS_H
