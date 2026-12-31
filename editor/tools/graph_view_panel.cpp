#include <editor/tools/graph_view_panel.h>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <core/base/hash.h>
#include <core/base/strings.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <core/rendering/render_path/editor_render_path.h>
#include <core/rendering/renderer.h>
#include <imgui.h>
#include <vulkan/vk_enum_string_helper.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace hh {

static ImU32 _zone_color(const char* p_name)
{
    if (std::strcmp(p_name, "Graph Execute") == 0) return IM_COL32(46, 139, 98, 255);
    const uint64_t h = hash_fnv(p_name);
    return (ImU32)ImColor::HSV((float)(h % 360) / 360.0f, 0.60f + 0.10f * (float)((h >> 16) % 4), 0.70f + 0.08f * (float)((h >> 24) % 4));
}

static ImU32 _text_color(ImU32 p_fill)
{
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(p_fill);
    const float luminance = (c.x * 0.299f + c.y * 0.587f + c.z * 0.114f) * c.w;
    return luminance > 0.6f ? IM_COL32(20, 20, 20, 255) : IM_COL32_WHITE;
}

static void _args_summary(const CommandArgs& p_args, char* r_text, size_t p_size)
{
    r_text[0] = 0;
    const uint64_t threads = (uint64_t)p_args.groups[0] * p_args.groups[1] * p_args.groups[2] * p_args.local_size[0] * p_args.local_size[1] * p_args.local_size[2];
    switch (p_args.kind) {
        case CommandArgs::Kind::NONE: break;
        case CommandArgs::Kind::DRAW: std::snprintf(r_text, p_size, "%u verts x %u inst", p_args.count, p_args.instances); break;
        case CommandArgs::Kind::DRAW_INDEXED: std::snprintf(r_text, p_size, "%u indices x %u inst", p_args.count, p_args.instances); break;
        case CommandArgs::Kind::DRAW_INDIRECT: std::snprintf(r_text, p_size, p_args.gpu_count ? "indirect, max %u draws" : "indirect, %u draws", p_args.max_draws); break;
        case CommandArgs::Kind::DRAW_MESH_TASKS: std::snprintf(r_text, p_size, "%ux%ux%u groups", p_args.groups[0], p_args.groups[1], p_args.groups[2]); break;
        case CommandArgs::Kind::DISPATCH:
            if (p_args.local_size[0]) std::snprintf(r_text, p_size, "%ux%ux%u groups, %llu threads", p_args.groups[0], p_args.groups[1], p_args.groups[2], (unsigned long long)threads);
            else std::snprintf(r_text, p_size, "%ux%ux%u groups", p_args.groups[0], p_args.groups[1], p_args.groups[2]);
            break;
        case CommandArgs::Kind::DISPATCH_INDIRECT: std::snprintf(r_text, p_size, "indirect groups"); break;
        case CommandArgs::Kind::TRANSFER: std::snprintf(r_text, p_size, "%llu bytes", (unsigned long long)p_args.bytes); break;
    }
}

static void _args_rows(const CommandArgs& p_args)
{
    using enum CommandArgs::Kind;
    if (p_args.kind == NONE) return;
    ui_property_row("Type", "%s", p_args.type);
    if (p_args.kind == DRAW || p_args.kind == DRAW_INDEXED) {
        const bool indexed = p_args.kind == DRAW_INDEXED;
        ui_property_row(indexed ? "Indices" : "Vertices", "%u", p_args.count);
        ui_property_row("Instances", "%u", p_args.instances);
        ui_property_row(indexed ? "First Index" : "First Vertex", "%u", p_args.first);
        if (indexed) ui_property_row("Vertex Offset", "%d", p_args.base_vertex);
        ui_property_row("First Instance", "%u", p_args.first_instance);
    }
    if (p_args.kind == DRAW_INDIRECT) {
        ui_property_row(p_args.gpu_count ? "Max Draws" : "Draws", "%u", p_args.max_draws);
        ui_property_row("Instances", "set by GPU");
        ui_property_row("Stride", "%u bytes", p_args.stride);
    }
    if (p_args.kind == DISPATCH || p_args.kind == DRAW_MESH_TASKS) ui_property_row("Groups", "%u x %u x %u", p_args.groups[0], p_args.groups[1], p_args.groups[2]);
    if (p_args.kind == DISPATCH_INDIRECT) ui_property_row("Groups", "set by GPU");
    if (p_args.local_size[0]) ui_property_row("Threads Per Group", "%u x %u x %u", p_args.local_size[0], p_args.local_size[1], p_args.local_size[2]);
    if (p_args.kind == DISPATCH && p_args.local_size[0]) {
        const uint64_t groups = (uint64_t)p_args.groups[0] * p_args.groups[1] * p_args.groups[2];
        ui_property_row("Total Threads", "%llu", (unsigned long long)(groups * p_args.local_size[0] * p_args.local_size[1] * p_args.local_size[2]));
    }
    if (p_args.kind == TRANSFER) ui_property_row("Size", "%llu bytes", (unsigned long long)p_args.bytes);
    if (p_args.kind == DRAW_INDIRECT || p_args.kind == DISPATCH_INDIRECT || p_args.kind == TRANSFER) ui_property_row("Buffer Offset", "%llu", (unsigned long long)p_args.offset);
}

GraphViewPanel::Span* GraphViewPanel::_span_add(const char* p_name, double p_begin, double p_end, uint32_t p_lane, uint32_t p_row, ImU32 p_color, uint64_t p_frame)
{
    if (p_end <= 0.0 || p_begin >= sections[_section(p_lane)].length || p_end <= p_begin) return nullptr;
    spans.push_back({ p_name, p_begin, p_end, p_lane, p_row, p_color, p_frame });
    lane_rows[p_lane] = std::max(lane_rows[p_lane], p_row + 1);
    return &spans.back();
}

// static bool _is_submission(uint32_t p_lane)
// {
//     return p_lane != GraphViewPanel::GPU_LANE && std::strcmp(cpu_profiler().lane_name(p_lane - 1), "Submission") == 0;
// }

bool GraphViewPanel::_lane_visible(uint32_t p_lane) const
{
    return p_lane == GPU_LANE || p_lane == MAIN_LANE || p_lane == SUBMISSION_LANE;
//     if (lane_rows[p_lane] == 0) return false;
//     return show_workers || p_lane == cpu_profiler().main_lane + 1u || _is_submission(p_lane);
}

// void GraphViewPanel::_capture(EditorContext& ctx)
// {
//     const CpuProfiler& cpu = cpu_profiler();
//     const GpuProfiler& gpu = ctx.renderer->main_view.graph.gpu_profiler;

//     spans.clear();
//     frame_ms = 0.0;

//     const CpuProfiler::Frame* frame = cpu.last_complete_frame();
//     if (!frame) return;
//     if (gpu.result_frame != UINT64_MAX) {
//         const CpuProfiler::Frame* newest = nullptr;
//         for (const CpuProfiler::Frame& f : cpu.frames) {
//             if (f.end == 0 || f.end > gpu.result_end_ticks) continue;
//             if (!newest || f.begin > newest->begin) newest = &f;
//         }
//         if (newest) frame = newest;
//     }

//     frame_ms = (double)(frame->end - frame->begin) * cpu.ticks_to_ms;
//     frame_number = frame->number;

//     _capture_gpu(ctx, *frame);

//     const uint32_t main_lane = cpu.main_lane + 1u;
//     _span_add("Frame Time", 0.0, frame_ms, main_lane, 0, IM_COL32(235, 235, 235, 255));
//     for (const CpuProfiler::Zone& z : cpu.zones) {
//         const bool wait = (z.flags & CpuProfiler::FLAG_WAIT) != 0;
//         const bool is_main = z.lane == cpu.main_lane;
//         if (wait && std::strcmp(z.name, "Idle") == 0) continue;
//         const double begin = (double)(z.begin - frame->begin) * cpu.ticks_to_ms;
//         const double end = (double)(z.end - frame->begin) * cpu.ticks_to_ms;
//         if (end <= 0.0 || begin >= frame_ms) continue;
//         const ImU32 color = wait ? ui_style().color.viz_wait : z.category ? ui_category_color(z.category) : _zone_color(z.name);
//         if (Span* s = _span_add(z.name, begin, end, z.lane + 1u, z.depth + (is_main ? 1u : 0u), color)) s->args = z.args;
//     }
// }

// void GraphViewPanel::_capture_gpu(EditorContext& ctx, const CpuProfiler::Frame& p_frame)
// {
//     const GpuProfiler& gpu = ctx.renderer->main_view.graph.gpu_profiler;
//     const double tick_ms = cpu_profiler().ticks_to_ms;
//     auto to_ms = [&](int64_t p_ticks) { return (double)(p_ticks - p_frame.begin) * tick_ms; };

//     gpu_aligned = true;
//     for (const GpuProfiler::FrameResults& r : gpu.history) {
//         if (r.frame == UINT64_MAX || to_ms(r.end_ticks) <= 0.0 || to_ms(r.begin_ticks) >= frame_ms) continue;
//         gpu_aligned &= r.aligned;
//         _span_add("Graph Execute", to_ms(r.begin_ticks), to_ms(r.end_ticks), GPU_LANE, 0, _zone_color("Graph Execute"), r.frame);

//         const char* category = nullptr;
//         double category_begin = 0.0;
//         double category_end = 0.0;
//         auto flush = [&]() {
//             if (category) _span_add(category[0] ? category : "Uncategorized", category_begin, category_end, GPU_LANE, 1, ui_category_color(category));
//         };

//         for (const GpuProfiler::Timing& t : r.timings) {
//             const double begin = to_ms(t.begin_ticks);
//             const double end = to_ms(t.end_ticks);
//             if (t.kind == GpuProfiler::MarkKind::PASS || t.kind == GpuProfiler::MarkKind::BARRIER) {
//                 if (!category || std::strcmp(category, t.category) != 0) {
//                     flush();
//                     category = t.category;
//                     category_begin = begin;
//                 }
//                 category_end = end;
//                 const bool barrier = t.kind == GpuProfiler::MarkKind::BARRIER;
//                 _span_add(barrier ? "Barrier" : t.name, begin, end, GPU_LANE, 2, barrier ? ui_style().color.viz_barrier : ui_category_color(t.category));
//             } else if (t.parent < r.timings.size() && end > 0.0 && begin < frame_ms) {
//                 if (Span* s = _span_add(t.name[0] ? t.name : t.args.type, begin, end, GPU_LANE, 3, ui_category_color(r.timings[t.parent].category, 0.75f))) {
//                     s->args = t.args;
//                     s->vertices = t.vertices;
//                     s->primitives = t.primitives;
//                 }
//             }
//         }
//         flush();
//     }
// }

void GraphViewPanel::_capture(EditorContext& ctx)
{
    const Renderer& renderer = *ctx.renderer;
    const GpuProfiler& gpu = renderer.main_view.graph.gpu_profiler;
    CpuProfiler& cpu = cpu_profiler();

    spans.clear();
    for (Section& section : sections) section.length = 0.0;
    for (uint32_t& rows : lane_rows) rows = 0;
    const GpuProfiler::FrameResults* main = gpu.frame_results(gpu.result_frame);

    const CpuProfiler::Frame* frame = main ? cpu.frame(main->frame) : nullptr;
    if (!frame || frame->end == 0) frame = cpu.last_complete_frame();
    if (frame) {
        const double cpu_ms = (double)(frame->end - frame->begin) * cpu.ticks_to_ms;
        sections[CPU_SECTION].length = cpu_ms;
        _span_add("Frame Time", 0.0, cpu_ms, MAIN_LANE, 0, IM_COL32(235, 235, 235, 255));
        _span_add("Frame Time", 0.0, cpu_ms, SUBMISSION_LANE, 0, IM_COL32(235, 235, 235, 255));
        _capture_main(*frame);
        _capture_submission(*frame);
    }
    if (!main) return;

    double origin = 0.0;
    for (const RenderView* v : renderer.views) {
        const GpuProfiler::FrameResults* r = v->thumbnail ? nullptr : v->graph.gpu_profiler.frame_results(main->frame);
        if (r) origin = std::min(origin, gpu.gpu_delta_ms(main->gpu_begin, r->gpu_begin));
    }

    frame_number = main->frame;
    const double gpu_ms = (double)(main->end_ticks - main->begin_ticks) * cpu.ticks_to_ms - origin;
    sections[GPU_SECTION].length = gpu_ms;
    _span_add("GPU Frame Time", 0.0, gpu_ms, GPU_LANE, 0, IM_COL32(235, 235, 235, 255));

    for (const RenderView* v : renderer.views) {
        const GpuProfiler::FrameResults* r = v->graph.gpu_profiler.frame_results(main->frame);
        if (!r) continue;
        const double begin = gpu.gpu_delta_ms(main->gpu_begin, r->gpu_begin) - origin;
        if (v->thumbnail) _span_add("Thumbnail", begin, begin + (double)(r->end_ticks - r->begin_ticks) * cpu.ticks_to_ms, GPU_LANE, 1, ui_style().color.viz_wait);
        else _capture_graph(*r, begin);
    }
    _capture_graph(*main, -origin);
}

void GraphViewPanel::_capture_main(const CpuProfiler::Frame& p_frame)
{
    const CpuProfiler& cpu = cpu_profiler();
    auto in_frame = [&](const CpuProfiler::Zone& p_zone) { return p_zone.lane == cpu.main_lane && p_zone.end > p_frame.begin && p_zone.begin < p_frame.end; };

    std::vector<const CpuProfiler::Zone*> expanded;
    std::vector<const CpuProfiler::Zone*> single_layer;
    for (const CpuProfiler::Zone& z : cpu.zones) {
        if (!in_frame(z)) continue;
        for (const char* name : { "Wait GPU", "Simulate", "Poses", "Wait Image", "Frame Build", "Graph Build", "Graph Compile", "Graph Execute" }) if (std::strcmp(z.name, name) == 0) expanded.push_back(&z);
        if (z.depth == 0 && std::strcmp(z.name, "Editor") == 0) single_layer.push_back(&z);
    }
    auto shown = [&](const CpuProfiler::Zone& p_zone) {
        if (p_zone.depth == 0) return true;
        for (const CpuProfiler::Zone* e : expanded) if (p_zone.depth >= e->depth && p_zone.begin >= e->begin && p_zone.end <= e->end) return true;
        for (const CpuProfiler::Zone* e : single_layer) if (p_zone.depth == 1 && p_zone.begin >= e->begin && p_zone.end <= e->end) return true;
        return false;
    };

    for (const CpuProfiler::Zone& z : cpu.zones) {
        if (!in_frame(z) || !shown(z)) continue;
        const double begin = (double)(z.begin - p_frame.begin) * cpu.ticks_to_ms;
        const double end = (double)(z.end - p_frame.begin) * cpu.ticks_to_ms;
        const bool wait = (z.flags & CpuProfiler::FLAG_WAIT) != 0;
        const ImU32 color = wait ? ui_style().color.viz_wait : z.category ? ui_category_color(z.category) : _zone_color(z.name);
        if (Span* s = _span_add(z.name, begin, end, MAIN_LANE, z.depth + 1u, color)) s->args = z.args;
    }
}

void GraphViewPanel::_capture_submission(const CpuProfiler::Frame& p_frame)
{
    const CpuProfiler& cpu = cpu_profiler();
    for (const CpuProfiler::Zone& z : cpu.zones) {
        if (z.end <= p_frame.begin || z.begin >= p_frame.end || std::strcmp(cpu.lane_name(z.lane), "Submission") != 0) continue;
        const double begin = (double)(z.begin - p_frame.begin) * cpu.ticks_to_ms;
        const double end = (double)(z.end - p_frame.begin) * cpu.ticks_to_ms;
        const bool wait = (z.flags & CpuProfiler::FLAG_WAIT) != 0;
        _span_add(z.name, begin, end, SUBMISSION_LANE, z.depth + 1u, wait ? ui_style().color.viz_wait : _zone_color(z.name));
    }
}

void GraphViewPanel::_capture_graph(const GpuProfiler::FrameResults& p_results, double p_begin)
{
    CpuProfiler& cpu = cpu_profiler();
    auto to_ms = [&](int64_t p_ticks) { return p_begin + (double)(p_ticks - p_results.begin_ticks) * cpu.ticks_to_ms; };

    const char* category = nullptr;
    double category_begin = 0.0;
    double category_end = 0.0;
    auto flush = [&]() {
        if (category) _span_add(category[0] ? cpu.intern(category) : "Uncategorized", category_begin, category_end, GPU_LANE, 1, ui_category_color(category));
    };

    for (const GpuProfiler::Timing& t : p_results.timings) {
        const double begin = to_ms(t.begin_ticks);
        const double end = to_ms(t.end_ticks);
        if (t.kind == GpuProfiler::MarkKind::PASS || t.kind == GpuProfiler::MarkKind::BARRIER) {
            if (!category || std::strcmp(category, t.category) != 0) {
                flush();
                category = t.category;
                category_begin = begin;
            }
            category_end = end;
            const bool barrier = t.kind == GpuProfiler::MarkKind::BARRIER;
            _span_add(barrier ? "Barrier" : cpu.intern(t.name), begin, end, GPU_LANE, 2, barrier ? ui_style().color.viz_barrier : ui_category_color(t.category));
        } else if (t.parent < p_results.timings.size()) {
            if (Span* s = _span_add(t.name[0] ? cpu.intern(t.name) : t.args.type, begin, end, GPU_LANE, 3, ui_category_color(p_results.timings[t.parent].category, 0.75f))) {
                s->args = t.args;
                s->vertices = t.vertices;
                s->primitives = t.primitives;
            }
        }
    }
    flush();
}

static const char* _kind_name(GpuProfiler::MarkKind p_kind)
{
    switch (p_kind) {
        case GpuProfiler::MarkKind::PASS: return "PASS";
        case GpuProfiler::MarkKind::DRAW: return "DRAW";
        case GpuProfiler::MarkKind::BARRIER: return "SYNC";
        case GpuProfiler::MarkKind::DISPATCH: return "DISPATCH";
        case GpuProfiler::MarkKind::TRANSFER: return "TRANSFER";
    }
    return "?";
}

void GraphViewPanel::_copy_report(EditorContext& ctx)
{
    const Renderer& r = *ctx.renderer;
    const RenderView& v = r.main_view;
    const drivers::DeviceDriverVulkan& dd = *r.dd;
    const GpuProfiler& prof = v.graph.gpu_profiler;
    const std::vector<GpuProfiler::Timing>& results = prof.results;

    std::string out;
    out.reserve(16 * 1024);

    const VkPhysicalDeviceProperties& p = dd.physical_device_properties;
    str_appendf(out, "=== Hammerhead GPU Profile ===\n");
    str_appendf(out, "GPU: %s (vendor 0x%04x, %s)\n", p.deviceName, p.vendorID, string_VkPhysicalDeviceType(p.deviceType));
    str_appendf(out, "Vulkan: %u.%u.%u, driver 0x%08x\n", VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion), p.driverVersion);
    str_appendf(out, "Mesh shaders: %s, task shaders: %s\n", dd.capabilities.mesh.mesh_shader ? "yes" : "no", dd.capabilities.mesh.task_shader ? "yes" : "no");

    str_appendf(out, "\n--- Output ---\n");
    const drivers::DeviceDriverVulkan::Swapchain& sc = dd.swapchain;
    if (!sc.images.empty()) str_appendf(out, "Swapchain: %ux%u, %zu images, %s\n", sc.images[0].extent.width, sc.images[0].extent.height, sc.images.size(), string_VkFormat(sc.format));
    if (sc.surface) str_appendf(out, "Present mode: %s (vsync mode %d)\n", string_VkPresentModeKHR(sc.surface->present_mode), (int)sc.surface->vsync_mode);
    str_appendf(out, "Render resolution: %ux%u (%.2f MPix)\n", v.width, v.height, (double)v.width * v.height / 1e6);
    str_appendf(out, "Frames in flight: %u, frame #%llu\n", r.frame_count, (unsigned long long)r.frame_number);

    str_appendf(out, "\n--- Settings ---\n");
    str_appendf(out, "Draw stats: %s, breadcrumbs: %s, frozen: %s\n", prof.stats_active ? "on" : "off", v.graph.breadcrumbs ? "on" : "off", prof.frozen ? "yes" : "no");
    str_appendf(out, "LOD bias: %.2f\n", v.lod_bias);
    if (ctx.render_path) {
        const VisibilityFeature& geo = ctx.render_path->visibility;
        str_appendf(out, "Occlusion: HiZ ok %s, phase-1 history %s, contribution culling: %s (%.2f px)\n", geo.hiz_ok ? "yes" : "no", geo.hiz_use_prev ? "yes" : "no", geo.contribution_culling ? "on" : "off", geo.contribution_px);
        const uint32_t view = ctx.render_path->debug.view;
        str_appendf(out, "Debug view: %s\n", view < (uint32_t)DEBUG_VIEW_COUNT ? DEBUG_VIEWS[view].name : "?");
    }

    str_appendf(out, "\n--- Scene ---\n");
    str_appendf(out, "Instances: %u (static %u), meshlet ref capacity: %u\n", v.frame.instance_count, (uint32_t)v.static_instances.instances.size(), v.frame.meshlet_ref_capacity);
    str_appendf(out, "Meshes loaded: %zu, meshlet pool extent: %u\n", r.resources.geometry.mesh_guids.size() - r.resources.geometry.free_meshes.size(), r.resources.geometry.meshlet_extent);
    {
        const GeometryPool::StreamStats& st = r.resources.geometry.stream_stats;
        str_appendf(out, "Streaming: %.1f / %.1f MB, pages %u / %u, in flight %u, failed %u\n", (double)st.resident_bytes / (1024.0 * 1024.0), (double)st.budget_bytes / (1024.0 * 1024.0), st.resident_pages, st.streamed_pages, st.in_flight, st.failed_pages);
        str_appendf(out, "Streaming frame: requests %u, loads %u, evictions %u, uploaded %.1f KB\n", st.requests, st.loads, st.evictions, (double)st.uploaded_bytes / 1024.0);
    }
    if (ctx.render_path && v.frame.profiling) {
        const VisibilityFeature::CullStats& s = ctx.render_path->visibility.stats;
        str_appendf(out, "Cull: refs %u, phase1 visible %u, retest %u, phase2 visible %u, instances visible %u / occluded %u / recovered %u\n", s.refs, s.phase1_visible, s.retest, s.phase2_visible, s.instances_visible, s.instances_occluded, s.instances_recovered);
    } else {
        str_appendf(out, "Cull stats: off\n");
    }
    if (ctx.render_path && ctx.render_path->visibility.compact_raster_frame) {
        const VisibilityFeature& geo = ctx.render_path->visibility;
        str_appendf(out, "Compact raster: capacity %u tris (%.1f MB), demand %u tris, spilled meshlets %u, resizes %u\n", geo.compact_capacity, (double)geo.compact_capacity * 16.0 / (1024.0 * 1024.0), geo.compact_demand, geo.compact_spilled, geo.compact_resizes);
        str_appendf(out, "Raster bins (capacity/demand tris): opaque %u/%u, two-sided %u/%u, masked %u/%u, masked two-sided %u/%u\n", geo.compact_bin_capacity[0], geo.compact_bin_demand[0], geo.compact_bin_capacity[1], geo.compact_bin_demand[1], geo.compact_bin_capacity[2], geo.compact_bin_demand[2], geo.compact_bin_capacity[3], geo.compact_bin_demand[3]);
    }

    str_appendf(out, "\n--- CPU ---\n");
    const CpuProfiler& cpu = cpu_profiler();
    double cpu_frame_ms = 0.0;
    if (const CpuProfiler::Frame* f = cpu.last_complete_frame()) {
        cpu_frame_ms = (double)(f->end - f->begin) * cpu.ticks_to_ms;
        str_appendf(out, "Frame: %.3f ms (%.1f fps)\n", cpu_frame_ms, cpu_frame_ms > 0.0 ? 1000.0 / cpu_frame_ms : 0.0);
        std::vector<const CpuProfiler::Zone*> zones;
        for (const CpuProfiler::Zone& z : cpu.zones) {
            if (z.lane != cpu.main_lane || z.depth > 2 || z.begin < f->begin || z.end > f->end) continue;
            zones.push_back(&z);
        }
        std::sort(zones.begin(), zones.end(), [](const CpuProfiler::Zone* a, const CpuProfiler::Zone* b) { return a->begin != b->begin ? a->begin < b->begin : a->depth < b->depth; });
        for (const CpuProfiler::Zone* z : zones) {
            char name[48];
            std::snprintf(name, sizeof(name), "%*s%s", (int)(z->depth * 2), "", z->name);
            str_appendf(out, "  %-30s %8.3f ms%s\n", name, (double)(z->end - z->begin) * cpu.ticks_to_ms, (z->flags & CpuProfiler::FLAG_WAIT) ? "  (wait)" : "");
        }
    } else {
        str_appendf(out, "No complete CPU frame recorded.\n");
    }

    str_appendf(out, "\n--- GPU ---\n");
    if (results.empty()) {
        str_appendf(out, "No GPU timing.\n");
    } else {
        double pass_ms = 0.0, sync_ms = 0.0, gap_ms = 0.0;
        uint32_t pass_count = 0, sync_count = 0;
        std::vector<uint32_t> top;
        for (uint32_t i = 0; i < (uint32_t)results.size(); i++) {
            const GpuProfiler::Timing& t = results[i];
            if (t.parent != GpuProfiler::INVALID) continue;
            gap_ms += t.gap_ms;
            if (t.kind == GpuProfiler::MarkKind::BARRIER) { sync_ms += t.gpu_ms; sync_count++; }
            else { pass_ms += t.gpu_ms; pass_count++; top.push_back(i); }
        }
        str_appendf(out, "Total: %.3f ms, draws: %u%s\n", prof.total_ms, prof.total_draws, prof.truncated ? " (TRUNCATED)" : "");
        str_appendf(out, "Passes: %u = %.3f ms, sync: %u = %.3f ms, idle gaps: %.3f ms\n", pass_count, pass_ms, sync_count, sync_ms, gap_ms);
        if (cpu_frame_ms > 0.0) str_appendf(out, "Graph GPU time vs CPU frame: %.3f / %.3f ms (%.0f%% of the frame is outside measured GPU work)\n", prof.total_ms, cpu_frame_ms, std::max(0.0, 100.0 * (1.0 - prof.total_ms / cpu_frame_ms)));

        std::sort(top.begin(), top.end(), [&](uint32_t a, uint32_t b) { return results[a].gpu_ms > results[b].gpu_ms; });
        str_appendf(out, "\nTop passes:\n");
        for (uint32_t i = 0; i < (uint32_t)std::min<size_t>(top.size(), 10); i++) {
            const GpuProfiler::Timing& t = results[top[i]];
            str_appendf(out, "  %-28s %8.3f ms  %5.1f%%\n", t.name, t.gpu_ms, prof.total_ms > 0.0 ? 100.0 * t.gpu_ms / prof.total_ms : 0.0);
        }

        str_appendf(out, "\nTimeline (ms, gap before):\n");
        str_appendf(out, "%-9s %-36s %-12s %9s %8s %6s %11s %11s %11s %7s\n", "kind", "name", "category", "gpu", "gap", "draws", "verts", "prims", "samples", "inst");
        for (uint32_t i = 0; i < (uint32_t)results.size(); i++) {
            const GpuProfiler::Timing& t = results[i];
            uint32_t depth = 0;
            for (uint32_t pi = t.parent; pi != GpuProfiler::INVALID && pi < results.size() && depth < 8; pi = results[pi].parent) depth++;
            char name[64];
            std::snprintf(name, sizeof(name), "%*s%s", (int)(depth * 2), "", t.name);
            str_appendf(out, "%-9s %-36s %-12s %9.3f %8.3f %6u %11llu %11llu %11llu %7u\n", _kind_name(t.kind), name, t.kind == GpuProfiler::MarkKind::PASS || t.kind == GpuProfiler::MarkKind::BARRIER ? t.category : t.type, t.gpu_ms, t.gap_ms, t.draw_count, (unsigned long long)t.vertices, (unsigned long long)t.primitives, (unsigned long long)t.samples, t.instances);
        }
    }

    ImGui::SetClipboardText(out.c_str());
}

void GraphViewPanel::_draw_toolbar(EditorContext& ctx)
{
    if (ImGui::Button(paused ? ICON_FA_PLAY "  Resume" : ICON_FA_PAUSE "  Pause")) paused = !paused;
    ImGui::SameLine();
    if (ImGui::Button(ICON_FA_COPY "  Copy Report")) _copy_report(ctx);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy passes, timings, counts, resolution and settings to the clipboard.");
    ImGui::SameLine();
//     ImGui::Checkbox("Workers", &show_workers);
//     ImGui::SameLine();
    ImGui::TextDisabled(ICON_FA_CIRCLE_QUESTION);
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ui_title("Controls");
        ui_property_row("Zoom", "%s", "Mouse Scroll");
        ui_property_row("Pan", "%s", "Mouse Drag");
        ui_property_row("Whole Frame", "%s", "Double Click");
        ui_property_row("Scroll Lanes", "%s", "CTRL + Mouse Scroll");
        ui_property_row("Collapse Lane", "%s", "Click Lane Name");
        ImGui::EndTooltip();
    }
}

float GraphViewPanel::_lane_height(uint32_t p_lane) const
{
    if (!_lane_visible(p_lane)) return 0.0f;
    const UiStyle& ui = ui_style();
    return ui.profiler.lane_header_height + ui.profiler.lane_gap + (lane_collapsed[p_lane] ? 0.0f : (float)lane_rows[p_lane] * ui.profiler.zone_height);
}

void GraphViewPanel::_handle_input(ImVec2 p_origin, float p_width)
{
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsItemHovered();
    if (!panning) active_section = io.MousePos.y < p_origin.y + _lane_height(GPU_LANE) ? GPU_SECTION : CPU_SECTION;
    Section& view = sections[active_section];

    if (hovered && io.MouseWheel != 0.0f) {
        if (io.KeyCtrl) {
            ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseWheel * ui_style().profiler.zone_height * 3.0f);
        } else {
            const double fraction = (double)(io.MousePos.x - p_origin.x) / (double)p_width;
            const double cursor = view.start + fraction * view.visible();
            view.range = std::clamp(view.visible() * std::pow(0.85, (double)io.MouseWheel), MIN_RANGE_MS, std::max(view.length, MIN_RANGE_MS));
            view.start = cursor - fraction * view.range;
        }
    }
    if (hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) panning = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) panning = false;
    if (panning && io.MouseDelta.x != 0.0f && view.range > 0.0) view.start -= (double)io.MouseDelta.x * view.range / (double)p_width;
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) view.range = 0.0;

    for (Section& section : sections) {
        if (section.range >= section.length) section.range = 0.0;
        section.start = section.range > 0.0 ? std::clamp(section.start, 0.0, section.length - section.range) : 0.0;
    }
}

void GraphViewPanel::_draw_frame_header(ImVec2 p_origin, float p_width)
{
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float row_h = ui.profiler.zone_height;
    const Section& view = sections[GPU_SECTION];
    if (view.length <= 0.0) return;
    const double range = view.visible();
    dl->PushClipRect(p_origin, ImVec2(p_origin.x + p_width, p_origin.y + row_h), true);

    auto bracket = [&](double p_begin, double p_end, float p_y, const char* p_text, ImU32 p_color) {
        const float x0 = std::max(p_origin.x + (float)((p_begin - view.start) / range * p_width), p_origin.x);
        const float x1 = std::min(p_origin.x + (float)((p_end - view.start) / range * p_width), p_origin.x + p_width - 1.0f);
        if (x1 <= x0) return;
        const float y = p_y + row_h * 0.5f;
        const float tick = row_h * 0.25f;
        const ImVec2 size = ImGui::CalcTextSize(p_text);
        const float text_x = (x0 + x1 - size.x) * 0.5f;
        dl->AddLine(ImVec2(x0, y - tick), ImVec2(x0, y + tick), p_color);
        dl->AddLine(ImVec2(x1, y - tick), ImVec2(x1, y + tick), p_color);
        if (size.x + ui.profiler.label_pad * 4.0f > x1 - x0) {
            dl->AddLine(ImVec2(x0, y), ImVec2(x1, y), p_color);
            return;
        }
        dl->AddLine(ImVec2(x0, y), ImVec2(text_x - ui.profiler.label_pad, y), p_color);
        dl->AddLine(ImVec2(text_x + size.x + ui.profiler.label_pad, y), ImVec2(x1, y), p_color);
        dl->AddText(ImVec2(text_x, y - size.y * 0.5f), p_color, p_text);
    };

    char text[96];
    std::snprintf(text, sizeof(text), "GPU Frame %llu (%.2f ms)", (unsigned long long)frame_number, view.length);
    bracket(0.0, view.length, p_origin.y, text, IM_COL32_WHITE);
//     for (const Span& s : spans) {
//         if (s.frame == UINT64_MAX) continue;
//         std::snprintf(text, sizeof(text), "GPU %llu (%.2f ms)", (unsigned long long)s.frame, s.end - s.begin);
//         bracket(s.begin, s.end, p_origin.y + row_h, text, ImGui::GetColorU32(ImGuiCol_TextDisabled));
//     }
    dl->PopClipRect();
}

void GraphViewPanel::_draw_lanes(ImVec2 p_origin, float p_width)
{
    const UiStyle& ui = ui_style();
//     const CpuProfiler& cpu = cpu_profiler();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool hovered = ImGui::IsItemHovered();
    const float row_h = ui.profiler.zone_height;
    const float header_h = ui.profiler.lane_header_height;
    const float pad = ui.profiler.label_pad;
    const float right = p_origin.x + p_width;

    float lane_y[LANE_COUNT] = {};
    bool lane_drawn[LANE_COUNT] = {};
    float y = p_origin.y;
    auto lane_header = [&](uint32_t p_lane) {
        if (!_lane_visible(p_lane)) return;
        char label[96];
        if (p_lane == GPU_LANE) std::snprintf(label, sizeof(label), "DIRECT   Vulkan context 0");
        else std::snprintf(label, sizeof(label), "%s", p_lane == MAIN_LANE ? "Main Thread" : "Submission Thread");
//         if (p_lane != GPU_LANE) std::snprintf(label, sizeof(label), "%s", cpu.lane_name(p_lane - 1));
        const bool over = hovered && mouse.y >= y && mouse.y < y + header_h && mouse.x < p_origin.x + header_h + ImGui::CalcTextSize(label).x + pad;
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) lane_collapsed[p_lane] = !lane_collapsed[p_lane];
        const ImU32 color = over ? IM_COL32_WHITE : ui.color.viz_label;
        ui_chevron(dl, ImVec2(p_origin.x + header_h * 0.5f, y + header_h * 0.5f), header_h * 0.5f, lane_collapsed[p_lane] ? ImGuiDir_Right : ImGuiDir_Down, color, ui.stroke.hairline);
        dl->AddText(ImVec2(p_origin.x + header_h, y + (header_h - ImGui::GetTextLineHeight()) * 0.5f), color, label);
        lane_y[p_lane] = y + header_h;
        lane_drawn[p_lane] = true;
        y += header_h + (lane_collapsed[p_lane] ? 0.0f : (float)lane_rows[p_lane] * row_h) + ui.profiler.lane_gap;
        dl->AddLine(ImVec2(p_origin.x, y - ui.profiler.lane_gap * 0.5f), ImVec2(right, y - ui.profiler.lane_gap * 0.5f), ui.color.line);
    };

//     const uint32_t main_lane = cpu.main_lane + 1u;
    lane_header(GPU_LANE);
    const float cpu_y = y;
    lane_header(MAIN_LANE);
    lane_header(SUBMISSION_LANE);
//     lane_header(main_lane);
//     for (uint32_t i = 1; i < LANE_COUNT; i++) if (_is_submission(i)) lane_header(i);
//     for (uint32_t i = 1; i < LANE_COUNT; i++) if (i != main_lane && !_is_submission(i)) lane_header(i);

    const Span* hit = nullptr;
    for (const Span& s : spans) {
        if (lane_collapsed[s.lane] || !lane_drawn[s.lane]) continue;
        const Section& view = sections[_section(s.lane)];
        const double range = view.visible();
        const float x0 = std::max(p_origin.x + (float)((s.begin - view.start) / range * p_width), p_origin.x);
        float x1 = std::min(p_origin.x + (float)((s.end - view.start) / range * p_width), right);
        if (x0 >= right || x1 <= p_origin.x) continue;
        x1 = std::max(x1, x0 + 1.0f);
        const ImVec2 a(x0, lane_y[s.lane] + (float)s.row * row_h);
        const ImVec2 b(x1, a.y + row_h - 1.0f);
        if (!ImGui::IsRectVisible(a, b)) continue;
        const bool over = hovered && mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
        if (over) hit = &s;

        dl->AddRectFilled(a, b, s.color);
        const float w = b.x - a.x;
        if (w > 4.0f) dl->AddLine(ImVec2(b.x - 0.5f, a.y), ImVec2(b.x - 0.5f, b.y), IM_COL32(0, 0, 0, 110));
        if (over) dl->AddRect(a, b, IM_COL32_WHITE);
        if (w < ui.profiler.label_min_width) continue;

        const ImU32 text_color = _text_color(s.color);
        const ImVec2 name_size = ImGui::CalcTextSize(s.name);
        const float text_y = a.y + (b.y - a.y - name_size.y) * 0.5f;
        dl->PushClipRect(a, b, true);
        dl->AddText(ImVec2(a.x + pad * 0.5f, text_y), text_color, s.name);
        char time[32];
        std::snprintf(time, sizeof(time), "%.3fms", s.end - s.begin);
        const float time_w = ImGui::CalcTextSize(time).x;
        const bool time_fits = w > name_size.x + time_w + pad * 2.0f;
        if (time_fits) dl->AddText(ImVec2(b.x - time_w - pad * 0.5f, text_y), text_color, time);
        if (time_fits && s.args.kind != CommandArgs::Kind::NONE) {
            char summary[96];
            _args_summary(s.args, summary, sizeof(summary));
            if (w > name_size.x + time_w + ImGui::CalcTextSize(summary).x + pad * 4.0f) dl->AddText(ImVec2(a.x + name_size.x + pad * 1.5f, text_y), text_color, summary);
        }
        dl->PopClipRect();
    }

    if (hovered) dl->AddLine(ImVec2(mouse.x, active_section == GPU_SECTION ? p_origin.y : cpu_y), ImVec2(mouse.x, active_section == GPU_SECTION ? cpu_y : y), ui.color.viz_cursor);
    if (hit && !panning) {
        ImGui::BeginTooltip();
        ui_title("%s", hit->name);
        ui_property_row("Time", "%.3f ms", hit->end - hit->begin);
        ui_property_row("Start", "%.3f ms", hit->begin);
        _args_rows(hit->args);
        if (hit->vertices) ui_property_row("GPU Vertices", "%llu", (unsigned long long)hit->vertices);
        if (hit->primitives) ui_property_row("GPU Primitives", "%llu", (unsigned long long)hit->primitives);
        if (hit->frame != UINT64_MAX) ui_property_row("GPU Frame", "%llu", (unsigned long long)hit->frame);
        ImGui::EndTooltip();
    }
}

void GraphViewPanel::draw_contents(EditorContext& ctx)
{
    const UiStyle& ui = ui_style();
    _drawn_frame = ImGui::GetFrameCount();
    _draw_toolbar(ctx);
    if (!paused) _capture(ctx);
    if (sections[CPU_SECTION].length <= 0.0) {
        ImGui::TextDisabled("No complete frame yet.");
        return;
    }

    const ImVec2 header = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(1.0f, ui.profiler.zone_height));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui.color.chrome);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool visible = ImGui::BeginChild("##frame_lanes", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float width = std::max(avail.x, 1.0f);
    if (visible) {
        float height = 0.0f;
        for (uint32_t i = 0; i < LANE_COUNT; i++) height += _lane_height(i);
        ImGui::InvisibleButton("##frame_canvas", ImVec2(width, std::max({ avail.y, height, 1.0f })), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
        _handle_input(origin, width);
        _draw_lanes(origin, width);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    _draw_frame_header(header, width);
}

}
