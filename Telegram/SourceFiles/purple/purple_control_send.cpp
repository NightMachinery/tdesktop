#include "purple/purple_control_send.h"

#include "base/basic_types.h"
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>

namespace Purple {

std::optional<ControlDestination> ParseControlDestination(QStringView value) {
	if (value == u"me" || value == u"saved") {
		return ControlDestination();
	}
	static const auto username = QRegularExpression(QStringLiteral(R"(\A@[A-Za-z0-9_]{1,32}\z)"));
	if (username.matchView(value).hasMatch()) {
		return ControlDestination{
			.kind = ControlDestinationKind::Username,
			.username = value.sliced(1).toString(),
		};
	}
	auto valid = false;
	const auto numeric = value.toLongLong(&valid);
	if (!valid || !numeric || QString::number(numeric) != value) {
		return {};
	}
	constexpr auto kPeerShift = 48;
	constexpr auto kBareLimit = quint64(1) << kPeerShift;
	constexpr auto kChannelOffset = qint64(1000000000000);
	const auto channel = numeric < -kChannelOffset;
	const auto bare = channel ? quint64(-kChannelOffset - numeric)
		: (numeric < 0) ? quint64(-numeric) : quint64(numeric);
	if ((numeric < 0 && bare >= kBareLimit)
		|| bare >= 3 * kBareLimit || !(bare & (kBareLimit - 1))) {
		return {};
	}
	const auto encoded = numeric > 0 ? bare
		: bare | ((channel ? quint64(2) : quint64(1)) << kPeerShift);
	if (numeric == -kChannelOffset) {
		return {};
	}
	return ControlDestination{
		.kind = ControlDestinationKind::PeerId,
		.peerId = encoded,
	};
}

std::optional<ControlParseMode> ParseControlParseMode(const QString &value) {
	return (value == u"md"_q) ? std::make_optional(ControlParseMode::Markdown)
		: (value == u"html"_q) ? std::make_optional(ControlParseMode::Html)
		: (value == u"none"_q) ? std::make_optional(ControlParseMode::Plain)
		: (value == u"rich"_q) ? std::make_optional(ControlParseMode::Rich)
		: std::nullopt;
}

std::optional<ControlSendArgs> ParseControlSend(const ControlRequest &request) {
	auto result = ControlSendArgs();
	const auto &arguments = request.arguments;
	for (auto i = arguments.constBegin(); i != arguments.constEnd(); ++i) {
		const auto key = i.key();
		const auto value = i.value();
		if (key == u"destination"_q) {
			const auto destination = ParseControlDestination(value.toString());
			if (!destination) {
				return {};
			}
			result.destination = *destination;
		} else if (key == u"text"_q) {
			const auto text = value.toString();
			if (!value.isString() || text.contains(QChar(0)) || QString::fromUtf8(text.toUtf8()) != text) {
				return {};
			}
			result.text = text;
		} else if (key == u"files"_q) {
			const auto paths = value.toArray();
			if (!value.isArray() || paths.size() > 64) {
				return {};
			}
			for (const auto path : paths) {
				if (!path.isString() || path.toString().isEmpty()) {
					return {};
				}
				result.paths.push_back(path.toString());
			}
		} else if (key == u"parse_mode"_q) {
			const auto mode = ParseControlParseMode(value.toString());
			if (!mode) {
				return {};
			}
			result.mode = *mode;
		} else if (key == u"max_parts"_q || key == u"account"_q) {
			const auto number = ControlIntegerArgument(request, key);
			if (!number || *number < 0 || *number > std::numeric_limits<int>::max()) {
				return {};
			}
			if (key == u"max_parts"_q) {
				result.maxParts = int(*number);
			} else {
				result.account = int(*number);
			}
		} else if (key == u"album"_q || key == u"force_document"_q || key == u"silent"_q) {
			if (!value.isBool()) {
				return {};
			}
			auto &flag = (key == u"album"_q) ? result.album
				: (key == u"force_document"_q) ? result.forceDocument : result.silent;
			flag = value.toBool();
		} else if (key != u"timeout_ms"_q) {
			return {};
		}
	}
	if (!arguments.contains(u"destination"_q) || !ControlSendTimeout(request)
		|| (result.text.trimmed().isEmpty() && result.paths.isEmpty())) {
		return {};
	}
	return result;
}

ControlResult CheckControlSendFile(const QString &path, qint64 limit) {
	const auto info = QFileInfo(path);
	if (path.contains(QChar(0)) || QString::fromUtf8(path.toUtf8()) != path
		|| !QDir::isAbsolutePath(path) || !info.isFile()) {
		return ControlError(u"invalid-file"_q, u"Expected an existing absolute path to a regular file."_q);
	}
	const auto size = info.size();
	if (!size || size > limit) {
		return ControlError(u"invalid-file"_q, u"The attachment is empty or exceeds this account's size limit."_q);
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return ControlError(u"invalid-file"_q, u"Cannot read the attachment."_q);
	}
	return {};
}

}
