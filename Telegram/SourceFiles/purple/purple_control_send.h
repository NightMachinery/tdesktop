#pragma once

#include "base/basic_types.h"
#include "purple/purple_control_commands.h"
#include "purple/purple_control_send_text.h"

#include <QtCore/QStringList>

class PeerData;

namespace Main {
class Session;
}

namespace Purple {

enum class ControlDestinationKind { Saved, Username, PeerId };

struct ControlDestination {
	ControlDestinationKind kind = ControlDestinationKind::Saved;
	QString username;
	quint64 peerId = 0;
};

struct ControlSendArgs {
	ControlDestination destination;
	QString text;
	QStringList paths;
	ControlParseMode mode = ControlParseMode::Markdown;
	std::optional<int> account;
	int maxParts = 3;
	bool album = true;
	bool forceDocument = false;
	bool silent = false;
};

[[nodiscard]] std::optional<ControlDestination> ParseControlDestination(QStringView value);
[[nodiscard]] std::optional<ControlSendArgs> ParseControlSend(const ControlRequest &request);
[[nodiscard]] ControlResult CheckControlSendFile(const QString &path, qint64 limit);
[[nodiscard]] QJsonArray ControlSendAccounts();
[[nodiscard]] QString ControlSendExceptionKey(not_null<PeerData*> peer);
[[nodiscard]] QSet<QString> ControlSendExceptions();
void SetControlSendException(const QString &key, bool allowed);
void ResolveControlSendUsername(
	not_null<Main::Session*> session,
	const QString &username,
	Fn<void(PeerData*)> done);
void SendControlMessage(
	const ControlRequest &request,
	quint64 generation,
	std::function<ControlPolicy()> policy,
	ControlReply reply);

}
