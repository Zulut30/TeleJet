/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "telejet/telejet_settings.h"
#include "ui/power_saving.h"

class History;

namespace TeleJet {

struct MemoryStats {
	uint64 residentBytes = 0;
	uint64 commitBytes = 0;
	int threadCount = 0;
	int loadedHistories = 0;
	int heavyViewParts = 0;
	int64 startupMs = 0;
};

struct TrimResult {
	uint64 beforeBytes = 0;
	uint64 afterBytes = 0;
	uint64 beforeCommitBytes = 0;
	uint64 afterCommitBytes = 0;
	int unloadedHistories = 0;
	int unloadedHeavyViews = 0;
	int clearedChatThemes = 0;
};

void InitEarlyPerformance();
[[nodiscard]] uint64 CurrentProcessMemoryBytes();
[[nodiscard]] uint64 CurrentProcessCommitBytes();
[[nodiscard]] int CurrentProcessThreadCount();
void TrimHeapMemory();
void TrimOsWorkingSet();
void TrimOsMemory();
[[nodiscard]] PowerSaving::Flags PowerSavingFlagsForProfile(
	PerformanceProfile profile,
	bool keepLightUiAnimations = true);

class PerformanceManager final {
public:
	PerformanceManager();
	~PerformanceManager();

	void start();
	void recordStartupDuration(crl::time ms);
	[[nodiscard]] int64 startupDurationMs() const;

	void handleAppActivated();
	void handleAppDeactivated();

	void touchHistory(not_null<History*> history);

	[[nodiscard]] MemoryStats collectStats() const;
	TrimResult trimNow(
		bool unloadHeavyViews = true,
		bool includeOsWorkingSet = true,
		int maxHistoriesOverride = -1,
		bool unloadHistories = true);

private:
	void applyPerformanceProfile(bool persist);
	void runBackgroundTrim();
	void checkMemoryWatchdog();
	int sweepInactiveHistories(int maxKeep);
	int clearAllCachedChatThemes();
	[[nodiscard]] base::flat_set<not_null<History*>> collectProtectedHistories() const;
	[[nodiscard]] bool allWindowsHiddenOrMinimized() const;

	base::Timer _backgroundTrimTimer;
	base::Timer _watchdogTimer;
	base::flat_map<PeerId, crl::time> _historyLastTouched;
	crl::time _lastWatchdogTrim = 0;
	uint64 _watchdogFloorBytes = 0;
	int64 _startupMs = 0;
	bool _started = false;
	rpl::lifetime _lifetime;

};

} // namespace TeleJet
