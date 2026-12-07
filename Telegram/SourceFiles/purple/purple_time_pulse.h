#pragma once

namespace Window {
class Controller;
} // namespace Window

namespace Purple::TimePulse {

void Start();
void Finish();
[[nodiscard]] bool CanPreview(Window::Controller *window);
void Preview(Window::Controller *window);

} // namespace Purple::TimePulse
