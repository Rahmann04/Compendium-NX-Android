#pragma once

namespace app {

// Writes an Android diagnostic entry. This is a no-op on non-Android builds.
void writeRuntimeLog(const char* level, const char* stage, const char* message);

}  // namespace app
