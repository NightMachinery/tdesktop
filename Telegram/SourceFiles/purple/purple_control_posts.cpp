#include "purple/purple_control_posts.h"

#include <QtCore/QJsonDocument>
#include <algorithm>

namespace Purple {
namespace {

const auto kListNames = std::array{ u"ask"_q, u"unlocked"_q, u"locked"_q };

[[nodiscard]] qint64 JsonBytes(const QJsonValue &value) {
	return QJsonDocument(QJsonArray{ value }).toJson(QJsonDocument::Compact).size();
}

[[nodiscard]] bool ReadIds(
		const ControlRequest &request,
		std::vector<int> &to) {
	const auto values = request.arguments.value(u"ids"_q).toArray();
	if (values.isEmpty() || values.size() > kControlPostsPage) {
		return false;
	}
	for (const auto value : values) {
		const auto number = value.toDouble();
		const auto id = (number >= 1. && number <= double(std::numeric_limits<int>::max()))
			? int(number)
			: 0;
		if (!id || double(id) != number || ranges::contains(to, id)) {
			return false;
		}
		to.push_back(id);
	}
	return true;
}

}

std::map<QString, ControlPostChat> ParseControlPostChats(const QByteArray &data) {
	auto result = std::map<QString, ControlPostChat>();
	for (const auto value : QJsonDocument::fromJson(data).array()) {
		const auto object = value.toObject();
		const auto key = object.value(u"key"_q).toString();
		const auto list = ranges::find(
			kListNames,
			object.value(u"list"_q).toString());
		if (!key.isEmpty() && list != end(kListNames)) {
			result[key] = {
				.list = ControlPostList(list - begin(kListNames)),
				.change = object.value(u"change"_q).toBool(),
			};
		}
	}
	return result;
}

QByteArray SerializeControlPostChats(
		const std::map<QString, ControlPostChat> &chats) {
	auto result = QJsonArray();
	for (const auto &[key, chat] : chats) {
		result.append(QJsonObject{
			{ u"key"_q, key },
			{ u"list"_q, kListNames[int(chat.list)] },
			{ u"change"_q, chat.change },
		});
	}
	return QJsonDocument(result).toJson(QJsonDocument::Compact);
}

std::vector<ControlApproval> ParseControlApprovals(const QByteArray &data) {
	auto result = std::vector<ControlApproval>();
	for (const auto value : QJsonDocument::fromJson(data).array()) {
		const auto object = value.toObject();
		const auto key = object.value(u"key"_q).toString();
		const auto until = object.value(u"until"_q).toInteger();
		if (!key.isEmpty() && until > 0) {
			result.push_back({
				.key = key,
				.change = object.value(u"change"_q).toBool(),
				.locked = object.value(u"locked"_q).toBool(),
				.until = until,
			});
		}
	}
	return result;
}

QByteArray SerializeControlApprovals(
		const std::vector<ControlApproval> &approvals) {
	auto result = QJsonArray();
	for (const auto &approval : approvals) {
		result.append(QJsonObject{
			{ u"key"_q, approval.key },
			{ u"change"_q, approval.change },
			{ u"locked"_q, approval.locked },
			{ u"until"_q, approval.until },
		});
	}
	return QJsonDocument(result).toJson(QJsonDocument::Compact);
}

std::vector<ControlApproval> CapControlApprovals(
		std::vector<ControlApproval> approvals,
		qint64 now,
		int hours) {
	for (auto &approval : approvals) {
		approval.until = std::min(approval.until, now + qint64(hours) * 3600);
	}
	return approvals;
}

qint64 ControlApprovedUntil(
		const std::vector<ControlApproval> &approvals,
		const QString &key,
		bool change,
		bool locked,
		qint64 now,
		int hours) {
	// A clock set back must not stretch an approval past its length.
	const auto latest = now + qint64(hours) * 3600;
	auto result = qint64(0);
	for (const auto &approval : approvals) {
		if (approval.key == key
			&& (approval.change || !change)
			&& (approval.locked || !locked)
			&& approval.until > now
			&& approval.until <= latest) {
			result = std::max(result, approval.until);
		}
	}
	return result;
}

std::optional<ControlPostsArgs> ParseControlPosts(const ControlRequest &request) {
	const auto &command = request.command;
	const auto list = (command == u"posts.list"_q);
	const auto edit = (command == u"posts.edit"_q);
	const auto remove = (command == u"posts.delete"_q);
	const auto chats = (command == u"posts.chats"_q);
	const auto photo = (command == u"posts.photo"_q);
	const auto byId = edit || remove || photo || (command == u"posts.get"_q);
	auto result = ControlPostsArgs();
	const auto &arguments = request.arguments;
	for (auto i = arguments.constBegin(); i != arguments.constEnd(); ++i) {
		const auto key = i.key();
		const auto value = i.value();
		if (key == u"chat"_q && !chats) {
			const auto chat = ParseControlDestination(value.toString());
			if (!chat) {
				return {};
			}
			result.chat = *chat;
		} else if (key == u"account"_q
			|| (list && (key == u"limit"_q || key == u"before"_q))) {
			const auto number = ControlIntegerArgument(request, key);
			if (!number
				|| *number < 0
				|| *number > std::numeric_limits<int>::max()) {
				return {};
			} else if (key == u"account"_q) {
				result.account = int(*number);
			} else if (key == u"before"_q) {
				result.before = int(*number);
			} else if (*number < 1 || *number > kControlPostsPage) {
				return {};
			} else {
				result.limit = int(*number);
			}
		} else if (key == u"ids"_q && byId) {
			if (!ReadIds(request, result.ids)) {
				return {};
			}
		} else if ((key == u"text"_q && edit) || (key == u"search"_q && list)) {
			const auto text = value.toString();
			if (text.trimmed().isEmpty() || text.contains(QChar(0))) {
				return {};
			}
			(edit ? result.text : result.search) = text;
		} else if (key == u"parse_mode"_q && edit) {
			const auto mode = ParseControlParseMode(value.toString());
			if (!mode || *mode == ControlParseMode::Rich) {
				return {};
			}
			result.mode = *mode;
		} else if (key == u"with_media"_q && remove && value.isBool()) {
			result.withMedia = value.toBool();
		} else if (key != u"timeout_ms"_q) {
			return {};
		}
	}
	const auto complete = (chats || arguments.contains(u"chat"_q))
		&& (!byId || !result.ids.empty())
		&& (!photo || result.ids.size() == 1)
		&& (!edit || (result.ids.size() == 1 && !result.text.isEmpty()));
	return (complete && ControlSendTimeout(request))
		? std::make_optional(std::move(result))
		: std::nullopt;
}

int FitControlPosts(QJsonArray &posts, int limitBytes) {
	if (posts.isEmpty()) {
		return 0;
	}
	auto first = posts[0].toObject();
	if (JsonBytes(first) > limitBytes) {
		first.remove(u"html"_q);
		first.insert(u"shortened"_q, true);
		for (const auto &field : { u"transcript"_q, u"text"_q }) {
			const auto extra = JsonBytes(first) - limitBytes;
			const auto value = first.value(field).toString();
			if (extra > 0 && !value.isEmpty()) {
				first.insert(field, value.left(std::max(value.size() - extra, qsizetype(0))));
			}
		}
		posts[0] = first;
	}
	auto bytes = qint64(0);
	auto count = 0;
	for (const auto post : std::as_const(posts)) {
		bytes += JsonBytes(post);
		if (count && bytes > limitBytes) {
			break;
		}
		++count;
	}
	return count;
}

}
