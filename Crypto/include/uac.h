#pragma once

enum class ElevationResult {
    AlreadyElevated,
    RelaunchedElevated,
    Failed,
};

ElevationResult EnsureElevatedForInjection();
