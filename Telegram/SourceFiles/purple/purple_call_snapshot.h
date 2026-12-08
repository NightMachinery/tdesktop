#pragma once

class QWidget;

namespace Purple::CallSnapshot {

enum class Output {
	Save,
	Copy,
};

[[nodiscard]] bool Available();
[[nodiscard]] bool Locked();
void Run(QWidget *origin, Output output, bool callWindow = false);
void Finish();

} // namespace Purple::CallSnapshot
