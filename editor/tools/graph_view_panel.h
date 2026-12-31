#pragma once
#include <core/debug/cpu_profiler.h>
#include <core/debug/gpu_profiler.h>
#include <editor/layout/panel.h>
#include <IconsFontAwesome6.h>
#include <cstdint>
#include <vector>

namespace hh {

struct GraphViewPanel : Panel
{
    static constexpr uint32_t GPU_LANE = 0;
    static constexpr uint32_t MAIN_LANE = 1;
    static constexpr uint32_t SUBMISSION_LANE = 2;
    static constexpr uint32_t GPU_SECTION = 0;
    static constexpr uint32_t CPU_SECTION = 1;
    static constexpr uint32_t SECTION_COUNT = 2;
    static constexpr uint32_t LANE_COUNT = CpuProfiler::MAX_LANES + 1;
    static constexpr double MIN_RANGE_MS = 0.01;

    struct Span {
        const char* name = "";
        double begin = 0.0;
        double end = 0.0;
        uint32_t lane = 0;
        uint32_t row = 0;
        ImU32 color = 0;
        uint64_t frame = UINT64_MAX;
        CommandArgs args;
        uint64_t vertices = 0;
        uint64_t primitives = 0;
    };

    struct Section {
        double length = 0.0;
        double start = 0.0;
        double range = 0.0;

        double visible() const { return range > 0.0 ? range : length; }
    };

    std::vector<Span> spans;
    Section sections[SECTION_COUNT];
    uint32_t active_section = GPU_SECTION;
    uint64_t frame_number = 0;
//     bool gpu_aligned = true;
    uint32_t lane_rows[LANE_COUNT] = {};
    bool lane_collapsed[LANE_COUNT] = {};

    bool panning = false;
    bool paused = false;
    int32_t _drawn_frame = -10;
//     bool show_workers = false;

    bool visible() const { return ImGui::GetFrameCount() - _drawn_frame <= 1; }
    bool _lane_visible(uint32_t p_lane) const;
    static uint32_t _section(uint32_t p_lane) { return p_lane == GPU_LANE ? GPU_SECTION : CPU_SECTION; }
    float _lane_height(uint32_t p_lane) const;
    void _capture(EditorContext& ctx);
    void _capture_main(const CpuProfiler::Frame& p_frame);
    void _capture_submission(const CpuProfiler::Frame& p_frame);
    void _capture_graph(const GpuProfiler::FrameResults& p_results, double p_begin);
//     void _capture_gpu(EditorContext& ctx, const CpuProfiler::Frame& p_frame);
    Span* _span_add(const char* p_name, double p_begin, double p_end, uint32_t p_lane, uint32_t p_row, ImU32 p_color, uint64_t p_frame = UINT64_MAX);
    static void _copy_report(EditorContext& ctx);
    void _draw_toolbar(EditorContext& ctx);
    void _draw_frame_header(ImVec2 p_origin, float p_width);
    void _draw_lanes(ImVec2 p_origin, float p_width);
    void _handle_input(ImVec2 p_origin, float p_width);

    const char* name() const override { return "Profiler"; }
    const char* icon() const override { return ICON_FA_CHART_SIMPLE; }
    void draw_contents(EditorContext& ctx) override;
};

}
