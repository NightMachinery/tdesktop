/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_call_lock.h"

#include "calls/calls_call.h"
#include "calls/calls_instance.h"
#include "calls/group/calls_group_call.h"
#include "core/application.h"

namespace Purple {
namespace {

CallAutoLockActivity Activity;

} // namespace

void StartCallAutoLockActivity(rpl::lifetime &lifetime) {
	auto &calls = Core::App().calls();
	auto privateCall = calls.currentCallValue() | rpl::map([](
			Calls::Call *call) -> rpl::producer<bool> {
		if (!call) {
			return rpl::single(false);
		}
		return call->stateValue() | rpl::map(PrivateCallCountsForAutoLock<Calls::Call::State>);
	}) | rpl::flatten_latest();
	auto groupCall = calls.currentGroupCallValue() | rpl::map([](
			Calls::GroupCall *call) -> rpl::producer<bool> {
		if (!call) {
			return rpl::single(false);
		}
		return call->stateValue() | rpl::map(GroupCallCountsForAutoLock<Calls::GroupCall::State>);
	}) | rpl::flatten_latest();
	rpl::combine(
		std::move(privateCall),
		std::move(groupCall)
	) | rpl::on_next([](bool privateCall, bool groupCall) {
		if (Activity.update(privateCall, groupCall, crl::now())
			&& !Core::Quitting()) {
			Core::App().checkAutoLock();
		}
	}, lifetime);
}

const CallAutoLockActivity &AutoLockCallActivity() {
	return Activity;
}

} // namespace Purple
