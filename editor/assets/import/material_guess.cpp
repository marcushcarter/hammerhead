#include <editor/assets/import/material_guess.h>
#include <core/io/image_io.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <span>
#include <string_view>

namespace hh {

using Words = std::span<const std::string_view>;

static constexpr float BLACK_LEVEL = 16.0f;
static constexpr float STRANDS_LEVEL = 38.0f;
static constexpr int IRIS_GRID = 128;
static constexpr float IRIS_DARKNESS = 0.6f;
static constexpr float IRIS_AREA_MIN = 0.005f;
static constexpr float IRIS_FILL_MIN = 0.55f;
static constexpr float IRIS_ASPECT_MIN = 0.8f;
static constexpr float IRIS_RADIUS_MIN = 0.06f;
static constexpr float IRIS_RADIUS_MAX = 0.45f;

static constexpr std::string_view BROW_WORDS[] = { "brow", "brows", "eyebrow", "eyebrows" };
static constexpr std::string_view LASH_WORDS[] = { "lash", "lashes", "eyelash", "eyelashes" };
static constexpr std::string_view WET_WORDS[] = { "cornea", "tear", "tears", "tearline", "eyewet", "lacrimal" };
static constexpr std::string_view EYE_WORDS[] = { "eye", "eyes", "eyeball", "eyeballs", "iris", "sclera" };
static constexpr std::string_view EYE_OTHER_WORDS[] = { "lid", "lids", "shadow", "occlusion", "wet", "liner", "socket", "cover", "glass", "glasses" };
static constexpr std::string_view HAIR_WORDS[] = { "hair", "hairs", "beard", "mustache", "moustache", "fur" };
static constexpr std::string_view HAIR_OTHER_WORDS[] = { "band", "clip", "pin", "tie", "brush", "cap", "scalp" };
static constexpr std::string_view TEETH_WORDS[] = { "teeth", "tooth", "dentures" };
static constexpr std::string_view MOUTH_WORDS[] = { "tongue", "gum", "gums", "mouth" };
static constexpr std::string_view NAIL_WORDS[] = { "nails", "fingernail", "fingernails", "toenail", "toenails" };
static constexpr std::string_view SKIN_WORDS[] = { "skin", "flesh" };
static constexpr std::string_view LEATHER_WORDS[] = { "leather", "boot", "boots", "shoe", "shoes", "belt", "glove", "gloves" };
static constexpr std::string_view METAL_WORDS[] = { "metal", "metallic", "steel", "iron", "gold", "silver", "copper", "brass", "bronze", "chrome", "aluminium", "aluminum" };
static constexpr std::string_view GLASS_WORDS[] = { "glass", "window", "lens" };
static constexpr std::string_view CLOTH_WORDS[] = { "cloth", "clothes", "clothing", "fabric", "shirt", "skirt", "dress", "pants", "trousers", "jeans", "denim", "jacket", "coat", "sock", "socks", "cotton", "wool", "silk", "hat", "scarf", "sweater", "hoodie", "cape", "curtain", "carpet" };
static constexpr std::string_view WOOD_WORDS[] = { "wood", "wooden", "plank", "planks", "bark" };
static constexpr std::string_view STONE_WORDS[] = { "stone", "rock", "rocks", "concrete", "cement", "brick", "bricks", "plaster", "asphalt" };
static constexpr std::string_view GROUND_WORDS[] = { "ground", "dirt", "soil", "sand", "mud" };
static constexpr std::string_view PLASTIC_WORDS[] = { "plastic" };
static constexpr std::string_view RUBBER_WORDS[] = { "rubber", "tire", "tires", "tyre" };
static constexpr std::string_view FOLIAGE_WORDS[] = { "leaf", "leaves", "foliage", "grass", "plant" };
static constexpr std::string_view BODY_WORDS[] = { "body", "face", "head", "arm", "arms", "leg", "legs", "torso", "hand", "hands", "feet", "neck", "ear", "ears" };

struct KindWords { MaterialKind kind; Words words; };
static constexpr KindWords KINDS[] = {
    { MaterialKind::TEETH, TEETH_WORDS },
    { MaterialKind::MOUTH, MOUTH_WORDS },
    { MaterialKind::NAIL, NAIL_WORDS },
    { MaterialKind::LEATHER, LEATHER_WORDS },
    { MaterialKind::METAL, METAL_WORDS },
    { MaterialKind::GLASS, GLASS_WORDS },
    { MaterialKind::CLOTH, CLOTH_WORDS },
    { MaterialKind::WOOD, WOOD_WORDS },
    { MaterialKind::STONE, STONE_WORDS },
    { MaterialKind::GROUND, GROUND_WORDS },
    { MaterialKind::PLASTIC, PLASTIC_WORDS },
    { MaterialKind::RUBBER, RUBBER_WORDS },
    { MaterialKind::FOLIAGE, FOLIAGE_WORDS },
    { MaterialKind::SKIN, SKIN_WORDS },
};

static constexpr std::string_view BASE_MAP[] = { "", "color", "colour", "basecolor", "basecolour", "albedo", "diffuse", "diff", "col", "bc", "d", "single" };
static constexpr std::string_view NORMAL_MAP[] = { "normal", "normals", "normalmap", "nrm", "nor", "norm", "n", "normalgl", "normalopengl", "norgl", "nrmgl" };
static constexpr std::string_view NORMAL_DX_MAP[] = { "normaldx", "normaldirectx", "nordx", "nrmdx" };
static constexpr std::string_view ROUGHNESS_MAP[] = { "roughness", "rough", "r" };
static constexpr std::string_view METALLIC_MAP[] = { "metallic", "metalness", "metal", "m" };
static constexpr std::string_view AO_MAP[] = { "ao", "occlusion", "ambientocclusion" };
static constexpr std::string_view PACKED_MAP[] = { "orm", "arm", "occlusionroughnessmetallic" };
static constexpr std::string_view OPACITY_MAP[] = { "opacity", "alpha" };
static constexpr std::string_view FLOW_MAP[] = { "flow", "flowmap", "direction" };
static constexpr std::string_view BACKLIGHT_MAP[] = { "translucency", "translucent", "transmission", "transmittance", "subsurface", "sss", "backlight" };
static constexpr std::string_view FACE_MASK_MAP[] = { "facemask", "blush", "blushmask" };
static constexpr std::string_view WRINKLE_MAP[] = { "wrinkle", "wrinkles", "wrinklenormal" };
static constexpr std::string_view ANISOTROPY_MAP[] = { "anisotropy", "anisotropic", "aniso", "anisotropymap" };
static constexpr Words MAP_WORDS[] = { BASE_MAP, NORMAL_MAP, NORMAL_DX_MAP, ROUGHNESS_MAP, METALLIC_MAP, AO_MAP, PACKED_MAP, OPACITY_MAP, FLOW_MAP, BACKLIGHT_MAP, FACE_MASK_MAP, WRINKLE_MAP, ANISOTROPY_MAP };

static constexpr std::string_view NAME_PREFIXES[] = { "m", "mi", "mat", "t", "tex" };
static constexpr std::string_view NAME_SUFFIXES[] = { "mat", "material" };
static constexpr std::string_view IMAGE_TYPES[] = { ".png", ".jpg", ".jpeg", ".tga", ".bmp" };
static constexpr std::string_view IMAGE_DIRS[] = { "textures", "texture", "tex", "maps" };

static bool _in(Words p_words, std::string_view p_word)
{
    return std::find(p_words.begin(), p_words.end(), p_word) != p_words.end();
}

static std::string _lower(std::string p_text)
{
    for (char& c : p_text) c = (char)std::tolower((unsigned char)c);
    return p_text;
}

static std::vector<std::string> _tokens(const std::string& p_name)
{
    std::vector<std::string> out(1);
    char prev = 0;
    for (const char c : p_name) {
        const bool word = std::isalnum((unsigned char)c) || (unsigned char)c >= 128;
        if (!out.back().empty() && (!word || (std::isupper((unsigned char)c) && std::islower((unsigned char)prev)))) out.emplace_back();
        if (word) out.back() += (char)std::tolower((unsigned char)c);
        prev = c;
    }
    std::erase_if(out, [](const std::string& t) {
        const size_t digits = std::min(t.find_first_not_of("0123456789"), t.size());
        return digits == t.size() || (digits > 0 && digits + 1 == t.size() && t.back() == 'k');
    });
    return out;
}

static std::vector<std::string> _name_tokens(const std::string& p_name)
{
    std::vector<std::string> t = _tokens(p_name);
    if (t.size() > 1 && _in(NAME_PREFIXES, t.front())) t.erase(t.begin());
    if (t.size() > 1 && _in(NAME_SUFFIXES, t.back())) t.pop_back();
    if (t.size() > 1 && !t.back().empty() && _in(BASE_MAP, t.back())) t.pop_back();
    if (t.size() == 1 && (_in(NAME_SUFFIXES, t[0]) || t[0] == "default")) t.clear();
    return t;
}

MaterialKind material_kind_guess(const std::string& p_name, bool p_character)
{
    std::vector<std::string> tokens = _tokens(p_name);
    for (std::string& t : tokens) {
        while (t.size() > 1 && std::isdigit((unsigned char)t.back())) t.pop_back();
    }
    const auto has = [&](Words p_words) { return std::any_of(tokens.begin(), tokens.end(), [&](const std::string& t) { return _in(p_words, t); }); };
    if (has(BROW_WORDS)) return MaterialKind::BROW;
    if (has(LASH_WORDS)) return MaterialKind::LASH;
    if (has(WET_WORDS)) return MaterialKind::WET;
    if (has(EYE_WORDS) && !has(EYE_OTHER_WORDS)) return MaterialKind::EYE;
    if (has(HAIR_WORDS) && !has(HAIR_OTHER_WORDS)) return MaterialKind::HAIR;
    for (const KindWords& k : KINDS) {
        if (has(k.words)) return k.kind;
    }
    if (p_character && has(BODY_WORDS)) return MaterialKind::SKIN;
    return MaterialKind::GENERIC;
}

bool material_kind_is_hair(MaterialKind p_kind)
{
    return p_kind == MaterialKind::HAIR || p_kind == MaterialKind::BROW || p_kind == MaterialKind::LASH;
}

void material_kind_apply(MaterialKind p_kind, MaterialParams& r_params)
{
    const auto scatter = [&](float p_radius, float p_translucency) {
        r_params.shading_model = ShadingModel::SKIN;
        r_params.scatter_radius = p_radius;
        r_params.translucency = p_translucency;
    };
    switch (p_kind) {
        case MaterialKind::GENERIC: break;
        case MaterialKind::SKIN: r_params.roughness = 0.55f; scatter(8.5f, 1.0f); break;
        case MaterialKind::EYE: r_params.shading_model = ShadingModel::EYE; break;
        case MaterialKind::WET: r_params.roughness = 0.05f; break;
        case MaterialKind::HAIR: r_params.shading_model = ShadingModel::HAIR; break;
        case MaterialKind::BROW:
        case MaterialKind::LASH:
            r_params.shading_model = ShadingModel::HAIR;
            r_params.roughness = 0.8f;
            r_params.hair_specular = 0.0f;
            r_params.hair_backlight = 0.0f;
            r_params.cast_shadows = false;
            break;
        case MaterialKind::TEETH: r_params.roughness = 0.25f; scatter(5.0f, 0.0f); break;
        case MaterialKind::MOUTH: r_params.roughness = 0.3f; scatter(5.0f, 0.0f); break;
        case MaterialKind::NAIL: r_params.roughness = 0.35f; scatter(4.0f, 0.0f); break;
        case MaterialKind::LEATHER: r_params.roughness = 0.55f; break;
        case MaterialKind::METAL: r_params.roughness = 0.35f; r_params.metallic = 1.0f; break;
        case MaterialKind::GLASS: r_params.roughness = 0.05f; break;
        case MaterialKind::CLOTH: r_params.roughness = 0.8f; break;
        case MaterialKind::WOOD: r_params.roughness = 0.65f; break;
        case MaterialKind::STONE: r_params.roughness = 0.85f; break;
        case MaterialKind::GROUND: r_params.roughness = 0.95f; break;
        case MaterialKind::PLASTIC: r_params.roughness = 0.4f; break;
        case MaterialKind::RUBBER: r_params.roughness = 0.85f; break;
        case MaterialKind::FOLIAGE:
            r_params.shading_model = ShadingModel::FOLIAGE;
            r_params.roughness = 0.6f;
            break;
    }
}

std::vector<std::filesystem::path> material_images_near(const std::filesystem::path& p_dir)
{
    std::vector<std::filesystem::path> images;
    std::vector<std::filesystem::path> dirs{ p_dir };
    for (size_t i = 0; i < dirs.size(); i++) {
        std::error_code ec;
        const std::filesystem::path dir = dirs[i];
        for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
            std::error_code type_ec;
            if (it->is_directory(type_ec)) {
                if (i == 0 && _in(IMAGE_DIRS, _lower(it->path().filename().string()))) dirs.push_back(it->path());
            } else if (_in(IMAGE_TYPES, _lower(it->path().extension().string()))) {
                images.push_back(it->path());
            }
        }
    }
    std::sort(images.begin(), images.end());
    return images;
}

std::vector<std::filesystem::path> material_images_find(const std::vector<std::filesystem::path>& p_images, std::initializer_list<std::string> p_names, MapKind p_map)
{
    std::vector<std::filesystem::path> found;
    for (const std::string& name : p_names) {
        const std::vector<std::string> prefix = _name_tokens(name);
        if (prefix.empty()) continue;
        for (const std::filesystem::path& image : p_images) {
            std::vector<std::string> stem = _tokens(image.stem().string());
            if (stem.size() > prefix.size() && _in(NAME_PREFIXES, stem.front()) && stem.front() != prefix.front()) stem.erase(stem.begin());
            if (stem.size() < prefix.size() || !std::equal(prefix.begin(), prefix.end(), stem.begin())) continue;
            std::string map;
            for (size_t i = prefix.size(); i < stem.size(); i++) map += stem[i];
            if (_in(MAP_WORDS[(size_t)p_map], map) && std::find(found.begin(), found.end(), image) == found.end()) found.push_back(image);
        }
    }
    return found;
}

std::vector<std::filesystem::path> material_hair_images_find(const std::vector<std::filesystem::path>& p_images, MapKind p_map)
{
    std::vector<std::filesystem::path> found;
    for (const std::filesystem::path& image : p_images) {
        std::vector<std::string> stem = _tokens(image.stem().string());
        if (stem.size() > 1 && _in(NAME_PREFIXES, stem.front())) stem.erase(stem.begin());
        const auto hair = std::find_if(stem.begin(), stem.end(), [](const std::string& t) { return _in(HAIR_WORDS, t); });
        if (hair == stem.end()) continue;
        std::string map;
        for (auto it = hair + 1; it != stem.end(); ++it) map += *it;
        if (_in(MAP_WORDS[(size_t)p_map], map)) found.push_back(image);
    }
    return found;
}

bool material_image_is_roughness(const std::filesystem::path& p_path)
{
    const std::vector<std::string> t = _tokens(p_path.stem().string());
    return std::any_of(t.begin(), t.end(), [](const std::string& w) { return w == "rough" || w == "roughness"; });
}

bool material_image_color(const std::filesystem::path& p_path, glm::vec3& r_color)
{
    auto img = ImageIO::load_from_file<uint8_t, 4>(p_path.wstring());
    if (!img.valid()) return false;
    const uint8_t* px = reinterpret_cast<const uint8_t*>(img.pixels);
    double sum[3] = {};
    double weight = 0.0;
    for (size_t i = 0; i < (size_t)img.width * img.height; i++) {
        const uint8_t* p = px + i * 4;
        for (int c = 0; c < 3; c++) sum[c] += (double)p[c] * p[3];
        weight += p[3];
    }
    ImageIO::free_image(img);
    if (weight <= 0.0) return false;
    r_color = glm::vec3((float)(sum[0] / weight), (float)(sum[1] / weight), (float)(sum[2] / weight)) / 255.0f;
    return true;
}

static float _image_level(const std::filesystem::path& p_path)
{
    auto img = ImageIO::load_from_file<uint8_t, 4>(p_path.wstring());
    if (!img.valid()) return -1.0f;
    const uint8_t* px = reinterpret_cast<const uint8_t*>(img.pixels);
    double sum = 0.0;
    double weight = 0.0;
    for (size_t i = 0; i < (size_t)img.width * img.height; i++) {
        const uint8_t* p = px + i * 4;
        sum += (double)std::max({ p[0], p[1], p[2] }) * p[3];
        weight += p[3];
    }
    ImageIO::free_image(img);
    return weight > 0.0 ? (float)(sum / weight) : -1.0f;
}

bool material_image_is_black(const std::filesystem::path& p_path)
{
    const float level = _image_level(p_path);
    return level >= 0.0f && level < BLACK_LEVEL;
}

bool material_image_is_strands(const std::filesystem::path& p_path)
{
    return _image_level(p_path) >= STRANDS_LEVEL;
}

bool material_iris_find(const std::filesystem::path& p_path, MaterialParams& r_params)
{
    auto img = ImageIO::load_from_file<uint8_t, 4>(p_path.wstring());
    if (!img.valid()) return false;
    auto small = ImageIO::resize_rgba(img, IRIS_GRID, IRIS_GRID, false);
    ImageIO::free_image(img);
    if (!small.valid()) return false;
    constexpr int COUNT = IRIS_GRID * IRIS_GRID;
    const uint8_t* px = reinterpret_cast<const uint8_t*>(small.pixels);
    std::vector<float> light(COUNT);
    for (int i = 0; i < COUNT; i++) light[i] = 0.2126f * px[i * 4] + 0.7152f * px[i * 4 + 1] + 0.0722f * px[i * 4 + 2];
    ImageIO::free_image(small);
    std::vector<float> sorted = light;
    std::nth_element(sorted.begin(), sorted.begin() + COUNT / 2, sorted.end());
    const float limit = sorted[COUNT / 2] * IRIS_DARKNESS;

    std::vector<uint8_t> seen(COUNT, 0);
    std::vector<int> stack;
    int blobs = 0;
    float u = 0.0f, v = 0.0f, radius = 0.0f;
    for (int start = 0; start < COUNT; start++) {
        if (seen[start] || light[start] >= limit) continue;
        int x0 = IRIS_GRID, x1 = -1, y0 = IRIS_GRID, y1 = -1, area = 0;
        seen[start] = 1;
        stack.assign(1, start);
        while (!stack.empty()) {
            const int at = stack.back();
            stack.pop_back();
            const int x = at % IRIS_GRID;
            const int y = at / IRIS_GRID;
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            y0 = std::min(y0, y);
            y1 = std::max(y1, y);
            area++;
            const auto visit = [&](int p_x, int p_y) {
                if (p_x < 0 || p_y < 0 || p_x >= IRIS_GRID || p_y >= IRIS_GRID) return;
                const int next = p_y * IRIS_GRID + p_x;
                if (seen[next] || light[next] >= limit) return;
                seen[next] = 1;
                stack.push_back(next);
            };
            visit(x - 1, y);
            visit(x + 1, y);
            visit(x, y - 1);
            visit(x, y + 1);
        }
        if ((float)area < IRIS_AREA_MIN * COUNT) continue;
        if (++blobs > 1) return false;
        const float w = (float)(x1 - x0 + 1);
        const float h = (float)(y1 - y0 + 1);
        if (std::min(w, h) < IRIS_ASPECT_MIN * std::max(w, h) || (float)area < IRIS_FILL_MIN * w * h) return false;
        u = (x0 + x1 + 1) * 0.5f / IRIS_GRID;
        v = (y0 + y1 + 1) * 0.5f / IRIS_GRID;
        radius = (w + h) * 0.25f / IRIS_GRID;
    }
    if (blobs != 1 || radius < IRIS_RADIUS_MIN || radius > IRIS_RADIUS_MAX) return false;
    r_params.iris_center_u = u;
    r_params.iris_center_v = v;
    r_params.iris_radius = radius;
    return true;
}

}
