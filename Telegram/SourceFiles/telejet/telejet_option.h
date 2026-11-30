/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#pragma once

#include "telejet/telejet_settings.h"

#include <QtCore/QJsonValue>

namespace TeleJet {
namespace details {

[[nodiscard]] inline bool ReadOption(const QJsonValue &value, bool fallback) {
	return value.isBool() ? value.toBool() : fallback;
}

[[nodiscard]] inline int ReadOption(const QJsonValue &value, int fallback) {
	return value.isDouble() ? value.toInt(fallback) : fallback;
}

[[nodiscard]] inline QString ReadOption(
		const QJsonValue &value,
		const QString &fallback) {
	return value.isString() ? value.toString() : fallback;
}

} // namespace details

// A feature setting kept in the TeleJet settings file (with the enterprise
// policy overlay). Declare it in the feature's own file instead of adding a
// member to TeleJet::Settings: telejet_settings.h is included by heavy
// upstream files, so every member added there rebuilds all of them.
//
//   const auto kSaveDeleted = TeleJet::Option<bool>(
//       u"saveDeletedMessages"_q,
//       false);
//   if (kSaveDeleted.current()) { ... }
//   kSaveDeleted.value() | rpl::on_next(...);  // current, then changes
//   kSaveDeleted.set(true);                   // main thread: saves, notifies
//
// current() is safe on any thread; value() and set() belong to the main one.
template <typename Type>
class Option final {
public:
	Option(QString key, Type fallback)
	: _key(std::move(key))
	, _fallback(std::move(fallback)) {
	}

	[[nodiscard]] const QString &key() const {
		return _key;
	}
	[[nodiscard]] Type current() const {
		return details::ReadOption(Settings::Instance().option(_key), _fallback);
	}
	[[nodiscard]] rpl::producer<Type> value() const {
		const auto key = _key;
		const auto fallback = _fallback;
		return rpl::single(
			rpl::empty
		) | rpl::then(
			Settings::Instance().changes()
		) | rpl::map([=] {
			return details::ReadOption(
				Settings::Instance().option(key),
				fallback);
		}) | rpl::distinct_until_changed();
	}
	void set(Type value) const {
		Settings::Instance().setOption(_key, QJsonValue(std::move(value)));
	}

private:
	QString _key;
	Type _fallback;

};

} // namespace TeleJet
