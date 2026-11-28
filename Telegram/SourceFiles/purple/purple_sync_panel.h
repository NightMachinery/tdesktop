#pragma once

#include "purple/purple_sync_panel_state.h"
#include "ui/abstract_button.h"
#include "ui/wrap/vertical_layout.h"

#include <QtCore/QPointer>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace Ui {
class AbstractButton;
class FlatLabel;
class GenericBox;
class InputField;
template <typename Widget> class SlideWrap;
class Show;
} // namespace Ui

namespace Purple {

class SyncPageHost;

class SyncRow final : public Ui::AbstractButton {
public:
	SyncRow(QWidget *parent, rpl::producer<QString> label, QChar key, QString subtitle);
	void setValue(QString value);
	void setLabel(QString label);
	void setShown(bool shown);
	[[nodiscard]] bool shown() const;
	void setSelected(bool selected);
	void setKeyVisible(bool visible);
	[[nodiscard]] QChar shortcut() const;

protected:
	int resizeGetHeight(int width) override;
	void paintEvent(QPaintEvent *event) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	friend class SyncPage;
	void refreshAccessibility();

	Ui::SlideWrap<SyncRow> *_wrap = nullptr;
	QString _label;
	QString _subtitle;
	QString _value;
	QChar _shortcut;
	bool _selected = false;
	bool _keyVisible = false;
};

class SyncStatus final : public Ui::RpWidget {
public:
	explicit SyncStatus(QWidget *parent);
	void setState(SyncPanel::Activity state);
	void setText(QString text);
	[[nodiscard]] const QString &text() const;

protected:
	int resizeGetHeight(int width) override;
	void paintEvent(QPaintEvent *event) override;

private:
	void refresh();

	SyncPanel::Activity _state = SyncPanel::Activity::Ready;
	QString _detail;
};

class SyncPage final : public Ui::VerticalLayout {
public:
	using Build = Fn<void(not_null<SyncPage*>)>;

	struct Confirmation {
		rpl::producer<QString> text;
		Fn<void(Fn<void()>)> confirmed;
		rpl::producer<QString> confirmText;
		QString title;
		std::optional<SyncPanel::Activity> activity;
		QString detail;
	};

	SyncPage(QWidget *parent, not_null<SyncPageHost*> panel);
	static void Show(not_null<Ui::GenericBox*> box, Build build);
	// Page arguments are transferred once, when the page is built.
	template <typename F, typename... Args>
	void pushPage(F build, Args &&...args) {
		push([=, values = std::make_tuple(std::forward<Args>(args)...)](
				not_null<SyncPage*> page) mutable {
			std::apply([&](auto &&...values) {
				build(page, std::move(values)...);
			}, std::move(values));
		});
	}
	void push(Build build);
	void confirm(Confirmation confirmation);
	void closeBox();
	void setTitle(rpl::producer<QString> title);
	void setContext(QString account, QString destination);
	void setCloseByEscape(bool allow);
	void setCloseByOutsideClick(bool allow);
	void setFocusCallback(Fn<void()> focus);
	void setFilter(not_null<Ui::InputField*> field);
	void markFilterChoice(not_null<Ui::AbstractButton*> button);
	void refreshFilterSelection();
	void select(not_null<Ui::AbstractButton*> button);
	void prefer(not_null<Ui::AbstractButton*> button);
	void setFooter(QString enter, QString escape, QString shortcuts = {});
	SyncStatus *addStatus();
	[[nodiscard]] std::shared_ptr<Ui::Show> uiShow();
	[[nodiscard]] rpl::producer<> boxClosing() const;
	[[nodiscard]] not_null<Ui::VerticalLayout*> verticalLayout() { return this; }
	template <typename Widget>
	Widget *addRow(object_ptr<Widget> &&child) {
		return add(std::move(child), rowMargins());
	}
	SyncRow *addButton(
		rpl::producer<QString> text,
		Fn<void()> click,
		QChar shortcut = {},
		QString subtitle = {});

private:
	friend class SyncPageHost;
	[[nodiscard]] static style::margins rowMargins();
	void notifyClosing();
	[[nodiscard]] SyncPanel::KeyContext keyContext(bool modal) const;
	[[nodiscard]] std::vector<Ui::AbstractButton*> visibleActions(bool filterChoices = false) const;
	void moveSelection(int step);
	void activate();
	[[nodiscard]] SyncRow *shortcut(QChar key) const;
	void focusPage();

	const not_null<SyncPageHost*> _panel;
	QString _title;
	QString _account;
	QString _destination;
	QString _enter = u"open"_q;
	QString _escape = u"back"_q;
	QString _shortcuts;
	QPointer<Ui::AbstractButton> _selected;
	QPointer<Ui::InputField> _filter;
	Fn<void()> _focus;
	rpl::event_stream<> _closing;
	rpl::lifetime _titleLifetime;
	bool _canCloseByEscape = true;
	bool _canCloseByOutside = true;
};

} // namespace Purple
