#include "base/weak_ptr.h"
#include "purple/purple_sync_panel_state.h"
#include "rpl/rpl.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLabel>
#include <iostream>
#include <map>
#include <optional>
#include <vector>

namespace Probe {
namespace SyncPanel = Purple::SyncPanel;
enum class SyncAutoEvent { SessionReady, Foreground, Enable, Disable, Retry };
struct AccountKey { int environment = 0; int user = 0; bool operator==(const AccountKey&) const = default; };
enum class SettingsOpenRole { Own };
struct AccountSettingsOpenTarget { int epoch = 0; bool operator==(const AccountSettingsOpenTarget&) const = default; };
struct Account;
struct Session final : QObject, base::has_weak_ptr {
    Account *owner = nullptr;
    AccountKey key;
    int context = 1;
    bool fileEligible = true;
    rpl::lifetime life;
    explicit Session(Account *a) : owner(a) {}
    ~Session() { life.destroy(); }
    Account &account() { return *owner; }
    rpl::lifetime &lifetime() { return life; }
};
struct Record { bool enabled = false, runStopped = false; int64_t retryAt = 0; };
struct Account {
    std::unique_ptr<Session> session;
    Record record;
    bool logout = false;
    QByteArray token = "binding";
    rpl::event_stream<Session*> changed;
    Account() : session(std::make_unique<Session>(this)) {}
    Session *maybeSession() { return session.get(); }
    bool loggingOut() const { return logout; }
    rpl::producer<Session*> sessionChanges() const { return changed.events(); }
};
struct Files { Session *session = nullptr; };
struct Target { Files files; };
struct DesktopSyncAutoRead { std::optional<Record> record; };
bool Owner = true;
AccountKey SessionAccountKey(Session *session) { return session->key; }
std::optional<int> SettingsStartupOwner() { return Owner ? std::optional<int>(1) : std::nullopt; }
QByteArray AccountSyncBindingToken(Account &a) { return a.token; }
std::optional<AccountSettingsOpenTarget> AccountSettingsOpenTargetFor(Session *s, SettingsOpenRole) {
    return s->fileEligible ? std::optional(AccountSettingsOpenTarget{s->context}) : std::nullopt;
}
bool SameDesktopSyncAutoContext(const AccountSettingsOpenTarget &a, const AccountSettingsOpenTarget &b) { return a == b; }
bool AutomaticSettingsSyncEnabled(Session *s) { return s->account().record.enabled; }
std::optional<Target> AccountSyncInspectionTarget(Session *s) { return s->fileEligible ? std::optional(Target{{s}}) : std::nullopt; }
DesktopSyncAutoRead ReadDesktopSyncAuto(const Files &files, AccountKey) { return { files.session->account().record }; }
struct Gate { bool held = false; bool postingHeld() const { return held; } } WriteGate;
Gate *DesktopSyncWriteGateFor(AccountKey) { return &WriteGate; }
constexpr auto kSyncAutoCheckSeconds = 15 * 60;
crl::time Now = 1;
crl::time ClockNow() { return Now; }
class ClockTimer;
std::vector<ClockTimer*> Timers;
void Deliver(Fn<void()> callback) { QTimer::singleShot(0, QCoreApplication::instance(), std::move(callback)); }
class ClockTimer {
public:
    Fn<void()> callback;
    crl::time due = 0;
    int arms = 0;
    bool active = false;
    ClockTimer() { Timers.push_back(this); }
    ~ClockTimer() { std::erase(Timers, this); }
    void setCallback(Fn<void()> next) { callback = std::move(next); }
    void callOnce(crl::time delay, Qt::TimerType = Qt::CoarseTimer) { active = true; due = Now + delay; ++arms; }
    void cancel() { active = false; }
    bool isActive() const { return active; }
};
void Pump() { QCoreApplication::processEvents(); }
void QueueDue() {
    for (const auto timer : Timers) {
        if (timer->active && timer->due <= Now) { timer->active = false; Deliver(timer->callback); }
    }
}
void Advance(crl::time duration) { Now += duration; QueueDue(); Pump(); }
struct Domain {
    struct Entry { std::unique_ptr<Account> account; };
    std::vector<Entry> entries;
    rpl::event_stream<> accountChanges;
    rpl::event_stream<Session*> activeChanges;
    const auto &accounts() const { return entries; }
    auto accountsChanges() const { return accountChanges.events(); }
    auto activeSessionChanges() const { return activeChanges.events(); }
};
struct Application {
    Domain owned;
    rpl::variable<bool> deactivated = false;
    auto &domain() { return owned; }
    auto appDeactivatedValue() const { return deactivated.value(); }
} App;
namespace Core { Application &App() { return Probe::App; } }
rpl::event_stream<> Changes;
rpl::event_stream<void*> Requests;
rpl::event_stream<Session*> Chat;
auto SyncRequestChanges() { return Requests.events(); }
auto SyncChatStatusChanges() { return Chat.events(); }
bool SyncMagicBound(Session*) { return true; }
bool SyncMagicPaused(Session*) { return false; }
void OnMain(Session *session, Fn<void()> callback) {
    QPointer<Session> guard(session);
    Deliver([guard, callback] { if (guard) callback(); });
}
class AutoSession final : public base::has_weak_ptr {
public:
    explicit AutoSession(not_null<Session*> s) : _session(base::make_weak(s.get())), _account(s->key) {}
    ~AutoSession() { RetireBackstop(); }
    void RetireBackstop();
    void RefreshBackstop();
    bool BackstopCurrent() const;
    void Backstop(uint64_t epoch);
    bool Event(SyncAutoEvent event);
    void MoveToBound() {}
    void ChatChanged() { Event(SyncAutoEvent::SessionReady); }
    decltype(base::make_weak((Session*)nullptr)) _session;
    AccountKey _account;
    ClockTimer _backstop;
    std::optional<AccountSettingsOpenTarget> _backstopOpening;
    QByteArray _backstopToken;
    uint64_t _backstopEpoch = 0;
    crl::time _backstopDue = 0;
    int checks = 0, events = 0;
};
std::map<Session*, std::unique_ptr<AutoSession>> Sessions;
void TriggerAutomaticSettingsSync(SyncAutoEvent event);
#include "sync-auto-service.inc"
bool AutoSession::Event(SyncAutoEvent event) {
    const auto refresh = gsl::finally([=] { if (EventRefreshesBackstop) RefreshBackstop(); });
    ++events;
    const auto session = _session.get();
    if (!session) return false;
    if (event == SyncAutoEvent::Enable) session->account().record.enabled = true;
    if (event == SyncAutoEvent::Disable) session->account().record.enabled = false;
    if (event == SyncAutoEvent::Foreground && session->account().record.enabled) ++checks;
    return true;
}

enum class SyncFirstUseOutcome { Waiting, Asking, Published, Joined, Failed, NotNeeded };
struct SyncFirstUseResult { SyncFirstUseOutcome outcome; QString text; };
std::map<Session*, SyncFirstUseResult> FirstResults;
auto SyncFirstUseResultOf(Session *s) -> std::optional<SyncFirstUseResult> {
    const auto i = FirstResults.find(s);
    return i == FirstResults.end() ? std::nullopt : std::optional(i->second);
}
enum class SyncConfigReviewStatus { AccountUnavailable, NeedsReview, Ready };
struct Review { SyncConfigReviewStatus status = SyncConfigReviewStatus::AccountUnavailable; };
struct Recovery { bool journalPresent = false; };
class StatusLabel : public QLabel {
public:
    using QLabel::QLabel;
    void setState(Purple::SyncPanel::Activity value) { activity = value; }
    Purple::SyncPanel::Activity activity = Purple::SyncPanel::Activity::Ready;
};
class SyncRow : public QWidget {
public:
    void setValue(QString value) { _value = std::move(value); }
    const QString &value() const { return _value; }
private:
    QString _value;
};
struct SetupBoxState {
    decltype(base::make_weak((Session*)nullptr)) selectedSession, firstUseSession;
    std::optional<SyncFirstUseOutcome> firstUseOutcome;
    std::optional<Review> review;
    std::optional<Recovery> recovery;
    StatusLabel *status = nullptr;
    bool running = false, publishing = false;
    uint64_t generation = 0;
    Fn<void()> refreshAuxiliary;
};
bool Busy(const SetupBoxState &state) { return state.running || state.publishing; }
bool SelectedAvailable(const SetupBoxState &state) {
    const auto s = state.selectedSession.get();
    return s && Owner && s->fileEligible && !s->account().logout && s->account().maybeSession() == s;
}
void ClearReview(SetupBoxState &state) { state.review.reset(); ++state.generation; }
void SetStatus(SetupBoxState &state, const QString &text) { state.status->setText(text); }
namespace tr {
inline constexpr auto now = 0;
QString lng_settings_cloud_password_on(int) { return u"On"_q; }
QString lng_settings_cloud_password_off(int) { return u"Off"_q; }
QString lng_purple_auto_owner(int) { return u"choose startup owner"_q; }
QString lng_purple_account_sync_file_held(int) { return u"file held"_q; }
}
struct Box : QObject { rpl::lifetime life; auto &lifetime() { return life; } };
void OnMain(Box *box, Fn<void()> callback) {
    QPointer<Box> guard(box);
    Deliver([guard, callback] { if (guard) callback(); });
}
rpl::event_stream<> SettingsEvents;
auto SettingsChanges() { return SettingsEvents.events(); }
auto AutomaticSettingsSyncChanges() { return Changes.events(); }
#include "sync-setup-status.inc"

} // namespace Probe


namespace FirstUseProbe {
enum class SyncAutoEvent { Enable, Disable, Foreground };
enum class SyncFirstUseChoice { None };
enum class SyncFirstUseOutcome { Failed, Joined, Published };
struct SyncFirstUseResult {};
struct Account;
struct Session : base::has_weak_ptr {
    Account *owner = nullptr;
    Account &account() { return *owner; }
};
struct Account { Session *live = nullptr; bool logout = false; bool loggingOut() { return logout; } Session *maybeSession() { return live; } };
struct Files {};
struct Target { Files files; };
struct AccountRoutingSnapshot { int generation = 0; };
struct DesktopSyncChatInventory { struct { struct { int chat = 1; } peer; } route; };
bool Enabled = true, Bound = true, Owner = true;
int Routing = 1;
std::optional<Target> AccountSyncInspectionTarget(Session*) { return Target{}; }
struct SettingsFile { QString fingerprint = u"unchanged"_q; };
SettingsFile ReadSyncSettingsFile(const Files&) { return {}; }
std::optional<int> SyncMagicBound(Session*) { return Bound ? std::optional<int>(1) : std::nullopt; }
bool AutomaticSettingsSyncEnabled(Session*) { return Enabled; }
int SessionAccountKey(Session*) { return 1; }
std::optional<int> SettingsStartupOwner() { return Owner ? std::optional<int>(1) : std::nullopt; }
std::optional<AccountRoutingSnapshot> CaptureAccountSyncRouting(Session*) { return AccountRoutingSnapshot{Routing}; }
bool AccountSyncRoutingCurrent(Session*, const AccountRoutingSnapshot &r) { return r.generation == Routing; }
struct Lease { decltype(DesktopSyncChatInventory().route) route; Fn<bool()> current = [] { return true; }; };
std::optional<Lease> SyncChatIoForPost(Session*, int) { return Lease{}; }
Fn<void(DesktopSyncChatInventory)> Pending;
Fn<bool()> PendingAdmission;
struct SyncAccountInventory {
    template <typename S, typename R, typename F, typename C>
    SyncAccountInventory(S, R, std::nullptr_t, F callback, C current) { Pending = callback; PendingAdmission = current; }
    void Start() {}
};
struct SyncConfigPublish {};
void OnMain(Fn<void()> callback) { QTimer::singleShot(0, QCoreApplication::instance(), std::move(callback)); }
rpl::event_stream<> Changes;
enum class SyncAccountRecoveryStatus { Setup, Bound };
enum class SyncAutoReason { None, StateChanged };
struct Recovery { bool journalPresent = false; struct { SyncAccountRecoveryStatus status = SyncAccountRecoveryStatus::Setup; } plan; };
Recovery RecoveryView;
std::optional<Recovery> InspectSyncAccountRecovery(Session&) { return RecoveryView; }
void ClearSyncFirstUseMark(const Files&) {}
bool SetDesktopSyncAutoBeforeState(const Files&, int, bool value) { Enabled = value; return true; }
class AutoSession : public base::has_weak_ptr {
public:
    base::weak_ptr<Session> _session;
    int _account = 1;
    bool _inFlight = false, _firstRunning = false, _firstManual = false;
    uint64_t _firstEpoch = 0;
    std::optional<AccountRoutingSnapshot> _firstRouting;
    QString _firstFingerprint;
    std::optional<SyncFirstUseResult> _firstUse;
    std::unique_ptr<SyncAccountInventory> _firstScan;
    std::unique_ptr<SyncConfigPublish> _firstPublish;
    std::vector<Fn<void(SyncFirstUseResult)>> _firstDone;
    int runs = 0, applies = 0;
    SyncAutoReason _failureReason = SyncAutoReason::None;
    void FinishSuccessBoundary();
    explicit AutoSession(Session *s) : _session(base::make_weak(s)) {}
    void FirstUse(std::optional<DesktopSyncChatInventory>, SyncFirstUseChoice, Fn<void(SyncFirstUseResult)>, bool);
    bool FirstUseCurrent(uint64_t) const;
    void CancelAutomaticFirstUse();
    bool NoStateEvent(SyncAutoEvent);
    bool FirstUseDue(const Files&, SyncAutoEvent) { return false; }
    void RetireLegacyArtifacts() {}
    void FirstUseFail(QString) { _firstRunning = false; }
    void FirstUseRun(DesktopSyncChatInventory, SyncFirstUseChoice, bool) { ++runs; }
    void ApplyBoundary();
};
#include "sync-first-use-boundary.inc"
int Run() {
    int checks = 0, failures = 0;
    const auto expect = [&](bool ok, const char *why) { ++checks; if (!ok) { ++failures; std::cerr << why << '\n'; } };
    auto session = Session(); auto account = Account(); session.owner = &account; account.live = &session;
    auto value = AutoSession(&session);
    value.FirstUse(std::nullopt, SyncFirstUseChoice::None, nullptr, false);
    auto old = Pending; auto admission = PendingAdmission;
    auto send = PublishGuard(&value);
    Enabled = false;
    if (DisableCancelsFirstUse) value.CancelAutomaticFirstUse();
    expect(!send(), "Disable revokes the exact production publish admission callback");
    old({}); QCoreApplication::processEvents();
    expect(value.runs == 0, "late automatic scan cannot enter first-use after Disable");
    value.ApplyBoundary();
    expect(value.applies == 0, "automatic local apply boundary rejects disabled first use");
    Enabled = true; value._firstRunning = false;
    const auto beforeManual = value.runs;
    value.FirstUse(std::nullopt, SyncFirstUseChoice::None, nullptr, true);
    old({}); QCoreApplication::processEvents();
    expect(value.runs == beforeManual, "old scan cannot attach to a new manual first-use generation");
    expect(!send(), "old publish callback remains revoked after a new generation starts");
    auto manual = Pending;
    Enabled = false;
    if (DisableCancelsFirstUse) value.CancelAutomaticFirstUse();
    expect(value._firstRunning, "Disable does not cancel an explicit manual first use");
    manual({}); QCoreApplication::processEvents();
    expect(value.runs == beforeManual + 1, "manual first-use callback retains its own authority while automatic is off");
    value._firstRunning = false; Enabled = true;
    value.FirstUse(std::nullopt, SyncFirstUseChoice::None, nullptr, false);
    auto replacing = Pending; ++Routing;
    replacing({}); QCoreApplication::processEvents();
    expect(value.runs == beforeManual + 1 && !value._firstRunning, "routing replacement retires stale automatic first-use completion");
    value._firstRunning = false; Enabled = true;
    value.FirstUse(std::nullopt, SyncFirstUseChoice::None, nullptr, false);
    value.FirstUse(std::nullopt, SyncFirstUseChoice::None, nullptr, true);
    Enabled = false; value.CancelAutomaticFirstUse();
    expect(value._firstRunning && value._firstManual, "explicit manual ownership survives disabling the automatic option");
    value._firstRunning = false; Enabled = true; Bound = false;
    const auto off = value.NoStateEvent(SyncAutoEvent::Disable);
    expect(off && !Enabled, "no-state Disable persists off before chat lookup resolves");
    Bound = true; Enabled = true;
    value._failureReason = SyncAutoReason::StateChanged;
    RecoveryView.plan.status = SyncAccountRecoveryStatus::Bound;
    value.FinishSuccessBoundary();
    expect(value._failureReason == SyncAutoReason::None, "successful physical join clears superseded executor error after fresh bound recovery");
    value._failureReason = SyncAutoReason::StateChanged; RecoveryView.journalPresent = true;
    value.FinishSuccessBoundary();
    expect(value._failureReason == SyncAutoReason::StateChanged, "successful callback cannot hide a current recovery journal error");
    RecoveryView = {};
    std::cout << (checks - failures) << '/' << checks << " production first-use boundary checks passed\n";
    return failures;
}
} // namespace FirstUseProbe

#include <cstdint>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <iostream>
namespace PickupProbe {
using QString = std::u16string;
QString operator""_q(const char16_t *value, size_t size) { return QString(value, size); }
struct Field { QString key; QString value; };
struct Entry { QString action; QString reason; int count = 0; bool overflow = false; };
std::vector<Entry> Entries;
Field SyncDiagCode(QString key, QString value) { return {key, value}; }
Field SyncDiagReason(QString value) { return {u"reason", value}; }
Field SyncDiagCount(QString key, int64_t value) {
    return {key, QString(1, char16_t(value))};
}
Field SyncDiagFlag(QString key, bool value) { return {key, value ? u"1" : u"0"}; }
void SyncDiag(const QString &area, const QString &event, const std::vector<Field> &fields) {
    if (area != u"sync_chat" || event != u"pickup" || fields.size() != 4) {
        throw std::runtime_error("unexpected diagnostic shape");
    }
    if (fields[0].key != u"action" || fields[1].key != u"reason"
        || fields[2].key != u"count" || fields[3].key != u"overflow") {
        throw std::runtime_error("unexpected diagnostic fields");
    }
    Entries.push_back({fields[0].value, fields[1].value,
        int(fields[2].value.at(0)), fields[3].value == u"1"});
}
struct Session {};
struct Weak { Session *value = nullptr; Session *get() const { return value; } };
struct Timer { int calls = 0; int lastDelay = 0; void callOnce(int delay) { ++calls; lastDelay = delay; } };
enum class SyncAutoAction { NoOp, Post, EditInPlace };
enum class SyncAutoEvent { ChatUpdated };
struct Plan { SyncAutoAction action = SyncAutoAction::NoOp; };
struct Local { int marker = 0; const int *state() const { return &marker; } };
struct Store { Local value; Local &local() { return value; } };
std::optional<int> Bound = 7;
bool Enabled = true;
bool Paused = false;
bool Needed = true;
int FilterCalls = 0;
std::vector<int32_t> FilterIds;
const int *FilterState = nullptr;
std::optional<int> SyncMagicBound(Session *session) { return session ? Bound : std::nullopt; }
bool AutomaticSettingsSyncEnabled(Session*) { return Enabled; }
bool SyncMagicPaused(Session*) { return Paused; }
bool SyncAutoPickupNeeded(int bound, int selected, const std::vector<int32_t> &ids, const int *state) {
    if (bound != selected) { throw std::runtime_error("wrong route"); }
    ++FilterCalls; FilterIds = ids; FilterState = state;
    return Needed;
}
struct AutoSession {
    Weak _session;
    std::optional<int> _pickupChat = 7;
    std::set<int32_t> _pickupIds = {11, 12};
    bool _pickupOverflow = false;
    bool _firstRunning = false;
    bool _inFlight = false;
    bool open = true;
    int opens = 0;
    int events = 0;
    Plan _plan;
    Timer _pickup;
    Store storage;
    Store *_store = &storage;
    bool Open() { ++opens; return open; }
    void Event(SyncAutoEvent) { ++events; }
    void Pickup();
};
#include "sync-pickup.inc"

int Run() {
    auto checks = 0, failures = 0;
    const auto expect = [&](bool ok, const char *why) {
        ++checks;
        if (!ok) { ++failures; std::cerr << why << '\n'; }
    };
    for (auto mode = 0; mode != 14; ++mode) {
        Session session;
        AutoSession value;
        value._session.value = &session;
        Bound = 7; Enabled = true; Paused = false; Needed = true;
        Entries.clear(); FilterIds.clear(); FilterState = nullptr; FilterCalls = 0;
        if (mode == 0) { value._session.value = nullptr; }
        if (mode == 1) { Bound.reset(); }
        if (mode == 2) { Bound = 8; }
        if (mode == 3) { Enabled = false; }
        if (mode == 4) { Paused = true; }
        if (mode == 5) { value._firstRunning = true; }
        if (mode == 6) { value._inFlight = true; value._plan.action = SyncAutoAction::Post; }
        if (mode == 7) { value._inFlight = true; value._plan.action = SyncAutoAction::EditInPlace; }
        if (mode == 8) { Needed = false; }
        if (mode == 9) { value._pickupOverflow = true; Needed = false; }
        if (mode == 10) { value.open = false; }
        if (mode == 11) { value._inFlight = true; }
        if (mode == 12) { value._pickupIds.clear(); Needed = false; }
        if (mode == 13) {
            value._pickupIds.clear();
            for (auto id = 1; id <= 128; ++id) { value._pickupIds.insert(id); }
            value._pickupOverflow = true;
        }
        const auto beforeIds = value._pickupIds;
        const auto beforeOverflow = value._pickupOverflow;
        value.Pickup();
        const auto refused = mode < 5;
        const auto deferred = mode >= 5 && mode <= 7;
        const auto suppressed = mode == 8 || mode == 12;
        expect(value.events == (!refused && !deferred && !suppressed), "original check admission unchanged");
        expect(value.opens == (!refused && !deferred), "original store access unchanged");
        expect(value._pickup.calls == deferred && (!deferred || value._pickup.lastDelay == 500), "existing deferral interval unchanged");
        expect(value._pickupIds == (deferred ? beforeIds : std::set<int32_t>{}), "pending IDs preserved only while deferred");
        expect(value._pickupOverflow == (deferred && beforeOverflow), "overflow retained only while deferred");
        expect(FilterCalls == (!refused && !deferred && !beforeOverflow), "own-record filter bypassed only by overflow");
        if (FilterCalls) {
            expect(FilterIds == std::vector<int32_t>(beforeIds.begin(), beforeIds.end()), "filter receives exact ID set");
            expect((FilterState != nullptr) == value.open, "filter receives the original store-state availability");
        }
        expect(Entries.size() == 1, "pickup emits one bounded diagnostic per decision");
        if (Entries.size() == 1) {
            const auto &entry = Entries.front();
            expect(entry.action == (refused || suppressed ? u"rejected" : deferred ? u"wait" : u"requested"), "fixed decision action");
            expect(entry.reason == (refused ? u"ineligible" : deferred ? u"busy" : suppressed ? u"own_records" : beforeOverflow ? u"overflow" : u"remote_update"), "fixed decision reason");
            expect(entry.count == int(beforeIds.size()) && entry.count <= 128, "only bounded pending count is recorded");
            expect(entry.overflow == beforeOverflow, "overflow fact captured before queue consumption");
        }
    }
    std::cout << (checks - failures) << '/' << checks << " source-bound pickup diagnostic and behavior checks passed\n";
    return failures;
}
}

int main(int argc, char **argv) {
    auto app = QApplication(argc, argv);
    using namespace Probe;
    auto checks = 0, failures = 0;
    const auto expect = [&](bool ok, const char *why) { ++checks; if (!ok) { ++failures; std::cerr << why << '\n'; } };
    StartAutomaticSettingsSync();
    auto &domain = Probe::App.owned;
    for (auto i = 0; i != 3; ++i) {
        auto account = std::make_unique<Account>();
        account->session->key.user = i + 1;
        account->record.enabled = i != 2;
        domain.entries.push_back({std::move(account)});
    }
    const auto root = domain.entries[0].account->session.get();
    const auto secondary = domain.entries[1].account->session.get();
    const auto off = domain.entries[2].account->session.get();
    domain.activeChanges.fire_copy(root); Pump();
    auto &one = For(root);
    auto &two = For(secondary);
    expect(one._backstop.isActive(), "stored root account arms the registered idle callback without state");
    expect(two._backstop.isActive(), "stored secondary account arms the registered idle callback");
    expect(!For(off)._backstop.isActive(), "off account owns no armed backstop");
    const auto missingBackstop = !one._backstop.isActive() || !two._backstop.isActive();
    {
        auto box = std::make_unique<Box>();
        auto primary = StatusLabel(u"account unavailable"_q);
        auto automatic = SyncRow();
        auto chatUpdates = 0;
        auto historyUpdates = 0;
        auto value = SetupBoxState();
        value.selectedSession = base::make_weak(root);
        value.status = &primary;
        value.review = Review{};
        RegisterStatus(box.get(), &value, &automatic, [&] { ++chatUpdates; }, [&] { ++historyUpdates; });
        FirstResults[root] = { SyncFirstUseOutcome::Joined, u"joined successfully"_q };
        Changes.fire({});
        expect(primary.text() == u"account unavailable"_q,
            "service notification defers status refresh until its operation settles");
        Pump();
        expect(primary.text() == u"joined successfully"_q && !value.review,
            "successful first-use join refreshes the already-open dialog's unavailable status");
        root->account().record.enabled = false;
        const auto beforeSettings = chatUpdates;
        SettingsEvents.fire({}); Pump();
        expect(automatic.value() == u"Off"_q && chatUpdates > beforeSettings && historyUpdates == chatUpdates,
            "settings-file notification refreshes the open dialog without a service event");
        root->account().record.enabled = true;
        const auto beforeChat = chatUpdates;
        Chat.fire_copy(root); Pump();
        expect(automatic.value() == u"On"_q && chatUpdates > beforeChat && historyUpdates == chatUpdates,
            "sync-chat notification refreshes the open dialog without a service event");
        value.review = Review{ SyncConfigReviewStatus::NeedsReview };
        primary.setText(u"real recovery error"_q);
        FirstResults.erase(root); Changes.fire({}); Pump();
        FirstResults[root] = { SyncFirstUseOutcome::Joined, u"joined again"_q }; Changes.fire({}); Pump();
        expect(primary.text() == u"real recovery error"_q, "join notification preserves a real recovery error");
        value.review = Review{}; value.recovery = Recovery{true};
        FirstResults.erase(root); Changes.fire({}); Pump();
        FirstResults[root] = { SyncFirstUseOutcome::Joined, u"joined again"_q }; Changes.fire({}); Pump();
        expect(primary.text() == u"real recovery error"_q, "unfinished recovery journal is never hidden");
        value.recovery.reset(); value.publishing = true;
        FirstResults.erase(root); Changes.fire({}); Pump();
        FirstResults[root] = { SyncFirstUseOutcome::Joined, u"busy result"_q }; Changes.fire({}); Pump();
        expect(primary.text() == u"real recovery error"_q, "busy manual flow retains its own completion authority");
        value.publishing = false; Changes.fire({}); Pump();
        expect(primary.text() == u"real recovery error"_q, "busy result is not replayed after manual flow settles");
        Changes.fire({});
        value.selectedSession = base::make_weak(off);
        Pump();
        expect(primary.text() == u"real recovery error"_q, "another account's completion cannot replace selected status");
        value.selectedSession = base::make_weak(root);
        Owner = false; RefreshUnavailable(value);
        expect(primary.text() == u"choose startup owner"_q
            && primary.activity == Purple::SyncPanel::Activity::Paused, "startup owner problem is named instead of an account-file error");
        Owner = true;
        value.review.reset(); value.publishing = true; Changes.fire({}); Pump();
        expect(!automatic.isEnabled(), "busy first-use disables automatic control");
        value.refreshAuxiliary = [&] { RegisterStatusRefresh(&value, &automatic); };
        value.publishing = false; RefreshAuxiliary(value);
        expect(automatic.isEnabled(), "busy completion refreshes automatic control without another service event");
        value.selectedSession = {}; RefreshAuxiliary(value);
        expect(!automatic.isEnabled() && automatic.value() == u"Off"_q,
            "account loss refreshes automatic control and status without a service event");
        value.selectedSession = base::make_weak(root);
        FirstResults[root] = { SyncFirstUseOutcome::Published, u"late publish"_q };
        Changes.fire({});
        const auto countBeforeClose = chatUpdates;
        box.reset();
        primary.setText(u"closed"_q); Pump();
        expect(primary.text() == u"closed"_q, "disposed dialog revokes an already-queued completion refresh");
        FirstResults.erase(root); Changes.fire({}); SettingsEvents.fire({}); Chat.fire_copy(root); Pump();
        expect(primary.text() == u"closed"_q && chatUpdates == countBeforeClose
            && historyUpdates == countBeforeClose, "disposed dialog unsubscribes from all completion notifications");
        FirstResults.clear();
    }
    if (missingBackstop) { Sessions.clear(); domain.entries.clear(); return 1; }
    const auto interval = crl::time(kSyncAutoCheckSeconds) * 1000;
    const auto arms = one._backstop.arms;
    StartAutomaticSettingsSync();
    domain.activeChanges.fire_copy(root); domain.accountChanges.fire({}); Pump();
    expect(one._backstop.arms == arms, "duplicate startup/subscriptions do not multiply or postpone timers");
    Deliver(one._backstop.callback); Pump();
    expect(one.checks == 0 && one._backstopDue == Now + interval,
        "early queued callback cannot trigger faster polling");
    Advance(interval - 1);
    expect(one.checks == 0 && two.checks == 0, "idle backstop never polls faster than fifteen minutes");
    Advance(1);
    expect(one.checks == 1 && two.checks == 1, "registered native queued callbacks check both opted-in sessions");
    Advance(interval * 10);
    expect(one.checks == 2 && two.checks == 2, "suspension coalesces overdue callbacks without replay storms");
    const auto stale = one._backstop.callback;
    SetAutomaticSettingsSync(root, false);
    expect(!one._backstop.isActive(), "disable retires the account timer");
    const auto before = one.checks;
    Deliver(stale); Pump();
    expect(one.checks == before, "late disabled callback cannot execute");
    SetAutomaticSettingsSync(root, true);
    Deliver(stale); Pump();
    expect(one.checks == before && one._backstop.isActive(), "old epoch cannot act after re-enable");
    auto prior = one.checks;
    root->context++;
    Advance(interval);
    expect(one.checks == prior && one._backstop.isActive(), "owner/file replacement retires old authority and schedules a fresh delayed generation");
    one.Event(SyncAutoEvent::SessionReady);
    expect(one._backstop.isActive(), "fresh lifecycle event admits the replacement context");
    root->account().token = "replacement";
    Advance(interval);
    expect(one.checks == prior && one._backstop.isActive(), "binding replacement rejects stale effects and retains an eligible fresh backstop");
    one.Event(SyncAutoEvent::SessionReady);
    root->key.environment++;
    Advance(interval);
    expect(one.checks == prior && !one._backstop.isActive(), "environment/login identity change fails closed");
    root->key.environment--;
    one.Event(SyncAutoEvent::SessionReady);
    root->account().record.retryAt = 42;
    Advance(interval);
    expect(one.checks == prior && one._backstop.isActive(), "backstop defers to existing retry budget and rearms");
    root->account().record.retryAt = 0;
    root->account().record.runStopped = true;
    Advance(interval);
    expect(one.checks == prior && root->account().record.runStopped, "idle backstop never renews a stopped run budget");
    root->account().record.runStopped = false;
    WriteGate.held = true; Advance(interval); WriteGate.held = false;
    expect(one.checks == prior && one._backstop.isActive(), "write fence defers effects without losing the backstop");
    Advance(interval);
    expect(one.checks == prior + 1, "eligible idle work resumes through the existing foreground event");
    prior = one.checks;
    Now += interval; QueueDue();
    Probe::App.deactivated = true; Probe::App.deactivated = false;
    Pump();
    expect(one.checks == prior + 1, "foreground replaces overdue queued timers without duplicate work");
    const auto dying = two._backstop.callback;
    const auto key = secondary;
    domain.entries[1].account->session.reset();
    expect(!Sessions.contains(key), "session disposal retires its registered service and timer");
    Deliver(dying); Pump();
    expect(!Sessions.contains(key), "late disposed callback cannot resurrect an account");
    Owner = false;
    Advance(interval);
    expect(!one._backstop.isActive(), "unanswered/replaced startup owner retires timer authority");
    Owner = true;
    one.Event(SyncAutoEvent::SessionReady);
    root->account().logout = true;
    Advance(interval);
    expect(!one._backstop.isActive(), "logout prevents timer effects and retires scheduling");
    std::cout << (checks - failures) << '/' << checks << " actual registered sync backstop checks passed\n";
    Sessions.clear(); domain.entries.clear();
    failures += FirstUseProbe::Run();
    failures += PickupProbe::Run();
    return failures ? 1 : 0;
}
