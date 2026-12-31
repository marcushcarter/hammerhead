#pragma once
#include <core/assets/material_asset.h>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace hh {

enum class MaterialKind : uint8_t { GENERIC, SKIN, EYE, WET, HAIR, BROW, LASH, TEETH, MOUTH, NAIL, LEATHER, METAL, GLASS, CLOTH, WOOD, STONE, GROUND, PLASTIC, RUBBER, FOLIAGE };

enum class MapKind : uint8_t { BASE, NORMAL, NORMAL_DX, ROUGHNESS, METALLIC, AO, PACKED, OPACITY, FLOW, BACKLIGHT, FACE_MASK, WRINKLE, ANISOTROPY };

MaterialKind material_kind_guess(const std::string& p_name, bool p_character);
bool material_kind_is_hair(MaterialKind p_kind);
void material_kind_apply(MaterialKind p_kind, MaterialParams& r_params);

std::vector<std::filesystem::path> material_images_near(const std::filesystem::path& p_dir);
std::vector<std::filesystem::path> material_images_find(const std::vector<std::filesystem::path>& p_images, std::initializer_list<std::string> p_names, MapKind p_map);
bool material_image_is_roughness(const std::filesystem::path& p_path);
bool material_image_color(const std::filesystem::path& p_path, glm::vec3& r_color);
std::vector<std::filesystem::path> material_hair_images_find(const std::vector<std::filesystem::path>& p_images, MapKind p_map);
bool material_image_is_strands(const std::filesystem::path& p_path);
bool material_image_is_black(const std::filesystem::path& p_path);
bool material_iris_find(const std::filesystem::path& p_path, MaterialParams& r_params);

}
