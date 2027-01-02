#pragma once

#include "purple/purple_control_protocol.h"
#include "purple/purple_control_media.h"
#include <QtCore/QJsonArray>
#include <QtCore/QSet>
#include <array>
#include <map>
#include <string_view>
#include <vector>

namespace Purple {

inline constexpr auto kControlGroupCount = 7;
inline constexpr auto kControlSendGroup = 5;
inline constexpr auto kControlPostsGroup = 6;
inline constexpr auto kControlGroupDefaults = std::array{
	true, true, true, true, true, false, false,
};

enum class ControlLockUnit { Window, MediaControl, MusicInfo, VoiceInfo, Emoji, SendSaved, SendOther };
inline constexpr auto kControlLockUnitCount = 7;
inline constexpr auto kControlLockDefaults = std::array{ false, true, true, false, true, true, false };
inline constexpr auto kControlLockKeys = std::array<std::string_view, kControlLockUnitCount>{
	"automation.locked.window", "automation.locked.media.control",
	"automation.locked.media.info.music", "automation.locked.media.info.voice",
	"automation.locked.emoji", "automation.locked.send.saved",
	"automation.locked.send.other",
};

enum class ControlPostList { Ask, Unlocked, Locked };

struct ControlPostChat {
	ControlPostList list = ControlPostList::Unlocked;
	bool change = false;

	friend inline bool operator==(
		const ControlPostChat &,
		const ControlPostChat &) = default;
};

struct ControlPolicy {
	quint64 generation = 0;
	bool enabled = false;
	bool locked = false;
	std::array<bool, kControlGroupCount> groups = kControlGroupDefaults;
	std::array<bool, kControlLockUnitCount> allowLocked = kControlLockDefaults;
	QSet<QString> sendExceptions;
	std::map<QString, ControlPostChat> postChats;
};

struct ControlWindow {
	QString title;
	bool primary = false;
	bool active = false;
};

struct ControlWindowAdapter {
	std::function<std::vector<ControlWindow>()> list;
	std::function<bool(int)> activate;
	std::function<bool()> openMusic;
};

using ControlEmojiAdapter = std::function<void(
	quint64, int, std::function<bool()>, ControlReply)>;
using ControlOperationAdapter = std::function<void(
	const ControlRequest &, const ControlPolicy &, ControlReply)>;

class ControlConsent final {
public:
	[[nodiscard]] quint64 begin();
	[[nodiscard]] bool advance(quint64 token);
	[[nodiscard]] bool confirm(quint64 token);
	void cancel(quint64 token);
	void invalidate();

private:
	quint64 _token = 0;
	int _stage = 0;

};

[[nodiscard]] QString ControlGroupName(int index);
[[nodiscard]] QJsonArray ControlCommandNames(
	bool sendEnabled = false,
	bool postsEnabled = false,
	bool readEnabled = false);
[[nodiscard]] bool ControlAllowedWhileLocked(
	const ControlPolicy &policy,
	ControlLockUnit unit);
[[nodiscard]] ControlResult AuthorizeControlCommand(
	const QString &command,
	const ControlPolicy &policy,
	ControlMediaKind mediaKind = ControlMediaKind::Unspecified,
	bool final = false,
	const std::optional<ControlSendTarget> &target = {});
[[nodiscard]] ControlResult AuthorizeControlPosts(
	const QString &command,
	const ControlPolicy &policy,
	const ControlPostTarget &target);
void DispatchControlRequest(
	const ControlRequest &request,
	const ControlPolicy &policy,
	const QString &build,
	const ControlWindowAdapter &windows,
	ControlReply reply,
	const ControlEmojiAdapter &emoji = {},
	const ControlMediaAdapter &media = {},
	const ControlOperationAdapter &send = {},
	const ControlOperationAdapter &posts = {});

}
