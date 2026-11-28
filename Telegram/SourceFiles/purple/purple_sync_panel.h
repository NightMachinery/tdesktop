#pragma once

#include "purple/purple_sync_panel_state.h"
#include "ui/wrap/vertical_layout.h"

#include <QtCore/QPointer>
#include <tuple>
#include <utility>
#include <vector>

namespace Ui {
class AbstractButton;
class FlatLabel;
class GenericBox;
class InputField;
class RoundButton;
class Show;
} // namespace Ui

namespace Purple {

class SyncPageHost;

class SyncPage final : public Ui::VerticalLayout {
public:
	using Build = Fn<void(not_null<SyncPage*>)>;

	struct Confirmation {
		rpl::producer<QString> text;
		Fn<void(Fn<void()>)> confirmed;
		rpl::producer<QString> confirmText;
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
	[[nodiscard]] std::shared_ptr<Ui::Show> uiShow();
	[[nodiscard]] rpl::producer<> boxClosing() const;
	[[nodiscard]] not_null<Ui::VerticalLayout*> verticalLayout() { return this; }
	template <typename Widget>
	Widget *addRow(object_ptr<Widget> &&child) {
		return add(std::move(child), rowMargins());
	}
	Ui::RoundButton *addButton(rpl::producer<QString> text, Fn<void()> click);

private:
	friend class SyncPageHost;
	[[nodiscard]] static style::margins rowMargins();
	void notifyClosing();
	[[nodiscard]] SyncPanel::KeyContext keyContext(bool modal) const;
	[[nodiscard]] std::vector<Ui::AbstractButton*> visibleActions(bool filterChoices = false) const;
	void moveSelection(int step);
	void activate();
	void focusPage();

	const not_null<SyncPageHost*> _panel;
	const not_null<Ui::FlatLabel*> _context;
	QString _title;
	QString _contextText;
	QPointer<Ui::AbstractButton> _selected;
	QPointer<Ui::InputField> _filter;
	Fn<void()> _focus;
	rpl::event_stream<> _closing;
	rpl::lifetime _titleLifetime;
	bool _canCloseByEscape = true;
	bool _canCloseByOutside = true;
};

} // namespace Purple
