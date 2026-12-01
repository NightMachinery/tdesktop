#pragma once

#include <QtCore/QString>

#include <memory>

class QMimeData;

struct TextForMimeData;

namespace Purple {

[[nodiscard]] QString MessageClipboardHtml(
	const TextForMimeData &text,
	bool markdownStructure);

[[nodiscard]] std::unique_ptr<QMimeData> MessageClipboardMimeData(
	const TextForMimeData &text,
	bool markdownStructure);

} // namespace Purple
