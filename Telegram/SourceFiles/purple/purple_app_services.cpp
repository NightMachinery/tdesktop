/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_app_services.h"

#include "purple/purple_sync_chat_service.h"
#include "purple/purple_sync_diag.h"

#include "purple/purple_focus.h"
#include "purple/purple_emoji_export.h"
#include "purple/purple_control.h"
#include "purple/purple_archive_v2_service.h"
#include "purple/purple_archive_sqlite.h"
#include "purple/purple_call_lock.h"
#include "purple/purple_call_snapshot.h"
#include "purple/purple_config.h"
#include "purple/purple_sync_auto_service.h"
#include "purple/purple_gate.h"
#include "purple/purple_media_playback.h"
#include "purple/purple_media_seek.h"
#include "purple/purple_media_reply_adapter.h"
#include "purple/purple_memory_release.h"
#include "purple/purple_peek.h"
#include "purple/purple_peek_controls.h"
#include "purple/purple_recording_store.h"
#include "purple/purple_schedule.h"
#include "purple/purple_screentime_recorder.h"
#include "purple/purple_time_pulse.h"
#include "purple/purple_transcripts.h"
#include "purple/purple_ui_witness.h"
#include "purple/purple_voice_queue.h"
#include "rpl/lifetime.h"

namespace Purple {
namespace {

rpl::lifetime CallLockLifetime;

} // namespace

void StartAppServices() {
	StartCallAutoLockActivity(CallLockLifetime);
	SetSyncDiagSink([](const QString &line) {
		LOG(("Purple Sync: %1").arg(line));
	});
	SetArchiveSqliteFailureSink([](int code, QStringView phase) {
		LOG(("Purple Archive: SQLite failure; sqlite_code=%1 phase=%2.")
			.arg(code).arg(phase));
	});
	StartDesktopAccountRouting();
	StartFloatingRoundSizeMigration();
	StartSyncChatService();
	StartAutomaticSettingsSync();
	ArchiveV2::StartServices();
	StartMediaReplyServices();
	StartSchedule();
	StartFocusSync();
	StartScreenTime();
	TimePulse::Start();
	StartMemoryRelease();
	StartUiWitness();
	StartControlServer();
	StartEmojiExport();
	StartRecordingStore();
	StartTranscripts();
}

void FinishAppServices() {
	CallSnapshot::Finish();
	TimePulse::Finish();
	FinishMemoryRelease();
	CallLockLifetime.destroy();
}

void OnMediaPlayerStarted() {
	StartControlPlayerEvents();
	StartVoiceQueue();
	StartMediaSeek();
}

void OnScreenLockChanged(bool locked) {
	if (locked) {
		ArchiveV2::CloseViews();
		ReportLock(LockKind::Screen);
		EndPeekOnApplicationLock();
	} else {
		PeekEndedNotice();
		TriggerAutomaticSettingsSync(SyncAutoEvent::Unlock);
	}
}

void OnAppPasscodeLock() {
	ArchiveV2::CloseViews();
	ReportLock(LockKind::App);
	EndPeekOnApplicationLock();
}

void OnAppPasscodeUnlock() {
	PeekEndedNotice();
	TriggerAutomaticSettingsSync(SyncAutoEvent::Unlock);
}

} // namespace Purple
