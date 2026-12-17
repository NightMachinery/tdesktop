/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_media_playback.h"

#include "purple/hooks/music_listening.h"
#include "purple/purple_config.h"
#include "purple/purple_media_rules.h"
#include "purple/purple_media_restart.h"
#include "purple/purple_media_seek.h"
#include "purple/purple_settings_edit.h"
#include "purple/purple_voice_queue.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_document.h"
#include "data/data_file_click_handler.h"
#include "data/data_media_types.h"
#include "data/data_channel.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_message.h"
#include "history/view/media/history_view_media.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "media/audio/media_audio.h"
#include "media/player/media_player_float.h"
#include "media/player/media_player_instance.h"
#include "media/streaming/media_streaming_instance.h"
#include "base/event_filter.h"
#include <crl/crl_on_main.h>
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/style/style_core.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_purple_media_playback.h"
#include "styles/style_settings.h"

#include <QtGui/QPainter>
#include <QtWidgets/QWidget>

#include <array>

namespace Purple {
namespace {

constexpr auto kVideoMessageScalePref = "purple-video-message-scale"_cs;
constexpr auto kLegacyFloatKeepPref = "purple-video-message-float-keep"_cs;
constexpr auto kFloatingRoundStep = 10;
constexpr auto kFloatingRoundInitialCustom = 200;
constexpr auto kPlaybackLoaderPriority = 3; // above viewers, PiP and Purple downloads

enum class FloatingRoundSizeChoice { Chat, Custom };

rpl::event_stream<> VideoMessageScaleChanges;

[[nodiscard]] bool HostedInInstantView(const HistoryView::Element *parent) {
	return parent->Get<HistoryView::InstantViewMediaRuntime>() != nullptr;
}

[[nodiscard]] bool ScaledVideoMessage(
		const DocumentData *document,
		const HistoryView::Element *parent) {
	return document
		&& parent
		&& document->isVideoMessage()
		&& (VideoMessageScale() != 100)
		&& !HostedInInstantView(parent);
}

[[nodiscard]] double PixelRatio() {
	return double(style::DevicePixelRatio());
}

[[nodiscard]] QString ScaleLabel(int percent) {
	if (percent == MediaRules::kVideoMessageScaleActual) {
		return tr::lng_purple_video_message_size_actual(
			tr::now,
			lt_percent,
			QString::number(MediaRules::VideoMessageActualPercent(
				MediaRules::kVideoMessageReferenceSource,
				PixelRatio(),
				st::maxVideoMessageSize)));
	}
	return tr::lng_purple_video_message_size_percent(
		tr::now,
		lt_percent,
		QString::number(percent));
}

[[nodiscard]] std::vector<int> ScaleChoices() {
	auto result = std::vector<int>(
		begin(MediaRules::kVideoMessageScales),
		end(MediaRules::kVideoMessageScales));
	result.push_back(MediaRules::kVideoMessageScaleActual);
	return result;
}

void RelayoutVideoMessages() {
	for (const auto &entry : Core::App().domain().accounts()) {
		const auto account = entry.account.get();
		if (!account->sessionExists()) {
			continue;
		}
		auto &owner = account->session().data();
		const auto relayout = [&](not_null<PeerData*> peer) {
			const auto history = owner.historyLoaded(peer);
			if (!history) {
				return;
			}
			for (const auto &block : history->blocks) {
				for (const auto &view : block->messages) {
					const auto media = view->media();
					const auto document = media
						? media->getDocument()
						: nullptr;
					if (document && document->isVideoMessage()) {
						owner.requestItemResize(view->data());
					}
				}
			}
		};
		owner.enumerateUsers(relayout);
		owner.enumerateGroups(relayout);
		owner.enumerateBroadcasts(relayout);
	}
}

void ChooseVideoMessageScaleBox(not_null<Ui::GenericBox*> box) {
	const auto scales = ScaleChoices();
	auto options = std::vector<QString>();
	for (const auto percent : scales) {
		options.push_back(ScaleLabel(percent));
	}
	const auto current = VideoMessageScale();
	const auto initial = int(
		std::ranges::find(scales, current) - begin(scales));
	SingleChoiceBox(box, {
		.title = tr::lng_purple_video_message_size(),
		.options = options,
		.initialSelection = initial,
		.callback = [=](int index) {
			SetVideoMessageScale(scales[index]);
		},
	});
}

[[nodiscard]] std::optional<bool> LegacyFloatKeep() {
	// Old false is an explicitly stored empty byte array.
	const auto absent = QByteArray("absent");
	const auto raw = Core::App().settings().readPref<QByteArray>(
		kLegacyFloatKeepPref, absent);
	return (raw != absent) ? std::make_optional(!raw.isEmpty()) : std::nullopt;
}

void MigrateLegacyFloatSize(bool keepInChatSize) {
	const auto result = WriteSettings([=](const QString &text) {
		const auto source = MapSettingsSource(text.toUtf8());
		if (!source.ok()) {
			return SpliceResult{ .text = text, .error = source.error };
		}
		const auto explicitDesktopSize = std::ranges::any_of(
			source.nodes,
			[](const SettingsSourceNode &node) {
				return node.id == SettingId::FloatingRoundSize;
			});
		const auto pixels = MediaRules::MigrateFloatingRoundSize(
			explicitDesktopSize, keepInChatSize);
		return pixels
			? SetFloatingRoundSize(
				text, SettingsFilePath(), FloatingRoundSizePlatform::Desktop, *pixels)
			: SpliceResult{ .text = text };
	}, u"floating video message size"_q);
	if (result.ok) {
		Core::App().settings().clearPref(kLegacyFloatKeepPref);
	}
}

[[nodiscard]] QString FloatingRoundPixelsLabel(int pixels) {
	return tr::lng_purple_floating_round_pixels(
		tr::now, lt_size, QString::number(pixels));
}

[[nodiscard]] QString FloatingRoundSizeLabel(int pixels) {
	return pixels
		? FloatingRoundPixelsLabel(pixels)
		: tr::lng_purple_floating_round_chat(tr::now);
}

void ChooseFloatingRoundSizeBox(not_null<Ui::GenericBox*> box) {
	using Choice = FloatingRoundSizeChoice;
	box->setTitle(tr::lng_purple_floating_round_size());
	const auto editor = CaptureAppWideSettingsEditor(box);
	const auto initial = ActiveSettings().playback.floatingRoundSizePixels;
	const auto group = std::make_shared<Ui::RadioenumGroup<Choice>>(
		initial ? Choice::Custom : Choice::Chat);
	const auto layout = box->verticalLayout();
	Ui::AddSkip(layout);
	const auto addChoice = [&](Choice value, QString label) {
		layout->add(
			object_ptr<Ui::Radioenum<Choice>>(
				layout, group, value, label, st::settingsPrivacyOption),
			st::settingsSendTypePadding + style::margins(
				-st::lineWidth, st::settingsPrivacySkipTop, 0, 0));
	};
	addChoice(Choice::Chat, tr::lng_purple_floating_round_chat(tr::now));
	addChoice(Choice::Custom, tr::lng_purple_floating_round_custom(tr::now));

	auto control = ::Settings::MakeSliderWithLabel(
		layout,
		st::settingsScale,
		st::settingsScaleLabel,
		st::normalFont->spacew * 2,
		st::settingsScaleLabel.style.font->width(
			FloatingRoundPixelsLabel(MediaRules::kFloatingRoundMaximum)),
		true);
	const auto slider = control.slider;
	const auto label = control.label;
	layout->add(std::move(control.widget), st::settingsBigScalePadding);
	slider->setAccessibleName(tr::lng_purple_floating_round_size(tr::now));

	const auto preview = layout->add(
		object_ptr<Ui::RpWidget>(layout), st::boxRowPadding);
	const auto previewHeight = style::ConvertScale(120);
	preview->resize(0, previewHeight);
	const auto custom = box->lifetime().make_state<int>(
		initial ? initial : kFloatingRoundInitialCustom);
	const auto update = [=] {
		const auto enabled = group->current() == Choice::Custom;
		slider->setDisabled(!enabled);
		label->setText(FloatingRoundPixelsLabel(*custom));
		preview->update();
	};
	preview->paintRequest() | rpl::on_next([=] {
		const auto pixels = (group->current() == Choice::Custom)
			? *custom
			: VideoMessageSide(nullptr);
		const auto side = std::min({
			previewHeight,
			preview->width(),
			std::max(1, pixels * previewHeight / MediaRules::kFloatingRoundMaximum),
		});
		auto p = QPainter(preview);
		PainterHighQualityEnabler hq(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::imageBg);
		p.drawEllipse(
			(preview->width() - side) / 2,
			(previewHeight - side) / 2,
			side,
			side);
	}, preview->lifetime());
	group->changes() | rpl::on_next([=] { update(); }, box->lifetime());

	constexpr auto kSliderTicks = (MediaRules::kFloatingRoundMaximum
		- MediaRules::kFloatingRoundMinimum) / kFloatingRoundStep + 1;
	const auto sliderChanged = [=](int value) {
		*custom = value;
		update();
	};
	slider->setPseudoDiscrete(
		kSliderTicks,
		[](int index) {
			return MediaRules::kFloatingRoundMinimum + index * kFloatingRoundStep;
		},
		*custom,
		sliderChanged,
		sliderChanged);
	update();

	box->addButton(tr::lng_settings_save(), [=] {
		const auto pixels = group->current() == Choice::Custom ? *custom : 0;
		const auto result = WriteSettingsFromEditor(editor, [=](const QString &text) {
			return SetFloatingRoundSize(
				text, SettingsFilePath(), FloatingRoundSizePlatform::Desktop, pixels);
		}, u"floating video message size"_q, [] { return true; });
		if (result.ok) {
			box->closeBox();
		} else {
			box->uiShow()->showToast(result.error);
		}
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

[[nodiscard]] bool VoicePaused() {
	const auto state = Media::Player::instance()->getState(
		AudioMsgId::Type::Voice);
	return Media::Player::IsPausedOrPausing(state.state)
		|| Media::Player::IsStoppedOrStopping(state.state);
}

[[nodiscard]] bool SeekableCurrentVoice(
		not_null<Media::Player::Instance*> player = Media::Player::instance()) {
	using Type = AudioMsgId::Type;
	const auto state = player->getState(Type::Voice);
	return (state.id == player->current(Type::Voice))
		&& !Media::Player::IsStoppedOrStopping(state.state)
		&& (state.length > 0);
}

void RestartCurrentVoice(
		MediaRules::Restart restart,
		not_null<Media::Player::Instance*> player = Media::Player::instance()) {
	using Type = AudioMsgId::Type;
	if (restart == MediaRules::Restart::Replay) {
		player->play(player->current(Type::Voice));
		return;
	}
	player->finishSeeking(Type::Voice, 0.);
	if (Media::Player::IsPausedOrPausing(player->getState(Type::Voice).state)) {
		player->play(Type::Voice);
	}
}

not_null<Ui::AbstractButton*> AddFloatButton(
		not_null<Media::Player::Float*> floating,
		Fn<const style::icon&()> icon,
		Fn<void()> clicked,
		const QString &name) {
	const auto button = Ui::CreateChild<Ui::AbstractButton>(floating.get());
	button->resize(st::purpleFloatButtonSize, st::purpleFloatButtonSize);
	button->setAccessibleName(name);
	button->setClickedCallback(std::move(clicked));
	button->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(button);
		PainterHighQualityEnabler hq(p);
		p.setPen(Qt::NoPen);
		p.setBrush(button->isOver() ? st::msgDateImgBgOver : st::msgDateImgBg);
		p.drawEllipse(button->rect());
		icon().paintInCenter(p, button->rect());
	}, button->lifetime());
	button->hide();
	return button;
}

} // namespace

int VideoMessageScale() {
	const auto stored = Core::App().settings().readPref<QByteArray>(
		kVideoMessageScalePref);
	return MediaRules::VideoMessageScaleFromText(
		std::string_view(stored.constData(), stored.size()));
}

void SetVideoMessageScale(int percent) {
	const auto value = MediaRules::VideoMessageScaleFrom(percent);
	if (value == VideoMessageScale()) {
		return;
	}
	Core::App().settings().writePref<QByteArray>(
		kVideoMessageScalePref,
		(value == MediaRules::kVideoMessageScaleActual)
			? QByteArray(MediaRules::kVideoMessageActualText.data(),
				MediaRules::kVideoMessageActualText.size())
			: QByteArray::number(value));
	Core::App().saveSettingsDelayed();
	VideoMessageScaleChanges.fire({});
	RelayoutVideoMessages();
}

int VideoMessageSide(const DocumentData *document) {
	const auto percent = VideoMessageScale();
	if (percent == MediaRules::kVideoMessageScaleActual) {
		const auto source = document ? document->dimensions.width() : 0;
		return MediaRules::VideoMessageActualSide(source, PixelRatio());
	}
	return MediaRules::VideoMessageSide(percent, st::maxVideoMessageSize);
}

void StartFloatingRoundSizeMigration() {
	if (!LegacyFloatKeep()) {
		return;
	}
	static auto lifetime = rpl::lifetime();
	static auto pending = false;
	const auto schedule = [] {
		if (pending) {
			return;
		}
		pending = true;
		crl::on_main([] {
			pending = false;
			if (const auto keep = LegacyFloatKeep()) {
				MigrateLegacyFloatSize(*keep);
				if (!LegacyFloatKeep()) {
					lifetime.destroy();
				}
			}
		});
	};
	SettingsChanges() | rpl::on_next(schedule, lifetime);
	schedule();
}

int FloatPlayerSize(
		const QWidget *parent,
		const DocumentData *document,
		int size) {
	const auto fixedPixels = ActiveSettings().playback.floatingRoundSizePixels;
	const auto window = parent ? parent->window()->size() : QSize();
	return MediaRules::FloatPlayerSide(
		size,
		2 * st::mediaPlayerFloatMargin,
		fixedPixels ? 0 : VideoMessageSide(document),
		std::min(window.width(), window.height()),
		fixedPixels);
}

QSize VideoMessageThumbSize(
		const DocumentData *document,
		const HistoryView::Element *parent,
		int &inOutWidthMax) {
	if (!ScaledVideoMessage(document, parent)) {
		return QSize();
	}
	const auto side = MediaRules::VideoMessageThumbSide(
		VideoMessageSide(document),
		inOutWidthMax,
		st::msgMaxWidth);
	inOutWidthMax = side;
	return QSize(side, side);
}

int VideoMessageBubbleWidthLimit(
		const DocumentData *document,
		const HistoryView::Element *parent,
		int maxWidth,
		bool ephemeral) {
	return (!ephemeral && ScaledVideoMessage(document, parent))
		? MediaRules::VideoMessageBubbleLimit(maxWidth, st::msgMaxWidth)
		: 0;
}

void BuildMediaPlaybackSettings(::Settings::Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addDivider();
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"advanced/purple_media_playback"_q,
		.title = tr::lng_purple_media_playback(),
		.keywords = { u"purple"_q, u"voice"_q, u"video"_q, u"round"_q },
	});
	AddVoiceQueueSetting(builder);
	AddPrivateMusicListeningSetting(builder);
	AddSeekStepSetting(builder);
	builder.addButton({
		.id = u"advanced/purple_video_message_size"_q,
		.title = tr::lng_purple_video_message_size(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty) | rpl::then(
			VideoMessageScaleChanges.events()
		) | rpl::map([] { return ScaleLabel(VideoMessageScale()); }),
		.onClick = [=] {
			if (controller) {
				controller->show(Box(ChooseVideoMessageScaleBox));
			}
		},
		.keywords = { u"purple"_q, u"video"_q, u"round"_q, u"size"_q },
	});
	builder.addButton({
		.id = u"advanced/purple_floating_round_size"_q,
		.title = tr::lng_purple_floating_round_size(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty) | rpl::then(
			SettingsChanges()
		) | rpl::map([] {
			return FloatingRoundSizeLabel(
				ActiveSettings().playback.floatingRoundSizePixels);
		}),
		.onClick = [=] {
			if (controller) {
				controller->show(Box(ChooseFloatingRoundSizeBox));
			}
		},
		.keywords = { u"purple"_q, u"video"_q, u"round"_q, u"float"_q, u"size"_q },
	});
	builder.addDividerText(tr::lng_purple_video_message_size_about());
}

bool RestartFloatOnDoubleClick(const HistoryItem *item) {
	const auto current = Media::Player::instance()->current(
		AudioMsgId::Type::Voice);
	if (!item || !current || current.contextId() != item->fullId()) {
		return false;
	}
	RestartCurrentVoice(SeekableCurrentVoice()
		? MediaRules::Restart::Seek
		: MediaRules::Restart::Replay);
	return true;
}

bool KeepFloatVisible(const HistoryItem *item) {
	if (!item) {
		return false;
	}
	const auto player = Media::Player::instance();
	const auto current = player->current(AudioMsgId::Type::Voice);
	const auto document = current.audio();
	const auto state = player->getState(AudioMsgId::Type::Voice);
	return document
		&& (&document->session() == &item->history()->session())
		&& (current.contextId() == item->fullId())
		&& (state.id == current)
		&& !Media::Player::IsStoppedOrStopping(state.state);
}

void DecorateFloat(
		not_null<Media::Player::Float*> floating,
		Fn<void(not_null<const HistoryItem*>)> open) {
	using Type = AudioMsgId::Type;
	const auto buttons = std::array{
		AddFloatButton(floating, []() -> const style::icon& {
			return st::purpleFloatOpenIcon;
		}, [=] {
			if (const auto item = floating->item(); item && open) {
				open(item);
			}
		}, tr::lng_purple_round_float_open(tr::now)),
		AddFloatButton(floating, []() -> const style::icon& {
			return VoicePaused()
				? st::purpleFloatPlayIcon
				: st::purpleFloatPauseIcon;
		}, [] {
			Media::Player::instance()->playPause(Type::Voice);
		}, tr::lng_purple_round_float_pause(tr::now)),
		AddFloatButton(floating, []() -> const style::icon& {
			return st::purpleFloatCloseIcon;
		}, [] {
			Media::Player::instance()->stop(Type::Voice);
		}, tr::lng_purple_round_float_close(tr::now)),
	};
	const auto seek = AddFloatSeekButtons(floating);
	const auto show = [=](bool shown) {
		const auto visible = shown && floating->item() && !floating->dragged();
		for (const auto &button : buttons) {
			button->setVisible(visible);
		}
		for (const auto &button : seek) {
			button->setVisible(visible);
		}
	};
	floating->sizeValue() | rpl::on_next([=](QSize size) {
		const auto side = st::purpleFloatButtonSize;
		const auto skip = st::purpleFloatButtonSkip;
		const auto row = [&](const auto &list, int top) {
			const auto count = int(list.size());
			auto left = (size.width() - count * side - (count - 1) * skip) / 2;
			for (const auto &button : list) {
				button->move(left, top);
				left += side + skip;
			}
		};
		const auto top = (size.height() - side) / 2;
		row(buttons, top);
		row(seek, top + side + skip);
	}, floating->lifetime());
	base::install_event_filter(floating, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type == QEvent::Enter) {
			show(true);
		} else if (type == QEvent::Leave) {
			show(false);
		} else if (type == QEvent::MouseMove && floating->dragged()) {
			show(false);
		} else if (type == QEvent::MouseButtonRelease) {
			crl::on_main(floating, [=] { show(floating->underMouse()); });
		}
		return base::EventFilterResult::Continue;
	});
	const auto pause = buttons[1];
	Media::Player::instance()->updatedNotifier(
	) | rpl::filter([](const Media::Player::TrackState &state) {
		return (state.id.type() == Type::Voice);
	}) | rpl::on_next([=] {
		pause->update();
	}, pause->lifetime());
}

bool RestartOnDoubleClick(
		not_null<QWidget*> widget,
		const std::shared_ptr<ClickHandler> &active,
		Qt::MouseButton button,
		bool selecting) {
	using Type = AudioMsgId::Type;
	const auto open = dynamic_cast<DocumentOpenClickHandler*>(active.get());
	const auto document = open ? open->document().get() : nullptr;
	const auto player = Media::Player::instance();
	const auto current = player->current(Type::Voice);
	const auto context = MediaRules::ResolveRestartContext(
		open ? open->context() : FullMsgId(),
		document && (current.audio() == document),
		current.contextId());
	const auto item = document ? document->owner().message(context) : nullptr;
	const auto media = item ? item->media() : nullptr;
	const auto restart = MediaRules::RestartOnDoubleClick({
		.leftButton = (button == Qt::LeftButton),
		.selecting = selecting,
		.documentOpen = (open != nullptr),
		.voiceOrRound = document
			&& (document->isVoiceMessage() || document->isVideoMessage()),
		.viewOnce = media && (media->ttlSeconds() > 0),
		.currentTrack = document
			&& context
			&& (current.audio() == document)
			&& (current.contextId() == context),
		.seekable = SeekableCurrentVoice(player),
	});
	if (restart == MediaRules::Restart::None) {
		return false;
	}
	QueueHistoryMediaRestart(
		widget,
		player->updatedNotifier() | rpl::to_empty,
		current,
		[=] { return player->current(Type::Voice); },
		[=] {
			RestartCurrentVoice(SeekableCurrentVoice(player)
				? MediaRules::Restart::Seek
				: MediaRules::Restart::Replay, player);
		});
	return true;
}

void PrioritizePlayback(not_null<Media::Streaming::Instance*> instance) {
	instance->setPriority(kPlaybackLoaderPriority);
}

} // namespace Purple
