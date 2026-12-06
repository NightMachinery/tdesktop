#pragma once

#include "purple/purple_control_commands.h"
#include "purple/purple_control_endpoint.h"
#include "purple/purple_control_subscriptions.h"
#include <QtCore/QObject>
#include <memory>

namespace Purple {

using ControlHandler = std::function<void(
	const ControlRequest &, const ControlPolicy &, ControlReply)>;
using ControlStatus = std::function<void(QString, QString)>;

class ControlServer final : public QObject {
public:
	ControlServer(ControlHandler handler, ControlStatus status, QObject *parent = nullptr,
		ControlEventHandler events = {});
	~ControlServer();
	void configure(ControlEndpointOptions options);
	void setPolicy(ControlPolicy policy);
	[[nodiscard]] ControlPolicy policy() const;
	void stop();
	void notify(ControlTopic topic);

private:
	struct State;
	std::unique_ptr<State> _state;

};

}
