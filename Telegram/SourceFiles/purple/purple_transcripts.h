/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Main {
class Account;
class Session;
} // namespace Main

namespace Purple {

void StartTranscripts();
void ForgetDeletedTranscripts(
	not_null<Main::Session*> session,
	PeerId peer,
	const QVector<MTPint> &ids);
void ForgetTranscriptsAtLogout(Main::Account &account);

} // namespace Purple
