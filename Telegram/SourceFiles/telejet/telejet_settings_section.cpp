/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#include "telejet/telejet_settings_section.h"

#include "base/timer.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "settings/settings_common_session.h"
#include "telejet/telejet_performance.h"
#include "telejet/telejet_settings.h"
#include "telejet/telejet_version.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Settings {
namespace {

using namespace Builder;

constexpr auto kStatsRefreshInterval = crl::time(2000);

[[nodiscard]] bool IsRussianLanguage() {
	const auto &lang = Lang::GetInstance();
	return lang.id().startsWith(u"ru"_q, Qt::CaseInsensitive)
		|| lang.baseId().startsWith(u"ru"_q, Qt::CaseInsensitive);
}

[[nodiscard]] QString ProfileLabel(TeleJet::PerformanceProfile profile) {
	switch (profile) {
	case TeleJet::PerformanceProfile::Ultra:
		return tr::lng_telejet_perf_profile_ultra(tr::now);
	case TeleJet::PerformanceProfile::Turbo:
		return tr::lng_telejet_perf_profile_turbo(tr::now);
	case TeleJet::PerformanceProfile::Native:
		return tr::lng_telejet_perf_profile_native(tr::now);
	}
	return tr::lng_telejet_perf_profile_turbo(tr::now);
}

[[nodiscard]] QString FormatMemoryMb(uint64 bytes) {
	return QString::number(bytes / (1024.0 * 1024.0), 'f', 1)
		+ (IsRussianLanguage() ? u" МБ"_q : u" MB"_q);
}

[[nodiscard]] QString FormatStartupMs(int64 ms) {
	if (ms <= 0) {
		return u"—"_q;
	}
	return IsRussianLanguage()
		? u"%1 мс"_q.arg(ms)
		: u"%1 ms"_q.arg(ms);
}

[[nodiscard]] QString PreloadPagesLabel(int pages) {
	if (pages <= 0) {
		return tr::lng_telejet_preload_0(tr::now);
	} else if (pages == 1) {
		return tr::lng_telejet_preload_1(tr::now);
	}
	return tr::lng_telejet_preload_2(tr::now);
}

[[nodiscard]] QString FormatVersionLabel() {
	const auto ver = QString::fromLatin1(TeleJet::kVersionStr.data());
	const auto base = QString::fromLatin1(TeleJet::kUpstreamVersionStr.data());
	return IsRussianLanguage()
		? u"%1 (база %2)"_q.arg(ver, base)
		: u"%1 (base %2)"_q.arg(ver, base);
}

void ShowPerformanceProfileBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(tr::lng_telejet_perf_profile());
	auto &settings = TeleJet::Settings::Instance();
	const auto group = std::make_shared<Ui::RadiobuttonGroup>(
		int(settings.performanceProfile()));

	const auto addOption = [&](
			TeleJet::PerformanceProfile profile,
			const QString &label) {
		box->addRow(
			object_ptr<Ui::Radiobutton>(
				box,
				group,
				int(profile),
				label),
			st::boxRowPadding);
	};

	addOption(
		TeleJet::PerformanceProfile::Ultra,
		tr::lng_telejet_perf_profile_ultra(tr::now));
	addOption(
		TeleJet::PerformanceProfile::Turbo,
		tr::lng_telejet_perf_profile_turbo(tr::now));
	addOption(
		TeleJet::PerformanceProfile::Native,
		tr::lng_telejet_perf_profile_native(tr::now));

	box->addButton(tr::lng_settings_save(), [=] {
		const auto selected = static_cast<TeleJet::PerformanceProfile>(
			group->current());
		TeleJet::Settings::Instance().applyProfile(selected);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void BuildPerformanceSection(SectionBuilder &builder) {
	auto &settings = TeleJet::Settings::Instance();
	const auto controller = builder.controller();

	builder.addSubsectionTitle(tr::lng_telejet_perf_section());

	builder.addButton({
		.id = u"telejet/profile"_q,
		.title = tr::lng_telejet_perf_profile(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty)
			| rpl::then(rpl::merge(
				settings.changes(),
				Lang::Updated()))
			| rpl::map([] {
				return ProfileLabel(
					TeleJet::Settings::Instance().performanceProfile());
			}),
		.onClick = [=] {
			if (controller) {
				controller->show(Box(ShowPerformanceProfileBox));
			}
		},
		.keywords = {
			u"telejet"_q,
			u"performance"_q,
			u"profile"_q,
			u"ultra"_q,
			u"turbo"_q,
			u"speed"_q,
			u"fps"_q,
			u"теледжет"_q,
			u"производительность"_q,
			u"профиль"_q,
			u"ультра"_q,
			u"турбо"_q,
			u"скорость"_q,
		},
	});

	const auto smoothAnimBtn = builder.addButton({
		.id = u"telejet/smooth-animations"_q,
		.title = tr::lng_telejet_smooth_animations(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.smoothUiAnimations())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().smoothUiAnimations();
			})),
		.keywords = {
			u"smooth"_q,
			u"animation"_q,
			u"ui"_q,
			u"fluid"_q,
			u"transitions"_q,
			u"плавность"_q,
			u"анимации"_q,
			u"интерфейс"_q,
			u"переходы"_q,
		},
	});
	if (smoothAnimBtn) {
		smoothAnimBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setSmoothUiAnimations(checked);
		}, smoothAnimBtn->lifetime());
	}

	const auto smoothScrollBtn = builder.addButton({
		.id = u"telejet/smooth-scroll"_q,
		.title = tr::lng_telejet_smooth_scroll(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.smoothScrolling())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().smoothScrolling();
			})),
		.keywords = {
			u"scroll"_q,
			u"smooth"_q,
			u"wheel"_q,
			u"120hz"_q,
			u"fluid"_q,
			u"скролл"_q,
			u"прокрутка"_q,
			u"колесико"_q,
			u"плавная"_q,
		},
	});
	if (smoothScrollBtn) {
		smoothScrollBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setSmoothScrolling(checked);
		}, smoothScrollBtn->lifetime());
	}

	builder.addDividerText(tr::lng_telejet_perf_profile_about());
}

void BuildMemorySection(SectionBuilder &builder) {
	auto &settings = TeleJet::Settings::Instance();
	const auto controller = builder.controller();

	builder.addSubsectionTitle(tr::lng_telejet_memory_section());

	const auto statsVar = builder.container()
		? builder.container()->lifetime().make_state<
			rpl::variable<TeleJet::MemoryStats>>(
				Core::App().teleJetPerformance().collectStats())
		: nullptr;

	if (statsVar && builder.container()) {
		const auto timer = builder.container()->lifetime().make_state<
			base::Timer>([=] {
			*statsVar = Core::App().teleJetPerformance().collectStats();
		});
		timer->callEach(kStatsRefreshInterval);
	}

	builder.addButton({
		.id = u"telejet/ram-usage"_q,
		.title = tr::lng_telejet_memory_usage(),
		.st = &st::settingsButtonNoIcon,
		.label = statsVar
			? (statsVar->value() | rpl::map([](const TeleJet::MemoryStats &s) {
				return u"%1 / %2"_q
					.arg(FormatMemoryMb(s.residentBytes))
					.arg(FormatMemoryMb(s.commitBytes));
			}))
			: rpl::single(QString()),
		.keywords = {
			u"ram"_q,
			u"memory"_q,
			u"commit"_q,
			u"usage"_q,
			u"telejet"_q,
			u"озу"_q,
			u"память"_q,
		},
	});

	builder.addButton({
		.id = u"telejet/threads"_q,
		.title = tr::lng_telejet_threads(),
		.st = &st::settingsButtonNoIcon,
		.label = statsVar
			? (statsVar->value() | rpl::map([](const TeleJet::MemoryStats &s) {
				return (s.threadCount > 0)
					? QString::number(s.threadCount)
					: u"—"_q;
			}))
			: rpl::single(QString()),
		.keywords = {
			u"threads"_q,
			u"cpu"_q,
			u"workers"_q,
			u"telejet"_q,
			u"потоки"_q,
			u"процессор"_q,
		},
	});

	builder.addButton({
		.id = u"telejet/caches"_q,
		.title = tr::lng_telejet_memory_caches(),
		.st = &st::settingsButtonNoIcon,
		.label = statsVar
			? (statsVar->value() | rpl::map([](const TeleJet::MemoryStats &s) {
				return u"%1 / %2"_q
					.arg(s.loadedHistories)
					.arg(s.heavyViewParts);
			}))
			: rpl::single(QString()),
		.keywords = {
			u"cache"_q,
			u"chats"_q,
			u"views"_q,
			u"memory"_q,
			u"кэш"_q,
			u"чаты"_q,
			u"память"_q,
		},
	});

	builder.addButton({
		.id = u"telejet/startup"_q,
		.title = tr::lng_telejet_startup_time(),
		.st = &st::settingsButtonNoIcon,
		.label = statsVar
			? (statsVar->value() | rpl::map([](const TeleJet::MemoryStats &s) {
				return FormatStartupMs(s.startupMs);
			}))
			: rpl::single(QString()),
		.keywords = {
			u"startup"_q,
			u"boot"_q,
			u"launch"_q,
			u"speed"_q,
			u"запуск"_q,
			u"старт"_q,
		},
	});

	builder.addButton({
		.id = u"telejet/trim-now"_q,
		.title = tr::lng_telejet_trim_now(),
		.st = &st::settingsButtonLightNoIcon,
		.onClick = [=] {
			const auto res = Core::App().teleJetPerformance().trimNow(true, true);
			if (statsVar) {
				*statsVar = Core::App().teleJetPerformance().collectStats();
			}
			if (controller) {
				const auto text = IsRussianLanguage()
					? u"ОЗУ: %1 → %2 | Commit: %3 → %4 | Выгружено чатов: %5, медиа: %6"_q
					: u"WS: %1 → %2 | Commit: %3 → %4 | Unloaded %5 chats, %6 views"_q;
				controller->window().showToast(
					text
						.arg(FormatMemoryMb(res.beforeBytes))
						.arg(FormatMemoryMb(res.afterBytes))
						.arg(FormatMemoryMb(res.beforeCommitBytes))
						.arg(FormatMemoryMb(res.afterCommitBytes))
						.arg(res.unloadedHistories)
						.arg(res.unloadedHeavyViews));
			}
		},
		.keywords = {
			u"trim"_q,
			u"clean"_q,
			u"optimize"_q,
			u"ram"_q,
			u"memory"_q,
			u"очистить"_q,
			u"оптимизировать"_q,
			u"озу"_q,
			u"память"_q,
		},
	});

	const auto bgTrim = builder.addButton({
		.id = u"telejet/bg-trim"_q,
		.title = tr::lng_telejet_bg_trim(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.backgroundMemoryTrim())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().backgroundMemoryTrim();
			})),
		.keywords = {
			u"background"_q,
			u"trim"_q,
			u"ram"_q,
			u"minimize"_q,
			u"автоочистка"_q,
			u"фон"_q,
			u"озу"_q,
		},
	});
	if (bgTrim) {
		bgTrim->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setBackgroundMemoryTrim(checked);
		}, bgTrim->lifetime());
	}

	const auto limitThreadsBtn = builder.addButton({
		.id = u"telejet/limit-threads"_q,
		.title = tr::lng_telejet_limit_threads(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.limitWorkerThreads())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().limitWorkerThreads();
			})),
		.keywords = {
			u"threads"_q,
			u"cpu"_q,
			u"ffmpeg"_q,
			u"workers"_q,
			u"ram"_q,
			u"потоки"_q,
			u"видео"_q,
			u"ограничить"_q,
		},
	});
	if (limitThreadsBtn) {
		limitThreadsBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setLimitWorkerThreads(checked);
		}, limitThreadsBtn->lifetime());
	}

	const auto watchdogBtn = builder.addButton({
		.id = u"telejet/memory-watchdog"_q,
		.title = tr::lng_telejet_memory_watchdog(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.memoryWatchdog())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().memoryWatchdog();
			})),
		.keywords = {
			u"watchdog"_q,
			u"commit"_q,
			u"ram"_q,
			u"memory"_q,
			u"limit"_q,
			u"лимит"_q,
			u"контроль"_q,
			u"озу"_q,
		},
	});
	if (watchdogBtn) {
		watchdogBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setMemoryWatchdog(checked);
		}, watchdogBtn->lifetime());
	}

	const auto lruBtn = builder.addButton({
		.id = u"telejet/lru-histories"_q,
		.title = tr::lng_telejet_lru_histories(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.autoUnloadInactiveHistories())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().autoUnloadInactiveHistories();
			})),
		.keywords = {
			u"unload"_q,
			u"lru"_q,
			u"history"_q,
			u"ram"_q,
			u"выгрузка"_q,
			u"чаты"_q,
			u"память"_q,
		},
	});
	if (lruBtn) {
		lruBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setAutoUnloadInactiveHistories(checked);
		}, lruBtn->lifetime());
	}

	builder.addButton({
		.id = u"telejet/preload-pages"_q,
		.title = tr::lng_telejet_preload_pages(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty)
			| rpl::then(rpl::merge(
				settings.changes(),
				Lang::Updated()))
			| rpl::map([] {
				return PreloadPagesLabel(
					TeleJet::Settings::Instance().preloadPages());
			}),
		.onClick = [] {
			auto &s = TeleJet::Settings::Instance();
			s.setPreloadPages((s.preloadPages() + 1) % 3);
		},
		.keywords = {
			u"preload"_q,
			u"pages"_q,
			u"media"_q,
			u"scroll"_q,
			u"предзагрузка"_q,
			u"медиа"_q,
		},
	});

	const auto deferBtn = builder.addButton({
		.id = u"telejet/defer-startup"_q,
		.title = tr::lng_telejet_defer_startup(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.deferStartupMaintenance())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().deferStartupMaintenance();
			})),
		.keywords = {
			u"startup"_q,
			u"defer"_q,
			u"fast"_q,
			u"boot"_q,
			u"запуск"_q,
			u"ускоренный"_q,
		},
	});
	if (deferBtn) {
		deferBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setDeferStartupMaintenance(checked);
		}, deferBtn->lifetime());
	}

	const auto adsBtn = builder.addButton({
		.id = u"telejet/hide-sponsored"_q,
		.title = tr::lng_telejet_hide_sponsored(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.disableSponsoredMessages())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().disableSponsoredMessages();
			})),
		.keywords = {
			u"sponsored"_q,
			u"ads"_q,
			u"clean"_q,
			u"focus"_q,
			u"реклама"_q,
			u"спонсорские"_q,
		},
	});
	if (adsBtn) {
		adsBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setDisableSponsoredMessages(checked);
		}, adsBtn->lifetime());
	}

	const auto storiesBtn = builder.addButton({
		.id = u"telejet/hide-stories"_q,
		.title = tr::lng_telejet_hide_stories(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.hideStories())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().hideStories();
			})),
		.keywords = {
			u"stories"_q,
			u"focus"_q,
			u"clean"_q,
			u"hide"_q,
			u"business"_q,
			u"истории"_q,
			u"сторис"_q,
			u"фокус"_q,
		},
	});
	if (storiesBtn) {
		storiesBtn->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setHideStories(checked);
		}, storiesBtn->lifetime());
	}

	builder.addDividerText(tr::lng_telejet_memory_about());
}

void BuildPrivacySection(SectionBuilder &builder) {
	auto &settings = TeleJet::Settings::Instance();

	builder.addSubsectionTitle(tr::lng_telejet_privacy_section());

	const auto ghostMaster = builder.addButton({
		.id = u"telejet/ghost-mode"_q,
		.title = tr::lng_telejet_ghost_mode(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.ghostMode())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().ghostMode();
			})),
		.keywords = {
			u"ghost"_q,
			u"privacy"_q,
			u"invisible"_q,
			u"stealth"_q,
			u"призрак"_q,
			u"невидимка"_q,
			u"приватность"_q,
		},
	});
	if (ghostMaster) {
		ghostMaster->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setGhostMode(checked);
		}, ghostMaster->lifetime());
	}

	auto ghostShown = rpl::single(settings.ghostMode())
		| rpl::then(settings.changes() | rpl::map([] {
			return TeleJet::Settings::Instance().ghostMode();
		}));

	builder.scope([&] {
		const auto noRead = builder.addButton({
			.id = u"telejet/ghost-read"_q,
			.title = tr::lng_telejet_ghost_no_read(),
			.st = &st::settingsButtonNoIcon,
			.toggled = rpl::single(settings.ghostDontSendReadFlag())
				| rpl::then(settings.changes() | rpl::map([] {
					return TeleJet::Settings::Instance().ghostDontSendReadFlag();
				})),
			.keywords = {
				u"ghost"_q,
				u"read"_q,
				u"receipt"_q,
				u"прочтение"_q,
				u"призрак"_q,
			},
		});
		if (noRead) {
			noRead->toggledChanges(
			) | rpl::on_next([](bool checked) {
				TeleJet::Settings::Instance().setGhostDontSendRead(checked);
			}, noRead->lifetime());
		}

		const auto noTyping = builder.addButton({
			.id = u"telejet/ghost-typing"_q,
			.title = tr::lng_telejet_ghost_no_typing(),
			.st = &st::settingsButtonNoIcon,
			.toggled = rpl::single(settings.ghostDontSendTypingFlag())
				| rpl::then(settings.changes() | rpl::map([] {
					return TeleJet::Settings::Instance().ghostDontSendTypingFlag();
				})),
			.keywords = {
				u"ghost"_q,
				u"typing"_q,
				u"recording"_q,
				u"набор"_q,
				u"печатает"_q,
				u"запись"_q,
			},
		});
		if (noTyping) {
			noTyping->toggledChanges(
			) | rpl::on_next([](bool checked) {
				TeleJet::Settings::Instance().setGhostDontSendTyping(checked);
			}, noTyping->lifetime());
		}

		const auto noOnline = builder.addButton({
			.id = u"telejet/ghost-online"_q,
			.title = tr::lng_telejet_ghost_no_online(),
			.st = &st::settingsButtonNoIcon,
			.toggled = rpl::single(settings.ghostDontSendOnlineFlag())
				| rpl::then(settings.changes() | rpl::map([] {
					return TeleJet::Settings::Instance().ghostDontSendOnlineFlag();
				})),
			.keywords = {
				u"ghost"_q,
				u"online"_q,
				u"offline"_q,
				u"онлайн"_q,
				u"в сети"_q,
			},
		});
		if (noOnline) {
			noOnline->toggledChanges(
			) | rpl::on_next([](bool checked) {
				TeleJet::Settings::Instance().setGhostDontSendOnline(checked);
			}, noOnline->lifetime());
		}
	}, std::move(ghostShown));

	builder.addDividerText(tr::lng_telejet_ghost_about());
}

void BuildAboutSection(SectionBuilder &builder) {
	builder.addSubsectionTitle(tr::lng_telejet_about_section());

	builder.addButton({
		.id = u"telejet/version"_q,
		.title = tr::lng_telejet_about_version(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty)
			| rpl::then(Lang::Updated())
			| rpl::map([] { return FormatVersionLabel(); }),
		.keywords = {
			u"telejet"_q,
			u"version"_q,
			u"about"_q,
			u"версия"_q,
			u"теледжет"_q,
		},
	});

	if (TeleJet::Settings::Instance().hasEnterprisePolicy()) {
		builder.addButton({
			.id = u"telejet/policy"_q,
			.title = tr::lng_telejet_about_policy_active(),
			.st = &st::settingsButtonNoIcon,
			.label = tr::lng_telejet_policy_enforced(),
			.keywords = {
				u"policy"_q,
				u"enterprise"_q,
				u"corporate"_q,
				u"политика"_q,
				u"корпоративная"_q,
			},
		});
	}

	builder.addButton({
		.id = u"telejet/github"_q,
		.title = tr::lng_telejet_about_github(),
		.st = &st::settingsButtonNoIcon,
		.onClick = [] {
			File::OpenUrl(QString::fromLatin1(TeleJet::kRepositoryUrl.data()));
		},
		.keywords = {
			u"github"_q,
			u"source"_q,
			u"open source"_q,
			u"gpl"_q,
			u"исходный код"_q,
		},
	});

	builder.addSkip();
}

class TeleJetSection final : public Section<TeleJetSection> {
public:
	TeleJetSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;

private:
	void setupContent();

};

const auto kMeta = BuildHelper({
	.id = TeleJetSection::Id(),
	.parentId = MainId(),
	.title = &tr::lng_telejet_settings_title,
	.icon = &st::menuIconPowerUsage,
}, [](SectionBuilder &builder) {
	BuildPerformanceSection(builder);
	BuildMemorySection(builder);
	BuildPrivacySection(builder);
	BuildAboutSection(builder);
});

TeleJetSection::TeleJetSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> TeleJetSection::title() {
	return tr::lng_telejet_settings_title();
}

void TeleJetSection::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

} // namespace

Type TeleJetId() {
	return TeleJetSection::Id();
}

} // namespace Settings
