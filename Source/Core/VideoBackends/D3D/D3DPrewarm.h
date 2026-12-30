// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "Common/CommonTypes.h"
#include "VideoBackends/D3D/D3DBase.h"

// Loading the graphics drivers takes seconds on some computers, for example when a laptop's
// second graphics chip is asleep. When a game is about to start, this does it in the background.
namespace DX11::D3D
{
// Does nothing if it was started already.
void StartPrewarm(u32 adapter_index);
// Waits for the background work, and releases everything it loaded.
void EndPrewarm();

struct PrewarmedDevice
{
  ComPtr<IDXGIFactory> factory;
  ComPtr<ID3D11Device> device;
};
// Waits for the background work. The device is null if there is none for this adapter.
PrewarmedDevice GetPrewarmedDevice(u32 adapter_index);
}  // namespace DX11::D3D
