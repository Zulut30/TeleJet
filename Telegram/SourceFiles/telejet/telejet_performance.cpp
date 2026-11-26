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

#include <QtGui/QPixmapCache>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#include <malloc.h>
#elif defined Q_OS_MACOS
#include <mach/mach.h>
#include <malloc/malloc.h>
#elif defined Q_OS_LINUX
#include <fstream>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif // __GLIBC__
#endif // Q_OS_WIN / Q_OS_MACOS / Q_OS_LINUX

namespace TeleJet {
namespace {

constexpr auto kHistorySweepHysteresis = 4;

} // namespace

uint64 CurrentProcessMemoryBytes() {
#ifdef Q_OS_WIN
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
	if (fn) {
		PROCESS_MEMORY_COUNTERS_EX pmc{};
		pmc.cb = sizeof(pmc);
		if (fn(
				GetCurrentProcess(),
				reinterpret_cast<PPROCESS_MEMORY_COUNTERS>(&pmc),
				sizeof(pmc))) {
			return static_cast<uint64>(pmc.WorkingSetSize);
		}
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

void TrimOsMemory() {
	QPixmapCache::clear();
#ifdef Q_OS_WIN
	_heapmin();
	SetProcessWorkingSetSize(
		GetCurrentProcess(),
		static_cast<SIZE_T>(-1),
		static_cast<SIZE_T>(-1));
#elif defined Q_OS_MACOS
	malloc_zone_pressure_relief(nullptr, 0);
#elif defined Q_OS_LINUX && defined __GLIBC__
	malloc_trim(0);
#endif
}

PowerSaving::Flags PowerSavingFlagsForProfile(PerformanceProfile profile) {
	using Flag = PowerSaving::Flag;
	switch (profile) {
	case PerformanceProfile::Ultra:
		return PowerSaving::kAll;
	case PerformanceProfile::Turbo:
		return Flag::kStickersPanel
			| Flag::kStickersChat
			| Flag::kEmojiPanel
			| Flag::kEmojiReactions
			| Flag::kEmojiChat
			| Flag::kChatBackground
			| Flag::kChatSpoiler
			| Flag::kEmojiStatus
			| Flag::kChatEffects;
	case PerformanceProfile::Native:
		return PowerSaving::Flags();
	}
	return PowerSaving::Flags();
}

PerformanceManager::PerformanceManager()
: _backgroundTrimTimer([=] { runBackgroundTrim(); }) {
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
}

void PerformanceManager::recordStartupDuration(crl::time ms) {
	_startupMs = static_cast<int64>(ms);
	LOG(("TeleJet Perf: Cold startup ready in %1 ms (RSS: %2 MB).")
		.arg(_startupMs)
		.arg(CurrentProcessMemoryBytes() / (1024.0 * 1024.0), 0, 'f', 1));
}

int64 PerformanceManager::startupDurationMs() const {
	return _startupMs;
}

void PerformanceManager::applyPerformanceProfile(bool persist) {
	const auto profile = Settings::Instance().performanceProfile();
	const auto flags = PowerSavingFlagsForProfile(profile);
	PowerSaving::Set(flags);
	if (persist) {
		Core::App().saveSettingsDelayed();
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
	const auto loaded = history->owner().histories().loadedHistoriesCount();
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

void PerformanceManager::runBackgroundTrim() {
	if (!Settings::Instance().backgroundMemoryTrim()) {
		return;
	}
	const auto hidden = allWindowsHiddenOrMinimized();
	const auto result = trimNow(hidden);
	const auto beforeMb = result.beforeBytes / (1024.0 * 1024.0);
	const auto afterMb = result.afterBytes / (1024.0 * 1024.0);
	LOG(("TeleJet Perf: Background trim (%1): %2 MB -> %3 MB, unloaded %4 histories, %5 heavy views.")
		.arg(hidden ? u"hidden"_q : u"inactive"_q)
		.arg(beforeMb, 0, 'f', 1)
		.arg(afterMb, 0, 'f', 1)
		.arg(result.unloadedHistories)
		.arg(result.unloadedHeavyViews));
}

MemoryStats PerformanceManager::collectStats() const {
	auto stats = MemoryStats{
		.residentBytes = CurrentProcessMemoryBytes(),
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

TrimResult PerformanceManager::trimNow(bool unloadHeavyViews) {
	auto result = TrimResult{
		.beforeBytes = CurrentProcessMemoryBytes(),
	};
	const auto &settings = Settings::Instance();
	if (Core::App().domain().started()) {
		if (settings.autoUnloadInactiveHistories()) {
			result.unloadedHistories = sweepInactiveHistories(
				settings.maxCachedHistories());
		}
		if (unloadHeavyViews) {
			for (const auto &account : Core::App().domain().orderedAccounts()) {
				if (!account->sessionExists()) {
					continue;
				}
				result.unloadedHeavyViews
					+= account->session().data().unloadAllHeavyViewParts();
			}
		}
	}
	TrimOsMemory();
	result.afterBytes = CurrentProcessMemoryBytes();
	return result;
}

} // namespace TeleJet
