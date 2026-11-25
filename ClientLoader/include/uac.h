#pragma once

enum class ElevationResult {
    AlreadyElevated,
    RelaunchedElevated,
    Failed,
};

ElevationResult EnsureElevatedForInjection(const wchar_t* forwardedParameters);
