/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <atomic>
#include <mutex>

namespace TeleJet {

enum class PerformanceProfile : int {
	Ultra = 0,   // Maximum speed & minimal RAM/CPU (all heavy animations off, aggressive trimming)
	Turbo = 1,   // Default: balanced high speed (heavy GPU/CPU drains off, smart trimming)
	Native = 2,  // Full Telegram visuals + background RAM trim & deferred startup
};

class Settings final {
public:
	[[nodiscard]] static Settings &Instance();

	void load();
	void save() const;

	void applyProfile(PerformanceProfile profile);
	[[nodiscard]] PerformanceProfile performanceProfile() const;
	[[nodiscard]] rpl::producer<PerformanceProfile> performanceProfileValue() const;

	// Performance engine controls
	[[nodiscard]] bool backgroundMemoryTrim() const;
	void setBackgroundMemoryTrim(bool enabled);

	[[nodiscard]] int backgroundTrimDelaySec() const;
	void setBackgroundTrimDelaySec(int seconds);

	[[nodiscard]] bool autoUnloadInactiveHistories() const;
	void setAutoUnloadInactiveHistories(bool enabled);

	[[nodiscard]] int maxCachedHistories() const;
	void setMaxCachedHistories(int count);

	[[nodiscard]] int preloadPages() const;
	void setPreloadPages(int pages);

	[[nodiscard]] bool deferStartupMaintenance() const;
	void setDeferStartupMaintenance(bool enabled);

	[[nodiscard]] bool disableSponsoredMessages() const;
	void setDisableSponsoredMessages(bool enabled);

	[[nodiscard]] bool hideStories() const;
	void setHideStories(bool enabled);

	// Performance 2.0: Thread pool, FFmpeg & Active Commit Watchdog controls
	[[nodiscard]] bool limitWorkerThreads() const;
	void setLimitWorkerThreads(bool enabled);
	[[nodiscard]] int maxWorkerThreads() const;
	[[nodiscard]] int maxMtpFileThreads() const;
	[[nodiscard]] int maxFfmpegThreads() const;
	[[nodiscard]] int maxClipWorkers() const;
	[[nodiscard]] int pixmapCacheLimitKb() const;

	[[nodiscard]] bool memoryWatchdog() const;
	void setMemoryWatchdog(bool enabled);
	[[nodiscard]] int memoryWatchdogLimitMb() const;
	void setMemoryWatchdogLimitMb(int megabytes);

	// Fluidity & UI polish controls
	[[nodiscard]] bool smoothUiAnimations() const;
	void setSmoothUiAnimations(bool enabled);
	[[nodiscard]] bool smoothScrolling() const;
	void setSmoothScrolling(bool enabled);

	// Privacy & Ghost Mode controls
	[[nodiscard]] bool ghostMode() const;
	void setGhostMode(bool enabled);

	[[nodiscard]] bool ghostDontSendRead() const;
	[[nodiscard]] bool ghostDontSendReadFlag() const;
	void setGhostDontSendRead(bool enabled);

	[[nodiscard]] bool ghostDontSendTyping() const;
	[[nodiscard]] bool ghostDontSendTypingFlag() const;
	void setGhostDontSendTyping(bool enabled);

	[[nodiscard]] bool ghostDontSendOnline() const;
	[[nodiscard]] bool ghostDontSendOnlineFlag() const;
	void setGhostDontSendOnline(bool enabled);

	// Enterprise policy indicator (true when telejet_policy.json overrides settings)
	[[nodiscard]] bool hasEnterprisePolicy() const;

	// Feature settings declared with TeleJet::Option (telejet_option.h), so
	// new features don't add members to this widely included header.
	// option() is safe on any thread, setOption() belongs to the main one.
	[[nodiscard]] QJsonValue option(const QString &key) const;
	void setOption(const QString &key, const QJsonValue &value);

	[[nodiscard]] rpl::producer<> changes() const;

private:
	Settings();
	void loadFromFile(const QString &path, bool isPolicy);
	[[nodiscard]] QString settingsFilePath() const;
	[[nodiscard]] QString policyFilePath() const;
	void notifyChanged();

	rpl::variable<PerformanceProfile> _profile = PerformanceProfile::Turbo;
	std::atomic<PerformanceProfile> _profileAtomic = PerformanceProfile::Turbo;

	std::atomic<bool> _backgroundMemoryTrim = true;
	std::atomic<int> _backgroundTrimDelaySec = 30;
	std::atomic<bool> _autoUnloadInactiveHistories = true;
	std::atomic<int> _maxCachedHistories = 16;
	std::atomic<int> _preloadPages = 1;
	std::atomic<bool> _deferStartupMaintenance = true;
	std::atomic<bool> _disableSponsoredMessages = true;
	std::atomic<bool> _hideStories = false;

	std::atomic<bool> _limitWorkerThreads = true;
	std::atomic<bool> _memoryWatchdog = true;
	std::atomic<int> _memoryWatchdogLimitMb = 700;

	std::atomic<bool> _smoothUiAnimations = true;
	std::atomic<bool> _smoothScrolling = true;

	std::atomic<bool> _ghostMode = false;
	std::atomic<bool> _ghostDontSendRead = true;
	std::atomic<bool> _ghostDontSendTyping = true;
	std::atomic<bool> _ghostDontSendOnline = true;

	bool _loaded = false;
	bool _hasEnterprisePolicy = false;

	// Every key read from the settings files, feature options included.
	mutable std::mutex _optionsMutex;
	QJsonObject _options;

	rpl::event_stream<> _changes;

};

} // namespace TeleJet
