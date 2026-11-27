/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#include "telejet/telejet_performance.h"

#include "core/application.h"
#include "data/data_histories.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QThreadPool>
#include <QtGui/QPixmapCache>
#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <malloc.h>
#include <concrt.h>
#elif defined Q_OS_MACOS
#include <mach/mach.h>
#include <malloc/malloc.h>
#elif defined Q_OS_LINUX
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif // __GLIBC__
#endif // Q_OS_WIN / Q_OS_MACOS / Q_OS_LINUX

namespace TeleJet {
namespace {

constexpr auto kHistorySweepHysteresis = 4;
constexpr auto kWatchdogIntervalMs = crl::time(30000);
constexpr auto kWatchdogCooldownMs = crl::time(60000);
constexpr auto kWatchdogRegrowBytes = uint64(128) * 1024 * 1024;
constexpr auto kBackgroundTrimRecheckMs = crl::time(60000);

// Histories the user opened that still hold loaded message blocks. Chats only
// shown in the chats list hold just their last message and are not counted.
[[nodiscard]] int CountLoadedTouchedHistories(
		not_null<Data::Session*> owner,
		const base::flat_map<PeerId, crl::time> &touched) {
	auto result = 0;
	for (const auto &[peerId, time] : touched) {
		if (const auto history = owner->historyLoaded(peerId)) {
			if (!history->blocks.empty()) {
				++result;
			}
		}
	}
	return result;
}

#ifdef Q_OS_WIN
bool QueryWinProcessMemory(PROCESS_MEMORY_COUNTERS_EX &pmc) {
	using GetProcessMemoryInfoFn = BOOL (WINAPI *)(
		HANDLE,
		PPROCESS_MEMORY_COUNTERS,
		DWORD);
	static const auto fn = []() -> GetProcessMemoryInfoFn {
		if (const auto kernel32 = GetModuleHandleW(L"kernel32.dll")) {
			if (const auto proc = GetProcAddress(
					kernel32,
					"K32GetProcessMemoryInfo")) {
				return reinterpret_cast<GetProcessMemoryInfoFn>(proc);
			}
		}
		return nullptr;
	}();
	if (!fn) {
		return false;
	}
	pmc = PROCESS_MEMORY_COUNTERS_EX{};
	pmc.cb = sizeof(pmc);
	return fn(
		GetCurrentProcess(),
		reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&pmc),
		sizeof(pmc)) != FALSE;
}
#elif defined Q_OS_LINUX
uint64 ReadProcStatusValue(const char *prefix) {
	std::ifstream status("/proc/self/status");
	std::string line;
	const auto prefixLen = std::strlen(prefix);
	while (std::getline(status, line)) {
		if (line.compare(0, prefixLen, prefix) == 0) {
			std::istringstream iss(line.substr(prefixLen));
			uint64 value = 0;
			if (iss >> value) {
				return value;
			}
			break;
		}
	}
	return 0;
}
#endif // Q_OS_WIN / Q_OS_LINUX

} // namespace

void InitEarlyPerformance() {
	auto &settings = Settings::Instance();
	settings.load();

	const auto pixmapLimitKb = settings.pixmapCacheLimitKb();
	QPixmapCache::setCacheLimit(pixmapLimitKb);

	const auto limitThreads = settings.limitWorkerThreads();
	const auto maxWorkers = std::max(settings.maxWorkerThreads(), 2);
	auto concrtApplied = false;

	if (limitThreads) {
		if (const auto pool = QThreadPool::globalInstance()) {
			pool->setMaxThreadCount(maxWorkers);
			pool->setExpiryTimeout(15000);
		}
#ifdef Q_OS_WIN
		try {
			const auto minWorkers = std::min(2, maxWorkers);
			Concurrency::SchedulerPolicy policy(
				3,
				Concurrency::MinConcurrency,
				minWorkers,
				Concurrency::MaxConcurrency,
				maxWorkers,
				Concurrency::ContextPriority,
				THREAD_PRIORITY_BELOW_NORMAL);
			Concurrency::Scheduler::SetDefaultSchedulerPolicy(policy);
			concrtApplied = true;
		} catch (...) {
			concrtApplied = false;
		}
#endif // Q_OS_WIN
	}

	LOG(("TeleJet Perf v2: Early thread/cache policy applied (limit=%1, concrt=%2, workers=%3, mtp=%4, ffmpeg=%5, clip=%6, pixmap=%7 KB, watchdog=%8/%9 MB).")
		.arg(limitThreads ? 1 : 0)
		.arg(concrtApplied ? 1 : 0)
		.arg(maxWorkers)
		.arg(settings.maxMtpFileThreads())
		.arg(settings.maxFfmpegThreads())
		.arg(settings.maxClipWorkers())
		.arg(pixmapLimitKb)
		.arg(settings.memoryWatchdog() ? 1 : 0)
		.arg(settings.memoryWatchdogLimitMb()));
}

uint64 CurrentProcessMemoryBytes() {
#ifdef Q_OS_WIN
	PROCESS_MEMORY_COUNTERS_EX pmc{};
	if (QueryWinProcessMemory(pmc)) {
		return static_cast<uint64>(pmc.WorkingSetSize);
	}
	return 0;
#elif defined Q_OS_MACOS
	task_vm_info_data_t vmInfo{};
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(
			mach_task_self(),
			TASK_VM_INFO,
			reinterpret_cast<task_info_t>(&vmInfo),
			&count) == KERN_SUCCESS) {
		return static_cast<uint64>(vmInfo.phys_footprint);
	}
	return 0;
#elif defined Q_OS_LINUX
	std::ifstream statm("/proc/self/statm");
	uint64 totalPages = 0;
	uint64 residentPages = 0;
	if (statm >> totalPages >> residentPages) {
		const auto pageSize = sysconf(_SC_PAGESIZE);
		if (pageSize > 0) {
			return residentPages * static_cast<uint64>(pageSize);
		}
	}
	return 0;
#else
	return 0;
#endif
}

uint64 CurrentProcessCommitBytes() {
#ifdef Q_OS_WIN
	PROCESS_MEMORY_COUNTERS_EX pmc{};
	if (QueryWinProcessMemory(pmc)) {
		return static_cast<uint64>(pmc.PrivateUsage);
	}
	return 0;
#elif defined Q_OS_MACOS
	task_vm_info_data_t vmInfo{};
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if (task_info(
			mach_task_self(),
			TASK_VM_INFO,
			reinterpret_cast<task_info_t>(&vmInfo),
			&count) == KERN_SUCCESS) {
		return static_cast<uint64>(vmInfo.phys_footprint);
	}
	return 0;
#elif defined Q_OS_LINUX
	const auto rssAnonKb = ReadProcStatusValue("RssAnon:");
	const auto swapKb = ReadProcStatusValue("VmSwap:");
	if (rssAnonKb > 0) {
		return (rssAnonKb + swapKb) * 1024ULL;
	}
	const auto vmDataKb = ReadProcStatusValue("VmData:");
	const auto vmStkKb = ReadProcStatusValue("VmStk:");
	return (vmDataKb + vmStkKb) * 1024ULL;
#else
	return 0;
#endif
}

int CurrentProcessThreadCount() {
#ifdef Q_OS_WIN
	const auto pid = GetCurrentProcessId();
	const auto snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE) {
		return 0;
	}
	auto result = 0;
	PROCESSENTRY32W entry{};
	entry.dwSize = sizeof(entry);
	if (Process32FirstW(snap, &entry)) {
		do {
			if (entry.th32ProcessID == pid) {
				result = static_cast<int>(entry.cntThreads);
				break;
			}
		} while (Process32NextW(snap, &entry));
	}
	CloseHandle(snap);
	return result;
#elif defined Q_OS_MACOS
	thread_act_array_t threads = nullptr;
	mach_msg_type_number_t count = 0;
	if (task_threads(mach_task_self(), &threads, &count) == KERN_SUCCESS) {
		if (threads) {
			for (mach_msg_type_number_t i = 0; i < count; ++i) {
				mach_port_deallocate(mach_task_self(), threads[i]);
			}
			vm_deallocate(
				mach_task_self(),
				reinterpret_cast<vm_address_t>(threads),
				count * sizeof(thread_act_t));
		}
		return static_cast<int>(count);
	}
	return 0;
#elif defined Q_OS_LINUX
	return static_cast<int>(ReadProcStatusValue("Threads:"));
#else
	return 0;
#endif
}

void TrimHeapMemory() {
	QPixmapCache::clear();
#ifdef Q_OS_WIN
	_heapmin();
#elif defined Q_OS_MACOS
	malloc_zone_pressure_relief(nullptr, 0);
#elif defined Q_OS_LINUX && defined __GLIBC__
	malloc_trim(0);
#endif
}

void TrimOsWorkingSet() {
#ifdef Q_OS_WIN
	SetProcessWorkingSetSize(
		GetCurrentProcess(),
		static_cast<SIZE_T>(-1),
		static_cast<SIZE_T>(-1));
#endif
}

void TrimOsMemory() {
	TrimHeapMemory();
	TrimOsWorkingSet();
}

PowerSaving::Flags PowerSavingFlagsForProfile(
		PerformanceProfile profile,
		bool keepLightUiAnimations) {
	using Flag = PowerSaving::Flag;
	auto flags = PowerSaving::Flags();
	switch (profile) {
	case PerformanceProfile::Ultra:
		// Disable all heavy GPU/CPU drains (video stickers, video emoji,
		// animated backgrounds, spoilers, fullscreen effects, call fx),
		// while preserving lightweight 120Hz UI transitions when enabled.
		flags = PowerSaving::kAll & ~Flag::kAnimations;
		break;
	case PerformanceProfile::Turbo:
		// Disable heavy continuous background loops while keeping UI
		// animations and lightweight one-shot reaction pops smooth.
		flags = Flag::kStickersPanel
			| Flag::kStickersChat
			| Flag::kEmojiPanel
			| Flag::kEmojiChat
			| Flag::kChatBackground
			| Flag::kChatSpoiler
			| Flag::kEmojiStatus
			| Flag::kChatEffects;
		break;
	case PerformanceProfile::Native:
		flags = PowerSaving::Flags();
		break;
	}
	if (!keepLightUiAnimations) {
		flags |= Flag::kAnimations;
	}
	return flags;
}

PerformanceManager::PerformanceManager()
: _backgroundTrimTimer([=] { runBackgroundTrim(); })
, _watchdogTimer([=] { checkMemoryWatchdog(); }) {
}

PerformanceManager::~PerformanceManager() = default;

void PerformanceManager::start() {
	if (_started) {
		return;
	}
	_started = true;
	auto &settings = Settings::Instance();
	settings.load();

	applyPerformanceProfile(false);

	settings.performanceProfileValue(
	) | rpl::skip(1) | rpl::on_next([=](PerformanceProfile) {
		applyPerformanceProfile(true);
	}, _lifetime);

	// React live when user toggles lightweight UI animations or thread/cache settings.
	settings.changes(
	) | rpl::on_next([=] {
		applyPerformanceProfile(false);
	}, _lifetime);

	_watchdogTimer.callEach(kWatchdogIntervalMs);
}

void PerformanceManager::recordStartupDuration(crl::time ms) {
	_startupMs = static_cast<int64>(ms);
	LOG(("TeleJet Perf: Cold startup ready in %1 ms (WS: %2 MB, Commit: %3 MB, Threads: %4).")
		.arg(_startupMs)
		.arg(CurrentProcessMemoryBytes() / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(CurrentProcessCommitBytes() / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(CurrentProcessThreadCount()));
}

int64 PerformanceManager::startupDurationMs() const {
	return _startupMs;
}

void PerformanceManager::applyPerformanceProfile(bool persist) {
	const auto &settings = Settings::Instance();
	const auto profile = settings.performanceProfile();
	const auto flags = PowerSavingFlagsForProfile(
		profile,
		settings.smoothUiAnimations());
	if (PowerSaving::Current() != flags) {
		PowerSaving::Set(flags);
		if (persist) {
			Core::App().saveSettingsDelayed();
		}
	} else if (persist) {
		Core::App().saveSettingsDelayed();
	}

	QPixmapCache::setCacheLimit(settings.pixmapCacheLimitKb());
	if (const auto pool = QThreadPool::globalInstance()) {
		pool->setMaxThreadCount(std::max(settings.maxWorkerThreads(), 2));
	}
}

void PerformanceManager::handleAppActivated() {
	_backgroundTrimTimer.cancel();
}

void PerformanceManager::handleAppDeactivated() {
	const auto &settings = Settings::Instance();
	if (!settings.backgroundMemoryTrim()) {
		return;
	}
	const auto delayMs = crl::time(settings.backgroundTrimDelaySec()) * 1000;
	_backgroundTrimTimer.callOnce(delayMs);
}

void PerformanceManager::touchHistory(not_null<History*> history) {
	_historyLastTouched[history->peer->id] = crl::now();

	const auto &settings = Settings::Instance();
	if (!settings.autoUnloadInactiveHistories()) {
		return;
	}
	const auto maxKeep = settings.maxCachedHistories();
	const auto loaded = CountLoadedTouchedHistories(
		&history->owner(),
		_historyLastTouched);
	if (loaded > maxKeep + kHistorySweepHysteresis) {
		sweepInactiveHistories(maxKeep);
	}
}

bool PerformanceManager::allWindowsHiddenOrMinimized() const {
	auto anyVisible = false;
	Core::App().enumerateWindows([&](not_null<Window::Controller*> w) {
		const auto widget = w->widget();
		if (widget
			&& widget->isVisible()
			&& !widget->isHidden()
			&& !(widget->windowState() & Qt::WindowMinimized)) {
			anyVisible = true;
		}
	});
	return !anyVisible;
}

base::flat_set<not_null<History*>> PerformanceManager::collectProtectedHistories() const {
	auto keep = base::flat_set<not_null<History*>>();
	Core::App().enumerateWindows([&](not_null<Window::Controller*> w) {
		if (const auto controller = w->sessionController()) {
			if (const auto history = controller->activeChatCurrent().owningHistory()) {
				keep.emplace(history);
				if (const auto from = history->migrateFrom()) {
					keep.emplace(from);
				}
				const auto to = history->migrateToOrMe();
				if (to != history) {
					keep.emplace(to);
				}
			}
		}
	});
	return keep;
}

int PerformanceManager::sweepInactiveHistories(int maxKeep) {
	const auto keep = collectProtectedHistories();
	auto unloaded = 0;
	if (!Core::App().domain().started()) {
		return 0;
	}
	for (const auto &account : Core::App().domain().orderedAccounts()) {
		if (!account->sessionExists()) {
			continue;
		}
		unloaded += account->session().data().histories().unloadInactive(
			keep,
			_historyLastTouched,
			maxKeep);
	}
	return unloaded;
}

int PerformanceManager::clearAllCachedChatThemes() {
	auto cleared = 0;
	Core::App().enumerateWindows([&](not_null<Window::Controller*> w) {
		if (const auto controller = w->sessionController()) {
			controller->clearCachedChatThemes();
			++cleared;
		}
	});
	return cleared;
}

void PerformanceManager::runBackgroundTrim() {
	if (!Settings::Instance().backgroundMemoryTrim()) {
		return;
	}
	// A visible but inactive window frees next to nothing here and only drops
	// caches it is about to paint again, so wait until every window is hidden.
	if (!allWindowsHiddenOrMinimized()) {
		_backgroundTrimTimer.callOnce(kBackgroundTrimRecheckMs);
		return;
	}
	const auto result = trimNow(true, true, 1);
	LOG(("TeleJet Perf: Background trim (%1): WS %2 MB -> %3 MB, Commit %4 MB -> %5 MB, unloaded %6 histories, %7 heavy views.")
		.arg(u"hidden"_q)
		.arg(result.beforeBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.afterBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.beforeCommitBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.afterCommitBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.unloadedHistories)
		.arg(result.unloadedHeavyViews));
}

void PerformanceManager::checkMemoryWatchdog() {
	const auto &settings = Settings::Instance();
	if (!settings.memoryWatchdog()) {
		return;
	}
	const auto now = crl::now();
	if (_lastWatchdogTrim && (now - _lastWatchdogTrim < kWatchdogCooldownMs)) {
		return;
	}
	const auto limitBytes = uint64(settings.memoryWatchdogLimitMb())
		* 1024ULL
		* 1024ULL;
	const auto commitBytes = CurrentProcessCommitBytes();
	if (commitBytes <= limitBytes) {
		_watchdogFloorBytes = 0;
		return;
	}
	// Commit also counts GPU driver memory that no trim can free. After a trim
	// wait until the process grows noticeably past what that trim left behind.
	if (_watchdogFloorBytes
		&& commitBytes < _watchdogFloorBytes + kWatchdogRegrowBytes) {
		return;
	}
	_lastWatchdogTrim = now;
	// Soft C++ heap trim only (no OS working-set drop) for zero-stutter active UX.
	// Chat histories are left alone: unloading them frees almost nothing.
	const auto result = trimNow(false, false, -1, false);
	_watchdogFloorBytes = result.afterCommitBytes;
	LOG(("TeleJet Perf: Watchdog commit trim (limit %1 MB): Commit %2 MB -> %3 MB, WS %4 MB -> %5 MB, unloaded %6 histories.")
		.arg(settings.memoryWatchdogLimitMb())
		.arg(result.beforeCommitBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.afterCommitBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.beforeBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.afterBytes / (1024.0 * 1024.0), 0, 'f', 1)
		.arg(result.unloadedHistories));
}

MemoryStats PerformanceManager::collectStats() const {
	auto stats = MemoryStats{
		.residentBytes = CurrentProcessMemoryBytes(),
		.commitBytes = CurrentProcessCommitBytes(),
		.threadCount = CurrentProcessThreadCount(),
		.startupMs = _startupMs,
	};
	if (Core::App().domain().started()) {
		for (const auto &account : Core::App().domain().orderedAccounts()) {
			if (!account->sessionExists()) {
				continue;
			}
			const auto &data = account->session().data();
			stats.loadedHistories += data.histories().loadedHistoriesCount();
			stats.heavyViewParts += data.heavyViewPartsCount();
		}
	}
	return stats;
}

TrimResult PerformanceManager::trimNow(
		bool unloadHeavyViews,
		bool includeOsWorkingSet,
		int maxHistoriesOverride,
		bool unloadHistories) {
	auto result = TrimResult{
		.beforeBytes = CurrentProcessMemoryBytes(),
		.beforeCommitBytes = CurrentProcessCommitBytes(),
	};
	const auto &settings = Settings::Instance();
	if (Core::App().domain().started()) {
		if (unloadHistories
			&& (settings.autoUnloadInactiveHistories()
				|| maxHistoriesOverride >= 0)) {
			const auto maxKeep = (maxHistoriesOverride >= 0)
				? maxHistoriesOverride
				: settings.maxCachedHistories();
			result.unloadedHistories = sweepInactiveHistories(maxKeep);
		}
		for (const auto &account : Core::App().domain().orderedAccounts()) {
			if (!account->sessionExists()) {
				continue;
			}
			auto &data = account->session().data();
			if (unloadHeavyViews) {
				result.unloadedHeavyViews += data.unloadAllHeavyViewParts();
			}
			data.purgeScheduledCaches();
		}
	}
	result.clearedChatThemes = clearAllCachedChatThemes();
	TrimHeapMemory();
	if (includeOsWorkingSet) {
		TrimOsWorkingSet();
	}
	result.afterBytes = CurrentProcessMemoryBytes();
	result.afterCommitBytes = CurrentProcessCommitBytes();
	return result;
}

} // namespace TeleJet
