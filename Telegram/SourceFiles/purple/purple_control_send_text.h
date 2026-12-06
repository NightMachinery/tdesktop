#pragma once

#include <QtCore/QString>
#include <QtCore/QStringView>
#include <vector>

namespace Purple {

enum class ControlParseMode { Markdown, Html, Plain, Rich };

struct ControlTextPart {
	qsizetype offset = 0;
	qsizetype length = 0;
	QString prefix;
	QString suffix;

	[[nodiscard]] QString text(QStringView source) const;
};

struct ControlTextSpan {
	qsizetype from = 0;
	qsizetype to = 0;
	bool block = false;
};

[[nodiscard]] QString TrimControlRichText(QString text);
[[nodiscard]] std::vector<ControlTextPart> SplitControlSendText(
	QStringView text,
	ControlParseMode mode,
	const std::vector<ControlTextSpan> &entities = {},
	int maxParts = 0,
	int characterLimit = 0);
[[nodiscard]] std::vector<QString> SplitRejectedControlRichPart(
	QStringView text);
[[nodiscard]] bool ControlRichBlockError(QStringView error);

}
