# SPDX-License-Identifier: GPL-3.0-or-later
# Use the same hash-checked, build-local VertexManagerBase as presentation.
function(enhanced_batch_hooks name)
    set(code "${${name}}")
    foreach(anchor IN ITEMS "  m_is_flushed = true;" "if (vert_decl.posmtx.enable)"
            "    CalculateZSlope(VertexLoaderManager::GetCurrentVertexFormat());"
            "  UploadUniforms();" "  DrawCurrentBatch(base_index,")
        string(FIND "${code}" "${anchor}" pos)
        if(pos EQUAL -1)
            message(FATAL_ERROR "Missing GX batching hook: ${anchor}")
        endif()
    endforeach()
    string(REPLACE "    CalculateZSlope(VertexLoaderManager::GetCurrentVertexFormat());"
        "    if (!palette.count || palette.vertices >= 3)\n      CalculateZSlope(VertexLoaderManager::GetCurrentVertexFormat());"
        code "${code}")
    string(REPLACE "  m_is_flushed = true;" [=[  auto& palette = enhanced::batch::pending;
  if (enhanced::batch::directWrite && palette.canJoin() && m_draw_counter && !m_cull_all)
  {
    // Preserve the last non-degenerate triangle's Z slope before the
    // incoming XF write, even when the next command forces a real flush.
    if (palette.vertices >= 3)
    {
      auto& sys = Core::System::GetInstance();
      sys.GetVertexShaderManager().SetConstants({}, sys.GetXFStateManager());
      CalculateZSlope(VertexLoaderManager::GetCurrentVertexFormat());
    }
    palette.boundary();
    return;
  }
  enhanced::batch::EndDraw end_draw;
  m_is_flushed = true;]=] code "${code}")
    string(REPLACE "if (vert_decl.posmtx.enable)"
        "if (vert_decl.posmtx.enable && !enhanced::batch::pending.count)" code "${code}")
    string(REPLACE "  UploadUniforms();" [=[  enhanced::batch::Upload upload(Core::System::GetInstance().GetVertexShaderManager(),
                                  VertexLoaderManager::g_current_components);
  UploadUniforms();]=] code "${code}")
    string(REPLACE "  DrawCurrentBatch(base_index," "  enhanced::batch::submitted();\n  DrawCurrentBatch(base_index,"
        code "${code}")
    set(${name} "#include \"BatchGX.hpp\"\n${code}" PARENT_SCOPE)
endfunction()

function(enhanced_batch)
    # Direct EAGL frames leave the FIFO payload unread. Account for the
    # uninterrupted prefix in bulk and let the CP retire its final line.
    enhanced_source(videocommon VideoCommon/Fifo.cpp
        e97608d44965c77589e405d9b1134597a6092d269b34e8fff1c0c690bb0f2f96 Eagl.hpp
        [=[      ReadDataFromFifo(fifo.CPReadPointer.load(std::memory_order_relaxed));
      u32 cycles = 0;
      m_video_buffer_read_ptr = OpcodeDecoder::RunFifo(
          DataReader(m_video_buffer_read_ptr, m_video_buffer_write_ptr), &cycles);
      available_ticks -= cycles;]=]
        [=[      static_assert(GPFifo::GATHER_PIPE_SIZE == enhanced::eagl::FifoWindow::Line);
      if (enhanced::eagl::skipBursts(fifo, available_ticks))
      {
        m_video_buffer_read_ptr = m_video_buffer_write_ptr;
      }
      else
      {
        ReadDataFromFifo(fifo.CPReadPointer.load(std::memory_order_relaxed));
        u32 cycles = 0;
        m_video_buffer_read_ptr = OpcodeDecoder::RunFifo(
            DataReader(m_video_buffer_read_ptr, m_video_buffer_write_ptr), &cycles);
        available_ticks -= cycles;
      }]=])
    enhanced_source(videocommon VideoCommon/VideoState.cpp
        d8de26c282ee224f2ef6f1817c4fb9b3af2ed2d4b11212e6f4616cf798b5298a BatchGX.hpp
        [=[#include "VideoCommon/VideoState.h"]=]
        [=[#include "VideoCommon/VideoState.h"
#include "Eagl.hpp"]=]
        "  p.Do(bpmem);"
        [=[  if (p.IsReadMode() && enhanced::eagl::directPlay())
    enhanced::eagl::localCache().reset();
  if (enhanced::play::session && enhanced::batch::enabled())
    enhanced::batch::stateBoundary(p.IsReadMode(), [] { g_vertex_manager->Flush(); });
  p.Do(bpmem);]=])
    enhanced_source(videocommon VideoCommon/XFStructs.cpp
        9ab90a3b85877903cda4ad1851cf6781ad7ca71142bac7ec7ebabdc4123c23f4 Batch.hpp
        "    XFMemWritten(xf_state_manager, xf_mem_transfer_size, xf_mem_base);"
        [=[    bool repeated = enhanced::batch::pending.count &&
                    enhanced::batch::textureMatrix(xf_mem_base, xf_mem_transfer_size);
    for (u32 i = 0; repeated && i < xf_mem_transfer_size; ++i)
      repeated = std::bit_cast<u32>(xfmem.posMatrices[xf_mem_base + i]) ==
                 Common::swap32(data + 4 * i);
    if (repeated)
    {
      xf_state_manager.InvalidateXFRange(xf_mem_base, xf_mem_base + xf_mem_transfer_size);
    }
    else
    {
      enhanced::batch::directWrite = xf_mem_base == 0 && xf_mem_transfer_size == 12;
      XFMemWritten(xf_state_manager, xf_mem_transfer_size, xf_mem_base);
      enhanced::batch::directWrite = false;
    }]=]
        [=[      g_vertex_manager->Flush();
      xf_state_manager.SetTexMatrixInfoChanged(address]=]
        [=[      if (!enhanced::batch::pending.count ||
          std::memcmp(reinterpret_cast<const u8*>(&xfmem) + address * 4, &value, 4) != 0)
        g_vertex_manager->Flush();
      xf_state_manager.SetTexMatrixInfoChanged(address]=])
    enhanced_source(videocommon VideoCommon/VertexLoaderManager.cpp
        62d7610217c69be95f02eab32685018baf728e21a9d4f549bbb9a63ee5379df3 EaglGX.hpp
        "void Clear()"
        [=[static NativeVertexFormat* batch_input;
static NativeVertexFormat* batch_format;
static bool batch_active;

void Clear()]=]
        "  s_native_vertex_map.clear();"
        [=[  enhanced::eagl::localCache().reset();
  enhanced::batch::pending.reset();
  enhanced::batch::refreshFormat = false;
  batch_active = false;
  batch_input = batch_format = nullptr;
  s_native_vertex_map.clear();]=]
        [=[    if (loader->m_native_vertex_format != s_current_vtx_fmt ||
        loader->m_native_components != g_current_components) [[unlikely]]]=]
        [=[    auto* format = loader->m_native_vertex_format;
    auto components = loader->m_native_components;
    const bool batch = enhanced::batch::eligible(loader->m_native_vtx_decl, components, primitive, count);
    if (batch)
    {
      if (format != batch_input)
      {
        auto decl = loader->m_native_vtx_decl;
        decl.posmtx = {ComponentFormat::UByte, 4, decl.stride, true, true};
        decl.stride += 4;
        batch_input = format;
        batch_format = GetOrCreateMatchingFormat(decl);
      }
      format = batch_format;
      components |= VB_HAS_POSMTXIDX;
    }
    if (format != s_current_vtx_fmt || components != g_current_components ||
        batch != batch_active || enhanced::batch::refreshFormat) [[unlikely]]]=]
        [=[      s_current_vtx_fmt = loader->m_native_vertex_format;
      g_current_components = loader->m_native_components;]=]
        [=[      enhanced::batch::refreshFormat = false;
      batch_active = batch;
      s_current_vtx_fmt = format;
      g_current_components = components;]=]
        "const int stride = loader->m_native_vtx_decl.stride;"
        "const int stride = loader->m_native_vtx_decl.stride + (batch ? 4 : 0);"
        "      const int num_loaded = loader->RunVertices(src, dst.GetPointer(), run);"
        [=[      u8* output = batch ? enhanced::batch::scratch.data() : dst.GetPointer();
      int num_loaded = run;
      if (strip)
      {
        std::memcpy(output, src, run * loader->m_native_vtx_decl.stride);
        position_cache = strip->positions;
        normal_cache = strip->normal;
        loader->m_numLoadedVertices += run;
      }
      else
      {
        num_loaded = loader->RunVertices(src, output, run);
      }
      if (batch)
        enhanced::batch::pending.append(dst.GetPointer(), num_loaded, stride - 4,
                                        pose ? pose : &xfmem.posMatrices[0]);]=]
        "      src += loader->m_vertex_size * max_vertices;"
        "      if (count)\n        src += loader->m_vertex_size * max_vertices;"
        "int RunVertices(int vtx_attr_group, OpcodeDecoder::Primitive primitive, int count, const u8* src)"
        [=[static int RunGeometry(int vtx_attr_group, OpcodeDecoder::Primitive primitive, int count,
                       const u8* src, const enhanced::eagl::Strip* strip, const float* pose)]=]
        "template int RunVertices<false>"
        [=[template <bool IsPreprocess>
int RunVertices(int vtx_attr_group, OpcodeDecoder::Primitive primitive, int count, const u8* src)
{
  return RunGeometry<IsPreprocess>(vtx_attr_group, primitive, count, src, nullptr, nullptr);
}

u32 SubmitEagl(u32 address, const u8* data, u32 size)
{
  const float* pose = nullptr;
  const auto* mesh = enhanced::eagl::lookup(address, data, size, pose);
  if (!mesh)
    return 0;

  // Retain the same buffer rollover points and strip boundaries as the FIFO.
  auto* vertices = mesh->data();
  for (unsigned i = 0; i < mesh->runs; ++i)
  {
    const auto& strip = mesh->strips[i];
    RunGeometry<false>(0, OpcodeDecoder::Primitive::GX_DRAW_TRIANGLE_STRIP, strip.count,
                       vertices, &strip, pose);
    vertices += strip.count * mesh->src.format.stride();
  }
  return mesh->cycles();
}

template int RunVertices<false>]=])
    enhanced_source(videocommon VideoCommon/OpcodeDecoding.cpp
        5f71e3972e598ad55711bcde70289b6ca29961cf2cadf41d6fb33972fb2dacdc Eagl.hpp
        "    VertexLoaderBase* loader = VertexLoaderManager::RefreshLoader<is_preprocess>(vat);"
        [=[    if constexpr (!is_preprocess)
    {
      if (enhanced::eagl::isolatedStream())
        return VertexLoaderBase::GetVertexSize(g_main_cp_state.vtx_desc, g_main_cp_state.vtx_attr[vat]);
    }
    VertexLoaderBase* loader = VertexLoaderManager::RefreshLoader<is_preprocess>(vat);]=]
        "    // load vertices"
        [=[    if constexpr (!is_preprocess)
    {
      if (auto* cache = enhanced::eagl::isolatedStream())
      {
        ++cache->stream.primitives;
        cache->stream.vertices += num_vertices;
        m_cycles += num_vertices * 4 * 3 + 6;
        return;
      }
    }
    // load vertices]=]
        [=[          Run(start_address, size, *this);
          INCSTAT]=]
        [=[          u32 native_cycles = 0;
          if (enhanced::eagl::mode() != enhanced::eagl::Mode::Off && !fifo.UseDeterministicGPUThread())
          {
            if (auto* cache = enhanced::eagl::isolatedStream())
            {
              auto& memory = system.GetMemory();
              native_cycles = cache->bypassList(address, start_address, size, GetVertexSize(0),
                                                {memory.GetRAM(), memory.GetRamSizeReal()});
            }
            else
            {
              native_cycles = VertexLoaderManager::SubmitEagl(address, start_address, size);
            }
          }
          if (native_cycles)
            m_cycles += native_cycles;
          else
            Run(start_address, size, *this);
          INCSTAT]=])
    # Keep the matrix and vertex copy loops optimized like the dispatch
    # overlays. No fast math or changes to translated game code.
    set_property(SOURCE
        "${CMAKE_BINARY_DIR}/enhanced_VertexManagerBase.cpp"
        "${CMAKE_BINARY_DIR}/enhanced_VertexLoaderManager.cpp"
        "${CMAKE_BINARY_DIR}/enhanced_XFStructs.cpp"
        TARGET_DIRECTORY videocommon APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
endfunction()
cmake_language(DEFER CALL enhanced_batch)
