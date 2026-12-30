// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "VideoBackends/D3D/D3DUtilityShaderCache.h"

#include <string>

#include <fmt/format.h>

#include "Common/Logging/Log.h"
#include "VideoBackends/D3D/D3DBase.h"
#include "VideoCommon/ShaderGenCommon.h"
#include "VideoCommon/VideoCommon.h"

namespace DX11
{
static thread_local UtilityShaderCache* t_cache = nullptr;

// Change this when the way in which shaders are compiled changes.
constexpr int CACHE_VERSION = 1;

class UtilityShaderCache::Reader final : public Common::LinearDiskCacheReader<Key, u8>
{
public:
  explicit Reader(UtilityShaderCache* cache) : m_cache(cache) {}
  void Read(const Key& key, const u8* value, u32 value_size) override
  {
    m_cache->m_shaders.insert_or_assign(key,
                                        AbstractShader::BinaryData(value, value + value_size));
  }

private:
  UtilityShaderCache* m_cache;
};

UtilityShaderCache::UtilityShaderCache()
{
  Reader reader{this};
  m_file.OpenAndRead(GetDiskShaderCacheFileName(APIType::D3D, "utility", false, false), reader);
  t_cache = this;
}

UtilityShaderCache::~UtilityShaderCache()
{
  t_cache = nullptr;
  m_file.Sync();
  m_file.Close();
  INFO_LOG_FMT(VIDEO, "Utility shaders: {} from the cache, {} compiled", m_found, m_added);
}

UtilityShaderCache* UtilityShaderCache::GetForThisThread()
{
  return t_cache;
}

UtilityShaderCache::Key UtilityShaderCache::GetKey(ShaderStage stage, std::string_view source)
{
  std::string data = fmt::format("{} {} {}\n", CACHE_VERSION, static_cast<int>(D3D::feature_level),
                                 static_cast<int>(stage));
  data += source;
  return Common::SHA1::CalculateDigest(std::string_view{data});
}

std::optional<AbstractShader::BinaryData> UtilityShaderCache::Find(const Key& key)
{
  const auto it = m_shaders.find(key);
  if (it == m_shaders.end())
    return std::nullopt;
  ++m_found;
  return it->second;
}

void UtilityShaderCache::Add(const Key& key, const AbstractShader::BinaryData& binary)
{
  if (!m_shaders.emplace(key, binary).second)
    return;
  m_file.Append(key, binary.data(), static_cast<u32>(binary.size()));
  ++m_added;
}
}  // namespace DX11
