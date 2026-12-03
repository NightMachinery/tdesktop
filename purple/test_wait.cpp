#include "purple/purple_wait_gate.h"
#include "purple/purple_keys_work_mode.h"
#include "purple/purple_engine.h"
#include "purple/purple_state.h"
#include "purple/purple_local_choice.h"
#include "purple/purple_splice.h"
#include "purple/purple_wait_key_filter.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QAction>
#include <QtGui/QCloseEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QWindow>
#include <QtGui/qpa/qwindowsysteminterface.h>
#include <QtWidgets/QApplication>
#include <QtWidgets/QDialog>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>

#include <algorithm>
#include <cstdio>

Q_GUI_EXPORT void qt_handleKeyEvent(
	QWindow*, QEvent::Type, int, Qt::KeyboardModifiers, const QString&, bool, ushort);

namespace {

using namespace Purple;
auto Checks = 0;
auto Failures = 0;

void Check(bool ok, int line) {
	++Checks;
	if (!ok) {
		++Failures;
		std::printf("FAIL wait:%d\n", line);
	}
}

#define CHECK(expression) Check(bool(expression), __LINE__)

QString operator""_q(const char16_t *text, size_t size) { return QString::fromUtf16(text, int(size)); }

// Runs a wait to its end: the countdown's last tick, then the ready step's
// confirmation once the input guard has passed. Returns the first result
// that is not the ready step itself.
WaitResult Finish(WaitGate &gate, int64_t now) {
	const auto result = gate.tick(now);
	if (result.outcome != WaitOutcome::Pending || gate.phase() != WaitPhase::Ready) {
		return result;
	}
	return gate.confirm(now + kWaitReadyGuard);
}

namespace AccountResolutionProbe {

namespace Main {
struct Session {
	AccountKey key;
	AccountWorkMode mode = AccountWorkMode::Own;
};
}
template <typename T> using not_null = T;
auto Saved = State();
auto Clock = int64(1000);
const State &CurrentState() { return Saved; }
int64 NowUnix() { return Clock; }
AccountKey SessionAccountKey(Main::Session *session) { return session->key; }
AccountWorkMode AccountWorkModeForSession(Main::Session *session) { return session->mode; }
Resolved NormalResolution() { auto result = Resolved(); result.normal = true; return result; }
struct Gate {
	Resolved _resolved;
	std::map<QString, Resolved> _accountResolved;
	const Resolved &resolved(not_null<Main::Session*> session);
};

#include "peek-account-resolution.inc"

void Test() {
	Saved = State();
	Clock = 1000;
	auto a = Main::Session{ { 0, 101 } };
	auto b = Main::Session{ { 0, 202 } };
	auto testServer = Main::Session{ { 1, 101 } };
	auto gate = Gate();
	gate._resolved.normal = false;
	CHECK(StartPeek(Saved, Clock, 300));
	CHECK(!gate.resolved(&a).peeking);
	gate._accountResolved.clear();
	auto first = AccountPeekState(Saved, u"0-101"_q);
	CHECK(StartPeek(first, Clock, 60));
	SaveAccountPeek(Saved, u"0-101"_q, first);
	CHECK(gate.resolved(&a).peeking);
	CHECK(!gate.resolved(&b).peeking);
	CHECK(!gate.resolved(&testServer).peeking);
	auto second = AccountPeekState(Saved, u"0-202"_q);
	CHECK(StartPeek(second, Clock, 0));
	SaveAccountPeek(Saved, u"0-202"_q, second);
	Saved = ParseState(SerializeState(Saved), u"fixture"_q);
	gate._accountResolved.clear();
	CHECK(gate.resolved(&b).peeking);
	CHECK(gate.resolved(&a).peeking);
	Clock += 60;
	gate._accountResolved.clear();
	CHECK(!gate.resolved(&a).peeking);
	CHECK(gate.resolved(&b).peeking);
	b.mode = AccountWorkMode::Stock;
	CHECK(gate.resolved(&b).normal);
	CHECK(!gate.resolved(&b).peeking);
	b.mode = AccountWorkMode::Own;
	StopPeek(second);
	SaveAccountPeek(Saved, u"0-202"_q, second);
	gate._accountResolved.clear();
	CHECK(!gate.resolved(&b).peeking);
	CHECK(!gate.resolved(&a).peeking);
}

} // namespace AccountResolutionProbe

namespace AccountCloseProbe {

namespace Main {
struct Session { AccountKey key; bool filtering = true; bool peeking = false; };
}
namespace Ui { struct RpWidget {}; }
template <typename T> using not_null = T;
struct PeerData { int id = 0; };
struct History {
	Main::Session *owner;
	PeerData *peer;
	bool hidden = true;
	Main::Session &session() { return *owner; }
};
struct Chat { History *history; History *owningHistory() { return history; } };
struct Controller {
	Main::Session *owner;
	History *history;
	Main::Session &session() { return *owner; }
	Chat activeChatCurrent() { return { history }; }
};
struct Window {
	Controller *controller;
	Controller *sessionController() { return controller; }
};
namespace Core {
struct Application {
	std::map<Ui::RpWidget*, Window*> windows;
	std::vector<PeerData*> closed;
	Window *findWindow(Ui::RpWidget *widget) { return windows[widget]; }
	void closeChatFromWindows(PeerData *peer) { closed.push_back(peer); }
};
Application &App() { static auto result = Application(); return result; }
}
namespace ranges {
bool contains(const std::vector<PeerData*> &peers, PeerData *peer) {
	return std::find(peers.begin(), peers.end(), peer) != peers.end();
}
}
auto Enabled = true;
const Settings &ActiveSettings() {
	static auto result = Settings();
	result.peek.exitHiddenChats = Enabled;
	return result;
}
bool Filtering(Main::Session *session) { return session->filtering; }
bool Peeking(Main::Session *session) { return session->peeking; }
bool Filtering() { return true; }
bool Peeking() { return false; }
bool ShouldExit(History *history) { return history->hidden; }
AccountKey SessionAccountKey(Main::Session *session) { return session->key; }
struct PendingWait {
	std::vector<Ui::RpWidget*> _widgets;
	void closeHiddenChats(const QString &account);
};

#include "peek-account-close.inc"

void Test() {
	Core::App() = Core::Application();
	Enabled = true;
	auto a = Main::Session{ { 0, 101 } };
	auto b = Main::Session{ { 0, 202 } };
	auto peerA = PeerData{ 1 };
	auto peerB = PeerData{ 2 };
	auto historyA = History{ &a, &peerA };
	auto historyB = History{ &b, &peerB };
	auto controllerA = Controller{ &a, &historyA };
	auto controllerB = Controller{ &b, &historyB };
	auto windowA = Window{ &controllerA };
	auto windowB = Window{ &controllerB };
	auto widgetA = Ui::RpWidget();
	auto widgetB = Ui::RpWidget();
	Core::App().windows = { { &widgetA, &windowA }, { &widgetB, &windowB } };
	auto pending = PendingWait{ { &widgetA, &widgetB } };
	pending.closeHiddenChats(u"0-101"_q);
	CHECK(Core::App().closed == std::vector<PeerData*>{ &peerA });
	Core::App().closed.clear();
	a.peeking = true;
	pending.closeHiddenChats(u"0-101"_q);
	CHECK(Core::App().closed.empty());
	a.peeking = false;
	a.filtering = false;
	pending.closeHiddenChats(u"0-101"_q);
	CHECK(Core::App().closed.empty());
	pending.closeHiddenChats(u"0-202"_q);
	CHECK(Core::App().closed == std::vector<PeerData*>{ &peerB });
	Core::App().closed.clear();
	Enabled = false;
	pending.closeHiddenChats(u"0-202"_q);
	CHECK(Core::App().closed.empty());
	Enabled = true;
	historyB.hidden = false;
	pending.closeHiddenChats(u"0-202"_q);
	CHECK(Core::App().closed.empty());
}

} // namespace AccountCloseProbe

namespace AccountSnapshotProbe {

auto Saved = State();
const State &CurrentState() { return Saved; }
QString Snapshot(const AccountKey &account, WaitAction action) {
	struct { WaitAction action; } request = { action };
#include "peek-account-snapshot.inc"
	return snapshot();
}

void Test() {
	const auto account = AccountKey{ 0, 101 };
	Saved = State();
	Saved.activePreset = u"work"_q;
	auto first = State();
	CHECK(StartPeek(first, 1000, 120));
	SaveAccountPeek(Saved, u"0-101"_q, first);
	const auto opening = Snapshot(account, WaitAction::StartPeek);
	const auto snapshot = [&] { return Snapshot(account, WaitAction::StartPeek); };
	const auto state = opening;
	auto canceled = false;
	const auto cancel = [&] { canceled = true; };
#include "peek-account-state-change.inc"
	auto other = State();
	CHECK(StartPeek(other, 1000, 300));
	SaveAccountPeek(Saved, u"0-202"_q, other);
	CHECK(Snapshot(account, WaitAction::StartPeek) == opening);
	onChange();
	CHECK(!canceled);
	StopPeek(other);
	SaveAccountPeek(Saved, u"0-202"_q, other);
	CHECK(Snapshot(account, WaitAction::ExtendPeek) == opening);
	onChange();
	CHECK(!canceled);
	const auto strict = Snapshot(account, WaitAction::ChangePreset);
	CHECK(StartPeek(other, 1000, 300));
	SaveAccountPeek(Saved, u"1-101"_q, other);
	CHECK(Snapshot(account, WaitAction::StartPeek) == opening);
	onChange();
	CHECK(!canceled);
	CHECK(Snapshot(account, WaitAction::ChangePreset) != strict);
	CHECK(ExtendPeek(first, 1000, 60, kPeekExtendCapSeconds));
	SaveAccountPeek(Saved, u"0-101"_q, first);
	CHECK(Snapshot(account, WaitAction::StartPeek) != opening);
	onChange();
	CHECK(canceled);
	const auto extended = Snapshot(account, WaitAction::StartPeek);
	Saved.activePreset = NormalPreset();
	CHECK(Snapshot(account, WaitAction::StartPeek) != extended);
}

} // namespace AccountSnapshotProbe

namespace AccountFocusProbe {

auto Saved = State();
auto Clock = int64_t(0);
auto Enabled = true;
auto Foreground = false;
std::function<void()> Notify;
const State &CurrentState() { return Saved; }
template <typename F> void UpdateState(F apply) {
	apply(Saved);
	if (Notify) { Notify(); }
}
bool PeekEndsOnFocusLoss() { return Enabled; }
namespace crl { using time = int64_t; time now() { return Clock; } }
struct QGuiApplication {
	static Qt::ApplicationState applicationState() {
		return Foreground ? Qt::ApplicationActive : Qt::ApplicationInactive;
	}
};
namespace Core {
struct Application {
	bool locked = false;
	bool passcodeLocked() { return locked; }
	bool screenIsLocked() { return locked; }
};
Application &App() { static auto result = Application(); return result; }
}
struct Timer {
	std::optional<int64_t> due;
	void cancel() { due.reset(); }
	void callOnce(int64_t delay) { due = Clock + delay; }
};
struct PendingWait {
	std::map<QString, PeekFocusGate> _focusGates;
	Timer _focusTimer;
	void presenceChanged() {}
	void focusChanged();
};

#include "peek-account-focus.inc"

void Start(const QString &key, int seconds = 60) {
	auto state = AccountPeekState(Saved, key);
	CHECK(StartPeek(state, 1000, seconds));
	SaveAccountPeek(Saved, key, state);
}

void Test() {
	Saved = State();
	Clock = 0;
	Enabled = true;
	Foreground = false;
	Core::App().locked = false;
	auto pending = PendingWait();
	Notify = [&] { pending.focusChanged(); };
	Start(u"0-101"_q);
	pending.focusChanged();
	Clock = 999;
	Start(u"0-202"_q);
	pending.focusChanged();
	Clock = 2000;
	pending.focusChanged();
	CHECK(!AccountPeekState(Saved, u"0-101"_q).peekActive);
	CHECK(AccountPeekState(Saved, u"0-202"_q).peekActive);
	Clock = 2999;
	pending.focusChanged();
	CHECK(!AccountPeekState(Saved, u"0-202"_q).peekActive);
	Saved = State();
	pending = PendingWait();
	Clock = 0;
	Start(u"0-101"_q);
	Start(u"0-202"_q);
	pending.focusChanged();
	Clock = 1000;
	auto first = AccountPeekState(Saved, u"0-101"_q);
	CHECK(ExtendPeek(first, 1000, 60, kPeekExtendCapSeconds));
	SaveAccountPeek(Saved, u"0-101"_q, first);
	pending.focusChanged();
	Clock = 2000;
	pending.focusChanged();
	CHECK(AccountPeekState(Saved, u"0-101"_q).peekActive);
	CHECK(!AccountPeekState(Saved, u"0-202"_q).peekActive);
	Clock = 3000;
	pending.focusChanged();
	CHECK(!AccountPeekState(Saved, u"0-101"_q).peekActive);
	Enabled = false;
	Start(u"0-101"_q);
	pending.focusChanged();
	Clock = 10000;
	pending.focusChanged();
	CHECK(AccountPeekState(Saved, u"0-101"_q).peekActive);
	Core::App().locked = true;
	pending.focusChanged();
	CHECK(AccountPeekState(Saved, u"0-101"_q).peekActive);
	Enabled = true;
	pending.focusChanged();
	CHECK(!AccountPeekState(Saved, u"0-101"_q).peekActive);
	Notify = {};
}

} // namespace AccountFocusProbe

namespace AccountGateRefreshProbe {

namespace Main {
struct Session { AccountKey key; };
struct Account {
	Session *value;
	Session *maybeSession() { return value; }
	bool loggingOut() { return false; }
};
}
template <typename T> using not_null = T;
auto Saved = State();
auto Loaded = Settings();
std::function<void()> OnWrite;
auto Closed = std::vector<QString>();
const State &CurrentState() { return Saved; }
const Settings &ActiveSettings() { return Loaded; }
int64 NowUnix() { return 1000; }
template <typename F> void UpdateState(F apply) {
	const auto before = SerializeState(Saved);
	apply(Saved);
	if (SerializeState(Saved) != before && OnWrite) { OnWrite(); }
}
AccountKey SessionAccountKey(Main::Session *session) { return session->key; }
AccountWorkMode AccountWorkModeForSession(Main::Session*) { return AccountWorkMode::Own; }
void CloseHiddenPeekChats(const QString &key) { Closed.push_back(key); }
namespace Core {
struct Entry { Main::Account *account; };
struct Domain { std::vector<Entry> values; const auto &accounts() { return values; } };
struct Application { Domain value; Domain &domain() { return value; } };
Application &App() { static auto result = Application(); return result; }
}
namespace gsl {
template <typename F> struct Finally { F f; ~Finally() { f(); } };
template <typename F> auto finally(F f) { return Finally<F>{ f }; }
}
struct Changes {
	std::function<void()> notify;
	void fire(int) { const auto callback = notify; if (callback) { callback(); } }
};
Resolved NormalResolution() {
	auto result = Resolved(); result.normal = true; result.preset = NormalPreset(); return result;
}
struct Gate {
	Resolved _resolved = NormalResolution();
	std::map<QString, Resolved> _accountResolved;
	std::map<QString, AccountPeek> _accountPeeks;
	std::vector<Override> _overrides;
	bool _initialized = false;
	bool _refreshing = false;
	std::optional<bool> _refreshPending;
	Changes _changes;
	void refresh(bool settingsChanged);
	void refreshPeekTimer(const State&) {}
	const Resolved &resolved(not_null<Main::Session*> session);
};

#define LOG(expression) do {} while (false)
#include "peek-account-refresh.inc"
#undef LOG
#include "peek-account-resolution.inc"

void Test() {
	Saved = State();
	Saved.activePreset = u"work"_q;
	Loaded = Settings();
	auto preset = Preset();
	preset.name = u"work"_q;
	Loaded.presets.push_back(preset);
	Closed.clear();
	auto a = Main::Session{ { 0, 101 } };
	auto b = Main::Session{ { 0, 202 } };
	auto accountA = Main::Account{ &a };
	auto accountB = Main::Account{ &b };
	Core::App().domain().values = { { &accountA }, { &accountB } };
	auto first = State();
	CHECK(StartPeek(first, 1000, 120));
	SaveAccountPeek(Saved, u"0-101"_q, first);
	auto second = State();
	CHECK(StartPeek(second, 1000, 0));
	SaveAccountPeek(Saved, u"0-202"_q, second);
	auto gate = Gate();
	auto ended = false;
	OnWrite = [&] { gate.refresh(false); };
	gate._changes.notify = [&] {
		if (ended) { return; }
		ended = true;
		CHECK(gate.resolved(&a).peeking);
		UpdateState([](State &state) {
			auto peek = AccountPeekState(state, u"0-101"_q);
			StopPeek(peek);
			SaveAccountPeek(state, u"0-101"_q, peek);
		});
	};
	gate.refresh(false);
	CHECK(!gate.resolved(&a).peeking);
	CHECK(gate.resolved(&b).peeking);
	CHECK(Closed == std::vector<QString>{ u"0-101"_q });
	OnWrite = {};
}

} // namespace AccountGateRefreshProbe

namespace FocusPreferenceProbe {

namespace Main { struct Session {}; }
template <typename T> using not_null = T;
enum class SettingsOpenRole { AppWide, Own };
struct AccountSettingsWriteTarget {
	struct {
		struct { QString path = QString::fromLatin1("settings.toml"); } file;
		QString root = QString::fromLatin1("fixture");
		SettingsOpenRole role = SettingsOpenRole::AppWide;
		int requester = 1;
	} destination;
	int identity = 0;
};
struct AppWideSettingsEditorState {
	std::optional<AccountSettingsWriteTarget> target;
	std::function<bool()> originCurrent;
};
struct PeekOptionChange {
	std::optional<int> startDelaySeconds;
	std::optional<bool> exitHiddenChats;
	std::optional<bool> endOnFocusLoss;
	std::optional<int> readyTimeoutSeconds;
};
struct LocalSettings {
	bool present = false;
	bool value = false;
	int writes = 0;
	template <typename T> T readPref(const char *key, bool fallback) {
		CHECK(QByteArray(key) == "purple-peek-end-on-focus-loss");
		return present ? value : fallback;
	}
	template <typename T> void writePref(const char *key, bool next) {
		CHECK(QByteArray(key) == "purple-peek-end-on-focus-loss");
		present = true; value = next; ++writes;
	}
};
namespace Core {
struct Application {
	LocalSettings local;
	int saves = 0;
	LocalSettings &settings() { return local; }
	void saveSettingsDelayed() { ++saves; }
};
Application &App() { static auto app = Application(); return app; }
}
namespace tr {
inline constexpr auto now = 0;
QString lng_purple_wait_context_changed(int) { return QString::fromLatin1("context changed"); }
QString lng_purple_wait_editor_closed(int) { return QString::fromLatin1("editor closed"); }
QString lng_purple_wait_delay_invalid(int) { return QString::fromLatin1("invalid delay"); }
QString lng_purple_wait_ready_timeout_invalid(int) { return QString::fromLatin1("invalid timeout"); }
}
struct Changes { int delivered = 0; void fire_copy(bool) { ++delivered; } } FocusLossChanges;
struct WaitRequest {
	WaitAction action = WaitAction::StartPeek;
	Main::Session *session = nullptr;
	int seconds = 0;
	std::shared_ptr<AppWideSettingsEditorState> editor;
	bool same = false;
	bool onlyTightening = false;
	bool writesSettings = false;
	std::function<QString()> validate;
	std::function<QString(const std::function<bool()>&)> apply;
};
auto Gate = WaitGate();
auto Last = WaitResult();
auto Loaded = Settings();
auto Text = QString();
auto FileIdentity = 1;
auto AccountIdentity = 1;
auto FileWrites = 0;
auto UsedTarget = 0;
auto FileFails = false;
std::function<void()> BeforeCommit;
const Settings &ActiveSettings() { return Loaded; }
struct WriteResult {
	bool ok = false;
	QString error;
	std::optional<AccountSettingsWriteTarget> target;
};
template <typename Signature> using Fn = std::function<Signature>;
std::function<void()> AfterReload;
auto CompletionChecks = 0;
QString ConfigDirectory() { return QString::fromLatin1("fixture"); }
void ShowOfflineGlobalEditBulletin() { if (AfterReload) AfterReload(); }
struct RoutingPort {
	bool validateSettingsEdit(const AccountSettingsWriteTarget &target) { return target.identity == FileIdentity; }
	std::optional<AccountSettingsWriteTarget> settingsEditTarget(int, SettingsOpenRole, QString*) {
		return AccountSettingsWriteTarget{.identity = FileIdentity};
	}
	struct Result : WriteResult { bool changed = false; };
	template <typename F> Result writeSettingsEdit(const AccountSettingsWriteTarget &target, F splice, const std::function<bool()> &current) {
		UsedTarget = target.identity;
		if (!current() || target.identity != FileIdentity || FileFails) return {{.error = QString::fromLatin1("stale or held")}};
		const auto result = splice(Text);
		if (!result.ok()) return {{.error = result.error}};
		if (BeforeCommit) BeforeCommit();
		if (!current() || target.identity != FileIdentity) return {{.error = QString::fromLatin1("stale")}};
		const auto changed = result.text != Text;
		if (changed) { Text = result.text; ++FileWrites; ++FileIdentity; }
		return {{true, {}, AccountSettingsWriteTarget{ .identity = FileIdentity }}, changed};
	}
};
RoutingPort &AccountRouting() { static auto port = RoutingPort(); return port; }
struct PortConfig {
	WriteResult write(const Fn<SpliceResult(const QString&)> &op, const QString &what,
		const std::optional<AccountSettingsWriteTarget> &expected,
		const std::function<bool()> &originCurrent,
		const std::function<bool()> &committedCurrent);
	std::optional<AccountSettingsWriteTarget> checkedInput(QString*) { return std::nullopt; }
	void observeAccountFiles() {}
	void refreshAccountRows() {
		const auto parsed = ParseSettings(Text, QString()); CHECK(parsed.ok()); Loaded = parsed.settings;
	}
};
#ifndef Expects
#define Expects(value) CHECK(value)
#define PURPLE_TEST_EXPECTS
#endif
#define LOG(...) (void)0
#include "peek-config-write.inc"
#undef LOG
#ifdef PURPLE_TEST_EXPECTS
#undef Expects
#undef PURPLE_TEST_EXPECTS
#endif

template <typename F>
WriteResult WriteSettingsGuarded(const AccountSettingsWriteTarget &target, F splice, const QString &what,
		const std::function<bool()> &current, const std::function<bool()> &committed) {
	return PortConfig().write(splice, what, target, current, [=] { ++CompletionChecks; return committed(); });
}
WaitResult RequestWait(WaitRequest request) {
	CHECK(request.action == WaitAction::ChangePeekOption);
	const auto openingAccount = AccountIdentity;
	const auto target = request.editor ? request.editor->target : std::nullopt;
	const auto origin = [=] {
		return openingAccount == AccountIdentity
			&& (!request.writesSettings || (request.editor && request.editor->originCurrent
				&& request.editor->originCurrent() && target && target->identity == FileIdentity));
	};
	Last = Gate.request({
		.action = request.action,
		.delaySeconds = std::max(PeekWaitDelaySeconds(Loaded), request.seconds),
		.same = request.same,
		.onlyTightening = request.onlyTightening,
		.validate = [=] { return !origin() ? tr::lng_purple_wait_context_changed(0) : request.validate(); },
		.originCurrent = [=] { return openingAccount == AccountIdentity; },
		.apply = request.apply,
	}, 0);
	return Last;
}

void RequestPeekOptionChange(PeekOptionChange, const std::shared_ptr<AppWideSettingsEditorState>&, not_null<Main::Session*>, std::function<bool()> = {});

#include "peek-focus-preference.inc"

auto Reset(int delay = 10, bool exit = true, bool focus = false) {
	Gate.cancel(); BeforeCommit = AfterReload = nullptr; CompletionChecks = 0; FileIdentity = AccountIdentity = 1; FileWrites = UsedTarget = 0; FileFails = false;
	Core::App() = Core::Application(); Core::App().local.present = true; Core::App().local.value = focus;
	FocusLossChanges.delivered = 0;
	Text = QString::fromLatin1("version=1\n[peek]\nstart_delay_seconds=%1\nexit_hidden_chats_p=%2\n")
		.arg(delay).arg(exit ? QString::fromLatin1("true") : QString::fromLatin1("false"));
	Loaded = ParseSettings(Text, QString()).settings;
	auto editor = std::make_shared<AppWideSettingsEditorState>();
	editor->target = AccountSettingsWriteTarget{.identity = FileIdentity};
	editor->originCurrent = [] { return true; };
	return editor;
}

void ReadyTimeoutOptionCases() {
	auto session = Main::Session();
	auto editor = Reset();
	// Absent: the ten-minute fallback, and asking for it writes nothing.
	CHECK(PeekReadyTimeoutSeconds(Loaded) == kPeekReadyTimeoutDefaultSeconds);
	RequestPeekReadyTimeoutChange(kPeekReadyTimeoutDefaultSeconds, editor, &session);
	CHECK(Last.outcome == WaitOutcome::NoOp && FileWrites == 0);
	// Lowering only tightens: instant, no countdown, no ready step.
	RequestPeekReadyTimeoutChange(120, editor, &session);
	CHECK(Last.outcome == WaitOutcome::Applied && FileWrites == 1);
	CHECK(PeekReadyTimeoutSeconds(Loaded) == 120);
	CHECK(Text.contains(QString::fromLatin1("ready_timeout_seconds")));
	CHECK(PeekWaitDelaySeconds(Loaded) == 10 && PeekExitHiddenChats(Loaded));
	// Raising loosens: the countdown, then its own ready step.
	RequestPeekReadyTimeoutChange(900, editor, &session);
	CHECK(Last.outcome == WaitOutcome::Pending && FileWrites == 1);
	CHECK(Gate.tick(10000).outcome == WaitOutcome::Pending && Gate.phase() == WaitPhase::Ready);
	CHECK(PeekReadyTimeoutSeconds(Loaded) == 120 && FileWrites == 1);
	CHECK(Gate.confirm(10000 + kWaitReadyGuard).outcome == WaitOutcome::Applied);
	CHECK(PeekReadyTimeoutSeconds(Loaded) == 900 && FileWrites == 2);
	// Abort, in either phase, keeps the old value.
	RequestPeekReadyTimeoutChange(1200, editor, &session);
	CHECK(Last.outcome == WaitOutcome::Pending);
	Gate.cancel();
	RequestPeekReadyTimeoutChange(1200, editor, &session);
	CHECK(Gate.tick(10000).outcome == WaitOutcome::Pending);
	Gate.cancel();
	CHECK(PeekReadyTimeoutSeconds(Loaded) == 900 && FileWrites == 2);
	// Below the minimum is refused, never written.
	for (const auto low : { kPeekReadyTimeoutMinimumSeconds - 1, 0, -5 }) {
		RequestPeekReadyTimeoutChange(low, editor, &session);
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 2);
	}
	// A shorter timeout with a looser companion change still waits.
	RequestPeekOptionChange({.exitHiddenChats = false, .readyTimeoutSeconds = 60}, editor, &session, {});
	CHECK(Last.outcome == WaitOutcome::Pending);
	CHECK(Finish(Gate, 10000).outcome == WaitOutcome::Applied);
	CHECK(PeekReadyTimeoutSeconds(Loaded) == 60 && !PeekExitHiddenChats(Loaded));
}

void ReadyStepCases() {
	auto gate = WaitGate();
	auto writes = 0;
	auto foreground = true;
	auto valid = true;
	const auto operation = [&](int delay, int timeout) {
		return WaitOperation{
			.action = WaitAction::StartPeek,
			.delaySeconds = delay,
			.readyTimeoutSeconds = timeout,
			.validate = [&] { return valid ? QString() : QString::fromLatin1("changed"); },
			.originCurrent = [&] { return foreground; },
			.apply = [&](const std::function<bool()> &current) {
				CHECK(current());
				++writes;
				return QString();
			},
		};
	};

	// Countdown, then the ready step; only the button applies.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.phase() == WaitPhase::Countdown && gate.remaining(1) == 10);
	CHECK(gate.confirm(5000).outcome == WaitOutcome::Pending && writes == 0);
	CHECK(gate.tick(9999).outcome == WaitOutcome::Pending && gate.phase() == WaitPhase::Countdown);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending && gate.phase() == WaitPhase::Ready);
	CHECK(gate.remaining(10000) == 0 && writes == 0);
	for (auto now = int64_t(10000); now < 40000; now += 250) {
		CHECK(gate.tick(now).outcome == WaitOutcome::Pending);
	}
	CHECK(writes == 0);
	// The input guard: nothing confirms for 500 ms after it shows.
	gate.cancel();
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending);
	CHECK(gate.inputGuarded(10000) && gate.inputGuarded(10499) && !gate.inputGuarded(10500));
	CHECK(gate.confirm(10000).outcome == WaitOutcome::Pending);
	CHECK(gate.confirm(10499).outcome == WaitOutcome::Pending && writes == 0);
	CHECK(gate.confirm(10500).outcome == WaitOutcome::Applied && writes == 1);
	CHECK(!gate.pending() && gate.phase() == WaitPhase::Idle);
	CHECK(gate.confirm(10600).outcome == WaitOutcome::NoOp && writes == 1);
	// The guard counts from the tick that showed the step, and starts again
	// when the cover comes back from a lock.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(12000).outcome == WaitOutcome::Pending);
	CHECK(gate.confirm(12499).outcome == WaitOutcome::Pending);
	gate.guardInput(20000);
	CHECK(gate.confirm(20499).outcome == WaitOutcome::Pending && writes == 1);
	CHECK(gate.confirm(20500).outcome == WaitOutcome::Applied && writes == 2);

	// Abort in the ready step writes nothing.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending);
	gate.cancel();
	CHECK(gate.tick(10500).outcome == WaitOutcome::NoOp);
	CHECK(gate.confirm(10500).outcome == WaitOutcome::NoOp && writes == 2);

	// The timeout ends it quietly, counted from the end of the countdown.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(39999).outcome == WaitOutcome::Pending);
	const auto expired = gate.tick(40000);
	CHECK(expired.outcome == WaitOutcome::Expired && expired.error.isEmpty());
	CHECK(!gate.pending() && writes == 2);
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending);
	CHECK(gate.confirm(40000).outcome == WaitOutcome::Expired && writes == 2);
	// Slept through: the first tick after waking sees the real time.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(25000).outcome == WaitOutcome::Pending && gate.phase() == WaitPhase::Ready);
	CHECK(gate.tick(40000).outcome == WaitOutcome::Expired);
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(3600000).outcome == WaitOutcome::Expired && writes == 2);
	// Zero means the ten-minute default; less than the minimum is raised.
	CHECK(gate.request(operation(10, 0), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000 + kPeekReadyTimeoutDefaultSeconds * 1000 - 1).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000 + kPeekReadyTimeoutDefaultSeconds * 1000).outcome == WaitOutcome::Expired);
	CHECK(gate.request(operation(10, 3), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000 + kPeekReadyTimeoutMinimumSeconds * 1000 - 1).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000 + kPeekReadyTimeoutMinimumSeconds * 1000).outcome == WaitOutcome::Expired);

	// While waiting, foreground is presence's question, not the gate's: a
	// lock keeps the wait. The button checks it again and refuses.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	foreground = false;
	CHECK(gate.tick(5000).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending && gate.phase() == WaitPhase::Ready);
	CHECK(gate.confirm(10500).outcome == WaitOutcome::Refused && writes == 2);
	foreground = true;
	// A stale context still cancels in either phase, with its message.
	for (const auto ready : { false, true }) {
		CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
		if (ready) {
			CHECK(gate.tick(10000).outcome == WaitOutcome::Pending);
		}
		valid = false;
		const auto refused = gate.tick(10250);
		CHECK(refused.outcome == WaitOutcome::Refused && !refused.error.isEmpty());
		CHECK(!gate.pending() && writes == 2);
		valid = true;
	}
	// The button re-validates: a change between the last tick and the press
	// refuses.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending);
	valid = false;
	CHECK(gate.confirm(10500).outcome == WaitOutcome::Refused && writes == 2);
	valid = true;
	// Zero delay: applied at once, no countdown and no ready step.
	CHECK(gate.request(operation(0, 30), 0).outcome == WaitOutcome::Applied && writes == 3);
	CHECK(gate.phase() == WaitPhase::Idle);
	// A late tick of a cancelled wait cannot touch the next one.
	CHECK(gate.request(operation(10, 30), 0).outcome == WaitOutcome::Pending);
	gate.cancel();
	CHECK(gate.request(operation(20, 30), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(10000).outcome == WaitOutcome::Pending && gate.phase() == WaitPhase::Countdown);
	gate.cancel();

	// Keys.
	using enum WaitKeyVerdict;
	for (const auto enter : { false, true }) {
		for (const auto repeat : { false, true }) {
			for (const auto guarded : { false, true }) {
				CHECK(ClassifyWaitKey(WaitPhase::Countdown, guarded, enter, repeat) == Abort);
			}
			CHECK(ClassifyWaitKey(WaitPhase::Ready, true, enter, repeat) == Ignore);
		}
		CHECK(ClassifyWaitKey(WaitPhase::Ready, false, enter, true) == Ignore);
	}
	CHECK(ClassifyWaitKey(WaitPhase::Ready, false, true, false) == Confirm);
	CHECK(ClassifyWaitKey(WaitPhase::Ready, false, false, false) == Abort);
}

void PresenceCases() {
	const auto settle = kWaitAwaySettle;
	const auto grace = kWaitLockAfterAway;
	{
		// A switch to another app cancels once no lock came in time.
		auto presence = WaitPresence();
		CHECK(!presence.update(true, false, 0));
		CHECK(!presence.update(false, false, 100));
		CHECK(!presence.update(false, false, 100 + grace - 1));
		CHECK(presence.update(false, false, 100 + grace));
	}
	{
		// Switch away, lock a second later, unlock, click back within the
		// settle window: still a switch, so the wait is gone.
		auto presence = WaitPresence();
		CHECK(!presence.update(false, false, 100));
		CHECK(presence.update(false, true, 1100));
		auto lateTick = WaitPresence();
		CHECK(!lateTick.update(false, false, 100));
		CHECK(lateTick.update(false, false, 350 + grace));
		CHECK(!presence.locked());
	}
	{
		// Switching away and back before it ends still cancels.
		auto presence = WaitPresence();
		CHECK(!presence.update(false, false, 100));
		CHECK(presence.update(true, false, 400));
	}
	{
		// Inactive first, lock right after it: a lock. The wait lives
		// through it, however long, and resumes on return.
		auto presence = WaitPresence();
		CHECK(!presence.update(false, false, 100));
		CHECK(!presence.update(false, true, 100 + grace - 1));
		CHECK(presence.locked());
		CHECK(!presence.update(false, true, 8 * 3600 * 1000));
		CHECK(!presence.update(false, false, 8 * 3600 * 1000 + 50));
		CHECK(!presence.locked());
		CHECK(!presence.update(true, false, 8 * 3600 * 1000 + 300));
		CHECK(!presence.update(true, false, 8 * 3600 * 1000 + 300 + 10 * settle));
		// And a later switch away still cancels.
		CHECK(!presence.update(false, false, 9 * 3600 * 1000));
		CHECK(presence.update(false, false, 9 * 3600 * 1000 + grace));
	}
	{
		// A lock signal later than that is a switch.
		auto presence = WaitPresence();
		CHECK(!presence.update(false, false, 100));
		CHECK(presence.update(false, true, 100 + grace));
	}
	{
		// Lock first, inactive after: still a lock.
		auto presence = WaitPresence();
		CHECK(!presence.update(true, true, 0));
		CHECK(!presence.update(false, true, 50));
		CHECK(!presence.update(false, true, 50 + 10 * settle));
		CHECK(presence.locked());
	}
	{
		// Telegram's passcode lock: the app stays active throughout.
		auto presence = WaitPresence();
		CHECK(!presence.update(true, true, 0));
		CHECK(presence.locked());
		CHECK(!presence.update(true, false, 60000));
		CHECK(!presence.locked());
		CHECK(!presence.update(true, false, 60000 + 10 * settle));
	}
	{
		// Unlocked, but never back at the window: cancels at the settle end.
		auto presence = WaitPresence();
		CHECK(!presence.update(false, true, 0));
		CHECK(!presence.update(false, false, 1000));
		CHECK(!presence.update(false, false, 1000 + settle - 1));
		CHECK(presence.update(false, false, 1000 + settle));
	}
	{
		auto presence = WaitPresence();
		CHECK(!presence.update(false, true, 0));
		CHECK(!presence.update(false, false, 1000));
		CHECK(presence.update(false, true, 1000 + settle + 1));
	}
	for (const auto foreground : { false, true }) {
		auto presence = WaitPresence();
		CHECK(!presence.update(false, true, 0));
		CHECK(!presence.update(false, false, 1000));
		CHECK(presence.update(foreground, true, 1001));
	}
	for (const auto foreground : { false, true }) {
		for (const auto locked : { false, true }) {
			auto presence = WaitPresence();
			CHECK(!presence.update(false, true, 0));
			CHECK(!presence.update(false, false, 1000));
			CHECK(!presence.update(false, false, 1000 + settle - 1));
			CHECK(presence.update(foreground, locked, 1000 + settle));
		}
	}
	for (const auto lockAfter : { grace - 1, grace }) {
		auto presence = WaitPresence();
		CHECK(!presence.update(false, true, 0));
		CHECK(!presence.update(false, false, 1000));
		CHECK(!presence.update(true, false, 1001));
		CHECK(!presence.update(false, false, 1100));
		CHECK(presence.update(false, true, 1100 + lockAfter)
			== (lockAfter >= grace));
	}
	{
		auto presence = WaitPresence();
		CHECK(!presence.update(false, true, 0));
		CHECK(!presence.update(false, false, 1000));
		CHECK(!presence.update(true, false, 1000 + settle - 1));
		CHECK(!presence.update(true, false, 1000 + 10 * settle));
	}
	{
		// reset() starts a fresh wait present.
		auto presence = WaitPresence();
		CHECK(!presence.update(false, false, 100));
		presence.reset();
		CHECK(!presence.update(true, false, 200));
		CHECK(!presence.update(true, false, 200 + 10 * settle));
	}
	// A clock that counts sleep and only moves forward.
	const auto first = WaitClockNow();
	const auto second = WaitClockNow();
	CHECK(first > 0 && second >= first);
}

void CoverLayoutCases() {
	// The ready step's action never covers the countdown's Abort, and its
	// Abort sits exactly there, for any window and any wrapping.
	auto cases = 0;
	for (const auto width : { 120, 200, 320, 640, 1600 }) {
		for (const auto height : { 80, 240, 480, 900, 2000 }) {
			for (const auto countdownTitle : { 32, 64, 128 }) {
				for (const auto readyTitle : { 32, 64, 128, 256 }) {
					for (const auto hint : { 20, 60, 140, 300 }) {
						for (const auto confirm : { QSize(240, 56), QSize(560, 56), QSize(1800, 56) }) {
							const auto rects = LayoutWaitCover({
								.width = width,
								.height = height,
								.gap = 24,
								.countdownTitle = countdownTitle,
								.number = 96,
								.abort = QSize(240, 56),
								.readyTitle = readyTitle,
								.hint = hint,
								.confirm = confirm,
								.readyAbort = QSize(240, 56),
							});
							++cases;
							CHECK(!rects.confirm.intersects(rects.abort));
							CHECK(rects.readyAbort == rects.abort);
							CHECK(rects.confirm.bottom() < rects.abort.top());
							CHECK(rects.hint.bottom() < rects.confirm.top());
							CHECK(rects.readyTitle.bottom() < rects.hint.top());
						}
					}
				}
			}
		}
	}
	// No gap at all still keeps them apart.
	const auto tight = LayoutWaitCover({
		.width = 200, .height = 100, .gap = 0, .countdownTitle = 64, .number = 96,
		.abort = QSize(240, 56), .readyTitle = 128, .hint = 140,
		.confirm = QSize(400, 56), .readyAbort = QSize(240, 56),
	});
	CHECK(!tight.confirm.intersects(tight.abort) && tight.readyAbort == tight.abort);
	// A ready Abort of another height is centred on the old one, and the
	// action still clears both.
	const auto taller = LayoutWaitCover({
		.width = 640, .height = 480, .gap = 24, .countdownTitle = 64, .number = 96,
		.abort = QSize(240, 56), .readyTitle = 64, .hint = 20,
		.confirm = QSize(240, 72), .readyAbort = QSize(240, 72),
	});
	CHECK(taller.readyAbort.center() == taller.abort.center());
	CHECK(!taller.confirm.intersects(taller.abort) && !taller.confirm.intersects(taller.readyAbort));
	CHECK(cases == 5 * 5 * 3 * 4 * 4 * 3);
}

void ReadyKeyCases() {
	auto host = QWidget();
	auto cover = QWidget(&host);
	auto child = QPushButton(&cover);
	auto editor = QLineEdit(&host);
	auto filter = WaitKeyFilter();
	auto gate = WaitGate();
	auto writes = 0;
	auto aborted = 0;
	auto suspended = false;
	auto now = int64_t(0);
	host.show();
	cover.show();
	child.show();
	QCoreApplication::processEvents();
	const auto arm = [&] {
		gate.cancel();
		CHECK(gate.request({
			.action = WaitAction::StartPeek,
			.delaySeconds = 10,
			.readyTimeoutSeconds = 30,
			.validate = [] { return QString(); },
			.apply = [&](const std::function<bool()> &) { ++writes; return QString(); },
		}, 0).outcome == WaitOutcome::Pending);
		cover.show();
		child.setFocus();
		filter.arm(&host, &cover, {
			.abort = [&] { ++aborted; gate.cancel(); cover.hide(); },
			.presence = [] {},
			.suspended = [&] { return suspended; },
			.classify = [&](bool enter, bool repeat) {
				return ClassifyWaitKey(gate.phase(), gate.inputGuarded(now), enter, repeat);
			},
			.confirm = [&] {
				if (gate.confirm(now).outcome == WaitOutcome::Applied) {
					filter.disarm();
					cover.hide();
				}
			},
		});
	};
	const auto press = [&](Qt::Key key, bool repeat = false) {
		auto event = QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier, QString(), repeat);
		QApplication::sendEvent(&child, &event);
		return event.isAccepted();
	};
	// Countdown: Enter aborts like any key.
	arm();
	now = 5000;
	press(Qt::Key_Return);
	CHECK(aborted == 1 && writes == 0 && !gate.pending());
	// Ready, inside the guard: Enter, Escape and letters are swallowed.
	arm();
	now = 10000;
	CHECK(gate.tick(now).outcome == WaitOutcome::Pending);
	for (const auto key : { Qt::Key_Return, Qt::Key_Enter, Qt::Key_Escape, Qt::Key_A }) {
		CHECK(press(key));
	}
	CHECK(aborted == 1 && writes == 0 && gate.pending());
	// After the guard, auto-repeat of Enter is ignored, a fresh Enter applies.
	now = 10500;
	CHECK(press(Qt::Key_Return, true));
	CHECK(writes == 0 && gate.pending());
	press(Qt::Key_Return);
	CHECK(writes == 1 && !gate.pending() && aborted == 1);
	// Keypad Enter works too.
	arm();
	now = 10000;
	CHECK(gate.tick(now).outcome == WaitOutcome::Pending);
	now = 10500;
	press(Qt::Key_Enter);
	CHECK(writes == 2 && aborted == 1);
	// Escape and any other key abort after the guard.
	for (const auto key : { Qt::Key_Escape, Qt::Key_Space, Qt::Key_A }) {
		arm();
		now = 10000;
		CHECK(gate.tick(now).outcome == WaitOutcome::Pending);
		now = 10500;
		const auto before = aborted;
		press(key);
		CHECK(aborted == before + 1 && writes == 2 && !gate.pending());
	}
	// Behind a lock the filter passes keys through: a passcode can be typed
	// and nothing aborts or confirms.
	arm();
	now = 10000;
	CHECK(gate.tick(now).outcome == WaitOutcome::Pending);
	now = 10500;
	suspended = true;
	cover.hide();
	const auto before = aborted;
	editor.setFocus();
	auto typed = QKeyEvent(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QString::fromLatin1("x"));
	QApplication::sendEvent(&editor, &typed);
	auto enter = QKeyEvent(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	QApplication::sendEvent(&editor, &enter);
	CHECK(editor.text().endsWith('x'));
	CHECK(aborted == before && writes == 2 && gate.pending());
	suspended = false;
	filter.disarm();
	gate.cancel();
}

void Cases() {
	auto session = Main::Session();
	{
		auto editor = Reset();
		RequestPeekDelayChange(20, editor, &session);
		std::printf("POSTWRITE: outcome=%d writes=%d delay=%d editorTarget=%d liveTarget=%d\n",
			int(Last.outcome), FileWrites, PeekWaitDelaySeconds(Loaded), editor->target->identity, FileIdentity);
		CHECK(Last.outcome == WaitOutcome::Applied && FileWrites == 1);
		CHECK(CompletionChecks == 1 && editor->target->identity == FileIdentity);
		RequestPeekOptionChange({.exitHiddenChats = false, .endOnFocusLoss = true}, editor, &session, {});
		CHECK(Last.outcome == WaitOutcome::Pending);
		CHECK(Finish(Gate, 20000).outcome == WaitOutcome::Applied);
		CHECK(CompletionChecks == 2 && editor->target->identity == FileIdentity);
		CHECK(!PeekExitHiddenChats(Loaded) && PeekEndsOnFocusLoss());
		RequestPeekDelayChange(10, editor, &session);
		CHECK(Last.outcome == WaitOutcome::Pending);
		CHECK(Finish(Gate, 20000).outcome == WaitOutcome::Applied);
		CHECK(CompletionChecks == 3 && editor->target->identity == FileIdentity);
	}
	{
		auto editor = Reset(); auto reenter = false;
		editor->originCurrent = [&] { if (reenter) Gate.cancel(); return true; };
		AfterReload = [&] { reenter = true; };
		RequestPeekDelayChange(20, editor, &session);
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 1);
		CHECK(editor->target->identity == 1);
	}
	for (const auto changed : {0, 1, 2}) {
		auto editor = Reset();
		BeforeCommit = [&] {
			if (changed == 0) Loaded.peek.startDelaySeconds = 20;
			else if (changed == 1) Loaded.peek.exitHiddenChats = false;
			else Core::App().local.value = true;
		};
		RequestPeekOptionChange({.startDelaySeconds = 20, .exitHiddenChats = false, .endOnFocusLoss = true}, editor, &session, {});
		CHECK(Last.outcome == WaitOutcome::Pending);
		CHECK(Finish(Gate, 20000).outcome == WaitOutcome::Refused);
		CHECK(FileWrites == 0 && Core::App().local.writes == 0 && CompletionChecks == 0);
	}
	for (const auto stale : {0, 1, 2, 3, 4, 5}) {
		auto editor = Reset(); auto open = true; editor->originCurrent = [&] { return open; };
		AfterReload = [&] {
			if (stale == 0) ++AccountIdentity;
			else if (stale == 1) open = false;
			else if (stale == 2) Loaded.peek.startDelaySeconds = 30;
			else if (stale == 3) Core::App().local.value = true;
			else if (stale == 4) ++FileIdentity;
			else Gate.cancel();
		};
		RequestPeekOptionChange({.startDelaySeconds = 20, .endOnFocusLoss = true}, editor, &session, {});
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 1);
		CHECK(Core::App().local.writes == 0);
		CHECK(editor->target->identity == 1);
	}

	for (const auto oldDelay : {0, 10, 20}) for (const auto nextDelay : {0, 10, 20}) {
		for (const auto oldExit : {false, true}) for (const auto nextExit : {false, true}) {
			for (const auto oldFocus : {false, true}) for (const auto nextFocus : {false, true}) {
				auto editor = Reset(oldDelay, oldExit, oldFocus);
				const auto original = Text;
				const auto same = oldDelay == nextDelay && oldExit == nextExit && oldFocus == nextFocus;
				const auto tightening = nextDelay >= oldDelay && (!oldExit || nextExit) && (!oldFocus || nextFocus);
				const auto delay = std::max(oldDelay, nextDelay);
				const auto request = [&] {
					RequestPeekOptionChange({nextDelay, nextExit, nextFocus}, editor, &session, {});
				};
				request();
				if (same) {
					CHECK(Last.outcome == WaitOutcome::NoOp);
				} else if (tightening || !delay) {
					CHECK(Last.outcome == WaitOutcome::Applied);
				} else {
					CHECK(Last.outcome == WaitOutcome::Pending);
					CHECK(Text == original && FileWrites == 0 && Core::App().local.writes == 0);
					Gate.cancel(); CHECK(Gate.tick(int64_t(delay) * 1000).outcome == WaitOutcome::NoOp);
					CHECK(Text == original && FileWrites == 0 && Core::App().local.writes == 0);
					request(); CHECK(Gate.tick(int64_t(delay) * 1000 - 1).outcome == WaitOutcome::Pending);
					CHECK(Finish(Gate, int64_t(delay) * 1000).outcome == WaitOutcome::Applied);
				}
				CHECK(PeekWaitDelaySeconds(Loaded) == nextDelay);
				CHECK(PeekExitHiddenChats(Loaded) == nextExit);
				CHECK(PeekEndsOnFocusLoss() == nextFocus);
				CHECK(FileWrites == int(oldDelay != nextDelay || oldExit != nextExit));
				CHECK(Core::App().local.writes == int(oldFocus != nextFocus));
				CHECK(editor->target->identity == FileIdentity);
				CHECK(CompletionChecks == FileWrites);
			}
		}
	}
	{
		Reset(); Core::App().local.present = false;
		CHECK(!PeekEndsOnFocusLoss());
		RequestPeekFocusLossChange(true, &session, {});
		CHECK(Last.outcome == WaitOutcome::Applied && Core::App().local.writes == 1);
	}
	{
		auto editor = Reset(); auto open = true;
		editor->originCurrent = [&] { return open; };
		BeforeCommit = [&] { open = false; };
		RequestPeekDelayChange(20, editor, &session);
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 0);
		CHECK(PeekWaitDelaySeconds(Loaded) == 10);
	}
	{
		auto editor = Reset(); auto reenter = false;
		editor->originCurrent = [&] { if (reenter) Gate.cancel(); return true; };
		BeforeCommit = [&] { reenter = true; };
		RequestPeekDelayChange(20, editor, &session);
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 0);
		CHECK(PeekWaitDelaySeconds(Loaded) == 10);
	}
	for (const auto stale : {0, 1, 2, 3}) {
		auto editor = Reset(); auto open = true; editor->originCurrent = [&] { return open; };
		RequestPeekOptionChange({.exitHiddenChats = false}, editor, &session, {});
		CHECK(Last.outcome == WaitOutcome::Pending);
		if (stale == 0) open = false;
		else if (stale == 1) ++AccountIdentity;
		else if (stale == 2) ++FileIdentity;
		else Loaded.peek.exitHiddenChats = false;
		CHECK(Finish(Gate, 10000).outcome == WaitOutcome::Refused); CHECK(FileWrites == 0);
	}
	{
		auto editor = Reset();
		RequestPeekOptionChange({.exitHiddenChats = false}, editor, &session, {});
		editor->target->identity = 77;
		CHECK(Finish(Gate, 10000).outcome == WaitOutcome::Applied);
		CHECK(UsedTarget == 1 && FileWrites == 1);
	}
	{
		auto editor = Reset(); editor->target.reset();
		RequestPeekOptionChange({.exitHiddenChats = false}, editor, &session, {});
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 0);
		RequestPeekDelayChange(-1, editor, &session);
		CHECK(Last.outcome == WaitOutcome::Refused && FileWrites == 0);
	}
	{
		auto editor = Reset(); Text = QString::fromLatin1("version=1\n"); Loaded = ParseSettings(Text, QString()).settings;
		RequestPeekDelayChange(10, editor, &session);
		CHECK(Last.outcome == WaitOutcome::NoOp && FileWrites == 0);
		CHECK(Text == QString::fromLatin1("version=1\n"));
	}
	{
		auto editor = Reset(); FileFails = true;
		RequestPeekOptionChange({.exitHiddenChats = false, .endOnFocusLoss = true}, editor, &session, {});
		CHECK(Finish(Gate, 10000).outcome == WaitOutcome::Refused);
		CHECK(FileWrites == 0 && Core::App().local.writes == 0);
	}
	{
		Reset(); auto open = true;
		RequestPeekFocusLossChange(true, &session, [&] { return open; });
		CHECK(Last.outcome == WaitOutcome::Applied && PeekEndsOnFocusLoss());
		RequestPeekFocusLossChange(true, &session, [&] { return open; });
		CHECK(Last.outcome == WaitOutcome::NoOp && Core::App().local.writes == 1);
		RequestPeekFocusLossChange(false, &session, [&] { return open; });
		CHECK(Last.outcome == WaitOutcome::Pending); Gate.cancel();
		CHECK(Gate.tick(10000).outcome == WaitOutcome::NoOp && PeekEndsOnFocusLoss());
		RequestPeekFocusLossChange(false, &session, [&] { return open; }); open = false;
		CHECK(Finish(Gate, 10000).outcome == WaitOutcome::Refused && PeekEndsOnFocusLoss());
		open = true; RequestPeekFocusLossChange(false, &session, [&] { return open; });
		CHECK(Finish(Gate, 10000).outcome == WaitOutcome::Applied && !PeekEndsOnFocusLoss());
	}
}

}

void FocusCases() {
	auto focus = PeekFocusGate();
	auto absent = State();
	auto live = State();
	live.peekActive = true;
	CHECK(!focus.update(true, absent, false, false, 0));
	CHECK(!focus.remaining(0));
	CHECK(!focus.update(true, absent, false, true, 0));
	CHECK(!focus.update(true, live, true, false, 0));
	CHECK(!focus.update(true, live, false, false, 100));
	CHECK(focus.remaining(100) == 2000);
	CHECK(!focus.update(true, live, false, false, 2099));
	CHECK(focus.remaining(2099) == 1);
	CHECK(!focus.update(true, live, true, false, 2099));
	CHECK(!focus.remaining(2100));
	CHECK(!focus.update(true, live, false, false, 5000));
	CHECK(!focus.update(true, live, false, false, 6000));
	CHECK(focus.remaining(6000) == 1000);
	CHECK(focus.update(true, live, false, false, 7000));
	for (const auto now : {0, 500, 1999}) {
		CHECK(!focus.update(true, live, false, false, now));
		CHECK(focus.update(true, live, false, true, now));
		CHECK(!focus.remaining(now));
	}
	auto replacement = PeekFocusGate();
	auto peekA = ParseState(u"peek_active=true\npeek_deadline_unix=1000\n"_q, QString());
	CHECK(peekA.peekActive && peekA.peekDeadlineUnix == 1000);
	CHECK(!replacement.update(true, peekA, false, false, 0));
	CHECK(replacement.remaining(0) == 2000);
	auto peekB = ParseState(u"peek_active=true\npeek_deadline_unix=2000\n"_q, QString());
	CHECK(peekB.peekActive && peekB.peekDeadlineUnix == 2000);
	CHECK(!replacement.update(true, peekB, false, false, 1500));
	CHECK(replacement.remaining(1500) == 2000);
	CHECK(!replacement.update(true, peekB, false, false, 2000));
	CHECK(replacement.remaining(2000) == 1500);
	CHECK(!replacement.update(true, peekB, false, false, 3499));
	CHECK(replacement.update(true, peekB, false, false, 3500));
	CHECK(!replacement.remaining(3500));
	CHECK(!replacement.update(true, peekA, false, false, 4000));
	auto unrelated = peekA;
	unrelated.scheduleTarget = u"unrelated reload"_q;
	CHECK(!replacement.update(true, unrelated, false, false, 5500));
	CHECK(replacement.remaining(5500) == 500);
	CHECK(replacement.update(true, unrelated, false, false, 6000));
	CHECK(!replacement.update(true, peekA, false, false, 7000));
	CHECK(!replacement.update(true, absent, false, false, 8500));
	CHECK(!replacement.update(true, peekA, false, false, 9000));
	CHECK(replacement.remaining(9000) == 2000);
	const auto applicationState = [](Qt::ApplicationState state) {
		QWindowSystemInterface::handleApplicationStateChanged(state, true);
		QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
	};
	CHECK(!kPeekFocusLossDefault);
	CHECK(!focus.update(kPeekFocusLossDefault, live, false, false, 0));
	CHECK(!focus.update(kPeekFocusLossDefault, live, false, false, 10000));
	CHECK(!focus.update(false, live, false, true, 10000));
	CHECK(!focus.remaining(10000));
	auto enabled = false;
	auto state = State();
	state.peekActive = true;
	auto stops = 0;
	auto now = int64_t(10000);
	const auto signal = QObject::connect(qGuiApp, &QGuiApplication::applicationStateChanged,
		[&](Qt::ApplicationState applicationState) {
			if (focus.update(enabled, state, applicationState == Qt::ApplicationActive, false, now)) {
				StopPeek(state);
				++stops;
			}
		});
	applicationState(Qt::ApplicationActive);
	applicationState(Qt::ApplicationInactive);
	now += 10000;
	applicationState(Qt::ApplicationInactive);
	CHECK(state.peekActive && stops == 0);
	enabled = true;
	applicationState(Qt::ApplicationActive);
	CHECK(QGuiApplication::applicationState() == Qt::ApplicationActive);
	applicationState(Qt::ApplicationInactive);
	CHECK(QGuiApplication::applicationState() != Qt::ApplicationActive);
	now += 1999;
	applicationState(Qt::ApplicationActive);
	CHECK(state.peekActive && stops == 0);
	auto host = QWidget();
	auto viewer = QDialog(&host);
	host.show();
	viewer.show();
	viewer.activateWindow();
	QCoreApplication::processEvents();
	applicationState(Qt::ApplicationActive);
	auto deactivateWindow = QEvent(QEvent::WindowDeactivate);
	QApplication::sendEvent(&host, &deactivateWindow);
	now += 5000;
	CHECK(!focus.update(enabled, state, QGuiApplication::applicationState() == Qt::ApplicationActive, false, now));
	CHECK(state.peekActive && stops == 0);
	applicationState(Qt::ApplicationInactive);
	now += 2000;
	applicationState(Qt::ApplicationInactive);
	CHECK(!state.peekActive && stops == 1);
	applicationState(Qt::ApplicationActive);
	CHECK(!state.peekActive && stops == 1);
	QObject::disconnect(signal);

	auto gate = WaitGate();
	auto writes = 0;
	auto validations = 0;
	const auto pending = gate.request({
		.action = WaitAction::StartPeek,
		.delaySeconds = 10,
		.validate = [&] { ++validations; return QString(); },
		.apply = [&](const std::function<bool()> &) { ++writes; return QString(); },
	}, 0);
	CHECK(pending.outcome == WaitOutcome::Pending);
	const auto before = validations;
	// Leaving the window with no lock in the settle window is a switch to
	// another app: presence cancels, quietly and without validating.
	auto presence = WaitPresence();
	CHECK(!presence.update(false, false, 250));
	CHECK(presence.update(false, false, 250 + kWaitAwaySettle));
	gate.cancel();
	const auto cancelled = gate.tick(250);
	CHECK(cancelled.outcome == WaitOutcome::NoOp);
	CHECK(cancelled.error.isEmpty());
	CHECK(validations == before && writes == 0);
	CHECK(!gate.pending());
	CHECK(gate.tick(10000).outcome == WaitOutcome::NoOp);
}

void FocusPreferenceWaitCases() {
	auto gate = WaitGate();
	auto enabled = false;
	auto editorOpen = true;
	auto writes = 0;
	const auto operation = [&](bool wanted) {
		const auto opening = enabled;
		return WaitOperation{
			.action = WaitAction::ChangePeekFocus,
			.delaySeconds = 10,
			.same = wanted == opening,
			.toBypass = !wanted,
			.validate = [&, opening] {
				return enabled == opening && editorOpen ? QString() : QString::fromLatin1("changed");
			},
			.originCurrent = [&] { return editorOpen; },
			.apply = [&, wanted](const std::function<bool()> &current) {
				CHECK(current());
				enabled = wanted;
				++writes;
				return QString();
			},
		};
	};
	CHECK(!WaitRequired(WaitAction::ChangePeekFocus, false, true, false));
	CHECK(WaitRequired(WaitAction::ChangePeekFocus, false, false, true));
	CHECK(gate.request(operation(true), 0).outcome == WaitOutcome::Applied);
	CHECK(enabled && writes == 1);
	CHECK(gate.request(operation(false), 0).outcome == WaitOutcome::Pending);
	CHECK(enabled && writes == 1);
	gate.cancel();
	CHECK(gate.tick(10000).outcome == WaitOutcome::NoOp);
	CHECK(enabled && writes == 1);
	CHECK(gate.request(operation(false), 0).outcome == WaitOutcome::Pending);
	gate.cancel();
	CHECK(gate.tick(0).outcome == WaitOutcome::NoOp);
	CHECK(enabled && writes == 1);
	CHECK(gate.tick(10000).outcome == WaitOutcome::NoOp);
	CHECK(gate.request(operation(false), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.tick(9999).outcome == WaitOutcome::Pending);
	CHECK(enabled && writes == 1);
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Applied);
	CHECK(!enabled && writes == 2);
	CHECK(gate.request(operation(true), 0).outcome == WaitOutcome::Applied);
	CHECK(gate.request(operation(false), 0).outcome == WaitOutcome::Pending);
	editorOpen = false;
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Refused);
	CHECK(enabled && writes == 3);
}

void GateCases() {
	for (const auto action : { WaitAction::ChangePreset, WaitAction::ChangeAccountMode }) {
		CHECK(!WaitRequired(action, true, false, true));
		CHECK(!WaitRequired(action, false, true, false));
		CHECK(WaitRequired(action, false, false, true));
		CHECK(WaitRequired(action, false, false, false));
	}
	for (const auto action : { WaitAction::StartPeek, WaitAction::ExtendPeek,
		WaitAction::ChangePeekOption, WaitAction::ChangePreset,
		WaitAction::ChangeAccountMode, WaitAction::ChangeGlobalAccount, WaitAction::ChangePeekFocus }) {
		CHECK(WaitOriginValid(action, { true, true, true }));
		CHECK(!WaitOriginValid(action, { false, true, true }));
		CHECK(!WaitOriginValid(action, { true, true, false }));
		CHECK(WaitOriginValid(action, { true, false, true }) == WorkModeWait(action));
	}
	CHECK(WaitRequired(WaitAction::ChangeGlobalAccount, false, false, true));
	CHECK(!WaitRequired(WaitAction::ChangeGlobalAccount, false, false, false));
	for (const auto action : { WaitAction::StartPeek, WaitAction::ExtendPeek, WaitAction::ChangePeekOption }) {
		CHECK(WaitRequired(action, false, true, false));
	}
	auto gate = WaitGate();
	auto writes = 0;
	auto valid = true;
	auto held = false;
	auto openingAccount = 10;
	auto displayedAccount = 10;
	auto liveAccount = 10;
	const auto operation = [&] {
		return WaitOperation{
			.action = WaitAction::ChangeAccountMode,
			.delaySeconds = 10,
			.validate = [&, account = openingAccount] {
				return !held && WaitOriginValid(WaitAction::ChangeAccountMode,
					{ valid && liveAccount == account, displayedAccount == account, true })
					? QString() : QString::fromLatin1("held");
			},
			.originCurrent = [&] { return valid; },
			.apply = [&](const std::function<bool()> &current) {
				CHECK(current());
				++writes;
				return QString();
			},
		};
	};
	CHECK(gate.request(operation(), 0).outcome == WaitOutcome::Pending);
	CHECK(gate.remaining(0) == 10);
	CHECK(gate.remaining(1) == 10);
	CHECK(gate.remaining(1000) == 9);
	CHECK(gate.tick(9999).outcome == WaitOutcome::Pending);
	CHECK(writes == 0);
	displayedAccount = 20;
	CHECK(displayedAccount != openingAccount);
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Applied);
	CHECK(writes == 1);
	CHECK(!gate.pending());
	CHECK(gate.tick(20000).outcome == WaitOutcome::NoOp);
	CHECK(writes == 1);
	CHECK(gate.request(operation(), 0).outcome == WaitOutcome::Pending);
	gate.cancel();
	CHECK(gate.tick(10000).outcome == WaitOutcome::NoOp);
	CHECK(writes == 1);
	held = true;
	CHECK(gate.request(operation(), 0).outcome == WaitOutcome::Refused);
	CHECK(!gate.pending());
	held = false;
	CHECK(gate.request(operation(), 0).outcome == WaitOutcome::Pending);
	liveAccount = 30;
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Refused);
	CHECK(writes == 1);
	liveAccount = openingAccount;
	CHECK(gate.request(operation(), 0).outcome == WaitOutcome::Pending);
	valid = false;
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Refused);
	CHECK(!gate.pending());
	valid = true;
	auto instant = operation();
	instant.fromBypass = true;
	CHECK(gate.request(instant, 0).outcome == WaitOutcome::Applied);
	CHECK(writes == 2);
	auto same = operation();
	same.same = true;
	CHECK(gate.request(same, 0).outcome == WaitOutcome::NoOp);
	CHECK(writes == 2);
	same.validate = [&] { return QString::fromLatin1("refused before no-op"); };
	CHECK(gate.request(same, 0).outcome == WaitOutcome::Refused);
	auto zero = operation();
	zero.delaySeconds = 0;
	CHECK(gate.request(zero, 0).outcome == WaitOutcome::Applied);
	CHECK(writes == 3);
	auto finalChecks = 0;
	auto reentrant = operation();
	reentrant.validate = [&] {
		if (++finalChecks == 3) { gate.cancel(); }
		return QString();
	};
	CHECK(gate.request(reentrant, 0).outcome == WaitOutcome::Pending);
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Refused);
	CHECK(writes == 3);
	auto replace = operation();
	auto validations = 0;
	replace.validate = [&] {
		if (++validations == 3) { gate.request(operation(), 20000); }
		return QString();
	};
	CHECK(gate.request(replace, 0).outcome == WaitOutcome::Pending);
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Refused);
	CHECK(gate.pending());
	CHECK(Finish(gate, 30000).outcome == WaitOutcome::Applied);
	CHECK(writes == 4);
	auto mutation = operation();
	mutation.delaySeconds = 0;
	mutation.apply = [&](const std::function<bool()> &current) {
		held = true;
		CHECK(current());
		return QString::fromLatin1("saved but recovery failed");
	};
	const auto result = gate.request(mutation, 0);
	CHECK(result.outcome == WaitOutcome::Refused);
	CHECK(result.error == QString::fromLatin1("saved but recovery failed"));
	CHECK(!gate.pending());
}

void PeekCases() {
	auto state = ParseState(QString(), QString());
	CHECK(StartPeek(state, 100, 300));
	const auto original = SerializeState(state);
	CHECK(SerializeState(ParseState(original, QString())) == original);
	auto gate = WaitGate();
	auto now = int64(100);
	const auto operation = [&](WaitAction action) {
		return WaitOperation{
			.action = action,
			.delaySeconds = 10,
			.validate = [&, original] {
				return SerializeState(state) == original && PeekLive(state, now)
					? QString() : QString::fromLatin1("peek changed");
			},
			.apply = [&, action](const std::function<bool()> &current) {
				CHECK(current());
				const auto applied = action == WaitAction::StartPeek
					? StartPeek(state, now, 300) : ExtendPeek(state, now, 300, kPeekExtendCapSeconds);
				CHECK(applied);
				return QString();
			},
		};
	};
	CHECK(gate.request(operation(WaitAction::StartPeek), 0).outcome == WaitOutcome::Pending);
	CHECK(SerializeState(state) == original);
	gate.cancel();
	CHECK(SerializeState(state) == original);
	CHECK(gate.request(operation(WaitAction::ExtendPeek), 0).outcome == WaitOutcome::Pending);
	CHECK(SerializeState(state) == original);
	gate.cancel();
	CHECK(SerializeState(state) == original);
	CHECK(gate.request(operation(WaitAction::ExtendPeek), 0).outcome == WaitOutcome::Pending);
	now = 110;
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Applied);
	CHECK(state.peekDeadlineUnix == 700);
	state = ParseState(original, QString());
	CHECK(gate.request(operation(WaitAction::StartPeek), 0).outcome == WaitOutcome::Pending);
	now = 120;
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Applied);
	CHECK(state.peekDeadlineUnix == 420);
	state = ParseState(original, QString());
	CHECK(gate.request(operation(WaitAction::ExtendPeek), 0).outcome == WaitOutcome::Pending);
	now = 401;
	CHECK(Finish(gate, 10000).outcome == WaitOutcome::Refused);
	CHECK(SerializeState(state) == original);
	CHECK(!ExtendPeek(state, now, 300, kPeekExtendCapSeconds));
	CHECK(StartPeek(state, 100, kPeekExtendCapSeconds));
	CHECK(!ExtendPeek(state, 100, 300, kPeekExtendCapSeconds));
	CHECK(StartPeek(state, 100, 0));
	CHECK(!ExtendPeek(state, 100, 300, kPeekExtendCapSeconds));
	CHECK(!WaitRequired(WaitAction::EndPeek, false, false, false));
	for (const auto oldDelay : { 0, 10, 20 }) {
		for (const auto newDelay : { 0, 10, 20 }) {
			auto writes = 0;
			auto delay = WaitOperation{
				.action = WaitAction::ChangePeekOption,
				.delaySeconds = std::max(oldDelay, newDelay),
				.validate = [] { return QString(); },
				.apply = [&](const std::function<bool()> &current) {
					CHECK(current());
					++writes;
					return QString();
				},
			};
			gate.request(delay, 0);
			if (std::max(oldDelay, newDelay)) {
				CHECK(writes == 0);
				CHECK(gate.tick(std::max(oldDelay, newDelay) * 1000 - 1).outcome == WaitOutcome::Pending);
				CHECK(Finish(gate, std::max(oldDelay, newDelay) * 1000).outcome == WaitOutcome::Applied);
			}
			CHECK(writes == 1);
		}
	}
}

void DefaultDelayCases() {
	const auto absent = ParseSettings(QString::fromLatin1("version=1\n"), QString());
	CHECK(absent.ok());
	CHECK(!absent.settings.peek.startDelaySeconds);
	CHECK(PeekWaitDelaySeconds(absent.settings) == 10);
	CHECK(PeekWaitDelaySeconds(absent.settings) == kPeekStartDelayMobileDefaultSeconds);
	auto mobile = DeviceIdentity();
	mobile.cls = QString::fromLatin1("mobile");
	CHECK(PeekWaitDelaySeconds(absent.settings) == PeekStartDelaySeconds(absent.settings, mobile));
	for (const auto seconds : { 0, 1, 17 }) {
		auto explicitValue = absent.settings;
		explicitValue.peek.startDelaySeconds = seconds;
		CHECK(PeekWaitDelaySeconds(explicitValue) == seconds);
		CHECK(PeekWaitDelaySeconds(explicitValue) == PeekStartDelaySeconds(explicitValue, mobile));
	}
	for (const auto value : { "-1", "'bad'", "1.5" }) {
		const auto invalid = ParseSettings(QString::fromLatin1("version=1\n[peek]\nstart_delay_seconds=")
			+ QString::fromLatin1(value), QString());
		CHECK(invalid.ok());
		CHECK(PeekWaitDelaySeconds(invalid.settings) == 10);
	}
}

void SourceNoOpCases() {
	auto picker = QDialog();
	auto confirmation = QDialog(&picker);
	const auto weakPicker = QPointer<QDialog>(&picker);
	const auto weakConfirmation = QPointer<QDialog>(&confirmation);
	picker.show();
	confirmation.show();
	auto gate = WaitGate();
	auto writes = 0;
	const auto result = gate.request({
		.action = WaitAction::ChangeGlobalAccount,
		.delaySeconds = 10,
		.same = true,
		.validate = [] { return QString(); },
		.apply = [&](const std::function<bool()>&) {
			++writes;
			return QString();
		},
	}, 0);
	CHECK(result.outcome == WaitOutcome::NoOp);
	CHECK(!gate.pending());
	CHECK(writes == 0);
	CHECK(picker.isVisible() && confirmation.isVisible());
	const auto finished = [=] {
		if (weakConfirmation) { weakConfirmation->close(); }
		if (weakPicker) { weakPicker->close(); }
	};
	for (const auto outcome : { WaitOutcome::Pending, WaitOutcome::Applied, WaitOutcome::Refused }) {
		FinishNoOpWait({ outcome }, finished);
		CHECK(picker.isVisible() && confirmation.isVisible());
	}
	FinishNoOpWait(result, finished);
	CHECK(!picker.isVisible() && !confirmation.isVisible());
	CHECK(writes == 0);
}

void CoverFocusCases() {
	for (const auto childFocused : { false, true }) {
		for (auto target = 0; target != 8; ++target) {
			auto host = QWidget();
			auto other = QWidget();
			auto cover = QPointer<QWidget>(new QWidget(&host));
			auto button = QPushButton(cover);
			auto search = QLineEdit(&host);
			auto editor = QLineEdit(&host);
			auto list = QWidget(&host);
			auto foreign = QLineEdit(&other);
			cover->setFocusPolicy(Qt::StrongFocus);
			list.setFocusPolicy(Qt::StrongFocus);
			QWidget::setTabOrder(cover, &button);
			QWidget::setTabOrder(&button, &search);
			QWidget::setTabOrder(&search, &editor);
			QWidget::setTabOrder(&editor, &list);
			QWidget::setTabOrder(&list, cover);
			host.show();
			host.activateWindow();
			QCoreApplication::processEvents();
			auto previous = QPointer<QWidget>();
			if (target == 0) {
				previous = &editor;
			} else if (target == 1) {
				previous = &list;
			} else if (target == 2) {
				previous = new QLineEdit(&host);
				delete previous.data();
			} else if (target == 3) {
				previous = &editor;
				editor.hide();
			} else if (target == 4) {
				previous = &editor;
				editor.setEnabled(false);
			} else if (target == 5) {
				previous = &foreign;
			} else if (target == 7) {
				previous = &search;
			}
			if (childFocused) {
				button.setFocus();
			} else {
				cover->setFocus();
			}
			CHECK(QApplication::focusWidget() == (childFocused ? &button : cover.data()));
			auto searchFocused = 0;
			const auto connection = QObject::connect(qApp, &QApplication::focusChanged,
				[&](QWidget*, QWidget *now) {
					if (now == &search) {
						++searchFocused;
					}
				});
			CloseWaitCover(cover, previous);
			CHECK(cover && cover->isHidden());
			CHECK(searchFocused == (target == 7 ? 1 : 0));
			CHECK(QApplication::focusWidget() == (target < 2 || target == 7 ? previous.data() : nullptr));
			QObject::disconnect(connection);
			button.setParent(nullptr);
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			CHECK(!cover);
		}
	}
	CloseWaitCover(nullptr, nullptr);
}

void PlatformKeyCases() {
	auto host = QWidget();
	auto cover = QWidget(&host);
	auto child = QPushButton(&cover);
	auto editor = QLineEdit(&host);
	auto filter = WaitKeyFilter();
	auto gate = WaitGate();
	auto aborted = 0;
	auto clicked = 0;
	auto submitted = 0;
	auto shortcuts = 0;
	auto peekActions = 0;
	auto writes = 0;
	auto state = ParseState(QString::fromLatin1("active_preset='focus'\n"), QString());
	CHECK(StartPeek(state, 100, 60));
	const auto originalPeek = SerializeState(state);
	QObject::connect(&child, &QPushButton::clicked, [&] { ++clicked; });
	QObject::connect(&editor, &QLineEdit::returnPressed, [&] { ++submitted; });
	auto action = QAction(&host);
	action.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
	action.setShortcutContext(Qt::ApplicationShortcut);
	host.addAction(&action);
	QObject::connect(&action, &QAction::triggered, [&] { ++shortcuts; });
	auto peek = QAction(&host);
	peek.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
	peek.setShortcutContext(Qt::ApplicationShortcut);
	host.addAction(&peek);
	QObject::connect(&peek, &QAction::triggered, [&] {
		++peekActions;
		StopPeek(state);
	});
	host.show();
	cover.show();
	child.show();
	host.activateWindow();
	child.setFocus();
	QCoreApplication::processEvents();
	CHECK(host.windowHandle());
	const auto arm = [&] {
		CHECK(gate.request({
			.action = WaitAction::StartPeek,
			.delaySeconds = 10,
			.validate = [] { return QString(); },
			.apply = [&](const std::function<bool()>&) {
				++writes;
				CHECK(StartPeek(state, 110, 120));
				return QString();
			},
		}, 0).outcome == WaitOutcome::Pending);
		cover.show();
		child.setFocus();
		filter.arm(&host, &cover, [&] {
			++aborted;
			gate.cancel();
			filter.disarm();
			cover.hide();
			editor.setFocus();
		});
	};
	arm();
	auto override = QKeyEvent(QEvent::ShortcutOverride, Qt::Key_K, Qt::ControlModifier);
	QApplication::sendEvent(host.windowHandle(), &override);
	CHECK(override.isAccepted());
	CHECK(aborted == 0 && gate.pending());
	filter.disarm();
	gate.cancel();
	for (const auto key : { Qt::Key_X, Qt::Key_Return, Qt::Key_K, Qt::Key_E }) {
		editor.clear();
		arm();
		const auto before = aborted;
		const auto modifiers = key == Qt::Key_K || key == Qt::Key_E
			? Qt::ControlModifier : Qt::NoModifier;
		qt_handleKeyEvent(host.windowHandle(), QEvent::KeyPress, key, modifiers,
			key == Qt::Key_X ? QString::fromLatin1("x") : QString(), false, 1);
		CHECK(aborted == before + 1);
		CHECK(cover.isHidden() && !gate.pending());
		CHECK(editor.text().isEmpty());
		CHECK(clicked == 0 && submitted == 0);
		CHECK(shortcuts == 0 && peekActions == 0);
		CHECK(SerializeState(state) == originalPeek);
		CHECK(writes == 0);
		CHECK(gate.tick(10000).outcome == WaitOutcome::NoOp);
		qt_handleKeyEvent(host.windowHandle(), QEvent::KeyPress, Qt::Key_Z,
			Qt::NoModifier, QString::fromLatin1("z"), false, 1);
		CHECK(editor.text() == QString::fromLatin1("z"));
		CHECK(aborted == before + 1);
	}
	const auto expectCancelled = [&] {
		CHECK(!gate.pending());
		CHECK(gate.tick(10000).outcome == WaitOutcome::NoOp);
		CHECK(writes == 0);
		CHECK(SerializeState(state) == originalPeek);
	};
	arm();
	QWindowSystemInterface::handleApplicationStateChanged(Qt::ApplicationInactive, true);
	QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
	expectCancelled();
	QWindowSystemInterface::handleApplicationStateChanged(Qt::ApplicationActive, true);
	QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
	arm();
	auto hostDeactivated = QEvent(QEvent::WindowDeactivate);
	QApplication::sendEvent(host.windowHandle(), &hostDeactivated);
	expectCancelled();
	auto ownDialog = QDialog(&host);
	ownDialog.show();
	QCoreApplication::processEvents();
	arm();
	auto ownDialogActivated = QEvent(QEvent::WindowActivate);
	QApplication::sendEvent(&ownDialog, &ownDialogActivated);
	expectCancelled();
	ownDialog.hide();
	for (const auto kind : {LockKind::App, LockKind::Screen}) {
		arm();
		gate.cancel();
		filter.disarm();
		cover.hide();
		expectCancelled();
		CHECK(kind == LockKind::App || kind == LockKind::Screen);
	}
	qt_handleKeyEvent(host.windowHandle(), QEvent::KeyPress, Qt::Key_K,
		Qt::ControlModifier, QString(), false, 1);
	CHECK(shortcuts == 1);
	qt_handleKeyEvent(host.windowHandle(), QEvent::KeyPress, Qt::Key_E,
		Qt::ControlModifier, QString(), false, 1);
	CHECK(peekActions == 1 && !state.peekActive);
}

void KeyCases() {
	auto host = QWidget();
	auto cover = QWidget(&host);
	auto child = QPushButton(&cover);
	auto editor = QLineEdit(&host);
	auto filter = WaitKeyFilter();
	auto aborted = 0;
	auto clicked = 0;
	auto shortcuts = 0;
	QObject::connect(&child, &QPushButton::clicked, [&] { ++clicked; });
	auto action = QAction(&host);
	action.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
	action.setShortcutContext(Qt::ApplicationShortcut);
	host.addAction(&action);
	QObject::connect(&action, &QAction::triggered, [&] { ++shortcuts; });
	host.show();
	cover.show();
	child.show();
	QCoreApplication::processEvents();
	const auto arm = [&] {
		cover.show();
		child.setFocus();
		filter.arm(&host, &cover, [&] {
			++aborted;
			filter.disarm();
			cover.hide();
		});
	};
	for (const auto key : { Qt::Key_A, Qt::Key_Shift, Qt::Key_Return, Qt::Key_Tab, Qt::Key_Escape, Qt::Key_K }) {
		arm();
		const auto before = aborted;
		auto shortcut = QKeyEvent(QEvent::ShortcutOverride, key, Qt::ControlModifier);
		QApplication::sendEvent(&child, &shortcut);
		CHECK(shortcut.isAccepted());
		CHECK(aborted == before);
		auto press = QKeyEvent(QEvent::KeyPress, key, Qt::ControlModifier);
		QApplication::sendEvent(&child, &press);
		CHECK(aborted == before + 1);
		CHECK(cover.isHidden());
		CHECK(clicked == 0);
		CHECK(shortcuts == 0);
		editor.setFocus();
		auto after = QKeyEvent(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, "x");
		QApplication::sendEvent(&editor, &after);
		CHECK(editor.text().endsWith('x'));
		CHECK(aborted == before + 1);
		editor.clear();
	}
	arm();
	auto release = QKeyEvent(QEvent::KeyRelease, Qt::Key_K, Qt::ControlModifier);
	auto before = aborted;
	QApplication::sendEvent(&child, &release);
	CHECK(aborted == before);
	auto repeat = QKeyEvent(QEvent::KeyPress, Qt::Key_K, Qt::ControlModifier, {}, true);
	QApplication::sendEvent(&child, &repeat);
	CHECK(aborted == before + 1);
	for (const auto type : { QEvent::WindowDeactivate, QEvent::Close, QEvent::Hide }) {
		arm();
		before = aborted;
		auto event = QEvent(type);
		auto close = QCloseEvent();
		QApplication::sendEvent(&host, type == QEvent::Close ? &close : &event);
		CHECK(aborted == before + 1);
	}
	arm();
	before = aborted;
	auto background = QEvent(QEvent::ApplicationDeactivate);
	QApplication::sendEvent(qApp, &background);
	CHECK(aborted == before + 1);
	arm();
	before = aborted;
	filter.disarm();
	const auto afterAbort = [&] {
		CHECK(aborted == before + 1);
	};
	arm();
	before = aborted;
	QWindowSystemInterface::handleApplicationStateChanged(Qt::ApplicationInactive, true);
	QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
	afterAbort();
	QWindowSystemInterface::handleApplicationStateChanged(Qt::ApplicationActive, true);
	QWindowSystemInterface::sendWindowSystemEvents(QEventLoop::AllEvents);
	arm();
	before = aborted;
	auto hostInactive = QEvent(QEvent::WindowDeactivate);
	QApplication::sendEvent(host.windowHandle(), &hostInactive);
	afterAbort();
	auto dialog = QDialog(&host);
	dialog.show();
	QCoreApplication::processEvents();
	arm();
	before = aborted;
	auto dialogActive = QEvent(QEvent::WindowActivate);
	QApplication::sendEvent(&dialog, &dialogActive);
	afterAbort();
	arm();
	before = aborted;
	filter.disarm();
	cover.hide();
	auto press = QKeyEvent(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, "x");
	QApplication::sendEvent(&editor, &press);
	CHECK(editor.text().endsWith('x'));
	CHECK(aborted == before);
}

void PickerCases() {
	using namespace ModalChoice;
	const auto peek = Mode::Peek;
	const auto work = Mode::WorkMode;
	const auto read = [](Mode mode, int key, Qt::KeyboardModifiers mods = {}) {
		return ReadKey(mode, key, mods);
	};
	const auto lengths = std::vector{ 60, 120, 300, 600, 900, 1800, 3600, 0 };
	CHECK(int(PeekDetentsSeconds().size()) + 1 == int(lengths.size()));
	for (auto i = 0; i != int(lengths.size()); ++i) {
		const auto key = read(peek, Qt::Key_1 + i);
		CHECK(key.operation == Operation::Jump);
		CHECK(Select(0, int(lengths.size()), key) == i);
		CHECK(PeekDetentSecondsAt(i) == lengths[i]);
	}
	CHECK(read(peek, Qt::Key_9).operation == Operation::Ignore);
	CHECK(read(work, Qt::Key_9).operation == Operation::Jump);
	CHECK(Select(2, 4, read(work, Qt::Key_9)) == 2);
	CHECK(Select(0, 12, read(work, Qt::Key_9, Qt::KeypadModifier)) == 8);
	CHECK(Select(8, 12, read(work, Qt::Key_J)) == 9);
	CHECK(Select(0, 8, read(peek, Qt::Key_H)) == 0);
	CHECK(Select(7, 8, read(peek, Qt::Key_L)) == 7);
	CHECK(Select(3, 8, read(peek, Qt::Key_H)) == 2);
	CHECK(Select(3, 8, read(peek, Qt::Key_L)) == 4);
	CHECK(Select(3, 8, read(peek, Qt::Key_J)) == 4);
	CHECK(Select(3, 8, read(peek, Qt::Key_K)) == 2);
	CHECK(read(work, Qt::Key_H).operation == Operation::Ignore);
	CHECK(read(peek, Qt::Key_Return).operation == Operation::Apply);
	CHECK(read(work, Qt::Key_Enter, Qt::KeypadModifier).operation == Operation::Apply);
	CHECK(read(peek, Qt::Key_Return, Qt::ShiftModifier).operation == Operation::Ignore);
	CHECK(read(peek, Qt::Key_X).operation == Operation::End);
	CHECK(read(work, Qt::Key_X).operation == Operation::Ignore);
	CHECK(read(peek, Qt::Key_Escape).operation == Operation::Close);
	CHECK(read(work, Qt::Key_Escape).operation == Operation::Close);
	CHECK(read(peek, Qt::Key_BracketLeft, ListFilter::kControl).operation == Operation::Close);
	CHECK(read(peek, Qt::Key_Q).operation == Operation::Close);

	constexpr auto now = 1000;
	auto state = State();
	CHECK(PeekInitial(state, now, 300) == 2);
	CHECK(PeekInitial(state, now, 0) == 7);
	CHECK(StartPeek(state, now, 300));
	CHECK(PeekInitial(state, now + 199, 300) == 1);
	CHECK(PeekInitial(state, now + 210, 300) == 0);
	CHECK(PeekInitial(state, now + 300, 300) == 2);
	CHECK(StartPeek(state, now, 0));
	CHECK(PeekInitial(state, now, 300) == 7);

	auto settings = Settings();
	settings.presets = {
		Preset{ .name = u"study"_q },
		Preset{ .name = u"Study"_q },
		Preset{ .name = u"deep work"_q },
	};
	const auto order = PresetOrder(settings);
	CHECK(order == (std::vector{ NormalPreset(), u"study"_q, u"Study"_q, u"deep work"_q }));
	CHECK(CurrentPreset(order, NormalPreset()) == 0);
	CHECK(CurrentPreset(order, u"study"_q) == 1);
	CHECK(CurrentPreset(order, u"Study"_q) == 2);
	CHECK(CurrentPreset(order, u"deep work"_q) == 3);
	CHECK(CurrentPreset(order, u"missing"_q) == -1);
	CHECK(PresetOrder(Settings()) == std::vector{ NormalPreset() });
}

} // namespace

int main(int argc, char *argv[]) {
	auto app = QApplication(argc, argv);
	AccountResolutionProbe::Test();
	AccountCloseProbe::Test();
	AccountSnapshotProbe::Test();
	AccountFocusProbe::Test();
	AccountGateRefreshProbe::Test();
	FocusCases();
	FocusPreferenceWaitCases();
	FocusPreferenceProbe::Cases();
	GateCases();
	PeekCases();
	PickerCases();
	KeyCases();
	FocusPreferenceProbe::ReadyStepCases();
	FocusPreferenceProbe::PresenceCases();
	FocusPreferenceProbe::CoverLayoutCases();
	FocusPreferenceProbe::ReadyKeyCases();
	FocusPreferenceProbe::ReadyTimeoutOptionCases();
	DefaultDelayCases();
	SourceNoOpCases();
	CoverFocusCases();
	PlatformKeyCases();
	std::printf("wait: %d checks, %d failures\n", Checks, Failures);
	return Failures ? 1 : 0;
}
