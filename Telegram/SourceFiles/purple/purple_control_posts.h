#pragma once

#include "base/basic_types.h"
#include "purple/purple_control_commands.h"
#include "purple/purple_control_send.h"

namespace Purple {

inline constexpr auto kControlPostsPage = 100;
inline constexpr auto kControlPostsBytes = 48 * 1024;
inline constexpr auto kControlApprovalHours = 24;
inline constexpr auto kControlApprovalMaxHours = 30 * 24;

struct ControlApproval {
	QString key;
	bool change = false;
	bool locked = false;
	qint64 until = 0;

	friend inline bool operator==(
		const ControlApproval &,
		const ControlApproval &) = default;
};

struct ControlPostsArgs {
	ControlDestination chat;
	std::optional<int> account;
	std::vector<int> ids;
	QString text;
	QString search;
	ControlParseMode mode = ControlParseMode::Markdown;
	int limit = 50;
	int before = 0;
	bool withMedia = false;
};

[[nodiscard]] std::map<QString, ControlPostChat> ParseControlPostChats(
	const QByteArray &data);
[[nodiscard]] QByteArray SerializeControlPostChats(
	const std::map<QString, ControlPostChat> &chats);
[[nodiscard]] std::vector<ControlApproval> ParseControlApprovals(
	const QByteArray &data);
[[nodiscard]] QByteArray SerializeControlApprovals(
	const std::vector<ControlApproval> &approvals);

// A shorter setting also shortens the approvals already given.
[[nodiscard]] std::vector<ControlApproval> CapControlApprovals(
	std::vector<ControlApproval> approvals,
	qint64 now,
	int hours);

// Unix seconds when the approval ends, or 0 without a valid one.
// With locked set, only approvals that also cover a locked Purple count.
[[nodiscard]] qint64 ControlApprovedUntil(
	const std::vector<ControlApproval> &approvals,
	const QString &key,
	bool change,
	bool locked,
	qint64 now,
	int hours);

[[nodiscard]] std::optional<ControlPostsArgs> ParseControlPosts(
	const ControlRequest &request);

// How many leading posts fit in one reply; shortens an oversized first post.
[[nodiscard]] int FitControlPosts(QJsonArray &posts, int limitBytes);

[[nodiscard]] std::map<QString, ControlPostChat> ControlPostChats();
void SetControlPostChat(
	const QString &key,
	const std::optional<ControlPostChat> &chat);
[[nodiscard]] int ControlApprovalHours();
void SetControlApprovalHours(int hours);
[[nodiscard]] qint64 ControlPostApprovedUntil(
	const QString &key,
	bool change,
	bool locked);
void ApproveControlPosts(const QString &key, bool change, bool locked);

void AskControlPosts(
	not_null<PeerData*> peer,
	bool change,
	Fn<void(bool approved)> done);
void RunControlPosts(
	const ControlRequest &request,
	quint64 generation,
	std::function<ControlPolicy()> policy,
	ControlReply reply);

}
