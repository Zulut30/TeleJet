/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#pragma once

#include "settings/settings_builder.h"
#include "telejet/telejet_lang.h"
#include "telejet/telejet_option.h"
#include "ui/widgets/buttons.h"

#include "styles/style_settings.h"

namespace TeleJet {

// A settings toggle row for a feature's TeleJet::Option<bool>, in one call:
//
//   AddOptionToggle(builder, kSaveDeleted, kSaveDeletedTitle, {
//       u"deleted"_q,
//       u"удалённые"_q,
//   });
//
// The row id is "telejet/<option key>"; the keywords feed settings search.
inline Ui::SettingsButton *AddOptionToggle(
		::Settings::Builder::SectionBuilder &builder,
		const Option<bool> &option,
		const Phrase &title,
		QStringList keywords = {}) {
	const auto button = builder.addButton({
		.id = u"telejet/"_q + option.key(),
		.title = title(),
		.st = &st::settingsButtonNoIcon,
		.toggled = option.value(),
		.keywords = std::move(keywords),
	});
	if (button) {
		button->toggledChanges(
		) | rpl::on_next([option](bool checked) {
			option.set(checked);
		}, button->lifetime());
	}
	return button;
}

} // namespace TeleJet
