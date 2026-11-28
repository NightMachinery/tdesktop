#pragma once

#include "purple/purple_privacy_weather.h"

#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkReply>

namespace Purple::PrivacyWeather {

[[nodiscard]] inline QNetworkProxy NetworkProxy(
		bool system,
		bool enabled,
		const QNetworkProxy &selected) {
	if (system) {
		return QNetworkProxy::DefaultProxy;
	}
	return (enabled && selected.type() != QNetworkProxy::DefaultProxy)
		? selected
		: QNetworkProxy(QNetworkProxy::NoProxy);
}

[[nodiscard]] inline UnavailableReason RequestFailureReason(
		QNetworkReply::NetworkError error,
		UnavailableReason fallback) {
	switch (error) {
	case QNetworkReply::ProxyConnectionRefusedError:
	case QNetworkReply::ProxyConnectionClosedError:
	case QNetworkReply::ProxyNotFoundError:
	case QNetworkReply::ProxyTimeoutError:
	case QNetworkReply::ProxyAuthenticationRequiredError:
	case QNetworkReply::UnknownProxyError:
		return UnavailableReason::ProxyFailed;
	case QNetworkReply::ConnectionRefusedError:
	case QNetworkReply::RemoteHostClosedError:
	case QNetworkReply::HostNotFoundError:
	case QNetworkReply::TimeoutError:
	case QNetworkReply::TemporaryNetworkFailureError:
	case QNetworkReply::NetworkSessionFailedError:
	case QNetworkReply::UnknownNetworkError:
		return UnavailableReason::ConnectionFailed;
	default: return fallback;
	}
}

} // namespace Purple::PrivacyWeather
