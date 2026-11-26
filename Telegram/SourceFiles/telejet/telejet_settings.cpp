/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#include "telejet/telejet_settings.h"

#include "core/application.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <algorithm>

namespace TeleJet {
namespace {

constexpr auto kSettingsFileName = "telejet_settings.json";
constexpr auto kPolicyFileName = "telejet_policy.json";

[[nodiscard]] PerformanceProfile ParseProfile(int raw) {
	switch (raw) {
	case int(PerformanceProfile::Ultra): return PerformanceProfile::Ultra;
	case int(PerformanceProfile::Native): return PerformanceProfile::Native;
	default: return PerformanceProfile::Turbo;
	}
}

} // namespace

Settings &Settings::Instance() {
	static Settings instance;
	return instance;
}

Settings::Settings() = default;

QString Settings::settingsFilePath() const {
	const auto dir = cWorkingDir();
	if (dir.isEmpty()) {
		return QString();
	}
	return dir + u"tdata/"_q + QString::fromLatin1(kSettingsFileName);
}

QString Settings::policyFilePath() const {
	const auto dir = cWorkingDir();
	if (dir.isEmpty()) {
		return QString();
	}
	return dir + u"tdata/"_q + QString::fromLatin1(kPolicyFileName);
}

void Settings::load() {
	if (_loaded) {
		return;
	}
	_loaded = true;
	loadFromFile(settingsFilePath(), false);
	// Enterprise policy file (if deployed by IT admin) overlays user settings.
	loadFromFile(policyFilePath(), true);
	notifyChanged();
}

void Settings::loadFromFile(const QString &path, bool isPolicy) {
	if (path.isEmpty()) {
		return;
	}
	QFile file(path);
	if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
		return;
	}
	const auto doc = QJsonDocument::fromJson(file.readAll());
	if (!doc.isObject()) {
		return;
	}
	if (isPolicy) {
		_hasEnterprisePolicy = true;
	}
	const auto obj = doc.object();

	if (obj.contains(u"performanceProfile"_q)) {
		_profile = ParseProfile(obj.value(u"performanceProfile"_q).toInt(
			int(PerformanceProfile::Turbo)));
	}
	if (obj.contains(u"backgroundMemoryTrim"_q)) {
		_backgroundMemoryTrim.store(
			obj.value(u"backgroundMemoryTrim"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"backgroundTrimDelaySec"_q)) {
		_backgroundTrimDelaySec.store(
			std::clamp(obj.value(u"backgroundTrimDelaySec"_q).toInt(30), 5, 600),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"autoUnloadInactiveHistories"_q)) {
		_autoUnloadInactiveHistories.store(
			obj.value(u"autoUnloadInactiveHistories"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"maxCachedHistories"_q)) {
		_maxCachedHistories.store(
			std::clamp(obj.value(u"maxCachedHistories"_q).toInt(20), 4, 200),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"preloadPages"_q)) {
		_preloadPages.store(
			std::clamp(obj.value(u"preloadPages"_q).toInt(1), 0, 2),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"deferStartupMaintenance"_q)) {
		_deferStartupMaintenance.store(
			obj.value(u"deferStartupMaintenance"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"disableSponsoredMessages"_q)) {
		_disableSponsoredMessages.store(
			obj.value(u"disableSponsoredMessages"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"hideStories"_q)) {
		_hideStories.store(
			obj.value(u"hideStories"_q).toBool(false),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"ghostMode"_q)) {
		_ghostMode.store(
			obj.value(u"ghostMode"_q).toBool(false),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"ghostDontSendRead"_q)) {
		_ghostDontSendRead.store(
			obj.value(u"ghostDontSendRead"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"ghostDontSendTyping"_q)) {
		_ghostDontSendTyping.store(
			obj.value(u"ghostDontSendTyping"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"ghostDontSendOnline"_q)) {
		_ghostDontSendOnline.store(
			obj.value(u"ghostDontSendOnline"_q).toBool(true),
			std::memory_order_relaxed);
	}
}

void Settings::save() const {
	const auto path = settingsFilePath();
	if (path.isEmpty()) {
		return;
	}
	QDir().mkpath(QFileInfo(path).absolutePath());

	QJsonObject obj;
	obj.insert(u"performanceProfile"_q, int(_profile.current()));
	obj.insert(u"backgroundMemoryTrim"_q, backgroundMemoryTrim());
	obj.insert(u"backgroundTrimDelaySec"_q, backgroundTrimDelaySec());
	obj.insert(u"autoUnloadInactiveHistories"_q, autoUnloadInactiveHistories());
	obj.insert(u"maxCachedHistories"_q, maxCachedHistories());
	obj.insert(u"preloadPages"_q, preloadPages());
	obj.insert(u"deferStartupMaintenance"_q, deferStartupMaintenance());
	obj.insert(u"disableSponsoredMessages"_q, disableSponsoredMessages());
	obj.insert(u"hideStories"_q, hideStories());
	obj.insert(u"ghostMode"_q, ghostMode());
	obj.insert(u"ghostDontSendRead"_q, _ghostDontSendRead.load(std::memory_order_relaxed));
	obj.insert(u"ghostDontSendTyping"_q, _ghostDontSendTyping.load(std::memory_order_relaxed));
	obj.insert(u"ghostDontSendOnline"_q, _ghostDontSendOnline.load(std::memory_order_relaxed));

	QSaveFile file(path);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
		file.commit();
	}
}

void Settings::applyProfile(PerformanceProfile profile) {
	_profile = profile;
	switch (profile) {
	case PerformanceProfile::Ultra:
		_backgroundMemoryTrim.store(true, std::memory_order_relaxed);
		_backgroundTrimDelaySec.store(15, std::memory_order_relaxed);
		_autoUnloadInactiveHistories.store(true, std::memory_order_relaxed);
		_maxCachedHistories.store(8, std::memory_order_relaxed);
		_preloadPages.store(0, std::memory_order_relaxed);
		_deferStartupMaintenance.store(true, std::memory_order_relaxed);
		_hideStories.store(true, std::memory_order_relaxed);
		break;
	case PerformanceProfile::Turbo:
		_backgroundMemoryTrim.store(true, std::memory_order_relaxed);
		_backgroundTrimDelaySec.store(30, std::memory_order_relaxed);
		_autoUnloadInactiveHistories.store(true, std::memory_order_relaxed);
		_maxCachedHistories.store(20, std::memory_order_relaxed);
		_preloadPages.store(1, std::memory_order_relaxed);
		_deferStartupMaintenance.store(true, std::memory_order_relaxed);
		_hideStories.store(false, std::memory_order_relaxed);
		break;
	case PerformanceProfile::Native:
		_backgroundMemoryTrim.store(true, std::memory_order_relaxed);
		_backgroundTrimDelaySec.store(60, std::memory_order_relaxed);
		_autoUnloadInactiveHistories.store(false, std::memory_order_relaxed);
		_maxCachedHistories.store(40, std::memory_order_relaxed);
		_preloadPages.store(2, std::memory_order_relaxed);
		_deferStartupMaintenance.store(true, std::memory_order_relaxed);
		_hideStories.store(false, std::memory_order_relaxed);
		break;
	}
	save();
	notifyChanged();
}

PerformanceProfile Settings::performanceProfile() const {
	return _profile.current();
}

rpl::producer<PerformanceProfile> Settings::performanceProfileValue() const {
	return _profile.value();
}

bool Settings::backgroundMemoryTrim() const {
	return _backgroundMemoryTrim.load(std::memory_order_relaxed);
}

void Settings::setBackgroundMemoryTrim(bool enabled) {
	if (_backgroundMemoryTrim.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

int Settings::backgroundTrimDelaySec() const {
	return _backgroundTrimDelaySec.load(std::memory_order_relaxed);
}

void Settings::setBackgroundTrimDelaySec(int seconds) {
	const auto clamped = std::clamp(seconds, 5, 600);
	if (_backgroundTrimDelaySec.exchange(clamped, std::memory_order_relaxed) != clamped) {
		save();
		notifyChanged();
	}
}

bool Settings::autoUnloadInactiveHistories() const {
	return _autoUnloadInactiveHistories.load(std::memory_order_relaxed);
}

void Settings::setAutoUnloadInactiveHistories(bool enabled) {
	if (_autoUnloadInactiveHistories.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

int Settings::maxCachedHistories() const {
	return _maxCachedHistories.load(std::memory_order_relaxed);
}

void Settings::setMaxCachedHistories(int count) {
	const auto clamped = std::clamp(count, 4, 200);
	if (_maxCachedHistories.exchange(clamped, std::memory_order_relaxed) != clamped) {
		save();
		notifyChanged();
	}
}

int Settings::preloadPages() const {
	return _preloadPages.load(std::memory_order_relaxed);
}

void Settings::setPreloadPages(int pages) {
	const auto clamped = std::clamp(pages, 0, 2);
	if (_preloadPages.exchange(clamped, std::memory_order_relaxed) != clamped) {
		save();
		notifyChanged();
	}
}

bool Settings::deferStartupMaintenance() const {
	return _deferStartupMaintenance.load(std::memory_order_relaxed);
}

void Settings::setDeferStartupMaintenance(bool enabled) {
	if (_deferStartupMaintenance.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::disableSponsoredMessages() const {
	return _disableSponsoredMessages.load(std::memory_order_relaxed);
}

void Settings::setDisableSponsoredMessages(bool enabled) {
	if (_disableSponsoredMessages.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::hideStories() const {
	return _hideStories.load(std::memory_order_relaxed);
}

void Settings::setHideStories(bool enabled) {
	if (_hideStories.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::ghostMode() const {
	return _ghostMode.load(std::memory_order_relaxed);
}

void Settings::setGhostMode(bool enabled) {
	if (_ghostMode.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::ghostDontSendRead() const {
	return ghostMode() && ghostDontSendReadFlag();
}

bool Settings::ghostDontSendReadFlag() const {
	return _ghostDontSendRead.load(std::memory_order_relaxed);
}

void Settings::setGhostDontSendRead(bool enabled) {
	if (_ghostDontSendRead.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::ghostDontSendTyping() const {
	return ghostMode() && ghostDontSendTypingFlag();
}

bool Settings::ghostDontSendTypingFlag() const {
	return _ghostDontSendTyping.load(std::memory_order_relaxed);
}

void Settings::setGhostDontSendTyping(bool enabled) {
	if (_ghostDontSendTyping.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::ghostDontSendOnline() const {
	return ghostMode() && ghostDontSendOnlineFlag();
}

bool Settings::ghostDontSendOnlineFlag() const {
	return _ghostDontSendOnline.load(std::memory_order_relaxed);
}

void Settings::setGhostDontSendOnline(bool enabled) {
	if (_ghostDontSendOnline.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::hasEnterprisePolicy() const {
	return _hasEnterprisePolicy;
}

rpl::producer<> Settings::changes() const {
	return _changes.events();
}

void Settings::notifyChanged() {
	_changes.fire({});
}

} // namespace TeleJet
