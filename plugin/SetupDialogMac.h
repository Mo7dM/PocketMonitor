// The Setup dialog on macOS (Windows uses message boxes, see TransmitPlugin.cpp).
#pragma once

#include "pmon/StreamCore.h"

#include <string>

namespace pmon {

// Shows the phone address, or why the server isn't running. Returns when closed.
void showSetupDialog(const StreamCore& core, const std::string& settingsPath);

} // namespace pmon
