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
#include <QtCore/QThread>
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
	{
		const auto lock = std::lock_guard(_optionsMutex);
		for (auto i = obj.begin(); i != obj.end(); ++i) {
			_options.insert(i.key(), i.value());
		}
	}

	if (obj.contains(u"performanceProfile"_q)) {
		const auto parsed = ParseProfile(obj.value(u"performanceProfile"_q).toInt(
			int(PerformanceProfile::Turbo)));
		_profileAtomic.store(parsed, std::memory_order_relaxed);
		_profile = parsed;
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
			std::clamp(obj.value(u"maxCachedHistories"_q).toInt(16), 4, 200),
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
	if (obj.contains(u"limitWorkerThreads"_q)) {
		_limitWorkerThreads.store(
			obj.value(u"limitWorkerThreads"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"memoryWatchdog"_q)) {
		_memoryWatchdog.store(
			obj.value(u"memoryWatchdog"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"memoryWatchdogLimitMb"_q)) {
		_memoryWatchdogLimitMb.store(
			std::clamp(obj.value(u"memoryWatchdogLimitMb"_q).toInt(700), 256, 4096),
			std::memory_order_relaxed);
	} else {
		// Derive sensible watchdog default from profile when upgrading from v1 config.
		const auto p = _profile.current();
		_memoryWatchdogLimitMb.store(
			(p == PerformanceProfile::Ultra) ? 450 : (p == PerformanceProfile::Turbo ? 700 : 1024),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"smoothUiAnimations"_q)) {
		_smoothUiAnimations.store(
			obj.value(u"smoothUiAnimations"_q).toBool(true),
			std::memory_order_relaxed);
	}
	if (obj.contains(u"smoothScrolling"_q)) {
		_smoothScrolling.store(
			obj.value(u"smoothScrolling"_q).toBool(true),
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

	// Start from every loaded key, so feature options and the keys of newer
	// versions survive; the built-in settings below overwrite their own.
	QJsonObject obj;
	{
		const auto lock = std::lock_guard(_optionsMutex);
		obj = _options;
	}
	obj.insert(u"performanceProfile"_q, int(_profile.current()));
	obj.insert(u"backgroundMemoryTrim"_q, backgroundMemoryTrim());
	obj.insert(u"backgroundTrimDelaySec"_q, backgroundTrimDelaySec());
	obj.insert(u"autoUnloadInactiveHistories"_q, autoUnloadInactiveHistories());
	obj.insert(u"maxCachedHistories"_q, maxCachedHistories());
	obj.insert(u"preloadPages"_q, preloadPages());
	obj.insert(u"deferStartupMaintenance"_q, deferStartupMaintenance());
	obj.insert(u"disableSponsoredMessages"_q, disableSponsoredMessages());
	obj.insert(u"hideStories"_q, hideStories());
	obj.insert(u"limitWorkerThreads"_q, limitWorkerThreads());
	obj.insert(u"memoryWatchdog"_q, memoryWatchdog());
	obj.insert(u"memoryWatchdogLimitMb"_q, memoryWatchdogLimitMb());
	obj.insert(u"smoothUiAnimations"_q, smoothUiAnimations());
	obj.insert(u"smoothScrolling"_q, smoothScrolling());
	obj.insert(u"ghostMode"_q, ghostMode());
	obj.insert(u"ghostDontSendRead"_q, ghostDontSendReadFlag());
	obj.insert(u"ghostDontSendTyping"_q, ghostDontSendTypingFlag());
	obj.insert(u"ghostDontSendOnline"_q, ghostDontSendOnlineFlag());

	QSaveFile file(path);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
		file.commit();
	}
}

void Settings::applyProfile(PerformanceProfile profile) {
	_profileAtomic.store(profile, std::memory_order_relaxed);
	_profile = profile;
	switch (profile) {
	case PerformanceProfile::Ultra:
		_backgroundMemoryTrim.store(true, std::memory_order_relaxed);
		_backgroundTrimDelaySec.store(15, std::memory_order_relaxed);
		_autoUnloadInactiveHistories.store(true, std::memory_order_relaxed);
		_maxCachedHistories.store(6, std::memory_order_relaxed);
		_preloadPages.store(1, std::memory_order_relaxed);
		_deferStartupMaintenance.store(true, std::memory_order_relaxed);
		_hideStories.store(true, std::memory_order_relaxed);
		_limitWorkerThreads.store(true, std::memory_order_relaxed);
		_memoryWatchdog.store(true, std::memory_order_relaxed);
		_memoryWatchdogLimitMb.store(450, std::memory_order_relaxed);
		_smoothUiAnimations.store(true, std::memory_order_relaxed);
		_smoothScrolling.store(true, std::memory_order_relaxed);
		break;
	case PerformanceProfile::Turbo:
		_backgroundMemoryTrim.store(true, std::memory_order_relaxed);
		_backgroundTrimDelaySec.store(30, std::memory_order_relaxed);
		_autoUnloadInactiveHistories.store(true, std::memory_order_relaxed);
		_maxCachedHistories.store(16, std::memory_order_relaxed);
		_preloadPages.store(1, std::memory_order_relaxed);
		_deferStartupMaintenance.store(true, std::memory_order_relaxed);
		_hideStories.store(false, std::memory_order_relaxed);
		_limitWorkerThreads.store(true, std::memory_order_relaxed);
		_memoryWatchdog.store(true, std::memory_order_relaxed);
		_memoryWatchdogLimitMb.store(700, std::memory_order_relaxed);
		_smoothUiAnimations.store(true, std::memory_order_relaxed);
		_smoothScrolling.store(true, std::memory_order_relaxed);
		break;
	case PerformanceProfile::Native:
		_backgroundMemoryTrim.store(true, std::memory_order_relaxed);
		_backgroundTrimDelaySec.store(60, std::memory_order_relaxed);
		_autoUnloadInactiveHistories.store(false, std::memory_order_relaxed);
		_maxCachedHistories.store(36, std::memory_order_relaxed);
		_preloadPages.store(2, std::memory_order_relaxed);
		_deferStartupMaintenance.store(true, std::memory_order_relaxed);
		_hideStories.store(false, std::memory_order_relaxed);
		_limitWorkerThreads.store(false, std::memory_order_relaxed);
		_memoryWatchdog.store(false, std::memory_order_relaxed);
		_memoryWatchdogLimitMb.store(1024, std::memory_order_relaxed);
		_smoothUiAnimations.store(true, std::memory_order_relaxed);
		_smoothScrolling.store(true, std::memory_order_relaxed);
		break;
	}
	save();
	notifyChanged();
}

PerformanceProfile Settings::performanceProfile() const {
	return _profileAtomic.load(std::memory_order_relaxed);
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

bool Settings::limitWorkerThreads() const {
	return _limitWorkerThreads.load(std::memory_order_relaxed);
}

void Settings::setLimitWorkerThreads(bool enabled) {
	if (_limitWorkerThreads.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

int Settings::maxWorkerThreads() const {
	const auto hw = std::max(QThread::idealThreadCount(), 2);
	if (!limitWorkerThreads()) {
		return hw;
	}
	switch (performanceProfile()) {
	case PerformanceProfile::Ultra: return std::min(hw, 4);
	case PerformanceProfile::Turbo: return std::min(hw, 6);
	case PerformanceProfile::Native: return std::min(hw, 8);
	}
	return std::min(hw, 6);
}

int Settings::maxMtpFileThreads() const {
	const auto hw = std::max(QThread::idealThreadCount(), 2);
	if (!limitWorkerThreads()) {
		return hw;
	}
	switch (performanceProfile()) {
	case PerformanceProfile::Ultra: return std::min(hw, 4);
	case PerformanceProfile::Turbo: return std::min(hw, 6);
	case PerformanceProfile::Native: return std::min(hw, 8);
	}
	return std::min(hw, 6);
}

int Settings::maxFfmpegThreads() const {
	if (!limitWorkerThreads()) {
		return 0; // FFmpeg auto
	}
	switch (performanceProfile()) {
	case PerformanceProfile::Ultra: return 1;
	case PerformanceProfile::Turbo: return 2;
	case PerformanceProfile::Native: return 4;
	}
	return 2;
}

int Settings::maxClipWorkers() const {
	if (!limitWorkerThreads()) {
		return 8;
	}
	switch (performanceProfile()) {
	case PerformanceProfile::Ultra: return 2;
	case PerformanceProfile::Turbo: return 4;
	case PerformanceProfile::Native: return 8;
	}
	return 4;
}

int Settings::pixmapCacheLimitKb() const {
	switch (performanceProfile()) {
	case PerformanceProfile::Ultra: return 2048;
	case PerformanceProfile::Turbo: return 4096;
	case PerformanceProfile::Native: return 10240;
	}
	return 4096;
}

bool Settings::memoryWatchdog() const {
	return _memoryWatchdog.load(std::memory_order_relaxed);
}

void Settings::setMemoryWatchdog(bool enabled) {
	if (_memoryWatchdog.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

int Settings::memoryWatchdogLimitMb() const {
	return _memoryWatchdogLimitMb.load(std::memory_order_relaxed);
}

void Settings::setMemoryWatchdogLimitMb(int megabytes) {
	const auto clamped = std::clamp(megabytes, 256, 4096);
	if (_memoryWatchdogLimitMb.exchange(clamped, std::memory_order_relaxed) != clamped) {
		save();
		notifyChanged();
	}
}

bool Settings::smoothUiAnimations() const {
	return _smoothUiAnimations.load(std::memory_order_relaxed);
}

void Settings::setSmoothUiAnimations(bool enabled) {
	if (_smoothUiAnimations.exchange(enabled, std::memory_order_relaxed) != enabled) {
		save();
		notifyChanged();
	}
}

bool Settings::smoothScrolling() const {
	return _smoothScrolling.load(std::memory_order_relaxed);
}

void Settings::setSmoothScrolling(bool enabled) {
	if (_smoothScrolling.exchange(enabled, std::memory_order_relaxed) != enabled) {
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

QJsonValue Settings::option(const QString &key) const {
	const auto lock = std::lock_guard(_optionsMutex);
	return _options.value(key);
}

void Settings::setOption(const QString &key, const QJsonValue &value) {
	{
		const auto lock = std::lock_guard(_optionsMutex);
		if (_options.value(key) == value) {
			return;
		}
		_options.insert(key, value);
	}
	save();
	notifyChanged();
}

rpl::producer<> Settings::changes() const {
	return _changes.events();
}

void Settings::notifyChanged() {
	_changes.fire({});
}

} // namespace TeleJet
