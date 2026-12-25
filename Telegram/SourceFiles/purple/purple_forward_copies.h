#pragma once

#include "base/basic_types.h"
#include "data/data_types.h"

class HistoryItem;

namespace Api {
struct SendAction;
} // namespace Api

namespace Data {
struct ResolvedForwardDraft;
} // namespace Data

namespace Purple {

// A message the server will not forward, which Purple sends again as a copy.
[[nodiscard]] bool ForwardRestricted(not_null<const HistoryItem*> item);
[[nodiscard]] bool HasForwardRestricted(const HistoryItemsList &items);

// The other messages, to which Telegram's rules for real forwards still apply.
[[nodiscard]] HistoryItemsList ForwardedNormally(
	const HistoryItemsList &items);

// Whether one message can be forwarded, normally or as a copy.
[[nodiscard]] bool AllowsForward(not_null<const HistoryItem*> item);

// Whether a selected message leaves Forward enabled. A restricted one always
// does: what cannot be copied is skipped with a notice.
[[nodiscard]] bool SelectableForForward(not_null<const HistoryItem*> item);

// Sends the messages in order, restricted ones as copies and the others as
// ordinary forwards. Uploads go one after another, because parallel ones
// would arrive in the order of their sizes.
void SendForwardCopies(
	Data::ResolvedForwardDraft &&draft,
	const Api::SendAction &action);

// The forward panel's first line, which otherwise credits a stock forward.
[[nodiscard]] QString ForwardCopiesFrom(
	const HistoryItemsList &items,
	bool keepNames,
	const QString &from);

} // namespace Purple
