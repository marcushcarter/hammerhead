#include <editor/application/editor_resources.h>
#include <core/io/image_io.h>
#include <core/io/embedded_resource.h>
#include <algorithm>

namespace hh {

Error EditorResources::initialize(drivers::DeviceDriverVulkan& r_dd)
{
    using enum Error;

    dd = &r_dd;

    ImageData<uint8_t, 4> icon_data = ImageIO::load_from_resource<uint8_t, 4>(L"ICON_PNG");
    if (icon_data.valid()) icon_image = dd->image_create_texture(icon_data.pixels, static_cast<uint32_t>(icon_data.width), static_cast<uint32_t>(icon_data.height), "editor_icon");
    ImageIO::free_image(icon_data);

    ImageData<uint8_t, 4> eyes = ImageIO::load_from_resource<uint8_t, 4>(L"EYE_PRESETS_PNG");
    if (eyes.valid()) eye_presets = dd->image_create_volume(eyes.pixels, VK_FORMAT_R8G8B8A8_SRGB, 4, static_cast<uint32_t>(eyes.width), static_cast<uint32_t>(eyes.height), 1, "eye_presets");
    ImageIO::free_image(eyes);

    return OK;
}

void EditorResources::shutdown()
{
    dd->device_wait_idle();
    dd->image_free(icon_image);
    if (eye_presets.image) dd->image_free(eye_presets);
}

}
