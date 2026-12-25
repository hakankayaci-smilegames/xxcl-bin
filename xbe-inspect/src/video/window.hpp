#pragma once

namespace xbe {
namespace video {

enum class Renderer { automatic, accelerated, software };

bool video_init_window(int width = 640, int height = 480, const char* title = "XXCL",
                       Renderer renderer = Renderer::automatic);
int video_edit_controls();
void video_poll_events();

} // namespace video
} // namespace xbe
