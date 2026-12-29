#include <editor/assets/builtin_shapes.h>
#include <core/base/cpu_profiler.h>
#include <editor/application/editor_application.h>
#include <editor/viewport/viewport_windows.h>
#include <core/settings/settings_apply.h>
#include <core/rendering/features/editor/debug_view_list.h>
#include <core/io/embedded_resource.h>
#include <core/io/file_io.h>
#include <core/base/hash.h>
#include <core/io/path.h>
#include <core/version.h>
#include <editor/assets/content_cooker.h>
#include <editor/assets/import/icon_cooker.h>
#include <editor/documents/human/human_document.h>
#include <editor/documents/material/material_document.h>
#include <editor/tools/settings/editor_settings_tool.h>
#include <editor/tools/settings/project_settings_tool.h>
#include <editor/documents/mesh/mesh_document.h>
#include <editor/tools/version_control/version_control_tool.h>
#include <editor/documents/asset_document.h>
#include <core/scene/template.h>
#include <algorithm>
#include <utility>
#include <vector>
#include <editor/ui/ui_style.h>
#include <editor/ui/ui_widgets.h>
#include <drivers/windows/dialogs_win32.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <IconsFontAwesome6.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <windows.h>

namespace hh {

static constexpr float SCENE_CAMERA_MIN_DISTANCE = 0.05f;
static constexpr float SCENE_CAMERA_MAX_DISTANCE = 20000.0f;
static constexpr float SCENE_CAMERA_DISTANCE = 5.0f;

Error EditorApplication::on_window_created()
{
    win32.window_set_custom_titlebar(main_window, true);
    win32.window_set_title(main_window, "Hammerhead Editor");
    return win32.window_set_icon(main_window, EmbeddedResource::load_icon(L"APP_ICON"));
}

Error EditorApplication::on_init()
{
    using enum Error;
    Error err;

    renderer.resources.textures.on_view_retired = [this](VkImageView p_view) { imgui.texture_cache.retire(p_view, renderer.frame_number, renderer.frame_count); };

    ui_style().build();
    ui_style().apply_to_imgui();
    viewport_view().stats = debug;

    err = resources.initialize(dd);
    ERR_FAIL_COND_V(err != OK, err);

    ImGuiIO& io = ImGui::GetIO();
    {
        static const ImWchar fa_ranges[] = { ICON_MIN_FA, ICON_MAX_FA, 0 };
        EmbeddedResource::Blob inter = EmbeddedResource::load(L"FONTS_INTER_REGULAR_TTF");
        ImFontConfig inter_cfg;
        inter_cfg.FontDataOwnedByAtlas = false;
        inter_cfg.OversampleH = 2;
        inter_cfg.GlyphExcludeRanges = fa_ranges;
        io.Fonts->AddFontFromMemoryTTF((void*)inter.data, (int)inter.size, ui_style().font.size, &inter_cfg);

        EmbeddedResource::Blob fa = EmbeddedResource::load(L"FONTS_FA_SOLID_900_OTF");
        ImFontConfig fa_cfg;
        fa_cfg.MergeMode = true;
        fa_cfg.PixelSnapH = true;
        fa_cfg.GlyphOffset.y = ui_style().font.icon_offset_y;
        fa_cfg.FontDataOwnedByAtlas = false;
        io.Fonts->AddFontFromMemoryTTF((void*)fa.data, (int)fa.size, ui_style().font.icon_size, &fa_cfg, fa_ranges);

        wchar_t windows[MAX_PATH] = {};
        GetWindowsDirectoryW(windows, MAX_PATH);
        std::error_code ec;
        const std::filesystem::path mono = std::filesystem::path(windows) / "Fonts" / "consola.ttf";
        ImFontConfig mono_cfg;
        mono_cfg.PixelSnapH = true;
        if (std::filesystem::exists(mono, ec)) ui_style().font.mono = io.Fonts->AddFontFromFileTTF(mono.string().c_str(), ui_style().font.size, &mono_cfg);
        io.Fonts->Build();
    }

    err = project_manager.initialize();
    ERR_FAIL_COND_V(err != OK, err);
    git.log_callback = [](const std::string& p_line) { log_write("[Git] %s", p_line.c_str()); };
    workspace.initialize();
    err = play.initialize();
    ERR_FAIL_COND_V(err != OK, err);
    err = run.initialize();
    ERR_FAIL_COND_V(err != OK, err);
    err = texture_viewer.initialize(dd);
    ERR_FAIL_COND_V(err != OK, err);
    err = thumbnails.initialize(dd);
    ERR_FAIL_COND_V(err != OK, err);

    _ctx.win32 = &win32;
    _ctx.main_window = &main_window;
    _ctx.imgui = &imgui;
    _ctx.git = &git;
    _ctx.renderer = &renderer;
    renderer.main_view.render_scale = EDITOR_RENDER_SCALE;
    _ctx.project = &project;
    _ctx.scene = &scene;
    _ctx.main_scene = &scene;
    template_library().resolve = [this](Guid p_guid) {
        const AssetRegistry::Entry* e = assets.find(p_guid);
        return e && e->type == AssetType::TEMPLATE ? e->path : std::filesystem::path{};
    };
    _ctx.project_manager = &project_manager;
    _ctx.scene_document = &workspace.scene;
    _ctx.documents = &documents;
    _ctx.selection = &selection;
    _ctx.main_selection = &selection;
    editor_camera.min_distance = SCENE_CAMERA_MIN_DISTANCE;
    editor_camera.max_distance = SCENE_CAMERA_MAX_DISTANCE;
    editor_camera.distance = SCENE_CAMERA_DISTANCE;
    editor_camera.fly = true;
    _ctx.editor_camera = &editor_camera;
    _ctx.frame_stats = &frame_stats;
    _ctx.settings = &settings;
    _ctx.profiling = &profiling;
    _ctx.resources = &resources;
    _ctx.imports = &imports;
    _ctx.assets = &assets;
    _ctx.humans = &humans;
    _ctx.texture_viewer = &texture_viewer;
    _ctx.import_dialog = &import_dialog;
    _ctx.references_dialog = &references_dialog;
    _ctx.reload_asset_documents = [this](const std::vector<std::filesystem::path>& p_paths) {
        ResourceViewerPanel& viewer = workspace.resource_viewer;
        if (viewer.document && std::find(p_paths.begin(), p_paths.end(), viewer.path) != p_paths.end()) viewer.reload(_context());
        workspace.material_editor.refresh(_context());
    };
    _ctx.view_asset = [this](AssetType p_type, Guid p_guid, const std::filesystem::path& p_path) { return workspace.view_asset(_context(), p_type, p_guid, p_path); };
    _ctx.thumbnails = &thumbnails;
    _ctx.resource_viewer = &workspace.resource_viewer;
    _ctx.material_editor = &workspace.material_editor;
    _ctx.particle_scripts = &workspace.particle_scripts;
    _ctx.textures = &workspace.textures;
    _ctx.open_editor_tab = [this] { workspace.editor_tab.open(); };
    _ctx.open_project_callback = [this](const std::filesystem::path& p_root) { open_project(p_root); };
    _ctx.close_project_callback = [this] { close_project(); };
    _ctx.save_all_callback = [this] { save_all(); };
    _ctx.reload_project_callback = [this](std::function<void()> p_op) { reload_project(std::move(p_op)); };
    _ctx.play = &play;
    play.physics_system.renderer = &renderer;
    play.physics_system.project = &project;
    play.camera_system.renderer = &renderer;
    play.locomotion_system.renderer = &renderer;
    play.locomotion_system.project = &project;
    play.look_at_system.renderer = &renderer;
    play.locomotion_system.locate = [this](Guid p_guid) {
        const AssetRegistry::Entry* entry = assets.find(p_guid);
        return entry ? entry->path : std::filesystem::path();
    };
    _ctx.pie_is_playing = [this] { return play.active(); };
    _ctx.pie_toggle_play = [this] {
        if (play.active()) {
            play.stop();
            return;
        }
        _play_start();
        play.simulating = play.active();
    };
    _ctx.pie_is_paused = [this] { return play.editing(); };
    _ctx.pie_toggle_pause = [this] {
        if (play.game()) editor_camera.place(play.session.camera);
        play.toggle();
        _keep_editor_view();
    };
    _ctx.pie_step = [this] { play.step(); };
    _ctx.pie_is_scaled = [this] { return play.scaled; };
    _ctx.pie_toggle_scaled = [this] {
        const bool back_to_pause = play.scaled && play.scaled_from_pause;
        play.set_scaled(!play.scaled);
        if (back_to_pause && play.editing()) editor_camera.place(play.session.camera);
        _keep_editor_view();
    };
    _ctx.run_is_running = [this](const std::filesystem::path& p_root) { return run.is_running_for(p_root); };
    _ctx.run_toggle = [this](const std::filesystem::path& p_root) {
        if (run.is_running_for(p_root)) { run.stop(); return; }
        ContentCooker::cook_root(p_root);
        run.relaunch(p_root);
    };

    git.ignore_lines = { std::string("/") + Project::DIR_EDITOR + "/" };
    git.lfs_patterns = { std::string(Project::DIR_CONTENT) + "/**/*.bin" };
    _project_state_default = _project_state_write();
    _load_state();
    _apply_theme();

    if (!reopen_root.empty() && !load_cancelled) {
        const std::filesystem::path root = std::move(reopen_root);
        reopen_root.clear();
        open_project(root);
    }
    if (!project.loaded()) _create_previews();
    dd.pipeline_cache_save();
    return OK;
}

void EditorApplication::_apply_theme()
{
    settings.theme.apply();
    if (win32.window_set_titlebar_color(main_window, (COLORREF)Theme::to_colorref(ImGui::GetStyle().Colors[ImGuiCol_MenuBarBg])) != Error::OK) log_write("Editor: custom titlebar color unsupported (needs Windows 11).");
}

void EditorApplication::on_shutdown()
{
    EditorContext& ctx = _context();
    if (load_cancelled) _clear_loading_marker();
    else _save_project_state();
    documents.clear(ctx);
    workspace.shutdown(ctx);
    texture_viewer.shutdown();
    thumbnails.shutdown(ctx);

    play.shutdown();
    run.shutdown();
    git.shutdown();
    resources.shutdown();

    if (!load_cancelled) {
        _save_state();
        project_manager.save_recents();
    }
    project_manager.shutdown();
}

void EditorApplication::_play_start()
{
    if (!workspace.scene.has_world() || workspace.scene.active_template()) return;
    play.start(scene, workspace.scene.guid, editor_camera.camera);
}

void EditorApplication::on_simulate(float p_dt)
{
    if (!play.active()) return;
    if (!project.loaded() || !workspace.scene.has_world() || workspace.scene.guid != play.scene_guid || workspace.scene.active_template()) {
        play.stop();
        return;
    }
    Viewport& viewport = workspace.scene.viewport;
    if (workspace.scene_hidden()) {
        if (viewport.game_captured) {
            viewport.game_captured = false;
            viewport.cursor_lock.end();
        }
        viewport.game_look = ImVec2(0.0f, 0.0f);
        play.session.input.clear();
        play.simulated_dt = 0.0f;
        return;
    }
    play.session.input.read(viewport.game_captured, vec2(viewport.game_look.x, viewport.game_look.y), p_dt);
    if (play.simulating) play.session.camera = editor_camera.camera;
    viewport.game_look = ImVec2(0.0f, 0.0f);
    play.update(p_dt);
}

VsyncMode EditorApplication::vsync_mode() const
{
    if (!project.loaded()) return VsyncMode::ON;
    return settings_get(editor_game_settings(), &UserSettings::vsync) ? VsyncMode::ON : VsyncMode::OFF;
}

void EditorApplication::_apply_game_settings()
{
    RenderView& view = renderer.main_view;
    settings_apply_view(editor_game_settings(), view);
    if (!play.game()) view.motion_blur = 0.0f;
    const ViewportView* asset_view = workspace.viewed_asset() ? workspace.resource_viewer.view() : nullptr;
    const ViewportView& shown = asset_view ? *asset_view : viewport_view();
    settings_apply_dev(DEBUG_VIEWS[std::clamp(shown.debug_view, 0, DEBUG_VIEW_COUNT - 1)].dev, view);
}

void EditorApplication::_prepare_main_view()
{
    RenderView& view = renderer.main_view;
    EditorContext& ctx = _context();
    const bool asset = project.loaded() && workspace.viewed_asset() != nullptr;
    const bool switched = asset != _asset_in_view;
    _asset_in_view = asset;
    view.near_field_only = asset;
    view.particles.clear();
    view.particle_sim = {};
    if (switched) {
        std::swap(view.exposure, _parked_exposure.exposure);
        std::swap(view.light_reference, _parked_exposure.light_reference);
        std::swap(view.night, _parked_exposure.night);
    }
    if (asset) {
        workspace.resource_viewer.prepare_view(ctx);
        return;
    }
    view.studio = false;
    if (!switched) return;

    const ViewportView& shown = viewport_view();
    const uint32_t debug_view = (uint32_t)std::clamp(shown.debug_view, 0, DEBUG_VIEW_COUNT - 1);
    settings_apply_dev(DEBUG_VIEWS[debug_view].dev, view);
    if (EditorRenderPath* path = ctx.render_path) {
        path->grid.show_grid = false;
        path->grid.show_axes = false;
        path->outline.enabled = false;
        path->outline.slot_filter = OutlineFeature::ALL_SLOTS;
        path->debug.view = debug_view;
        path->visibility.wireframe = shown.wireframe;
        path->visibility.freeze = shown.culling_paused;
        path->visibility.collect_stats = shown.stats;
    }
}

void EditorApplication::_save_focused()
{
    EditorContext& ctx = _context();
    workspace.save(ctx);
}

void EditorApplication::on_update(float p_dt)
{
    CpuProfiler& cpu = cpu_profiler();
    run.poll();
    cpu.zone_begin("Top Bar");
    _draw_top_bar();
    _update_window_title();
    cpu.zone_end();

    profiling.enabled = workspace.graph_view.visible();
    cpu.enabled = profiling.enabled;

    EditorContext& ctx = _context();
    if (project.loaded()) {
        if (loading_marker && !pending_render_path) _clear_loading_marker();
        cpu.zone_begin("Assets");
        _tick_imports();
        assets.tick();
        load_times.step("Humans");
        humans.tick(ctx);
        if (splash.active && !load_cancelled && !humans.states.empty()) HumanDocument::load_base(ctx);
        load_times.step("First frames");
        cpu.zone_end();
        selection.prune(scene);

        cpu.zone_begin("Documents");
        documents.update(ctx);
        workspace.tick(ctx);
        workspace.scene.bind(ctx);
        cpu.zone_end();
        if (!play.active() && ctx.scene) ctx.scene->wind_scroll.advance(ctx.scene->environment, p_dt);
        cpu.zone_begin("Panels");
        workspace.draw(ctx);
        cpu.zone_end();
        settings_detect_support(dd);
        _apply_game_settings();
        texture_viewer.collect(ctx.renderer->frame_number, ctx.renderer->frame_count);
        cpu.zone_begin("Dialogs");
        import_dialog.draw(ctx);
        references_dialog.draw(ctx);
        cpu.zone_end();
        cpu.zone_begin("Thumbnails");
        thumbnails.update(ctx);
        cpu.zone_end();
        if (!workspace.scene_hidden() && ImGui::Shortcut(ImGuiKey_F8, ImGuiInputFlags_RouteGlobal)) _toggle_possess();
        if (!workspace.scene_hidden() && play.game() && ImGui::Shortcut(ImGuiKey_Escape, ImGuiInputFlags_RouteGlobal)) _toggle_possess();
        if (!workspace.scene.viewport.game_captured && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal)) _save_focused();

        const uint64_t signature = _documents_hash();
        if (signature != _documents_signature) {
            _documents_signature = signature;
            settings.dirty = true;
        }
    } else if (!reopen_root.empty() && !pending_render_path) {
        const std::filesystem::path root = std::move(reopen_root);
        reopen_root.clear();
        open_project(root);
    } else {
        project_manager.on_update(ctx);
    }

    if (settings.dirty && !ImGui::IsAnyItemActive()) {
        _save_state();
        _save_project_state();
        settings.dirty = false;
    }
    win32.window_set_grab_cursor(main_window, ui_grab_cursor_take());
}

void EditorApplication::on_background_tick()
{
    run.poll();
    if (!project.loaded()) return;

    imports.tick();
    std::vector<std::string> finished;
    for (size_t i = imports_notified; i < imports.completed.size(); i++) {
        if (imports.completed[i].notify) finished.push_back(imports.completed[i].dst.stem().string());
    }
    imports_notified = imports.completed.size();
    if (finished.empty()) return;
    const std::string message = finished.size() == 1 ? finished.front() + " finished importing." : std::to_string(finished.size()) + " assets finished importing.";
    win32.notify(main_window, "Import complete", message);
    win32.window_flash(main_window);
}

void EditorApplication::_tick_imports()
{
    imports.tick();
    if (!imports.completed.empty()) assets.request_rebuild();
    for (const auto& c : imports.completed) {
        if (c.dst.extension() == ".mesh") {
            std::error_code mat_ec;
            for (auto it = std::filesystem::directory_iterator(c.dst.parent_path(), mat_ec); !mat_ec && it != std::filesystem::directory_iterator(); it.increment(mat_ec)) {
                if (it->path().extension() == ".material") renderer.resources.materials.load(it->path());
            }
            renderer.resources.mesh_slots.load(c.dst);
        }
        if (c.keep_loaded) continue;
        AssetHeader ah{};
        if (!read_asset_header(c.content_bin, ah)) continue;
        switch (ah.type) {
            case AssetType::TEXTURE:
                renderer.resources.textures.unload(c.guid);
                renderer.resources.textures.load(c.guid, c.content_bin);
                if (c.guid == project.settings.window_icon) IconCooker::cook_icon(project);
                break;
            case AssetType::MESH:
                renderer.resources.geometry.unload(c.guid);
                renderer.resources.geometry.load(c.guid, c.content_bin);
                renderer.resources.skeletons.load_mesh(c.guid, c.content_bin);
                break;
            case AssetType::TERRAIN:
                renderer.resources.terrain.reload(c.guid, c.content_bin);
                if (scene.guid == c.guid) scene.terrain.revision++;
                break;
            default:
                break;
        }
    }
    ResourceViewerPanel& viewer = workspace.resource_viewer;
    const bool viewer_hit = viewer.document && std::any_of(imports.completed.begin(), imports.completed.end(), [&](const AssetImportTracker::Completed& c) { return c.dst == viewer.path || c.guid == viewer.guid; });
    if (!imports.completed.empty()) {
        workspace.material_editor.refresh(_context());
        workspace.textures.refresh(_context());
    }
    imports.completed.clear();
    imports_notified = 0;
    if (viewer_hit) viewer.reload(_context());
}

static void _migrate_extensions(const std::filesystem::path& p_root)
{
    static constexpr std::pair<const char*, const char*> RENAMES[] = {
        { ".lscene", ".scene" },
        { ".lmesh", ".mesh" },
        { ".ltexture", ".texture" },
        { ".lmaterial", ".material" },
        { ".lanim", ".anim" },
        { ".ltemplate", ".template" },
        { ".llocomotion", ".locomotion" },
    };
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> moves;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(p_root / Project::DIR_DATA, std::filesystem::directory_options::skip_permission_denied, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string ext = it->path().extension().string();
        for (const auto& [from, to] : RENAMES) {
            if (ext == from) moves.emplace_back(it->path(), std::filesystem::path(it->path()).replace_extension(to));
        }
    }
    uint32_t renamed = 0;
    for (const auto& [from, to] : moves) {
        std::error_code mec;
        if (std::filesystem::exists(to, mec)) {
            log_write("Project: kept '%s', '%s' already exists.", from.string().c_str(), to.filename().string().c_str());
            continue;
        }
        std::filesystem::rename(from, to, mec);
        if (mec) log_write("Project: couldn't rename '%s' (%s).", from.string().c_str(), mec.message().c_str());
        else renamed++;
    }
    if (renamed) log_write("Project: renamed %u files to the new extensions.", renamed);
}

void EditorApplication::_create_previews()
{
    EditorContext& ctx = _context();
    thumbnails._ensure_view(ctx);
    workspace.material_editor.preview._ensure(ctx);
}

Error EditorApplication::open_project(const std::filesystem::path& p_root)
{
    using enum Error;

    _migrate_extensions(p_root);
    _write_loading_marker(p_root);
    Error err = project_load(p_root);
    if (err != OK) {
        project_unload();
        _clear_loading_marker();
    }
    ERR_FAIL_COND_V(err != OK, err);
    builtin_shapes_prepare(project, renderer);
    session_project = project.root;

    AssetImportTracker::clear_staging(project);
    assets.open(project.assets_dir);
    humans.reset();
    selection.clear();
    project_manager.add_recent(project.root, project.name);
    if (!run.is_running_for(p_root)) {
        run.pending_root.clear();
        run.stop();
    }
    EditorContext& ctx = _context();
    documents.clear(ctx);
    workspace.reset(ctx);
    _create_previews();
    _load_project_state();
    _restore_documents();
    _documents_signature = _documents_hash();
    git.initialize(project.root);


    if (project.settings.window_icon.valid() && IconCooker::stale(project.content_path(project.settings.window_icon), project.icon_path())) {
        IconCooker::cook_icon(project);
    }

    return OK;
}

bool EditorApplication::_confirm_cancel_imports(const wchar_t* p_action)
{
    const uint32_t count = imports.active_count();
    if (count > 0) {
        const std::wstring heading = count == 1 ? L"1 item is still importing" : std::to_wstring(count) + L" items are still importing";
        const std::wstring body = std::wstring(p_action) + L" will cancel every import in progress.";
        if (!drivers::Win32Dialogs::ask(L"Hammerhead Editor", heading.c_str(), body.c_str(), L"Cancel Imports", L"Keep Importing")) return false;
        imports.cancel_all();
    }
    imports.wait_all();
    imports.completed.clear();
    imports_notified = 0;
    return true;
}

void EditorApplication::on_load_cancelled()
{
    humans.stop = true;
}

bool EditorApplication::on_close_requested()
{
    EditorContext& ctx = _context();
    return workspace.scene.confirm_discard_all(ctx) && documents.confirm_discard_all(ctx) && workspace.confirm_discard_viewer(ctx) && _confirm_cancel_imports(L"Closing the editor");
}

bool EditorApplication::close_project()
{
    EditorContext& ctx = _context();
    if (!workspace.scene.confirm_discard_all(ctx) || !documents.confirm_discard_all(ctx) || !workspace.confirm_discard_viewer(ctx) || !_confirm_cancel_imports(L"Closing the project")) return false;
    session_project.clear();
    play.stop();
    pending_transition = [this]{
        EditorContext& ctx = _context();
        _save_project_state();
        _save_state();
        import_dialog.clear();
        documents.clear(ctx);
        workspace.reset(ctx);
        thumbnails.close(ctx);
        assets.close();
        humans.reset();
        selection.clear();
        template_library().clear();
        project_unload();
    };
    render_path_request(new EditorRenderPath());
    return true;
}

void EditorApplication::save_all()
{
    EditorContext& ctx = _context();
    workspace.scene.save_all(ctx);
    for (auto& w : documents.documents) {
        if (w->dirty() && !w->locked(ctx)) w->save(ctx);
    }
    workspace.resource_viewer.save_all(ctx);
    workspace.material_editor.save_all(ctx);
}

void EditorApplication::reload_project(std::function<void()> p_while_closed)
{
    if (!project.loaded() || !reopen_root.empty()) return;
    if (!close_project()) return;
    reopen_root = project.root;
    std::function<void()> close = std::move(pending_transition);
    pending_transition = [close = std::move(close), op = std::move(p_while_closed)] {
        close();
        if (op) op();
    };
}

static const char* _document_kind_name(DocumentKind p_kind)
{
    switch (p_kind) {
        case DocumentKind::EDITOR_SETTINGS: return "editor_settings";
        case DocumentKind::PROJECT_SETTINGS: return "project_settings";
        case DocumentKind::MATERIAL: return "material";
        case DocumentKind::MESH: return "mesh";
        case DocumentKind::ANIMATION: return "animation";
        case DocumentKind::VERSION_CONTROL: return "version_control";
        case DocumentKind::GPU_PROFILER: return "gpu_profiler";
        case DocumentKind::MEMORY: return "memory";
        case DocumentKind::PARTICLE: return "particle";
        case DocumentKind::HUMAN: return "human";
    }
    return "mesh";
}

static bool _document_kind_from_string(const std::string& p_name, DocumentKind& r_kind)
{
    static constexpr DocumentKind ALL[] = { DocumentKind::EDITOR_SETTINGS, DocumentKind::PROJECT_SETTINGS, DocumentKind::MATERIAL, DocumentKind::MESH, DocumentKind::ANIMATION, DocumentKind::VERSION_CONTROL, DocumentKind::GPU_PROFILER, DocumentKind::MEMORY, DocumentKind::PARTICLE, DocumentKind::HUMAN };
    for (DocumentKind k : ALL) {
        if (p_name != _document_kind_name(k)) continue;
        r_kind = k;
        return true;
    }
    return false;
}

uint64_t EditorApplication::_documents_hash() const
{
    uint64_t h = HASH_FNV_OFFSET;
    for (const auto& w : documents.documents) {
        h = hash_fnv_step(h, (uint64_t)w->kind);
        h = hash_fnv_step(h, w->guid.value);
    }
    h = hash_fnv_step(h, workspace.scene.guid.value);
    const Workspace::OpenTabs tabs = workspace.open_tabs();
    for (const Guid guid : tabs.open) h = hash_fnv_step(h, guid.value);
    h = hash_fnv_step(h, tabs.active.value);
    h = hash_fnv_step(h, (uint64_t)(uintptr_t)workspace.workbench.current);
    h = hash_fnv_step(h, workspace.layout.hash());
    return h;
}

void EditorApplication::_restore_documents()
{
    if (_saved_scene.valid()) workspace.scene.open(_saved_scene);
}

void EditorApplication::_queue_last_project(const std::filesystem::path& p_last)
{
    if (p_last.empty() || !settings.reopen_last_project) return;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) {
        log_write("Editor: Shift held, not reopening '%s'.", p_last.string().c_str());
        return;
    }
    std::error_code ec;
    if (std::filesystem::exists(Paths::roaming_data() / FILE_LOADING_MARKER, ec)) {
        log_write("Editor: '%s' didn't finish opening last time, showing the project manager.", p_last.string().c_str());
        std::filesystem::remove(Paths::roaming_data() / FILE_LOADING_MARKER, ec);
        return;
    }
    if (!std::filesystem::exists(p_last / Project::FILE_NAME, ec)) {
        log_write("Editor: last project '%s' is gone, showing the project manager.", p_last.string().c_str());
        return;
    }
    reopen_root = p_last;
}

void EditorApplication::_write_loading_marker(const std::filesystem::path& p_root)
{
    const std::string root = p_root.generic_string();
    loading_marker = write_file_atomic(Paths::roaming_data() / FILE_LOADING_MARKER, root.data(), root.size());
}

void EditorApplication::_clear_loading_marker()
{
    std::error_code ec;
    std::filesystem::remove(Paths::roaming_data() / FILE_LOADING_MARKER, ec);
    loading_marker = false;
}

void EditorApplication::_load_state()
{
    std::ifstream in(Paths::roaming_data() / FILE_EDITOR_STATE, std::ios::binary);
    if (!in) return;

    toml::table parsed;
    try {
        parsed = toml::parse(in);
    } catch (const toml::parse_error&) {
        return;
    }
    const toml::table& tbl = parsed;

    settings.fps_cap = (int)tbl.at_path("display.fps_cap").value_or((int64_t)settings.fps_cap);


    settings.reopen_last_project = tbl.at_path("session.reopen_last_project").value_or(settings.reopen_last_project);
    _queue_last_project(std::filesystem::path(tbl.at_path("session.last_project").value_or(std::string{})));
}

void EditorApplication::_save_state()
{
    toml::table display;
    display.insert_or_assign("fps_cap", (int64_t)settings.fps_cap);

    toml::table session;
    session.insert_or_assign("reopen_last_project", settings.reopen_last_project);
    session.insert_or_assign("last_project", session_project.generic_string());

    toml::table root;
    root.insert_or_assign("session", std::move(session));
    root.insert_or_assign("display", std::move(display));

    std::ofstream out(Paths::roaming_data() / FILE_EDITOR_STATE, std::ios::binary);
    if (!out) return;
    out << root << '\n';
}

void EditorApplication::_load_project_state()
{
    toml::table parsed;
    bool found = false;
    std::ifstream in(project.editor_dir / FILE_PROJECT_STATE, std::ios::binary);
    if (in) {
        try {
            parsed = toml::parse(in);
            found = true;
        } catch (const toml::parse_error& e) {
            log_write("Editor: ignoring unreadable '%s' (%s)", (project.editor_dir / FILE_PROJECT_STATE).string().c_str(), std::string(e.description()).c_str());
        }
    }
    _project_state_read(_project_state_default);
    if (found) _project_state_read(parsed);
}

void EditorApplication::_save_project_state()
{
    if (!project.loaded()) return;
    std::error_code ec;
    std::filesystem::create_directories(project.editor_dir, ec);
    if (ec) {
        log_write("Editor: failed to create '%s' (%s)", project.editor_dir.string().c_str(), ec.message().c_str());
        return;
    }
    std::ostringstream ss;
    ss << _project_state_write() << '\n';
    const std::string text = ss.str();
    if (!write_file_atomic(project.editor_dir / FILE_PROJECT_STATE, text.data(), text.size())) {
        log_write("Editor: failed to write '%s'", (project.editor_dir / FILE_PROJECT_STATE).string().c_str());
    }
}

toml::table EditorApplication::_project_state_write()
{
    toml::array open;
    for (const auto& w : documents.documents) {
        toml::table tt;
        tt.insert_or_assign("kind", std::string(_document_kind_name(w->kind)));
        tt.insert_or_assign("guid", w->guid.to_string());
        open.push_back(std::move(tt));
    }

    toml::table root;
    root.insert_or_assign("layout", workspace.layout.save());
    root.insert_or_assign("scene", (workspace.scene._has_pending ? workspace.scene._pending : workspace.scene.guid).to_string());
    const Workspace::OpenTabs tabs = workspace.open_tabs();
    toml::array assets_open;
    for (const Guid guid : tabs.open) assets_open.push_back(guid.to_string());
    root.insert_or_assign("asset_tabs", std::move(assets_open));
    if (tabs.active.valid()) root.insert_or_assign("active_tab", tabs.active.to_string());
    if (workspace.workbench.current) root.insert_or_assign("workbench_tab", std::string(workspace.workbench.current->name()));
    root.insert_or_assign("documents", std::move(open));
    return root;
}

void EditorApplication::_project_state_read(const toml::table& p_tbl)
{
    if (const toml::table* layout = p_tbl["layout"].as_table()) workspace.layout.load(*layout);

    _saved_scene = Guid::from_string(p_tbl["scene"].value_or(std::string{}));
    Workspace::OpenTabs tabs;
    if (const toml::array* list = p_tbl["asset_tabs"].as_array()) {
        for (const toml::node& n : *list) {
            const Guid guid = Guid::from_string(n.value_or(std::string{}));
            if (guid.valid()) tabs.open.push_back(guid);
        }
    }
    tabs.active = Guid::from_string(p_tbl["active_tab"].value_or(std::string{}));
    workspace.restore_tabs(std::move(tabs));
    const std::string workbench_tab = p_tbl["workbench_tab"].value_or(std::string{});
    workspace.workbench.current = nullptr;
    for (const StackPanel::View& v : workspace.workbench.views) if (workbench_tab == v.panel->name()) workspace.workbench.current = v.panel;
    if (!_saved_scene.valid()) {
        if (const toml::array* list = p_tbl.at_path("tabs.open").as_array()) {
            for (const toml::node& n : *list) {
                const toml::table* t = n.as_table();
                if (t && (*t)["kind"].value_or(std::string{}) == "scene") _saved_scene = Guid::from_string((*t)["guid"].value_or(std::string{}));
            }
        }
    }

    _saved_documents.clear();
    if (const toml::array* list = p_tbl["documents"].as_array()) {
        for (const toml::node& n : *list) {
            const toml::table* t = n.as_table();
            if (!t) continue;
            DocumentKind kind;
            if (!_document_kind_from_string((*t)["kind"].value_or(std::string{}), kind)) continue;
            _saved_documents.push_back({ kind, Guid::from_string((*t)["guid"].value_or(std::string{})) });
        }
    }
}

/******************/
/**** TITLEBAR ****/
/******************/

struct TopbarMenus
{
    float x = 0.0f;
    float y = 0.0f;
    float h = 0.0f;
    ImGuiID open = 0;
};

static TopbarMenus g_topbar;

static bool _topbar_menu(const char* p_label)
{
    const UiStyle& ui = ui_style();
    const ImVec2 ts = ImGui::CalcTextSize(p_label);
    const ImVec2 a(g_topbar.x, g_topbar.y);
    const ImVec2 b(a.x + ts.x + ui.titlebar.menu_padding.x * 2.0f, a.y + g_topbar.h);
    g_topbar.x = b.x;

    ImGui::SetCursorScreenPos(a);
    const ImGuiID id = ImGui::GetID(p_label);
    const bool open_now = ImGui::IsPopupOpen(id, ImGuiPopupFlags_None);
    const bool pressed = ImGui::InvisibleButton(p_label, ImVec2(b.x - a.x, b.y - a.y), ImGuiButtonFlags_PressedOnClick);
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);
    if (pressed && !open_now) ImGui::OpenPopupEx(id);
    else if (hovered && !open_now && g_topbar.open != 0 && g_topbar.open != id && ImGui::IsPopupOpen(g_topbar.open, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(id);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (open_now || hovered) dl->AddRectFilled(a, b, ui.color.topbar_hover, ui.radius.md);
    ui_text_centered(dl, a, b, open_now || hovered ? ui.color.text : ui.color.text_dim, p_label);

    ImGui::SetNextWindowPos(ImVec2(a.x, b.y), ImGuiCond_Always);
    ui_menu_push_style();
    const bool open = ImGui::BeginPopupEx(id, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!open) {
        ui_menu_pop_style();
        return false;
    }
    g_topbar.open = id;
    return true;
}

static void _topbar_menu_end()
{
    ImGui::EndPopup();
    ui_menu_pop_style();
}

void EditorApplication::_update_window_title()
{
    std::string title = "Hammerhead Editor";
    if (project.loaded()) {
        const std::string doc = workspace.document_name();
        title = project.name + " - " + (doc.empty() ? std::string("Untitled") : doc) + (workspace.dirty() ? "*" : "") + " - Hammerhead Editor";
    }
    if (title == _window_title) return;
    _window_title = title;
    win32.window_set_title(main_window, _window_title.c_str());
}

void EditorApplication::_draw_top_bar()
{
    const UiStyle& ui = ui_style();
    const float H = ui.titlebar.height;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui.color.topbar);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
    const bool open = ImGui::BeginViewportSideBar("##TopBar", ImGui::GetMainViewport(), ImGuiDir_Up, H, flags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    if (open) {
        const ImVec2 origin = ImGui::GetWindowPos();
        const float width = ImGui::GetWindowWidth();
        const float caption_x = origin.x + width - ui.titlebar.caption_width * 3.0f;
        win32.window_titlebar_reset(main_window, (int)H);
        const auto block = [&](float p_x0, float p_x1) { win32.window_titlebar_add_rect(main_window, (long)(p_x0 - origin.x), 0, (long)(p_x1 - origin.x), (long)H); };
        _top_bar_logo(origin, H);
        if (project.loaded()) {
            g_topbar.x = origin.x + H;
            g_topbar.y = origin.y;
            g_topbar.h = H;
            _top_bar_menus();
            block(origin.x + H, g_topbar.x);
            EditorContext& ctx = _context();
            const float tabs_x = g_topbar.x + ui.space.xxxl;
            const float tabs_end = workspace.draw_tabs(ctx, ImVec2(tabs_x, origin.y), ImVec2(caption_x - ui.space.xxxl, origin.y + H));
            block(tabs_x, tabs_end);
        }
        _top_bar_caption_buttons(origin, width, H);
    }
    ImGui::End();
}

void EditorApplication::_top_bar_caption_buttons(ImVec2 p_origin, float p_width, float p_height)
{
    const UiStyle& ui = ui_style();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float btn_w = ui.titlebar.caption_width;
    const float x0 = p_origin.x + p_width - btn_w * 3.0f;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto rect = [&](float p_x) { return RECT{ (long)(p_x - p_origin.x), 0, (long)(p_x + btn_w - p_origin.x), (long)p_height }; };
    const auto button = [&](float p_x, int p_glyph) {
        const ImVec2 a(p_x, p_origin.y);
        const ImVec2 b(p_x + btn_w, p_origin.y + p_height);
        const bool hovered = mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
        if (hovered) dl->AddRectFilled(a, b, p_glyph == 3 ? ui.color.danger_strong : ui.color.topbar_hover);
        const ImVec2 c(ImFloor((a.x + b.x) * 0.5f), ImFloor((a.y + b.y) * 0.5f));
        const ImU32 col = hovered ? ui.color.text_hi : ui.color.text;
        const float s = ui.titlebar.caption_glyph;
        const float o = ui.titlebar.caption_glyph_offset;
        const float w = ui.titlebar.caption_stroke;
        switch (p_glyph) {
            case 0: dl->AddLine(ImVec2(c.x - s, c.y), ImVec2(c.x + s, c.y), col, w); break;
            case 1: dl->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), col, 0.0f, w); break;
            case 2:
                dl->AddRect(ImVec2(c.x - s + o, c.y - s - o), ImVec2(c.x + s + o, c.y + s - o), col, 0.0f, w);
                dl->AddRectFilled(ImVec2(c.x - s - o, c.y - s + o), ImVec2(c.x + s - o, c.y + s + o), hovered ? ui.color.topbar_hover : ui.color.topbar);
                dl->AddRect(ImVec2(c.x - s - o, c.y - s + o), ImVec2(c.x + s - o, c.y + s + o), col, 0.0f, w);
                break;
            default:
                dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), col, w);
                dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x + s, c.y - s), col, w);
                break;
        }
    };
    button(x0, 0);
    button(x0 + btn_w, win32.window_is_maximized(main_window) ? 2 : 1);
    button(x0 + btn_w * 2.0f, 3);
    win32.window_titlebar_set_controls(main_window, rect(x0), rect(x0 + btn_w), rect(x0 + btn_w * 2.0f));
}

void EditorApplication::_top_bar_logo(ImVec2 p_origin, float p_height)
{
    const UiStyle& ui = ui_style();
    const float side = ImFloor(p_height - ui.titlebar.logo_margin * 2.0f);
    const ImVec2 mn(ImFloor(p_origin.x + (p_height - side) * 0.5f), ImFloor(p_origin.y + (p_height - side) * 0.5f));
    VkDescriptorSet logo_set = imgui.texture_cache.get(resources.icon_image.image_view);
    if (logo_set) ImGui::GetWindowDrawList()->AddImage(logo_set, mn, ImVec2(mn.x + side, mn.y + side));
}

void EditorApplication::_top_bar_menus()
{
    if (_topbar_menu("File")) {
        if (ImGui::MenuItem("Save", "Ctrl+S")) _save_focused();
        if (ImGui::MenuItem("Save All", nullptr, false, workspace.scene.any_dirty() || documents.any_dirty() || workspace.resource_viewer.any_dirty() || workspace.material_editor.any_dirty())) save_all();
        ImGui::Separator();
        if (ImGui::MenuItem("Close Project")) close_project();
        if (ImGui::MenuItem("Quit", "Alt+F4")) win32.window_request_close(main_window);
        _topbar_menu_end();
    }

    if (_topbar_menu("Edit")) {
        if (ImGui::MenuItem("Open Editor Data Folder")) Paths::reveal_in_explorer(Paths::roaming_data());
        _topbar_menu_end();
    }

    if (_topbar_menu("View")) {
        if (ImGui::MenuItem("Reset Layout")) {
            workspace.reset_layout();
            settings.dirty = true;
        }
        if (ImGui::MenuItem("Take Screenshot")) screenshot_request();
#ifndef NDEBUG
        if (ImGui::MenuItem("Render Eye Presets", nullptr, false, project.loaded())) thumbnails.render_eye_presets();
#endif
        _topbar_menu_end();
    }

}

EditorContext& EditorApplication::_context()
{
    _ctx.render_path = dynamic_cast<EditorRenderPath*>(render_path);
    return _ctx;
}

void EditorApplication::_toggle_possess()
{
    if (!play.active()) {
        _play_start();
        _keep_editor_view();
        return;
    }
    if (play.game()) {
        editor_camera.place(play.session.camera);
        play.simulating = true;
        return;
    }
    if (play.editing()) play.toggle();
    play.simulating = false;
    _keep_editor_view();
}

void EditorApplication::_keep_editor_view()
{
    if (!play.game()) return;
    bool game_camera = false;
    play.runtime.view<CameraComponent>(Exclude<DisabledTag>{}, [&](Entity, const CameraComponent&) { game_camera = true; });
    if (!game_camera) play.session.camera = editor_camera.camera;
}

void EditorApplication::update_camera(float p_dt)
{
    Viewport& viewport = workspace.scene.viewport;
    if (!play.game()) editor_camera.control(viewport.camera_input, viewport.camera_view_height, p_dt);
    viewport.camera_input = {};
    editor_camera.update();
    _prepare_main_view();
}

bool EditorApplication::renders_scene() const
{
    if (!project.loaded()) return false;
    if (const EditorDocument* w = workspace.active_document) return w->preview_scene() != nullptr;
    if (workspace.viewed_asset()) return true;
    if (workspace.viewing_asset) return false;
    return workspace.scene.has_world() || workspace.scene.active_template();
}

const Camera& EditorApplication::active_camera() const
{
    if (const EditorDocument* w = workspace.active_document) {
        if (const Camera* c = w->preview_camera()) return *c;
    }
    if (const AssetDocument* asset = workspace.viewed_asset()) return asset->orbit.camera;
    if (!workspace.scene.active_template() && play.game()) return play.session.camera;
    return editor_camera.camera;
}

const Scene& EditorApplication::render_scene() const
{
    if (const EditorDocument* w = workspace.active_document) {
        if (const Scene* p = w->preview_scene()) return *p;
    }
    if (const AssetDocument* asset = workspace.viewed_asset()) return asset->preview;
    if (const TemplateDocument* doc = workspace.scene.active_template()) return doc->scene;
    if (play.active()) return play.runtime;
    return scene;
}

}
