// WideMarks: amiga::Machine with more than one game in the program. The start of each game is a specialisation of
// Machine::bootGame<Tag> in the game's loader (games/<id>/src/<ns>/loader.cpp); the game selects it before boot(err)
// (Machine::selectedGame). The other parts of the Machine interface left to the ports are not used by these games.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "amiga/machine.h"

namespace amiga {

// no save folder: nothing these games write goes to disk (Files::write keeps it in memory until the game closes).
// boot(saveDir, err) of the single-game ports is not defined here.
bool Machine::boot(std::string& err) {
    if (!selectedGame) { err = "no game selected for the machine"; return false; }
    return (this->*selectedGame)(err);
}

void Machine::installGameHooks(uint32_t) {}
std::string Machine::readName(uint32_t) const { return {}; }
std::string Machine::savePath(const std::string&) const { return {}; }
bool Machine::loadFileBytes(const std::string&, std::vector<uint8_t>&) { return false; }
bool Machine::loadFilePart(const std::string&, uint32_t, uint32_t, uint32_t) { return false; }
bool Machine::saveFilePart(const std::string&, uint32_t, uint32_t, uint32_t) { return false; }
uint32_t Machine::decrunch(uint32_t, uint32_t) { return 0; }

} // namespace amiga
