#pragma once
#include "preview_settings.hpp"

enum class MouseTool { Select, Launch };

// UI-owned preferences are never copied into a physics Advance request.
struct SessionPreferences {
    MouseTool mouseTool = MouseTool::Select;
    PreviewSettings previewSettings;
    bool following = false;
    bool showPerformance = false;
    bool showAccuracy = false;
    bool showHelp = false;
    bool showGrid = true;
};
