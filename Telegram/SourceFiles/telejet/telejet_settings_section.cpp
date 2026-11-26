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
	return QString::number(bytes / (1024.0 * 1024.0), 'f', 1) + u" MB"_q;
}

[[nodiscard]] QString PreloadPagesLabel(int pages) {
	if (pages <= 0) {
		return u"0 (Viewport only)"_q;
	} else if (pages == 1) {
		return u"1 page (Balanced)"_q;
	}
	return u"2 pages (Default)"_q;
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
		.label = settings.performanceProfileValue(
		) | rpl::map(ProfileLabel),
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
		},
	});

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
				return FormatMemoryMb(s.residentBytes);
			}))
			: rpl::single(QString()),
		.keywords = { u"ram"_q, u"memory"_q, u"usage"_q, u"telejet"_q },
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
		.keywords = { u"cache"_q, u"chats"_q, u"views"_q, u"memory"_q },
	});

	builder.addButton({
		.id = u"telejet/startup"_q,
		.title = tr::lng_telejet_startup_time(),
		.st = &st::settingsButtonNoIcon,
		.label = statsVar
			? (statsVar->value() | rpl::map([](const TeleJet::MemoryStats &s) {
				return (s.startupMs > 0)
					? u"%1 ms"_q.arg(s.startupMs)
					: u"—"_q;
			}))
			: rpl::single(QString()),
		.keywords = { u"startup"_q, u"boot"_q, u"launch"_q, u"speed"_q },
	});

	builder.addButton({
		.id = u"telejet/trim-now"_q,
		.title = tr::lng_telejet_trim_now(),
		.st = &st::settingsButtonLightNoIcon,
		.onClick = [=] {
			const auto res = Core::App().teleJetPerformance().trimNow(true);
			if (statsVar) {
				*statsVar = Core::App().teleJetPerformance().collectStats();
			}
			if (controller) {
				const auto freedMb = (res.beforeBytes > res.afterBytes)
					? ((res.beforeBytes - res.afterBytes) / (1024.0 * 1024.0))
					: 0.0;
				controller->window().showToast(
					u"RAM: %1 → %2 (-%3 MB) | Unloaded %4 chats, %5 views"_q
						.arg(FormatMemoryMb(res.beforeBytes))
						.arg(FormatMemoryMb(res.afterBytes))
						.arg(freedMb, 0, 'f', 1)
						.arg(res.unloadedHistories)
						.arg(res.unloadedHeavyViews));
			}
		},
		.keywords = { u"trim"_q, u"clean"_q, u"optimize"_q, u"ram"_q, u"memory"_q },
	});

	const auto bgTrim = builder.addButton({
		.id = u"telejet/bg-trim"_q,
		.title = tr::lng_telejet_bg_trim(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.backgroundMemoryTrim())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().backgroundMemoryTrim();
			})),
		.keywords = { u"background"_q, u"trim"_q, u"ram"_q, u"minimize"_q },
	});
	if (bgTrim) {
		bgTrim->toggledChanges(
		) | rpl::on_next([](bool checked) {
			TeleJet::Settings::Instance().setBackgroundMemoryTrim(checked);
		}, bgTrim->lifetime());
	}

	const auto lruBtn = builder.addButton({
		.id = u"telejet/lru-histories"_q,
		.title = tr::lng_telejet_lru_histories(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.autoUnloadInactiveHistories())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().autoUnloadInactiveHistories();
			})),
		.keywords = { u"unload"_q, u"lru"_q, u"history"_q, u"ram"_q },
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
		.label = rpl::single(PreloadPagesLabel(settings.preloadPages()))
			| rpl::then(settings.changes() | rpl::map([] {
				return PreloadPagesLabel(
					TeleJet::Settings::Instance().preloadPages());
			})),
		.onClick = [] {
			auto &s = TeleJet::Settings::Instance();
			s.setPreloadPages((s.preloadPages() + 1) % 3);
		},
		.keywords = { u"preload"_q, u"pages"_q, u"media"_q, u"scroll"_q },
	});

	const auto deferBtn = builder.addButton({
		.id = u"telejet/defer-startup"_q,
		.title = tr::lng_telejet_defer_startup(),
		.st = &st::settingsButtonNoIcon,
		.toggled = rpl::single(settings.deferStartupMaintenance())
			| rpl::then(settings.changes() | rpl::map([] {
				return TeleJet::Settings::Instance().deferStartupMaintenance();
			})),
		.keywords = { u"startup"_q, u"defer"_q, u"fast"_q, u"boot"_q },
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
		.keywords = { u"sponsored"_q, u"ads"_q, u"clean"_q, u"focus"_q },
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
		.keywords = { u"stories"_q, u"focus"_q, u"clean"_q, u"hide"_q, u"business"_q },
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
		.keywords = { u"ghost"_q, u"privacy"_q, u"invisible"_q, u"stealth"_q },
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
			.keywords = { u"ghost"_q, u"read"_q, u"receipt"_q },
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
			.keywords = { u"ghost"_q, u"typing"_q, u"recording"_q },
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
			.keywords = { u"ghost"_q, u"online"_q, u"offline"_q },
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

	const auto versionLabel = u"%1 (base %2)"_q
		.arg(QString::fromLatin1(TeleJet::kVersionStr.data()))
		.arg(QString::fromLatin1(TeleJet::kUpstreamVersionStr.data()));

	builder.addButton({
		.id = u"telejet/version"_q,
		.title = tr::lng_telejet_about_version(),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(versionLabel),
		.keywords = { u"telejet"_q, u"version"_q, u"about"_q },
	});

	if (TeleJet::Settings::Instance().hasEnterprisePolicy()) {
		builder.addButton({
			.id = u"telejet/policy"_q,
			.title = tr::lng_telejet_about_policy_active(),
			.st = &st::settingsButtonNoIcon,
			.label = rpl::single(u"Enforced"_q),
			.keywords = { u"policy"_q, u"enterprise"_q, u"corporate"_q },
		});
	}

	builder.addButton({
		.id = u"telejet/github"_q,
		.title = tr::lng_telejet_about_github(),
		.st = &st::settingsButtonNoIcon,
		.onClick = [] {
			File::OpenUrl(QString::fromLatin1(TeleJet::kRepositoryUrl.data()));
		},
		.keywords = { u"github"_q, u"source"_q, u"open source"_q, u"gpl"_q },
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
