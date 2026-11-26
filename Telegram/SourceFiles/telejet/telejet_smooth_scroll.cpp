/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#include "telejet/telejet_smooth_scroll.h"

#include "base/event_filter.h"
#include "telejet/telejet_settings.h"
#include "ui/effects/animations.h"
#include "ui/ui_utility.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/scroll_area.h"

#include <QtGui/QWheelEvent>
#include <algorithm>
#include <cmath>

namespace TeleJet {
namespace {

// Critically-damped exponential time constant:
// ~20% movement on first 8ms frame (zero perceived lag), ~95% settled in ~108ms.
constexpr auto kSmoothTimeConstantMs = 36.0;
constexpr auto kStopThresholdPx = 0.75;
constexpr auto kHistoryPrependTolerancePx = 64;

struct Adapter {
	Fn<int()> scrollTop;
	Fn<int()> scrollTopMax;
	Fn<void(int)> scrollToY;
};

class SmoothScrollController final {
public:
	explicit SmoothScrollController(Adapter adapter)
	: _adapter(std::move(adapter))
	, _animation([=](crl::time now) { step(now); }) {
	}

	[[nodiscard]] bool handleWheel(not_null<QWheelEvent*> e) {
		if (!Settings::Instance().smoothScrolling() || anim::Disabled()) {
			_animation.stop();
			return false;
		}
		if (e->modifiers() != Qt::NoModifier) {
			_animation.stop();
			return false;
		}
		// Keep precision touchpads & macOS momentum streams 100% native.
		if (e->phase() != Qt::NoScrollPhase || !e->pixelDelta().isNull()) {
			_animation.stop();
			return false;
		}
		const auto deltaF = Ui::ScrollDeltaF(e, false);
		const auto deltaY = -deltaF.y();
		if (deltaY == 0.0 || std::abs(deltaF.x()) >= std::abs(deltaY)) {
			return false;
		}

		const auto actualTop = _adapter.scrollTop();
		const auto maxTop = _adapter.scrollTopMax();
		if (maxTop <= 0) {
			_animation.stop();
			return false;
		}
		// Never interfere with active overscroll stretch (Stories / Next channel).
		if (actualTop < 0 || actualTop > maxTop) {
			_animation.stop();
			return false;
		}
		// Pass edge pulls straight through so pull-to-Stories & pull-to-next-channel work.
		if ((deltaY < 0.0 && actualTop <= 0 && (!_animation.animating() || _targetY <= 0.0))
			|| (deltaY > 0.0 && actualTop >= maxTop && (!_animation.animating() || _targetY >= double(maxTop)))) {
			_animation.stop();
			return false;
		}

		const auto now = crl::now();
		if (!_animation.animating()) {
			_currentY = double(actualTop);
			_targetY = double(actualTop);
			_lastAppliedY = actualTop;
			_lastMaxY = maxTop;
			// Seed one frame back so the immediate tick moves on frame 0 without waiting.
			_lastTick = now - 8;
		} else {
			reconcileExternalShift(actualTop, maxTop);
			// Instant direction reversal without fighting stale momentum.
			if ((deltaY > 0.0 && _targetY < _currentY)
				|| (deltaY < 0.0 && _targetY > _currentY)) {
				_targetY = _currentY;
			}
		}

		_targetY = std::clamp(_targetY + deltaY, 0.0, double(maxTop));
		if (std::abs(_targetY - _currentY) < 0.5) {
			e->accept();
			return true;
		}

		if (!_animation.animating()) {
			_animation.start();
		}
		e->accept();
		return true;
	}

private:
	bool reconcileExternalShift(int actualTop, int maxTop) {
		if (_lastAppliedY >= 0 && actualTop != _lastAppliedY) {
			const auto dTop = actualTop - _lastAppliedY;
			const auto dMax = (_lastMaxY >= 0) ? (maxTop - _lastMaxY) : 0;
			// Detect seamless top history prepend while scrolling upward.
			if (dMax > 0
				&& dTop > 0
				&& std::abs(dTop - dMax) <= kHistoryPrependTolerancePx) {
				_currentY = std::clamp(_currentY + double(dTop), 0.0, double(maxTop));
				_targetY = std::clamp(_targetY + double(dTop), 0.0, double(maxTop));
				_lastAppliedY = actualTop;
				_lastMaxY = maxTop;
				return true;
			}
			// External jump (scrollbar drag, reply jump, chat switch): yield immediately.
			_currentY = double(actualTop);
			_targetY = double(actualTop);
			_lastAppliedY = actualTop;
			_lastMaxY = maxTop;
			_animation.stop();
			return false;
		}
		_lastMaxY = maxTop;
		return true;
	}

	void step(crl::time now) {
		if (_applying) {
			return;
		}
		const auto actualTop = _adapter.scrollTop();
		const auto maxTop = _adapter.scrollTopMax();
		if (maxTop <= 0 || actualTop < 0 || actualTop > maxTop) {
			_animation.stop();
			return;
		}
		if (!reconcileExternalShift(actualTop, maxTop)) {
			return;
		}

		_targetY = std::clamp(_targetY, 0.0, double(maxTop));
		const auto dt = std::clamp(int(now - _lastTick), 1, 50);
		_lastTick = now;

		const auto alpha = 1.0 - std::exp(-double(dt) / kSmoothTimeConstantMs);
		_currentY += (_targetY - _currentY) * alpha;

		if (std::abs(_targetY - _currentY) < kStopThresholdPx) {
			_currentY = _targetY;
			_animation.stop();
		}

		const auto nextY = std::clamp(int(std::lround(_currentY)), 0, maxTop);
		if (nextY != actualTop) {
			_applying = true;
			const auto guard = gsl::finally([&] { _applying = false; });
			_adapter.scrollToY(nextY);
			_lastAppliedY = _adapter.scrollTop();
			_lastMaxY = _adapter.scrollTopMax();
		}
	}

	Adapter _adapter;
	Ui::Animations::Basic _animation;
	float64 _currentY = 0.0;
	float64 _targetY = 0.0;
	crl::time _lastTick = 0;
	int _lastAppliedY = -1;
	int _lastMaxY = -1;
	bool _applying = false;

};

[[nodiscard]] not_null<SmoothScrollController*> CreateForElastic(
		not_null<Ui::ElasticScroll*> scroll) {
	return scroll->lifetime().make_state<SmoothScrollController>(Adapter{
		.scrollTop = [=] { return scroll->scrollTop(); },
		.scrollTopMax = [=] { return scroll->scrollTopMax(); },
		.scrollToY = [=](int y) { scroll->scrollToY(y); },
	});
}

} // namespace

void InstallSmoothScroll(not_null<Ui::ElasticScroll*> scroll) {
	const auto controller = CreateForElastic(scroll);
	base::install_event_filter(scroll, [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Wheel) {
			const auto wheel = static_cast<QWheelEvent*>(e.get());
			if (controller->handleWheel(wheel)) {
				return base::EventFilterResult::Cancel;
			}
		}
		return base::EventFilterResult::Continue;
	}, scroll->lifetime());
}

void InstallSmoothScroll(not_null<Ui::ScrollArea*> scroll) {
	const auto controller = scroll->lifetime().make_state<SmoothScrollController>(Adapter{
		.scrollTop = [=] { return scroll->scrollTop(); },
		.scrollTopMax = [=] { return scroll->scrollTopMax(); },
		.scrollToY = [=](int y) { scroll->scrollToY(y); },
	});
	base::install_event_filter(scroll->viewport(), [=](not_null<QEvent*> e) {
		if (e->type() == QEvent::Wheel) {
			const auto wheel = static_cast<QWheelEvent*>(e.get());
			if (controller->handleWheel(wheel)) {
				return base::EventFilterResult::Cancel;
			}
		}
		return base::EventFilterResult::Continue;
	}, scroll->lifetime());
}

} // namespace TeleJet
