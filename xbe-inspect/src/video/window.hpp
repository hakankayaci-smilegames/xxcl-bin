#pragma once

namespace xbe {
namespace video {

bool video_init_window(int width = 640, int height = 480, const char* title = "XXCL");
int video_edit_controls();
void video_poll_events();

} // namespace video
} // namespace xbe
