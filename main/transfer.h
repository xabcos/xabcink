#pragma once
#include "reader.h"
#include "epub.h"
namespace transfer {
void start(LinkState state, const char* folder, books::Library& shelf);
void approve();
bool poll(bool& active);
unsigned stop();
} // namespace transfer
