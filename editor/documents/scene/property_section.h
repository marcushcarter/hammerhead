#pragma once

namespace hh {

void property_sections_begin();
bool property_section(const char* p_label, bool* r_remove = nullptr, bool* r_revert = nullptr);
void property_section_end();

}
