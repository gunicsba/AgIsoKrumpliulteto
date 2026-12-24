#pragma once
#include "settings.hpp"

namespace storage {
bool init();
void load(krumpli::Settings &settings);
bool save(const krumpli::Settings &settings);
} // namespace storage
