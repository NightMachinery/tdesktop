/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "purple/purple_low_data_flag.h"

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder
namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Purple {

// Reads low_data.toml and follows its changes. Called once at launch, before
// any connection starts.
void StartLowDataMode();

[[nodiscard]] rpl::producer<bool> LowDataModeValue();

// Writes the file, then applies it. False when the file cannot be written.
bool SetLowDataMode(bool enabled);

void BuildLowDataSetting(::Settings::Builder::SectionBuilder &builder);

// Shown only while the mode is on, to tell why there are no pictures and to
// turn it off.
void AddLowDataMenuRow(not_null<Ui::VerticalLayout*> menu);

} // namespace Purple
