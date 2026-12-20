#pragma once

#include "Config\AppConfig.h"
#include "ThirdParty\nlohmann_json\json.hpp"
#include <string>

// Share the supported effect parameters and draft validation with the dashboard.
nlohmann::json CreateEffectBuilderMetadata();
HRESULT ValidateEffectBuilderDraft(_In_ const nlohmann::json &jLighting, _Out_ CConfig::EffectSelection &sSelection,
                                   _Out_ std::string &strReason);
