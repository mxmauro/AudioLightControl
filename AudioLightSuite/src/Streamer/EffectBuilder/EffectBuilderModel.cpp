#include "EffectBuilderModel.h"
#include "Effects\LightingEffects.h"

using json = nlohmann::json;

json CreateEffectBuilderMetadata()
{
    typedef struct Parameter_s {
        LPCSTR szName;
        double dMinimum;
        double dMaximum;
        double dValue;
    } Parameter_t;
    static const Parameter_t aParameters[] = { { "speed", 1, 10000, 100 },
                                               { "brightnessFloor", 0, 100, 30 },
                                               { "brightnessCeiling", 0, 100, 100 },
                                               { "bandPalette", 0, 0, 0 },
                                               { "tensionRiseMs", 100, 30000, 600 },
                                               { "tensionFallMs", 100, 30000, 1300 },
                                               { "baseColor", 0, 0, 0 },
                                               { "accentColor", 0, 0, 0 },
                                               { "palette", 0, 0, 0 },
                                               { "baseBrightness", 0, 100, 100 },
                                               { "tempoFallbackBpm", 30, 300, 120 },
                                               { "stepsPerBeat", 1, 16, 1 },
                                               { "color", 0, 0, 0 },
                                               { "onBrightness", 0, 100, 100 },
                                               { "offBrightness", 0, 100, 12 },
                                               { "brightenTimeSeconds", .1, 60, 2.6 },
                                               { "dimTimeSeconds", .1, 60, 1.4 },
                                               { "minBrightness", 0, 100, 4 },
                                               { "maxBrightness", 0, 100, 90 },
                                               { "hueCycleMs", 100, 600000, 1000 },
                                               { "colorCycleSeconds", .1, 600, 8.333 },
                                               { "transitionMs", 50, 60000, 650 },
                                               { "rainbowCycles", .1, 32, 1 },
                                               { "brightness", 0, 100, 100 },
                                               { "density", 1, 75, 20 },
                                               { "starColors", 0, 0, 0 },
                                               { "eventsPerMinute", .01, 600, 40 },
                                               { "flashBrightness", 0, 100, 100 },
                                               { "ambientBrightness", 0, 100, 22 },
                                               { "firePalette", 0, 0, 0 },
                                               { "flashColor", 0, 0, 0 },
                                               { "ambientColor", 0, 0, 0 },
                                               { "pulseColor", 0, 0, 0 },
                                               { "movementCyclesPerMinute", 0, 480, 30 },
                                               { "direction", 0, 0, 0 },
                                               { "solid", 0, 0, 0 },
                                               { "mirror", 0, 0, 0 },
                                               { "minFill", 0, 100, 0 },
                                               { "maxFill", 0, 100, 100 },
                                               { "backgroundBrightness", 0, 100, 3 },
                                               { "headWidth", .1, 100, 11.111 },
                                               { "tailLength", .1, 100, 7.143 },
                                               { "waveCount", 1, 2, 2 },
                                               { "gapSpacing", 1, 64, 9 },
                                               { "gapWidth", 1, 99, 14.121 },
                                               { "gapBrightness", 0, 100, 0 },
                                               { "neonPalette", 0, 0, 0 } };
    SIZE_T nCount;
    const LPCSTR *lpszEffects = CLightingEffectDirector::GetKnownEffectIds(nCount);
    json jResult = json::object();

    for (SIZE_T n = 0; n < nCount; n++)
    {
        json jParameters = json::object();
        LPCSTR szAnimationParameter;
        UINT uDefaultAnimationMs;
        float fLegacyCycleMs;

        (void)CLightingEffectDirector::GetAnimationTiming(lpszEffects[n], szAnimationParameter, uDefaultAnimationMs, fLegacyCycleMs);

        for (const Parameter_t &sParameter : aParameters)
        {
            std::string strName(sParameter.szName);

            if (!CLightingEffectDirector::IsAllowedEffectParameter(lpszEffects[n], strName))
            {
                continue;
            }
            if (strName == "speed" && szAnimationParameter)
            {
                continue;
            }
            if ((strcmp(lpszEffects[n], "beat-sparks") == 0 && strName == "movementCyclesPerMinute") ||
                (strcmp(lpszEffects[n], "rhythm-gate") == 0 && (strName == "speed" || strName == "tempoFallbackBpm")) ||
                ((strcmp(lpszEffects[n], "twinkling-stars") == 0 || strcmp(lpszEffects[n], "neon-glitch") == 0) && strName == "palette") ||
                (strcmp(lpszEffects[n], "double-pulse") == 0 && strName == "color"))
            {
                continue;
            }
            if (strName == "solid" || strName == "mirror")
            {
                jParameters[strName] = { { "type", "boolean" }, { "default", false } };
            }
            else if (strName == "direction")
            {
                jParameters[strName] = { { "type", "direction" },
                                         { "default", strcmp(lpszEffects[n], "spectrum-color") == 0 ? "automatic" : "forward" } };
            }
            else if (strName == "palette" || strName.find("Palette") != std::string::npos || strName == "starColors")
            {
                jParameters[strName] = { { "type", "palette" }, { "default", json::array({ "#ffffff" }) }, { "automatic", true } };
            }
            else if (strName == "color" || strName.ends_with("Color"))
            {
                jParameters[strName] = { { "type", "color" }, { "default", "#ffffff" }, { "automatic", true } };
                LPCSTR szDefault = nullptr;

                if (strName == "color" && strcmp(lpszEffects[n], "treble-strobe") == 0)
                {
                    szDefault = "#ffffff";
                }
                else if (strName == "color" && strcmp(lpszEffects[n], "rhythm-gate") == 0)
                {
                    szDefault = "#ff8c0d";
                }
                else if (strName == "color" &&
                         (strcmp(lpszEffects[n], "breathing-light") == 0 || strcmp(lpszEffects[n], "breathing-gradient") == 0))
                {
                    szDefault = "#40d966";
                }
                else if (strName == "baseColor" && strcmp(lpszEffects[n], "musical-tension") == 0)
                {
                    szDefault = "#0f0a59";
                }
                else if (strName == "accentColor" && strcmp(lpszEffects[n], "musical-tension") == 0)
                {
                    szDefault = "#db0ae6";
                }
                else if (strName == "baseColor" && strcmp(lpszEffects[n], "double-pulse") == 0)
                {
                    szDefault = "#000000";
                }
                else if (strName == "flashColor" && strcmp(lpszEffects[n], "lightning-storm") == 0)
                {
                    szDefault = "#a6d9ff";
                }
                else if (strName == "ambientColor" && strcmp(lpszEffects[n], "lightning-storm") == 0)
                {
                    szDefault = "#1a298c";
                }
                if (szDefault)
                {
                    jParameters[strName]["default"] = szDefault;
                    jParameters[strName]["knownDefault"] = true;
                    if (strcmp(lpszEffects[n], "treble-strobe") == 0)
                    {
                        jParameters[strName]["presenceMatters"] = true;
                    }
                }
            }
            else
            {
                jParameters[strName] = {
                    { "type", "number" }, { "min", sParameter.dMinimum }, { "max", sParameter.dMaximum }, { "default", sParameter.dValue }
                };
                if (strName == "speed" && (strcmp(lpszEffects[n], "scanner") == 0 || strcmp(lpszEffects[n], "bouncing-light") == 0))
                {
                    jParameters[strName]["max"] = 5000;
                    jParameters[strName]["automatic"] = true;
                }
                if (strName == "eventsPerMinute" && strcmp(lpszEffects[n], "neon-glitch") == 0)
                {
                    jParameters[strName]["default"] = 32;
                }
                if (strName == "brightnessCeiling" && strcmp(lpszEffects[n], "musical-tension") == 0)
                {
                    jParameters[strName]["default"] = 85;
                }
                if ((strcmp(lpszEffects[n], "palette-crossfade") == 0 || strcmp(lpszEffects[n], "band-crossfade") == 0) &&
                    strName == "colorCycleSeconds")
                {
                    jParameters[strName]["default"] = 1.0;
                }
                if (strName == "transitionMs")
                {
                    jParameters[strName]["min"] = 0;
                    jParameters[strName]["default"] = 200;
                }
            }
        }
        if (szAnimationParameter)
        {
            jParameters[szAnimationParameter] = { { "type", "number" }, { "min", 0 }, { "max", 3600000 },
                                                   { "default", uDefaultAnimationMs }, { "legacySpeedBaseMs", fLegacyCycleMs } };
        }
        // Describe the spatial character of the RGB output, not the internal strip buffer.
        std::string strEffect(lpszEffects[n]);
        json jOutputs = json::array();
        if (strEffect == "treble-strobe")
        {
            jOutputs = json::array({ "rgb", "white", "strobe" });
        }
        else if (strEffect == "spectrum-color" || strEffect == "frequency-dominance" || strEffect == "musical-tension" ||
                 strEffect == "beat-step-color-sequencer" || strEffect == "rhythm-gate" || strEffect == "breathing-light" ||
                 strEffect == "palette-crossfade" || strEffect == "lightning-storm" || strEffect == "double-pulse" ||
                 strEffect == "neon-glitch" || strEffect == "fire-flame-flicker")
        {
            jOutputs = json::array({ "rgb" });
        }
        else
        {
            jOutputs = json::array({ "rgb-strip" });
        }
        jParameters["$outputs"] = { { "type", "outputs" }, { "channels", std::move(jOutputs) } };
        jResult[lpszEffects[n]] = std::move(jParameters);
    }
    return jResult;
}

HRESULT ValidateEffectBuilderDraft(_In_ const json &jLighting, _Out_ CConfig::EffectSelection &sSelection, _Out_ std::string &strReason)
{
    if (!jLighting.is_object() || !jLighting.contains("type") || !jLighting["type"].is_string() || !jLighting.contains("effects"))
    {
        strReason = "A lighting object needs a string type and effects.";
        return E_INVALIDARG;
    }
    if (jLighting["effects"].is_array() && jLighting["effects"].empty())
    {
        if (!jLighting.contains("rotation"))
        {
            sSelection = {};
            strReason.clear();
            return S_OK;
        }
        strReason = "An empty effects draft cannot include rotation.";
        return E_INVALIDARG;
    }
    // Substitute placeholders only for validation; the editable draft keeps its empty stacks.
    if (jLighting["effects"].is_array() && !jLighting["effects"].empty() && jLighting["effects"][0].is_array())
    {
        json jCandidate = jLighting;

        for (json &jStack : jCandidate["effects"])
        {
            if (jStack.is_array() && jStack.empty())
            {
                jStack.push_back("spectrum-color");
            }
        }
        return ParseLightingEffects(jCandidate, sSelection, strReason);
    }
    return ParseLightingEffects(jLighting, sSelection, strReason);
}
