#pragma once

#include "purple/purple_list_filter_keys.h"
#include "purple/purple_settings.h"
#include "purple/purple_state.h"

#include <algorithm>
#include <vector>

namespace Purple::ModalChoice {

enum class Mode { Peek, WorkMode };
enum class Operation { Ignore, Move, Jump, Apply, End, Close };

struct KeyResult {
	Operation operation = Operation::Ignore;
	int value = 0;
};

[[nodiscard]] inline KeyResult ReadKey(
		Mode mode,
		int key,
		Qt::KeyboardModifiers modifiers) {
	const auto mods = modifiers & ~Qt::KeypadModifier;
	if (ListFilter::Exit(key, mods)) {
		return { Operation::Close };
	} else if (mods) {
		return {};
	}
	const auto peek = (mode == Mode::Peek);
	if (key == Qt::Key_J || key == Qt::Key_Down || (peek && key == Qt::Key_L)) {
		return { Operation::Move, 1 };
	} else if (key == Qt::Key_K || key == Qt::Key_Up || (peek && key == Qt::Key_H)) {
		return { Operation::Move, -1 };
	} else if (key >= Qt::Key_1 && key <= (peek ? Qt::Key_8 : Qt::Key_9)) {
		return { Operation::Jump, key - Qt::Key_1 };
	} else if (ListFilter::Submit(key)) {
		return { Operation::Apply };
	} else if (peek && key == Qt::Key_X) {
		return { Operation::End };
	} else if (key == Qt::Key_Q) {
		return { Operation::Close };
	}
	return {};
}

[[nodiscard]] inline int Select(int current, int count, KeyResult key) {
	if (key.operation == Operation::Move) {
		return std::clamp(current + key.value, 0, count - 1);
	} else if (key.operation == Operation::Jump && key.value < count) {
		return key.value;
	}
	return current;
}

[[nodiscard]] inline int PeekInitial(
		const State &peek,
		int64_t now,
		int tap) {
	return PeekDetentIndex(PeekLive(peek, now)
		? PeekLeftSeconds(peek, now)
		: tap);
}

[[nodiscard]] inline std::vector<QString> PresetOrder(const Settings &settings) {
	auto result = std::vector<QString>{ NormalPreset() };
	result.reserve(settings.presets.size() + 1);
	for (const auto &preset : settings.presets) {
		result.push_back(preset.name);
	}
	return result;
}

[[nodiscard]] inline int CurrentPreset(
		const std::vector<QString> &order,
		const QString &active) {
	const auto i = std::find(order.begin(), order.end(), active);
	return (i == order.end()) ? -1 : int(i - order.begin());
}

} // namespace Purple::ModalChoice
