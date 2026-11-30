/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#include "telejet/telejet_lang.h"

#include "lang/lang_instance.h"
#include "lang/lang_keys.h"

namespace TeleJet {

bool UsesRussianLanguage() {
	const auto &lang = Lang::GetInstance();
	return lang.id().startsWith(u"ru"_q, Qt::CaseInsensitive)
		|| lang.baseId().startsWith(u"ru"_q, Qt::CaseInsensitive);
}

QString Phrase::operator()(tr::now_t) const {
	const auto text = (ru && UsesRussianLanguage()) ? ru : en;
	return text ? QString::fromUtf16(text) : QString();
}

rpl::producer<QString> Phrase::operator()() const {
	const auto phrase = *this;
	return rpl::single(
		rpl::empty
	) | rpl::then(
		Lang::GetInstance().updated()
	) | rpl::map([=] {
		return phrase(tr::now);
	});
}

} // namespace TeleJet
