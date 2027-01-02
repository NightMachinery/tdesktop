#include "purple/purple_control_commands.h"

#include "purple/purple_emoji_large.h"

#include "base/basic_types.h"
#include <algorithm>

namespace Purple {
namespace {

const auto Commands = std::array{
	u"hello"_q, u"ping"_q, u"window.list"_q, u"window.activate"_q, u"window.cycle"_q,
	u"window.open-music"_q, u"emoji.render"_q,
	u"media.toggle"_q, u"media.play"_q, u"media.pause"_q, u"media.now"_q, u"lock"_q, u"subscribe"_q, u"unsubscribe"_q,
	u"media.music-link"_q, u"media.play-music-link"_q, u"message.send"_q,
	u"posts.chats"_q, u"posts.list"_q, u"posts.get"_q, u"posts.photo"_q, u"posts.edit"_q, u"posts.delete"_q,
};

// Works on a public channel without any setting but Local automation.
[[nodiscard]] bool ReadsPosts(const QString &command) {
	return command == u"posts.list"_q
		|| command == u"posts.get"_q
		|| command == u"posts.photo"_q;
}

}

quint64 ControlConsent::begin() {
	_stage = 1;
	return ++_token;
}

bool ControlConsent::advance(quint64 token) {
	if (token != _token || _stage != 1) return false;
	_stage = 2;
	return true;
}

bool ControlConsent::confirm(quint64 token) {
	if (token != _token || _stage != 2) return false;
	invalidate();
	return true;
}

void ControlConsent::cancel(quint64 token) {
	if (token == _token) invalidate();
}

void ControlConsent::invalidate() {
	++_token;
	_stage = 0;
}

QString ControlGroupName(int index) {
	const auto groups = std::array{
		u"window"_q, u"media.control"_q, u"media.info"_q, u"lock"_q, u"emoji"_q, u"send"_q, u"posts"_q,
	};
	return (index >= 0 && index < groups.size()) ? groups[index] : QString();
}

QJsonArray ControlCommandNames(
		bool sendEnabled,
		bool postsEnabled,
		bool readEnabled) {
	auto result = QJsonArray();
	for (const auto &name : Commands) {
		if ((name != u"message.send"_q || sendEnabled)
			&& (!name.startsWith(u"posts."_q)
				|| postsEnabled
				|| (readEnabled && ReadsPosts(name)))) {
			result.append(name);
		}
	}
	return result;
}

bool ControlAllowedWhileLocked(const ControlPolicy &policy, ControlLockUnit unit) {
	const auto index = int(unit);
	return !policy.locked || (index >= 0 && index < kControlLockUnitCount
		&& policy.allowLocked[index]);
}

ControlResult AuthorizeControlCommand(const QString &command, const ControlPolicy &policy,
		ControlMediaKind mediaKind, bool final,
		const std::optional<ControlSendTarget> &target) {
	if (command == u"hello"_q) return {};
	if (!policy.enabled) {
		return ControlError(u"automation-disabled"_q, u"Enable Local automation in Purple Settings."_q);
	}
	if (std::find(Commands.begin(), Commands.end(), command) == Commands.end()) {
		return ControlError(u"unsupported"_q, u"This command is not implemented by this build."_q);
	}
	if (command == u"message.send"_q) {
		if (!policy.groups[kControlSendGroup]) {
			return ControlError(u"capability-off"_q, u"Enable Send messages in Purple Settings."_q);
		}
		if (target) {
			const auto unit = target->saved
				? ControlLockUnit::SendSaved
				: ControlLockUnit::SendOther;
			const auto exception = !target->saved
				&& policy.sendExceptions.contains(target->exceptionKey);
			if (!ControlAllowedWhileLocked(policy, unit) && !exception) {
				return ControlError(u"locked"_q, u"Sending to this destination is unavailable while locked."_q);
			}
			if (target->hidden && !target->saved) {
				return ControlError(u"hidden"_q, u"Destination hidden by Work Mode."_q);
			}
		}
	}
	if (command.startsWith(u"posts."_q)
		&& !policy.groups[kControlPostsGroup]
		&& !ReadsPosts(command)) { // See AuthorizeControlPosts.
		return ControlError(u"capability-off"_q, u"Enable Read and change posts in Purple Settings."_q);
	}
	if (command.startsWith(u"window."_q)) {
		if (!policy.groups[0]) return ControlError(u"capability-off"_q, u"The window capability is disabled."_q);
		if ((policy.locked && command == u"window.open-music"_q)
			|| !ControlAllowedWhileLocked(policy, ControlLockUnit::Window)) return ControlError(u"locked"_q, u"Window automation is unavailable while locked."_q);
	}
	if (command == u"emoji.render"_q) {
		if (!policy.groups[4]) return ControlError(u"capability-off"_q, u"The emoji capability is disabled."_q);
		if (!ControlAllowedWhileLocked(policy, ControlLockUnit::Emoji)) return ControlError(u"locked"_q, u"Emoji automation is unavailable while locked."_q);
	}
	if (command.startsWith(u"media."_q)) {
		const auto musicLink = command == u"media.music-link"_q;
		const auto playMusicLink = command == u"media.play-music-link"_q;
		const auto info = command == u"media.now"_q || musicLink;
		if (!policy.groups[info ? 2 : 1]) {
			return ControlError(u"capability-off"_q, u"This media capability is disabled."_q);
		}
		if (policy.locked && (musicLink || playMusicLink)) {
			return ControlError(u"locked"_q, u"Unlock Purple to use a music link."_q);
		}
		const auto music = ControlAllowedWhileLocked(policy, ControlLockUnit::MusicInfo);
		const auto voice = ControlAllowedWhileLocked(policy, ControlLockUnit::VoiceInfo);
		const auto allowed = !info
			? ControlAllowedWhileLocked(policy, ControlLockUnit::MediaControl)
			: mediaKind == ControlMediaKind::Music ? music
			: mediaKind == ControlMediaKind::Voice ? voice
			: mediaKind == ControlMediaKind::Empty ? true
			: final ? music && voice : music || voice;
		if (!allowed) {
			return ControlError(u"locked"_q, u"This media capability is unavailable while locked."_q);
		}
	}
	if (command == u"lock"_q && !policy.groups[3]) {
		return ControlError(u"capability-off"_q, u"The lock capability is disabled."_q);
	}
	return {};
}

ControlResult AuthorizeControlPosts(
		const QString &command,
		const ControlPolicy &policy,
		const ControlPostTarget &target) {
	auto error = AuthorizeControlCommand(command, policy);
	if (!error.code.isEmpty()) {
		return error;
	} else if (target.publicChannel && !target.change) {
		return {};
	} else if (!policy.groups[kControlPostsGroup]) {
		return ControlError(u"capability-off"_q, u"This is not a public channel. Enable Read and change posts in Purple Settings."_q);
	}
	const auto i = policy.postChats.find(target.key);
	if (i == policy.postChats.end()) {
		return ControlError(u"not-allowed"_q, u"This chat is not in Chats agents can use in Purple Settings."_q);
	}
	const auto list = i->second.list;
	const auto approved = (list == ControlPostList::Ask) && target.approved;
	if (policy.locked && list != ControlPostList::Locked && !approved) {
		return ControlError(u"locked"_q, u"This chat is unavailable while Purple is locked."_q);
	} else if (target.change && !i->second.change) {
		return ControlError(u"read-only"_q, u"This chat is read-only for agents in Purple Settings."_q);
	} else if (list == ControlPostList::Ask && !approved) {
		return ControlError(u"approval-needed"_q, u"This chat needs approval in Purple."_q);
	}
	return {};
}

void DispatchControlRequest(
		const ControlRequest &request,
		const ControlPolicy &policy,
		const QString &build,
		const ControlWindowAdapter &windows,
		ControlReply reply,
		const ControlEmojiAdapter &emoji,
		const ControlMediaAdapter &media,
		const ControlOperationAdapter &send,
		const ControlOperationAdapter &posts) {
	if (auto error = AuthorizeControlCommand(request.command, policy)
		; !error.code.isEmpty()) {
		reply(std::move(error));
		return;
	}
	if (request.command == u"hello"_q) {
		auto groups = QJsonArray();
		for (auto i = 0; i < kControlGroupCount; ++i) {
			if (policy.enabled && policy.groups[i]) groups.append(ControlGroupName(i));
		}
		reply({ QJsonObject{
			{ u"version"_q, 1 }, { u"minor"_q, 1 }, { u"build"_q, build.left(256) },
			{ u"automation"_q, policy.enabled }, { u"groups"_q, groups },
			{ u"commands"_q, ControlCommandNames(
				policy.enabled && policy.groups[kControlSendGroup],
				policy.enabled && policy.groups[kControlPostsGroup],
				policy.enabled) },
		} });
		return;
	}
	if (request.command == u"message.send"_q) {
		if (send) {
			send(request, policy, std::move(reply));
		} else {
			reply(ControlError(u"unsupported"_q, u"Send service unavailable."_q));
		}
		return;
	}
	if (request.command.startsWith(u"posts."_q)) {
		if (posts) {
			posts(request, policy, std::move(reply));
		} else {
			reply(ControlError(u"unsupported"_q, u"Posts service unavailable."_q));
		}
		return;
	}
	if (request.command == u"ping"_q) {
		reply({ QJsonObject{ { u"pong"_q, true } } });
		return;
	}
	if (request.command == u"emoji.render"_q) {
		const auto id = ControlUnsignedArgument(request, u"id"_q);
		const auto pixels = request.arguments.contains(u"px"_q)
			? ControlIntegerArgument(request, u"px"_q) : std::optional<qint64>(kEmojiLargePixels);
		if (!id || !pixels || *pixels < 1 || *pixels > kEmojiLargePixels) {
			reply(ControlError(u"bad-request"_q, u"Expected a nonzero uint64 id and px from 1 to 512."_q));
		} else if (!emoji) {
			reply(ControlError(u"export-disabled"_q, u"Enable local emoji export in Purple Settings."_q));
		} else {
			emoji(*id, int(*pixels), request.active, std::move(reply));
		}
		return;
	}
	if (request.command == u"lock"_q) {
		if (!request.arguments.isEmpty()) {
			reply(ControlError(u"bad-request"_q, u"lock takes no arguments."_q));
		} else {
			reply(media.lock ? media.lock() : ControlError(u"not-found"_q, u"Lock service unavailable."_q));
		}
		return;
	}
	if (request.command == u"media.music-link"_q) {
		if (!request.arguments.isEmpty()) {
			reply(ControlError(u"bad-request"_q, u"music-link takes no arguments."_q));
		} else {
			reply(media.musicLink ? media.musicLink()
				: ControlError(u"not-found"_q, u"Music link service unavailable."_q));
		}
		return;
	}
	if (request.command == u"media.play-music-link"_q) {
		const auto token = request.arguments.value(u"token"_q).toString();
		if (request.arguments.size() != 1 || !IsControlMusicLinkToken(token)) {
			reply(ControlError(u"bad-request"_q, u"Expected a music link token."_q));
		} else if (media.playMusicLink) {
			media.playMusicLink(token, request.active, std::move(reply));
		} else {
			reply(ControlError(u"not-found"_q, u"Music link service unavailable."_q));
		}
		return;
	}
	if (request.command.startsWith(u"media."_q)) {
		auto type = std::optional<ControlMediaType>();
		if (request.arguments.contains(u"type"_q)) {
			const auto value = request.arguments.value(u"type"_q);
			if (!value.isString() || (value.toString() != u"music"_q && value.toString() != u"voice"_q)) {
				reply(ControlError(u"bad-request"_q, u"type must be music or voice."_q));
				return;
			}
			type = value.toString() == u"music"_q ? ControlMediaType::Music : ControlMediaType::Voice;
		}
		if (request.arguments.size() != (type ? 1 : 0)) {
			reply(ControlError(u"bad-request"_q, u"Unexpected media argument."_q));
			return;
		}
		if (request.command == u"media.now"_q) {
			const auto kind = !type ? ControlMediaKind::Unspecified
				: *type == ControlMediaType::Music ? ControlMediaKind::Music : ControlMediaKind::Voice;
			if (auto error = AuthorizeControlCommand(request.command, policy, kind)
				; !error.code.isEmpty()) {
				reply(std::move(error));
			} else if (media.now) media.now(type, request.active, [=](ControlResult result) {
				auto error = AuthorizeControlCommand(request.command, policy, result.mediaKind, true);
				reply(error.code.isEmpty() ? std::move(result) : std::move(error));
			});
			else reply(ControlError(u"not-found"_q, u"Media service unavailable."_q));
		} else if (media.control) {
			const auto action = request.command == u"media.play"_q ? ControlMediaAction::Play
				: request.command == u"media.pause"_q ? ControlMediaAction::Pause : ControlMediaAction::Toggle;
			reply(media.control(action, type));
		} else {
			reply(ControlError(u"not-found"_q, u"Media service unavailable."_q));
		}
		return;
	}
	if (request.command == u"subscribe"_q || request.command == u"unsubscribe"_q) {
		reply(ControlError(u"unsupported"_q, u"Subscriptions require a socket connection."_q));
		return;
	}

	if (request.command == u"window.open-music"_q) {
		if (!request.arguments.isEmpty()) {
			reply(ControlError(u"bad-request"_q, u"window.open-music takes no arguments."_q));
		} else if (!windows.openMusic || !windows.openMusic()) {
			reply(ControlError(u"not-found"_q, u"No active account window for Music."_q));
		} else {
			reply({ QJsonObject{ { u"opened"_q, true } } });
		}
		return;
	}
	const auto list = windows.list ? windows.list() : std::vector<ControlWindow>();
	if (list.size() > 64) {
		reply(ControlError(u"busy"_q, u"Too many windows to describe."_q));
		return;
	}
	if (request.command == u"window.list"_q) {
		auto array = QJsonArray();
		for (auto i = 0; i < list.size(); ++i) {
			array.append(QJsonObject{
				{ u"id"_q, i }, { u"title"_q, list[i].title.left(128) },
				{ u"primary"_q, list[i].primary }, { u"active"_q, list[i].active },
			});
		}
		reply({ QJsonObject{ { u"windows"_q, array } } });
		return;
	}
	auto index = qint64(0);
	if (request.command == u"window.activate"_q) {
		const auto requested = ControlIntegerArgument(request, u"index"_q);
		if (!requested) {
			reply(ControlError(u"bad-request"_q, u"index must be an integer."_q));
			return;
		}
		index = *requested;
	} else if (!list.empty()) {
		const auto active = std::find_if(list.begin(), list.end(), [](const auto &window) { return window.active; });
		index = ((active == list.end() ? 0 : active - list.begin()) + 1) % list.size();
	}
	if (index < 0 || index >= list.size() || !windows.activate || !windows.activate(int(index))) {
		reply(ControlError(u"not-found"_q, u"No such window."_q));
		return;
	}
	reply({ QJsonObject{ { u"activated"_q, index } } });
}

}
