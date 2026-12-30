// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <map>
#include <optional>
#include <string_view>
#include <vector>

#include "Common/CommonTypes.h"
#include "Common/Crypto/SHA1.h"
#include "Common/LinearDiskCache.h"
#include "VideoCommon/AbstractShader.h"

namespace DX11
{
// Keeps the compiled versions of Dolphin's own shaders (for copying, scaling and so on), which are
// needed every time a game starts. The shaders of games have their own cache.
//
// Only one of these can exist at a time. It's used by the thread that created it, while it exists.
class UtilityShaderCache
{
public:
  UtilityShaderCache();
  ~UtilityShaderCache();
  UtilityShaderCache(const UtilityShaderCache&) = delete;
  UtilityShaderCache& operator=(const UtilityShaderCache&) = delete;

  // Null if this thread isn't using a cache.
  static UtilityShaderCache* GetForThisThread();

  using Key = Common::SHA1::Digest;
  static Key GetKey(ShaderStage stage, std::string_view source);
  std::optional<AbstractShader::BinaryData> Find(const Key& key);
  void Add(const Key& key, const AbstractShader::BinaryData& binary);

private:
  class Reader;

  std::map<Key, AbstractShader::BinaryData> m_shaders;
  Common::LinearDiskCache<Key, u8> m_file;
  u32 m_found = 0;
  u32 m_added = 0;
};
}  // namespace DX11
