/*
This file is part of TeleJet,
a high-performance, security-focused fork of Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/Zulut30/TeleJet/blob/dev/LEGAL
*/
#pragma once

namespace Ui {
class ElasticScroll;
class ScrollArea;
} // namespace Ui

namespace TeleJet {

// Installs lightweight 120Hz critically-damped smooth mouse-wheel scrolling.
// Leaves precision touchpads, modified wheel events (Ctrl/Shift), horizontal
// scrolling, edge overscroll pulls, and programmatic jumps untouched.
void InstallSmoothScroll(not_null<Ui::ElasticScroll*> scroll);
void InstallSmoothScroll(not_null<Ui::ScrollArea*> scroll);

} // namespace TeleJet
