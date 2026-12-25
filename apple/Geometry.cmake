# SPDX-License-Identifier: GPL-3.0-or-later
# Decode into the existing CPU scratch space so lookup never reads a
# write-combined Metal upload ring. Preserve the ordinary 16-bit batch limit.
function(enhanced_geometry)
    enhanced_source(videometal VideoBackends/Metal/MTLVertexManager.mm
        828e0275fe8a99711bf5f25c0b2b577aca7d4cf00161976d679d2fc7f4799cc9 GeometryMetal.hpp
        "Metal::VertexManager::~VertexManager() = default;"
        "Metal::VertexManager::~VertexManager() { enhanced::geometry::cache.reset(); }"
        "  const u32 max_vertex_size = 65535 * vertex_stride;"
        [=[  const u32 max_vertex_size = 65535 * vertex_stride;
  if ((m_current_primitive_type == PrimitiveType::Triangles ||
       m_current_primitive_type == PrimitiveType::TriangleStrip) &&
      enhanced::geometry::stage(vertex_stride))
  {
    VertexManagerBase::ResetBuffer(vertex_stride);
    m_end_buffer_pointer = m_base_buffer_pointer + max_vertex_size;
    return;
  }]=]
        "  const u32 vsize = num_vertices * vertex_stride + m_vertex_offset;"
        [=[  if (m_base_buffer_pointer == m_cpu_vertex_buffer.data() && enhanced::play::session)
  {
    const auto mesh = enhanced::geometry::cache.submit(*g_state_tracker, g_device,
        *enhanced::play::session, {m_base_buffer_pointer, size_t(num_vertices) * vertex_stride},
        vertex_stride, {m_cpu_index_buffer.data(), num_indices},
        m_current_primitive_type == PrimitiveType::TriangleStrip);
    ADDSTAT(g_stats.this_frame.bytes_vertex_streamed, mesh.vertices.uploaded);
    ADDSTAT(g_stats.this_frame.bytes_index_streamed, mesh.indices.uploaded);
    *out_base_vertex = mesh.vertices.base;
    *out_base_index = mesh.indices.base;
    return;
  }
  const u32 vsize = num_vertices * vertex_stride + m_vertex_offset;]=])
    set_property(SOURCE "${CMAKE_BINARY_DIR}/enhanced_MTLVertexManager.mm"
        TARGET_DIRECTORY videometal APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
endfunction()
cmake_language(DEFER CALL enhanced_geometry)
