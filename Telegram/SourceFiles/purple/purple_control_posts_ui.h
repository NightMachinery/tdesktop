#pragma once

namespace Main {
class Session;
}

namespace Ui {
class GenericBox;
}

namespace Purple {

void ControlPostChatsBox(
	not_null<Ui::GenericBox*> box,
	not_null<Main::Session*> session);
void ControlApprovalHoursBox(not_null<Ui::GenericBox*> box);
[[nodiscard]] QString ControlApprovalHoursText();

}
