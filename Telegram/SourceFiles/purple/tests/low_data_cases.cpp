/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "purple/purple_low_data_file.h"
#include "purple/purple_low_data_flag.h"
#include "purple/purple_tunnel_flag.h"

#include <cstdio>

namespace {

auto Checks = 0;
auto Failures = 0;

void Check(bool condition, const char *what) {
	++Checks;
	if (!condition) {
		++Failures;
		std::fprintf(stderr, "FAIL: %s\n", what);
	}
}

} // namespace

int main() {
	using namespace Purple;

	Check(ParseLowDataFile("enabled_p = true").enabled == true, "on");
	Check(ParseLowDataFile("enabled_p = false\n").enabled == false, "off");
	for (const auto text : {
		"",
		"enabled_p = 1",
		"enabled_p = \"true\"",
		"enabled_p = ",
		"other = true",
	}) {
		const auto file = ParseLowDataFile(text);
		Check(!file.enabled && !file.warning.isEmpty(), text);
	}
	const auto kept = QByteArray("# mine\nenabled_p = false # why\n"
		"[other]\nkey = \"value\"\n");
	for (const auto value : { true, false }) {
		for (const auto &now : {
			QByteArray(),
			QByteArray("enabled_p = "),
			QByteArray("[other]\nkey = 1\n"),
			kept,
		}) {
			Check(
				ParseLowDataFile(SerializeLowDataFile(now, value)).enabled
					== value,
				"what the switch writes reads back");
		}
		const auto after = SerializeLowDataFile(kept, value);
		Check(after.startsWith("# mine\n"), "the switch keeps comments");
	}

	const auto instance = 0;
	const auto another = 0;
	Check(!TunnelActive() && !TunnelServes(&instance, 2), "tunnel off");
	details::TunnelDcId = 2;
	details::TunnelInstance = &instance;
	Check(
		TunnelActive()
			&& TunnelServes(&instance, 2)
			&& !TunnelServes(&instance, 4)
			&& !TunnelServes(&another, 2),
		"only the main connection of one account uses the tunnel");

	Check(!LowDataMode() && LowDataOr(1, 2) == 2, "usual values when off");
	details::LowDataFlag = true;
	Check(LowDataMode() && LowDataOr(1, 2) == 1, "low values when on");

	std::printf("%d checks, %d failures\n", Checks, Failures);
	return Failures ? 1 : 0;
}
