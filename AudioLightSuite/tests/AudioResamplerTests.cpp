#include "..\src\Streamer\Audio\AudioResampler.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

// -----------------------------------------------------------------------------

static void Check(_In_ bool bCondition, _In_z_ const char *szMessage);
static std::vector<float> Convert(_In_ const std::vector<float> &vecInput, _In_ const std::vector<std::size_t> &vecBlocks,
                                  _In_ std::uint32_t ulRate);

// -----------------------------------------------------------------------------

int main()
{
    std::vector<float> vecInput(44100);
    std::vector<float> vecWhole;
    std::vector<float> vecFragmented;
    CAudioResampler cResampler;
    float afOutput[8]{};
    const float afA[] = { 0.25f, 0.5f };
    const float afB[] = { -0.5f, -0.25f };

    // Compare one continuous input with the same samples split across capture packets.
    for (std::size_t nIndex = 0; nIndex < vecInput.size(); nIndex++)
    {
        vecInput[nIndex] = std::sin(static_cast<float>(nIndex) * 0.015f);
    }
    vecWhole = Convert(vecInput, { vecInput.size() }, 44100);
    vecFragmented = Convert(vecInput, { 1, 7, 441, 5, 480, 2, 8192 }, 44100);
    Check(vecWhole.size() == 47999, "unexpected 44.1 kHz to 48 kHz sample count");
    Check(vecWhole == vecFragmented, "packet boundaries changed resampling output");
    Check(std::abs(vecWhole.front() - vecInput.front()) < 1.0e-6f, "first sample changed");
    for (std::size_t nIndex = 0; nIndex < vecWhole.size(); nIndex += 31)
    {
        const double dSourcePosition = static_cast<double>(nIndex) * 44100.0 / 48000.0;
        const std::size_t nLeft = static_cast<std::size_t>(dSourcePosition);
        const float fFraction = static_cast<float>(dSourcePosition - nLeft);
        const float fExpected = vecInput[nLeft] + (vecInput[nLeft + 1] - vecInput[nLeft]) * fFraction;

        Check(std::abs(vecWhole[nIndex] - fExpected) < 1.0e-5f, "incorrect interpolation");
    }
    for (std::uint32_t ulRate : { 32000U, 24000U, 22050U })
    {
        std::vector<float> vecSamples(ulRate);
        std::vector<float> vecFull;
        std::vector<float> vecChunks;
        std::size_t nExpected;

        for (std::size_t nIndex = 0; nIndex < vecSamples.size(); nIndex++)
        {
            vecSamples[nIndex] = std::sin(static_cast<float>(nIndex) * 0.015f);
        }
        vecFull = Convert(vecSamples, { vecSamples.size() }, ulRate);
        vecChunks = Convert(vecSamples, { 1, 7, 441, 5, 480, 2, 8192 }, ulRate);
        nExpected = ((vecSamples.size() - 1) * 48000 + ulRate - 1) / ulRate;
        Check(vecFull.size() == nExpected, "unexpected resampled sample count");
        Check(vecFull == vecChunks, "packet boundaries changed resampling output");
    }
    cResampler.Process(afA, 2, 44100, afOutput, _countof(afOutput));
    cResampler.Reset();
    Check(cResampler.Process(afB, 2, 44100, afOutput, _countof(afOutput)) > 0 && afOutput[0] == afB[0],
          "reset mixed samples from different sources");
    std::puts("Audio resampler tests passed");
    return 0;
}

// -----------------------------------------------------------------------------

static void Check(_In_ bool bCondition, _In_z_ const char *szMessage)
{
    if (!bCondition)
    {
        std::fprintf(stderr, "%s\n", szMessage);
        std::exit(1);
    }
}

static std::vector<float> Convert(_In_ const std::vector<float> &vecInput, _In_ const std::vector<std::size_t> &vecBlocks,
                                  _In_ std::uint32_t ulRate)
{
    CAudioResampler cResampler;
    std::vector<float> vecResult;
    std::size_t nOffset = 0;
    std::size_t nBlock = 0;

    while (nOffset < vecInput.size())
    {
        std::size_t nCount, nCapacity, nProduced;
        std::vector<float> vecOutput;

        nCount = (std::min)(vecBlocks[nBlock++ % vecBlocks.size()], vecInput.size() - nOffset);
        nCapacity = (nCount * 48000 + ulRate - 1) / ulRate + 1;
        vecOutput.assign(nCapacity + 1, -12345.0f);
        nProduced = cResampler.Process(vecInput.data() + nOffset, nCount, ulRate, vecOutput.data(), nCapacity);
        Check(nProduced <= nCapacity && vecOutput[nCapacity] == -12345.0f, "resampler exceeded the capture output buffer");
        vecResult.insert(vecResult.end(), vecOutput.begin(), vecOutput.begin() + nProduced);
        nOffset += nCount;
    }
    return vecResult;
}
