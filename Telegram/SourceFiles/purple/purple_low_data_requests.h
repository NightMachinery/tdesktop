/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "mtproto/details/mtproto_serialized_request.h"
#include "scheme.h"

namespace Purple {

// Requests that only bring pictures, decoration or offers. In the low data
// mode they wait, unsent, until it is turned off. Never answering them keeps
// their callers from asking again, which a made-up error would not.
[[nodiscard]] inline bool LowDataHolds(mtpTypeId type) {
	switch (type) {
	case mtpc_account_getChannelDefaultEmojiStatuses:
	case mtpc_account_getChannelRestrictedStatusEmojis:
	case mtpc_account_getChatThemes:
	case mtpc_account_getCollectibleEmojiStatuses:
	case mtpc_account_getDefaultBackgroundEmojis:
	case mtpc_account_getDefaultEmojiStatuses:
	case mtpc_account_getDefaultGroupPhotoEmojis:
	case mtpc_account_getDefaultProfilePhotoEmojis:
	case mtpc_account_getMultiWallPapers:
	case mtpc_account_getReactionsNotifySettings:
	case mtpc_account_getRecentEmojiStatuses:
	case mtpc_account_getSavedMusicIds:
	case mtpc_account_getSavedRingtones:
	case mtpc_account_getThemes:
	case mtpc_account_getUniqueGiftChatThemes:
	case mtpc_account_getWallPapers:
	case mtpc_aicompose_getTones:
	case mtpc_bots_getBotRecommendations:
	case mtpc_bots_getPopularAppBots:
	case mtpc_channels_getChannelRecommendations:
	case mtpc_chatlists_getChatlistUpdates:
	case mtpc_communities_getJoinedCommunities:
	case mtpc_contacts_getBirthdays:
	case mtpc_contacts_getSponsoredPeers:
	case mtpc_contacts_getTopPeers:
	case mtpc_feed_getFeed:
	case mtpc_feed_getForYou:
	case mtpc_feed_getInterestCategories:
	case mtpc_feed_getSponsoredMessages:
	case mtpc_help_getCountriesList:
	case mtpc_help_getPeerColors:
	case mtpc_help_getPeerProfileColors:
	case mtpc_help_getPremiumPromo:
	case mtpc_help_getPromoData:
	case mtpc_help_getTimezonesList:
	case mtpc_langpack_getDifference:
	case mtpc_messages_getAllStickers:
	case mtpc_messages_getArchivedStickers:
	case mtpc_messages_getAttachMenuBots:
	case mtpc_messages_getAvailableEffects:
	case mtpc_messages_getAvailableReactions:
	case mtpc_messages_getCustomEmojiDocuments:
	case mtpc_messages_getDefaultTagReactions:
	case mtpc_messages_getEmojiGameInfo:
	case mtpc_messages_getEmojiGroups:
	case mtpc_messages_getEmojiKeywords:
	case mtpc_messages_getEmojiKeywordsDifference:
	case mtpc_messages_getEmojiKeywordsLanguages:
	case mtpc_messages_getEmojiProfilePhotoGroups:
	case mtpc_messages_getEmojiStatusGroups:
	case mtpc_messages_getEmojiStickerGroups:
	case mtpc_messages_getEmojiStickers:
	case mtpc_messages_getExtendedMedia:
	case mtpc_messages_getFactCheck:
	case mtpc_messages_getFavedStickers:
	case mtpc_messages_getFeaturedEmojiStickers:
	case mtpc_messages_getFeaturedStickers:
	case mtpc_messages_getMaskStickers:
	case mtpc_messages_getMessagesReactions:
	case mtpc_messages_getMessagesViews:
	case mtpc_messages_getMyStickers:
	case mtpc_messages_getOldFeaturedStickers:
	case mtpc_messages_getPaidReactionPrivacy:
	case mtpc_messages_getRecentReactions:
	case mtpc_messages_getRecentStickers:
	case mtpc_messages_getSavedGifs:
	case mtpc_messages_getSavedReactionTags:
	case mtpc_messages_getSponsoredMessages:
	case mtpc_messages_getStickerSet:
	case mtpc_messages_getStickers:
	case mtpc_messages_getSuggestedDialogFilters:
	case mtpc_messages_getTopReactions:
	case mtpc_messages_getTranscriptionLangs:
	case mtpc_messages_getTranscriptionModels:
	case mtpc_messages_getVoipModels:
	case mtpc_messages_getWebPagePreview:
	case mtpc_messages_getWidgetPublicData:
	case mtpc_payments_getCurrencyRates:
	case mtpc_payments_getSavedStarGifts:
	case mtpc_payments_getStarGiftActiveAuctions:
	case mtpc_payments_getStarGiftCollections:
	case mtpc_payments_getStarGifts:
	case mtpc_photos_getUserPhotos:
	case mtpc_premium_getMyBoosts:
	case mtpc_stories_getAlbums:
	case mtpc_stories_getAllReadPeerStories:
	case mtpc_stories_getAllStories:
	case mtpc_stories_getChatsToSend:
	case mtpc_stories_getPeerMaxIDs:
	case mtpc_stories_getPeerStories:
	case mtpc_stories_getPinnedStories:
	case mtpc_stories_getStoriesByID:
	case mtpc_stories_getStoriesViews:
	case mtpc_stories_incrementStoryViews:
	case mtpc_users_getSavedMusic:
	case mtpc_wallet_getState:
		return true;
	}
	return false;
}

// The request as its sender serialized it.
[[nodiscard]] inline bool LowDataHolds(
		const MTP::details::SerializedRequest &request) {
	using Request = MTP::details::SerializedRequest;
	return request->needsLayer
		&& LowDataHolds(mtpTypeId((*request)[Request::kMessageBodyPosition]));
}

// Fires on the main thread after the mode is turned on or off.
[[nodiscard]] inline rpl::event_stream<bool> &LowDataChanges() {
	static const auto result = new rpl::event_stream<bool>();
	return *result;
}

} // namespace Purple
