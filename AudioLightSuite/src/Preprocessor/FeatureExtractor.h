#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Decode the selected audio, derive features, and write the versioned sidecar.
HRESULT ExtractFeatures() noexcept;
