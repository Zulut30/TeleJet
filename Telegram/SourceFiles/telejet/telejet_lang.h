/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#pragma once

namespace tr {
struct now_t;
} // namespace tr

namespace TeleJet {

// A TeleJet interface string with its Russian translation kept inline.
// Declare phrases next to the code that shows them:
//
//   constexpr auto kTitle = TeleJet::Phrase{ u"Ghost mode", u"Режим призрака" };
//   box->setTitle(kTitle());            // follows interface language changes
//   const auto text = kTitle(tr::now);  // current value
//
// Adding or editing a phrase recompiles only the file that declares it.
// A new lang.strings key regenerates lang_auto.h, which ~650 translation
// units include, so new TeleJet strings belong here rather than there.
struct Phrase {
	const char16_t *en = nullptr;
	const char16_t *ru = nullptr;

	[[nodiscard]] QString operator()(tr::now_t) const;
	[[nodiscard]] rpl::producer<QString> operator()() const;
};

// True when the interface language is Russian or a custom pack based on it.
[[nodiscard]] bool UsesRussianLanguage();

} // namespace TeleJet
