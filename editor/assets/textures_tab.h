#pragma once
#include <core/assets/guid.h>
#include <editor/application/editor_context.h>
#include <editor/assets/texture_viewer.h>
#include <imgui.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hh {

struct Texture;
struct Material;

struct TexturesTab
{
    static constexpr float PREVIEW_HEIGHT_EMS = 18.0f;
    static constexpr uint32_t LIST_ROWS = 8;
    static constexpr float USE_NAME_SHARE = 0.45f;
    static constexpr float MIN_ZOOM = 1.0f / 64.0f;
    static constexpr float MAX_ZOOM = 64.0f;
    static constexpr float ZOOM_STEP = 1.2f;
    static constexpr float CHECKER_SIZE = 12.0f;
    static constexpr int32_t ALL_MIPS = -1;

    struct View {
        VkImageView view = VK_NULL_HANDLE;
        int32_t mip = ALL_MIPS;
        uint8_t mask = 0;
    };

    struct Row {
        Guid guid;
        std::string use;
    };

    Guid guid;
    std::filesystem::path path;
    std::string source;
    uint64_t disk_size = 0;
    bool normal_view = false;

    uint8_t channels = TextureViewer::CHANNEL_ALL;
    int32_t mip = ALL_MIPS;
    float zoom = 1.0f;
    ImVec2 pan = ImVec2(0.0f, 0.0f);
    bool _fit_pending = true;
    ImVec2 _fit_size = ImVec2(0.0f, 0.0f);
    VkImage _image = VK_NULL_HANDLE;
    std::vector<View> _views;

    uint64_t _context_key = 0;
    Guid _listed;
    char _search[128] = {};
    bool _keep_open = false;
    bool _sections_opened = false;

    void open(EditorContext& ctx, Guid p_guid, const std::filesystem::path& p_path);
    void _select(EditorContext& ctx, Guid p_guid, const std::filesystem::path& p_path);
    void refresh(EditorContext& ctx);
    void release(EditorContext& ctx);
    void tick(EditorContext& ctx);
    void draw(EditorContext& ctx);

    static void _add(std::vector<Row>& r_rows, Guid p_guid, const char* p_use);
    static void _add_material(std::vector<Row>& r_rows, const Material& p_material);
    std::vector<Row> _rows(EditorContext& ctx, uint64_t& r_key) const;
    void _draw_list(EditorContext& ctx, const std::vector<Row>& p_rows);
    void _draw_row(EditorContext& ctx, const Row& p_row, bool p_striped, float p_width, float p_row_h);
    void _draw_preview(EditorContext& ctx);
    void _draw_channels(ImVec2 p_min, float p_size, uint8_t p_available);
    void _draw_canvas(EditorContext& ctx, const Texture& p_texture, ImVec2 p_min, ImVec2 p_max);
    void _draw_mips(const Texture& p_texture);
    void _draw_info(EditorContext& ctx);

    const Texture* _texture(EditorContext& ctx) const;
    VkImageView _view(EditorContext& ctx, const Texture& p_texture);
    void _release_views(EditorContext& ctx);
};

}
