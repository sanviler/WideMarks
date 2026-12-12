// Static CPU: runs the recompiled blocks (see static_cpu.h).
#include "amiga/cpu.h"
#include "amiga/machine.h"
#include <cstdio>

namespace amiga {

Cpu::Cpu(Machine& m) : m_(m) {
    ctx_.user = &m;
    ctx_.srh = 0x27;
    ctx_.slowR8 = [](rc::Ctx* c, rc::u32 a) -> rc::u8 { return static_cast<Machine*>(c->user)->busRead8(a); };
    ctx_.slowR16 = [](rc::Ctx* c, rc::u32 a) -> rc::u16 { return static_cast<Machine*>(c->user)->busRead16(a); };
    ctx_.slowW8 = [](rc::Ctx* c, rc::u32 a, rc::u8 v) { static_cast<Machine*>(c->user)->busWrite8(a, v); };
    ctx_.slowW16 = [](rc::Ctx* c, rc::u32 a, rc::u16 v) { static_cast<Machine*>(c->user)->busWrite16(a, v); };
    ctx_.fault = [](rc::Ctx* c, const char* what, rc::u32 addr) {
        Machine* m = static_cast<Machine*>(c->user);
        if (m->log) { char b[96]; std::snprintf(b, sizeof b, "static CPU: %s at $%X", what, addr); m->log(b); }
        m->abort();
    };
}

void Cpu::setProgram(const rc::Program& p) {
    base_ = p.base; end_ = p.end;
    table_.assign((end_ - base_) / 2, nullptr);
    for (unsigned n = 0; n < p.partCount; ++n)
        for (const rc::BlockEntry* e = p.parts[n]; e->fn; ++e)
            if (e->addr >= base_ && e->addr < end_) table_[(e->addr - base_) / 2] = e->fn;
}

bool Cpu::hasBlock(uint32_t addr) const {
    return addr >= base_ && addr < end_ && !(addr & 1) && table_[(addr - base_) / 2] != nullptr;
}

void Cpu::bind() {
    ctx_.chip = m_.chip_.data(); ctx_.chipMask = m_.chipMask_;
    ctx_.exp = m_.exp_.data(); ctx_.expBase = Machine::kExpBase; ctx_.expSize = m_.expSize_;
    ctx_.priv = m_.private_.data(); ctx_.privBase = Machine::kPrivateBase; ctx_.privSize = Machine::kPrivateSize;
}

void Cpu::reset() {
    const int64_t clock = ctx_.clock;
    for (auto& d : ctx_.d) d = 0;
    for (auto& a : ctx_.a) a = 0;
    ctx_.pc = 0; ctx_.srh = 0x27; ctx_.stopped = 0; ctx_.clock = clock;
    ctx_.X = ctx_.N = ctx_.Z = ctx_.V = ctx_.C = 0;
    ipl_ = 0;
    bind();
}

void Cpu::execute() {
    rc::Ctx* c = &ctx_;
    if (c->exp != m_.exp_.data() || c->chipMask != m_.chipMask_ || c->expSize != m_.expSize_) bind();
    if (ipl_ > (c->srh & 7) || ipl_ == 7) { rc::interrupt(c, ipl_); return; }
    if (c->stopped) { c->clock += 4; return; }
    const uint32_t pc = c->pc;
    if (pc >= base_ && pc < end_ && !(pc & 1)) {
        if (const rc::BlockFn fn = table_[(pc - base_) / 2]) { fn(c); return; }
    } else if (pc - Machine::kPrivateBase < Machine::kPrivateSize) {
        c->clock += 8;                                // a native routine that waits: time goes on
        return;
    }
    c->fault(c, "no recompiled code", pc);
    c->clock += 4;
}

} // namespace amiga
