#pragma once

#include "mtproto/core_types.h"

namespace Storage {
class DownloadManagerMtproto;
class DownloadMtprotoTask;
} // namespace Storage

namespace Purple {

[[nodiscard]] Storage::DownloadMtprotoTask *NextDownloadTask(
	not_null<Storage::DownloadManagerMtproto*> manager,
	MTP::DcId dcId,
	bool onlyHighestPriority);

} // namespace Purple
