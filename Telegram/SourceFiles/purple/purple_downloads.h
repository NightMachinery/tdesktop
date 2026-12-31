#pragma once

#include "mtproto/core_types.h"

namespace Storage {
class DownloadManagerMtproto;
class DownloadMtprotoTask;
} // namespace Storage

namespace Purple {

class DownloadScheduler final {
public:
	[[nodiscard]] static Storage::DownloadMtprotoTask *Next(
		not_null<Storage::DownloadManagerMtproto*> manager,
		MTP::DcId dcId,
		bool onlyHighestPriority);
	static void Watch(not_null<Storage::DownloadManagerMtproto*> manager);

private:
	[[nodiscard]] static int CoversWaiting(
		not_null<Storage::DownloadManagerMtproto*> manager,
		MTP::DcId dcId);
	[[nodiscard]] static QString Describe(
		not_null<Storage::DownloadManagerMtproto*> manager,
		MTP::DcId dcId,
		crl::time now);

};

} // namespace Purple
