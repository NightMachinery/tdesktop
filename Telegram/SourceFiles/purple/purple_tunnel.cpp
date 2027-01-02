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
#include "purple/purple_proxy_file.h"
#include "purple/purple_tunnel_flag.h"

namespace Purple {
namespace {

// Counted in ticks, so that the computer's sleep does not count.
constexpr auto kTick = 5 * crl::time(1000);
constexpr auto kOfflineTicks = 90 / 5;
constexpr auto kProbeTicks = 60 / 5;
constexpr auto kProbeEachTicks = 5 * 60 / 5;
constexpr auto kProbeEachTicksMax = 30 * 60 / 5;

class Tunnel final {
public:
	Tunnel();

	void set(const LowDataProxy &tunnel);
	[[nodiscard]] const MTP::ProxyData &proxy() const {
		return _tunnel.proxy;
	}

private:
	void tick();
	void enter(const QString &reason);
	void leave(const QString &reason);
	void publish();
	void probe();
	void probeNext();
	void probeStop();
	void probeDone(const MTP::ProxyData &proxy);

	LowDataProxy _tunnel;
	base::Timer _timer;
	int _offlineTicks = 0;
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

void Tunnel::set(const LowDataProxy &tunnel) {
	if (_tunnel == tunnel) {
		return;
	}
	_tunnel = tunnel;
	_offlineTicks = 0;
	_probeEach = kProbeEachTicks;
	if (TunnelActive()) {
		leave(u"the settings changed"_q);
	}
	LOG(("Purple Tunnel: low_data proxy %1.").arg(!_tunnel.proxy
		? u"removed or not in use"_q
		: _tunnel.always
		? u"ready, always"_q
		: u"ready, as a fallback"_q));
	if (!_tunnel.proxy) {
		_timer.cancel();
	} else {
		_timer.callEach(kTick);
		crl::on_main([=] { tick(); });
	}
}

void Tunnel::tick() {
	const auto account = CurrentAccount();
	if (!account || !_tunnel.proxy) {
		return;
	} else if (TunnelActive()) {
		publish();
		if (!_tunnel.always) {
			probe();
		}
	} else if (_tunnel.always) {
		enter(u"as proxy.toml asks"_q);
	} else if (account->mtp().dcstate() == MTP::ConnectedState) {
		_offlineTicks = 0;
	} else if (++_offlineTicks > kOfflineTicks) {
		enter(u"no connection for 90 seconds"_q);
	}
}

void Tunnel::enter(const QString &reason) {
	LOG(("Purple Tunnel: on, %1.").arg(reason));
	_offlineTicks = 0;
	_probeIn = _probeEach;
	publish();
}

void Tunnel::leave(const QString &reason) {
	LOG(("Purple Tunnel: off, %1.").arg(reason));
	probeStop();
	details::TunnelInstance = nullptr;
	RestartConnections();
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

void SetTunnel(const LowDataProxy &tunnel) {
	Instance().set(tunnel);
}

const MTP::ProxyData &TunnelProxy() {
	return Instance().proxy();
}

} // namespace Purple
