#include <core/application/splash_screen.h>
#include <core/io/embedded_resource.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace hh {

static constexpr float CAP_HEIGHT = 0.064f;
static constexpr float SLAB_HALF_H = 0.055f;
static constexpr float SLAB_MARGIN = 0.036f;
static constexpr float VIEW_MARGIN = 1.12f;
static constexpr float TAU = 6.2831853f;
static constexpr int LOOSE_BUBBLES = 64;
static constexpr int SLAB_BUBBLES = 46;
static constexpr VkFormat TARGET_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;

struct SplashTextHeader
{
    uint32_t width;
    uint32_t height;
    float cap;
    float ink;
};

static float _smooth(float p_a, float p_b, float p_x)
{
    const float x = std::clamp((p_x - p_a) / (p_b - p_a), 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

static float _random(int p_index, int p_key)
{
    uint32_t h = (uint32_t)p_index * 374761393u + (uint32_t)p_key * 668265263u + 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFF) / 16777216.0f;
}

/****************/
/**** TIMING ****/
/****************/

void SplashScreen::_sleep(float p_seconds)
{
    if (p_seconds <= 0.0f) return;
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)(p_seconds * 1e7f);
    if (timer && SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0)) WaitForSingleObject(timer, INFINITE);
    else Sleep((DWORD)(p_seconds * 1000.0f) + 1);
}

void SplashScreen::_advance()
{
    const Clock::time_point now = Clock::now();
    const float step = std::min(std::chrono::duration<float>(now - last).count(), MAX_STEP_SECONDS);
    last = now;
    if (std::chrono::duration<float>(now - opened).count() < BLACK_SECONDS) return;
    time += step;
}

void SplashScreen::frame()
{
    _sleep(std::chrono::duration<float>(next_frame - Clock::now()).count());
    next_frame = std::max(next_frame + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(FRAME_SECONDS)), Clock::now());
    _advance();
    if (time > 0.0f && !failed && !_draw()) failed = true;
}

void SplashScreen::_run()
{
    SetThreadDescription(GetCurrentThread(), L"Splash");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    while (!quit) frame();
}

/*******************/
/**** RESOURCES ****/
/*******************/

Error SplashScreen::_create_text()
{
    using enum Error;
    const EmbeddedResource::Blob blob = EmbeddedResource::load(L"SPLASH_TEXT_BIN");
    ERR_FAIL_COND_V(!blob || blob.size < sizeof(SplashTextHeader), FAILED);
    SplashTextHeader header;
    std::memcpy(&header, blob.data, sizeof(header));
    ERR_FAIL_COND_V(blob.size != sizeof(header) + (size_t)header.width * header.height * sizeof(uint16_t), FAILED);

    const float unit = CAP_HEIGHT / header.cap;
    const uint16_t* texels = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(blob.data) + sizeof(header));
    text = dd->image_create_volume(texels, VK_FORMAT_R16_SFLOAT, sizeof(uint16_t), header.width, header.height, 1, "splash_text");
    ERR_FAIL_COND_V(!text.image, FAILED);
    text_half_w = (float)header.width * unit * 0.5f;
    text_half_h = (float)header.height * unit * 0.5f;
    slab_half_w = header.ink * unit * 0.5f + SLAB_MARGIN;
    return OK;
}

Error SplashScreen::_create_target(Target& r_target, const char* p_name, uint32_t p_width, uint32_t p_height)
{
    using enum Error;
    drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
    ci.format = TARGET_FORMAT;
    ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.name = p_name;
    r_target.image = dd->image_create_dedicated(ci, { std::max(p_width, 1u), std::max(p_height, 1u) });
    ERR_FAIL_COND_V(!r_target.image.image, FAILED);
    std::vector<VkImageView> views = { r_target.image.image_view };
    r_target.framebuffer = dd->framebuffer_create(clear_pass, views, r_target.image.extent);
    ERR_FAIL_COND_V(!r_target.framebuffer, FAILED);
    return OK;
}

drivers::DeviceDriverVulkan::Pipeline SplashScreen::_create_pipeline(const wchar_t* p_vert, const wchar_t* p_frag, const char* p_name, VkRenderPass p_pass, bool p_strip, const VkPipelineColorBlendAttachmentState* p_blend)
{
    const EmbeddedResource::Blob vert = EmbeddedResource::load(p_vert);
    const EmbeddedResource::Blob frag = EmbeddedResource::load(p_frag);
    VkShaderModule vs = dd->shader_create({ .spirv = vert.data, .spirv_size = vert.size, .name = p_name });
    VkShaderModule fs = dd->shader_create({ .spirv = frag.data, .spirv_size = frag.size, .name = p_name });

    drivers::DeviceDriverVulkan::GraphicsPipelineCreateInfo ci{};
    ci.vertex_shader = vs;
    ci.fragment_shader = fs;
    ci.render_pass = p_pass;
    ci.topology = p_strip ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ci.cull_mode = VK_CULL_MODE_NONE;
    if (p_blend) ci.blend_overrides = { *p_blend };
    ci.name = p_name;
    const drivers::DeviceDriverVulkan::Pipeline pipe = dd->graphics_pipeline_create(ci);
    dd->shader_free(vs);
    dd->shader_free(fs);
    return pipe;
}

Error SplashScreen::_create_pipelines()
{
    using enum Error;
    VkPipelineColorBlendAttachmentState add{};
    add.blendEnable = VK_TRUE;
    add.srcColorBlendFactor = add.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    add.srcAlphaBlendFactor = add.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    add.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    bubble_pipe = _create_pipeline(L"SHADERS_SPLASH_BUBBLE_VERT", L"SHADERS_SPLASH_BUBBLE_FRAG", "splash/bubble", clear_pass, true, &add);
    water_pipe = _create_pipeline(L"SHADERS_SPLASH_FULLSCREEN_VERT", L"SHADERS_SPLASH_WATER_FRAG", "splash/water", clear_pass, false, nullptr);
    down_pipe = _create_pipeline(L"SHADERS_SPLASH_FULLSCREEN_VERT", L"SHADERS_SPLASH_BLOOM_DOWN_FRAG", "splash/bloom_down", clear_pass, false, nullptr);
    up_pipe = _create_pipeline(L"SHADERS_SPLASH_FULLSCREEN_VERT", L"SHADERS_SPLASH_BLOOM_UP_FRAG", "splash/bloom_up", clear_pass, false, nullptr);
    ERR_FAIL_COND_V(!bubble_pipe.pipeline || !water_pipe.pipeline || !down_pipe.pipeline || !up_pipe.pipeline, FAILED);
    return OK;
}

Error SplashScreen::_create_output()
{
    using enum Error;
    dd->pipeline_free(final_pipe);
    final_pipe = {};
    format = dd->swapchain.format;

    final_pipe = _create_pipeline(L"SHADERS_SPLASH_FULLSCREEN_VERT", L"SHADERS_SPLASH_FINAL_FRAG", "splash/final", dd->swapchain.render_pass, false, nullptr);
    ERR_FAIL_COND_V(!final_pipe.pipeline, FAILED);
    return OK;
}

Error SplashScreen::_create_targets()
{
    using enum Error;
    extent = dd->swapchain.images[0].extent;
    const float shrink = std::min(1.0f, (float)MAX_HEIGHT / (float)extent.height);
    const uint32_t width = (uint32_t)((float)extent.width * shrink + 0.5f);
    const uint32_t height = (uint32_t)((float)extent.height * shrink + 0.5f);
    Error err = _create_target(field, "splash_field", width, height);
    ERR_FAIL_COND_V(err != OK, err);
    err = _create_target(scene, "splash_scene", width, height);
    ERR_FAIL_COND_V(err != OK, err);
    for (uint32_t i = 0; i < MIP_COUNT; i++) {
        err = _create_target(mips[i], "splash_bloom", width >> (i + 1), height >> (i + 1));
        ERR_FAIL_COND_V(err != OK, err);
        if (i == MIP_COUNT - 1) break;
        err = _create_target(glow[i], "splash_glow", width >> (i + 1), height >> (i + 1));
        ERR_FAIL_COND_V(err != OK, err);
    }
    return OK;
}

void SplashScreen::_free_target(Target& r_target)
{
    if (r_target.framebuffer) dd->framebuffer_free(r_target.framebuffer);
    if (r_target.image.image) dd->image_free(r_target.image);
    r_target = {};
}

void SplashScreen::_free_targets()
{
    _free_target(field);
    _free_target(scene);
    for (Target& m : mips) _free_target(m);
    for (Target& g : glow) _free_target(g);
}

Error SplashScreen::_match_swapchain()
{
    using enum Error;
    const VkExtent2D size = dd->swapchain.images[0].extent;
    const bool resized = size.width != extent.width || size.height != extent.height;
    if (!resized && format == dd->swapchain.format) return OK;

    dd->device_wait_idle();
    if (format != dd->swapchain.format) {
        const Error err = _create_output();
        ERR_FAIL_COND_V(err != OK, err);
    }
    if (!resized) return OK;
    _free_targets();
    return _create_targets();
}

Error SplashScreen::_create_resources()
{
    using enum Error;

    drivers::DeviceDriverVulkan::RenderPassCreateInfo::Attachment color;
    color.format = TARGET_FORMAT;
    color.initial_layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.final_layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.load_op = VK_ATTACHMENT_LOAD_OP_CLEAR;
    clear_pass = dd->render_pass_create({ .attachments = { color }, .name = "splash_clear" });
    ERR_FAIL_COND_V(!clear_pass, FAILED);

    Error err = _create_targets();
    ERR_FAIL_COND_V(err != OK, err);
    err = _create_text();
    ERR_FAIL_COND_V(err != OK, err);
    sampler = dd->sampler_create({ .mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST, .address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .name = "splash_sampler" });
    err = _create_pipelines();
    ERR_FAIL_COND_V(err != OK, err);
    err = _create_output();
    ERR_FAIL_COND_V(err != OK, err);

    for (Frame& f : frames) {
        f.pool = dd->command_pool_create(dd->cd->graphics_queue_family);
        ERR_FAIL_COND_V(!f.pool.command_pool, FAILED);
        f.cmd = dd->command_buffer_create(f.pool);
        f.fence = dd->fence_create(true);
        f.acquired = dd->semaphore_create();
        f.bubbles = dd->buffer_create({ .size = MAX_BUBBLES * sizeof(SplashBubble), .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .device_local = false, .host_visible = true, .name = "splash_bubbles" });
        ERR_FAIL_COND_V(!f.cmd || !f.fence || !f.acquired || !f.bubbles.buffer, FAILED);
    }
    return OK;
}

void SplashScreen::_free_resources()
{
    if (!dd) return;
    dd->device_wait_idle();

    for (Frame& f : frames) {
        dd->command_pool_free(f.pool);
        dd->fence_free(f.fence);
        dd->semaphore_free(f.acquired);
        if (f.bubbles.buffer) dd->buffer_free(f.bubbles);
        f = {};
    }
    dd->pipeline_free(bubble_pipe);
    dd->pipeline_free(water_pipe);
    dd->pipeline_free(down_pipe);
    dd->pipeline_free(up_pipe);
    dd->pipeline_free(final_pipe);
    if (sampler.sampler) dd->sampler_free(sampler);
    if (text.image) dd->image_free(text);
    _free_targets();
    dd->render_pass_free(clear_pass);
    dd = nullptr;
}

/*****************/
/**** DRAWING ****/
/*****************/

void SplashScreen::_add_bubble(float p_x, float p_y, float p_radius, float p_stretch, float p_angle)
{
    if (p_radius > 0.0004f && bubbles.size() < MAX_BUBBLES) bubbles.push_back({ p_x, p_y, p_radius * p_stretch, p_radius / p_stretch, p_angle });
}

void SplashScreen::_update_bubbles(float p_time)
{
    const float t = p_time;
    bubbles.clear();
    for (int i = 0; i < LOOSE_BUBBLES; i++) {
        const float tiny = _random(i, 1);
        const float gone = 1.45f + 0.85f * _random(i, 2);
        const float radius = (0.0028f + 0.0085f * tiny * tiny * tiny) * (1.0f - _smooth(gone - 0.25f, gone, t));
        const float rise = 0.07f + 0.13f * _random(i, 3);
        const float x = (_random(i, 4) * 2.0f - 1.0f) * (slab_half_w * 0.98f) + 0.006f * std::sin(t * (2.0f + 3.0f * _random(i, 6)) + TAU * _random(i, 7));
        const float y = -0.36f + 0.50f * _random(i, 5) + rise * t;
        const float wobble = 1.0f + 0.22f * std::sin(t * (7.0f + 5.0f * _random(i, 8)) + TAU * _random(i, 9));
        _add_bubble(x, y, radius, wobble, TAU * _random(i, 10) + t);
    }

    const int clumps = std::max(4, (int)(slab_half_w * 2.0f / 0.075f));
    const int count = SLAB_BUBBLES * clumps / 8;
    for (int i = 0; i < count; i++) {
        const int c = i % clumps;
        const int k = i + 1000;
        const float center_x = (((float)c + 0.15f + 0.7f * _random(c, 50)) / (float)clumps * 2.0f - 1.0f) * slab_half_w;
        const float center_y = -0.030f + 0.030f * _random(c, 51);
        const float phase = TAU * _random(k, 1);
        const float x = center_x + 0.026f * (_random(k, 2) - 0.5f) + 0.005f * std::sin(t * 1.7f + phase);
        const float y = center_y + 0.036f * (_random(k, 3) - 0.5f) + 0.018f * (t - 1.0f) * (0.4f + _random(k, 4)) + 0.003f * std::cos(t * 2.3f + phase);
        const float born = 0.25f + 0.55f * _random(c, 52);
        const float gone = 1.6f + 0.6f * _random(k, 6);
        const float radius = (0.0045f + 0.0085f * _random(k, 5) * _random(k, 5)) * _smooth(born, born + 0.35f, t) * (1.0f - _smooth(gone - 0.35f, gone, t));
        _add_bubble(std::clamp(x, -slab_half_w + 0.004f, slab_half_w - 0.004f), y, radius, 1.0f + 0.45f * _random(k, 7), phase + 0.8f * std::sin(t + phase));
    }
}

static void _image_barrier(VkCommandBuffer p_cmd, VkImage p_image, VkImageLayout p_from, VkImageLayout p_to, VkPipelineStageFlags2 p_src_stage, VkAccessFlags2 p_src_access, VkPipelineStageFlags2 p_dst_stage, VkAccessFlags2 p_dst_access)
{
    VkImageMemoryBarrier2 b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
    b.srcStageMask = p_src_stage;
    b.srcAccessMask = p_src_access;
    b.dstStageMask = p_dst_stage;
    b.dstAccessMask = p_dst_access;
    b.oldLayout = p_from;
    b.newLayout = p_to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = p_image;
    b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(p_cmd, &dep);
}

void SplashScreen::_begin_target(VkCommandBuffer p_cmd, Target& r_target)
{
    const VkExtent2D size = r_target.image.extent;
    _image_barrier(p_cmd, r_target.image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    dd->command_begin_render_pass(p_cmd, clear_pass, r_target.framebuffer, size, { VkClearValue{} });
    dd->command_render_set_viewport(p_cmd, {{ {0, 0}, size }});
    dd->command_render_set_scissor(p_cmd, {{ {0, 0}, size }});
}

void SplashScreen::_end_target(VkCommandBuffer p_cmd, Target& r_target)
{
    dd->command_end_render_pass(p_cmd);
    _image_barrier(p_cmd, r_target.image.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

void SplashScreen::_pass(VkCommandBuffer p_cmd, const drivers::DeviceDriverVulkan::Pipeline& p_pipe, Push& r_push)
{
    dd->command_bind_pipeline(p_cmd, p_pipe);
    dd->command_bind_push_constants(p_cmd, sizeof(r_push), &r_push);
    dd->command_render_draw(p_cmd, 3);
}

void SplashScreen::_record_image(VkCommandBuffer p_cmd, Frame& r_frame, Push& r_push)
{
    const float t = time;
    const float aspect = (float)extent.width / (float)extent.height;
    const float half_h = 0.5f * std::max(1.0f, slab_half_w * 2.0f * VIEW_MARGIN / aspect);

    Push& push = r_push;
    push.bubbles = r_frame.bubbles.device_address;
    push.half_view[0] = half_h * aspect;
    push.half_view[1] = half_h;
    push.text_half[0] = text_half_w;
    push.text_half[1] = text_half_h;
    push.slab_half[0] = slab_half_w;
    push.slab_half[1] = SLAB_HALF_H;
    push.time = t;
    push.beam = _smooth(0.05f, 0.85f, t) * (1.0f - _smooth(1.55f, 2.35f, t));
    push.liquid = 1.0f - _smooth(1.60f, 2.35f, t);
    push.fill = _smooth(1.65f, 2.30f, t);
    push.letter = _smooth(1.60f, 2.40f, t);
    push.zoom = 0.965f + 0.045f * _smooth(0.0f, ZOOM_SECONDS, t);
    push.fade = _smooth(0.0f, 0.55f, t);
    push.blur = 1.0f - _smooth(0.25f, 0.95f, t);
    push.bloom = 0.10f + 0.45f * push.liquid;
    push.fringe = 0.0035f * push.liquid;
    push.sampler_index = sampler.bindless_sampler;

    _update_bubbles(t);
    if (!bubbles.empty()) {
        dd->buffer_update(r_frame.bubbles, bubbles.data(), bubbles.size() * sizeof(SplashBubble));
        dd->buffer_flush(r_frame.bubbles);
    }

    dd->command_bind_graphics_uniform_sets(p_cmd, { dd->bindless_heap.set });

    _begin_target(p_cmd, field);
    if (!bubbles.empty()) {
        dd->command_bind_pipeline(p_cmd, bubble_pipe);
        dd->command_bind_push_constants(p_cmd, sizeof(push), &push);
        dd->command_render_draw(p_cmd, 4, (uint32_t)bubbles.size());
    }
    _end_target(p_cmd, field);

    push.images[0] = field.image.bindless_sampled;
    push.images[1] = text.bindless_sampled;
    _begin_target(p_cmd, scene);
    _pass(p_cmd, water_pipe, push);
    _end_target(p_cmd, scene);

    for (uint32_t i = 0; i < MIP_COUNT; i++) {
        push.images[0] = i ? mips[i - 1].image.bindless_sampled : scene.image.bindless_sampled;
        _begin_target(p_cmd, mips[i]);
        _pass(p_cmd, down_pipe, push);
        _end_target(p_cmd, mips[i]);
    }
    for (uint32_t i = MIP_COUNT - 1; i > 0; i--) {
        push.images[0] = i == MIP_COUNT - 1 ? mips[i].image.bindless_sampled : glow[i].image.bindless_sampled;
        push.images[1] = mips[i - 1].image.bindless_sampled;
        _begin_target(p_cmd, glow[i - 1]);
        _pass(p_cmd, up_pipe, push);
        _end_target(p_cmd, glow[i - 1]);
    }

    push.images[0] = scene.image.bindless_sampled;
    push.images[1] = glow[0].image.bindless_sampled;
    push.images[2] = glow[1].image.bindless_sampled;
}

void SplashScreen::_record_output(VkCommandBuffer p_cmd, Push& r_push)
{
    const drivers::DeviceDriverVulkan::Swapchain& sc = dd->swapchain;
    const VkExtent2D size = sc.images[sc.image_index].extent;
    const bool srgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    r_push.encode = sc.color_space == VK_COLOR_SPACE_HDR10_ST2084_EXT ? 2u : (srgb ? 0u : 1u);
    dd->command_begin_render_pass(p_cmd, sc.render_pass, sc.framebuffers[sc.image_index], size, { VkClearValue{} });
    dd->command_render_set_viewport(p_cmd, {{ {0, 0}, size }});
    dd->command_render_set_scissor(p_cmd, {{ {0, 0}, size }});
    _pass(p_cmd, final_pipe, r_push);
    dd->command_end_render_pass(p_cmd);
}

bool SplashScreen::_draw()
{
    using enum Error;
    if (dd->submission.failed() || _match_swapchain() != OK) return false;

    drivers::DeviceDriverVulkan::Swapchain& sc = dd->swapchain;
    Frame& f = frames[frame_index];
    if (vkGetFenceStatus(dd->device, f.fence) == VK_NOT_READY) return true;

    uint32_t image = 0;
    const VkResult acquired = vkAcquireNextImageKHR(dd->device, sc.swapchain, 0, f.acquired, VK_NULL_HANDLE, &image);
    if (acquired == VK_NOT_READY || acquired == VK_TIMEOUT) return true;
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        dd->submission.swapchain_stale = true;
        return true;
    }
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) return false;
    sc.image_index = image;

    dd->fence_reset(f.fence);
    dd->command_pool_reset(f.pool);
    dd->command_buffer_begin(f.cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
    Push push;
    _record_image(f.cmd, f, push);
    _record_output(f.cmd, push);
    dd->command_buffer_end(f.cmd);

    drivers::SubmissionThread::Job submit;
    submit.kind = drivers::SubmissionThread::JobKind::SUBMIT;
    submit.cmd = f.cmd;
    submit.wait_semaphore = f.acquired;
    submit.signal_semaphore = sc.present_semaphores[image];
    submit.fence = f.fence;
    dd->submission.push(submit);

    drivers::SubmissionThread::Job present;
    present.kind = drivers::SubmissionThread::JobKind::PRESENT;
    present.wait_semaphore = sc.present_semaphores[image];
    present.swapchain = sc.swapchain;
    present.image_index = image;
    dd->submission.wait(dd->submission.push(present));

    frame_index = (frame_index + 1) % FRAME_COUNT;
    return !dd->submission.failed();
}

/*****************/
/**** CONTROL ****/
/*****************/

void SplashScreen::open(SplashMode p_mode)
{
    if (p_mode == SplashMode::NONE || active) return;
    mode = p_mode;
    active = true;
    opened = last = next_frame = Clock::now();
    timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
}

Error SplashScreen::attach(drivers::DeviceDriverVulkan& r_dd)
{
    using enum Error;
    dd = &r_dd;
    const Error err = _create_resources();
    if (err != OK) {
        log_write("Splash: couldn't set up drawing, staying black.");
        _free_resources();
        return err;
    }
    attached = true;
    last = Clock::now();
    thread = std::thread(&SplashScreen::_run, this);
    return OK;
}

void SplashScreen::stop_thread()
{
    if (!thread.joinable()) return;
    quit = true;
    thread.join();
}

void SplashScreen::close()
{
    stop_thread();
    _free_resources();
    if (timer) CloseHandle(timer);
    timer = nullptr;
    active = false;
}

SplashScreen::~SplashScreen()
{
    stop_thread();
}

}
