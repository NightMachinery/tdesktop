#include "purple/purple_archive_v2_writer.h"

#include "purple/purple_archive_v2_media.h"

#include <QtCore/QDateTime>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace Purple::ArchiveV2 {
namespace {

constexpr auto kEvents = size_t(2048);
constexpr auto kBytes = int64(16 * 1024 * 1024);

int64 Weight(const CapturedEvent &event) {
	auto bytes = int64(sizeof(CapturedEvent)) + event.storeId.size() + event.eventId.size()
		+ event.body.size() + event.preimage.size();
	for (const auto &entry : event.attachments) {
		bytes += sizeof(Attachment) + entry.source.size() + entry.description.size();
		if (bytes > kBytes) break;
	}
	return bytes;
}

}

struct Writer::State {
	struct Query {
		QByteArray generation;
		ReadOrCleanup operation;
	};
	using Job = std::variant<CapturedEvent, ResetReview, Query>;
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<Job> jobs;
	std::deque<std::shared_ptr<BlobInput>> blobs;
	std::shared_ptr<BlobInput> writing;
	int64 bytes = 0;
	uint64_t dropped = 0;
	uint64_t deferred = 0;
	bool stopped = false;
	bool finished = false;
	std::optional<std::chrono::steady_clock::time_point> quitDeadline;
	std::optional<QByteArray> logout;
	std::shared_ptr<Lease> lease;
	Report report;
};

Writer::Writer(StoreOptions options, Report report) : _state(std::make_shared<State>()) {
	if (!options.lease) options.lease = std::make_shared<Lease>();
	_state->lease = options.lease;
	_state->report = std::move(report);
	std::thread([state = _state, options = std::move(options)]() mutable {
		run(std::move(state), std::move(options));
	}).detach();
}

Writer::~Writer() {
	stop(std::nullopt);
}

StoreEffect Writer::post(CapturedEvent event) {
	const auto size = Weight(event);
	const auto lock = std::lock_guard(_state->mutex);
	if (_state->stopped || _state->quitDeadline || !_state->lease->live.load()) return { u"scope_retired"_q };
	if (!_state->jobs.empty() && event.event == Observation::Baseline && !event.fillsMissing) {
		const auto last = std::get_if<CapturedEvent>(&_state->jobs.back());
		if (last && last->event == Observation::Baseline && !last->fillsMissing
			&& last->storeId == event.storeId && last->identity == event.identity && last->eventId == event.eventId) {
			last->replayable = last->replayable && event.replayable;
			return {};
		}
	}
	if (_state->jobs.size() >= kEvents || size > kBytes - _state->bytes) {
		if (event.replayable) {
			++_state->deferred;
			_state->changed.notify_one();
			return { u"baseline_deferred"_q };
		}
		const auto replayable = [](const State::Job &job) {
			const auto queued = std::get_if<CapturedEvent>(&job);
			return queued && queued->replayable;
		};
		auto available = kBytes - _state->bytes;
		auto count = uint64_t(0);
		auto &jobs = _state->jobs;
		const auto last = std::ranges::find_if(jobs, [&](const State::Job &job) {
			if (!replayable(job)) return false;
			available += Weight(std::get<CapturedEvent>(job));
			++count;
			return size <= available;
		});
		if (last == jobs.end()) {
			++_state->dropped;
			_state->changed.notify_one();
			return { u"text_queue_full"_q };
		}
		const auto end = std::next(last);
		jobs.erase(std::remove_if(jobs.begin(), end, replayable), end);
		_state->bytes = kBytes - available;
		_state->deferred += count;
	}
	_state->bytes += size;
	_state->jobs.emplace_back(std::move(event));
	_state->changed.notify_one();
	return {};
}

StoreEffect Writer::postBlob(BlobInput input) {
	const auto lock = std::lock_guard(_state->mutex);
	const auto revision = _state->lease->mediaRevision.load();
	if (_state->stopped || _state->quitDeadline || !_state->lease->live.load() || input.revision != revision) return { u"scope_retired"_q };
	std::erase_if(_state->blobs, [&](const auto &queued) { return queued->revision != revision; });
	const auto matches = [&](const auto &other) { return input.sameTarget(*other); };
	if ((_state->writing && matches(_state->writing))
		|| std::any_of(_state->blobs.begin(), _state->blobs.end(), matches)) return {};
	if (_state->blobs.size() >= kMediaQueue) return { u"media_queue_full"_q };
	const auto position = input.timed ? std::find_if(_state->blobs.begin(), _state->blobs.end(),
		[](const auto &other) { return !other->timed; }) : _state->blobs.end();
	_state->blobs.insert(position, std::make_shared<BlobInput>(std::move(input)));
	_state->changed.notify_one();
	return {};
}

bool Writer::saving(const MessageIdentity &identity, int64 sequence, int64 ordinal) const {
	const auto lock = std::lock_guard(_state->mutex);
	const auto matches = [&](const auto &blob) {
		return blob && blob->identity == identity && blob->sequence == sequence && blob->ordinal == ordinal
			&& blob->revision == _state->lease->mediaRevision.load();
	};
	return _state->lease->live.load() && (matches(_state->writing) || std::ranges::any_of(_state->blobs, matches));
}

bool Writer::query(QByteArray expectedId, ReadOrCleanup operation) {
	const auto lock = std::lock_guard(_state->mutex);
	if (!operation || _state->stopped || _state->quitDeadline || !_state->lease->live.load() || _state->jobs.size() == kEvents) return false;
	_state->jobs.emplace_back(State::Query{ std::move(expectedId), std::move(operation) });
	_state->changed.notify_one();
	return true;
}

bool Writer::reset(ResetReview review) {
	const auto lock = std::lock_guard(_state->mutex);
	if (_state->stopped || _state->quitDeadline || !_state->lease->live.load() || _state->jobs.size() == kEvents) return false;
	_state->jobs.emplace_back(std::move(review));
	_state->changed.notify_one();
	return true;
}

void Writer::logout(QByteArray expectedId) {
	stop(std::move(expectedId));
}

bool Writer::drainUntil(std::chrono::steady_clock::time_point deadline) {
	const auto lock = std::lock_guard(_state->mutex);
	if (_state->finished || _state->stopped || std::chrono::steady_clock::now() >= deadline) return false;
	if (!_state->quitDeadline) {
		_state->quitDeadline = deadline;
		_state->lease->mediaRevision.fetch_add(1);
		std::erase_if(_state->jobs, [](const auto &job) { return !std::holds_alternative<CapturedEvent>(job); });
		_state->blobs.clear();
		_state->changed.notify_one();
	}
	return true;
}

void Writer::stop(std::optional<QByteArray> logout) {
	const auto lock = std::lock_guard(_state->mutex);
	_state->lease->revoke();
	if (_state->stopped) return;
	_state->stopped = true;
	_state->logout = std::move(logout);
	_state->changed.notify_one();
}

void Writer::run(std::shared_ptr<State> state, StoreOptions options) {
	const auto finish = gsl::finally([&] {
		const auto lock = std::lock_guard(state->mutex);
		state->finished = true;
	});
	auto store = std::make_unique<Store>(std::move(options));
	const auto report = [&](StoreEffect effect, QByteArray id, IncidentStage stage) {
		effect.stage = stage;
		if (state->report) state->report(std::move(effect), std::move(id));
	};
	auto opened = store->open();
	const auto initial = store->id();
	if (state->lease->live.load()) report(std::move(opened), initial, IncidentStage::Startup);
	const auto drain = [&] {
		auto events = std::vector<CapturedEvent>();
		auto query = std::optional<State::Query>();
		auto dropped = uint64_t(0);
		auto deferred = uint64_t(0);
		{
			const auto lock = std::lock_guard(state->mutex);
			if (state->stopped) return;
			dropped = std::exchange(state->dropped, 0);
			deferred = std::exchange(state->deferred, 0);
			if (!state->jobs.empty()) {
				if (const auto task = std::get_if<State::Query>(&state->jobs.front())) {
					query = std::move(*task);
					state->jobs.pop_front();
				}
			}
			while (!query && events.size() != 32 && !state->jobs.empty()) {
				const auto event = std::get_if<CapturedEvent>(&state->jobs.front());
				if (!event) break;
				state->bytes -= Weight(*event);
				events.push_back(std::move(*event));
				if (events.back().storeId.isEmpty()) events.back().storeId = store->id();
				state->jobs.pop_front();
			}
		}
		if (state->lease->live.load()) {
			if (dropped) report({ u"text_queue_full"_q, false, IncidentStage::Capture, dropped }, store->id(), IncidentStage::Capture);
			if (deferred) report({ u"baseline_deferred"_q, false, IncidentStage::Capture, deferred }, store->id(), IncidentStage::Capture);
		}
		if (query && (query->generation.isEmpty() || query->generation == store->id())) query->operation(*store);
		for (auto &effect : store->captureBatch(events)) {
			if (state->lease->live.load()) report(std::move(effect), store->id(), IncidentStage::Capture);
		}
	};
	auto retry = std::chrono::steady_clock::time_point();
	for (;;) {
		auto lock = std::unique_lock(state->mutex);
		const auto hasTextWork = [&] { return state->dropped || state->deferred || !state->jobs.empty(); };
		const auto hasWork = [&] { return state->stopped || state->quitDeadline || hasTextWork() || !state->blobs.empty(); };
		const auto now = std::chrono::steady_clock::now();
		if (!hasWork() && (!store->maintenancePending() || now < retry)) {
			const auto midnight = std::chrono::seconds(86400
				- QDateTime::currentSecsSinceEpoch() % 86400);
			state->changed.wait_until(lock, now < retry ? retry : now + midnight, hasWork);
		}
		if (state->stopped) {
			const auto logout = std::move(state->logout);
			lock.unlock();
			if (logout) {
				auto effect = store->logout(*logout);
				const auto id = store->id();
				store.reset();
				report(std::move(effect), id, IncidentStage::Cleanup);
			}
			return;
		}
		if (state->quitDeadline && (state->jobs.empty() || std::chrono::steady_clock::now() >= *state->quitDeadline)) return;
		const auto quitting = state->quitDeadline.has_value();
		const auto reset = state->jobs.empty() ? nullptr : std::get_if<ResetReview>(&state->jobs.front());
		if (reset) {
			const auto review = *reset;
			state->jobs.pop_front();
			lock.unlock();
			auto effect = store->reset(review);
			const auto id = store->id();
			if (effect.committed || !state->lease->live.load()) {
				const auto logout = [&] {
					const auto guard = std::lock_guard(state->mutex);
					return state->logout;
				}();
				if (logout) effect = store->logout({});
				store.reset();
				report(std::move(effect), id, IncidentStage::Cleanup);
				return;
			}
			report(std::move(effect), id, IncidentStage::Cleanup);
		} else if (hasTextWork()) {
			lock.unlock();
			drain();
		} else if (!state->blobs.empty()) {
			auto blob = state->writing = std::move(state->blobs.front());
			state->blobs.pop_front();
			lock.unlock();
			auto effect = store->writeBlob(*blob, [&] { drain(); });
			{
				const auto guard = std::lock_guard(state->mutex);
				state->writing.reset();
			}
			if (state->lease->live.load()) report(std::move(effect), store->id(), IncidentStage::WholeFile);
		} else {
			lock.unlock();
		}
		if (!quitting && store->maintenancePending() && std::chrono::steady_clock::now() >= retry) {
			const auto result = store->maintain();
			if (state->lease->live.load()) report(result, store->id(), IncidentStage::Maintenance);
			if (!result) retry = std::chrono::steady_clock::now() + std::chrono::minutes(1);
		}
	}
}

}
