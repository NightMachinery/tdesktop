#include "purple/purple_keys.h"
#include "purple/purple_archive_v2_boxes.h"
#include "purple/purple_archive_v2_service.h"
#include "purple/purple_settings_customize.h"

#include "base/event_filter.h"
#include "base/weak_ptr.h"
#include "boxes/keys_legend.h"
#include "boxes/peers/edit_forum_topic_box.h"
#include "calls/calls_box_controller.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/shortcuts.h"
#include "data/data_channel.h"
#include "calls/calls_instance.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_folder.h"
#include "data/data_changes.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_inner_widget.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "dialogs/dialogs_widget.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_widget.h"
#include "history/view/controls/history_view_compose_controls.h"
#include "history/view/history_view_chat_section.h"
#include "history/view/history_view_list_widget.h"
#include "history/history_inner_widget.h"
#include "history/view/history_view_pinned_section.h"
#include "history/view/history_view_scheduled_section.h"
#include "info/downloads/info_downloads_widget.h"
#include "info/info_controller.h"
#include "info/info_memento.h"
#include "lang/lang_keys.h"
#include "logs.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "media/player/media_player_instance.h"
#include "menu/menu_mark_as_read.h"
#include "purple/purple_call_snapshot.h"
#include "purple/purple_call_snapshot_input.h"
#include "purple/purple_chat_background.h"
#include "purple/purple_chat_palette.h"
#include "purple/purple_config.h"
#include "purple/purple_control_posts_ui.h"
#include "purple/purple_diagnostics_ui.h"
#include "purple/purple_time_pulse.h"
#include "purple/purple_exact_search.h"
#include "purple/purple_folder_strip.h"
#include "purple/purple_gate.h"
#include "purple/purple_hint_hydra.h"
#include "purple/purple_key_repeat.h"
#include "purple/purple_kill_backward.h"
#include "purple/purple_key_scroll.h"
#include "purple/purple_keys_mx.h"
#include "purple/purple_keys_ui.h"
#include "purple/purple_keys_unread.h"
#include "purple/purple_keys_work_mode.h"
#include "purple/purple_keys_zen.h"
#include "purple/purple_list_filter_keys.h"
#include "purple/purple_message_hints.h"
#include "purple/purple_music_section.h"
#include "purple/purple_music_widgets.h"
#include "purple/purple_chat_music.h"
#include "purple/purple_delete_mine.h"
#include "purple/purple_playlist_song_list.h"
#include "purple/purple_notices.h"
#include "purple/purple_peek.h"
#include "purple/purple_peek_controls.h"
#include "purple/purple_picker.h"
#include "purple/purple_playlists_box.h"
#include "purple/purple_privacy_screen.h"
#include "settings/settings_builder.h"
#include "settings/settings_key_navigation.h"
#include "storage/storage_shared_media.h"
#include "test/test_purple_notices.h"
#include "ui/abstract_button.h"
#include "ui/boxes/confirm_box.h"
#include "ui/controls/send_button.h"
#include "ui/layers/layer_widget.h"
#include "ui/screen_reader_mode.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/slide_wrap.h"
#include "window/section_widget.h"
#include "window/themes/window_theme.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_settings.h"

#include <edn.h>

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtGui/QCursor>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QTextBlock>
#include <QtGui/QTextLayout>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QAbstractScrollArea>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QTextEdit>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPlainTextEdit>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <type_traits>

#ifdef Q_OS_MAC
#include <Carbon/Carbon.h>
#endif // Q_OS_MAC

namespace Purple {

class KeyboardAttachment final {
public:
	struct ComposerGeometry {
		Ui::InputField *field = nullptr;
		Ui::SendButton *send = nullptr;
		int placeholderInset = 0;
		int iconWidth = 0;
	};

	static ComposerGeometry Geometry(QWidget *section) {
		if (const auto history = dynamic_cast<HistoryWidget*>(section)) {
			return {
				.field = history->_field.get(),
				.send = history->_send.get(),
				.placeholderInset = st::historyComposeField.placeholderMargins.left(),
				.iconWidth = st::historySend.recordSize.width(),
			};
		} else if (const auto chat = dynamic_cast<HistoryView::ChatWidget*>(section)) {
			return Geometry(chat->_composeControls.get());
		} else if (const auto scheduled = dynamic_cast<HistoryView::ScheduledWidget*>(section)) {
			return Geometry(scheduled->_composeControls.get());
		}
		return {};
	}

	static bool ScrollAnimating(const HistoryWidget *history) {
		return history && (history->_scrollToAnimation.animating() || history->_itemsRevealHeight);
	}

	static QTextEdit *Composer(QWidget *widget) {
		for (auto parent = widget; parent; parent = parent->parentWidget()) {
			auto field = static_cast<Ui::InputField*>(nullptr);
			if (const auto history = dynamic_cast<HistoryWidget*>(parent)) {
				field = history->_field.get();
			} else if (const auto chat = dynamic_cast<HistoryView::ChatWidget*>(parent)) {
				field = chat->_composeControls ? chat->_composeControls->fieldForMention() : nullptr;
			} else if (const auto scheduled = dynamic_cast<HistoryView::ScheduledWidget*>(parent)) {
				field = scheduled->_composeControls ? scheduled->_composeControls->fieldForMention() : nullptr;
			} else {
				continue;
			}
			const auto edit = field ? field->rawTextEdit().get() : nullptr;
			return edit && (edit == widget || edit->isAncestorOf(widget)) ? edit : nullptr;
		}
		return nullptr;
	}

	template <typename Widget>
	static Fn<void()> From(Widget *widget) {
		if (!CanAttach(widget)) return {};
		return [widget = QPointer(widget)] {
			if (!widget || !CanAttach(widget.data())) return;
			if constexpr (std::is_same_v<Widget, HistoryView::ScheduledWidget>) {
				widget->chooseAttach();
			} else {
				widget->chooseAttach(std::nullopt);
			}
		};
	}

private:
	static ComposerGeometry Geometry(HistoryView::ComposeControls *controls) {
		if (!controls) {
			return {};
		}
		return {
			.field = controls->_field.get(),
			.send = controls->_send.get(),
			.placeholderInset = controls->_st.field.placeholderMargins.left(),
			.iconWidth = controls->_st.send.recordSize.width(),
		};
	}

	static bool ButtonAvailable(Ui::IconButton *button) {
		return button
			&& button->isVisible()
			&& button->isEnabled()
			&& !button->isDisabled();
	}

	static bool CanAttach(HistoryWidget *widget) {
		return widget->_canSendMessages && ButtonAvailable(widget->_attachToggle.data());
	}

	static bool CanAttach(HistoryView::ChatWidget *widget) {
		return widget->_canSendMessages && SectionAvailable(widget);
	}

	static bool CanAttach(HistoryView::ScheduledWidget *widget) {
		return SectionAvailable(widget);
	}

	template <typename Widget>
	static bool SectionAvailable(Widget *widget) {
		return !widget->_choosingAttach && widget->_composeControls
			&& ButtonAvailable(widget->_composeControls->_attachToggle);
	}
};

class ModalStatusLayout {
public:
	[[nodiscard]] ModalUi::StatusColumns measure(
			not_null<MainWindow*> window) {
		const auto main = window->sessionContent();
		const auto body = window->bodyWidget();
		if (!main || !main->width()) {
			_field = nullptr;
			_send = nullptr;
			return {};
		}
		const auto mapped = [&](QWidget *widget) {
			return QRect(widget->mapTo(body, QPoint(0, 0)).x(), 0, widget->width(), 1);
		};
		const auto visible = [&](QWidget *widget) {
			return (widget && !widget->isHidden()) ? mapped(widget) : QRect();
		};
		const auto content = mapped(main);
		const auto rail = (content.left() > 0)
			? QRect(0, 0, content.left(), 1)
			: QRect(content.right() + 1, 0, body->width() - content.width(), 1);
		const auto section = main->_mainSection
			? static_cast<QWidget*>(main->_mainSection.data())
			: static_cast<QWidget*>(main->_history.get());
		const auto chat = visible(section);
		const auto dialogs = visible(main->_dialogs.get());
		const auto info = visible(main->_thirdSection.data());
		const auto rtl = style::RightToLeft();
		const auto composer = KeyboardAttachment::Geometry(section);
		_field = composer.field;
		_send = composer.send;
		auto leading = std::optional<int>();
		auto trailing = std::optional<int>();
		if (!chat.isEmpty() && _field && _field->isVisibleTo(main)) {
			const auto field = mapped(_field);
			leading = (rtl ? chat.right() - field.right() : field.left() - chat.left())
				+ composer.field->fullTextMargins().left() + composer.placeholderInset;
		}
		if (!chat.isEmpty() && _send && _send->isVisibleTo(main)) {
			const auto send = mapped(_send);
			trailing = (rtl ? send.left() - chat.left() : chat.right() - send.right())
				+ std::max(0, (send.width() - composer.iconWidth) / 2);
		}
		const auto controller = main->_controller;
		const auto &dialogStyle = controller->shownForum().current()
			? st::forumTopicRow : st::defaultDialogRow;
		return {
			.rail = rail,
			.dialogs = dialogs,
			.chat = chat,
			.info = info,
			.dialogsDivider = dialogs.isEmpty() ? QRect() : visible(main->_sideShadow.get()),
			.infoDivider = info.isEmpty() ? QRect() : visible(main->_thirdShadow.data()),
			.dialogsLeadingInset = dialogStyle.padding.left(),
			.chatLeadingInset = leading,
			.chatTrailingInset = trailing,
		};
	}

	[[nodiscard]] bool tracks(const QWidget *widget) const {
		return widget == _field || widget == _send;
	}

private:
	QPointer<QWidget> _field;
	QPointer<QWidget> _send;

};

namespace {

constexpr auto kEnabledPref = "purple-modal-keys-enabled";
constexpr auto kStockMxPref = "purple-mx-shortcut-in-stock-mode";
constexpr auto kWhichKeyDelay = 280;
constexpr auto kFeedbackDurationMs = 3500;
constexpr auto kMaxCount = 200;
constexpr auto kLineScrollPx = 84;

struct ScrollReadout {
	int top = 0;
	int maximum = 0;
};

struct ScrollPress {
	int physical = 0;
	bool repeat = false;
	bool boostable = false;
	bool shifted = false;
};

enum class ScrollStyle { Step, Continuous };

void ScrollTo(QWidget *view, int top) {
	if (const auto elastic = dynamic_cast<Ui::ElasticScroll*>(view)) {
		elastic->scrollToY(top);
	} else if (const auto scroll = dynamic_cast<Ui::ScrollArea*>(view)) {
		scroll->scrollToY(top);
	} else {
		static_cast<QAbstractScrollArea*>(view)->verticalScrollBar()->setValue(top);
	}
}
#ifdef Q_OS_MAC
constexpr auto kCtrl = Qt::MetaModifier;
constexpr auto kSuper = Qt::ControlModifier;
#else
constexpr auto kCtrl = Qt::ControlModifier;
constexpr auto kSuper = Qt::MetaModifier;
#endif // Q_OS_MAC

rpl::event_stream<bool> EnabledChanges;
rpl::event_stream<bool> StockMxChanges;
rpl::event_stream<> KeymapChanges;

bool Enabled() {
	return Core::App().settings().readPref<bool>(kEnabledPref);
}

void SetEnabled(bool enabled) {
	if (enabled != Enabled()) {
		Core::App().settings().writePref<bool>(kEnabledPref, enabled);
		EnabledChanges.fire_copy(enabled);
	}
}

int ModalKey(const QKeyEvent &event) {
	const auto logical = (event.key() == Qt::Key_Enter)
		? Qt::Key_Return
		: event.key();
#ifdef Q_OS_MAC
	const auto modifiers = event.modifiers();
	if (!event.timestamp()) {
		return logical;
	}
	constexpr auto letters = std::to_array<quint32>({
		kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E,
		kVK_ANSI_F, kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J,
		kVK_ANSI_K, kVK_ANSI_L, kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O,
		kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R, kVK_ANSI_S, kVK_ANSI_T,
		kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X, kVK_ANSI_Y,
		kVK_ANSI_Z,
	});
	constexpr auto digits = std::to_array<quint32>({
		kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
		kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9,
	});
	const auto native = event.nativeVirtualKey();
	auto physical = logical;
	if (const auto letter = ranges::find(letters, native);
		letter != end(letters)) {
		physical = Qt::Key_A + (letter - begin(letters));
	} else if (const auto digit = ranges::find(digits, native);
		digit != end(digits)) {
		physical = Qt::Key_0 + (digit - begin(digits));
	} else if (native == kVK_ANSI_LeftBracket) {
		physical = Qt::Key_BracketLeft;
	} else if (native == kVK_ANSI_RightBracket) {
		physical = Qt::Key_BracketRight;
	} else if (native == kVK_ANSI_Comma) {
		physical = modifiers.testFlag(Qt::ShiftModifier)
			? Qt::Key_Less
			: Qt::Key_Comma;
	} else if (native == kVK_ANSI_Semicolon) {
		physical = modifiers.testFlag(Qt::ShiftModifier)
			? Qt::Key_Colon
			: Qt::Key_Semicolon;
	} else if (native == kVK_ANSI_Slash) {
		physical = modifiers.testFlag(Qt::ShiftModifier)
			? Qt::Key_Question
			: Qt::Key_Slash;
	}
	if (physical != logical) {
		// macOS Option mutates letters into symbols (Option-x -> ≈) even on US layouts.
		if (modifiers.testFlag(Qt::AltModifier)) {
			return physical;
		}
		if (const auto layout = TISCopyCurrentKeyboardLayoutInputSource()) {
			const auto nonAscii = (TISGetInputSourceProperty(
				layout,
				kTISPropertyInputSourceIsASCIICapable) == kCFBooleanFalse);
			CFRelease(layout);
			if (nonAscii) {
				return physical;
			}
		}
	}
#endif // Q_OS_MAC
	return logical;
}

enum class Action {
	EnterNormalMode,
	EnterInsertMode,
	ModalInputToggle,
	Backgrounds,
	ToggleNightMode,
	MoveUp,
	MoveDown,
	PreviousChat,
	NextChat,
	OpenChat,
	ChatPalette,
	RecentChatPalette,
	UnreadBuffer,
	ToggleZenMode,
	ToggleZenChats,
	TogglePrivacyScreen,
	Peek,
	WorkMode,
	QuickPeek,
	EndPeek,
	TopicPalette,
	TopicUnreadPalette,
	TopicNext,
	TopicPrevious,
	TopicNextUnread,
	TopicLast,
	TopicCreate,
	TopicParent,
	PreviousFolder,
	NextFolder,
	SelectMessage,
	CopyMessage,
	MessageMenu,
	CopyMessageLink,
	CopyMessageUrl,
	OpenMessageUrl,
	WindowHint,
	WindowHintMenu,
	ReplyToMessage,
	EditMessage,
	Search,
	OpenMainMenu,
	OpenSettings,
	CustomizeSettings,
	PreviewTimePulse,
	AgentChats,
	LogExport,
	LogClear,
	OpenSavedMessages,
	OpenArchive,
	ArchiveHistory,
	ArchiveDeleted,
	ArchiveStorage,
	OpenContacts,
	OpenCalls,
	CallSnapshotSave,
	CallSnapshotCopy,
	OpenDownloads,
	NewGroup,
	NewChannel,
	AddContact,
	OpenScheduled,
	OpenMusic,
	MusicFirstTrack,
	MusicMarkTrack,
	MusicRangeMark,
	MusicMarkPage,
	MusicToggleTiles,
	MusicForwardTracks,
	MusicGoToMessage,
	MusicAddToPlaylist,
	MusicQueueTracks,
	MusicCopyMessageLink,
	MusicTrackMenu,
	MusicExcludeChat,
	MusicExcludedChats,
	MusicToggleLiked,
	OpenPlaylists,
	OpenChatInfo,
	OpenChatMedia,
	OpenChatMusic,
	OpenChatFiles,
	OpenChatLinks,
	OpenChatVoice,
	OpenChatGifs,
	OpenChatPolls,
	OpenPinnedMessages,
	AttachFiles,
	OpenChatMenu,
	DeleteMine,
	CancelDeleteMine,
	PreviewChat,
	TogglePlayback,
	StopPlayback,
	PreviousTrack,
	NextTrack,
	SeekBackward,
	SeekForward,
	Account1,
	Account2,
	Account3,
	Account4,
	Account5,
	Account6,
	FocusChats,
	FocusConversation,
	FocusOtherPane,
	HistoryHalfUp,
	HistoryHalfDown,
	OlderMessagesPage,
	NewerMessagesPage,
	LatestMessages,
	UnreadMessages,
	OpenHistoryCalendar,
	Cheatsheet,
	Help,
	Run,
	DescribeChord,
	DescribeCommand,
	NoticeHistory,
	StockShortcuts,
	ReloadKeymap,
	KillWordBackward,
};

using ChatMediaType = Storage::SharedMediaType;
using RepeatPolicy = KeyRepeat::Policy;

struct Command {
	Action action;
	const char *id;
	const char *category;
	const char *need;
	const char *aliases;
	QString (*label)();
	RepeatPolicy repeat = RepeatPolicy::Never;
	ChatMediaType mediaType = ChatMediaType::kCount;
};

const Command kCommands[] = {
	{ Action::EnterNormalMode, "enter-normal-mode", "mode", "",
		"command navigation escape vim",
		[] { return tr::lng_purple_keys_normal(tr::now); } },
	{ Action::EnterInsertMode, "enter-insert-mode", "mode", "",
		"type write compose editing",
		[] { return tr::lng_purple_keys_insert(tr::now); } },
	{ Action::ModalInputToggle, "modal-input-toggle", "mode", "",
		"vim evil keyboard shortcuts enable disable",
		[] { return tr::lng_purple_keys_toggle_modal_input(tr::now); } },
	{ Action::Backgrounds, "chat-backgrounds-visibility-toggle", "toggle", "",
		"wallpaper plain background artwork",
		[] { return tr::lng_purple_keys_backgrounds(tr::now); } },
	{ Action::ToggleNightMode, "toggle-night-mode", "toggle", "",
		"dark light appearance theme",
		[] { return tr::lng_menu_night_mode(tr::now); } },
	{ Action::MoveUp, "move-up", "navigate", "Needs chat list or scrollable conversation",
		"scroll backward previous above",
		[] { return u"Move or scroll up"_q; }, RepeatPolicy::SameTarget },
	{ Action::MoveDown, "move-down", "navigate", "Needs chat list or scrollable conversation",
		"scroll forward next below",
		[] { return u"Move or scroll down"_q; }, RepeatPolicy::SameTarget },
	{ Action::PreviousChat, "chat-cursor-previous", "chats", "Needs chat list visible",
		"previous conversation cursor up",
		[] { return tr::lng_purple_keys_chat_previous(tr::now); }, RepeatPolicy::ChatNavigation },
	{ Action::NextChat, "chat-cursor-next", "chats", "Needs chat list visible",
		"next conversation cursor down",
		[] { return tr::lng_purple_keys_chat_next(tr::now); }, RepeatPolicy::ChatNavigation },
	{ Action::OpenChat, "chat-cursor-open", "chats", "J/K to pick a chat first",
		"visit conversation enter selected",
		[] { return tr::lng_purple_keys_chat_open(tr::now); } },
	{ Action::ChatPalette, "chat-palette", "chats", "",
		"switch jump find conversation buffers",
		[] { return tr::lng_purple_chat_palette(tr::now); } },
	{ Action::RecentChatPalette, "recent-chat-palette", "chats", "",
		"last visited switch buffer history",
		[] { return u"Switch to a recently viewed chat"_q; } },
	{ Action::UnreadBuffer, "unread-chats-buffer", "chats", "",
		"ibuffer missed conversations notifications",
		[] { return u"Unread unmuted chats (iBuffer)"_q; } },
	{ Action::ToggleZenMode, "toggle-chat-zen-mode", "window", "",
		"fullscreen maximize distraction focus",
		[] { return u"Toggle Zen fullscreen chat"_q; } },
	{ Action::ToggleZenChats, "toggle-zen-chat-list", "window", "Needs Zen fullscreen chat",
		"show hide sidebar dialogs conversation list",
		[] { return u"Toggle Zen chat list"_q; } },
	{ Action::TogglePrivacyScreen, "toggle-privacy-screen", "toggle", "",
		"clock cover hide screen lock",
		[] { return u"Toggle privacy screen"_q; } },
	{ Action::Peek, "peek", "work mode", "Needs Work Mode",
		"peak reveal hidden chats choose duration timer",
		[] { return tr::lng_purple_keys_peek(tr::now); } },
	{ Action::WorkMode, "work-mode", "work mode", "Needs an active account",
		"preset switch focus normal",
		[] { return tr::lng_purple_keys_work_mode(tr::now); } },
	{ Action::QuickPeek, "quick-peek", "work mode", "Needs Work Mode",
		"peak toggle shortcut hotkey reveal hidden chats",
		[] { return tr::lng_purple_keys_quick_peek(tr::now); } },
	{ Action::EndPeek, "end-peek", "work mode", "Needs a running or pending Peek",
		"peak stop cancel abort hide chats",
		[] { return tr::lng_purple_keys_end_peek(tr::now); } },
	{ Action::TopicPalette, "topic-palette", "topics", "Needs a forum group or threaded bot",
		"thread forum switch picker",
		[] { return u"Switch topic"_q; } },
	{ Action::TopicUnreadPalette, "topic-unread-palette", "topics", "Needs a forum group or threaded bot",
		"unread thread forum picker",
		[] { return u"Switch unread topic"_q; } },
	{ Action::TopicNext, "topic-next", "topics", "Needs a forum group or threaded bot",
		"thread forum forward next",
		[] { return u"Next topic"_q; }, RepeatPolicy::Count },
	{ Action::TopicPrevious, "topic-previous", "topics", "Needs a forum group or threaded bot",
		"thread forum backward previous",
		[] { return u"Previous topic"_q; }, RepeatPolicy::Count },
	{ Action::TopicNextUnread, "topic-next-unread", "topics", "Needs a forum group or threaded bot",
		"thread forum unread jump",
		[] { return u"Next unread topic"_q; } },
	{ Action::TopicLast, "topic-last", "topics", "Needs a previous topic in this forum",
		"thread forum return back",
		[] { return u"Last viewed topic"_q; } },
	{ Action::TopicCreate, "topic-create", "topics", "Needs a forum where you can create topics or a threaded bot",
		"new thread forum compose",
		[] { return u"New topic or bot message"_q; } },
	{ Action::TopicParent, "topic-parent", "topics", "Needs a forum group or threaded bot",
		"thread forum back list",
		[] { return u"Show forum topic list"_q; } },
	{ Action::PreviousFolder, "folder-previous", "chats", "Folders are available in the main chat list",
		"tab filter previous left",
		[] { return tr::lng_purple_keys_folder_previous(tr::now); }, RepeatPolicy::FolderNavigation },
	{ Action::NextFolder, "folder-next", "chats", "Folders are available in the main chat list",
		"tab filter next right",
		[] { return tr::lng_purple_keys_folder_next(tr::now); }, RepeatPolicy::FolderNavigation },
	{ Action::SelectMessage, "message-hint-select", "messages", "Needs visible messages",
		"mark pick visible bubble hints",
		[] { return tr::lng_purple_keys_message_select(tr::now); } },
	{ Action::CopyMessage, "message-hint-copy-text", "yank", "Needs visible messages",
		"yank clipboard bubble contents",
		[] { return tr::lng_purple_keys_message_copy(tr::now); } },
	{ Action::Search, "search-messages", "search", "Unavailable in scheduled messages",
		"find lookup filter conversation",
		[] { return tr::lng_shortcuts_search(tr::now); } },
	{ Action::OpenMainMenu, "open-main-menu", "open", "",
		"hamburger drawer account sidebar",
		[] { return tr::lng_main_menu(tr::now); } },
	{ Action::OpenSettings, "open-settings", "open", "",
		"preferences configuration options",
		[] { return tr::lng_menu_settings(tr::now); } },
	{ Action::CustomizeSettings, "customize-settings", "files", "Needs an unlocked account window",
		"config editor toml preferences work mode",
		[] { return u"Customize Purple settings"_q; } },
	{ Action::PreviewTimePulse, "preview-time-pulse", "open", "Needs an unlocked account window",
		"time reminder active use glow appearance",
		[] { return tr::lng_purple_time_pulse_preview(tr::now); } },
	{ Action::AgentChats, "agent-chats", "open", "Needs an unlocked account window",
		"local automation agents posts read edit delete approval locked settings",
		[] { return tr::lng_purple_control_posts_chats(tr::now); } },
	{ Action::LogExport, "log-export", "files", "Needs an unlocked account window",
		"diagnostics troubleshoot support download",
		[] { return u"Export Purple diagnostics"_q; } },
	{ Action::LogClear, "log-clear", "files", "Needs an unlocked account window",
		"diagnostics delete reset history",
		[] { return u"Clear Purple diagnostics"_q; } },
	{ Action::OpenSavedMessages, "open-saved-messages", "open", "",
		"bookmark notes self favorites",
		[] { return tr::lng_saved_messages(tr::now); } },
	{ Action::OpenArchive, "open-archived-chats", "open", "",
		"hidden inbox archived conversations",
		[] { return tr::lng_shortcuts_archive(tr::now); } },
	{ Action::ArchiveHistory, "archive-history", "open", "Needs an open chat",
		"local retained history edited versions",
		[] { return tr::lng_purple_archive_history(tr::now); } },
	{ Action::ArchiveDeleted, "archive-deleted", "open", "Needs an unlocked account window",
		"local retained deleted consumed expired messages",
		[] { return tr::lng_purple_archive_deleted(tr::now); } },
	{ Action::ArchiveStorage, "archive-storage", "open", "Needs an unlocked account window",
		"local disk allowance encryption size",
		[] { return tr::lng_purple_archive_v2_storage(tr::now); } },
	{ Action::OpenContacts, "open-contacts", "open", "",
		"people address book friends",
		[] { return tr::lng_shortcuts_contacts(tr::now); } },
	{ Action::CallSnapshotSave, "call-snapshot", "calls", "Needs a call with video",
		"screenshot collage cameras photo save",
		[] { return tr::lng_purple_call_snapshot_save(tr::now); } },
	{ Action::CallSnapshotCopy, "call-snapshot-copy", "calls", "Needs a call with video",
		"screenshot collage cameras photo clipboard yank",
		[] { return tr::lng_purple_call_snapshot_copy(tr::now); } },
	{ Action::OpenCalls, "open-calls", "open", "Unavailable in support mode",
		"phone recent video voice history",
		[] { return tr::lng_menu_calls(tr::now); } },
	{ Action::OpenDownloads, "open-downloads", "open", "",
		"transfers downloaded attachments",
		[] { return tr::lng_downloads_section(tr::now); } },
	{ Action::NewGroup, "new-group", "new", "Unavailable in support mode",
		"create conversation chat members",
		[] { return tr::lng_create_group_title(tr::now); } },
	{ Action::NewChannel, "new-channel", "new", "Unavailable in support mode",
		"create broadcast feed",
		[] { return tr::lng_create_channel_title(tr::now); } },
	{ Action::AddContact, "add-contact", "new", "",
		"new person phone address book",
		[] { return tr::lng_profile_add_contact(tr::now); } },
	{ Action::OpenScheduled, "open-scheduled-messages", "chat", "Needs an open chat",
		"queue delayed future timed posts",
		[] { return tr::lng_scheduled_messages(tr::now); } },
	{ Action::OpenMusic, "open-music", "playback", "",
		"audio library songs tracks",
		[] { return tr::lng_purple_music_title(tr::now); } },
	{ Action::MusicFirstTrack, "music-first-track", "playback", "Needs Music",
		"top start first song",
		[] { return u"First track"_q; } },
	{ Action::MusicMarkTrack, "music-mark-track", "playback", "Needs Music",
		"select current song",
		[] { return u"Mark track"_q; } },
	{ Action::MusicRangeMark, "music-mark-range", "playback", "Needs Music",
		"select contiguous songs",
		[] { return u"Mark range of tracks"_q; } },
	{ Action::MusicMarkPage, "music-mark-page", "playback", "Needs Music",
		"select all visible songs",
		[] { return u"Mark visible tracks"_q; } },
	{ Action::MusicToggleTiles, "music-toggle-view", "playback", "Needs Music",
		"grid tiles list layout",
		[] { return u"Toggle Music List or Tiles"_q; } },
	{ Action::MusicForwardTracks, "music-forward-tracks", "playback", "Needs Music",
		"send share songs",
		[] { return tr::lng_context_forward_msg(tr::now); } },
	{ Action::MusicGoToMessage, "music-go-to-message", "playback", "Needs Music",
		"jump source history",
		[] { return tr::lng_context_to_msg(tr::now); } },
	{ Action::MusicAddToPlaylist, "music-add-to-playlist", "playback", "Needs Music",
		"save songs collection",
		[] { return tr::lng_purple_playlists_add(tr::now); } },
	{ Action::MusicQueueTracks, "music-queue-tracks", "playback", "Needs Music",
		"play later enqueue",
		[] { return u"Add tracks to queue"_q; } },
	{ Action::MusicCopyMessageLink, "music-copy-message-link", "playback", "Needs Music",
		"copy address source song",
		[] { return tr::lng_context_copy_link(tr::now); } },
	{ Action::MusicExcludeChat, "music-exclude-chat", "playback", "Needs Music",
		"hide skip remove source chat channel",
		[] { return tr::lng_purple_music_exclude_chat_command(tr::now); } },
	{ Action::MusicExcludedChats, "music-excluded-chats", "playback", "Needs Music",
		"include restore hidden skipped source chats",
		[] { return tr::lng_purple_music_excluded_title(tr::now); } },
	{ Action::MusicToggleLiked, "music-toggle-liked", "playback", "Needs a playing or selected track",
		"like unlike heart favorite love song",
		[] { return tr::lng_purple_liked_toggle(tr::now); } },
	{ Action::MusicTrackMenu, "music-track-menu", "playback", "Needs Music",
		"context options song",
		[] { return u"Track actions"_q; } },
	{ Action::OpenPlaylists, "open-playlists", "playback", "",
		"queue collections music songs",
		[] { return tr::lng_purple_playlists_title(tr::now); } },
	{ Action::OpenChatInfo, "open-chat-info", "chat", "Needs an open chat",
		"details profile members about",
		[] { return tr::lng_purple_keys_chat_info(tr::now); } },
	{ Action::OpenChatMedia, "open-chat-media", "chat media", "Needs an open chat",
		"gallery pictures photos videos",
		[] { return tr::lng_media_type_media(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::PhotoVideo },
	{ Action::OpenChatMusic, "open-chat-music", "chat media", "Needs an open chat",
		"songs audio tracks shared",
		[] { return tr::lng_purple_keys_chat_music(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::MusicFile },
	{ Action::OpenChatFiles, "open-chat-files", "chat media", "Needs an open chat",
		"documents attachments shared",
		[] { return tr::lng_media_type_files(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::File },
	{ Action::OpenChatLinks, "open-chat-links", "chat media", "Needs an open chat",
		"URLs websites browser shared",
		[] { return tr::lng_media_type_links(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::Link },
	{ Action::OpenChatVoice, "open-chat-voice", "chat media", "Needs an open chat",
		"audio messages video notes recordings",
		[] { return tr::lng_media_type_audios(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::RoundVoiceFile },
	{ Action::OpenChatGifs, "open-chat-gifs", "chat media", "Needs an open chat",
		"animations images shared",
		[] { return tr::lng_media_type_gifs(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::GIF },
	{ Action::OpenChatPolls, "open-chat-polls", "chat media", "Needs an open chat",
		"votes surveys questions shared",
		[] { return tr::lng_media_type_polls(tr::now); }, RepeatPolicy::Never,
		ChatMediaType::Poll },
	{ Action::OpenPinnedMessages, "open-pinned-messages", "chat", "Needs an open chat",
		"bookmarks important sticky posts",
		[] { return tr::lng_settings_events_pinned(tr::now); } },
	{ Action::AttachFiles, "attach-files", "chat", "Needs a chat you can send files to",
		"send upload add document photo",
		[] { return tr::lng_attach(tr::now); } },
	{ Action::OpenChatMenu, "open-chat-menu", "chat", "Needs chat list or open chat",
		"options actions context conversation",
		[] { return tr::lng_shortcuts_show_chat_menu(tr::now); } },
	{ Action::DeleteMine, "delete-my-messages", "chat", "Needs an open group",
		"purge own group messages date range for everyone",
		[] { return tr::lng_purple_delete_mine_title(tr::now); } },
	{ Action::CancelDeleteMine, "cancel-deletion", "chat", "Needs an active deletion",
		"stop deleting messages progress",
		[] { return tr::lng_purple_delete_mine_cancel(tr::now); } },
	{ Action::PreviewChat, "preview-chat", "chats", "J/K to pick a chat first",
		"peek quick view conversation",
		[] { return tr::lng_shortcuts_show_chat_preview(tr::now); } },
	{ Action::MessageMenu, "message-hint-menu", "messages", "Needs visible messages",
		"context options actions popup bubble",
		[] { return tr::lng_purple_keys_message_menu(tr::now); } },
	{ Action::TogglePlayback, "playback-toggle", "music playback", "Needs active audio in this account",
		"music audio song play pause resume",
		[] { return tr::lng_shortcuts_media_play_pause(tr::now); } },
	{ Action::StopPlayback, "playback-stop", "playback", "Needs active audio in this account",
		"music audio song end stop",
		[] { return tr::lng_shortcuts_media_stop(tr::now); } },
	{ Action::PreviousTrack, "playback-previous-track", "playback", "Needs active audio in this account",
		"music audio song back skip previous",
		[] { return tr::lng_shortcuts_media_previous(tr::now); } },
	{ Action::NextTrack, "playback-next-track", "playback", "Needs active audio in this account",
		"music audio song forward skip next",
		[] { return tr::lng_shortcuts_media_next(tr::now); } },
	{ Action::SeekBackward, "playback-seek-backward", "playback", "Needs active audio in this account",
		"music audio rewind back position",
		[] { return tr::lng_purple_shortcuts_seek_backward(tr::now); }, RepeatPolicy::SameTarget },
	{ Action::SeekForward, "playback-seek-forward", "playback", "Needs active audio in this account",
		"music audio fast forward position",
		[] { return tr::lng_purple_shortcuts_seek_forward(tr::now); }, RepeatPolicy::SameTarget },
	{ Action::Account1, "switch-account-1", "accounts", "Needs a signed-in 1st account",
		"profile login identity first",
		[] { return tr::lng_shortcuts_show_account_n(
			tr::now, lt_index, QString::number(1)); } },
	{ Action::Account2, "switch-account-2", "accounts", "Needs a signed-in 2nd account",
		"profile login identity second",
		[] { return tr::lng_shortcuts_show_account_n(
			tr::now, lt_index, QString::number(2)); } },
	{ Action::Account3, "switch-account-3", "accounts", "Needs a signed-in 3rd account",
		"profile login identity third",
		[] { return tr::lng_shortcuts_show_account_n(
			tr::now, lt_index, QString::number(3)); } },
	{ Action::Account4, "switch-account-4", "accounts", "Needs a signed-in 4th account",
		"profile login identity fourth",
		[] { return tr::lng_shortcuts_show_account_n(
			tr::now, lt_index, QString::number(4)); } },
	{ Action::Account5, "switch-account-5", "accounts", "Needs a signed-in 5th account",
		"profile login identity fifth",
		[] { return tr::lng_shortcuts_show_account_n(
			tr::now, lt_index, QString::number(5)); } },
	{ Action::Account6, "switch-account-6", "accounts", "Needs a signed-in 6th account",
		"profile login identity sixth",
		[] { return tr::lng_shortcuts_show_account_n(
			tr::now, lt_index, QString::number(6)); } },
	{ Action::FocusChats, "focus-chat-list", "window", "Needs chat list visible",
		"sidebar dialogs channel list left",
		[] { return tr::lng_purple_keys_focus_chats(tr::now); } },
	{ Action::FocusConversation, "focus-conversation", "window", "Needs an open conversation",
		"history messages thread right",
		[] { return tr::lng_purple_keys_focus_conversation(tr::now); } },
	{ Action::FocusOtherPane, "focus-other-pane", "window", "Needs two panes open",
		"switch column split sidebar",
		[] { return u"Switch between chat list and conversation"_q; } },
	{ Action::HistoryHalfUp, "history-half-up", "navigate", "Needs a scrollable conversation",
		"scroll backwards older half",
		[] { return u"Scroll conversation half-page up"_q; }, RepeatPolicy::SameTarget },
	{ Action::HistoryHalfDown, "history-half-down", "navigate", "Needs a scrollable conversation",
		"scroll forwards newer half",
		[] { return u"Scroll conversation half-page down"_q; }, RepeatPolicy::SameTarget },
	{ Action::OlderMessagesPage, "history-page-older", "navigate", "Needs a scrollable conversation",
		"scroll up backward history previous",
		[] { return tr::lng_purple_keys_history_page_older(tr::now); }, RepeatPolicy::SameTarget },
	{ Action::NewerMessagesPage, "history-page-newer", "navigate", "Needs a scrollable conversation",
		"scroll down forward history next",
		[] { return tr::lng_purple_keys_history_page_newer(tr::now); }, RepeatPolicy::SameTarget },
	{ Action::LatestMessages, "history-jump-to-latest", "navigate", "Needs a scrollable conversation",
		"end bottom newest current",
		[] { return tr::lng_jump_to_bottom(tr::now); } },
	{ Action::UnreadMessages, "history-jump-to-unread", "navigate", "Needs an open chat",
		"first new messages jump unseen",
		[] { return tr::lng_unread_bar_some(tr::now); } },
	{ Action::OpenHistoryCalendar, "history-open-calendar", "chat", "Needs an open chat",
		"date day time month jump",
		[] { return tr::lng_calendar(tr::now); } },
	{ Action::CopyMessageLink, "message-hint-copy-link", "yank", "Needs visible non-scheduled messages",
		"URL permalink yank clipboard",
		[] { return tr::lng_purple_keys_message_link(tr::now); } },
	{ Action::CopyMessageUrl, "message-hint-copy-url", "yank", "Needs visible messages",
		"hyperlink address yank clipboard",
		[] { return tr::lng_context_copy_link(tr::now); } },
	{ Action::OpenMessageUrl, "message-hint-open-url", "messages", "Needs visible messages",
		"hyperlink visit browser address",
		[] { return tr::lng_polls_option_open_link_title(tr::now); } },
	{ Action::WindowHint, "window-hint", "window", "Needs an active window",
		"follow link button mouse keyboard activate",
		[] { return u"Click a visible target"_q; } },
	{ Action::WindowHintMenu, "window-hint-menu", "window", "Needs an active window",
		"target actions menu context options",
		[] { return u"Actions for a visible target"_q; } },
	{ Action::ReplyToMessage, "message-hint-reply", "messages", "Needs a chat you can reply in",
		"respond answer quote",
		[] { return tr::lng_context_reply_msg(tr::now); } },
	{ Action::EditMessage, "message-hint-edit", "messages", "Needs editable messages",
		"change modify correct rewrite",
		[] { return tr::lng_context_edit_msg(tr::now); } },
	{ Action::Cheatsheet, "cheatsheet", "help", "",
		"reference keyboard hotkeys guide",
		[] { return u"Keyboard cheatsheet"_q; } },
	{ Action::Help, "keys-help", "help", "",
		"bindings keys reference list shortcuts",
		[] { return u"All active bindings"_q; } },
	{ Action::Run, "command-search", "help", "",
		"palette execute action command",
		[] { return tr::lng_purple_keys_run(tr::now); } },
	{ Action::DescribeChord, "key-describe", "help", "",
		"lookup binding shortcut key",
		[] { return tr::lng_purple_keys_describe_key(tr::now); } },
	{ Action::DescribeCommand, "command-describe", "help", "",
		"inspect action lookup information",
		[] { return tr::lng_purple_keys_describe_command(tr::now); } },
	{ Action::NoticeHistory, "notice-history", "help", "Unavailable while locked or private",
		"warnings errors notifications log messages",
		[] { return u"Recent notices (*Messages*)"_q; } },
	{ Action::StockShortcuts, "stock-shortcuts", "help", "",
		"native default keyboard bindings",
		[] { return u"Telegram stock shortcuts"_q; } },
	{ Action::ReloadKeymap, "reload-keymap", "help", "",
		"refresh bindings keys configuration",
		[] { return u"Reload keys.edn"_q; } },
	{ Action::KillWordBackward, "kill-word-backward", "mode", "Needs a text field",
		"delete backward kill word erase",
		[] { return u"Delete the word before the cursor"_q; } },
};

bool IsCallSnapshotAction(Action action) {
	return action == Action::CallSnapshotSave || action == Action::CallSnapshotCopy;
}

CallSnapshot::Output CallSnapshotOutput(Action action) {
	return (action == Action::CallSnapshotCopy)
		? CallSnapshot::Output::Copy
		: CallSnapshot::Output::Save;
}

using Chord = std::vector<int>;

enum class MapKind {
	Normal,
	Insert,
	Chat,
	Chats,
	Music,
	Call,
};

constexpr auto kCtrlG = int(kCtrl) | Qt::Key_G;
constexpr auto kShiftJ = int(Qt::ShiftModifier) | Qt::Key_J;
constexpr auto kShiftK = int(Qt::ShiftModifier) | Qt::Key_K;

struct Binding {
	Action action;
	Chord keys;
	MapKind map = MapKind::Normal;
	bool user = false;
};

bool IsDirectChatListChord(const Chord &keys) {
	return keys.size() == 1 && (keys.front() == kShiftJ || keys.front() == kShiftK);
}

bool UsesLocalleader(const Binding &binding) {
	return binding.map != MapKind::Normal && binding.map != MapKind::Insert
		&& binding.map != MapKind::Call
		&& (binding.map != MapKind::Chats || !IsDirectChatListChord(binding.keys)
			|| binding.user);
}

struct KeymapData {
	std::vector<Binding> bindings;
	std::vector<Chord> localleaders;
	std::map<std::pair<MapKind, Chord>, QString> labels;
	std::set<Chord> unboundNormal;
	QSet<Action> keyless;
	QSet<int> normalChatListOverrides;
	QString userPath;
	QString error;
};

bool IsActiveDirectChatListBinding(const Binding &binding, const KeymapData &data) {
	return binding.map == MapKind::Chats && IsDirectChatListChord(binding.keys)
		&& (binding.user || !data.normalChatListOverrides.contains(binding.keys.front()));
}

QString MapName(MapKind map, bool localleader = true) {
	switch (map) {
	case MapKind::Normal: return u"everywhere"_q;
	case MapKind::Insert: return u"in Insert mode"_q;
	case MapKind::Chat: return u"in a chat (after localleader)"_q;
	case MapKind::Chats: return localleader
		? u"in the chat list (after localleader)"_q
		: u"in the chat list"_q;
	case MapKind::Call: return u"in the call window"_q;
	case MapKind::Music: return u"in Music (after localleader)"_q;
	}
	return u"everywhere"_q;
}

QString BareKeyLabel(int key, bool shifted = false) {
	if (key == Qt::Key_Space) {
		return u"SPC"_q;
	} else if (key == Qt::Key_Return) {
		return u"RET"_q;
	} else if (key == Qt::Key_Backspace) {
		return u"DEL"_q;
	} else if (key == Qt::Key_Escape) {
		return u"ESC"_q;
	} else if (key == Qt::Key_Tab) {
		return u"TAB"_q;
	} else if (key >= Qt::Key_A && key <= Qt::Key_Z) {
		return QString(QChar(key - Qt::Key_A + (shifted ? 'A' : 'a')));
	}
	return QKeySequence(key).toString(QKeySequence::NativeText);
}

QString KeyLabel(int stroke) {
	const auto combination = QKeyCombination::fromCombined(stroke);
	const auto mods = combination.keyboardModifiers();
	const auto key = combination.key();
	const auto isLetter = (key >= Qt::Key_A && key <= Qt::Key_Z);
	auto label = QString();
	if (mods.testFlag(kCtrl)) {
		label += u"C-"_q;
	}
	if (mods.testFlag(Qt::AltModifier)) {
		label += u"M-"_q;
	}
	if (mods.testFlag(kSuper)) {
		label += u"s-"_q;
	}
	const auto shift = mods.testFlag(Qt::ShiftModifier);
	if (shift && !isLetter) {
		label += u"S-"_q;
	}
	return label + BareKeyLabel(key, shift && isLetter);
}

QStringList ChordCaps(const Chord &keys) {
	auto caps = QStringList();
	caps.reserve(keys.size());
	for (const auto stroke : keys) {
		caps.push_back(KeyLabel(stroke));
	}
	return caps;
}

QString ChordLabel(const Chord &keys) {
	return ChordCaps(keys).join(u' ');
}

bool ShiftedSymbol(int key) {
	return key >= '!' && key <= '~'
		&& QStringView(u"!@#$%^&*()_+{}|:\"<>?~").contains(QChar(ushort(key)));
}

int KeyStroke(const QKeyEvent &event, int key) {
	auto mods = event.modifiers() & ~Qt::KeypadModifier;
	if (ShiftedSymbol(key)) {
		mods &= ~Qt::ShiftModifier;
	}
	return QKeyCombination(mods, Qt::Key(key)).toCombined();
}

constexpr auto kNativeKey = 0x10000000;

int PhysicalIdentity(const QKeyEvent &event) {
#ifdef Q_OS_MAC
	if (event.timestamp()) {
		return int(event.nativeVirtualKey()) | kNativeKey;
	}
#else
	if (event.nativeScanCode()) {
		return int(event.nativeScanCode()) | kNativeKey;
	}
#endif // Q_OS_MAC
	return ModalKey(event);
}

bool BareScrollChord(int chord) {
	return chord == Qt::Key_J || chord == Qt::Key_K;
}

KeyRepeat::Stroke HoldStroke(const QKeyEvent &event) {
	return {
		.physical = PhysicalIdentity(event),
		.chord = KeyStroke(event, ModalKey(event)),
		.source = int64(event.timestamp()),
		.arrived = crl::now(),
	};
}

// Captured keys remain owned across mode and focus changes until key-up.
std::map<int, QPointer<QWidget>> ClaimedKeys;

const Command &FindCommand(Action action) {
	const auto command = ranges::find(kCommands, action, &Command::action);
	Assert(command != std::end(kCommands));
	return *command;
}

std::optional<Action> FindActionById(const QString &name) {
	const auto command = ranges::find_if(kCommands, [&](const Command &item) {
		return name == QString::fromLatin1(item.id);
	});
	return (command != std::end(kCommands))
		? std::optional(command->action)
		: std::nullopt;
}

bool StartsWith(const Chord &full, const Chord &prefix) {
	return full.size() >= prefix.size()
		&& std::equal(prefix.begin(), prefix.end(), full.begin());
}

bool StartsWith(const Binding &binding, const Chord &prefix) {
	return StartsWith(binding.keys, prefix);
}

int ParseKey(const QString &token, bool &impliedShift) {
	impliedShift = false;
	if (token.compare(u"SPC"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Space;
	} else if (token.compare(u"Enter"_q, Qt::CaseInsensitive) == 0
			|| token.compare(u"RET"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Return;
	} else if (token.compare(u"DEL"_q, Qt::CaseInsensitive) == 0
			|| token.compare(u"Backspace"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Backspace;
	} else if (token.compare(u"<up>"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Up;
	} else if (token.compare(u"<down>"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Down;
	} else if (token.compare(u"<left>"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Left;
	} else if (token.compare(u"<right>"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_Right;
	} else if (token.compare(u"<prior>"_q, Qt::CaseInsensitive) == 0
			|| token.compare(u"PgUp"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_PageUp;
	} else if (token.compare(u"<next>"_q, Qt::CaseInsensitive) == 0
			|| token.compare(u"PgDown"_q, Qt::CaseInsensitive) == 0) {
		return Qt::Key_PageDown;
	} else if (token.size() != 1) {
		const auto key = QKeySequence::fromString(
			token, QKeySequence::PortableText);
		if (key.count() == 1 && key[0].keyboardModifiers() == Qt::NoModifier) {
			const auto value = key[0].key();
			if ((value >= Qt::Key_F1 && value <= Qt::Key_F35)
				|| (value >= Qt::Key_Home && value <= Qt::Key_PageDown)) {
				return value;
			}
		}
		return 0;
	}
	const auto key = token.front().unicode();
	if (key >= 'a' && key <= 'z') {
		return Qt::Key_A + (key - 'a');
	} else if (key >= 'A' && key <= 'Z') {
		impliedShift = true;
		return Qt::Key_A + (key - 'A');
	} else if (key >= '!' && key <= '~') {
		return key;
	}
	return 0;
}

bool HasShortcutModifier(int stroke) {
	const auto mods = QKeyCombination::fromCombined(stroke).keyboardModifiers();
	return (mods & (kCtrl | kSuper | Qt::AltModifier)) != Qt::NoModifier;
}

int ParseStroke(const QString &token) {
	auto text = token;
	auto mods = Qt::KeyboardModifiers();
	while (text.size() > 2 && text[1] == '-') {
		const auto prefix = text[0];
		const auto mod = (prefix == 'C') ? kCtrl
			: (prefix == 'M') ? Qt::AltModifier
			: (prefix == 's') ? kSuper
			: (prefix == 'S') ? Qt::ShiftModifier
			: Qt::NoModifier;
		if (!mod || (mods & mod)) {
			return 0;
		}
		mods |= mod;
		text.remove(0, 2);
	}
	for (auto separator = text.indexOf('+'); separator > 0;
		separator = text.indexOf('+')) {
		const auto part = text.left(separator).toLower();
		const auto mod = (part == u"ctrl"_q) ? kCtrl
			: (part == u"alt"_q) ? Qt::AltModifier
			: (part == u"super"_q) ? kSuper
			: (part == u"shift"_q) ? Qt::ShiftModifier
			: Qt::NoModifier;
		if (!mod || (mods & mod)) {
			return 0;
		}
		mods |= mod;
		text.remove(0, separator + 1);
	}
	auto impliedShift = false;
	const auto key = ParseKey(text, impliedShift);
	if (!key || (ShiftedSymbol(key) && mods.testFlag(Qt::ShiftModifier))) {
		return 0;
	}
	if (impliedShift) {
		mods |= Qt::ShiftModifier;
	}
	return QKeyCombination(mods, Qt::Key(key)).toCombined();
}

Chord ParseChord(const QString &text, MapKind map) {
	const auto tokens = text.simplified().split(' ', Qt::SkipEmptyParts);
	if (tokens.empty() || tokens.size() > 4) {
		return {};
	}
	auto result = Chord();
	for (const auto &token : tokens) {
		const auto key = ParseStroke(token);
		if (!key || key == kCtrlG) {
			return {};
		}
		result.push_back(key);
	}
	if (map == MapKind::Insert && !HasShortcutModifier(result.front())) {
		return {};
	}
	// Bare leading digits are reserved for numeric repeat counts in Normal mode.
	if (map == MapKind::Normal) {
		const auto first = QKeyCombination::fromCombined(result.front());
		if (first.keyboardModifiers() == Qt::NoModifier
			&& first.key() >= Qt::Key_0 && first.key() <= Qt::Key_9) {
			return {};
		}
	}
	return result;
}

bool IsProtectedHelpAction(Action action) {
	return action == Action::Help || action == Action::Run
		|| action == Action::DescribeChord || action == Action::DescribeCommand;
}

std::optional<MapKind> ParseMapKind(const QString &name) {
	if (name == u"normal"_q) return MapKind::Normal;
	if (name == u"insert"_q) return MapKind::Insert;
	if (name == u"chat"_q) return MapKind::Chat;
	if (name == u"chats"_q) return MapKind::Chats;
	if (name == u"call"_q) return MapKind::Call;
	if (name == u"music"_q) return MapKind::Music;
	return std::nullopt;
}

QString EdnKeyword(const edn_value_t *value) {
	const char *name = nullptr;
	auto size = size_t(0);
	auto namespaceSize = size_t(0);
	return (edn_keyword_get(value, nullptr, &namespaceSize, &name, &size)
			&& !namespaceSize)
		? QString::fromUtf8(name, qsizetype(size))
		: QString();
}

std::optional<QString> EdnString(const edn_value_t *value) {
	auto size = size_t(0);
	const auto ptr = edn_string_get(value, &size);
	return ptr ? std::optional(QString::fromUtf8(ptr, qsizetype(size))) : std::nullopt;
}

bool ParseEdnOverlay(
		const QByteArray &bytes,
		KeymapData &data,
		bool isUserOverlay,
		QString &errorOut) {
	if (bytes.isEmpty() || bytes.contains('\0')) {
		errorOut = u"empty or binary file"_q;
		return false;
	}
	const auto options = edn_parse_options_t{
		.struct_size = sizeof(edn_parse_options_t),
		.default_reader_mode = EDN_DEFAULT_READER_ERROR,
		.max_depth = 16,
	};
	const auto parsed = edn_read_with_options(
		bytes.constData(), size_t(bytes.size()), &options);
	const auto root = std::unique_ptr<edn_value_t, decltype(&edn_free)>(
		parsed.value, &edn_free);
	if (parsed.error != EDN_OK || edn_type(root.get()) != EDN_TYPE_MAP) {
		errorOut = u"expected one top-level EDN map"_q;
		return false;
	}
	auto end = size_t();
	if (!edn_source_position(root.get(), nullptr, &end)
		|| end > size_t(bytes.size())) {
		errorOut = u"invalid EDN source bounds"_q;
		return false;
	}
	if (end < size_t(bytes.size())) {
		auto tailOptions = options;
		tailOptions.eof_value = root.get();
		const auto tail = edn_read_with_options(
			bytes.constData() + end, size_t(bytes.size()) - end, &tailOptions);
		if (tail.value != root.get()) {
			edn_free(tail.value);
			errorOut = u"unexpected trailing form after top-level map"_q;
			return false;
		}
		if (tail.error != EDN_OK) {
			errorOut = u"syntax error after top-level map"_q;
			return false;
		}
	}

	constexpr auto kEntryLimit = 256;
	auto editedCount = 0;
	auto seen = std::vector<std::pair<MapKind, Chord>>();

	for (auto i = size_t(0); i < edn_map_count(root.get()); ++i) {
		const auto topKey = EdnKeyword(edn_map_get_key(root.get(), i));
		const auto topVal = edn_map_get_value(root.get(), i);
		if (topKey.isEmpty()) {
			errorOut = u"top-level key must be an unqualified keyword"_q;
			return false;
		}
		if (topKey == u"localleader"_q) {
			if (edn_type(topVal) != EDN_TYPE_VECTOR) {
				errorOut = u":localleader must be a vector of chord strings"_q;
				return false;
			}
			auto leaders = std::vector<Chord>();
			for (auto j = size_t(0); j < edn_vector_count(topVal); ++j) {
				const auto s = EdnString(edn_vector_get(topVal, j));
				if (!s) {
					errorOut = u":localleader entries must be strings"_q;
					return false;
				}
				const auto chord = ParseChord(*s, MapKind::Normal);
				if (chord.empty() || ranges::contains(leaders, chord)) {
					errorOut = u"invalid or duplicate :localleader chord \""_q + *s + u"\""_q;
					return false;
				}
				leaders.push_back(chord);
			}
			if (leaders.empty()) {
				errorOut = u":localleader cannot be empty"_q;
				return false;
			}
			data.localleaders = std::move(leaders);
			continue;
		}
		if (topKey == u"keyless"_q) {
			if (edn_type(topVal) != EDN_TYPE_VECTOR) {
				errorOut = u":keyless must be a vector of command keywords"_q;
				return false;
			}
			for (auto j = size_t(0); j < edn_vector_count(topVal); ++j) {
				const auto id = EdnKeyword(edn_vector_get(topVal, j));
				const auto act = FindActionById(id);
				if (!act) {
					errorOut = u":keyless unknown command :"_q + id;
					return false;
				}
				data.keyless.insert(*act);
			}
			continue;
		}
		const auto mapKind = ParseMapKind(topKey);
		if (!mapKind || edn_type(topVal) != EDN_TYPE_MAP) {
			errorOut = u"unknown map :"_q + topKey + u" (expected :normal :insert :chat :chats :music :call)"_q;
			return false;
		}
		for (auto j = size_t(0); j < edn_map_count(topVal); ++j) {
			const auto chordStr = EdnString(edn_map_get_key(topVal, j));
			if (!chordStr) {
				errorOut = u"chord key in :"_q + topKey + u" must be a string"_q;
				return false;
			}
			auto chord = ParseChord(*chordStr, *mapKind);
			if (chord.empty() || (*mapKind == MapKind::Call && chord.size() != 1)) {
				errorOut = u"invalid chord \""_q + *chordStr + u"\" in :"_q + topKey;
				return false;
			}
			if (++editedCount > kEntryLimit) {
				errorOut = u"too many entries in keymap file"_q;
				return false;
			}
			const auto val = edn_map_get_value(topVal, j);
			if (const auto labelStr = EdnString(val)) {
				data.labels[{ *mapKind, chord }] = *labelStr;
				continue;
			}
			if (ranges::contains(seen, std::pair(*mapKind, chord))) {
				errorOut = u"duplicate chord \""_q + *chordStr + u"\" in :"_q + topKey;
				return false;
			}
			seen.emplace_back(*mapKind, chord);

			const auto current = ranges::find_if(data.bindings, [&](const Binding &b) {
				return b.map == *mapKind && b.keys == chord;
			});
			if (isUserOverlay && current != data.bindings.end()
					&& IsProtectedHelpAction(current->action)) {
				errorOut = u"cannot override protected help chord \""_q + *chordStr + u"\""_q;
				return false;
			}
			if (isUserOverlay && *mapKind == MapKind::Normal && IsDirectChatListChord(chord)) {
				data.normalChatListOverrides.insert(chord.front());
			}
			if (edn_type(val) == EDN_TYPE_NIL) {
				if (isUserOverlay && *mapKind == MapKind::Normal) {
					data.unboundNormal.insert(chord);
				}
				if (current != data.bindings.end()) {
					data.bindings.erase(current);
				}
				continue;
			}
			const auto cmdName = EdnKeyword(val);
			const auto action = FindActionById(cmdName);
			if (!action) {
				errorOut = u"unknown command :"_q + cmdName + u" on \""_q + *chordStr + u"\""_q;
				return false;
			}
			if (*mapKind == MapKind::Call && !IsCallSnapshotAction(*action)) {
				errorOut = u":call accepts :call-snapshot and :call-snapshot-copy"_q;
				return false;
			}
			if (current != data.bindings.end()) {
				current->action = *action;
				current->user = isUserOverlay;
			} else {
				data.bindings.push_back({ *action, std::move(chord), *mapKind, isUserOverlay });
			}
		}
	}

	// Validate no command/prefix collision within any single map.
	for (const auto &a : data.bindings) {
		for (const auto &b : data.bindings) {
			if (a.map == b.map && UsesLocalleader(a) == UsesLocalleader(b)
				&& a.keys.size() < b.keys.size() && StartsWith(b, a.keys)) {
				errorOut = u"prefix collision between \""_q + ChordLabel(a.keys)
					+ u"\" and \""_q + ChordLabel(b.keys) + u"\""_q;
				return false;
			}
		}
	}
	// Validate localleader chords do not collide with :normal commands or prefixes.
	for (const auto &ll : data.localleaders) {
		for (const auto &b : data.bindings) {
			if ((b.map == MapKind::Normal || IsActiveDirectChatListBinding(b, data))
					&& (StartsWith(b.keys, ll) || StartsWith(ll, b.keys))) {
				errorOut = u":localleader \""_q + ChordLabel(ll)
					+ u"\" collides with :normal \""_q + ChordLabel(b.keys) + u"\""_q;
				return false;
			}
		}
	}
	// Require at least one :insert binding that enters Normal mode.
	const auto canEnterNormal = ranges::any_of(data.bindings, [](const Binding &b) {
		return b.map == MapKind::Insert && b.action == Action::EnterNormalMode;
	});
	if (!canEnterNormal) {
		errorOut = u":insert must keep at least one binding for :enter-normal-mode"_q;
		return false;
	}
	return true;
}

constexpr auto kStarterKeysTemplate =
"; Purple Telegram modal keymap overlay (shared evilify EDN format).\n"
"; Entries here overlay the built-in defaults and reload live on save.\n"
"; Remove leading \";;\" to enable an example. If any entry is invalid,\n"
"; built-in defaults stay active and the status line names the error.\n"
";\n"
"; Each map binds a Doom chord string to:\n"
";   :command-id   bind chord to command (SPC h f lists every command ID)\n"
";   nil           unbind built-in chord in that map\n"
";   \"label\"       rename a prefix group in which-key\n"
";\n"
"; Maps: :normal (global), :insert (typing: C-/M-/s- first stroke only),\n"
"; and localleader context maps after \",\" or \"SPC m\": :chat, :chats, :music.\n"
"; Call window: :call binds single strokes to snapshot commands.\n"
"{\n"
" ;; :localleader [\",\" \"SPC m\"]\n"
" ;; :normal {\"SPC o a\" nil               ; unbind Archived Chats\n"
" ;;          \"C-c m\"   :open-music       ; add a custom shortcut\n"
" ;;          \"SPC b\"   \"chat\"}           ; rename a which-key prefix\n"
" ;; :call   {\"s\"       :call-snapshot \"y\" :call-snapshot-copy}\n"
" ;; :chat   {\"k\"       :open-pinned-messages}\n"
"}\n";

void EnsureStarterKeysFile(const QString &path) {
	if (QFileInfo::exists(path)) {
		return;
	}
	const auto dir = QFileInfo(path).dir();
	if (!dir.exists()) {
		dir.mkpath(u"."_q);
	}
	auto file = QFile(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(kStarterKeysTemplate);
	}
}

KeymapData LoadKeymapData() {
	auto defaults = KeymapData();
	auto bundled = QFile(u":/purple/default-keys.edn"_q);
	const auto loaded = bundled.open(QIODevice::ReadOnly);
	Expects(loaded);
	auto defaultErr = QString();
	const auto okDefault = ParseEdnOverlay(bundled.readAll(), defaults, false, defaultErr);
	Expects(okDefault);

	const auto directory = ConfigDirectory();
	const auto userPath = directory + u"/keys.edn"_q;
	defaults.userPath = userPath;
	if (Enabled() && !QFileInfo::exists(directory + u"/keys.json"_q)) {
		EnsureStarterKeysFile(userPath);
	}
	const auto info = QFileInfo(userPath);
	if (!info.exists() || !info.isFile()) {
		return defaults;
	}
	auto file = QFile(userPath);
	constexpr auto kByteLimit = 32 * 1024;
	if (!file.open(QIODevice::ReadOnly)) {
		defaults.error = u"could not open keys.edn"_q;
		return defaults;
	}
	const auto bytes = file.read(kByteLimit + 1);
	if (file.error() != QFileDevice::NoError || bytes.size() > kByteLimit) {
		defaults.error = u"keys.edn exceeds 32 KiB limit"_q;
		return defaults;
	}
	auto candidate = defaults;
	auto userErr = QString();
	if (ParseEdnOverlay(bytes, candidate, true, userErr)) {
		return candidate;
	}
	defaults.error = userErr;
	LOG(("Purple Settings: invalid keys.edn, using built-in defaults."));
	return defaults;
}

KeymapData &KeymapStore() {
	static auto store = LoadKeymapData();
	return store;
}

const KeymapData &Keymap() {
	return KeymapStore();
}

void ReloadKeymapStore() {
	KeymapStore() = LoadKeymapData();
	KeymapChanges.fire({});
}

QString MxHistoryPath() {
	return ConfigDirectory() + u"/mx-history.json"_q;
}

ModalMx::History &MxHistory() {
	static auto history = [] {
		auto f = QFile(MxHistoryPath());
		if (f.open(QIODevice::ReadOnly)) {
			return ModalMx::History::Deserialize(f.read(64 * 1024));
		}
		return ModalMx::History();
	}();
	return history;
}

void SaveMxHistory() {
	const auto path = MxHistoryPath();
	const auto dir = QFileInfo(path).dir();
	if (!dir.exists()) {
		dir.mkpath(u"."_q);
	}
	auto f = QFile(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(MxHistory().serialize());
	}
}

struct Target {
	QPointer<QWidget> focus;
	Dialogs::InnerWidget *list = nullptr;
	bool chatCursorAvailable = false;
	HistoryWidget *history = nullptr;
	MessageHints::Target messages;
	Fn<void(Data::MessagePosition)> jumpInSection;
	Fn<void()> attach;
	Dialogs::Key chat;
	bool folders = false;
	bool chatActions = false;
	QString paneLabel;
	std::optional<MapKind> contextMap;
	QString contextName;
	Window::SessionController *controller = nullptr;
	ChatMusicKeyTarget *musicDialog = nullptr;
	bool overLayer = false;
};

Target FindTarget(
		Window::SessionController *owner,
		QWidget *focus) {
	const auto forSection = [=](
			auto *section,
			QString paneName,
			bool scheduled = false,
			bool chatActions = false) {
		const auto list = (section->controller() == owner)
			? section->purpleMessageList(focus)
			: nullptr;
		return list
			? Target{
				.focus = focus,
				.messages = { .section = list, .scheduled = scheduled },
				.jumpInSection = [section](Data::MessagePosition position) {
					section->cornerButtonsShowAtPosition(position);
				},
				.chatActions = chatActions,
				.paneLabel = std::move(paneName),
				.contextMap = chatActions ? std::optional(MapKind::Chat) : std::nullopt,
				.contextName = chatActions ? u"chat"_q : QString(),
				.controller = owner,
			}
			: Target();
	};
	if (MusicAllowsModalKeys(owner, focus)) {
		return {
			.focus = focus,
			.paneLabel = u"Music"_q,
			.contextMap = MapKind::Music,
			.contextName = u"music"_q,
			.controller = owner,
		};
	}
	for (auto widget = focus; widget; widget = widget->parentWidget()) {
		if (const auto dialogs = dynamic_cast<Dialogs::Widget*>(widget)) {
			const auto list = dialogs->purpleKeysList(focus);
			if (!list || dialogs->controller() != owner) {
				return {};
			}
			return {
				.focus = focus,
				.list = list,
				.folders = owner->isPrimary()
					&& !owner->openedFolder().current()
					&& !owner->shownForum().current()
					&& !owner->openedCommunity().current(),
				.paneLabel = u"Chats"_q,
				.contextMap = MapKind::Chats,
				.contextName = u"chats"_q,
				.controller = owner,
			};
		}
		if (const auto history = dynamic_cast<HistoryWidget*>(widget)) {
			return (history->controller() == owner
					&& history->allowsPurpleKeys(focus))
				? Target{
					.focus = focus,
					.history = history,
					.messages = { .main = history->purpleMessageList() },
					.attach = KeyboardAttachment::From(history),
					.chat = Dialogs::Key(history->history()),
					.chatActions = true,
					.paneLabel = u"Chat"_q,
					.contextMap = MapKind::Chat,
					.contextName = u"chat"_q,
					.controller = owner,
				}
				: Target();
		}
		if (const auto chat = dynamic_cast<HistoryView::ChatWidget*>(widget)) {
			auto target = forSection(chat, u"Topic"_q, false, true);
			if (target.focus) {
				target.attach = KeyboardAttachment::From(chat);
				const auto key = chat->activeChat().key;
				const auto id = chat->id();
				if (!id.sublist && (!id.repliesRootId || key.topic())) {
					target.chat = key;
				}
			}
			return target;
		}
		if (const auto pinned = dynamic_cast<HistoryView::PinnedWidget*>(widget)) {
			return forSection(pinned, u"Pinned"_q);
		}
		if (const auto scheduled = dynamic_cast<HistoryView::ScheduledWidget*>(widget)) {
			auto target = forSection(scheduled, u"Scheduled"_q, true);
			if (target.focus) target.attach = KeyboardAttachment::From(scheduled);
			return target;
		}
	}
	return {};
}

bool HasPlaybackInSession(Main::Session *session) {
	if (!session) {
		return false;
	}
	const auto player = Media::Player::instance();
	const auto document = player->current(player->getActiveType()).audio();
	return document && (&document->session() == session);
}

KeyRepeat::Context MotionContext(const Target &target, Action action) {
	auto scope = static_cast<const void*>(target.controller);
	if (action == Action::SeekBackward || action == Action::SeekForward) {
		const auto player = Media::Player::instance();
		scope = player->current(player->getActiveType()).audio();
	}
	return {
		.focus = target.focus.data(),
		.scope = scope,
		.modal = true,
	};
}

bool CanSwitchAccount(Window::SessionController *controller, int index) {
	if (!controller) {
		return false;
	}
	const auto accounts = Core::App().domain().orderedAccounts();
	return index < int(accounts.size())
		&& accounts[index]->sessionExists()
		&& accounts[index].get() != &controller->session().account();
}

Dialogs::Widget *ChatsPane(Window::SessionController *controller) {
	if (!controller) {
		return nullptr;
	}
	for (const auto child : controller->content()->children()) {
		const auto dialogs = dynamic_cast<Dialogs::Widget*>(child);
		if (dialogs && dialogs->controller() == controller
			&& dialogs->isEnabled() && dialogs->purpleVisibleKeysList()) {
			return dialogs;
		}
	}
	return nullptr;
}

Dialogs::InnerWidget *ChatsInnerList(Window::SessionController *controller) {
	const auto dialogs = ChatsPane(controller);
	return dialogs ? dialogs->purpleVisibleKeysList() : nullptr;
}

Ui::ElasticScroll *HistoryScroll(const Target &target) {
	const auto list = target.messages.widget();
	const auto scroll = list
		? dynamic_cast<Ui::ElasticScroll*>(list->parentWidget())
		: nullptr;
	return (scroll && scroll->widget() == list
		&& scroll->isVisible() && scroll->isEnabled())
		? scroll
		: nullptr;
}

Data::Forum *ActiveForum(const Target &target) {
	if (const auto topic = target.chat.topic()) {
		return topic->forum();
	}
	if (const auto peer = target.chat.peer()) {
		if (const auto forum = peer->forum()) {
			return forum;
		}
	}
	if (target.controller) {
		if (const auto shown = target.controller->shownForum().current()) {
			return shown;
		}
		const auto active = target.controller->activeChatCurrent();
		if (const auto topic = active.topic()) {
			return topic->forum();
		}
		if (const auto peer = active.peer()) {
			if (const auto forum = peer->forum()) {
				return forum;
			}
		}
	}
	return nullptr;
}

QString TopicActionLabel(Data::Forum *forum) {
	if (!forum) {
		return {};
	} else if (forum->bot()) {
		return Data::IsBotUserCreatesTopics(forum->peer())
			? u"New bot thread"_q
			: u"Message bot off-topic"_q;
	}
	return forum->peer()->canCreateTopics() ? u"New topic"_q : QString();
}

void CreateTopic(not_null<Window::SessionController*> controller, Data::Forum *forum) {
	if (!forum) {
		return;
	}
	if (forum->bot()) {
		if (!Data::IsBotUserCreatesTopics(forum->peer())) {
			controller->showPeerHistory(forum->history(), Window::SectionShow::Way::ClearStack);
			return;
		}
		if (const auto topic = forum->reserveNewBotTopic()) {
			// A local root has no server unread state for showThread() to use.
			controller->showSection(
				std::make_shared<HistoryView::ChatMemento>(HistoryView::ChatViewId{
					.history = forum->history(),
					.repliesRootId = topic->rootId(),
				}),
				Window::SectionShow::Way::ClearStack);
		}
	} else if (forum->peer()->canCreateTopics()) {
		controller->show(Box(NewForumTopicBox, controller, forum->history()));
	}
}

QString CommandLabel(Action action, const Target &target) {
	if (action == Action::TopicCreate) {
		if (const auto label = TopicActionLabel(ActiveForum(target)); !label.isEmpty()) {
			return label;
		}
	}
	return FindCommand(action).label();
}

ModalUnread::ChatBucket BucketForPeer(not_null<PeerData*> peer) {
	if (peer->isUser()) {
		return ModalUnread::ChatBucket::DirectMessage;
	}
	if (peer->isBroadcast()) {
		return ModalUnread::ChatBucket::Channel;
	}
	return ModalUnread::ChatBucket::Group;
}

ModalUnread::UnreadChatMetrics MetricsForHistory(not_null<History*> history) {
	const auto unread = history->chatListUnreadState();
	const auto peer = history->peer;
	return ModalUnread::UnreadChatMetrics{
		.chats = unread.chats,
		.chatsMuted = unread.chatsMuted,
		.marks = unread.marks,
		.marksMuted = unread.marksMuted,
		.messages = unread.messages,
		.messagesMuted = unread.messagesMuted,
		.mentions = unread.mentions,
		.reactions = unread.reactions,
		.reactionsMuted = unread.reactionsMuted,
		.polls = unread.polls,
		.pollsMuted = unread.pollsMuted,
		.archived = (history->folder() != nullptr),
		.hiddenByPreset = !PickerVisible(peer),
		.isSelf = peer->isSelf(),
	};
}

ModalUnread::UnreadSummary ComputeUnreadSummary(not_null<Main::Session*> session) {
	auto summary = ModalUnread::UnreadSummary();
	const auto list = session->data().chatsList();
	if (!list) {
		return summary;
	}
	for (const auto &row : list->indexed()->all()) {
		const auto history = row->history();
		if (!history) {
			continue;
		}
		const auto metrics = MetricsForHistory(history);
		if (!ModalUnread::HasUnmutedUnreadNotification(metrics)) {
			continue;
		}
		switch (BucketForPeer(history->peer)) {
		case ModalUnread::ChatBucket::DirectMessage: ++summary.dm; break;
		case ModalUnread::ChatBucket::Group: ++summary.gp; break;
		case ModalUnread::ChatBucket::Channel: ++summary.ch; break;
		}
	}
	return summary;
}

std::vector<ModalUnread::BufferItem> CollectUnreadBufferItems(
		not_null<Main::Session*> session) {
	auto items = std::vector<ModalUnread::BufferItem>();
	const auto list = session->data().chatsList();
	if (!list) {
		return items;
	}
	for (const auto &row : list->indexed()->all()) {
		const auto history = row->history();
		if (!history) {
			continue;
		}
		const auto metrics = MetricsForHistory(history);
		if (!ModalUnread::HasUnmutedUnreadNotification(metrics)) {
			continue;
		}
		const auto peer = history->peer;
		const auto unread = history->chatListUnreadState();
		const auto msg = history->chatListMessage();
		auto preview = msg
			? msg->notificationText().text.simplified()
			: QString();
		items.push_back({
			.peerId = peer->id.value,
			.title = peer->name(),
			.username = peer->username(),
			.preview = std::move(preview),
			.bucket = BucketForPeer(peer),
			.isBot = peer->isBot(),
			.isForum = (peer->forum() != nullptr),
			.unreadCount = ModalUnread::UnmutedUnreadBadgeCount(metrics),
			.mentions = unread.mentions,
			.markedUnread = (unread.marks > unread.marksMuted),
			.lastTimestamp = int64_t(history->chatListTimeId()),
		});
	}
	return items;
}

std::vector<Data::ForumTopic*> OrderedForumTopics(not_null<Data::Forum*> forum) {
	auto out = std::vector<Data::ForumTopic*>();
	const auto list = forum->topicsList();
	if (!list) {
		return out;
	}
	for (const auto &row : list->indexed()->all()) {
		if (const auto topic = row->topic(); topic && !topic->creating()) {
			out.push_back(topic);
		}
	}
	return out;
}

std::optional<TrackListAction> MusicNavigation(Action action) {
	switch (action) {
	case Action::MoveUp:
	case Action::PreviousChat: return TrackListAction::Up;
	case Action::MoveDown:
	case Action::NextChat: return TrackListAction::Down;
	case Action::HistoryHalfUp: return TrackListAction::HalfUp;
	case Action::HistoryHalfDown: return TrackListAction::HalfDown;
	case Action::OlderMessagesPage: return TrackListAction::PageUp;
	case Action::NewerMessagesPage: return TrackListAction::PageDown;
	case Action::MusicFirstTrack: return TrackListAction::First;
	case Action::LatestMessages: return TrackListAction::Last;
	case Action::OpenChat: return TrackListAction::Play;
	case Action::MusicMarkTrack: return TrackListAction::Mark;
	case Action::MusicRangeMark: return TrackListAction::RangeMark;
	case Action::MusicMarkPage: return TrackListAction::MarkPage;
	case Action::FocusChats:
		return MusicTiles() ? std::optional(TrackListAction::Left) : std::nullopt;
	case Action::FocusConversation:
		return MusicTiles() ? std::optional(TrackListAction::Right) : std::nullopt;
	default: return std::nullopt;
	}
}

std::optional<MusicTrackAction> MusicAction(Action action) {
	switch (action) {
	case Action::MusicForwardTracks: return MusicTrackAction::Forward;
	case Action::MusicGoToMessage: return MusicTrackAction::GoTo;
	case Action::MusicAddToPlaylist: return MusicTrackAction::AddToPlaylist;
	case Action::MusicQueueTracks: return MusicTrackAction::Queue;
	case Action::MusicCopyMessageLink: return MusicTrackAction::CopyMessageLink;
	case Action::MusicTrackMenu: return MusicTrackAction::Menu;
	case Action::MusicExcludeChat: return MusicTrackAction::ExcludeChat;
	case Action::MusicExcludedChats: return MusicTrackAction::ExcludedChats;
	case Action::MusicToggleLiked: return MusicTrackAction::ToggleLiked;
	default: return std::nullopt;
	}
}

bool IsPeekCommand(Action action) {
	return action == Action::Peek
		|| action == Action::QuickPeek
		|| action == Action::EndPeek;
}

QString PeekCommandUnavailableReason(Action action, const Target &target) {
	const auto session = target.controller ? &target.controller->session() : nullptr;
	if (!session || !Filtering(session)) {
		return tr::lng_purple_wait_peek_unavailable(tr::now);
	} else if (action == Action::EndPeek && !Peeking(session) && !PeekStartPending(session)) {
		return tr::lng_purple_keys_no_peek(tr::now);
	}
	return {};
}

// M-DEL in a text field: see purple_kill_backward.h for the rule.
KillBackward::Kind KillKindOf(QChar ch) {
	using Kind = KillBackward::Kind;
	if (ch == u'\n' || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator) {
		return Kind::Newline;
	} else if (ch == u' ' || ch == u'\t') {
		return Kind::Blank;
	}
	return (ch.isLetterOrNumber() || ch.isMark()) ? Kind::Word : Kind::Punct;
}

int KillBackwardStart(const QString &text, int pos) {
	return KillBackward::Start(pos, [&](int i) { return KillKindOf(text[i]); });
}

// The editable text field M-DEL acts on: the focused widget or the one whose
// viewport has focus.
QWidget *KillTarget(QWidget *focus) {
	for (auto w = focus; w; w = (w == focus) ? w->parentWidget() : nullptr) {
		if (const auto edit = qobject_cast<QTextEdit*>(w)) {
			return edit->isReadOnly() ? nullptr : edit;
		} else if (const auto line = qobject_cast<QLineEdit*>(w)) {
			return line->isReadOnly() ? nullptr : line;
		}
	}
	return nullptr;
}

// Deletes through the widget's own cursor, so undo and the field's change
// signals work as for Backspace. A selection is deleted as Backspace would.
void KillWordBackward(QWidget *focus) {
	const auto target = KillTarget(focus);
	if (const auto edit = qobject_cast<QTextEdit*>(target)) {
		auto cursor = edit->textCursor();
		if (!cursor.hasSelection()) {
			const auto block = cursor.block();
			const auto inBlock = cursor.position() - block.position();
			if (inBlock == 0) {
				cursor.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
			} else {
				cursor.setPosition(
					block.position() + KillBackwardStart(block.text(), inBlock),
					QTextCursor::KeepAnchor);
			}
		}
		cursor.removeSelectedText();
		edit->setTextCursor(cursor);
	} else if (const auto line = qobject_cast<QLineEdit*>(target)) {
		if (!line->hasSelectedText()) {
			const auto pos = line->cursorPosition();
			const auto start = KillBackwardStart(line->text(), pos);
			if (start == pos) {
				return;
			}
			line->setSelection(pos, start - pos);
		}
		line->del();
	}
}

bool Available(Action action, const Target &target) {
	if (IsCallSnapshotAction(action)) {
		return CallSnapshot::Available();
	} else if (IsPeekCommand(action)) {
		return PeekCommandUnavailableReason(action, target).isEmpty();
	} else if (action == Action::WorkMode) {
		return target.controller != nullptr;
	} else if (action == Action::KillWordBackward) {
		return KillTarget(target.focus.data()) != nullptr;
	}
	if (action == Action::MusicToggleLiked && target.contextMap != MapKind::Music) {
		// Outside Music, M-x likes the song playing in this account.
		return target.controller && NowPlayingSong(target.controller);
	}
	if (MusicAction(action)) {
		return target.contextMap == MapKind::Music
			&& !(target.musicDialog && (action == Action::MusicExcludeChat
				|| action == Action::MusicExcludedChats));
	}
	if (target.contextMap == MapKind::Music && MusicNavigation(action)) return true;
	if (target.musicDialog) {
		switch (action) {
		case Action::Search:
		case Action::EnterInsertMode:
		case Action::MusicToggleTiles:
		case Action::OpenPlaylists: return true;
		case Action::TogglePlayback:
		case Action::StopPlayback:
		case Action::PreviousTrack:
		case Action::NextTrack:
		case Action::SeekBackward:
		case Action::SeekForward:
			return HasPlaybackInSession(&target.controller->session());
		default: return false;
		}
	}
	switch (action) {
	case Action::MusicFirstTrack:
	case Action::MusicMarkTrack:
	case Action::MusicRangeMark:
	case Action::MusicMarkPage: return false;
	case Action::MusicToggleTiles: return target.contextMap == MapKind::Music;
	case Action::WindowHint:
	case Action::WindowHintMenu: return target.controller != nullptr;
	case Action::MoveUp:
	case Action::MoveDown:
		return target.list != nullptr || HistoryScroll(target) != nullptr;
	case Action::PreviousChat:
	case Action::NextChat:
		return target.list != nullptr || ChatsInnerList(target.controller) != nullptr;
	case Action::PreviewChat:
	case Action::OpenChat: return target.list != nullptr || target.chatCursorAvailable;
	case Action::PreviousFolder:
	case Action::NextFolder: return target.folders;
	case Action::SelectMessage:
	case Action::CopyMessage:
	case Action::CopyMessageUrl:
	case Action::OpenMessageUrl:
	case Action::MessageMenu: return bool(target.messages);
	case Action::CopyMessageLink:
		return target.messages && !target.messages.scheduled;
	case Action::ReplyToMessage:
		return target.messages.supportsCompose(MessageHints::Action::Reply);
	case Action::EditMessage:
		return target.messages.supportsCompose(MessageHints::Action::Edit);
	case Action::HistoryHalfUp:
	case Action::HistoryHalfDown:
	case Action::OlderMessagesPage:
	case Action::NewerMessagesPage:
	case Action::LatestMessages: return HistoryScroll(target) != nullptr;
	case Action::UnreadMessages: return target.chatActions && HistoryScroll(target);
	case Action::OpenChatInfo:
	case Action::OpenPinnedMessages: return target.chat.thread() != nullptr;
	case Action::OpenChatMedia:
	case Action::OpenChatFiles:
	case Action::OpenChatLinks:
	case Action::OpenChatVoice:
	case Action::OpenChatGifs:
	case Action::OpenChatPolls: return target.chat.peer() != nullptr;
	case Action::ArchiveHistory: return target.chat.peer() != nullptr;
	case Action::ArchiveDeleted:
	case Action::ArchiveStorage: return target.controller != nullptr;
	case Action::OpenChatMusic: return target.chat.thread() != nullptr;
	case Action::AttachFiles: return bool(target.attach);
	case Action::OpenHistoryCalendar: return bool(target.chat);
	case Action::Search: return !target.messages.scheduled;
	case Action::OpenCalls:
	case Action::NewGroup:
	case Action::NewChannel:
		return target.controller && !target.controller->session().supportMode();
	case Action::CustomizeSettings:
	case Action::AgentChats:
		return target.controller && CanCustomizeSettings(&target.controller->window());
	case Action::PreviewTimePulse:
		return target.controller && TimePulse::CanPreview(&target.controller->window());
	case Action::LogExport:
	case Action::LogClear:
		return target.controller && Diagnostics::CanManage(&target.controller->window());
	case Action::OpenScheduled: return target.chatActions;
	case Action::OpenChatMenu: return target.list || target.chatActions;
	case Action::DeleteMine: return CanDeleteMine(target.chat.peer());
	case Action::CancelDeleteMine: return target.controller
		&& DeleteMineCurrent(&target.controller->session()).active();
	case Action::TogglePlayback:
	case Action::StopPlayback:
	case Action::PreviousTrack:
	case Action::NextTrack:
	case Action::SeekBackward:
	case Action::SeekForward: return target.controller
		&& HasPlaybackInSession(&target.controller->session());
	case Action::Account1:
	case Action::Account2:
	case Action::Account3:
	case Action::Account4:
	case Action::Account5:
	case Action::Account6: return CanSwitchAccount(
		target.controller, int(action) - int(Action::Account1));
	case Action::FocusChats: return !target.list && ChatsPane(target.controller);
	case Action::FocusConversation:
		return target.list && target.controller
			&& !target.controller->adaptive().isOneColumn()
			&& target.controller->mainSectionShown()
			&& target.controller->activeChatCurrent().thread();
	case Action::FocusOtherPane:
		return Available(Action::FocusChats, target)
			|| Available(Action::FocusConversation, target);
	case Action::UnreadBuffer:
	case Action::TogglePrivacyScreen:
		return target.controller != nullptr;
	case Action::ToggleZenChats:
		return target.controller
			&& !ZenChatListToggleLabel(target.controller).isEmpty();
	case Action::ToggleZenMode:
		return target.controller != nullptr;
	case Action::TopicPalette:
	case Action::TopicUnreadPalette:
	case Action::TopicNext:
	case Action::TopicPrevious:
	case Action::TopicNextUnread:
	case Action::TopicLast:
	case Action::TopicParent:
		return ActiveForum(target) != nullptr;
	case Action::TopicCreate:
		return !TopicActionLabel(ActiveForum(target)).isEmpty();
	case Action::NoticeHistory:
		return target.controller != nullptr
			&& !Core::App().passcodeLocked()
			&& !Purple::PrivacyScreenActiveAny();
	default: return true;
	}
}

bool NeedsMainView(Action action, const Target &target) {
	if (!target.overLayer || target.musicDialog || IsCallSnapshotAction(action)) {
		return false;
	}
	switch (action) {
	case Action::Help:
	case Action::Cheatsheet:
	case Action::DescribeCommand:
	case Action::ReloadKeymap:
	case Action::WindowHint:
	case Action::WindowHintMenu:
	case Action::TogglePrivacyScreen:
	case Action::TogglePlayback:
	case Action::StopPlayback:
	case Action::PreviousTrack:
	case Action::NextTrack:
	case Action::SeekBackward:
	case Action::SeekForward:
		return false;
	default:
		return true;
	}
}

bool RequiresModalInput(Action action) {
	switch (action) {
	case Action::WindowHint:
	case Action::WindowHintMenu:
	case Action::EnterNormalMode:
	case Action::EnterInsertMode:
	case Action::SelectMessage:
	case Action::CopyMessage:
	case Action::CopyMessageLink:
	case Action::CopyMessageUrl:
	case Action::OpenMessageUrl:
	case Action::MessageMenu:
	case Action::ReplyToMessage:
	case Action::EditMessage:
	case Action::DescribeChord:
	case Action::UnreadBuffer:
	case Action::TopicPalette:
	case Action::TopicUnreadPalette:
		return true;
	default:
		return false;
	}
}

QString CommandUnavailableReason(const Command &command, const Target &target) {
	if (NeedsMainView(command.action, target)) {
		return tr::lng_purple_keys_close_dialog(tr::now);
	} else if (IsCallSnapshotAction(command.action)) {
		return tr::lng_purple_call_snapshot_needs_video(tr::now);
	} else if (IsPeekCommand(command.action)) {
		return PeekCommandUnavailableReason(command.action, target);
	}
	return (!Enabled() && RequiresModalInput(command.action))
		? tr::lng_purple_keys_needs_normal(tr::now)
		: QString::fromLatin1(command.need);
}

bool CommandAvailable(Action action, const Target &target) {
	return !NeedsMainView(action, target)
		&& (Enabled() || !RequiresModalInput(action))
		&& Available(action, target);
}

// Builds the effective binding list for the given mode & active context:
// localleader chords expand the active context map into effective Normal chords.
struct EffectiveBinding {
	Action action;
	Chord keys;
	MapKind sourceMap = MapKind::Normal;
	bool viaLocalleader = false;
};

std::vector<EffectiveBinding> EffectiveBindings(
		bool normalMode,
		std::optional<MapKind> contextMap) {
	const auto &km = Keymap();
	auto result = std::vector<EffectiveBinding>();
	if (!normalMode) {
		for (const auto &b : km.bindings) {
			if (b.map == MapKind::Insert) {
				result.push_back({ b.action, b.keys, MapKind::Insert, false });
			}
		}
		return result;
	}
	auto directKeys = QSet<int>();
	if (contextMap == MapKind::Chats) {
		for (const auto &b : km.bindings) {
			if (IsActiveDirectChatListBinding(b, km)) {
				directKeys.insert(b.keys.front());
				result.push_back({ b.action, b.keys, b.map, false });
			}
		}
	}
	if (contextMap) {
		for (const auto &ll : km.localleaders) {
			for (const auto &b : km.bindings) {
				if (b.map != *contextMap || !UsesLocalleader(b)) {
					continue;
				}
				auto combined = ll;
				combined.insert(combined.end(), b.keys.begin(), b.keys.end());
				result.push_back({ b.action, std::move(combined), *contextMap, true });
			}
		}
	}
	for (const auto &b : km.bindings) {
		if (b.map == MapKind::Normal && !directKeys.contains(b.keys.front())) {
			const auto firstTrack = contextMap == MapKind::Music
				&& b.action == Action::OlderMessagesPage
				&& b.keys == Chord{ Qt::Key_G, Qt::Key_G };
			result.push_back({
				firstTrack ? Action::MusicFirstTrack : b.action,
				b.keys,
				MapKind::Normal,
				false,
			});
		}
	}
	if (contextMap == MapKind::Music) {
		const auto addDefault = [&](Action action, Chord keys) {
			if (!km.unboundNormal.contains(keys)
				&& !ranges::any_of(result, [&](const EffectiveBinding &binding) {
					return StartsWith(binding.keys, keys) || StartsWith(keys, binding.keys);
				})) {
				result.push_back({ action, std::move(keys), MapKind::Music, false });
			}
		};
		addDefault(Action::MusicMarkTrack, { Qt::Key_M });
		addDefault(Action::MusicRangeMark, { Qt::Key_V });
		addDefault(Action::MusicMarkPage,
			{ QKeyCombination(Qt::ShiftModifier, Qt::Key_V).toCombined() });
		addDefault(Action::NextTrack, { Qt::Key_N });
		addDefault(Action::PreviousTrack,
			{ QKeyCombination(Qt::ShiftModifier, Qt::Key_N).toCombined() });
	}
	return result;
}

bool HasFolderKeys() {
	const auto bindings = EffectiveBindings(true, MapKind::Chats);
	const auto has = [&](int key, Action action) {
		return ranges::any_of(bindings, [&](const EffectiveBinding &binding) {
			return binding.action == action && binding.keys.size() == 1
				&& binding.keys.front() == key;
		});
	};
	return has(kShiftJ, Action::NextFolder) && has(kShiftK, Action::PreviousFolder);
}

bool IsLocalleaderPrefix(const Chord &prefix) {
	for (const auto &ll : Keymap().localleaders) {
		if (StartsWith(prefix, ll)) {
			return true;
		}
	}
	return false;
}

bool IsExactLocalleader(const Chord &prefix) {
	return ranges::contains(Keymap().localleaders, prefix);
}

QString PrefixLabel(MapKind map, const Chord &prefix) {
	const auto &km = Keymap();
	if (const auto it = km.labels.find({ map, prefix }); it != km.labels.end()) {
		return it->second;
	}
	if (IsExactLocalleader(prefix)) {
		return u"localleader"_q;
	}
	return QString();
}

std::vector<QStringList> ChordsForAction(
		Action action,
		const std::vector<EffectiveBinding> &effective) {
	auto out = std::vector<QStringList>();
	for (const auto &b : effective) {
		if (b.action == action) {
			auto caps = ChordCaps(b.keys);
			if (!ranges::contains(out, caps)) {
				out.push_back(std::move(caps));
			}
		}
	}
	return out;
}

QString FirstLocalleaderLabel() {
	const auto &ll = Keymap().localleaders;
	return ll.empty() ? u","_q : ChordLabel(ll.front());
}

enum class KeyUse {
	Pass,
	ExitInsertOrBackOut,
	FullscreenBack,
	Cancel,
	CountDigit,
	PrefixBackspace,
	SwallowEmptyLocal,
	Capture,
	Hint,
	Ignore,
};

class Keys final : public QObject {
public:
	explicit Keys(not_null<MainWindow*> window);
	~Keys() override;

	void activateForMx();

	bool handle(QObject *receiver, QEvent *event);
	bool handleWindowHints(QWidget *receiver, QKeyEvent *event, int key);
	bool layerKey(const QKeyEvent &event, not_null<QWidget*> layer, bool motion);
	[[nodiscard]] bool scrollShift(const QKeyEvent &event) const;
	void scrollKey(
		not_null<QWidget*> view,
		QWidget *layer,
		int delta,
		ScrollStyle style,
		ScrollPress press);
#ifdef Q_OS_MAC
	[[nodiscard]] bool swallowNativeRepeat(int physical) const;
#endif // Q_OS_MAC
	[[nodiscard]] bool ownsChatListFocus() const;
	void fullscreenChanged(bool fullscreen);
	[[nodiscard]] bool isNormal() const { return _normal; }
	void acceptMusicFilter() { enterNormal(true, false); }
	[[nodiscard]] int statusBarHeight() const;
	void updateLayout(QRect body);
	void refreshColumns();
	void raiseChrome();
	[[nodiscard]] ModalNotices::DeliveryContext deliveryContext() const;
	void setStatusMessage(QString text, bool isError, int durationMs, bool persistent);
	void refreshNoticeIndicator();
	void showNoticeLayer(std::unique_ptr<Ui::LayerWidget> layer, bool isHistory);
	void closeFilterLayer(not_null<Ui::LayerWidget*> layer);

protected:
	[[nodiscard]] bool ownsHalfPage(QObject *receiver, const QKeyEvent &event) const;
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	[[nodiscard]] Window::SessionController *owner() const;
	[[nodiscard]] QWidget *windowFocusWidget() const;
	[[nodiscard]] Target currentTarget(
		QObject *receiver,
		bool allowUnmapped = false) const;
	[[nodiscard]] Target activeTarget() const;
	[[nodiscard]] Ui::RpWidget *hintRoot() const;
	void startWindowHints(bool menus);
	void showHintHydra(WindowHintTarget target);
	[[nodiscard]] Dialogs::InnerWidget *liveChatCursor(
		Window::SessionController *controller) const;
	[[nodiscard]] bool chromeVisible() const;
	[[nodiscard]] KeyUse classify(
		const QKeyEvent &event,
		int key,
		const Target &target) const;
	void clearPrefix(RepeatPolicy keepMotion = RepeatPolicy::Never, bool keepChatCursor = false);
	void enterNormal(bool silent = true, bool clearMusicFilter = true);
	void enterInsert(bool silent = true);
	void showFeedback(QString text, bool isError = false, int durationMs = 0);
	void schedulePendingNoticeFlush();
	void scheduleUnreadRefresh();
	void refreshUnreadSummary();
	void setZenMode(bool enabled);
	void showUnreadBuffer(const Target &target);
	void showTopicPicker(bool unreadOnly, const Target &target);
	void showWorkModePicker(ModalChoice::Mode mode, const Target &target);
	void stepTopic(const Target &target, int delta, bool unreadOnly);
	void refreshStatusBar();
	void setNormalComposer(QTextEdit *edit);
	void showWhichKey();
	void hideWhichKey();
	void stroke(KeyRepeat::Stroke press, const Target &target);
	void repeat(const QKeyEvent &event, QObject *receiver);
	void dispatch(Action action, const Target &target, int count, ScrollPress press = {});
	[[nodiscard]] std::optional<ScrollReadout> readScroll(QWidget *view, QWidget *layer) const;
	[[nodiscard]] bool advanceScroll(crl::time now);
	void cancelScroll();
	void showHelpLayer(bool startOnAllBindings, const Target &target);
	void showDescribeKeyResult(const Chord &chord, const Target &target);
	void showDescribeCommandResult(Action action, const Target &target);
	void openPendingMx();
	void showPalette(bool describe, const Target &target, bool fromInsert);
	void showKeyLayer(std::unique_ptr<Ui::LayerWidget> layer, bool rememberFocus = false);
	void rememberFilterFocus(not_null<Ui::LayerWidget*> layer);
	void closeKeyLayers();
	void watchUserKeymap();

	const not_null<MainWindow*> _window;
	QPointer<ModalUi::ModalStatusBar> _statusBar;
	ModalStatusLayout _statusLayout;
	QPointer<ModalUi::WhichKeyOverlay> _whichKey;
	QPointer<Ui::LayerWidget> _hintHydra;
	QPointer<Ui::LayerWidget> _filterFocusLayer;
	Fn<void()> _restoreFilterFocus;
	QPointer<QTextEdit> _normalComposer;
	QPointer<QWidget> _preeditInput;
	QTimer _pendingMx;
	struct ChatCursor {
		QPointer<Dialogs::InnerWidget> list;
		Dialogs::Key row;
		QPoint pointer;
	};
	ChatCursor _chatCursor;
	bool _steppingFolders = false;
	int _composerCursorWidth = 0;
	QTimer _whichKeyTimer;
	QTimer _feedbackTimer;
	QTimer _unreadRefreshTimer;
	QFileSystemWatcher _keymapWatcher;
	MessageHints _hints;

	Chord _prefix;
	std::vector<EffectiveBinding> _frozenEffective;
	int _count = 0;
	QSet<int> _held;
	KeyRepeat::HeldMotion<Action> _motion;
	KeyRepeat::HeldMotion<int> _layerMotion;
	struct PixelScroll {
		QPointer<QWidget> view;
		QPointer<QWidget> layer;
		QPointer<QWidget> focus;
		KeyScroll::Motion motion;
		int physical = 0;
		int expectedTop = 0;
		bool boostable = false;
	};
	PixelScroll _pixel;
	uint64 _scrollRevision = 0;
	Ui::Animations::Basic _scrollFrame{ [this](crl::time now) { return advanceScroll(now); } };
	bool _normal = true; // Starts in Normal mode when modal keys are enabled.
	bool _inspect = false;
	bool _swallowNext = false;
	bool _zenMode = false;
	ModalZen::WindowStateSnapshot _zenSavedWindow;
	base::weak_ptr<Window::SessionController> _zenController;
	ModalUnread::UnreadSummary _unreadSummary;
	bool _unreadKnown = false;
	std::map<PeerId, std::pair<MsgId, MsgId>> _topicHistory;
	enum class ActiveLayer {
		None,
		Cheatsheet,
		AllBindings,
		Palette,
		DescribeCommandPicker,
		DescribeKey,
		DescribeCommand,
		StockShortcuts,
		UnreadBuffer,
		TopicPicker,
		PeekPicker,
		WorkModePicker,
		Notice,
		NoticeHistory,
	};
	[[nodiscard]] ActiveLayer visibleLayer() const;
	ActiveLayer _activeLayer = ActiveLayer::None;
	std::vector<QPointer<Ui::LayerWidget>> _keyLayers;
	std::vector<std::pair<QPointer<Ui::LayerWidget>, ActiveLayer>> _noticeLayers;
	QPointer<Ui::LayerStackWidget> _pendingFlushLayer;
	uint64 _noticePresentation = 0;
	bool _describeKeyHasDetails = false;
	QString _feedbackText;
	bool _feedbackError = false;
	QString _persistentCue;
	bool _flushScheduled = false;
	QRect _lastBody;
	uint64 _revision = 0;
	rpl::lifetime _sessionLifetime;
	rpl::lifetime _lifetime;
};

constexpr auto kKeysObjectName = "purple-modal-keys";

Keys *FindKeys(MainWindow *window) {
	return static_cast<Keys*>(window->findChild<QObject*>(
		QString::fromLatin1(kKeysObjectName),
		Qt::FindDirectChildrenOnly));
}

Keys *EnsureKeys(not_null<MainWindow*> window) {
	if (const auto existing = FindKeys(window.get())) {
		return existing;
	}
	return new Keys(window);
}

Keys::Keys(not_null<MainWindow*> window)
: QObject(window)
, _window(window) {
	setObjectName(QString::fromLatin1(kKeysObjectName));
	_statusBar = Ui::CreateChild<ModalUi::ModalStatusBar>(_window->bodyWidget());
	_whichKey = Ui::CreateChild<ModalUi::WhichKeyOverlay>(_window->bodyWidget());
	_whichKey->hide();
	_hints.setChanged([=] { refreshStatusBar(); });

	_whichKeyTimer.setSingleShot(true);
	QObject::connect(&_whichKeyTimer, &QTimer::timeout, this, [=] { showWhichKey(); });
	_feedbackTimer.setSingleShot(true);
	QObject::connect(&_feedbackTimer, &QTimer::timeout, this, [=] {
		_feedbackText.clear();
		_feedbackError = false;
		refreshStatusBar();
	});
	_unreadRefreshTimer.setSingleShot(true);
	QObject::connect(&_unreadRefreshTimer, &QTimer::timeout, this, [=] {
		refreshUnreadSummary();
	});

	qApp->installEventFilter(this);

	QObject::connect(qApp, &QApplication::focusChanged, this, [=](QWidget *old, QWidget *now) {
		if (old != now && old == _preeditInput) {
			_preeditInput = nullptr;
		}
		const auto inThisWindow = (old && old->window() == _window)
			|| (now && now->window() == _window);
		if (!inThisWindow) {
			return;
		}
		if (const auto hydra = _hintHydra.data(); hydra && now && now != hydra
			&& !hydra->isAncestorOf(now)) {
			hydra->closeLayer();
			return;
		}
		if (Enabled() && _normal && now && now->window() == _window
			&& !_window->controller().isLayerShown()) {
			if (const auto current = owner(); current && MusicSearchContains(current, now)) {
				enterInsert(true);
				return;
			}
		}
		clearPrefix();
		// Stay in Normal mode across eligible surfaces; reflect Insert if focus moved to an input outside Normal.
		if (now && now->window() == _window) {
			refreshStatusBar();
			schedulePendingNoticeFlush();
		}
	});
	QObject::connect(qGuiApp, &QGuiApplication::applicationStateChanged,
		this, [=](Qt::ApplicationState state) {
			if (state != Qt::ApplicationActive) {
				_held.clear();
				clearPrefix();
			}
		});

	const auto closeAllNoticeLayers = [=] {
		auto list = std::move(_noticeLayers);
		_noticeLayers.clear();
		for (auto i = list.rbegin(); i != list.rend(); ++i) {
			if (i->first) {
				i->first->closeLayer();
			}
		}
	};

	Core::App().passcodeLockValue() | rpl::on_next([=](bool locked) {
		_held.clear();
		if (locked) {
			++_revision;
			_pendingMx.stop();
			const auto guard = QPointer(this);
			if (_zenMode) {
				setZenMode(false);
			}
			closeKeyLayers();
			if (!guard) {
				return;
			}
			closeAllNoticeLayers();
			if (!guard) {
				return;
			}
		}
		clearPrefix();
		_window->updateControlsGeometry();
		refreshStatusBar();
		if (!locked) {
			schedulePendingNoticeFlush();
		}
	}, _lifetime);

	Purple::PrivacyScreenChanges() | rpl::on_next([=](bool active) {
		_held.clear();
		if (active) {
			++_revision;
			_pendingMx.stop();
			const auto guard = QPointer(this);
			closeKeyLayers();
			if (!guard) {
				return;
			}
			closeAllNoticeLayers();
			if (!guard) {
				return;
			}
		}
		if (!active && Enabled() && !Core::App().passcodeLocked()
			&& !_window->controller().locked()) {
			enterNormal(true, false);
		} else {
			clearPrefix();
		}
		_window->updateControlsGeometry();
		refreshStatusBar();
		if (!active) {
			schedulePendingNoticeFlush();
		}
	}, _lifetime);
	Purple::PeekCountdownChanges() | rpl::on_next([=] {
		_motion.cancel();
		_layerMotion.cancel();
		cancelScroll();
		schedulePendingNoticeFlush();
	}, _lifetime);

	anim::Disables() | rpl::filter([](bool disabled) {
		return disabled;
	}) | rpl::on_next([=] {
		cancelScroll();
	}, _lifetime);

	Core::App().screenIsLockedValue() | rpl::filter([](bool locked) {
		return locked;
	}) | rpl::on_next([=] {
		_pendingMx.stop();
		if (_hintHydra) {
			_hintHydra->closeLayer();
		}
		_held.clear();
		clearPrefix();
	}, _lifetime);

	EnabledChanges.events() | rpl::on_next([=](bool enabled) {
		++_revision;
		_pendingMx.stop();
		_held.clear();
		const auto guard = QPointer(this);
		if (enabled) {
			ReloadKeymapStore();
			watchUserKeymap();
			enterNormal(true);
		} else {
			setZenMode(false);
			_feedbackTimer.stop();
			_feedbackText.clear();
			closeKeyLayers();
			if (!guard) {
				return;
			}
			closeAllNoticeLayers();
		}
		if (guard) {
			clearPrefix();
			_window->updateControlsGeometry();
			refreshStatusBar();
		}
	}, _lifetime);

	KeymapChanges.events() | rpl::on_next([=] {
		clearPrefix();
		if (!Keymap().error.isEmpty()) {
			showFeedback(u"keys.edn error: "_q + Keymap().error, true);
		}
		refreshStatusBar();
	}, _lifetime);

	window->controller().boxShownValue() | rpl::on_next([=](bool shown) {
		const auto closedNotice = !shown && !_noticeLayers.empty();
		if (!shown) {
			_activeLayer = ActiveLayer::None;
			_describeKeyHasDetails = false;
		}
		clearPrefix();
		refreshStatusBar();
		if (!shown && !closedNotice) {
			schedulePendingNoticeFlush();
		}
	}, _lifetime);

	window->controller().sessionControllerValue(
	) | rpl::on_next([=](Window::SessionController *owner) {
		++_revision;
		_pendingMx.stop();
		const auto guard = QPointer(this);
		closeKeyLayers();
		if (!guard) {
			return;
		}
		closeAllNoticeLayers();
		if (!guard) {
			return;
		}
		_feedbackTimer.stop();
		_feedbackText.clear();
		_persistentCue.clear();
		if (_zenMode) {
			setZenMode(false);
		}
		clearPrefix();
		_sessionLifetime.destroy();
		_unreadKnown = false;
		_unreadSummary = {};
		_topicHistory.clear();
		_window->updateControlsGeometry();
		refreshStatusBar();
		schedulePendingNoticeFlush();
		if (!owner) {
			return;
		}
		const auto recordActiveTopic = [=] {
			const auto active = owner->activeChatCurrent();
			if (const auto topic = active.topic()) {
				const auto peerId = topic->peer()->id;
				const auto rootId = topic->rootId();
				auto &slot = _topicHistory[peerId];
				if (slot.first != rootId) {
					slot.second = slot.first;
					slot.first = rootId;
				}
			}
		};
		recordActiveTopic();
		if (const auto chatsList = owner->session().data().chatsList()) {
			rpl::merge(
				chatsList->unreadStateChanges() | rpl::to_empty,
				owner->session().data().chatsListChanges() | rpl::to_empty
			) | rpl::on_next([=] {
				scheduleUnreadRefresh();
			}, _sessionLifetime);
		}
		StateChanges() | rpl::on_next([=] {
			if (_chatCursor.row && !liveChatCursor(this->owner())) {
				_chatCursor = {};
				refreshStatusBar();
			}
			scheduleUnreadRefresh();
			closeAllNoticeLayers();
		}, _sessionLifetime);
		refreshUnreadSummary();

		const auto contextChanged = [=](RepeatPolicy keepMotion) {
			++_revision;
			_pendingMx.stop();
			recordActiveTopic();
			if (_zenMode && !owner->activeChatCurrent().thread()) {
				owner->setPurpleZenHidden(true);
			}
			clearPrefix(keepMotion);
		};
		const auto folderMotion = [=] {
			return _steppingFolders ? RepeatPolicy::FolderNavigation : RepeatPolicy::Never;
		};
		owner->activeChatEntryChanges() | rpl::on_next([=](auto) {
			contextChanged(_steppingFolders ? folderMotion() : RepeatPolicy::ChatNavigation);
		}, _sessionLifetime);
		owner->activeChatsFilter() | rpl::on_next([=](FilterId) {
			contextChanged(folderMotion());
		}, _sessionLifetime);
		rpl::merge(
			owner->openedFolder().changes() | rpl::to_empty,
			owner->shownForum().changes() | rpl::to_empty,
			owner->openedCommunity().changes() | rpl::to_empty
		) | rpl::on_next([=] {
			contextChanged(RepeatPolicy::Never);
		}, _sessionLifetime);
	}, _lifetime);

	watchUserKeymap();
	QObject::connect(&_keymapWatcher, &QFileSystemWatcher::fileChanged, this, [=](const QString &) {
		QTimer::singleShot(80, this, [=] {
			ReloadKeymapStore();
			watchUserKeymap();
			if (Keymap().error.isEmpty()) {
				showFeedback(u"Reloaded keys.edn"_q);
			}
		});
	});
	QObject::connect(&_keymapWatcher, &QFileSystemWatcher::directoryChanged, this, [=](const QString &) {
		if (QFileInfo::exists(Keymap().userPath)
				&& !_keymapWatcher.files().contains(Keymap().userPath)) {
			watchUserKeymap();
			ReloadKeymapStore();
		}
	});

	if (Enabled() && !Keymap().error.isEmpty()) {
		showFeedback(u"keys.edn error: "_q + Keymap().error, true);
	}
	_window->updateControlsGeometry();
	refreshStatusBar();
}

Keys::~Keys() {
	setNormalComposer(nullptr);
	if (qApp) {
		qApp->removeEventFilter(this);
	}
}

void Keys::watchUserKeymap() {
	const auto path = Keymap().userPath;
	if (path.isEmpty()) {
		return;
	}
	const auto dir = QFileInfo(path).absolutePath();
	if (QFileInfo::exists(dir) && !_keymapWatcher.directories().contains(dir)) {
		_keymapWatcher.addPath(dir);
	}
	if (QFileInfo::exists(path) && !_keymapWatcher.files().contains(path)) {
		_keymapWatcher.addPath(path);
	}
}

bool Keys::ownsHalfPage(QObject *receiver, const QKeyEvent &event) const {
	if (!ListFilter::HalfPageDirection(event.key(), event.modifiers())) {
		return false;
	}
	const auto focus = QApplication::focusWidget();
	return focus && focus->window() == _window && focus != _preeditInput
		&& (receiver == focus || receiver == _window->windowHandle())
		&& focus->isVisible() && focus->isEnabled() && owner()
		&& (ListFilter::HandlesHalfPage(focus, Enabled())
			|| (Enabled() && _normal && activeTarget().list));
}

bool Keys::eventFilter(QObject *watched, QEvent *event) {
	if (Test::TryPurpleNoticeProbe(_window, watched, event)) {
		return true;
	}
	if (watched == _window && event->type() == QEvent::WindowActivate) {
		if (_pendingMx.isActive()) {
			QTimer::singleShot(0, this, [=] { openPendingMx(); });
		}
		schedulePendingNoticeFlush();
	}
	const auto type = event->type();
	if (type == QEvent::ShortcutOverride
		&& ownsHalfPage(watched, *static_cast<QKeyEvent*>(event))) {
		event->accept();
		return true;
	}
#ifdef Q_OS_MAC
	if (type == QEvent::InputMethodQuery && watched == _normalComposer
		&& watched == QApplication::focusWidget() && Enabled() && _normal && owner()) {
		const auto query = static_cast<QInputMethodQueryEvent*>(event);
		if (query->queries().testFlag(Qt::ImEnabled)) {
			query->setValue(Qt::ImEnabled, false);
			query->accept();
			return true;
		}
	}
#endif // Q_OS_MAC
	if (watched->isWidgetType() && static_cast<QWidget*>(watched)->window() == _window) {
		if ((type == QEvent::Move || type == QEvent::Resize
			|| type == QEvent::Show || type == QEvent::Hide)
			&& _statusLayout.tracks(static_cast<QWidget*>(watched))) {
			refreshColumns();
		}
		if (const auto hydra = _hintHydra.data(); hydra && type == QEvent::MouseButtonPress
			&& watched != hydra && !hydra->isAncestorOf(static_cast<QWidget*>(watched))) {
			hydra->closeLayer();
		}
		if (_hints.windowActive() && (type == QEvent::Wheel || type == QEvent::TouchBegin
				|| type == QEvent::MouseButtonPress)) {
			_hints.clear();
			refreshStatusBar();
		} else if (_hints.windowActive() && WindowHintGeometryEvent(type)
			&& _hints.affectedBy(static_cast<QWidget*>(watched))) {
			_hints.geometryChanged();
		}
		if (_chatCursor.row) {
			const auto list = _chatCursor.list.data();
			const auto viewport = list ? list->parentWidget() : nullptr;
			const auto widget = static_cast<QWidget*>(watched);
			const auto hovered = (type == QEvent::MouseMove) && viewport
				&& (viewport == widget || viewport->isAncestorOf(widget))
				&& static_cast<QMouseEvent*>(event)->globalPosition().toPoint() != _chatCursor.pointer;
			if (!list || hovered || type == QEvent::MouseButtonPress
				|| type == QEvent::TouchBegin || type == QEvent::Wheel
				|| (watched == list && (type == QEvent::Hide
					|| (type == QEvent::Paint && !liveChatCursor(owner()))))) {
				_chatCursor = {};
				refreshStatusBar();
			}
		}
		if (type == QEvent::KeyPress || type == QEvent::ShortcutOverride
			|| type == QEvent::KeyRelease) {
			const auto key = static_cast<QKeyEvent*>(event);
			const auto physical = PhysicalIdentity(*key);
			if (_pixel.physical && _pixel.boostable && key->key() == Qt::Key_Shift) {
				if (type != QEvent::ShortcutOverride && !key->isAutoRepeat()) {
					_pixel.motion.setBoost(crl::now(), type == QEvent::KeyPress);
				}
				return false;
			}
			if (type == QEvent::KeyPress && !key->isAutoRepeat()) {
				ClaimedKeys.erase(physical);
				_held.remove(physical);
				_motion.cancel();
				_layerMotion.cancel();
				cancelScroll();
			} else if (ClaimedKeys.contains(physical) && handle(watched, event)) {
				return true;
			}
		} else if (type == QEvent::MouseButtonPress
			|| type == QEvent::Wheel || type == QEvent::TouchBegin) {
			_motion.cancel();
			_layerMotion.cancel();
			cancelScroll();
		}
	}
	// Clicking directly into a message composer enters Insert mode so mouse typing works immediately.
	if (event->type() == QEvent::MouseButtonPress
			&& Enabled()
			&& _normal
			&& !_window->controller().isLayerShown()
			&& watched->isWidgetType()) {
		const auto widget = static_cast<QWidget*>(watched);
		if (widget->window() == _window) {
			if (const auto edit = KeyboardAttachment::Composer(widget);
				edit && FindTarget(owner(), edit).focus) {
				enterInsert(true);
			}
		}
	}
	return QObject::eventFilter(watched, event);
}

Window::SessionController *UnlockedSession(const Window::Controller &window) {
	const auto current = window.sessionController();
	if (!current || Core::App().passcodeLocked() || Core::App().screenIsLocked()
		|| window.locked() || Purple::PrivacyScreenActiveAny()
		|| PeekCountdownPending() || QApplication::activeModalWidget()) {
		return nullptr;
	}
	const auto &session = current->session();
	const auto &account = session.account();
	return (!account.loggingOut() && account.maybeSession() == &session)
		? current
		: nullptr;
}

Window::SessionController *Keys::owner() const {
	const auto &window = _window->controller();
	if (QApplication::activeWindow() != _window
		|| Core::App().activeWindow() != &window
		|| QApplication::activePopupWidget()) {
		return nullptr;
	}
	return UnlockedSession(window);
}

bool Keys::chromeVisible() const {
	return Enabled()
		&& !Core::App().passcodeLocked()
		&& !_window->controller().locked()
		&& !Purple::PrivacyScreenActive(_window)
		&& _window->controller().sessionController() != nullptr;
}

int Keys::statusBarHeight() const {
	return chromeVisible() ? ModalUi::ModalStatusBar::PreferredHeight() : 0;
}

void Keys::refreshColumns() {
	if (_statusBar && chromeVisible()) {
		_statusBar->setColumns(_statusLayout.measure(_window));
	}
}

void Keys::updateLayout(QRect body) {
	_lastBody = body;
	if (!_statusBar || !_whichKey) {
		return;
	}
	if (!chromeVisible()) {
		_statusBar->hide();
		_whichKey->hide();
		return;
	}
	const auto h = ModalUi::ModalStatusBar::PreferredHeight();
	_statusBar->setGeometry(body.x(), body.y() + body.height() - h, body.width(), h);
	refreshColumns();
	_statusBar->show();
	if (_whichKey->isVisible()) {
		const auto above = QRect(body.x(), body.y(), body.width(), std::max(0, body.height() - h));
		_whichKey->updateBounds(above);
	}
	raiseChrome();
}

void Keys::raiseChrome() {
	for (const auto child : _window->bodyWidget()->children()) {
		const auto stack = dynamic_cast<Ui::LayerStackWidget*>(child);
		const auto layer = stack ? stack->topShownLayer() : nullptr;
		if (layer && layer->geometry().top() <= 0
			&& layer->geometry().bottom() >= stack->rect().bottom()) {
			_statusBar->stackUnder(stack);
			_whichKey->stackUnder(stack);
			return;
		}
	}
	if (_statusBar && _statusBar->isVisible()) {
		_statusBar->raise();
	}
	if (_whichKey && _whichKey->isVisible()) {
		_whichKey->raise();
	}
}

Target Keys::currentTarget(QObject *receiver, bool allowUnmapped) const {
	const auto focused = QApplication::focusWidget();
	const auto focus = (allowUnmapped && !focused) ? _window.get() : focused;
	const auto current = owner();
	const auto eligible = focus && focus->isVisible() && focus->isEnabled()
		&& focus->window() == _window && (receiver == focus || !focused) && current;
	if (!eligible) {
		return {};
	}
	if (!_window->controller().isLayerShown()) {
		auto target = FindTarget(current, focus);
		if (!target.focus && allowUnmapped) {
			return { .focus = focus, .controller = current };
		}
		if (target.focus && !target.list) {
			target.chatCursorAvailable = (liveChatCursor(current) != nullptr);
		}
		return target;
	}
	const auto dialog = Enabled() ? FindChatMusicKeyTarget(current, focus) : nullptr;
	return dialog ? Target{
		.focus = focus,
		.paneLabel = u"Music"_q,
		.contextMap = MapKind::Music,
		.contextName = u"music"_q,
		.controller = current,
		.musicDialog = dialog,
		.overLayer = true,
	} : allowUnmapped
		? Target{ .focus = focus, .controller = current, .overLayer = true }
		: Target();
}

Dialogs::InnerWidget *Keys::liveChatCursor(Window::SessionController *controller) const {
	if (!_chatCursor.list || !_normal || !Enabled() || !controller || controller != owner()
		|| _window->controller().isLayerShown()) {
		return nullptr;
	}
	const auto list = ChatsInnerList(controller);
	if (!list || list != _chatCursor.list || !list->isVisible()) {
		return nullptr;
	}
	const auto key = list->purpleKeyboardSelection();
	if (!key || key != _chatCursor.row) {
		return nullptr;
	}
	const auto history = key.owningHistory();
	return (history && history->purpleHiddenFromView()) ? nullptr : list;
}

QWidget *Keys::windowFocusWidget() const {
	const auto appFocus = QApplication::focusWidget();
	if (appFocus && appFocus->window() == _window) {
		return appFocus;
	}
	const auto winFocus = _window->focusWidget();
	return (winFocus && winFocus->window() == _window && winFocus->isVisibleTo(_window))
		? winFocus
		: nullptr;
}

Target Keys::activeTarget() const {
	const auto focus = windowFocusWidget();
	const auto current = _window->controller().sessionController();
	return (focus && current)
		? FindTarget(current, focus)
		: Target();
}

Ui::RpWidget *Keys::hintRoot() const {
	if (!owner()) {
		return nullptr;
	}
	const auto body = _window->bodyWidget();
	for (const auto child : body->children()) {
		if (const auto stack = dynamic_cast<Ui::LayerStackWidget*>(child);
			stack && stack->isVisible()) {
			return const_cast<Ui::LayerWidget*>(stack->topShownLayer());
		}
	}
	return _window->controller().isLayerShown() ? nullptr : body;
}

void Keys::startWindowHints(bool menus) {
	const auto current = owner();
	if (!current || !_normal) {
		return;
	}
	const auto guard = QPointer(this);
	const auto original = base::make_weak(current);
	clearPrefix();
	if (!guard || !original || owner() != original.get()) {
		return;
	}
	if (_hints.startWindow(hintRoot(), &current->session(), windowFocusWidget(), menus)) {
		refreshStatusBar();
	} else {
		showFeedback(u"No clickable targets"_q);
	}
}

bool Keys::handleWindowHints(QWidget *receiver, QKeyEvent *event, int key) {
	const auto current = owner();
	if (!current || !_normal || _hintHydra || receiver == _preeditInput) {
		return false;
	}
	const auto combo = KeyStroke(*event, key);
	const auto mods = event->modifiers() & ~Qt::KeypadModifier;
	const auto active = _hints.windowActive();
	const auto cancel = (key == Qt::Key_Escape && !mods) || combo == kCtrlG;
	auto menus = false;
	if (active) {
		if (!cancel && mods != Qt::NoModifier && mods != Qt::ShiftModifier) {
			return false;
		}
	} else {
		if (!_prefix.empty() || _inspect || _hints.active()
			|| (mods != Qt::NoModifier && mods != Qt::ShiftModifier)) {
			return false;
		}
		const auto focus = QApplication::focusWidget();
		if (focus && focus != _normalComposer && (qobject_cast<QLineEdit*>(focus)
			|| qobject_cast<QTextEdit*>(focus) || qobject_cast<QPlainTextEdit*>(focus))) {
			return false;
		}
		const auto target = focus ? FindTarget(current, focus) : Target();
		const auto bindings = EffectiveBindings(true, target.contextMap);
		const auto found = ranges::find_if(bindings, [=](const EffectiveBinding &binding) {
			return (binding.action == Action::WindowHint || binding.action == Action::WindowHintMenu)
				&& binding.keys.size() == 1
				&& binding.keys.front() == combo;
		});
		if (found == end(bindings)) {
			return false;
		}
		menus = (found->action == Action::WindowHintMenu);
	}
	event->accept();
	if (event->type() != QEvent::KeyPress || event->isAutoRepeat()) {
		return true;
	}
	const auto physical = PhysicalIdentity(*event);
	_held.insert(physical);
	ClaimedKeys.emplace(physical, nullptr);
	if (!active) {
		startWindowHints(menus);
	} else if (cancel) {
		clearPrefix();
	} else {
		const auto guard = QPointer(this);
		const auto result = _hints.typeWindow(key, hintRoot(), &current->session(), [=](WindowHintTarget target) {
			if (guard) {
				guard->showHintHydra(std::move(target));
			}
		});
		if (guard) {
			if (result == MessageHints::Input::LeaveNormal) {
				enterInsert(true);
			} else if (result == MessageHints::Input::Unknown) {
				showFeedback(u"Unknown hint key"_q);
			}
			refreshStatusBar();
		}
	}
	return true;
}

void Keys::showHintHydra(WindowHintTarget target) {
	const auto current = owner();
	const auto root = QPointer(hintRoot());
	if (!current || !root) {
		return;
	}
	const auto original = base::make_weak(current);
	const auto guard = QPointer(this);
	const auto allowed = [=] {
		return guard && original && root && guard->owner() == original.get()
			&& guard->hintRoot() == root && guard->_normal && Enabled();
	};
	auto menu = target.nativeMenu ? target.nativeMenu() : WindowHintTarget::Menu();
	if (!allowed() || !target.current()) {
		return;
	}
	if ((!menu || menu->empty()) && !target.activate && !target.fullMenu) {
		showFeedback(u"No actions for this target"_q);
		return;
	}
	const auto watched = target.messages;
	const auto widget = target.widget;
	const auto oldFocus = QPointer(windowFocusWidget());
	const auto stale = [=] {
		if (allowed()) {
			guard->showFeedback(u"Hint target changed"_q);
		}
	};
	auto layer = CreateHintHydra(std::move(target), std::move(menu), allowed, stale);
	const auto ref = QPointer(layer.get());
	_keyLayers.push_back(ref);
	_hintHydra = ref;
	ref->setParent(root);
	ref->setClosedCallback([=] {
		if (guard && guard->_hintHydra == ref) {
			guard->_hintHydra = nullptr;
		}
		if (ref) {
			ref->hide();
			ref->deleteLater();
		}
		if (allowed() && oldFocus && oldFocus->isVisible()) {
			oldFocus->setFocus(Qt::OtherFocusReason);
		}
	});
	const auto expired = [=] {
		if (ref) {
			ref->closeLayer();
			stale();
		}
	};
	if (widget) {
		QObject::connect(widget, &QObject::destroyed, ref.data(), expired);
	}
	auto &data = current->session().data();
	const auto id = [](auto item) { return item->fullId(); };
	rpl::merge(
		data.itemRemoved() | rpl::map(id),
		data.itemDataChanges() | rpl::map(id)
	) | rpl::on_next([=](FullMsgId id) {
		if (ranges::contains(watched, id)) {
			expired();
		}
	}, ref->lifetime());
	const auto raw = layer.release();
	raw->parentResized();
	raw->show();
	raw->raise();
	raw->setInnerFocus();
}

bool Keys::ownsChatListFocus() const {
	return _normal
		&& Enabled()
		&& currentTarget(QApplication::focusWidget()).list;
}

void Keys::showFeedback(QString text, bool isError, int durationMs) {
	_feedbackText = std::move(text);
	_feedbackError = isError;
	const auto ms = (durationMs > 0) ? durationMs : (isError ? 7000 : kFeedbackDurationMs);
	_feedbackTimer.start(ms);
	refreshStatusBar();
}

void Keys::schedulePendingNoticeFlush() {
	if (_flushScheduled || !_noticeLayers.empty() || !Enabled()
		|| !Purple::PendingPurpleNoticeCount(
			_window->controller().maybeSession())) {
		return;
	}
	_flushScheduled = true;
	const auto guard = QPointer(this);
	QTimer::singleShot(0, this, [guard] {
		if (!guard) {
			return;
		}
		guard->_flushScheduled = false;
		if (!guard->_noticeLayers.empty()) {
			return;
		}
		for (const auto child : guard->_window->bodyWidget()->children()) {
			if (const auto stack = dynamic_cast<Ui::LayerStackWidget*>(child)) {
				if (guard->_pendingFlushLayer != stack) {
					guard->_pendingFlushLayer = stack;
					const auto presentation = guard->_noticePresentation;
					QObject::connect(stack, &QObject::destroyed, guard.data(), [=] {
						if (guard && guard->_noticePresentation == presentation) {
							guard->schedulePendingNoticeFlush();
						}
					});
				}
				return;
			}
		}
		Purple::MaybeFlushPendingNotices(guard->_window);
	});
}

ModalNotices::DeliveryContext Keys::deliveryContext() const {
	const auto focus = windowFocusWidget();
	const auto target = activeTarget();
	const auto inForeignInput = focus
		&& !target.focus
		&& focus->testAttribute(Qt::WA_InputMethodEnabled);
	auto hasPreedit = false;
	if (const auto te = qobject_cast<QTextEdit*>(focus)) {
		if (const auto layout = te->textCursor().block().layout()) {
			hasPreedit = !layout->preeditAreaText().isEmpty();
		}
	}
	const auto hasBox = _window->controller().isLayerShown()
		|| _activeLayer != ActiveLayer::None
		|| Purple::PeekCountdownPending()
		|| QApplication::activePopupWidget() != nullptr
		|| QApplication::activeModalWidget() != nullptr;
	return {
		.modalEnabled = Enabled(),
		.passcodeLocked = Core::App().passcodeLocked() || _window->controller().locked(),
		.privacyScreenActive = Purple::PrivacyScreenActiveAny() || Purple::PrivacyScreenActive(_window),
		.inInsertMode = !_normal || inForeignInput,
		.hasImePreedit = hasPreedit,
		.hasPendingPrefix = !_prefix.empty() || _count > 0 || _inspect || _hints.active(),
		.hasBlockingLayerOrBox = hasBox,
		.inZenMode = _zenMode,
		.statusBarVisible = chromeVisible() && !hasBox,
		.canInterruptWindow = _window->isActiveWindow() && _held.isEmpty(),
	};
}

void Keys::setStatusMessage(
		QString text,
		bool isError,
		int durationMs,
		bool persistent) {
	if (persistent) {
		_persistentCue = text;
		refreshStatusBar();
		return;
	}
	showFeedback(std::move(text), isError, durationMs);
}

void Keys::refreshNoticeIndicator() {
	refreshStatusBar();
	schedulePendingNoticeFlush();
}

Keys::ActiveLayer Keys::visibleLayer() const {
	for (const auto &[layer, kind] : _noticeLayers) {
		const auto stack = layer
			? dynamic_cast<Ui::LayerStackWidget*>(layer->parentWidget())
			: nullptr;
		if (stack && stack->topShownLayer() == layer.data()) {
			return kind;
		}
	}
	return _activeLayer;
}

void Keys::showNoticeLayer(std::unique_ptr<Ui::LayerWidget> layer, bool isHistory) {
	if (!layer) {
		return;
	}
	const auto guard = QPointer(this);
	const auto kind = isHistory ? ActiveLayer::NoticeHistory : ActiveLayer::Notice;
	const auto raw = layer.get();
	++_noticePresentation;
	_pendingFlushLayer = nullptr;
	_noticeLayers.emplace_back(raw, kind);
	if (isHistory) {
		rememberFilterFocus(raw);
	}
	layer->lifetime().add([guard, raw] {
		if (!guard) {
			return;
		}
		std::erase_if(guard->_noticeLayers, [=](const auto &entry) {
			return !entry.first || entry.first.data() == raw;
		});
		guard->refreshStatusBar();
	});
	_window->showOrHideBoxOrLayer(
		std::move(layer),
		Ui::LayerOption::KeepOther,
		anim::type::normal);
	refreshStatusBar();
}

void Keys::scheduleUnreadRefresh() {
	if (!_unreadRefreshTimer.isActive()) {
		_unreadRefreshTimer.start(80);
	}
}

void Keys::refreshUnreadSummary() {
	const auto controller = _window->controller().sessionController();
	if (!controller) {
		_unreadKnown = false;
		_unreadSummary = {};
		return;
	}
	const auto next = ComputeUnreadSummary(&controller->session());
	const auto changed = !_unreadKnown || (next != _unreadSummary);
	_unreadKnown = true;
	_unreadSummary = next;
	if (changed) {
		refreshStatusBar();
	}
}

void Keys::fullscreenChanged(bool fullscreen) {
	if (!fullscreen && _zenMode) {
		setZenMode(false);
	}
}

void Keys::setZenMode(bool enabled) {
	const auto controller = _window->controller().sessionController();
	if (enabled == _zenMode) {
		return;
	}
	if (enabled) {
		if (!controller) {
			return;
		}
		_zenSavedWindow = {
			.wasFullScreen = _window->isFullScreen(),
			.wasMaximized = _window->windowState().testFlag(Qt::WindowMaximized),
			.normalGeometry = _window->normalGeometry(),
		};
		_zenController = base::make_weak(controller);
		_zenMode = true;
		controller->setPurpleZenHidden(true);
		if (!_window->isFullScreen()) {
			_window->showFullScreen();
		}
		_window->updateControlsGeometry();
		if (controller->activeChatCurrent().thread() && controller->content()) {
			controller->content()->activate();
		}
		refreshStatusBar();
	} else {
		_zenMode = false;
		if (const auto prev = _zenController.get()) {
			prev->setPurpleZenHidden(false);
		}
		if (controller && controller != _zenController.get()) {
			controller->setPurpleZenHidden(false);
		}
		_zenController = nullptr;
		const auto restore = ModalZen::PlanWindowRestore(
			_zenSavedWindow,
			_window->isFullScreen());
		if (restore == ModalZen::RestoreWindowAction::ShowMaximized) {
			_window->showMaximized();
		} else if (restore == ModalZen::RestoreWindowAction::ShowNormalAndRestoreGeometry) {
			_window->showNormal();
			if (_zenSavedWindow.normalGeometry.isValid()) {
				_window->setGeometry(_zenSavedWindow.normalGeometry);
			}
		}
		_window->updateControlsGeometry();
		refreshStatusBar();
	}
}

void Keys::showUnreadBuffer(const Target &target) {
	const auto current = owner();
	if (!current) {
		return;
	}
	if (!_feedbackError) {
		_feedbackText.clear();
		_feedbackTimer.stop();
	}
	const auto guard = QPointer(this);
	const auto weakCtrl = base::make_weak(current);
	const auto sessionWeak = base::make_weak(&current->session());
	_activeLayer = ActiveLayer::UnreadBuffer;
	auto layer = ModalUi::CreateUnreadBufferLayer({
		.session = sessionWeak,
		.items = CollectUnreadBufferItems(&current->session()),
		.onRefresh = [sessionWeak] {
			if (const auto s = sessionWeak.get()) {
				return CollectUnreadBufferItems(s);
			}
			return std::vector<ModalUnread::BufferItem>();
		},
		.onOpenChat = [guard, weakCtrl](PeerId peerId) {
			if (!guard) {
				return;
			}
			QTimer::singleShot(0, guard.data(), [guard, weakCtrl, peerId] {
				const auto ctrl = weakCtrl.get();
				if (!guard || !ctrl || !Enabled() || guard->owner() != ctrl
					|| Core::App().passcodeLocked()
					|| Purple::PrivacyScreenActive(guard->_window)) {
					return;
				}
				if (const auto peer = ctrl->session().data().peerLoaded(peerId)
					; peer && PickerVisible(peer)) {
					ctrl->showPeerHistory(peer);
				}
			});
		},
		.onMarkRead = [guard, weakCtrl](std::vector<PeerId> peerIds) {
			const auto ctrl = weakCtrl.get();
			if (!guard || !ctrl || !Enabled() || guard->owner() != ctrl
				|| Core::App().passcodeLocked()
				|| Purple::PrivacyScreenActive(guard->_window)) {
				return;
			}
			auto &data = ctrl->session().data();
			for (const auto peerId : peerIds) {
				if (const auto peer = data.peerLoaded(peerId); peer && PickerVisible(peer)) {
					if (const auto history = data.historyLoaded(peer)) {
						MarkAsReadMenu::MarkAsReadThread(history);
					}
				}
			}
			if (guard) {
				guard->scheduleUnreadRefresh();
			}
		},
	});
	layer->lifetime().add([guard] {
		if (!guard) return;
		if (guard->_activeLayer == ActiveLayer::UnreadBuffer) {
			guard->_activeLayer = ActiveLayer::None;
			guard->refreshStatusBar();
		}
	});
	showKeyLayer(std::move(layer), true);
	refreshStatusBar();
}

void Keys::showTopicPicker(bool unreadOnly, const Target &target) {
	const auto current = owner();
	const auto forum = ActiveForum(target);
	if (!current || !forum) {
		return;
	}
	forum->preloadTopics();
	forum->requestTopics();
	const auto buildSnapshot = [](not_null<Data::Forum*> liveForum, MsgId activeRootId) {
		auto snap = ModalUi::TopicPickerSnapshot();
		snap.hasMore = !liveForum->topicsList()->loaded();
		for (const auto topic : OrderedForumTopics(liveForum)) {
			const auto unread = topic->chatListUnreadState();
			const auto msg = topic->chatListMessage();
			snap.items.push_back({
				.rootId = topic->rootId(),
				.title = topic->title(),
				.preview = msg ? msg->notificationText().text.simplified() : QString(),
				.iconId = topic->iconId(),
				.colorId = topic->colorId(),
				.unreadCount = unread.messages,
				.mentions = unread.mentions,
				.muted = (unread.messagesMuted > 0 && unread.messagesMuted >= unread.messages),
				.pinned = topic->isPinnedDialog(FilterId(0)),
				.closed = topic->closed(),
				.isGeneral = topic->isGeneral(),
				.active = (topic->rootId() == activeRootId),
				.lastTimestamp = int64_t(topic->adjustedChatListTimeId()),
			});
		}
		return snap;
	};
	const auto activeTopic = target.chat.topic()
		? target.chat.topic()
		: current->activeChatCurrent().topic();
	const auto activeRootId = activeTopic ? activeTopic->rootId() : MsgId(0);
	auto initial = buildSnapshot(forum, activeRootId);
	if (!_feedbackError) {
		_feedbackText.clear();
		_feedbackTimer.stop();
	}
	const auto guard = QPointer(this);
	const auto weakCtrl = base::make_weak(current);
	const auto weakSession = base::make_weak(&current->session());
	const auto peerId = forum->peer()->id;
	using TopicFlag = Data::TopicUpdate::Flag;
	auto updates = rpl::merge(
		forum->topicDestroyed() | rpl::to_empty,
		forum->topicsList()->unreadStateChanges() | rpl::to_empty,
		forum->topicsList()->fullSize().changes() | rpl::to_empty,
		current->session().changes().topicUpdates(TopicFlag::Title | TopicFlag::IconId)
			| rpl::filter([peerId](const Data::TopicUpdate &update) {
				return update.topic->peer()->id == peerId;
			}) | rpl::to_empty);
	_activeLayer = ActiveLayer::TopicPicker;
	auto layer = ModalUi::CreateTopicPickerLayer({
		.session = weakSession,
		.parentPeerId = peerId,
		.parentTitle = forum->peer()->name(),
		.isBot = (forum->bot() != nullptr),
		.startUnreadOnly = unreadOnly,
		.actionLabel = TopicActionLabel(forum),
		.items = std::move(initial.items),
		.hasMore = initial.hasMore,
		.onRefresh = [weakCtrl, weakSession, peerId, buildSnapshot]() {
			const auto s = weakSession.get();
			if (!s) {
				return ModalUi::TopicPickerSnapshot{};
			}
			const auto peer = s->data().peerLoaded(peerId);
			const auto liveForum = peer ? peer->forum() : nullptr;
			if (!liveForum) {
				return ModalUi::TopicPickerSnapshot{};
			}
			const auto ctrl = weakCtrl.get();
			const auto curTopic = ctrl ? ctrl->activeChatCurrent().topic() : nullptr;
			const auto curRootId = curTopic ? curTopic->rootId() : MsgId(0);
			return buildSnapshot(liveForum, curRootId);
		},
		.onLoadMore = [weakSession, peerId] {
			const auto s = weakSession.get();
			if (!s) {
				return;
			}
			const auto peer = s->data().peerLoaded(peerId);
			if (const auto liveForum = peer ? peer->forum() : nullptr) {
				liveForum->requestTopics();
			}
		},
		.onReload = [weakSession, peerId] {
			const auto s = weakSession.get();
			const auto peer = s ? s->data().peerLoaded(peerId) : nullptr;
			if (const auto liveForum = peer ? peer->forum() : nullptr) {
				liveForum->reloadTopics();
			}
		},
		.pageUpdates = forum->chatsListChanges(),
		.updates = std::move(updates),
		.destroyed = forum->destroyed(),
		.onOpenTopic = [guard, weakCtrl, peerId](MsgId rootId) {
			QTimer::singleShot(0, guard.data(), [guard, weakCtrl, peerId, rootId] {
				const auto ctrl = weakCtrl.get();
				if (!guard || !ctrl || !Enabled()
					|| Purple::PrivacyScreenActive(guard->_window)) {
					return;
				}
				const auto peer = ctrl->session().data().peerLoaded(peerId);
				const auto liveForum = peer ? peer->forum() : nullptr;
				if (const auto topic = liveForum ? liveForum->topicFor(rootId) : nullptr) {
					ctrl->showThread(topic);
				}
			});
		},
		.onCreateTopic = [guard, weakCtrl, peerId] {
			QTimer::singleShot(0, guard.data(), [guard, weakCtrl, peerId] {
				const auto ctrl = weakCtrl.get();
				if (!guard || !ctrl || !Enabled() || guard->owner() != ctrl
					|| Core::App().passcodeLocked() || Purple::PrivacyScreenActive(guard->_window)) {
					return;
				}
				const auto peer = ctrl->session().data().peerLoaded(peerId);
				const auto liveForum = peer ? peer->forum() : nullptr;
				CreateTopic(ctrl, liveForum);
			});
		},
	});
	layer->lifetime().add([guard] {
		if (!guard) return;
		if (guard->_activeLayer == ActiveLayer::TopicPicker) {
			guard->_activeLayer = ActiveLayer::None;
			guard->refreshStatusBar();
		}
	});
	showKeyLayer(std::move(layer), true);
	refreshStatusBar();
}

void Keys::showWorkModePicker(ModalChoice::Mode mode, const Target &target) {
	const auto current = target.controller;
	const auto session = base::make_weak(&current->session());
	const auto guard = QPointer(this);
	const auto original = base::make_weak(current);
	const auto revision = _revision;
	const auto origin = target.focus;
	const auto peek = (mode == ModalChoice::Mode::Peek);
	const auto layerKind = peek ? ActiveLayer::PeekPicker : ActiveLayer::WorkModePicker;
	auto names = std::vector<QString>();
	auto config = ModalUi::ChoicePickerConfig{ .mode = mode };
	if (peek) {
		config.title = tr::lng_purple_keys_peek_title(tr::now);
		config.hint = tr::lng_purple_keys_peek_picker_hint(tr::now);
		const auto count = int(PeekDetentsSeconds().size()) + 1;
		for (auto i = 0; i != count; ++i) {
			const auto seconds = PeekDetentSecondsAt(i);
			config.labels.push_back(seconds
				? tr::lng_minutes(tr::now, lt_count, seconds / 60)
				: tr::lng_purple_keys_peek_until(tr::now));
		}
		config.selected = ModalChoice::PeekInitial(
			CurrentPeekState(session.get()),
			QDateTime::currentSecsSinceEpoch(),
			PeekTapSeconds(ActiveSettings()));
		config.status = [=] {
			auto status = ModalUi::ChoicePickerStatus();
			if (const auto live = session.get()) {
				const auto state = CurrentPeekState(live);
				const auto now = QDateTime::currentSecsSinceEpoch();
				if (PeekLive(state, now) && Filtering(live)) {
					status.canEnd = true;
					status.text = PeekUntilStopped(state)
						? tr::lng_purple_keys_peek_until(tr::now)
						: tr::lng_purple_keys_peek_remaining(
							tr::now, lt_time, PeekRemainingText(PeekLeftSeconds(state, now)));
				}
			}
			return status;
		};
	} else {
		config.title = tr::lng_purple_settings_work_mode(tr::now);
		config.hint = tr::lng_purple_keys_work_mode_picker_hint(tr::now);
		const auto &settings = ActiveSettings();
		names = ModalChoice::PresetOrder(settings);
		for (const auto &name : names) {
			const auto preset = settings.preset(name);
			config.labels.push_back(preset
				? PresetTitle(*preset)
				: tr::lng_purple_keys_work_mode_normal(tr::now));
		}
		config.selected = std::max(0, ModalChoice::CurrentPreset(names, CurrentState().activePreset));
		config.status = [=] {
			const auto live = session.get();
			return ModalUi::ChoicePickerStatus{
				.text = (live && AccountWorkModeForSession(live) == AccountWorkMode::Stock)
					? tr::lng_purple_lists_mode_stock(tr::now)
					: QString(),
				.current = ModalChoice::CurrentPreset(names, CurrentState().activePreset),
			};
		};
	}
	config.onPick = [guard, original, revision, origin, peek, names = std::move(names)](
			not_null<Ui::LayerWidget*> layer,
			ModalChoice::Operation operation,
			int selected) {
		const auto panel = QPointer(layer.get());
		QTimer::singleShot(0, guard.data(), [=] {
			if (!guard || !panel || !original || guard->owner() != original.get()
				|| guard->_revision != revision) {
				return;
			}
			const auto stack = dynamic_cast<Ui::LayerStackWidget*>(panel->parentWidget());
			if (!stack || stack->topShownLayer() != panel.data()) {
				return;
			}
			guard->_window->showOrHideBoxOrLayer(
				v::null, Ui::LayerOption::KeepOther, anim::type::instant);
			if (guard && origin && origin->isVisible() && origin->isEnabled()
				&& !guard->_window->controller().isLayerShown()) {
				origin->setFocus(Qt::OtherFocusReason);
			}
			if (!guard || !original || guard->owner() != original.get()
				|| guard->_revision != revision) {
				return;
			}
			const auto live = &original->session();
			if (peek && Filtering(live)) {
				if (operation == ModalChoice::Operation::End) {
					RequestWait({ .action = WaitAction::EndPeek, .session = live });
				} else {
					RequestWait({ .session = live, .seconds = PeekDetentSecondsAt(selected) });
				}
			} else if (!peek && names[selected] != CurrentState().activePreset) {
				RequestPresetChange(&guard->_window->controller(), names[selected]);
			}
		});
	};
	auto layer = ModalUi::CreateChoicePickerLayer(std::move(config));
	layer->lifetime().add([=] {
		if (guard && guard->_activeLayer == layerKind) {
			guard->_activeLayer = ActiveLayer::None;
			guard->refreshStatusBar();
		}
	});
	_activeLayer = layerKind;
	showKeyLayer(std::move(layer), true);
	refreshStatusBar();
}

void Keys::stepTopic(const Target &target, int delta, bool unreadOnly) {
	const auto current = owner();
	const auto forum = ActiveForum(target);
	if (!current || !forum) {
		return;
	}
	forum->preloadTopics();
	const auto topics = OrderedForumTopics(forum);
	const auto activeTopic = target.chat.topic()
		? target.chat.topic()
		: current->activeChatCurrent().topic();
	auto idx = -1;
	for (auto i = 0; i < int(topics.size()); ++i) {
		if (topics[i] == activeTopic) {
			idx = i;
			break;
		}
	}
	const auto n = int(topics.size());
	if (unreadOnly) {
		using Pages = ModalUnread::TopicPages;
		const auto pages = forum->topicsLoadFailed()
			? Pages::Failed
			: forum->topicsList()->loaded() ? Pages::Complete : Pages::Partial;
		const auto found = ModalUnread::FindNextUnreadTopic(
			n, idx, pages, [&](int index) {
				const auto unread = topics[index]->chatListUnreadState();
				return unread.messages > unread.messagesMuted
					|| unread.mentions > 0 || unread.marks > unread.marksMuted;
			});
		if (const auto index = std::get_if<int>(&found)) {
			current->showThread(topics[*index]);
			return;
		}
		const auto remaining = std::get<Pages>(found);
		if (remaining == Pages::Complete) {
			showFeedback(u"No unread topics"_q);
			return;
		}
		const auto bindings = ChordsForAction(
			Action::TopicUnreadPalette,
			EffectiveBindings(_normal, target.contextMap));
		const auto picker = bindings.empty()
			? u"M-x topic-unread-palette"_q
			: bindings.front().join(u' ');
		const auto failed = (remaining == Pages::Failed);
		showFeedback(failed
			? u"Could not load more topics · %1, then g r to retry"_q.arg(picker)
			: u"No unread topic among loaded topics · %1 for unread picker"_q.arg(picker),
			failed);
		return;
	}
	if (topics.empty()) {
		showFeedback(u"No topics loaded yet"_q);
		return;
	}
	const auto base = (idx < 0) ? (delta > 0 ? -1 : 0) : idx;
	const auto nextIdx = ((base + delta) % n + n) % n;
	current->showThread(topics[nextIdx]);
}

void Keys::enterNormal(bool silent, bool clearMusicFilter) {
	clearPrefix();
	_normal = true;
	if (clearMusicFilter) {
		if (const auto current = owner()) {
			FocusMusicSearch(current, windowFocusWidget(), false);
		}
	}
	if (!silent) {
		showFeedback(tr::lng_purple_keys_normal(tr::now));
	} else {
		refreshStatusBar();
	}
	schedulePendingNoticeFlush();
}

void Keys::enterInsert(bool silent) {
	clearPrefix();
	_normal = false;
	if (!silent) {
		showFeedback(tr::lng_purple_keys_insert(tr::now));
	} else {
		refreshStatusBar();
	}
}

void Keys::hideWhichKey() {
	_whichKeyTimer.stop();
	if (_whichKey) {
		_whichKey->hide();
	}
}

void Keys::clearPrefix(RepeatPolicy keepMotion, bool keepChatCursor) {
	_motion.cancel(keepMotion);
	_layerMotion.cancel();
	cancelScroll();
	if (!keepChatCursor) {
		_chatCursor = {};
	}
	const auto wasPending = !_prefix.empty() || _count > 0 || _inspect || _hints.active();
	_hints.clear();
	_prefix.clear();
	_frozenEffective.clear();
	_count = 0;
	_inspect = false;
	_swallowNext = false;
	hideWhichKey();
	refreshStatusBar();
	if (wasPending) {
		schedulePendingNoticeFlush();
	}
}

void Keys::setNormalComposer(QTextEdit *edit) {
	if (_normalComposer == edit) {
		return;
	}
	if (_normalComposer) {
		_normalComposer->setCursorWidth(_composerCursorWidth);
	}
	_normalComposer = edit;
	if (edit) {
		_composerCursorWidth = edit->cursorWidth();
		edit->setCursorWidth(0);
	}
}

void Keys::refreshStatusBar() {
	if (!_statusBar) {
		return;
	}
	const auto target = activeTarget();
	setNormalComposer((chromeVisible() && _normal && target.focus
			&& !_window->controller().isLayerShown())
		? KeyboardAttachment::Composer(target.focus) : nullptr);
	if (!chromeVisible()) {
		_statusBar->hide();
		hideWhichKey();
		return;
	}
	if (!_lastBody.isEmpty()) {
		const auto h = ModalUi::ModalStatusBar::PreferredHeight();
		_statusBar->setGeometry(
			_lastBody.x(),
			_lastBody.y() + _lastBody.height() - h,
			_lastBody.width(),
			h);
	}
	refreshColumns();
	_statusBar->show();
	raiseChrome();
	auto state = ModalUi::StatusState();
	state.unreadDm = _unreadSummary.dm;
	state.unreadGp = _unreadSummary.gp;
	state.unreadCh = _unreadSummary.ch;
	state.unreadKnown = _unreadKnown;
	state.zenMode = _zenMode;
	const auto focus = QApplication::focusWidget();
	const auto filterFocused = focus && focus->window() == _window && ListFilter::IsMarked(focus);
	if (const auto layer = visibleLayer(); layer != ActiveLayer::None && !_hints.windowActive()) {
		switch (layer) {
		case ActiveLayer::Cheatsheet:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"HELP"_q;
			state.paneLabel = u"Keyboard Cheatsheet"_q;
			state.hints = {
				{ u"TAB"_q, u"all bindings"_q },
				{ u"j/k"_q, u"scroll"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"q"_q, u"close"_q },
			};
			break;
		case ActiveLayer::AllBindings:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"BINDINGS"_q;
			state.paneLabel = u"All Active Bindings"_q;
			state.hints = {
				{ u"TAB"_q, u"cheatsheet"_q },
				{ u"j/k"_q, u"scroll"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"q"_q, u"close"_q },
			};
			break;
		case ActiveLayer::Palette:
			state.badge = ModalUi::BadgeKind::Palette;
			state.badgeText = u"M-x"_q;
			state.paneLabel = u"Command Palette"_q;
			state.hints = {
				{ u"j/k"_q, u"move"_q },
				{ u"RET"_q, u"run"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"ESC"_q, u"close"_q },
			};
			break;
		case ActiveLayer::DescribeCommandPicker:
			state.badge = ModalUi::BadgeKind::Palette;
			state.badgeText = u"DESCRIBE"_q;
			state.paneLabel = u"Describe Command"_q;
			state.hints = {
				{ u"j/k"_q, u"move"_q },
				{ u"RET"_q, u"inspect"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"ESC"_q, u"close"_q },
			};
			break;
		case ActiveLayer::DescribeKey:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"HELP"_q;
			state.paneLabel = u"Describe Key"_q;
			if (_describeKeyHasDetails) {
				state.hints.push_back({ u"RET"_q, u"command details"_q });
			}
			state.hints.push_back({ u"q/ESC"_q, u"close"_q });
			break;
		case ActiveLayer::DescribeCommand:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"HELP"_q;
			state.paneLabel = u"Describe Command"_q;
			state.hints = { { u"q/ESC"_q, u"close"_q } };
			break;
		case ActiveLayer::StockShortcuts:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"HELP"_q;
			state.paneLabel = u"Shortcuts & Gestures"_q;
			state.hints = { { u"ESC"_q, u"close"_q } };
			break;
		case ActiveLayer::UnreadBuffer:
			state.badge = ModalUi::BadgeKind::Palette;
			state.badgeText = u"UNREAD"_q;
			state.paneLabel = u"Unread Unmuted Chats"_q;
			state.hints = {
				{ u"j/k"_q, u"move"_q },
				{ u"RET"_q, u"open"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"m/u/*"_q, u"mark"_q },
				{ u"x"_q, u"read"_q },
				{ u"q"_q, u"close"_q },
			};
			break;
		case ActiveLayer::PeekPicker:
		case ActiveLayer::WorkModePicker:
			state.badge = ModalUi::BadgeKind::Palette;
			state.badgeText = u"M-x"_q;
			state.paneLabel = (layer == ActiveLayer::PeekPicker)
				? tr::lng_purple_keys_peek_title(tr::now)
				: tr::lng_purple_settings_work_mode(tr::now);
			break;
		case ActiveLayer::TopicPicker:
			state.badge = ModalUi::BadgeKind::Local;
			state.badgeText = u"TOPICS"_q;
			state.paneLabel = u"Forum / Bot Topics"_q;
			state.hints = {
				{ u"j/k"_q, u"move"_q },
				{ u"RET"_q, u"open"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"u"_q, u"unread"_q },
				{ u"q"_q, u"close"_q },
			};
			break;
		case ActiveLayer::Notice:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"NOTICE"_q;
			state.paneLabel = u"Purple Notice"_q;
			state.hints = {
				{ u"j/k"_q, u"scroll"_q },
				{ u"TAB/h/l"_q, u"buttons"_q },
				{ u"o"_q, u"select action"_q },
				{ u"RET"_q, u"activate"_q },
				{ u"y"_q, u"copy"_q },
				{ u"q"_q, u"close"_q },
			};
			break;
		case ActiveLayer::NoticeHistory:
			state.badge = ModalUi::BadgeKind::Help;
			state.badgeText = u"MESSAGES"_q;
			state.paneLabel = u"Notice History (SPC h e)"_q;
			state.hints = {
				{ u"j/k"_q, u"move"_q },
				{ u"RET"_q, u"open"_q },
				{ u"i or /"_q, u"filter"_q },
				{ u"y"_q, u"copy"_q },
				{ u"c"_q, u"clear"_q },
				{ u"q"_q, u"close"_q },
			};
			break;
		case ActiveLayer::None:
			break;
		}
		if (filterFocused) {
			state.badge = ModalUi::BadgeKind::Insert;
			state.badgeText = u"INSERT"_q;
			if (layer == ActiveLayer::AllBindings) {
				state.hints = {
					{ u"TAB"_q, u"cheatsheet"_q },
					{ u"C-n/C-p"_q, u"scroll"_q },
					{ u"ESC"_q, u"list"_q },
				};
			} else {
				state.hints = {
					{ u"RET"_q, (layer == ActiveLayer::Palette) ? u"run"_q
						: (layer == ActiveLayer::DescribeCommandPicker) ? u"inspect"_q : u"open"_q },
					{ u"C-n/C-p"_q, u"move"_q },
					{ u"ESC"_q, (layer == ActiveLayer::Palette || layer == ActiveLayer::DescribeCommandPicker)
						? u"close"_q : u"list"_q },
				};
				if (layer == ActiveLayer::Palette) {
					state.hints.insert(state.hints.begin() + 2, { u"M-p/M-n"_q, u"history"_q });
				}
			}
		}
		_statusBar->setState(std::move(state));
		return;
	}
	if (filterFocused) {
		state.badge = ModalUi::BadgeKind::Insert;
		state.badgeText = u"INSERT"_q;
		state.hints = { { u"ESC"_q, u"list"_q } };
	} else if (_inspect) {
		state.badge = ModalUi::BadgeKind::DescribeKey;
		state.badgeText = u"KEY?"_q;
		state.hints = { { u"ESC"_q, u"cancel"_q } };
	} else if (_hints.active()) {
		state.badge = ModalUi::BadgeKind::Hints;
		state.badgeText = u"HINTS"_q;
		state.hints = {
			{ u"DEL"_q, u"back"_q },
			{ u"ESC"_q, u"cancel"_q },
		};
	} else if (!_prefix.empty() && IsLocalleaderPrefix(_prefix)) {
		state.badge = ModalUi::BadgeKind::Local;
		state.badgeText = u"LOCAL"_q;
		state.hints = {
			{ u"DEL"_q, u"back"_q },
			{ u"ESC"_q, u"cancel"_q },
		};
	} else if (!_prefix.empty() && _prefix.front() == Qt::Key_Space) {
		state.badge = ModalUi::BadgeKind::Leader;
		state.badgeText = u"LEADER"_q;
		state.hints = {
			{ u"DEL"_q, u"back"_q },
			{ u"ESC"_q, u"cancel"_q },
		};
	} else {
		const auto focus = windowFocusWidget();
		const auto inForeignInput = focus
			&& !target.focus
			&& focus->testAttribute(Qt::WA_InputMethodEnabled);
		if (_normal && !inForeignInput) {
			state.badge = ModalUi::BadgeKind::Normal;
			state.badgeText = u"NORMAL"_q;
		} else {
			state.badge = ModalUi::BadgeKind::Insert;
			state.badgeText = u"INSERT"_q;
		}
		if (!_prefix.empty()) {
			state.hints = {
				{ u"DEL"_q, u"back"_q },
				{ u"ESC"_q, u"cancel"_q },
			};
		}
	}

	state.paneLabel = target.paneLabel;
	state.paneInDialogs = (target.list != nullptr);
	if (!target.contextName.isEmpty() && state.badge != ModalUi::BadgeKind::Local) {
		state.localleaderKey = FirstLocalleaderLabel();
	}

	auto pending = QString();
	if (_count > 0) {
		pending += QString::number(_count);
	}
	if (!_prefix.empty()) {
		if (!pending.isEmpty()) {
			pending += u' ';
		}
		pending += ChordLabel(_prefix) + u" -"_q;
		if (!IsLocalleaderPrefix(_prefix)) {
			state.pendingGroup = PrefixLabel(MapKind::Normal, _prefix);
		}
	}
	state.pendingText = pending;

	if (!_feedbackText.isEmpty()) {
		state.message = _feedbackText;
		state.messageIsError = _feedbackError;
	} else if (_inspect) {
		state.message = tr::lng_purple_keys_capture(tr::now);
	} else if (!Keymap().error.isEmpty()) {
		state.message = u"keys.edn invalid (defaults active): "_q + Keymap().error;
		state.messageIsError = true;
	} else if (const auto pendingNotices = Purple::PendingPurpleNoticeCount(
			_window->controller().maybeSession());
		pendingNotices > 0) {
		state.message = (pendingNotices == 1)
			? u"1 notice waiting (SPC h e)"_q
			: u"%1 notices waiting (SPC h e)"_q.arg(pendingNotices);
	} else if (!_persistentCue.isEmpty()) {
		state.message = _persistentCue;
	}

	if (state.hints.empty()) {
		state.hints = {
			{ u"SPC"_q, u"leader"_q },
			{ u"M-x"_q, u"run"_q },
			{ u"?"_q, u"help"_q },
		};
		if (target.focus && liveChatCursor(target.controller)) {
			state.hints.push_back({ u"RET"_q, u"open"_q });
		} else if (_normal && target.folders
			&& StepModalChatsFilter(target.controller, 1, false) && HasFolderKeys()) {
			state.hints.push_back({ u"J/K"_q, u"folders"_q });
		}
	}
	_statusBar->setState(std::move(state));
}

KeyUse Keys::classify(
		const QKeyEvent &event,
		int key,
		const Target &target) const {
	const auto normal = _normal || target.musicDialog;
	const auto mods = event.modifiers() & ~Qt::KeypadModifier;
	const auto stroke = KeyStroke(event, key);
	const auto pending = !_prefix.empty() || _count > 0 || _inspect || _hints.active() || _swallowNext;

	if (_swallowNext) {
		return KeyUse::SwallowEmptyLocal;
	}
	if (((key == Qt::Key_Escape && !mods) || stroke == kCtrlG)
		&& (normal || pending || target.focus)) {
		if (pending) {
			return KeyUse::Cancel;
		}
		if (!normal && target.focus) {
			return KeyUse::ExitInsertOrBackOut;
		}
		if (key == Qt::Key_Escape && !target.musicDialog && _window->isFullScreen()) {
			return KeyUse::FullscreenBack;
		}
		return KeyUse::Pass;
	}
	if (_hints.active()) {
		const auto printable = key >= Qt::Key_Space && key < Qt::Key_Escape;
		if (!mods && (printable
				|| key == Qt::Key_Return
				|| key == Qt::Key_Backspace
				|| key == Qt::Key_Delete)) {
			return KeyUse::Hint;
		}
		return ((mods == Qt::NoModifier || mods == Qt::ShiftModifier)
				&& (!event.text().isEmpty()
					|| (key >= Qt::Key_Dead_Grave && key <= Qt::Key_Dead_Greek)))
			? KeyUse::Ignore
			: KeyUse::Pass;
	}
	if (!_prefix.empty() && key == Qt::Key_Backspace && !mods) {
		return KeyUse::PrefixBackspace;
	}
	// Numeric repeat count digits in Normal mode (1-9 start count, 0 continues it).
	if (normal && !_inspect && _prefix.empty() && !mods
			&& ((key >= Qt::Key_1 && key <= Qt::Key_9)
				|| (_count > 0 && key == Qt::Key_0))) {
		return KeyUse::CountDigit;
	}
	if (HasShortcutModifier(stroke)) {
		// Allow our explicit modal modifier chords (C-[, M-x, C-d, C-u, C-w, C-j, C-k, C-f, C-b)
		// before falling through to Telegram stock shortcuts.
		const auto effective = !_frozenEffective.empty()
			? _frozenEffective
			: EffectiveBindings(normal, target.contextMap);
		const auto matchesModal = ranges::any_of(effective, [&](const EffectiveBinding &b) {
			return b.keys.size() > _prefix.size()
				&& b.keys[_prefix.size()] == stroke
				&& StartsWith(b.keys, _prefix);
		});
		if (matchesModal) {
			return KeyUse::Capture;
		}
		const auto &shortcuts = Shortcuts::KeysCurrents();
		if (shortcuts.contains(QKeySequence(event.keyCombination()))
			|| shortcuts.contains(QKeySequence(QKeyCombination::fromCombined(stroke)))) {
			return KeyUse::Pass;
		}
	}
	if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
		return KeyUse::Pass;
	}

	const auto effective = !_frozenEffective.empty()
		? _frozenEffective
		: EffectiveBindings(normal, target.contextMap);
	const auto matchesEffective = ranges::any_of(effective, [&](const EffectiveBinding &b) {
		return b.keys.size() > _prefix.size()
			&& b.keys[_prefix.size()] == stroke
			&& StartsWith(b.keys, _prefix);
	});
	const auto matchesLocalleader = normal && ranges::any_of(Keymap().localleaders, [&](const Chord &ll) {
		return ll.size() > _prefix.size()
			&& ll[_prefix.size()] == stroke
			&& StartsWith(ll, _prefix);
	});
	const auto printable = key >= Qt::Key_Space && key < Qt::Key_Escape;
	const auto plainOrShift = (mods == Qt::NoModifier || mods == Qt::ShiftModifier);
	if (matchesEffective || matchesLocalleader
			|| ((_inspect || (normal && pending)) && plainOrShift && printable)) {
		return KeyUse::Capture;
	}
	if (!normal) {
		return KeyUse::Pass;
	}
	const auto normalTextMods = (mods == Qt::NoModifier
		|| mods == Qt::ShiftModifier
		|| mods == Qt::AltModifier
		|| mods == (Qt::AltModifier | Qt::ShiftModifier));
	return (normalTextMods
			&& (!event.text().isEmpty()
				|| (key >= Qt::Key_Dead_Grave && key <= Qt::Key_Dead_Greek)
				|| key == Qt::Key_Return
				|| key == Qt::Key_Enter
				|| key == Qt::Key_Backspace
				|| key == Qt::Key_Delete))
		? KeyUse::Ignore
		: KeyUse::Pass;
}

bool Keys::handle(QObject *receiver, QEvent *event) {
	if (event->type() == QEvent::WindowDeactivate) {
		if (receiver == _window) {
			if (_hintHydra) {
				_hintHydra->closeLayer();
			}
			_held.clear();
			clearPrefix();
		}
		return false;
	} else if (event->type() == QEvent::InputMethod) {
		clearPrefix();
		if (!static_cast<QInputMethodEvent*>(event)->preeditString().isEmpty()) {
			_preeditInput = static_cast<QWidget*>(receiver);
		} else {
			if (receiver == _preeditInput) {
				_preeditInput = nullptr;
			}
			schedulePendingNoticeFlush();
		}
		return false;
	}
	const auto keyEvent = static_cast<QKeyEvent*>(event);
	if (event->type() == QEvent::KeyPress && ownsHalfPage(receiver, *keyEvent)) {
		return false;
	}
	const auto key = ModalKey(*keyEvent);
	const auto physical = PhysicalIdentity(*keyEvent);
	if (event->type() == QEvent::KeyRelease) {
		if (keyEvent->isAutoRepeat()) {
			return ClaimedKeys.contains(physical);
		}
		_motion.release(physical);
		_layerMotion.release(physical);
		if (_pixel.physical == physical) {
			_pixel.motion.release(crl::now());
			_pixel.physical = 0;
		}
		const auto held = _held.remove(physical);
		const auto handled = ClaimedKeys.erase(physical);
		if (held && _held.isEmpty()) {
			schedulePendingNoticeFlush();
		}
		return handled;
	}
	if (keyEvent->isAutoRepeat()) {
		if (const auto i = ClaimedKeys.find(physical); i != ClaimedKeys.end()) {
			if (event->type() == QEvent::KeyPress) {
				const auto layer = i->second.data();
				const auto widget = static_cast<QWidget*>(receiver);
				if (layer && layer->window() == _window
					&& (layer == widget || layer->isAncestorOf(widget))) {
					return false;
				}
				if (_held.contains(physical)) {
					repeat(*keyEvent, receiver);
				}
			}
			event->accept();
			return true;
		}
	}
	if (!_inspect && key == Qt::Key_X && ModalMx::Shortcut(
			key,
			keyEvent->modifiers(),
			Enabled(),
			MxShortcutInStockMode(),
			_preeditInput != nullptr)) {
		const auto target = currentTarget(receiver, true);
		if (!target.focus) {
			return false;
		}
		event->accept();
		if (event->type() == QEvent::KeyPress && !keyEvent->isAutoRepeat()) {
			_held.insert(physical);
			ClaimedKeys.emplace(physical, nullptr);
			clearPrefix();
			if (_activeLayer != ActiveLayer::Palette) {
				showPalette(false, target, Enabled() && !_normal);
			}
		}
		return true;
	}
	if (!Enabled() || receiver == _preeditInput) {
		return false;
	}
	if (handleWindowHints(static_cast<QWidget*>(receiver), keyEvent, key)) {
		return true;
	}
	const auto target = currentTarget(receiver);
	if (!target.focus) {
		if (receiver == QApplication::focusWidget()) {
			clearPrefix();
		}
		return false;
	}
	const auto use = classify(*keyEvent, key, target);
	if (event->type() == QEvent::ShortcutOverride) {
		if (use != KeyUse::Pass) {
			event->accept();
			return true;
		}
		return false;
	}
	if (use == KeyUse::Pass) {
		if (key != Qt::Key_Shift && key != Qt::Key_Control
			&& key != Qt::Key_Meta && key != Qt::Key_Alt
			&& key != Qt::Key_AltGr) {
			clearPrefix();
		}
		return false;
	}
	if (keyEvent->isAutoRepeat()) {
		return true;
	}
	_held.insert(physical);
	ClaimedKeys.emplace(physical, nullptr);
	switch (use) {
	case KeyUse::ExitInsertOrBackOut:
		enterNormal(true);
		break;
	case KeyUse::FullscreenBack:
		if (target.history) {
			target.history->escape();
		} else if (target.messages.section) {
			target.messages.section->delegate()->listCancelRequest();
		}
		break;
	case KeyUse::Cancel:
		clearPrefix();
		showFeedback(u"Canceled"_q);
		break;
	case KeyUse::SwallowEmptyLocal:
		_swallowNext = false;
		clearPrefix();
		break;
	case KeyUse::CountDigit:
		_count = std::min(kMaxCount, _count * 10 + (key - Qt::Key_0));
		refreshStatusBar();
		break;
	case KeyUse::PrefixBackspace:
		if (!_prefix.empty()) {
			_prefix.pop_back();
		}
		if (_prefix.empty()) {
			clearPrefix();
		} else {
			refreshStatusBar();
			showWhichKey();
		}
		break;
	case KeyUse::Ignore:
		clearPrefix();
		break;
	case KeyUse::Capture:
		stroke(HoldStroke(*keyEvent), target);
		break;
	case KeyUse::Hint: {
		const auto guard = QPointer(this);
		const auto result = _hints.type(key, target.messages);
		if (!guard) {
			break;
		} else if (result == MessageHints::Input::LeaveNormal) {
			enterInsert(true);
		} else if (result == MessageHints::Input::Unknown) {
			showFeedback(tr::lng_purple_keys_undefined(tr::now));
		} else if (result == MessageHints::Input::Finished) {
			clearPrefix();
		}
		refreshStatusBar();
	} break;
	case KeyUse::Pass:
		break;
	}
	return true;
}

void Keys::repeat(const QKeyEvent &event, QObject *receiver) {
	const auto action = _motion.action();
	if (!action || !Enabled() || receiver == _preeditInput
		|| !_prefix.empty() || _count || _inspect || _swallowNext || _hints.active()) {
		return;
	}
	const auto target = currentTarget(receiver);
	if (!target.focus || !(_normal || target.musicDialog) || !Available(*action, target)) {
		_motion.cancel();
		cancelScroll();
	} else {
		auto stroke = HoldStroke(event);
		const auto shifted = scrollShift(event);
		if (shifted) stroke.chord &= ~int(Qt::ShiftModifier);
		if (_motion.next(stroke, MotionContext(target, *action))) {
			dispatch(*action, target, 1, { .physical = stroke.physical,
				.repeat = true, .shifted = shifted });
		}
	}
}

bool Keys::scrollShift(const QKeyEvent &event) const {
	return event.isAutoRepeat() && _pixel.boostable
		&& _pixel.physical == PhysicalIdentity(event)
		&& (event.modifiers() & ~Qt::KeypadModifier) == Qt::ShiftModifier;
}

bool Keys::layerKey(const QKeyEvent &event, not_null<QWidget*> layer, bool motion) {
	auto stroke = HoldStroke(event);
	if (scrollShift(event)) stroke.chord &= ~int(Qt::ShiftModifier);
	const auto focus = QApplication::focusWidget();
	const auto target = KeyRepeat::Context{ focus, layer.get(), Enabled() };
	const auto current = focus && layer->isVisible()
		&& (focus == layer || layer->isAncestorOf(focus))
		&& focus != _preeditInput && owner();
	if (event.isAutoRepeat()) {
		return current && motion && _layerMotion.next(stroke, target).has_value();
	}
	ClaimedKeys.insert_or_assign(stroke.physical, QPointer(layer.get()));
	_layerMotion.start(
		stroke,
		target,
		stroke.chord,
		(current && motion) ? RepeatPolicy::SameTarget : RepeatPolicy::Never);
	return true;
}

std::optional<ScrollReadout> Keys::readScroll(QWidget *view, QWidget *layer) const {
	const auto focus = QApplication::focusWidget();
	if (!view || !view->isVisible() || !view->isEnabled()
		|| !owner() || !focus || focus == _preeditInput) {
		return std::nullopt;
	}
	if (layer) {
		if (!layer->isVisible() || (focus != layer && !layer->isAncestorOf(focus))) {
			return std::nullopt;
		}
		const auto bar = static_cast<QAbstractScrollArea*>(view)->verticalScrollBar();
		return ScrollReadout{ bar->value(), bar->maximum() };
	}
	const auto target = currentTarget(focus);
	const auto scroll = HistoryScroll(target);
	if (!Enabled() || !_normal || scroll != view
		|| scroll->movement() != Ui::ElasticScroll::Movement::None
		|| KeyboardAttachment::ScrollAnimating(target.history)
		|| (target.messages.section && target.messages.section->animatedScrolling())) {
		return std::nullopt;
	}
	return ScrollReadout{ scroll->scrollTop(), scroll->scrollTopMax() };
}

void Keys::scrollKey(
		not_null<QWidget*> view,
		QWidget *layer,
		int delta,
		ScrollStyle style,
		ScrollPress press) {
	if (!press.physical) {
		const auto scroll = static_cast<Ui::ElasticScroll*>(view.get());
		scroll->scrollToY(scroll->scrollTop() + delta);
		return;
	}
	const auto current = readScroll(view, layer);
	if (!current) {
		if (layer) {
			_layerMotion.cancel();
		} else {
			_motion.cancel();
		}
		cancelScroll();
		return;
	} else if (anim::Disabled()) {
		cancelScroll();
		ScrollTo(view, current->top + delta);
		return;
	}
	const auto atEnd = (delta < 0) ? (current->top <= 0) : (current->top >= current->maximum);
	if (atEnd) {
		cancelScroll();
		return;
	}
	const auto focus = QApplication::focusWidget();
	if (!press.repeat) {
		cancelScroll();
		_pixel.view = view.get();
		_pixel.layer = layer;
		_pixel.focus = focus;
		_pixel.physical = press.physical;
		_pixel.boostable = press.boostable && style == ScrollStyle::Continuous;
		_pixel.expectedTop = current->top;
	} else if (_pixel.physical != press.physical || _pixel.view != view.get()
		|| _pixel.focus != focus || _pixel.layer != layer || _pixel.expectedTop != current->top) {
		cancelScroll();
		return;
	}
	const auto now = crl::now();
	if (press.repeat && style == ScrollStyle::Continuous) {
		_pixel.motion.startHold(now, (delta < 0) ? -1 : 1);
		_pixel.motion.setBoost(now, _pixel.boostable && press.shifted);
	} else {
		_pixel.motion.step(now, current->top, current->maximum, delta);
	}
	if (!_scrollFrame.animating() && _pixel.motion.active()) {
		_scrollFrame.start();
	}
}

bool Keys::advanceScroll(crl::time now) {
	const auto disabled = anim::Disabled();
	const auto current = readScroll(_pixel.view, _pixel.layer);
	if (disabled || _pixel.focus != QApplication::focusWidget()
		|| !current || current->top != _pixel.expectedTop) {
		if (!disabled) {
			if (_pixel.layer) {
				_layerMotion.cancel();
			} else {
				_motion.cancel();
			}
		}
		cancelScroll();
		return false;
	}
	const auto continuous = _pixel.motion.continuous();
	const auto next = _pixel.motion.advance(now, current->top, current->maximum);
	if (next != current->top) {
		const auto guard = QPointer(this);
		const auto revision = _scrollRevision;
		_pixel.expectedTop = next;
		ScrollTo(_pixel.view, next);
		if (!guard || revision != _scrollRevision) {
			return false;
		}
	}
	if (continuous && !_pixel.motion.active()) {
		cancelScroll();
		return false;
	}
	return _pixel.motion.active();
}

void Keys::cancelScroll() {
	if (_pixel.view || _pixel.physical || _scrollFrame.animating()) {
		++_scrollRevision;
		_pixel = {};
		_scrollFrame.stop();
	}
}

#ifdef Q_OS_MAC
bool Keys::swallowNativeRepeat(int physical) const {
	const auto i = ClaimedKeys.find(physical);
	if (i == ClaimedKeys.end()) {
		return false;
	}
	if (!owner()) {
		return true;
	}
	if (const auto layer = i->second.data()) {
		const auto focus = QApplication::focusWidget();
		return !_layerMotion.action() || !focus || layer->window() != _window
			|| (focus != layer && !layer->isAncestorOf(focus));
	}
	if (!Enabled() || !_held.contains(physical) || !_motion.action()) {
		return true;
	}
	if (_window->controller().isLayerShown()) {
		return !currentTarget(QApplication::focusWidget()).musicDialog;
	}
	return !_normal;
}
#endif // Q_OS_MAC

void Keys::showWhichKey() {
	const auto target = currentTarget(QApplication::focusWidget());
	if (!target.focus || !Enabled() || (_prefix.empty() && !_inspect) || !_whichKey) {
		hideWhichKey();
		return;
	}
	const auto &effective = !_frozenEffective.empty()
		? _frozenEffective
		: EffectiveBindings(_normal || target.musicDialog, target.contextMap);

	auto groups = std::vector<ModalUi::WhichKeyEntry>();
	auto leaves = std::vector<ModalUi::WhichKeyEntry>();
	auto leafIndexByAction = std::map<Action, size_t>();
	auto seen = QSet<int>();

	const auto keySortKey = [](const QString &k) {
		// Group: 0 = single letters, 1 = digits, 2 = punctuation, 3 = multi-char (SPC, RET, etc.)
		if (k.size() == 1) {
			const auto ch = k.front();
			if (ch.isLetter()) {
				return std::tuple(0, k.toLower(), k.front().isUpper() ? 1 : 0);
			}
			if (ch.isDigit()) {
				return std::tuple(1, k, 0);
			}
			return std::tuple(2, k, 0);
		}
		return std::tuple(3, k.toLower(), 0);
	};

	for (const auto &b : effective) {
		if (!StartsWith(b.keys, _prefix)
			|| b.keys.size() == _prefix.size()
			|| (!_inspect && !Available(b.action, target))) {
			continue;
		}
		const auto next = b.keys[_prefix.size()];
		if (seen.contains(next)) {
			continue;
		}
		seen.insert(next);
		const auto keyLbl = KeyLabel(next);
		if (b.keys.size() == _prefix.size() + 1) {
			if (const auto it = leafIndexByAction.find(b.action);
				it != leafIndexByAction.end()) {
				auto &existing = leaves[it->second].keys;
				if (!existing.contains(keyLbl)) {
					existing.push_back(keyLbl);
				}
			} else {
				auto label = (b.action == Action::UnreadBuffer)
					? u"Unread unmuted chats"_q
					: CommandLabel(b.action, target);
				if (target.folders && IsExactLocalleader(_prefix)
					&& (b.action == Action::NextFolder || b.action == Action::PreviousFolder)) {
					const auto direct = ranges::find_if(effective, [&](const EffectiveBinding &other) {
						return other.action == b.action && other.sourceMap == MapKind::Chats
							&& !other.viaLocalleader;
					});
					if (direct != end(effective)) {
						label += u" (%1 from list)"_q.arg(ChordLabel(direct->keys));
					}
				}
				if (target.contextMap == MapKind::Music && !MusicTiles()
					&& IsExactLocalleader(_prefix)) {
					if (b.action == Action::SeekBackward) label += u" (← in List)"_q;
					if (b.action == Action::SeekForward) label += u" (→ in List)"_q;
				}
				leafIndexByAction.emplace(b.action, leaves.size());
				leaves.push_back({
					.keys = { keyLbl },
					.label = std::move(label),
					.isGroup = false,
				});
			}
		} else {
			auto extended = _prefix;
			extended.push_back(next);
			auto lbl = PrefixLabel(MapKind::Normal, extended);
			if (lbl.isEmpty()) {
				lbl = IsExactLocalleader(extended)
					? (target.contextName.isEmpty() ? u"local"_q : target.contextName)
					: u"prefix"_q;
			}
			groups.push_back({
				.keys = { keyLbl },
				.label = lbl,
				.isGroup = true,
			});
		}
	}

	// Keep alias keys inside merged leaf entries in consistent canonical order (e.g. "SPC" / ":", "," / "RET").
	for (auto &leaf : leaves) {
		std::sort(leaf.keys.begin(), leaf.keys.end(), [&](const QString &a, const QString &b) {
			if (a == u"SPC"_q) return true;
			if (b == u"SPC"_q) return false;
			if (a == u","_q) return true;
			if (b == u","_q) return false;
			return keySortKey(a) < keySortKey(b);
		});
	}

	const auto sortEntry = [&](const ModalUi::WhichKeyEntry &a, const ModalUi::WhichKeyEntry &b) {
		const auto ka = a.keys.isEmpty() ? QString() : a.keys.front();
		const auto kb = b.keys.isEmpty() ? QString() : b.keys.front();
		return keySortKey(ka) < keySortKey(kb);
	};
	std::sort(groups.begin(), groups.end(), sortEntry);
	std::sort(leaves.begin(), leaves.end(), sortEntry);

	if (groups.empty() && leaves.empty()) {
		hideWhichKey();
		return;
	}

	const auto isLocal = IsLocalleaderPrefix(_prefix);
	auto wk = ModalUi::WhichKeyState{
		.prefixCaps = ChordCaps(_prefix),
		.title = isLocal
			? u"localleader"_q
			: PrefixLabel(MapKind::Normal, _prefix),
		.contextBadge = isLocal ? target.contextName : QString(),
		.isLocal = isLocal,
		.groups = std::move(groups),
		.leaves = std::move(leaves),
	};
	_whichKey->setState(std::move(wk));
	const auto barH = (_statusBar && _statusBar->isVisible())
		? ModalUi::ModalStatusBar::PreferredHeight()
		: statusBarHeight();
	const auto above = QRect(
		_lastBody.x(),
		_lastBody.y(),
		_lastBody.width(),
		std::max(0, _lastBody.height() - barH));
	_whichKey->updateBounds(above);
	_window->fixOrder();
}

void Keys::stroke(KeyRepeat::Stroke press, const Target &target) {
	const auto normal = _normal || target.musicDialog;
	if (_prefix.empty()) {
		// Freeze effective bindings at stroke 1 so mid-chord focus/state shifts cannot change meaning.
		_frozenEffective = EffectiveBindings(normal, target.contextMap);
		if (!_feedbackError && !_feedbackText.isEmpty()) {
			_feedbackText.clear();
			_feedbackTimer.stop();
		}
	}
	_prefix.push_back(press.chord);
	hideWhichKey();

	// If the user hit an exact localleader chord where no context bindings exist,
	// warn cleanly and swallow the next keystroke so no stray Normal command fires.
	if (normal && !_inspect && IsExactLocalleader(_prefix)) {
		const auto hasLocal = ranges::any_of(_frozenEffective, [&](const EffectiveBinding &b) {
			return b.viaLocalleader && StartsWith(b.keys, _prefix)
				&& Available(b.action, target);
		});
		if (!hasLocal) {
			const auto label = ChordLabel(_prefix);
			clearPrefix();
			_swallowNext = true;
			showFeedback(u"No local keys here ("_q + label + u")"_q);
			return;
		}
	}

	auto more = false;
	for (const auto &b : _frozenEffective) {
		if (!StartsWith(b.keys, _prefix)) {
			continue;
		} else if (b.keys.size() != _prefix.size()) {
			more = true;
			continue;
		}
		const auto action = b.action;
		const auto inspect = _inspect;
		const auto captured = _prefix;
		const auto count = std::max(1, _count);
		const auto policy = FindCommand(action).repeat;
		const auto arm = KeyRepeat::CanArm(policy, normal, captured.size(), inspect);
		const auto guard = QPointer(this);
		const auto opensCursor = !inspect && target.chatCursorAvailable
			&& (action == Action::OpenChat || action == Action::PreviewChat);
		clearPrefix(RepeatPolicy::Never, opensCursor);
		if (!guard) {
			return;
		} else if (inspect) {
			showDescribeKeyResult(captured, target);
		} else if (CommandAvailable(action, target) && target.controller == owner()) {
			if (arm) {
				_motion.start(press, MotionContext(target, action), action, policy);
			}
			dispatch(action, target, count, {
				.physical = arm ? press.physical : 0,
				.boostable = BareScrollChord(press.chord),
			});
		} else {
			const auto reason = IsCallSnapshotAction(action)
				? tr::lng_purple_call_snapshot_needs_video(tr::now)
				: QString::fromLatin1(FindCommand(action).need);
			showFeedback(reason.isEmpty()
				? tr::lng_purple_keys_action_unavailable(tr::now)
				: reason);
		}
		return;
	}
	if (!more && normal) {
		more = ranges::any_of(Keymap().localleaders, [&](const Chord &ll) {
			return ll.size() > _prefix.size() && StartsWith(ll, _prefix);
		});
	}
	if (more) {
		refreshStatusBar();
		_whichKeyTimer.start(kWhichKeyDelay);
	} else {
		const auto unknown = ChordLabel(_prefix);
		const auto inspect = _inspect;
		const auto captured = _prefix;
		clearPrefix();
		if (inspect) {
			showDescribeKeyResult(captured, target);
		} else {
			showFeedback(unknown + u" is undefined"_q);
		}
	}
}

void Keys::dispatch(Action action, const Target &target, int count, ScrollPress press) {
	const auto current = owner();
	if (!current || current != target.controller || !target.focus
		|| !CommandAvailable(action, target)) {
		return;
	}
	const auto repeat = (FindCommand(action).repeat != RepeatPolicy::Never)
		? std::clamp(count, 1, kMaxCount)
		: 1;
	if (target.contextMap == MapKind::Music) {
		const auto dialog = target.musicDialog
			? FindChatMusicKeyTarget(current, target.focus.data())
			: nullptr;
		if (target.musicDialog && dialog != target.musicDialog) return;
		if (const auto trackAction = MusicAction(action)) {
			if (dialog) dialog->act(*trackAction);
			else ActOnMusic(current, target.focus, *trackAction);
			return;
		}
		if (const auto navigation = MusicNavigation(action)) {
			if (dialog) dialog->navigate(*navigation, repeat);
			else NavigateMusic(current, target.focus, *navigation, repeat);
			return;
		}
		if (dialog && (action == Action::Search || action == Action::EnterInsertMode)) {
			dialog->focusFilter();
			return;
		}
	}
	using Native = Shortcuts::Command;
	const auto launch = [this, window = QPointer(_window.get())](Native native) {
		if (!Shortcuts::Launch(std::vector<Native>{ native }) && window) {
			showFeedback(tr::lng_purple_keys_action_unavailable(tr::now));
		}
	};
	using Hint = MessageHints::Action;
	const auto startHint = [&](Hint hint, QString empty) {
		if (_hints.start(target.messages, hint)) {
			_normal = true;
			refreshStatusBar();
		} else {
			showFeedback(std::move(empty));
		}
	};
	const auto stepChatList = [&](bool down) {
		const auto list = QPointer(target.list ? target.list : ChatsInnerList(current));
		if (!list) {
			return;
		}
		const auto guard = QPointer(this);
		const auto original = base::make_weak(current);
		for (auto i = 0; i < repeat && guard && list && original; ++i) {
			auto ev = QKeyEvent(QEvent::KeyPress,
				down ? Qt::Key_Down : Qt::Key_Up,
				Qt::NoModifier);
			list->processKeyDispatch(&ev);
		}
		if (guard && original && _normal && !target.list && owner() == original.get()) {
			const auto row = list ? list->purpleKeyboardSelection() : Dialogs::Key();
			_chatCursor = row ? ChatCursor{ list, row, QCursor::pos() } : ChatCursor();
			refreshStatusBar();
		}
	};
	switch (action) {
	case Action::MusicFirstTrack:
	case Action::MusicMarkTrack:
	case Action::MusicRangeMark:
	case Action::MusicMarkPage:
	case Action::MusicForwardTracks:
	case Action::MusicGoToMessage:
	case Action::MusicAddToPlaylist:
	case Action::MusicQueueTracks:
	case Action::MusicCopyMessageLink:
	case Action::MusicTrackMenu:
	case Action::MusicExcludeChat:
	case Action::MusicExcludedChats:
		break;
	case Action::MusicToggleLiked:
		ToggleLikedNowPlaying(current);
		break;
	case Action::MusicToggleTiles:
		ToggleMusicTiles();
		break;
	case Action::EnterNormalMode:
		enterNormal(false);
		break;
	case Action::EnterInsertMode:
		enterInsert(false);
		FocusMusicSearch(current, target.focus, true);
		break;
	case Action::ModalInputToggle: {
		const auto original = base::make_weak(current);
		const auto guard = QPointer(this);
		const auto enabled = !Enabled();
		SetEnabled(enabled);
		if (guard && original && guard->owner() == original.get()) {
			ShowPurpleAck({
				.session = &original->session(),
				.window = &_window->controller(),
				.text = enabled
					? tr::lng_purple_keys_modal_input_on(tr::now)
					: tr::lng_purple_keys_modal_input_off(tr::now),
				.coalesceKey = u"modal-input-toggle"_q,
			});
		}
		break;
	}
	case Action::Backgrounds:
		ToggleChatBackgroundVisibility(_window);
		break;
	case Action::ToggleNightMode:
		if (Window::Theme::Background()->editingTheme()) {
			current->show(Ui::MakeInformBox(
				tr::lng_theme_editor_cant_change_theme()));
			break;
		}
		Window::Theme::ToggleNightModeWithConfirmation(
			&_window->controller(),
			[] {
				Window::Theme::ToggleNightMode();
				Window::Theme::KeepApplied();
			});
		break;
	case Action::MoveUp:
	case Action::MoveDown:
		if (target.list) {
			stepChatList(action == Action::MoveDown);
		} else if (const auto scroll = HistoryScroll(target)) {
			const auto direction = (action == Action::MoveUp) ? -1 : 1;
			scrollKey(scroll, nullptr, direction * kLineScrollPx * repeat,
				ScrollStyle::Continuous, press);
		}
		break;
	case Action::PreviousChat:
	case Action::NextChat:
		stepChatList(action == Action::NextChat);
		break;
	case Action::OpenChat:
	case Action::PreviewChat: {
		const auto list = target.list ? target.list : liveChatCursor(current);
		const auto picked = target.list ? Dialogs::Key() : _chatCursor.row;
		_chatCursor = {};
		const auto guard = QPointer(this);
		const auto original = base::make_weak(current);
		if (!list) {
			showFeedback(QString::fromLatin1(FindCommand(action).need));
			break;
		}
		if (action == Action::PreviewChat) {
			if (!list->showChatPreview() && guard) {
				showFeedback(tr::lng_purple_keys_action_unavailable(tr::now));
			}
		} else {
			const auto focusConversation = picked && picked.thread();
			if (list->chooseRow() && focusConversation && guard && original
				&& guard->owner() == original.get()
				&& original->activeChatCurrent() == picked) {
				original->content()->activate();
			}
		}
		if (guard) {
			refreshStatusBar();
		}
		break;
	}
	case Action::PreviousFolder:
	case Action::NextFolder: {
		const auto guard = QPointer(this);
		const auto original = base::make_weak(current);
		const auto delta = (action == Action::NextFolder) ? repeat : -repeat;
		const auto wasStepping = std::exchange(_steppingFolders, true);
		const auto switched = StepModalChatsFilter(current, delta, true);
		if (!guard) {
			break;
		}
		_steppingFolders = wasStepping;
		if (!switched) {
			_motion.cancel();
			showFeedback(u"No other folders"_q);
		} else if (original && owner() == original.get()) {
			if (const auto pane = ChatsPane(current);
				pane && !pane->purpleKeysList(QApplication::focusWidget())) {
				pane->setInnerFocus(true);
			}
			if (const auto list = (guard && original && owner() == original.get())
					? ChatsInnerList(current) : nullptr;
				list && !list->purpleKeyboardSelection()) {
				list->selectSkip(1);
			}
		}
		break;
	}
	case Action::Search:
		if (target.contextMap == MapKind::Music) {
			if (Enabled()) {
				enterInsert(true);
			}
			FocusMusicSearch(current, target.focus, true);
		} else {
			launch(Native::Search);
		}
		break;
	case Action::OpenMainMenu:
		_window->showMainMenu();
		break;
	case Action::OpenSettings:
		current->showSettings();
		break;
	case Action::ChatPalette:
	case Action::RecentChatPalette:
		clearPrefix();
		ShowChatPalette(current, action == Action::RecentChatPalette);
		break;
	case Action::UnreadBuffer:
		clearPrefix();
		showUnreadBuffer(target);
		break;
	case Action::ToggleZenChats:
		clearPrefix();
		ToggleZenChatList(current);
		break;
	case Action::ToggleZenMode:
		clearPrefix();
		setZenMode(!_zenMode);
		break;
	case Action::TogglePrivacyScreen:
		clearPrefix();
		Purple::TogglePrivacyScreen(_window);
		break;
	case Action::Peek:
		clearPrefix();
		showWorkModePicker(ModalChoice::Mode::Peek, target);
		break;
	case Action::WorkMode:
		clearPrefix();
		showWorkModePicker(ModalChoice::Mode::WorkMode, target);
		break;
	case Action::QuickPeek:
		TriggerQuickPeek(&_window->controller());
		break;
	case Action::EndPeek:
		RequestWait({ .action = WaitAction::EndPeek, .session = &current->session() });
		break;
	case Action::TopicPalette:
		clearPrefix();
		showTopicPicker(false, target);
		break;
	case Action::TopicUnreadPalette:
		clearPrefix();
		showTopicPicker(true, target);
		break;
	case Action::TopicNext:
		stepTopic(target, repeat, false);
		break;
	case Action::TopicPrevious:
		stepTopic(target, -repeat, false);
		break;
	case Action::TopicNextUnread:
		stepTopic(target, 1, true);
		break;
	case Action::TopicLast:
		if (const auto forum = ActiveForum(target)) {
			const auto it = _topicHistory.find(forum->peer()->id);
			const auto prevId = (it != _topicHistory.end()) ? it->second.second : MsgId(0);
			if (const auto topic = prevId ? forum->topicFor(prevId) : nullptr) {
				current->showThread(topic);
			} else {
				showFeedback(u"No previous topic in this forum"_q);
			}
		}
		break;
	case Action::TopicCreate:
		if (const auto forum = ActiveForum(target)) {
			clearPrefix();
			CreateTopic(current, forum);
		}
		break;
	case Action::TopicParent:
		if (const auto forum = ActiveForum(target)) {
			clearPrefix();
			if (current->shownForum().current() == forum && !target.chat.topic()) {
				current->closeForum();
			} else {
				current->showForum(forum);
			}
		}
		break;
	case Action::CallSnapshotSave:
	case Action::CallSnapshotCopy:
		CallSnapshot::Run(_window, CallSnapshotOutput(action));
		return;
	case Action::OpenMusic:
		ToggleMusicSection(current);
		break;
	case Action::OpenPlaylists:
		clearPrefix();
		ShowPlaylistsBox(current);
		break;
	case Action::OpenChatInfo:
		clearPrefix();
		current->showPeerInfo(target.chat.thread());
		break;
	case Action::AttachFiles:
		clearPrefix();
		target.attach();
		break;
	case Action::OpenChatMusic:
		clearPrefix();
		ShowChatMusicBox(current, target.chat.thread());
		break;
	case Action::OpenChatMedia:
	case Action::OpenChatFiles:
	case Action::OpenChatLinks:
	case Action::OpenChatVoice:
	case Action::OpenChatGifs:
	case Action::OpenChatPolls: {
		clearPrefix();
		const auto media = Info::Section(FindCommand(action).mediaType);
		if (const auto topic = target.chat.topic()) {
			current->showSection(std::make_shared<Info::Memento>(topic, media));
		} else {
			current->showSection(std::make_shared<Info::Memento>(target.chat.peer(), media));
		}
	} break;
	case Action::OpenPinnedMessages:
		clearPrefix();
		current->showSection(std::make_shared<HistoryView::PinnedMemento>(
			target.chat.thread()));
		break;
	case Action::OpenSavedMessages:
		current->showPeerHistory(current->session().user());
		break;
	case Action::OpenArchive:
		launch(Native::ShowArchive);
		break;
	case Action::ArchiveHistory: {
		clearPrefix();
		const auto selected = target.messages.main ? target.messages.main->getSelectedItems()
			: target.messages.section ? target.messages.section->purpleSelectedIdsInOrder() : MessageIdsList();
		if (selected.size() == 1 && IsServerMsgId(selected.front().msg)) {
			OpenArchiveHistory(current, selected.front());
		} else {
			OpenArchivedMessages(current, ArchiveV2::Peer(target.chat.peer()->id), false);
		}
		break;
	}
	case Action::ArchiveDeleted:
		clearPrefix();
		OpenArchivedMessages(current, {}, true);
		break;
	case Action::ArchiveStorage:
		clearPrefix();
		OpenArchiveStorage(current);
		break;
	case Action::OpenContacts:
		launch(Native::ShowContacts);
		break;
	case Action::OpenCalls:
		clearPrefix();
		::Calls::ShowCallsBox(current);
		break;
	case Action::CustomizeSettings:
		clearPrefix();
		ShowCustomizeSettings(&_window->controller());
		break;
	case Action::PreviewTimePulse:
		clearPrefix();
		TimePulse::Preview(&_window->controller());
		break;
	case Action::AgentChats:
		clearPrefix();
		current->show(Box(ControlPostChatsBox, &current->session()));
		break;
	case Action::LogExport:
		clearPrefix();
		Diagnostics::ShowExport(&_window->controller());
		break;
	case Action::LogClear:
		clearPrefix();
		Diagnostics::ShowClear(&_window->controller());
		break;
	case Action::OpenDownloads:
		clearPrefix();
		current->showSection(Info::Downloads::Make(current->session().user()));
		break;
	case Action::NewGroup:
		clearPrefix();
		current->showNewGroup();
		break;
	case Action::NewChannel:
		clearPrefix();
		current->showNewChannel();
		break;
	case Action::AddContact:
		clearPrefix();
		current->showAddContact();
		break;
	case Action::OpenScheduled:
		launch(Native::ShowScheduled);
		break;
	case Action::OpenChatMenu:
		launch(Native::ShowChatMenu);
		break;
	case Action::DeleteMine: {
		clearPrefix();
		const auto topic = target.chat.topic();
		ShowDeleteMine(current, target.chat.peer(), topic ? int(topic->rootId().bare) : 0);
		break;
	}
	case Action::CancelDeleteMine:
		clearPrefix();
		CancelDeleteMine(&current->session());
		break;
	case Action::TogglePlayback:
		launch(Native::MediaPlayPause);
		break;
	case Action::StopPlayback:
		launch(Native::MediaStop);
		break;
	case Action::PreviousTrack:
		launch(Native::MediaPrevious);
		break;
	case Action::NextTrack:
		launch(Native::MediaNext);
		break;
	case Action::SeekBackward:
		for (auto i = 0; i < repeat; ++i) launch(Native::MediaSeekBackward);
		break;
	case Action::SeekForward:
		for (auto i = 0; i < repeat; ++i) launch(Native::MediaSeekForward);
		break;
	case Action::Account1: launch(Native::ShowAccount1); break;
	case Action::Account2: launch(Native::ShowAccount2); break;
	case Action::Account3: launch(Native::ShowAccount3); break;
	case Action::Account4: launch(Native::ShowAccount4); break;
	case Action::Account5: launch(Native::ShowAccount5); break;
	case Action::Account6: launch(Native::ShowAccount6); break;
	case Action::FocusChats:
		if (const auto dialogs = ChatsPane(current)) {
			dialogs->setInnerFocus(true);
		}
		break;
	case Action::FocusConversation:
		current->content()->activate();
		break;
	case Action::FocusOtherPane:
		if (Available(Action::FocusChats, target)) {
			if (const auto dialogs = ChatsPane(current)) {
				dialogs->setInnerFocus(true);
			}
		} else if (Available(Action::FocusConversation, target)) {
			current->content()->activate();
		}
		break;
	case Action::HistoryHalfUp:
	case Action::HistoryHalfDown:
		if (const auto scroll = HistoryScroll(target)) {
			const auto direction = (action == Action::HistoryHalfUp) ? -1 : 1;
			scrollKey(scroll, nullptr, direction * std::max(80, scroll->height() / 2) * repeat,
				ScrollStyle::Step, press);
		}
		break;
	case Action::OlderMessagesPage:
	case Action::NewerMessagesPage:
		if (const auto scroll = HistoryScroll(target)) {
			const auto direction = (action == Action::OlderMessagesPage) ? -1 : 1;
			scrollKey(scroll, nullptr, direction * scroll->height() * repeat,
				ScrollStyle::Step, press);
		}
		break;
	case Action::LatestMessages:
	case Action::UnreadMessages: {
		const auto unread = (action == Action::UnreadMessages);
		if (const auto history = target.history) {
			if (const auto peer = history->peer()) {
				history->showHistory(peer->id, unread
					? ShowAtUnreadMsgId
					: ShowAtTheEndMsgId);
			}
		} else if (target.jumpInSection) {
			target.jumpInSection(unread
				? Data::UnreadMessagePosition
				: Data::MaxMessagePosition);
		}
	} break;
	case Action::OpenHistoryCalendar:
		clearPrefix();
		current->showCalendar({ .chat = target.chat });
		break;
	case Action::SelectMessage:
		startHint(Hint::Select, tr::lng_purple_keys_message_select_empty(tr::now));
		break;
	case Action::CopyMessage:
		startHint(Hint::Copy, tr::lng_purple_keys_message_copy_empty(tr::now));
		break;
	case Action::MessageMenu:
		startHint(Hint::Menu, tr::lng_purple_keys_message_menu_empty(tr::now));
		break;
	case Action::CopyMessageLink:
		startHint(Hint::Link, tr::lng_purple_keys_message_link_empty(tr::now));
		break;
	case Action::CopyMessageUrl:
		startHint(Hint::CopyUrl, tr::lng_purple_keys_message_link_empty(tr::now));
		break;
	case Action::OpenMessageUrl:
		startHint(Hint::OpenUrl, tr::lng_purple_keys_message_link_empty(tr::now));
		break;
	case Action::WindowHint:
	case Action::WindowHintMenu:
		startWindowHints(action == Action::WindowHintMenu);
		break;
	case Action::ReplyToMessage:
		startHint(Hint::Reply, tr::lng_purple_keys_message_menu_empty(tr::now));
		break;
	case Action::EditMessage:
		startHint(Hint::Edit, tr::lng_purple_keys_message_menu_empty(tr::now));
		break;
	case Action::Cheatsheet:
		showHelpLayer(false, target);
		break;
	case Action::Help:
		showHelpLayer(true, target);
		break;
	case Action::Run:
	case Action::DescribeCommand:
		if (target.focus != _preeditInput) {
			showPalette(action == Action::DescribeCommand, target, Enabled() && !_normal);
		}
		break;
	case Action::DescribeChord:
		_inspect = true;
		refreshStatusBar();
		break;
	case Action::StockShortcuts:
		clearPrefix();
		_activeLayer = ActiveLayer::StockShortcuts;
		ShowKeysLegend(&_window->controller());
		refreshStatusBar();
		break;
	case Action::NoticeHistory:
		clearPrefix();
		Purple::OpenPurpleNoticeHistory(_window);
		break;
	case Action::KillWordBackward:
		KillWordBackward(target.focus.data());
		break;
	case Action::ReloadKeymap:
		ReloadKeymapStore();
		showFeedback(Keymap().error.isEmpty()
			? u"Reloaded keys.edn"_q
			: (u"keys.edn error: "_q + Keymap().error),
			!Keymap().error.isEmpty());
		break;
	}
}

void Keys::showHelpLayer(bool startOnAllBindings, const Target &target) {
	if (!_feedbackError) {
		_feedbackText.clear();
		_feedbackTimer.stop();
	}
	const auto effective = EffectiveBindings(true, target.contextMap);
	auto callBindings = std::vector<EffectiveBinding>();
	for (const auto &binding : Keymap().bindings) {
		if (binding.map == MapKind::Call) {
			callBindings.push_back({ binding.action, binding.keys, binding.map });
		}
	}
	const auto insertEff = EffectiveBindings(false, std::nullopt);
	const auto primaryLl = Keymap().localleaders.empty()
		? Chord{ Qt::Key_Comma }
		: Keymap().localleaders.front();
	const auto mapContextTag = [](MapKind map) -> QString {
		switch (map) {
		case MapKind::Chat: return u"chat"_q;
		case MapKind::Chats: return u"chats"_q;
		case MapKind::Call: return u"call"_q;
		case MapKind::Music: return u"music"_q;
		default: return {};
		}
	};
	const auto rowFor = [&](
			Action action,
			QString overrideLabel = {},
			int maxChords = 2,
			bool skipSecondaryLocalleader = false) -> std::optional<ModalUi::HelpRow> {
		struct TaggedChord {
			QStringList caps;
			QString contextTag;
		};
		auto candidates = std::vector<TaggedChord>();
		const auto secondaryCaps = (skipSecondaryLocalleader && Keymap().localleaders.size() > 1)
			? ChordCaps(Keymap().localleaders[1])
			: QStringList();
		for (const auto &b : effective) {
			if (b.action != action) {
				continue;
			}
			auto caps = ChordCaps(b.keys);
			if (!secondaryCaps.isEmpty()
				&& caps.size() > secondaryCaps.size()
				&& std::equal(secondaryCaps.begin(), secondaryCaps.end(), caps.begin())) {
				continue;
			}
			const auto dup = ranges::any_of(candidates, [&](const TaggedChord &c) {
				return c.caps == caps;
			});
			if (!dup) {
				candidates.push_back({
					.caps = std::move(caps),
					.contextTag = mapContextTag(b.sourceMap),
				});
			}
		}
		if (candidates.empty()) {
			return std::nullopt;
		}
		// Keep cheatsheet cards cleanly aligned: prefer shortest/primary chords and cap total keycaps.
		std::stable_sort(candidates.begin(), candidates.end(), [](const TaggedChord &a, const TaggedChord &b) {
			return a.caps.size() < b.caps.size();
		});
		auto kept = std::vector<QStringList>();
		auto keptTag = QString();
		auto allLocalSameTag = true;
		auto totalCaps = 0;
		for (auto &c : candidates) {
			if (int(kept.size()) >= maxChords) {
				break;
			}
			if (!kept.empty() && totalCaps + c.caps.size() > 3) {
				break;
			}
			if (kept.empty()) {
				keptTag = c.contextTag;
			} else if (c.contextTag != keptTag) {
				allLocalSameTag = false;
			}
			totalCaps += int(c.caps.size());
			kept.push_back(std::move(c.caps));
		}
		const auto &cmd = FindCommand(action);
		return ModalUi::HelpRow{
			.chords = std::move(kept),
			.label = overrideLabel.isEmpty() ? cmd.label() : std::move(overrideLabel),
			.commandId = QString::fromLatin1(cmd.id),
			.contextTag = allLocalSameTag ? std::move(keptTag) : QString(),
		};
	};
	const auto pushRow = [](std::vector<ModalUi::HelpRow> &rows, std::optional<ModalUi::HelpRow> r) {
		if (r) rows.push_back(std::move(*r));
	};

	// 1. Curated task-oriented cheatsheet cards (live-resolved from active EDN keymap).
	auto cards = std::vector<ModalUi::HelpSection>();
	{
		auto nav = ModalUi::HelpSection{ .title = u"NAVIGATE"_q };
		pushRow(nav.rows, rowFor(Action::MoveDown, u"Down (chat list or scroll)"_q));
		pushRow(nav.rows, rowFor(Action::MoveUp, u"Up (chat list or scroll)"_q));
		pushRow(nav.rows, rowFor(Action::NextChat, u"Next chat in the list"_q));
		pushRow(nav.rows, rowFor(Action::OpenChat, u"Open highlighted chat"_q));
		pushRow(nav.rows, rowFor(Action::HistoryHalfDown, u"Half-page scroll down"_q));
		pushRow(nav.rows, rowFor(Action::HistoryHalfUp, u"Half-page scroll up"_q));
		pushRow(nav.rows, rowFor(Action::LatestMessages, u"Jump to newest"_q));
		pushRow(nav.rows, rowFor(Action::UnreadMessages, u"Jump to unread"_q, 1));
		nav.rows.push_back({ .chords = { { u"5"_q, u"j"_q } }, .label = u"Count repeats motions"_q });
		cards.push_back(std::move(nav));
	}
	{
		auto leader = ModalUi::HelpSection{ .title = u"LEADER (SPC)"_q };
		pushRow(leader.rows, rowFor(Action::Run, u"M-x command palette"_q));
		pushRow(leader.rows, rowFor(Action::ChatPalette, u"Switch chat (palette)"_q, 1));
		pushRow(leader.rows, rowFor(Action::CustomizeSettings));
		// Dynamically derive all SPC prefix groups from the live keymap (including SPC s and SPC t).
		auto seenPrefixKeys = QSet<int>();
		auto livePrefixes = std::vector<int>();
		const std::array<int, 10> preferredOrder = {
			Qt::Key_B, Qt::Key_F, Qt::Key_O, Qt::Key_N, Qt::Key_P,
			Qt::Key_S, Qt::Key_T, Qt::Key_W, Qt::Key_A, Qt::Key_H,
		};
		for (const auto &b : effective) {
			if (!b.viaLocalleader && b.keys.size() >= 3 && b.keys[0] == Qt::Key_Space
					&& Available(b.action, target)) {
				const auto k = b.keys[1];
				if (!seenPrefixKeys.contains(k)) {
					seenPrefixKeys.insert(k);
					livePrefixes.push_back(k);
				}
			}
		}
		std::sort(livePrefixes.begin(), livePrefixes.end(), [&](int a, int b) {
			const auto ia = ranges::find(preferredOrder, a) - begin(preferredOrder);
			const auto ib = ranges::find(preferredOrder, b) - begin(preferredOrder);
			if (ia != ib) {
				return ia < ib;
			}
			return QString::compare(KeyLabel(a), KeyLabel(b), Qt::CaseInsensitive) < 0;
		});
		for (const auto k : livePrefixes) {
			const auto pfx = Chord{ Qt::Key_Space, k };
			auto lbl = PrefixLabel(MapKind::Normal, pfx);
			if (lbl.isEmpty()) {
				lbl = u"prefix"_q;
			}
			leader.rows.push_back({
				.chords = { { u"SPC"_q, KeyLabel(k) } },
				.label = u"+"_q + lbl,
			});
		}
		cards.push_back(std::move(leader));
	}
	{
		auto localTitle = u"LOCALLEADER ("_q + FirstLocalleaderLabel();
		if (Keymap().localleaders.size() > 1) {
			localTitle += u" / "_q + ChordLabel(Keymap().localleaders[1]);
		}
		localTitle += u")"_q;
		auto local = ModalUi::HelpSection{ .title = std::move(localTitle) };
		const auto addLocalRow = [&](MapKind map, Action action, QString shortLabel = {}) {
			for (const auto &b : Keymap().bindings) {
				if (b.map == map && b.action == action && UsesLocalleader(b)) {
					auto full = primaryLl;
					full.insert(full.end(), b.keys.begin(), b.keys.end());
					const auto ctx = (map == MapKind::Chat) ? u"chat"_q
						: (map == MapKind::Chats) ? u"chats"_q
						: u"music"_q;
					local.rows.push_back({
						.chords = { ChordCaps(full) },
						.label = shortLabel.isEmpty() ? FindCommand(action).label() : std::move(shortLabel),
						.commandId = QString::fromLatin1(FindCommand(action).id),
						.contextTag = ctx,
					});
					return;
				}
			}
		};
		addLocalRow(MapKind::Chat, Action::OpenChatInfo, u"Chat info"_q);
		addLocalRow(MapKind::Chat, Action::OpenPinnedMessages, u"Pinned messages"_q);
		addLocalRow(MapKind::Chat, Action::OpenScheduled, u"Scheduled messages"_q);
		addLocalRow(MapKind::Chat, Action::OpenHistoryCalendar, u"History calendar"_q);
		addLocalRow(MapKind::Chat, Action::AttachFiles, u"Add attachment"_q);
		addLocalRow(MapKind::Chat, Action::OpenChatMedia, u"Shared media"_q);
		addLocalRow(MapKind::Chat, Action::TopicPalette, u"Switch topic"_q);
		addLocalRow(MapKind::Chats, Action::PreviewChat, u"Chat preview"_q);
		addLocalRow(MapKind::Chats, Action::NextFolder, u"Next folder"_q);
		addLocalRow(MapKind::Music, Action::TogglePlayback, u"Play / pause"_q);
		local.rows.push_back({
			.chords = { { u"←"_q }, { u"→"_q } },
			.label = u"Seek back / forward in List"_q,
			.contextTag = u"music"_q,
		});
		cards.push_back(std::move(local));
	}
	{
		auto calls = ModalUi::HelpSection{ .title = u"CALL WINDOW"_q };
		for (const auto &binding : callBindings) {
			const auto &command = FindCommand(binding.action);
			calls.rows.push_back({
				.chords = { ChordCaps(binding.keys) },
				.label = command.label(),
				.commandId = QString::fromLatin1(command.id),
			});
		}
		if (!calls.rows.empty()) {
			cards.push_back(std::move(calls));
		}
	}
	{
		auto hints = ModalUi::HelpSection{ .title = u"CLICK, ACTIONS & COPY"_q };
		pushRow(hints.rows, rowFor(Action::WindowHint, u"Click or reply to a visible target"_q, 1));
		pushRow(hints.rows, rowFor(Action::WindowHintMenu, u"Show actions for a visible target"_q, 1));
		pushRow(hints.rows, rowFor(Action::CopyMessage, u"Copy message text"_q, 1));
		pushRow(hints.rows, rowFor(Action::CopyMessageLink, u"Copy message link"_q, 1));
		pushRow(hints.rows, rowFor(Action::CopyMessageUrl, u"Copy URL in message"_q, 1));
		pushRow(hints.rows, rowFor(Action::OpenMessageUrl, u"Open URL in message"_q, 2));
		pushRow(hints.rows, rowFor(Action::ReplyToMessage, u"Reply to message"_q, 1, true));
		pushRow(hints.rows, rowFor(Action::EditMessage, u"Edit message"_q, 1, true));
		pushRow(hints.rows, rowFor(Action::SelectMessage, u"Select message"_q, 1));
		pushRow(hints.rows, rowFor(Action::MessageMenu, u"Message menu"_q, 1));
		cards.push_back(std::move(hints));
	}
	{
		auto panes = ModalUi::HelpSection{ .title = u"PANES, FOLDERS & TOGGLES"_q };
		pushRow(panes.rows, rowFor(Action::UnreadBuffer, u"Unread unmuted chats"_q, 1));
		pushRow(panes.rows, rowFor(Action::FocusChats, u"Focus chat list"_q, 1));
		pushRow(panes.rows, rowFor(Action::FocusConversation, u"Focus conversation"_q, 1));
		pushRow(panes.rows, rowFor(Action::FocusOtherPane, u"Toggle pane"_q, 1));
		pushRow(panes.rows, rowFor(Action::NextFolder));
		pushRow(panes.rows, rowFor(Action::PreviousFolder));
		pushRow(panes.rows, rowFor(Action::ToggleZenMode, u"Zen fullscreen chat"_q, 1));
		pushRow(panes.rows, rowFor(Action::TogglePrivacyScreen, u"Privacy screen"_q, 1));
		pushRow(panes.rows, rowFor(Action::ToggleNightMode, u"Toggle night mode"_q, 1));
		pushRow(panes.rows, rowFor(Action::Backgrounds, u"Toggle chat wallpaper"_q, 1));
		cards.push_back(std::move(panes));
	}
	{
		auto modes = ModalUi::HelpSection{ .title = u"MODES & HELP"_q };
		pushRow(modes.rows, rowFor(Action::EnterInsertMode, u"Enter Insert mode (type)"_q, 2));
		auto exitChords = std::vector<QStringList>{ { u"ESC"_q } };
		for (const auto &c : ChordsForAction(Action::EnterNormalMode, insertEff)) {
			if (exitChords.size() < 2) {
				exitChords.push_back(c);
			}
		}
		modes.rows.push_back({ .chords = std::move(exitChords), .label = u"Return to Normal / cancel"_q });
		modes.rows.push_back({ .chords = { { u"DEL"_q } }, .label = u"Back up one key in prefix"_q });
		pushRow(modes.rows, rowFor(Action::DescribeChord, u"Describe a key sequence"_q, 1));
		pushRow(modes.rows, rowFor(Action::DescribeCommand, u"Describe any command"_q, 1));
		pushRow(modes.rows, rowFor(Action::NoticeHistory, u"Recent notices (*Messages*)"_q, 1));
		pushRow(modes.rows, rowFor(Action::Help, u"All active bindings"_q, 1));
		pushRow(modes.rows, rowFor(Action::StockShortcuts, u"Stock Telegram shortcuts"_q, 1));
		pushRow(modes.rows, rowFor(Action::ReloadKeymap, u"Reload keys.edn"_q, 1));
		cards.push_back(std::move(modes));
	}

	// 2. Exhaustive active bindings grouped from most specific to most general.
	auto groups = std::vector<ModalUi::HelpSection>();
	const auto addGrouped = [&](
			const QString &title,
			const auto &pred,
			const std::vector<EffectiveBinding> &src,
			bool requireAvailable = true) {
		auto sec = ModalUi::HelpSection{ .title = title };
		auto byAction = std::map<Action, std::vector<QStringList>>();
		auto order = std::vector<Action>();
		for (const auto &b : src) {
			if (!pred(b) || (requireAvailable && !Available(b.action, target))) {
				continue;
			}
			if (!byAction.contains(b.action)) {
				order.push_back(b.action);
			}
			auto caps = ChordCaps(b.keys);
			if (!ranges::contains(byAction[b.action], caps)) {
				byAction[b.action].push_back(std::move(caps));
			}
		}
		for (const auto action : order) {
			const auto &cmd = FindCommand(action);
			sec.rows.push_back({
				.chords = std::move(byAction[action]),
				.label = cmd.label(),
				.commandId = QString::fromLatin1(cmd.id),
			});
		}
		if (!sec.rows.empty()) {
			groups.push_back(std::move(sec));
		}
	};

	if (target.contextMap) {
		addGrouped(
			u"LOCALLEADER ("_q + target.contextName + u")"_q,
			[](const EffectiveBinding &b) { return b.viaLocalleader; },
			effective);
	}
	addGrouped(
		u"CALL WINDOW"_q,
		[](const EffectiveBinding &) { return true; },
		callBindings,
		false);
	const std::pair<int, QString> leaderGroups[] = {
		{ Qt::Key_C, u"LEADER: SPC c (calls)"_q },
		{ Qt::Key_B, u"LEADER: SPC b (buffer / chat)"_q },
		{ Qt::Key_O, u"LEADER: SPC o (open)"_q },
		{ Qt::Key_N, u"LEADER: SPC n (new)"_q },
		{ Qt::Key_P, u"LEADER: SPC p (playback)"_q },
		{ Qt::Key_S, u"LEADER: SPC s (search)"_q },
		{ Qt::Key_T, u"LEADER: SPC t (toggle)"_q },
		{ Qt::Key_W, u"LEADER: SPC w (window)"_q },
		{ Qt::Key_A, u"LEADER: SPC a (accounts)"_q },
		{ Qt::Key_H, u"LEADER: SPC h (help)"_q },
	};
	for (const auto &[k, title] : leaderGroups) {
		addGrouped(
			title,
			[k](const EffectiveBinding &b) {
				return !b.viaLocalleader && b.keys.size() >= 2
					&& b.keys[0] == Qt::Key_Space && b.keys[1] == k;
			},
			effective);
	}
	addGrouped(
		u"LEADER: SPC top-level"_q,
		[](const EffectiveBinding &b) {
			return !b.viaLocalleader && b.keys.size() == 2 && b.keys[0] == Qt::Key_Space;
		},
		effective);
	addGrouped(
		u"VIM PREFIXES (g, y, [, ], C-w)"_q,
		[](const EffectiveBinding &b) {
			return !b.viaLocalleader && b.keys.size() >= 2 && b.keys[0] != Qt::Key_Space;
		},
		effective);
	addGrouped(
		u"SINGLE KEYS (Normal)"_q,
		[](const EffectiveBinding &b) {
			return !b.viaLocalleader && b.keys.size() == 1;
		},
		effective);
	addGrouped(
		u"INSERT MODE"_q,
		[](const EffectiveBinding &) { return true; },
		insertEff,
		false);

	const auto guard = QPointer(this);
	_activeLayer = startOnAllBindings
		? ActiveLayer::AllBindings
		: ActiveLayer::Cheatsheet;
	auto layer = ModalUi::CreateModalHelpLayer({
		.startOnAllBindings = startOnAllBindings,
		.keymapPath = Keymap().userPath,
		.keymapError = Keymap().error,
		.cheatsheetCards = std::move(cards),
		.activeBindingGroups = std::move(groups),
		.onTabChanged = [guard](bool showingAll) {
			if (!guard) return;
			guard->_activeLayer = showingAll
				? ActiveLayer::AllBindings
				: ActiveLayer::Cheatsheet;
			guard->refreshStatusBar();
		},
	});
	layer->lifetime().add([guard] {
		if (!guard) return;
		if (guard->_activeLayer == ActiveLayer::Cheatsheet
			|| guard->_activeLayer == ActiveLayer::AllBindings) {
			guard->_activeLayer = ActiveLayer::None;
			guard->refreshStatusBar();
		}
	});
	showKeyLayer(std::move(layer), true);
	refreshStatusBar();
}

namespace {

[[nodiscard]] std::vector<ModalUi::DescribeBinding> CollectCommandBindings(Action action) {
	auto out = std::vector<ModalUi::DescribeBinding>();
	for (const auto &b : Keymap().bindings) {
		if (b.action != action) {
			continue;
		}
		if (UsesLocalleader(b)) {
			for (const auto &ll : Keymap().localleaders) {
				auto full = ll;
				full.insert(full.end(), b.keys.begin(), b.keys.end());
				out.push_back({
					.caps = ChordCaps(full),
					.where = MapName(b.map),
				});
			}
		}
		if (b.map == MapKind::Normal || b.map == MapKind::Insert
			|| IsActiveDirectChatListBinding(b, Keymap())) {
			out.push_back({
				.caps = ChordCaps(b.keys),
				.where = MapName(b.map, false),
			});
		}
	}
	return out;
}

} // namespace

void Keys::showDescribeKeyResult(const Chord &chord, const Target &target) {
	if (!_feedbackError) {
		_feedbackText.clear();
		_feedbackTimer.stop();
	}
	const auto effective = EffectiveBindings(_normal, target.contextMap);
	auto data = ModalUi::DescribeData{
		.isKeyMode = true,
		.queriedChord = ChordCaps(chord),
	};
	const auto it = ranges::find_if(effective, [&](const EffectiveBinding &b) {
		return b.keys == chord;
	});
	const auto guard = QPointer(this);
	const auto origin = target.focus;
	const auto original = base::make_weak(target.controller);
	if (it != end(effective)) {
		const auto &cmd = FindCommand(it->action);
		data.found = true;
		data.title = CommandLabel(it->action, target);
		data.commandId = QString::fromLatin1(cmd.id);
		data.availableHere = Available(it->action, target);
		data.keylessOnPurpose = Keymap().keyless.contains(it->action);
		data.unavailableReason = QString::fromLatin1(cmd.need);
		data.bindings = CollectCommandBindings(it->action);
		const auto targetAction = it->action;
		data.onDescribeCommand = [guard, targetAction, origin, original] {
			if (!guard) {
				return;
			}
			const auto live = guard->_window->controller().sessionController();
			const auto liveTarget = (live && live == original.get() && origin)
				? FindTarget(live, origin)
				: Target();
			guard->showDescribeCommandResult(targetAction, liveTarget);
		};
	}
	// List anywhere else this chord is bound to a different command across other maps.
	for (const auto &b : Keymap().bindings) {
		if (b.keys == chord) {
			if (data.found && it != end(effective) && b.action == it->action) {
				continue;
			}
			data.elsewhere.push_back({
				.caps = ChordCaps(b.keys),
				.where = FindCommand(b.action).label() + u" ("_q
					+ MapName(b.map, !(b.map == MapKind::Chats && IsDirectChatListChord(b.keys))) + u")"_q,
			});
		}
	}
	_activeLayer = ActiveLayer::DescribeKey;
	_describeKeyHasDetails = data.found && bool(data.onDescribeCommand);
	auto layer = ModalUi::CreateDescribeLayer(std::move(data));
	layer->lifetime().add([guard] {
		if (!guard) return;
		if (guard->_activeLayer == ActiveLayer::DescribeKey) {
			guard->_activeLayer = ActiveLayer::None;
			guard->_describeKeyHasDetails = false;
			guard->refreshStatusBar();
		}
	});
	showKeyLayer(std::move(layer));
	refreshStatusBar();
}

void Keys::showDescribeCommandResult(Action action, const Target &target) {
	if (!_feedbackError) {
		_feedbackText.clear();
		_feedbackTimer.stop();
	}
	const auto &cmd = FindCommand(action);
	auto data = ModalUi::DescribeData{
		.isKeyMode = false,
		.title = CommandLabel(action, target),
		.commandId = QString::fromLatin1(cmd.id),
		.found = true,
		.availableHere = CommandAvailable(action, target),
		.keylessOnPurpose = action == Action::ModalInputToggle
			|| Keymap().keyless.contains(action),
		.unavailableReason = CommandUnavailableReason(cmd, target),
		.bindings = CollectCommandBindings(action),
	};
	const auto guard = QPointer(this);
	_activeLayer = ActiveLayer::DescribeCommand;
	_describeKeyHasDetails = false;
	auto layer = ModalUi::CreateDescribeLayer(std::move(data));
	layer->lifetime().add([guard] {
		if (!guard) return;
		if (guard->_activeLayer == ActiveLayer::DescribeCommand) {
			guard->_activeLayer = ActiveLayer::None;
			guard->refreshStatusBar();
		}
	});
	showKeyLayer(std::move(layer));
	refreshStatusBar();
}

void Keys::activateForMx() {
	_pendingMx.setSingleShot(true);
	_pendingMx.start(2000);
	QTimer::singleShot(0, this, [=] { openPendingMx(); });
	_window->controller().activate();
}

void Keys::openPendingMx() {
	if (!_pendingMx.isActive() || !owner()) {
		return;
	}
	_pendingMx.stop();
	if ((!Enabled() && !MxShortcutInStockMode()) || _preeditInput
		|| _activeLayer == ActiveLayer::Palette) {
		return;
	}
	if (!QApplication::focusWidget()) {
		_window->setInnerFocus();
	}
	const auto target = currentTarget(QApplication::focusWidget(), true);
	if (target.focus) {
		clearPrefix();
		showPalette(false, target, Enabled() && !_normal);
	}
}

void Keys::showPalette(bool describe, const Target &target, bool fromInsert) {
	if (!_feedbackError) {
		_feedbackText.clear();
		_feedbackTimer.stop();
	}
	const auto current = owner();
	if (!current || current != target.controller || target.focus == _preeditInput) {
		return;
	}
	const auto effective = EffectiveBindings(true, target.contextMap);
	const auto accounts = Core::App().domain().orderedAccounts();
	const auto activePeer = target.chat.peer()
		? target.chat.peer()
		: current->activeChatCurrent().peer();
	auto items = std::vector<ModalUi::PaletteItem>();
	for (const auto &cmd : kCommands) {
		if (!describe && cmd.action == Action::Run) {
			continue;
		}
		const auto avail = CommandAvailable(cmd.action, target);
		auto avatarSession = base::weak_ptr<Main::Session>();
		auto avatarPeerId = PeerId(0);
		if (cmd.action == Action::OpenSavedMessages) {
			avatarSession = base::make_weak(&current->session());
			avatarPeerId = current->session().userPeerId();
		} else if (cmd.action >= Action::Account1 && cmd.action <= Action::Account6) {
			const auto idx = int(cmd.action) - int(Action::Account1);
			if (idx >= 0 && idx < int(accounts.size()) && accounts[idx]->sessionExists()) {
				avatarSession = base::make_weak(&accounts[idx]->session());
				avatarPeerId = accounts[idx]->session().userPeerId();
			}
		} else if (activePeer) {
			const auto cat = QString::fromLatin1(cmd.category);
			if (cat == u"chat"_q || cat == u"chat media"_q || cat == u"topics"_q) {
				avatarSession = base::make_weak(&current->session());
				avatarPeerId = activePeer->id;
			}
		}
		items.push_back({
			.actionId = int(cmd.action),
			.id = QString::fromLatin1(cmd.id),
			.label = CommandLabel(cmd.action, target),
			.category = QString::fromLatin1(cmd.category),
			.aliases = QString::fromLatin1(cmd.aliases),
			.unavailableReason = CommandUnavailableReason(cmd, target),
			.chords = Enabled() ? ChordsForAction(cmd.action, effective)
				: std::vector<QStringList>(),
			.available = describe ? true : avail,
			.avatarSession = std::move(avatarSession),
			.avatarPeerId = avatarPeerId,
		});
	}

	const auto revision = _revision;
	const auto origin = target.focus;
	const auto original = base::make_weak(current);
	const auto guard = QPointer(this);
	const auto previous = _activeLayer;
	const auto under = QPointer<Ui::RpWidget>(target.overLayer ? hintRoot() : nullptr);
	const auto fromLayer = target.overLayer;
	const auto kind = describe
		? ActiveLayer::DescribeCommandPicker
		: ActiveLayer::Palette;
	_activeLayer = kind;
	refreshStatusBar();

	const auto handled = std::make_shared<bool>(false);
	const auto palettePtr = std::make_shared<QPointer<Ui::LayerWidget>>();
	const auto closePalettePosted = [guard, palettePtr] {
		if (!guard || !*palettePtr) {
			return;
		}
		const auto raw = palettePtr->data();
		const auto stack = QPointer(dynamic_cast<Ui::LayerStackWidget*>(raw->parentWidget()));
		raw->closeLayer();
		if (stack) {
			stack->finishAnimating();
		}
	};
	const auto sameLayer = [guard, under] {
		return under
			? guard->hintRoot() == under
			: !guard->_window->controller().isLayerShown();
	};
	const auto restoreOrigin = [guard, revision, origin, original, fromInsert, sameLayer] {
		if (!guard) {
			return;
		}
		const auto live = guard->owner();
		if (live && live == original.get() && revision == guard->_revision
			&& origin && origin->isVisible() && origin->isEnabled()
			&& sameLayer()) {
			if (fromInsert && Enabled()) {
				guard->_normal = false;
			}
			origin->setFocus(Qt::OtherFocusReason);
		}
		if (guard) {
			guard->refreshStatusBar();
		}
	};
	auto layer = ModalUi::CreateCommandPaletteLayer({
		.promptBadge = describe ? u"Describe"_q : u"M-x"_q,
		.placeholder = describe
			? u"Describe any command (orderless, e.g. \"pin\")..."_q
			: u"Execute command (orderless, e.g. \"opm\", M-p/n history)..."_q,
		.describeMode = describe,
		.items = std::move(items),
		.history = MxHistory(),
		.onPick = [=](int actionId, QString query) {
			*handled = true;
			if (!guard) {
				return;
			}
			guard->_activeLayer = previous;
			const auto action = Action(actionId);
			// Defer layer destruction until after the input/mouse/event-filter handler unwinds.
			QTimer::singleShot(0, guard.data(), [=] {
				if (!guard || revision != guard->_revision) {
					return;
				}
				closePalettePosted();
				if (!guard) {
					return;
				}
				const auto live = guard->owner();
				if (!live || live != original.get() || revision != guard->_revision
					|| !sameLayer()) {
					guard->refreshStatusBar();
					return;
				}
				const auto focus = (fromLayer && !under)
					? QPointer(QApplication::focusWidget())
					: origin;
				if (!focus || !focus->isVisible() || !focus->isEnabled()) {
					return;
				}
				focus->setFocus(Qt::OtherFocusReason);
				if (!guard || !focus || guard->owner() != original.get()
					|| revision != guard->_revision) {
					return;
				}
				const auto restored = guard->currentTarget(focus, true);
				if (restored.focus && (describe || CommandAvailable(action, restored))) {
					MxHistory().record(QString::fromLatin1(FindCommand(action).id), query);
					SaveMxHistory();
					if (describe) {
						guard->showDescribeCommandResult(action, restored);
					} else {
						guard->dispatch(action, restored, 1);
					}
				}
				if (guard) {
					guard->refreshStatusBar();
				}
			});
		},
		.onCancel = [guard, handled, closePalettePosted, restoreOrigin, previous] {
			*handled = true;
			if (!guard) {
				return;
			}
			guard->_activeLayer = previous;
			// Defer layer destruction until after the key/event-filter handler unwinds.
			QTimer::singleShot(0, guard.data(), [guard, closePalettePosted, restoreOrigin] {
				if (!guard) {
					return;
				}
				closePalettePosted();
				restoreOrigin();
			});
		},
	});
	*palettePtr = layer.get();
	layer->lifetime().add([guard, kind, handled, restoreOrigin, previous] {
		if (!guard) return;
		if (guard->_activeLayer == kind) {
			guard->_activeLayer = previous;
			if (!*handled) {
				QTimer::singleShot(0, guard.data(), restoreOrigin);
				return;
			}
			guard->refreshStatusBar();
		}
	});
	showKeyLayer(std::move(layer));
}

void Keys::rememberFilterFocus(not_null<Ui::LayerWidget*> layer) {
	_filterFocusLayer = layer.get();
	const auto origin = QPointer(windowFocusWidget());
	const auto original = base::make_weak(owner());
	const auto guard = QPointer(this);
	const auto revision = _revision;
	_restoreFilterFocus = [=] {
		if (guard && original && guard->owner() == original.get()
			&& revision == guard->_revision && origin && origin->isVisible()
			&& origin->isEnabled() && !guard->_window->controller().isLayerShown()) {
			origin->setFocus(Qt::OtherFocusReason);
		}
	};
}

void Keys::closeFilterLayer(not_null<Ui::LayerWidget*> layer) {
	if (_filterFocusLayer == layer.get()) {
		const auto stack = dynamic_cast<Ui::LayerStackWidget*>(layer->parentWidget());
		if (stack && stack->topShownLayer() == layer.get()) {
			auto restore = std::move(_restoreFilterFocus);
			if (restore) {
				QObject::connect(stack, &QObject::destroyed, this, [this, restore] {
					QTimer::singleShot(0, this, restore);
				});
			}
		}
		_filterFocusLayer = nullptr;
		_restoreFilterFocus = nullptr;
	}
	layer->closeLayer();
}

void Keys::showKeyLayer(
		std::unique_ptr<Ui::LayerWidget> layer,
		bool rememberFocus) {
	std::erase_if(_keyLayers, [](const auto &entry) { return !entry; });
	_keyLayers.emplace_back(layer.get());
	if (rememberFocus) {
		rememberFilterFocus(layer.get());
	}
	_window->showOrHideBoxOrLayer(
		std::move(layer),
		Ui::LayerOption::KeepOther,
		anim::type::normal);
}

void Keys::closeKeyLayers() {
	const auto layers = std::exchange(_keyLayers, {});
	for (auto i = layers.rbegin(); i != layers.rend(); ++i) {
		if (*i) {
			(*i)->closeLayer();
		}
	}
}

struct MxViewer {
	QPointer<QWidget> window;
	Fn<Window::SessionController*()> owner;
	Fn<void()> minimize;
};

MxViewer Viewer;

Window::Controller *MxWindow(QWidget *source) {
	for (auto widget = source; widget; widget = widget->parentWidget()) {
		if (const auto window = dynamic_cast<MainWindow*>(widget)) {
			return &window->controller();
		}
	}
	auto &app = Core::App();
	const auto active = QApplication::activeWindow();
	if (Viewer.window && Viewer.window == active) {
		if (const auto owner = Viewer.owner()) {
			return &owner->window();
		}
	} else if (app.calls().hasActivePanel()) {
		for (const auto window : app.windowStack()) {
			if (const auto session = window->maybeSession()
				; session && app.calls().hasActivePanel(session)) {
				return window;
			}
		}
	} else if (active) {
		if (const auto window = app.findWindow(active)) {
			return window;
		}
	}
	return app.activePrimaryWindow();
}

bool HandleForeignKeys(QWidget *receiver, QEvent *event) {
	static auto preedit = QPointer<QWidget>();
	const auto window = receiver->window();
	if (event->type() == QEvent::InputMethod) {
		if (!static_cast<QInputMethodEvent*>(event)->preeditString().isEmpty()) {
			preedit = receiver;
		} else if (preedit == receiver) {
			preedit.clear();
		}
		return false;
	} else if (event->type() == QEvent::WindowDeactivate) {
		if (preedit && preedit->window() == window) {
			preedit.clear();
		}
		return false;
	}
	if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) {
		return false;
	}
	const auto key = static_cast<QKeyEvent*>(event);
	if (key->modifiers() == Qt::AltModifier && ModalMx::Shortcut(
			ModalKey(*key),
			key->modifiers(),
			Enabled(),
			MxShortcutInStockMode(),
			preedit && preedit->window() == window)) {
		const auto target = MxWindow(window);
		if (!target || !UnlockedSession(*target)) {
			return false;
		}
		event->accept();
		if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
			const auto original = base::make_weak(target->sessionController());
			while (const auto popup = QApplication::activePopupWidget()) {
				if (!popup->close() || popup == QApplication::activePopupWidget()) {
					return true;
				}
			}
			if (Viewer.window && Viewer.window == QApplication::activeWindow()) {
				Viewer.minimize();
			}
			if (original && UnlockedSession(original->window()) == original.get()) {
				EnsureKeys(original->window().widget())->activateForMx();
			}
		}
		return true;
	}
	if (!Enabled() || CallSnapshot::Locked()) {
		return false;
	}
	const auto acceptsText = [](QWidget *widget) {
		return widget && widget->testAttribute(Qt::WA_InputMethodEnabled);
	};
	if (!CallSnapshot::TakesCallKey(
			window == QApplication::activeWindow(),
			Core::App().calls().hasActivePanel(),
			acceptsText(receiver) || acceptsText(QApplication::focusWidget()),
			QApplication::activePopupWidget() != nullptr,
			preedit && preedit->window() == window,
			key->isAutoRepeat())) {
		return false;
	}
	const auto physical = ModalPhysicalKey(*key);
	const auto chord = Chord{ KeyStroke(*key, physical) };
	const auto &bindings = Keymap().bindings;
	const auto found = ranges::find_if(bindings, [&](const Binding &binding) {
		return binding.map == MapKind::Call && binding.keys == chord;
	});
	if (found == end(bindings)) {
		return false;
	}
	event->accept();
	if (event->type() == QEvent::KeyPress) {
		CallSnapshot::Run(window, CallSnapshotOutput(found->action), true);
	}
	return true;
}

} // namespace

void TrackMxViewer(
		not_null<QWidget*> window,
		Fn<Window::SessionController*()> owner,
		Fn<void()> minimize) {
	Viewer = { window.get(), std::move(owner), std::move(minimize) };
}

bool HandleModalKeys(QObject *receiver, QEvent *event) {
	if (!receiver->isWidgetType()) {
		if (event->type() != QEvent::ShortcutOverride) {
			return false;
		}
		const auto focus = QApplication::focusWidget();
		const auto key = static_cast<QKeyEvent*>(event);
		if (!focus || receiver != focus->window()->windowHandle()
			|| key->modifiers() != Qt::AltModifier || ModalKey(*key) != Qt::Key_X) {
			return false;
		}
		receiver = focus;
	}
	const auto widget = static_cast<QWidget*>(receiver);
	const auto window = dynamic_cast<MainWindow*>(widget->window());
	if (!window || (QApplication::activePopupWidget()
		&& (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress))) {
		return HandleForeignKeys(widget, event);
	}
	if (const auto existing = FindKeys(window)) {
		return existing->handle(receiver, event);
	}
	if ((!Enabled() && !MxShortcutInStockMode())
		|| (event->type() != QEvent::ShortcutOverride
			&& event->type() != QEvent::KeyPress)) {
		return false;
	}
	return EnsureKeys(window)->handle(receiver, event);
}

bool HandleModalWindowHints(QWidget *receiver, QEvent *event) {
	if (!receiver || !Enabled() || (event->type() != QEvent::KeyPress
		&& event->type() != QEvent::ShortcutOverride)) {
		return false;
	}
	const auto window = dynamic_cast<MainWindow*>(receiver->window());
	const auto keys = window ? FindKeys(window) : nullptr;
	const auto press = static_cast<QKeyEvent*>(event);
	return keys && keys->handleWindowHints(receiver, press, ModalKey(*press));
}

int ModalPhysicalKey(const QKeyEvent &event) {
	return ModalKey(event);
}

bool AllowModalLayerKey(const QKeyEvent &event, not_null<QWidget*> layer, bool motion) {
	const auto window = dynamic_cast<MainWindow*>(layer->window());
	const auto keys = window ? FindKeys(window) : nullptr;
	return keys ? keys->layerKey(event, layer, motion) : !event.isAutoRepeat();
}

void CloseModalFilterLayer(not_null<Ui::LayerWidget*> layer) {
	const auto window = dynamic_cast<MainWindow*>(layer->window());
	if (const auto keys = window ? FindKeys(window) : nullptr) {
		keys->closeFilterLayer(layer);
	} else {
		layer->closeLayer();
	}
}

Qt::KeyboardModifiers ModalScrollModifiers(
		const QKeyEvent &event,
		not_null<QWidget*> layer) {
	const auto window = dynamic_cast<MainWindow*>(layer->window());
	const auto keys = window ? FindKeys(window) : nullptr;
	const auto mods = event.modifiers() & ~Qt::KeypadModifier;
	return (keys && keys->scrollShift(event)) ? Qt::NoModifier : mods;
}

void ScrollModalLayer(
		const QKeyEvent &event,
		not_null<QWidget*> layer,
		not_null<QAbstractScrollArea*> scroll,
		int delta) {
	const auto window = dynamic_cast<MainWindow*>(layer->window());
	if (const auto keys = window ? FindKeys(window) : nullptr) {
		keys->scrollKey(scroll, layer, delta, ScrollStyle::Continuous, {
			.physical = PhysicalIdentity(event),
			.repeat = event.isAutoRepeat(),
			.boostable = BareScrollChord(KeyStroke(event, ModalKey(event))),
			.shifted = keys->scrollShift(event),
		});
	} else {
		ScrollTo(scroll, scroll->verticalScrollBar()->value() + delta);
	}
}

#ifdef Q_OS_MAC
bool SwallowModalNativeRepeat(QWidget *widget, int nativeKey) {
	const auto window = dynamic_cast<MainWindow*>(widget);
	const auto keys = window ? FindKeys(window) : nullptr;
	return keys && keys->swallowNativeRepeat(nativeKey | kNativeKey);
}
#endif // Q_OS_MAC

bool ModalKeysOwnChatListFocus(QWidget *widget) {
	const auto window = dynamic_cast<MainWindow*>(widget);
	const auto keys = window ? FindKeys(window) : nullptr;
	return keys && keys->ownsChatListFocus();
}

bool CalendarDayKeysEnabled() {
	return Enabled();
}

int CalendarDayKeyOffset(const QKeyEvent &event) {
	if ((event.modifiers() & ~Qt::KeypadModifier) != Qt::ShiftModifier) {
		return 0;
	}
	switch (event.key()) {
	case Qt::Key_Left: return style::RightToLeft() ? 1 : -1;
	case Qt::Key_Right: return style::RightToLeft() ? -1 : 1;
	case Qt::Key_Up: return -7;
	case Qt::Key_Down: return 7;
	default: return 0;
	}
}

QString ZenChatListToggleLabel(
		not_null<Window::SessionController*> controller) {
	if (!controller->purpleZenHidden()
		|| !controller->window().id().hasChatsList()
		|| !controller->activeChatCurrent().thread()) {
		return {};
	}
	return (controller->adaptive().isOneColumn()
		|| controller->purpleZenChatsHidden())
		? u"Show chat list"_q
		: u"Hide chat list"_q;
}

void ToggleZenChatList(not_null<Window::SessionController*> controller) {
	if (ZenChatListToggleLabel(controller).isEmpty()) {
		return;
	} else if (controller->adaptive().isOneColumn()) {
		controller->clearSectionStack();
		return;
	}
	const auto hide = !controller->purpleZenChatsHidden();
	const auto focus = QApplication::focusWidget();
	const auto list = ChatsPane(controller);
	const auto focusConversation = hide && list && focus
		&& (list == focus || list->isAncestorOf(focus));
	controller->setPurpleZenHidden(true, hide);
	if (focusConversation) {
		controller->content()->setInnerFocus();
	}
}

void ModalFullscreenChanged(not_null<MainWindow*> window, bool fullscreen) {
	window->controller().adaptive().setPurpleFullscreen(fullscreen);
	if (const auto keys = FindKeys(window.get())) {
		keys->fullscreenChanged(fullscreen);
	}
}

void EnsureModalKeysAttached(not_null<MainWindow*> window) {
	InitPurpleNoticeDelivery();
	EnsureKeys(window);
}

int ModalKeysStatusHeight(not_null<MainWindow*> window) {
	const auto keys = FindKeys(window.get());
	return keys ? keys->statusBarHeight() : 0;
}

void UpdateModalKeysLayout(not_null<MainWindow*> window, QRect body) {
	if (const auto keys = FindKeys(window.get())) {
		keys->updateLayout(body);
	}
}

void RefreshModalKeysColumns(not_null<MainWindow*> window) {
	if (const auto keys = FindKeys(window.get())) {
		keys->refreshColumns();
	}
}

void RaiseModalKeysChrome(not_null<MainWindow*> window) {
	if (const auto keys = FindKeys(window.get())) {
		keys->raiseChrome();
	}
}

void InstallMainMenuKeys(
		not_null<Ui::LayerWidget*> menu,
		not_null<Ui::RpWidget*> contents,
		not_null<Ui::AbstractButton*> accountsToggle,
		not_null<Ui::SlideWrap<Ui::RpWidget>*> accounts) {
	using Result = base::EventFilterResult;
	if (!Enabled()) {
		return;
	}
	const auto navigation = menu->lifetime().make_state<
		::Settings::KeyNavigation>(contents);
	base::install_event_filter(menu, [=](not_null<QEvent*> event) {
		if (event->type() != QEvent::KeyPress
			|| Ui::ScreenReaderModeActive()
			|| QApplication::focusWidget() != menu.get()
			|| QApplication::activeWindow() != menu->window()
			|| QApplication::activePopupWidget()
			|| QApplication::activeModalWidget()) {
			return Result::Continue;
		}
		const auto stack = dynamic_cast<Ui::LayerStackWidget*>(
			menu->parentWidget());
		if (!stack || stack->topShownLayer() != menu.get()) {
			return Result::Continue;
		}
		const auto key = static_cast<QKeyEvent*>(event.get());
		if (key->key() == Qt::Key_A
			&& key->modifiers() == Qt::NoModifier
			&& accountsToggle->isVisibleTo(menu)
			&& !accountsToggle->isDisabled()) {
			if (!key->isAutoRepeat()) {
				accountsToggle->clicked(Qt::NoModifier, Qt::LeftButton);
				accounts->finishAnimating();
				if (accounts->toggled()) {
					navigation->selectFirstWithin(accounts);
				}
			}
			return Result::Cancel;
		}
		return navigation->handle(key)
			? Result::Cancel
			: Result::Continue;
	});
}

void BuildModalKeysSetting(::Settings::Builder::SectionBuilder &builder) {
	const auto toggle = builder.addButton({
		.id = u"advanced/purple_modal_keys"_q,
		.title = tr::lng_purple_keys_settings(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(Enabled()) | rpl::then(EnabledChanges.events()),
		.keywords = { u"keyboard"_q, u"modal"_q, u"evil"_q, u"leader"_q, u"keybindings"_q, u"shortcuts"_q },
	});
	if (toggle) {
		toggle->toggledValue() | rpl::on_next(SetEnabled, toggle->lifetime());
	}
	builder.addDividerText(tr::lng_purple_keys_settings_hint());
	const auto stockMx = builder.addButton({
		.id = u"advanced/purple_mx_in_stock_mode"_q,
		.title = MxShortcutInStockModeLabel(),
		.st = &st::settingsButtonNoIcon,
		.toggled = MxShortcutInStockModeValue(),
		.keywords = { u"M-x"_q, u"command palette"_q, u"Option+X"_q, u"Alt+X"_q },
	});
	if (stockMx) {
		stockMx->toggledValue() | rpl::on_next(
			SetMxShortcutInStockMode, stockMx->lifetime());
	}
	builder.addSkip();
}

bool ModalKeysEnabled() {
	return Enabled();
}

MusicShortcutHints MusicEffectiveShortcuts() {
	const auto caps = [](std::optional<Action> action) -> MusicKeyHint {
		return rpl::single(rpl::empty) | rpl::then(rpl::merge(
			KeymapChanges.events(),
			EnabledChanges.events() | rpl::to_empty
		)) | rpl::map([=] {
			if (!Enabled()) return QStringList();
			if (!action) return QStringList{ u"Esc"_q };
			const auto chords = ChordsForAction(*action, EffectiveBindings(true, MapKind::Music));
			const auto best = std::ranges::min_element(chords, {}, [](const QStringList &keys) {
				return keys.size();
			});
			return best == chords.end() ? QStringList() : *best;
		}) | rpl::distinct_until_changed();
	};
	return {
		.previous = caps(Action::PreviousTrack),
		.togglePlayback = caps(Action::TogglePlayback),
		.next = caps(Action::NextTrack),
		.view = caps(Action::MusicToggleTiles),
		.playlists = caps(Action::OpenPlaylists),
		.play = caps(Action::OpenChat),
		.queue = caps(Action::MusicQueueTracks),
		.add = caps(Action::MusicAddToPlaylist),
		.forward = caps(Action::MusicForwardTracks),
		.more = caps(Action::MusicTrackMenu),
		.clear = caps(std::nullopt),
		.filter = caps(Action::Search),
	};
}

bool ModalKeysInNormal(not_null<MainWindow*> window) {
	const auto keys = FindKeys(window.get());
	return Enabled() && (!keys || keys->isNormal());
}

void AcceptMusicFilter(not_null<MainWindow*> window) {
	if (const auto keys = FindKeys(window.get()); Enabled() && keys) {
		keys->acceptMusicFilter();
	}
}

rpl::producer<bool> ModalKeysEnabledChanges() {
	return EnabledChanges.events();
}

bool MxShortcutInStockMode() {
	return Core::App().settings().readPref<bool>(kStockMxPref, true);
}

rpl::producer<QString> MxShortcutInStockModeLabel() {
#ifdef Q_OS_MAC
	return tr::lng_purple_keys_mx_in_stock_mode_mac();
#else
	return tr::lng_purple_keys_mx_in_stock_mode_other();
#endif // Q_OS_MAC
}

rpl::producer<bool> MxShortcutInStockModeValue() {
	return rpl::single(MxShortcutInStockMode()) | rpl::then(StockMxChanges.events());
}

void SetMxShortcutInStockMode(bool enabled) {
	if (enabled != MxShortcutInStockMode()) {
		Core::App().settings().writePref<bool>(kStockMxPref, enabled);
		StockMxChanges.fire_copy(enabled);
	}
}

ModalNotices::DeliveryContext ModalDeliveryContext(MainWindow *window) {
	if (!window) {
		return {
			.modalEnabled = Enabled(),
			.passcodeLocked = Core::App().passcodeLocked(),
			.privacyScreenActive = Purple::PrivacyScreenActiveAny(),
		};
	}
	if (const auto keys = FindKeys(window)) {
		return keys->deliveryContext();
	}
	return {
		.modalEnabled = Enabled(),
		.passcodeLocked = Core::App().passcodeLocked() || window->controller().locked(),
		.privacyScreenActive = Purple::PrivacyScreenActiveAny() || Purple::PrivacyScreenActive(window),
		.canInterruptWindow = false,
	};
}

void SetModalStatusMessage(
		MainWindow *window,
		QString text,
		bool isError,
		int durationMs,
		bool persistent) {
	if (!window) {
		return;
	}
	if (const auto keys = FindKeys(window)) {
		keys->setStatusMessage(std::move(text), isError, durationMs, persistent);
	}
}

void RefreshModalNoticeIndicator(MainWindow *window) {
	if (!window) {
		return;
	}
	if (const auto keys = FindKeys(window)) {
		keys->refreshNoticeIndicator();
	}
}

void ShowModalNoticeLayer(
		not_null<MainWindow*> window,
		std::unique_ptr<Ui::LayerWidget> layer,
		bool isHistory) {
	if (!ModalKeysEnabled()) {
		window->showOrHideBoxOrLayer(
			std::move(layer), Ui::LayerOption::KeepOther, anim::type::normal);
	} else if (const auto keys = EnsureKeys(window)) {
		keys->showNoticeLayer(std::move(layer), isHistory);
	}
}

} // namespace Purple
