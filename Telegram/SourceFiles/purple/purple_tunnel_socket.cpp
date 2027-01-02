/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_tunnel_socket.h"

#include "base/invoke_queued.h"
#include "base/timer.h"
#include "logs.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QMutex>
#include <QtNetwork/QLocalSocket>

#include <atomic>

#ifdef Q_OS_MAC
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
#endif // Q_OS_MAC

namespace Purple {
namespace {

constexpr auto kBytesPerSecond = int64(3 * 1024);
constexpr auto kBurst = int64(8 * 1024);
constexpr auto kReadBuffer = int64(4 * 1024);
constexpr auto kTick = crl::time(250);

QMutex CommandMutex;
QStringList Command;
std::atomic<bool> Busy = false;

// How many bytes may pass now, refilled at the steady rate.
class Allowance final {
public:
	[[nodiscard]] int64 take(int64 wanted) {
		const auto now = crl::now();
		_left = std::min(
			kBurst,
			_left + (now - _at) * kBytesPerSecond / 1000);
		_at = now;
		const auto result = std::min(wanted, _left);
		_left -= result;
		return result;
	}

private:
	crl::time _at = crl::now();
	int64 _left = kBurst;

};

#ifdef Q_OS_MAC

// What the helper says before it gives up, for the log.
[[nodiscard]] QString ErrorPath() {
	return QDir::tempPath() + u"/purple-tunnel-%1.txt"_q
		.arg(QCoreApplication::applicationPid());
}

[[nodiscard]] QString TakeError(const QString &path) {
	auto file = QFile(path);
	const auto text = file.open(QIODevice::ReadOnly)
		? QString::fromUtf8(file.read(200)).simplified()
		: QString();
	file.close();
	file.remove();
	return text;
}

// Returns our end of the helper's standard input and output, or -1.
[[nodiscard]] int Start(const QStringList &command) {
	int ends[2] = { -1, -1 };
	if (command.isEmpty() || ::socketpair(AF_UNIX, SOCK_STREAM, 0, ends)) {
		return -1;
	}
	// What waits in the kernel is beyond the rate limit, so keep it small.
	const auto size = int(kReadBuffer);
	for (const auto end : ends) {
		::setsockopt(end, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
		::setsockopt(end, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	const auto yes = 1;
	::setsockopt(ends[0], SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));

	auto storage = std::vector<QByteArray>();
	for (const auto &part : command) {
		storage.push_back(QFile::encodeName(part));
	}
	const auto errorPath = ErrorPath();
	const auto errorName = QFile::encodeName(errorPath);
	auto args = std::vector<char*>();
	for (auto &part : storage) {
		args.push_back(part.data());
	}
	args.push_back(nullptr);

	auto actions = posix_spawn_file_actions_t();
	auto attributes = posix_spawnattr_t();
	posix_spawn_file_actions_init(&actions);
	posix_spawnattr_init(&attributes);
	posix_spawn_file_actions_adddup2(&actions, ends[1], STDIN_FILENO);
	posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
	posix_spawn_file_actions_addopen(
		&actions,
		STDERR_FILENO,
		errorName.constData(),
		O_WRONLY | O_CREAT | O_TRUNC,
		0600);
	posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
	auto pid = pid_t();
	const auto error = ::posix_spawn(
		&pid,
		args[0],
		&actions,
		&attributes,
		args.data(),
		environ);
	posix_spawn_file_actions_destroy(&actions);
	posix_spawnattr_destroy(&attributes);
	::close(ends[1]);
	if (error) {
		LOG(("Purple Tunnel: Error: the helper did not start (%1)."
			).arg(error));
		::close(ends[0]);
		return -1;
	}
	crl::async([=] {
		auto status = 0;
		while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
		}
		LOG(("Purple Tunnel: the helper ended (%1) %2").arg(
			WIFEXITED(status) ? WEXITSTATUS(status) : -1).arg(
			TakeError(errorPath)));
	});
	return ends[0];
}

#else // Q_OS_MAC

[[nodiscard]] int Start(const QStringList &command) {
	return -1;
}

#endif // Q_OS_MAC

} // namespace

struct TunnelSocket::Private {
	explicit Private(not_null<QThread*> thread)
	: timer(thread) {
		socket.moveToThread(thread);
	}

	QLocalSocket socket;
	base::Timer timer;
	Allowance incoming;
	Allowance outgoing;
	QByteArray pending;
	QByteArray received;
	bool started = false;
	bool holdsPlace = false;
};

void SetTunnelCommand(QStringList command) {
	QMutexLocker lock(&CommandMutex);
	Command = std::move(command);
}

TunnelSocket::TunnelSocket(not_null<QThread*> thread)
: AbstractSocket(thread)
, _private(std::make_unique<Private>(thread)) {
	const auto socket = &_private->socket;
	socket->setReadBufferSize(kReadBuffer);
	// As TcpSocket, tell it later: the listener may destroy this socket.
	const auto wrap = [&](rpl::event_stream<> &stream) {
		return [=, &stream] {
			InvokeQueued(socket, [&] { stream.fire({}); });
		};
	};
	connect(socket, &QLocalSocket::disconnected, wrap(_disconnected));
	connect(socket, &QLocalSocket::errorOccurred, wrap(_error));

	// A few KB/s need no quicker reaction than the tick.
	_private->timer.setCallback([=] {
		const auto raw = _private.get();
		const auto send = raw->outgoing.take(raw->pending.size());
		if (send > 0) {
			raw->socket.write(raw->pending.constData(), send);
			raw->pending.remove(0, send);
		}
		const auto get = raw->incoming.take(raw->socket.bytesAvailable());
		if (get > 0) {
			raw->received.append(raw->socket.read(get));
			_readyRead.fire({});
		}
	});
}

TunnelSocket::~TunnelSocket() {
	if (_private->holdsPlace) {
		Busy = false;
	}
}

void TunnelSocket::connectToHost(const QString &address, int port) {
	const auto raw = _private.get();
	const auto fail = [=] {
		InvokeQueued(&raw->socket, [=] { _error.fire({}); });
	};
	if (Busy.exchange(true)) {
		fail();
		return;
	}
	raw->holdsPlace = true;

	QMutexLocker lock(&CommandMutex);
	const auto command = Command;
	lock.unlock();

	const auto descriptor = Start(
		command + QStringList{ address, QString::number(port) });
	if (descriptor < 0 || !raw->socket.setSocketDescriptor(descriptor)) {
		fail();
		return;
	}
	raw->started = true;
	raw->timer.callEach(kTick);

	// Whether the far end answers shows only in the first bytes back.
	InvokeQueued(&raw->socket, [=] { _connected.fire({}); });
}

bool TunnelSocket::isGoodStartNonce(bytes::const_span nonce) {
	return MTP::details::IsGoodTcpStartNonce(nonce);
}

void TunnelSocket::timedOut() {
}

bool TunnelSocket::isConnected() {
	return _private->started
		&& (_private->socket.state() == QLocalSocket::ConnectedState);
}

bool TunnelSocket::hasBytesAvailable() {
	return !_private->received.isEmpty();
}

int64 TunnelSocket::read(bytes::span buffer) {
	auto &received = _private->received;
	const auto size = std::min(int64(buffer.size()), int64(received.size()));
	memcpy(buffer.data(), received.constData(), size);
	received.remove(0, size);
	return size;
}

void TunnelSocket::write(
		bytes::const_span prefix,
		bytes::const_span buffer) {
	for (const auto part : { prefix, buffer }) {
		_private->pending.append(
			reinterpret_cast<const char*>(part.data()),
			part.size());
	}
}

int32 TunnelSocket::debugState() {
	return int32(_private->socket.state());
}

QString TunnelSocket::debugPostfix() const {
	return u"_tunnel"_q;
}

} // namespace Purple
