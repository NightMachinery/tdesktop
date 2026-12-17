#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "data/data_msg_id.h"
#include "purple/purple_hint_targets.h"
#include "purple/purple_message_hint_placement.h"
#include "purple/purple_hint_paint.h"

#include <QtCore/QPointer>
#include <QtCore/QRect>
#include <QtCore/QString>

#include <memory>
#include <optional>

class QContextMenuEvent;
class HistoryInner;
class HistoryItem;

namespace HistoryView {
class Element;
class ListWidget;
} // namespace HistoryView

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Purple {

struct HintCapture;

class MessageHints final {
public:
	enum class Action { Select, Copy, Menu, Link, Reply, Edit, CopyUrl, OpenUrl };

	enum class Input { Pending, Finished, LeaveNormal, Unknown };

	struct Target {
		HistoryInner *main = nullptr;
		HistoryView::ListWidget *section = nullptr;
		bool scheduled = false;

		[[nodiscard]] explicit operator bool() const {
			return main || section;
		}
		[[nodiscard]] Ui::RpWidget *widget() const;
		[[nodiscard]] Main::Session &session() const;
		[[nodiscard]] bool supportsCompose(Action action) const;
	};

	MessageHints();
	~MessageHints();

	[[nodiscard]] bool start(Target view, Action action);
	[[nodiscard]] bool startWindow(
		Ui::RpWidget *root,
		Main::Session *session,
		QWidget *focus,
		bool menus = false);
	[[nodiscard]] bool active() const;
	[[nodiscard]] bool windowActive() const;
	[[nodiscard]] bool affectedBy(QWidget *widget) const;
	void geometryChanged();
	void setChanged(Fn<void()> callback);
	[[nodiscard]] Input type(int key, Target view);
	[[nodiscard]] Input typeWindow(
		int key,
		Ui::RpWidget *root,
		Main::Session *session,
		Fn<void(WindowHintTarget)> showMenu);
	void clear();

private:
	class Overlay;

	struct BodyLink {
		FullMsgId owner;
		QPoint itemPoint;
		QPoint listPoint;
		QString url;

		friend bool operator==(const BodyLink &, const BodyLink &) = default;
	};

	struct Entry {
		FullMsgId id;
		const HistoryView::Element *element = nullptr;
		QRect rect;
		QRect bubbleRect;
		std::vector<FullMsgId> group;
		QString label;
		std::optional<BodyLink> bodyLink;
		HintRole role = HintRole::General;
		bool row = false;
		QRect viewport;
		HintPlacement placement;

		friend bool operator==(const Entry &, const Entry &) = default;
	};

	struct WindowCapture {
		std::vector<Entry> entries;
		std::vector<WindowHintTarget> targets;
		std::vector<QRect> textRuns;
		QRect viewport;
	};

	[[nodiscard]] Target target() const;
	[[nodiscard]] WindowCapture captureWindow(
		Ui::RpWidget *root,
		Main::Session *session) const;
	void revalidateWindow();
	void armIdle();
	void drop();
	[[nodiscard]] QRect clip() const;
	[[nodiscard]] std::vector<Entry> snapshot() const;
	void layout(
		std::vector<Entry> &entries,
		QRect viewport,
		bool keepLabels = false) const;
	[[nodiscard]] bool eligible(
		not_null<HistoryView::Element*> view,
		std::vector<FullMsgId> &groupIds) const;
	[[nodiscard]] static bool canCompose(
		Target view,
		not_null<HistoryItem*> item,
		Action action);
	[[nodiscard]] static bool canUseBodyLink(
		Target view,
		not_null<HistoryItem*> item,
		Action action);
	static void appendWindowMessages(
		Target view,
		Main::Session *session,
		bool menus,
		const HintCapture &capture,
		QPoint captureOrigin,
		std::vector<WindowHintTarget> &out);
	[[nodiscard]] static WindowHintTarget::Menu buildMenu(
		Target view,
		not_null<HistoryView::Element*> element,
		QPoint local);
	static Input applyBodyLink(
		Target view,
		not_null<const HistoryView::Element*> element,
		Action action,
		const BodyLink &link);
	void watch();
	static Input apply(
		Target view,
		not_null<HistoryItem*> item,
		Action action,
		QPoint point);

	QPointer<Ui::RpWidget> _view;
	QPointer<Overlay> _overlay;
	QPointer<Ui::RpWidget> _windowRoot;
	base::weak_ptr<Main::Session> _session;
	Action _action = Action::Select;
	bool _scheduled = false;
	bool _windowMenus = false;
	std::vector<Entry> _entries;
	std::vector<WindowHintTarget> _windowEntries;
	HintPalette _palette;
	std::vector<QRect> _textRuns;
	QString _prefix;
	QRect _globalClip;
	QPoint _focusCenter;
	base::Timer _revalidate;
	base::Timer _idle;
	Fn<void()> _changed;
	rpl::lifetime _watch;

};

[[nodiscard]] HistoryItem *MessageHintMenuItem(
	QContextMenuEvent *event,
	HistoryItem *focused);
[[nodiscard]] bool CapturingHintMenu(QContextMenuEvent *event);
[[nodiscard]] bool CaptureHintMenu(
	QContextMenuEvent *event,
	WindowHintTarget::Menu &menu);

} // namespace Purple
