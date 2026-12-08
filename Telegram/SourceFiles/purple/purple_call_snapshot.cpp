#include "purple/purple_call_snapshot.h"

#include "calls/calls_call.h"
#include "calls/calls_instance.h"
#include "calls/group/calls_group_call.h"
#include "calls/group/calls_group_common.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "purple/purple_call_snapshot_input.h"
#include "purple/purple_call_snapshot_render.h"
#include "purple/purple_config.h"
#include "purple/purple_notices.h"
#include "purple/purple_privacy_screen.h"
#include "styles/style_calls.h"
#include "styles/style_widgets.h"
#include "ui/toast/toast.h"
#include "ui/widgets/labels.h"
#include "webrtc/webrtc_video_track.h"
#include "window/window_controller.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cstring>

namespace Purple::CallSnapshot {
namespace {

constexpr auto kBoostWait = 1500;
constexpr auto kFullHeight = 720;
constexpr auto kMediumHeight = 360;
constexpr auto kFreshWait = 250;
constexpr auto kFlashDuration = 120;
constexpr auto kFileToastDuration = crl::time(5000);

using GroupCall = Calls::GroupCall;
using Quality = Calls::Group::VideoQuality;
using QualityMode = CallSnapshotSettings::Quality;
using Track = Webrtc::VideoTrack;

struct Source {
	Calls::VideoEndpoint endpoint;
	QString label;
	bool local = false;
	bool screen = false;
};

struct Selection {
	base::weak_ptr<Calls::Call> call;
	base::weak_ptr<GroupCall> group;
	std::vector<Source> sources;
};

bool Active(Track *track) {
	return track && track->state() == Webrtc::VideoState::Active;
}

void SelectScreens(std::vector<Source> &sources, bool includeScreens) {
	if (!includeScreens && ranges::any_of(sources, [](const Source &source) {
		return !source.screen;
	})) {
		std::erase_if(sources, [](const Source &source) { return source.screen; });
	}
}

Selection Select(const CallSnapshotSettings &settings) {
	const auto &calls = Core::App().calls();
	auto result = Selection();
	auto &sources = result.sources;
	const auto label = [&](PeerData *peer) {
		return settings.labels.value_or(false) ? peer->name() : QString();
	};
	if (const auto group = calls.currentGroupCall(); group && calls.inGroupCall()) {
		for (const auto &[endpoint, unique] : group->activeVideoTracks()) {
			const auto screen = endpoint.type == Calls::VideoEndpointType::Screen;
			const auto local = screen
				? (endpoint.id == group->screenSharingEndpoint())
				: (endpoint.id == group->cameraSharingEndpoint());
			if ((local && !screen && !settings.self.value_or(true))
				|| !Active(GroupCall::TrackPointer(unique))) {
				continue;
			}
			sources.push_back({
				.endpoint = endpoint,
				.label = label(GroupCall::TrackPeer(unique)),
				.local = local,
				.screen = screen,
			});
		}
		if (!sources.empty()) {
			SelectScreens(sources, settings.screens.value_or(false));
			std::stable_partition(sources.begin(), sources.end(), [](const Source &source) {
				return !source.local || source.screen;
			});
			result.group = base::make_weak(group);
			return result;
		}
	}
	if (const auto call = calls.currentCall(); call && calls.inCall()) {
		const auto screen = call->isSharingScreen();
		if (Active(call->videoIncoming())) {
			sources.push_back({ .label = label(call->user()) });
		}
		if ((screen || settings.self.value_or(true)) && Active(call->videoOutgoing())) {
			sources.push_back({
				.label = label(call->user()->session().user()),
				.local = true,
				.screen = screen,
			});
		}
		SelectScreens(sources, settings.screens.value_or(false));
		result.call = base::make_weak(call);
	}
	return result;
}

bool SharingScreen() {
	const auto &calls = Core::App().calls();
	const auto call = calls.currentCall();
	const auto group = calls.currentGroupCall();
	return (call && call->isSharingScreen()) || (group && group->isSharingScreen());
}

Webrtc::FrameWithInfo ProbeFrame(Track *track) {
	const auto image = track->frame(Webrtc::FrameRequest());
	using Read = FrameRead;
	const auto kind = FrameReadFor(
		!image.isNull(), image.isNull() && !track->frameSize().isEmpty());
	if (kind == Read::None) {
		return {};
	}
	// The YUV accessor changes future decoding on ARGB tracks.
	return track->frameWithInfo(kind == Read::Argb);
}

int FrameHeight(Track *track) {
	const auto info = ProbeFrame(track);
	if (!info.original.isNull()) {
		return info.original.height();
	}
	return (info.format == Webrtc::FrameFormat::YUV420 && info.yuv420)
		? info.yuv420->size.height()
		: 0;
}

Frame ReadFrame(Track *track, const Source &source) {
	const auto info = ProbeFrame(track);
	auto frame = Frame{
		.rotation = info.rotation,
		.screen = source.screen,
		.label = source.label,
	};
	if (!info.original.isNull()) {
		frame.image = info.original.copy();
		return frame;
	}
	if (info.format != Webrtc::FrameFormat::YUV420 || !info.yuv420) {
		return {};
	}
	const auto &yuv = *info.yuv420;
	const auto channels = std::array{ yuv.y, yuv.u, yuv.v };
	for (auto i = size_t(0); i != channels.size(); ++i) {
		const auto size = i ? yuv.chromaSize : yuv.size;
		const auto &channel = channels[i];
		const auto width = size.width();
		if (size.isEmpty() || !channel.data || channel.stride < width) {
			return {};
		}
		const auto data = static_cast<const char*>(channel.data);
		auto bytes = QByteArray(qsizetype(width) * size.height() + 64, '\0');
		for (auto y = 0; y != size.height(); ++y) {
			std::memcpy(bytes.data() + qsizetype(y) * width,
				data + qsizetype(y) * channel.stride, width);
		}
		frame.planes[i] = std::move(bytes);
		frame.strides[i] = width;
	}
	frame.yuvSize = yuv.size;
	return frame;
}

void Flash(QWidget *window) {
	if (!window || !window->isVisible() || window->isMinimized()) {
		return;
	}
	const auto overlay = new QWidget(window);
	overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
	auto palette = overlay->palette();
	palette.setColor(QPalette::Window, Qt::white);
	overlay->setPalette(palette);
	overlay->setAutoFillBackground(true);
	overlay->setGeometry(window->rect());
	overlay->show();
	overlay->raise();
	QTimer::singleShot(kFlashDuration, overlay, &QObject::deleteLater);
}

struct SnapshotToast {
	base::weak_ptr<Ui::Toast::Instance> instance;
	QPointer<Ui::FlatLabel> label;

	void hide() const {
		if (instance) {
			instance->hide();
		}
	}
};

QWidget *FeedbackParent(QWidget *origin, Main::Session *session) {
	const auto visible = [](QWidget *widget) {
		return widget && widget->isVisible() && !widget->isMinimized();
	};
	if (visible(origin)) {
		return origin;
	}
	const auto window = session ? PurpleNoticeWindow(session) : Core::App().activeWindow();
	const auto widget = window ? window->widget().get() : nullptr;
	return visible(widget) ? widget : nullptr;
}

void HideProtectedToast(base::weak_ptr<Ui::Toast::Instance> toast) {
	if (!toast) {
		return;
	}
	const auto hide = [toast] {
		if (toast && (Locked() || SharingScreen())) {
			toast->hide();
		}
	};
	auto &lifetime = toast->widget()->lifetime();
	Core::App().passcodeLockChanges() | rpl::on_next(hide, lifetime);
	PrivacyScreenChanges() | rpl::on_next(hide, lifetime);
	const auto &calls = Core::App().calls();
	if (const auto group = calls.currentGroupCall()) {
		group->isSharingScreenValue() | rpl::on_next(hide, lifetime);
	}
	if (const auto call = calls.currentCall()) {
		call->videoOutgoing()->stateChanges() | rpl::on_next(hide, lifetime);
	}
}

SnapshotToast ShowBoostProgress(QWidget *origin, Main::Session *session) {
	const auto parent = FeedbackParent(origin, session);
	if (!parent || Locked() || SharingScreen()) {
		return {};
	}
	auto labelStyle = std::make_shared<style::FlatLabel>(st::defaultFlatLabel);
	labelStyle->style = st::defaultMultilineToast.style;
	labelStyle->textFg = st::toastFg;
	labelStyle->palette = st::defaultMultilineToast.palette;
	labelStyle->minWidth = st::defaultMultilineToast.minWidth
		- st::defaultMultilineToast.padding.left()
		- st::defaultMultilineToast.padding.right();
	auto content = object_ptr<Ui::FlatLabel>(
		nullptr, tr::lng_purple_call_snapshot_boosting(tr::now), *labelStyle);
	const auto label = content.data();
	label->lifetime().add([labelStyle = std::move(labelStyle)] {});
	const auto instance = Ui::Toast::Show(parent, {
		.content = std::move(content),
		.acceptinput = true,
		.infinite = true,
	});
	HideProtectedToast(instance);
	return { instance, label };
}

void Feedback(
		QWidget *origin,
		Main::Session *session,
		bool quiet,
		QString text,
		const QString &file = {},
		const SnapshotToast &progress = {}) {
	const auto parent = FeedbackParent(origin, session);
	if (Locked() || quiet || SharingScreen() || !parent) {
		progress.hide();
		ShowPurpleAck({
			.session = session ? std::optional(session) : std::nullopt,
			.scope = tr::lng_purple_call_snapshot_scope(tr::now),
			.text = std::move(text),
			.historyOnly = true,
		});
		return;
	}
	auto marked = file.isEmpty()
		? TextWithEntities{ std::move(text) }
		: tr::lng_purple_call_snapshot_reveal(
			tr::now, lt_text, tr::marked(std::move(text)),
			lt_link, tr::link(tr::lng_context_show_in_folder(tr::now)), tr::marked);
	const auto reveal = [file](const ClickHandlerPtr &, Qt::MouseButton button) {
		if (!file.isEmpty() && button == Qt::LeftButton) {
			File::ShowInFolder(file);
		}
		return false;
	};
	const auto duration = file.isEmpty() ? Ui::Toast::kDefaultDuration : kFileToastDuration;
	if (progress.label && progress.label->isVisible()) {
		progress.label->setMarkedText(marked);
		progress.label->setClickHandlerFilter(reveal);
		QTimer::singleShot(int(duration), progress.label.data(), [progress] {
			if (progress.instance) {
				progress.instance->hideAnimated();
			}
		});
		return;
	}
	progress.hide();
	HideProtectedToast(Ui::Toast::Show(parent, {
		.text = std::move(marked),
		.filter = reveal,
		.acceptinput = !file.isEmpty(),
		.duration = duration,
	}));
}

int QualityCost(Calls::VideoEndpointType type, Quality quality) {
	if (quality == Quality::Full) {
		return 4;
	}
	return (type == Calls::VideoEndpointType::Camera && quality == Quality::Medium)
		? 1
		: 0;
}

struct BoostedSource {
	size_t index = 0;
	Quality previous = Quality::Thumbnail;
	Quality requested = Quality::Thumbnail;
	int height = 0;
};

struct Captured {
	std::vector<Frame> frames;
	std::vector<QSize> sizes;
};

class Collector final : public QObject {
public:
	Collector(
		QWidget *origin,
		Output output,
		bool callWindow,
		CallSnapshotSettings settings,
		Selection selection);

	~Collector();

	void start();

private:
	bool startBoost();
	bool boostReady() const;
	void restoreQuality();
	void startFreshWait();
	Track *track(const Source &source) const;
	Captured readFrames(bool advance);
	void grab();
	void render(Captured best, Captured instant = {});
	void finish(Collage collage, const SavedFiles &files);

	const QPointer<QWidget> _origin;
	const Output _output;
	const bool _callWindow;
	const CallSnapshotSettings _settings;
	const Selection _selection;
	const base::weak_ptr<Main::Session> _session;
	const QDateTime _localTime = QDateTime::currentDateTime();
	Captured _instant;
	SnapshotToast _progress;
	std::vector<int> _advances;
	std::vector<BoostedSource> _boosted;
	rpl::lifetime _updates;
	QTimer _deadline;
	bool _boosting = false;
	bool _quiet = false;
	bool _grabbing = false;
};

QPointer<Collector> Running;
bool Finished = false;

Collector::Collector(
	QWidget *origin,
	Output output,
	bool callWindow,
	CallSnapshotSettings settings,
	Selection selection)
: QObject(qApp)
, _origin(origin)
, _output(output)
, _callWindow(callWindow)
, _settings(std::move(settings))
, _selection(std::move(selection))
, _session(base::make_weak(_selection.group
	? &_selection.group->peer()->session()
	: &_selection.call->user()->session()))
, _advances(_selection.sources.size())
, _quiet(SharingScreen()) {
	_deadline.setSingleShot(true);
	connect(&_deadline, &QTimer::timeout, this, [this] {
		if (_boosting) {
			startFreshWait();
		} else {
			grab();
		}
	});
}

Collector::~Collector() {
	restoreQuality();
}

Track *Collector::track(const Source &source) const {
	if (const auto group = _selection.group.get()) {
		const auto &tracks = group->activeVideoTracks();
		const auto i = tracks.find(source.endpoint);
		return (i == tracks.end()) ? nullptr : GroupCall::TrackPointer(i->second).get();
	} else if (const auto call = _selection.call.get()) {
		if (!source.local) {
			return call->videoIncoming();
		} else if (source.screen == call->isSharingScreen()) {
			return call->videoOutgoing();
		}
	}
	return nullptr;
}

void Collector::start() {
	const auto quality = _settings.quality.value_or(QualityMode::Both);
	if (quality != QualityMode::Best) {
		_instant = readFrames(true);
		if (!_instant.frames.empty() && !_quiet && _callWindow) {
			Flash(_origin);
		}
	}
	if (quality != QualityMode::Instant && startBoost()) {
		if (!_quiet && !_instant.frames.empty()) {
			_progress = ShowBoostProgress(_origin, _session.get());
		}
	} else if (!_instant.frames.empty()) {
		_grabbing = true;
		render(std::move(_instant));
	} else {
		startFreshWait();
	}
}

bool Collector::startBoost() {
	const auto group = _selection.group.get();
	if (!group) {
		return false;
	}
	const auto &tracks = group->activeVideoTracks();
	auto remote = std::vector<size_t>();
	auto cameras = 0;
	auto selectedScreenCost = 0;
	for (auto i = size_t(0); i != _selection.sources.size(); ++i) {
		const auto &source = _selection.sources[i];
		const auto found = tracks.find(source.endpoint);
		if (source.local || source.endpoint.rtmp() || found == tracks.end()) {
			continue;
		}
		remote.push_back(i);
		if (source.screen) {
			selectedScreenCost += QualityCost(
				source.endpoint.type, GroupCall::TrackQuality(found->second));
		} else {
			++cameras;
		}
	}
	auto reserved = 0;
	for (const auto &[endpoint, unique] : tracks) {
		if (endpoint.rtmp() || endpoint.id == group->cameraSharingEndpoint()
			|| endpoint.id == group->screenSharingEndpoint()
			|| ranges::any_of(remote, [&](size_t i) {
				return _selection.sources[i].endpoint == endpoint;
			})) {
			continue;
		}
		reserved += QualityCost(endpoint.type, GroupCall::TrackQuality(unique));
	}
	const auto plan = ChooseBoost(int(remote.size()), cameras, reserved, selectedScreenCost);
	if (plan == BoostQuality::None) {
		return false;
	}
	const auto full = (plan == BoostQuality::Full);
	const auto target = full ? Quality::Full : Quality::Medium;
	const auto height = full ? kFullHeight : kMediumHeight;
	for (const auto index : remote) {
		const auto &source = _selection.sources[index];
		if (!full && source.screen) {
			continue;
		}
		const auto found = tracks.find(source.endpoint);
		const auto previous = GroupCall::TrackQuality(found->second);
		_boosted.push_back({ index, previous, target, height });
	}
	const auto needBoost = ranges::any_of(_boosted, [&](const BoostedSource &entry) {
		const auto live = track(_selection.sources[entry.index]);
		return Active(live) && entry.previous < entry.requested
			&& FrameHeight(live) < entry.height;
	});
	if (!needBoost) {
		_boosted.clear();
		return false;
	}
	for (const auto &entry : _boosted) {
		group->requestVideoQuality(_selection.sources[entry.index].endpoint, entry.requested);
	}
	for (const auto &entry : _boosted) {
		const auto index = entry.index;
		if (const auto live = track(_selection.sources[index]); Active(live)) {
			live->markFrameShown();
			live->renderNextFrame() | rpl::on_next([this, index] {
				if (const auto current = track(_selection.sources[index]); Active(current)) {
					current->markFrameShown();
				}
				if (boostReady()) {
					startFreshWait();
				}
			}, _updates);
		}
	}
	_boosting = true;
	_deadline.start(kBoostWait);
	return true;
}

bool Collector::boostReady() const {
	const auto group = _selection.group.get();
	if (!group || Locked()) {
		return true;
	}
	const auto &tracks = group->activeVideoTracks();
	return ranges::all_of(_boosted, [&](const BoostedSource &entry) {
		const auto &source = _selection.sources[entry.index];
		const auto found = tracks.find(source.endpoint);
		if (found == tracks.end() || GroupCall::TrackQuality(found->second) != entry.requested) {
			return true;
		}
		const auto live = GroupCall::TrackPointer(found->second);
		return !Active(live) || FrameHeight(live) >= entry.height;
	});
}

void Collector::restoreQuality() {
	const auto group = _selection.group.get();
	const auto boosted = std::exchange(_boosted, {});
	if (!group) {
		return;
	}
	const auto &tracks = group->activeVideoTracks();
	for (const auto &entry : boosted) {
		const auto &endpoint = _selection.sources[entry.index].endpoint;
		const auto found = tracks.find(endpoint);
		if (found != tracks.end()
			&& GroupCall::TrackQuality(found->second) == entry.requested) {
			group->requestVideoQuality(endpoint, entry.previous);
		}
	}
}

void Collector::startFreshWait() {
	_boosting = false;
	_updates.destroy();
	if (Locked()) {
		grab();
		return;
	}
	for (auto i = size_t(0); i != _selection.sources.size(); ++i) {
		if (const auto current = track(_selection.sources[i]); Active(current)) {
			current->markFrameShown();
			current->renderNextFrame() | rpl::on_next([this, i] {
				if (const auto live = track(_selection.sources[i]); Active(live)) {
					live->markFrameShown();
					if (!live->frameSize().isEmpty()) {
						++_advances[i];
					}
				}
				for (auto j = size_t(0); j != _selection.sources.size(); ++j) {
					if (_advances[j] < 2 && Active(track(_selection.sources[j]))) {
						return;
					}
				}
				grab();
			}, _updates);
		}
	}
	_deadline.start(kFreshWait);
}

Captured Collector::readFrames(bool advance) {
	auto result = Captured();
	result.sizes.resize(_selection.sources.size());
	result.frames.reserve(_selection.sources.size());
	for (auto i = size_t(0); i != _selection.sources.size(); ++i) {
		const auto &source = _selection.sources[i];
		const auto live = track(source);
		if (!Active(live)) {
			continue;
		}
		if (advance) {
			live->markFrameShown();
		}
		auto frame = ReadFrame(live, source);
		const auto size = frame.image.isNull() ? frame.yuvSize : frame.image.size();
		if (size.isEmpty()) {
			continue;
		}
		const auto boosted = ranges::find(_boosted, i, &BoostedSource::index);
		if (boosted != end(_boosted)) {
			frame.requestedHeight = boosted->height;
		}
		result.sizes[i] = size;
		result.frames.push_back(std::move(frame));
	}
	return result;
}

void Collector::grab() {
	if (std::exchange(_grabbing, true)) {
		return;
	}
	_deadline.stop();
	_updates.destroy();
	_quiet = _quiet || SharingScreen();
	const auto session = _session.get();
	if (Locked() || !session) {
		restoreQuality();
		_progress.hide();
		Running.clear();
		deleteLater();
		return;
	}
	const auto &calls = Core::App().calls();
	const auto ongoing = _selection.group
		? calls.inGroupCall() && (calls.currentGroupCall() == _selection.group.get())
		: calls.inCall() && (calls.currentCall() == _selection.call.get());
	if (!ongoing) {
		restoreQuality();
		if (!_instant.frames.empty()) {
			render(std::move(_instant));
			return;
		}
		Feedback(_origin, session, _quiet, tr::lng_purple_call_snapshot_ended(tr::now),
			{}, _progress);
		Running.clear();
		deleteLater();
		return;
	}
	auto best = readFrames(false);
	restoreQuality();
	if (!_instant.frames.empty()) {
		if (QualityImproved(_instant.sizes, best.sizes)) {
			render(std::move(best), std::move(_instant));
		} else {
			render(std::move(_instant));
		}
	} else {
		if (!best.frames.empty() && !_quiet && _callWindow) {
			Flash(_origin);
		}
		render(std::move(best));
	}
}

void Collector::render(Captured best, Captured instant) {
	if (best.frames.empty()) {
		finish({}, {});
		return;
	}
	const auto background = _selection.group ? st::groupCallBg->c : st::callBgOpaque->c;
	const auto save = (_output == Output::Save);
	const auto folder = _settings.folder.value_or(QString());
	const auto png = (_settings.format == CallSnapshotSettings::Format::Png);
	auto done = crl::guard(this, [this](Collage collage, SavedFiles files) {
		finish(std::move(collage), files);
	});
	crl::async([
		best = std::move(best.frames),
		instant = std::move(instant.frames),
		background,
		localTime = _localTime,
		save,
		folder,
		png,
		done = std::move(done)
	]() mutable {
		auto result = Compose(std::move(best), background);
		auto first = (save || result.image.isNull())
			? Compose(std::move(instant), background)
			: Collage();
		if (result.image.isNull()) {
			result = std::exchange(first, {});
		}
		const auto files = (save && !result.image.isNull())
			? Save(result.image, first.image, folder, png, localTime)
			: SavedFiles();
		crl::on_main([done = std::move(done), result = std::move(result), files]() mutable {
			done(std::move(result), files);
		});
	});
}

void Collector::finish(Collage collage, const SavedFiles &files) {
	const auto session = _session.get();
	const auto locked = Locked();
	if (session && (_output != Output::Copy || !locked)) {
		const auto copy = !locked && !collage.image.isNull()
			&& (_output == Output::Copy || _settings.copy.value_or(true));
		if (copy) {
			QApplication::clipboard()->setImage(collage.image);
		}
		const auto &path = files.best.isEmpty() ? files.instant : files.best;
		const auto text = collage.image.isNull()
			? tr::lng_purple_call_snapshot_no_frames(tr::now)
			: _output == Output::Copy
			? tr::lng_purple_call_snapshot_copied(tr::now)
			: !files.instant.isEmpty() && !files.best.isEmpty()
			? tr::lng_purple_call_snapshot_saved_both(tr::now)
			: !path.isEmpty()
			? (files.paired
				? tr::lng_purple_call_snapshot_saved_one(tr::now)
				: tr::lng_purple_call_snapshot_saved(tr::now))
			: copy
			? tr::lng_purple_call_snapshot_save_failed_copied(tr::now)
			: tr::lng_purple_call_snapshot_save_failed(tr::now);
		const auto total = int(_selection.sources.size());
		auto detail = (collage.tiles == total)
			? tr::lng_purple_call_snapshot_count(tr::now, lt_count, collage.tiles)
			: tr::lng_purple_call_snapshot_partial(
				tr::now, lt_count, collage.tiles, lt_total, QString::number(total));
		if (collage.smallTiles) {
			detail = tr::lng_purple_call_snapshot_small(
				tr::now, lt_count, collage.smallTiles, lt_text, detail);
		}
		Feedback(_origin, session, _quiet, collage.image.isNull()
			? text
			: tr::lng_purple_call_snapshot_result(tr::now, lt_text, text, lt_info, detail),
			path, _progress);
	} else {
		_progress.hide();
	}
	Running.clear();
	deleteLater();
}

} // namespace

bool Locked() {
	return Finished || Core::App().passcodeLocked() || PrivacyScreenActiveAny();
}

void Finish() {
	Finished = true;
	delete Running.data();
}

bool Available() {
	return !Locked() && !Select(ActiveSettings().callSnapshot).sources.empty();
}

void Run(QWidget *origin, Output output, bool callWindow) {
	if (Locked() || Running) {
		return;
	}
	auto settings = ActiveSettings().callSnapshot;
	auto selection = Select(settings);
	if (selection.sources.empty()) {
		Feedback(origin, nullptr, false, tr::lng_purple_call_snapshot_needs_video(tr::now));
		return;
	}
	Running = new Collector(
		origin, output, callWindow, std::move(settings), std::move(selection));
	Running->start();
}

} // namespace Purple::CallSnapshot
