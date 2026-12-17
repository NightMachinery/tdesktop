#pragma once

namespace Main { class Session; }
namespace Ui { class VerticalLayout; }
namespace Window { class SectionWidget; class SessionController; }

namespace Purple {

enum class TrackListAction;
enum class MusicTrackAction {
	Forward,
	GoTo,
	AddToPlaylist,
	Queue,
	CopyMessageLink,
	Menu,
	ExcludeChat,
	ExcludedChats,
	ToggleLiked,
};

void AddMusicMenuRow(
	not_null<Ui::VerticalLayout*> menu,
	not_null<Window::SessionController*> controller);

bool SeekMusicList(not_null<Main::Session*> session, int key, int seconds);
bool ShowMusicSection(not_null<Window::SessionController*> controller);
bool ToggleMusicSection(not_null<Window::SessionController*> controller);
[[nodiscard]] bool MusicAllowsModalKeys(
	not_null<Window::SessionController*> controller,
	not_null<QWidget*> focus);
[[nodiscard]] bool MusicSearchContains(
	not_null<Window::SessionController*> controller,
	QWidget *focus);
void FocusMusicSearch(
	not_null<Window::SessionController*> controller,
	QWidget *focus,
	bool search);
void NavigateMusic(
	not_null<Window::SessionController*> controller,
	QWidget *focus,
	TrackListAction action,
	int repeat);
void ActOnMusic(
	not_null<Window::SessionController*> controller,
	QWidget *focus,
	MusicTrackAction action);
[[nodiscard]] bool MusicHidesChats(const Window::SectionWidget *section);
[[nodiscard]] bool MusicHidesInfo(const Window::SectionWidget *section);
[[nodiscard]] bool MusicOwnsSongTransport(const Window::SectionWidget *section);
void UpdateMusicSidebar(QWidget *widget, bool suppress, bool restore);
[[nodiscard]] bool MusicHideChatsCurrent();
[[nodiscard]] rpl::producer<bool> MusicHideChatsValue();
void SetMusicHideChats(bool hide);
void ChooseMusicSourceFolder(not_null<Window::SessionController*> controller);
void ConfirmMusicChatExclusion(
	not_null<Window::SessionController*> controller,
	quint64 peerId);
void ShowMusicExcludedChats(not_null<Window::SessionController*> controller);

} // namespace Purple
