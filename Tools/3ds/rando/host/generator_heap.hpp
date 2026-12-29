#pragma once
#include <cstddef>

namespace generator_heap {
void configure(void* base, std::size_t bytes, bool large = false);
void addSegment(void* base, std::size_t bytes, bool large = false);
void release();
void enterThread();
void leaveThread();
std::size_t liveBytes();
bool owns(const void* pointer);
}
