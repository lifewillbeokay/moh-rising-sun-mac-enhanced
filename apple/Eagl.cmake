# SPDX-License-Identifier: GPL-3.0-or-later
# Observe EAGL after material parameter expansion and before GX setup.
set(marker "  // Conditionally add profiling code.")
string(REPLACE "${marker}" [=[
  if ((enhanced::eagl::method(em_address).fields || enhanced::eagl::boundary(em_address)) &&
      (!enhanced::eagl::actorMethod(em_address) ||
       enhanced::eagl::sceneReplay()) &&
      enhanced::dispatch::active &&
      IsStaticRecompFallback() && !IsDebuggingEnabled() &&
      enhanced::eagl::mode() != enhanced::eagl::Mode::Off)
    ABI_CallFunction(&enhanced::eagl::capture<Core::System>, &m_system, em_address);
  if (enhanced::eagl::immediate::method(em_address) && enhanced::dispatch::active &&
      IsStaticRecompFallback() && !IsDebuggingEnabled() &&
      enhanced::eagl::captureScene())
    ABI_CallFunction(&enhanced::eagl::immediate::capture<Core::System>, &m_system, em_address);
  // Conditionally add profiling code.]=] observed "${patched}")
if(observed STREQUAL patched)
    message(FATAL_ERROR "Review the EAGL material capture boundary")
endif()

# Particle, lifetime and test hooks run inside blocks. Use the same register
# flush as the adjacent debug callbacks. Lifetime hooks are exclusive to
# Direct. The default JIT is unchanged.
set(marker "    if (HandleFunctionHooking(op.address))")
string(REPLACE "${marker}" [=[
    if ((op.address == enhanced::eagl::ParticleVertex || op.address == enhanced::eagl::ParticleReturn ||
         enhanced::eagl::transport(op.address) ||
         (enhanced::eagl::bodyBoundary(op.address) && enhanced::eagl::directPlay() &&
          enhanced::eagl::persistentBodies()) ||
         (op.address == enhanced::eagl::ParticleEnd && enhanced::eagl::directPlay() &&
          std::getenv("RISING_SUN_CAPTURE_UPDATE"))) &&
        enhanced::dispatch::active && IsStaticRecompFallback() && !IsDebuggingEnabled() &&
        enhanced::eagl::captureScene())
    {
      FlushCarry();
      gpr.Flush(FlushMode::All, ARM64Reg::INVALID_REG);
      fpr.Flush(FlushMode::All, ARM64Reg::INVALID_REG);
      m_constant_propagation.Clear();
      if (enhanced::eagl::bodyBoundary(op.address))
        ABI_CallFunction(&enhanced::eagl::captureBody<Core::System>, &m_system, op.address);
      else if (op.address == enhanced::eagl::ParticleEnd)
        ABI_CallFunction(&enhanced::eagl::checkPacket<Core::System>, &m_system);
      else if (enhanced::eagl::transport(op.address))
        ABI_CallFunction(&enhanced::eagl::capture<Core::System>, &m_system, op.address);
      else
        ABI_CallFunction(&enhanced::eagl::particles<Core::System, EXCEPTION_EXTERNAL_INT>,
                         &m_system, op.address);
    }
    if (HandleFunctionHooking(op.address))]=] particle "${observed}")
if(particle STREQUAL observed)
    message(FATAL_ERROR "Review the particle capture boundary")
endif()
set(patched "#include \"EaglImmediate.hpp\"\n#include \"EaglParticles.hpp\"\n${particle}")

# The particle loop stores through a register. The pinned JIT's immediate
# gather optimization cannot see that address. Keep the original store for
# every burst, including unaligned writes that straddle the end of a line.
enhanced_source(core Core/PowerPC/JitArm64/JitArm64_BackPatch.cpp
    d4564823aeb55696acbd5f0ace02ebadf365ef904b4ba21a7d2e767cc7a35c32 Gather.hpp
    [=[#include "Core/PowerPC/JitArm64/Jit.h"]=]
    [=[#include "Core/PowerPC/JitArm64/Jit.h"
#include "Core/HW/GPFifo.h"
#include "Eagl.hpp"]=]
    "  bool in_far_code = false;"
    [=[  std::optional<FixupBranch> partial_store;
  // SafeStoreFromReg and the floating store emitter reserve W1, W2 and W30.
  // Emit before fast_access_start so a slow store cannot backpatch the guard.
  if (!emitting_routine && mode == MemAccessMode::Auto && !jo.fastmem &&
      addr == ARM64Reg::X2 && (flags & BackPatchInfo::FLAG_STORE) &&
      jo.optimizeGatherPipe && !jo.memcheck &&
      js.carryFlag == CarryFlag::InPPCState && enhanced::dispatch::active &&
      IsStaticRecompFallback() && !IsDebuggingEnabled() && enhanced::eagl::directPlay())
  {
    using namespace enhanced::gather;
    static_assert(GPFifo::GATHER_PIPE_SIZE == Line);
    static_assert(PPCSTATE_OFF(gather_pipe_ptr) + 8 == PPCSTATE_OFF(gather_pipe_base_ptr));
    const unsigned width = particleStore(js.compilerPC, js.op->inst.hex);
    const u32 byte = BackPatchInfo::FLAG_STORE | BackPatchInfo::FLAG_SIZE_8;
    const u32 single = BackPatchInfo::FLAG_STORE | BackPatchInfo::FLAG_FLOAT |
                       BackPatchInfo::FLAG_SIZE_32;
    // The same BAT, watchpoint and translation checks as an immediate
    // gather write. Changes invalidate this block in the pinned JIT.
    if (((width == 1 && flags == byte) || (width == 4 && flags == single)) &&
        m_mmu.IsOptimizableGatherPipeWrite(Port))
    {
      // Strict replay must detect missing code generation even if
      // the fallback produces the same packet.
      if (std::getenv("RISING_SUN_CAPTURE_UPDATE"))
        std::fprintf(stderr, "[eagl-store] pc=%u width=%u\n", js.compilerPC, width);
      using enum ARM64Reg;
      MOVI2R(W1, Port);
      CMP(W2, W1);
      const auto other = B(CC_NEQ);
      LDRB(IndexType::Unsigned, W1, X1, MOVPage2R(X1, &enhanced::dispatch::active));
      const auto inactive = CBZ(W1);
      LDRB(IndexType::Unsigned, W1, PPC_REG, PPCSTATE_OFF(m_enable_dcache));
      const auto cached = CBNZ(W1);
      LDP(IndexType::Signed, X1, X30, PPC_REG, PPCSTATE_OFF(gather_pipe_ptr));
      const auto missing = CBZ(X30);
      SUB(X30, X1, X30);
      CMP(X30, Line - width);
      const auto burst = B(CC_HS);
      if (width == 1)
        STRB(IndexType::Post, RS, X1, 1);
      else
      {
        m_float_emit.FMOV(W30, EncodeRegToSingle(RS));
        REV32(W30, W30);
        STR(IndexType::Post, W30, X1, 4);
      }
      STR(IndexType::Unsigned, X1, PPC_REG, PPCSTATE_OFF(gather_pipe_ptr));
      partial_store = B();
      SetJumpTarget(burst);
      SetJumpTarget(missing);
      SetJumpTarget(cached);
      SetJumpTarget(inactive);
      SetJumpTarget(other);
    }
  }
  bool in_far_code = false;]=]
    [=[}

void JitArm64::FlushPPCStateBeforeSlowAccess]=]
    [=[  if (partial_store)
    SetJumpTarget(*partial_store);
}

void JitArm64::FlushPPCStateBeforeSlowAccess]=])
