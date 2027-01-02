/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_tunnel.h"

#include "base/timer.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/proxy_check.h"
#include "purple/purple_tunnel_flag.h"

#include <QtCore/QDateTime>

namespace Purple {
namespace {

constexpr auto kUseSeconds = 30 * 60; // By the clock, also during sleep.

// The rest is counted in ticks, so that sleep does not count.
constexpr auto kTick = 5 * crl::time(1000);
constexpr auto kOfflineTicks = 60 / 5;
constexpr auto kSteadyTicks = 10 * 60 / 5;
constexpr auto kProbeTicks = 60 / 5;
constexpr auto kProbeEachTicks = 60 / 5;
constexpr auto kProbeEachTicksMax = 16 * 60 / 5;

class Tunnel final {
public:
	Tunnel();

	void set(const MTP::ProxyData &proxy);
	[[nodiscard]] const MTP::ProxyData &proxy() const {
		return _proxy;
	}
	[[nodiscard]] rpl::producer<TunnelStatus> status() const {
		return _status.value();
	}
	void enter();
	void leave(const QString &reason, TunnelUse now = TunnelUse::None);

private:
	void tick();
	void publish();
	void probe();
	void probeNext();
	void probeStop();
	void probeDone(const MTP::ProxyData &proxy);

	MTP::ProxyData _proxy;
	rpl::variable<TunnelStatus> _status;
	base::Timer _timer;
	qint64 _until = 0;
	int _offlineTicks = 0;
	int _onlineTicks = 0;
	int _probeEach = kProbeEachTicks;
	int _probeIn = 0;
	int _probeLeft = 0;
	std::vector<MTP::ProxyData> _candidates;
	MTP::ProxyCheckConnection _v4;
	MTP::ProxyCheckConnection _v6;

};

[[nodiscard]] Main::Account *CurrentAccount() {
	auto &domain = Core::App().domain();
	return domain.started() ? &domain.active() : nullptr;
}

void RestartConnections() {
	for (const auto &entry : Core::App().domain().accounts()) {
		entry.account->mtp().restart();
	}
}

// What the app would use without the tunnel: the chosen proxy, then the others
// if the app may switch, or no proxy.
[[nodiscard]] std::vector<MTP::ProxyData> Candidates() {
	const auto &proxy = Core::App().settings().proxy();
	if (!proxy.isEnabled() || !proxy.selected()) {
		return { MTP::ProxyData() };
	}
	auto result = std::vector<MTP::ProxyData>{ proxy.selected() };
	if (proxy.proxyRotationEnabled()) {
		for (const auto &other : proxy.list()) {
			if (other != proxy.selected()) {
				result.push_back(other);
			}
		}
	}
	return result;
}

Tunnel::Tunnel() : _timer([=] { tick(); }) {
}

void Tunnel::set(const MTP::ProxyData &proxy) {
	if (_proxy == proxy) {
		return;
	}
	if (TunnelActive()) {
		leave(u"proxy.toml changed"_q);
	}
	_proxy = proxy;
	_offlineTicks = _onlineTicks = 0;
	_probeEach = kProbeEachTicks;
	LOG(("Purple Tunnel: %1.").arg(_proxy
		? u"ready, to offer"_q
		: u"removed"_q));
	if (_proxy) {
		_timer.callEach(kTick);
	} else {
		_timer.cancel();
		_status = TunnelStatus();
	}
}

void Tunnel::tick() {
	const auto account = CurrentAccount();
	if (!account) {
		return;
	} else if (TunnelActive()) {
		const auto left = _until - QDateTime::currentSecsSinceEpoch();
		if (left <= 0 || left > kUseSeconds) { // The clock may be set back.
			leave(u"the time is over"_q, TunnelUse::Offered);
			return;
		}
		_status = TunnelStatus{ TunnelUse::On, int((left + 59) / 60) };
		publish();
		probe();
	} else if (account->mtp().dcstate() == MTP::ConnectedState) {
		_offlineTicks = 0;
		if (++_onlineTicks == kSteadyTicks) {
			_probeEach = kProbeEachTicks;
		}
		_status = TunnelStatus();
	} else {
		_onlineTicks = 0;
		if (++_offlineTicks == kOfflineTicks) {
			LOG(("Purple Tunnel: offered, no connection for a minute."));
			_status = TunnelStatus{ TunnelUse::Offered };
		}
	}
}

void Tunnel::enter() {
	if (!_proxy || TunnelActive() || !CurrentAccount()) {
		return;
	}
	LOG(("Purple Tunnel: on for half an hour."));
	_until = QDateTime::currentSecsSinceEpoch() + kUseSeconds;
	_probeIn = _probeEach;

	// Low data mode follows the status: before anything connects.
	_status = TunnelStatus{ TunnelUse::On, kUseSeconds / 60 };
	publish();
}

void Tunnel::leave(const QString &reason, TunnelUse now) {
	if (!TunnelActive()) {
		return;
	}
	LOG(("Purple Tunnel: off, %1.").arg(reason));
	probeStop();
	_offlineTicks = _onlineTicks = 0;
	details::TunnelInstance = nullptr;
	RestartConnections();
	_status = TunnelStatus{ now };
}

void Tunnel::publish() {
	auto &mtp = CurrentAccount()->mtp();
	const auto dcId = int(mtp.mainDcId());
	if (TunnelServes(&mtp, dcId)) {
		return;
	}
	details::TunnelDcId = dcId;
	details::TunnelInstance = &mtp;
	RestartConnections();
}

void Tunnel::probe() {
	if (_probeLeft > 0) {
		if (!--_probeLeft) {
			probeNext();
		}
	} else if (--_probeIn <= 0) {
		_candidates = Candidates();
		probeNext();
	}
}

void Tunnel::probeNext() {
	MTP::ResetProxyCheckers(_v4, _v6);
	if (_candidates.empty()) {
		_probeLeft = 0;
		_probeIn = _probeEach;
		return;
	}
	const auto proxy = _candidates.front();
	_candidates.erase(begin(_candidates));
	_probeLeft = kProbeTicks;
	MTP::StartProxyCheck(
		&CurrentAccount()->mtp(),
		proxy,
		false,
		_v4,
		_v6,
		[=](MTP::details::AbstractConnection *raw, int) {
			if (_v4.get() == raw || _v6.get() == raw) {
				probeDone(proxy);
			}
		},
		[=](MTP::details::AbstractConnection *raw) {
			MTP::DropProxyChecker(_v4, _v6, raw);
			if (!MTP::HasProxyCheckers(_v4, _v6)) {
				_probeLeft = 1; // The next tick goes on.
			}
		});
}

void Tunnel::probeStop() {
	MTP::ResetProxyCheckers(_v4, _v6);
	_candidates.clear();
	_probeLeft = 0;
}

void Tunnel::probeDone(const MTP::ProxyData &proxy) {
	// A link that answers once may still be unusable: return more rarely.
	_probeEach = std::min(_probeEach * 2, kProbeEachTicksMax);
	auto &app = Core::App();
	if (proxy && proxy != app.settings().proxy().selected()) {
		app.setCurrentProxy(proxy, MTP::ProxyData::Settings::Enabled);
		app.saveSettingsDelayed();
	}
	leave(u"the usual connection answers again"_q);
}

[[nodiscard]] Tunnel &Instance() {
	static const auto result = new Tunnel(); // As LowData, never destroyed.
	return *result;
}

} // namespace

void SetTunnel(const MTP::ProxyData &proxy) {
	Instance().set(proxy);
}

const MTP::ProxyData &TunnelProxy() {
	return Instance().proxy();
}

rpl::producer<TunnelStatus> TunnelStatusValue() {
	return Instance().status();
}

void UseTunnel() {
	Instance().enter();
}

void LeaveTunnel() {
	Instance().leave(u"stopped by hand"_q);
}

} // namespace Purple
