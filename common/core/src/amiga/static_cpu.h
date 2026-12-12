#pragma once
// Static CPU: the 68000 code of the game is not interpreted, it has been recompiled to C (tools/recomp).
// This class takes the place of the Moira adapter (same small interface, used by the machine and by the loaders),
// selected with AMIGACORE_STATIC_CPU. The port registers its generated code with setProgram(): linked into the
// executable (developer tools) or loaded at runtime from a module built on the player's computer.
#include "amiga/recomp_rt.h"
#include <vector>

namespace moira {                 // the two names of Moira that the machine uses
using u8 = uint8_t;
enum class Model { M68000 };
} // namespace moira

namespace amiga {

class Machine;

class Cpu {
public:
    explicit Cpu(Machine& m);
    // generated code: lists of blocks (each ended by a null entry), code area [base, end)
    void setProgram(const rc::Program& p);
    bool hasBlock(uint32_t addr) const;

    void setModel(moira::Model) {}
    void reset();
    void execute();                                   // one block (or an interrupt entry)

    uint32_t getD(int n) const { return ctx_.d[n]; }
    void setD(int n, uint32_t v) { ctx_.d[n] = v; }
    uint32_t getA(int n) const { return ctx_.a[n]; }
    void setA(int n, uint32_t v) { ctx_.a[n] = v; }
    uint32_t getPC() const { return ctx_.pc; }
    uint32_t getPC0() const { return ctx_.pc; }
    void setPC(uint32_t v) { ctx_.pc = v; }
    void setPC0(uint32_t) {}
    void setIRD(uint16_t) {}
    void setIRC(uint16_t) {}
    uint16_t getSR() const { return rc::getSR(&ctx_); }
    void setSR(uint16_t v) { rc::setSR(&ctx_, v); }
    int64_t getClock() const { return ctx_.clock; }
    void setClock(int64_t v) { ctx_.clock = v; }
    void setIPL(moira::u8 level) { ipl_ = level; }
    rc::Ctx& context() { return ctx_; }

private:
    Machine& m_;
    rc::Ctx ctx_{};
    int ipl_ = 0;
    std::vector<rc::BlockFn> table_;                  // one entry per even address of the code area
    uint32_t base_ = 0, end_ = 0;
    void bind();
};

} // namespace amiga
