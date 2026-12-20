#pragma once

#include "Audio\AudioAnalysis.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>
#include "Utils\Exception2HR.h"

// Copies analyzer-owned arrays while they are valid. A busy reader never stalls capture.
class CAudioVisualizationSnapshot
{
public:
    static constexpr SIZE_T MAX_FFT_BINS = 8193;
    static constexpr SIZE_T HISTORY_CAPACITY = 1024;
    static constexpr SIZE_T HISTORY_BATCH = 8;

    typedef struct Snapshot_s {
        ULONGLONG ullSequence{ 0 };
        ULONGLONG ullEndSampleIndex{ 0 };
        float fPeak{ 0 };
        float fRms{ 0 };
        float fBpm{ 0 };
        float fLow{ 0 }, fMid{ 0 }, fHigh{ 0 }, fOnset{ 0 }, fBpmConfidence{ 0 }, fDetectedBpm{ 0 }, fDetectedBpmConfidence{ 0 };
        BOOL bOnsetTriggered{ FALSE };
        BOOL bBpmReady{ FALSE };
        BOOL bSpectralReady{ FALSE };
        UINT32 ulFftCount{ 0 };
        std::array<float, CAudioAnalyzer::BAND_COUNT> aBands{};
        std::array<float, MAX_FFT_BINS> aFftRaw{};
        std::array<float, MAX_FFT_BINS> aFftNormalized{};
    } Snapshot;

    typedef struct HistoryBatch_s {
        UINT32 ulCount{ 0 };
        UINT32 ulBins{ 0 };
        float fFullScale{ 0 };
        ULONGLONG ullLastSequence{ 0 };
        std::array<ULONGLONG, HISTORY_BATCH> aSampleEnds{};
        std::array<std::array<float, MAX_FFT_BINS>, HISTORY_BATCH> aMagnitudes{};
    } HistoryBatch;

    HRESULT InitializeHistory(_In_ UINT32 ulBins, _In_ float fFullScale) noexcept
    {
        if (!ulBins || ulBins > MAX_FFT_BINS || !(fFullScale > 0) || !std::isfinite(fFullScale))
        {
            return E_INVALIDARG;
        }
        return TranslateToHresult([&]()
        {
            std::vector<float> vecHistory(static_cast<SIZE_T>(ulBins) * HISTORY_CAPACITY);
            std::lock_guard<std::mutex> cLock(m_cMutex);

            m_vecHistory.swap(vecHistory);
            m_ulHistoryBins = ulBins;
            m_fHistoryFullScale = fFullScale;
            m_ullHistorySequence = 0;
        });
    }

    BOOL TryPublish(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept
    {
        std::unique_lock<std::mutex> cLock(m_cMutex, std::defer_lock);
        HRESULT hRes;

        hRes = TranslateToHresult([&]()
        {
            (void)cLock.try_lock();
        });
        if (FAILED(hRes) || !cLock.owns_lock())
        {
            return FALSE;
        }
        if (sFrame.bSpectralReady && (sFrame.ulFftMagnitudeCount > MAX_FFT_BINS ||
                                      (sFrame.ulFftMagnitudeCount && (!sFrame.lpfFftMagnitudeRaw || !sFrame.lpfFftMagnitudeNorm))))
        {
            return FALSE;
        }

        // Copy the analyzer-owned data while the capture frame is still valid.
        m_sSnapshot.ullSequence++;
        m_sSnapshot.ullEndSampleIndex = sFrame.ullEndSampleIndex;
        m_sSnapshot.fPeak = sFrame.fPeak;
        m_sSnapshot.fRms = sFrame.fBlockRms;
        m_sSnapshot.fBpm = sFrame.fBpm;
        m_sSnapshot.fLow = sFrame.fLowEnergyNorm;
        m_sSnapshot.fMid = sFrame.fMidEnergyNorm;
        m_sSnapshot.fHigh = sFrame.fHighEnergyNorm;
        m_sSnapshot.fOnset = sFrame.fOnsetStrength;
        m_sSnapshot.bOnsetTriggered = sFrame.fOnsetStrength >= 0.35f && !m_bPreviousOnset;
        m_bPreviousOnset = sFrame.fOnsetStrength >= 0.35f;
        m_sSnapshot.fBpmConfidence = sFrame.fBpmConfidence;
        m_sSnapshot.fDetectedBpm = sFrame.fDetectedBpm;
        m_sSnapshot.fDetectedBpmConfidence = sFrame.fDetectedBpmConfidence;
        m_sSnapshot.bBpmReady = sFrame.bBpmReady;
        for (SIZE_T n = 0; n < m_sSnapshot.aBands.size(); n++)
        {
            m_sSnapshot.aBands[n] = sFrame.fBandRmsNorm[n];
        }
        if (sFrame.bSpectralReady)
        {
            m_sSnapshot.bSpectralReady = TRUE;
            m_sSnapshot.ulFftCount = sFrame.ulFftMagnitudeCount;
            for (UINT32 n = 0; n < sFrame.ulFftMagnitudeCount; n++)
            {
                m_sSnapshot.aFftRaw[n] = sFrame.lpfFftMagnitudeRaw[n];
                m_sSnapshot.aFftNormalized[n] = sFrame.lpfFftMagnitudeNorm[n];
            }
            if (m_ulHistoryBins && sFrame.ulFftMagnitudeCount == m_ulHistoryBins)
            {
                SIZE_T nSlot;

                nSlot = static_cast<SIZE_T>(m_ullHistorySequence % HISTORY_CAPACITY);
                std::copy_n(sFrame.lpfFftMagnitudeRaw, m_ulHistoryBins, m_vecHistory.data() + nSlot * m_ulHistoryBins);
                m_aHistorySampleEnds[nSlot] = sFrame.ullEndSampleIndex;
                m_ullHistorySequence++;
            }
        }
        return TRUE;
    }

    BOOL TryReadHistory(_In_ ULONGLONG ullAfter, _Out_ HistoryBatch &sBatch) noexcept
    {
        std::unique_lock<std::mutex> cLock(m_cMutex, std::defer_lock);
        ULONGLONG ullOldest, ullFirst;
        SIZE_T nCount;
        HRESULT hRes;

        hRes = TranslateToHresult([&]()
        {
            (void)cLock.try_lock();
        });
        if (FAILED(hRes) || !cLock.owns_lock())
        {
            return FALSE;
        }
        sBatch.ulCount = 0;
        sBatch.ulBins = m_ulHistoryBins;
        sBatch.fFullScale = m_fHistoryFullScale;
        sBatch.ullLastSequence = ullAfter;
        if (!m_ulHistoryBins || !m_ullHistorySequence || ullAfter >= m_ullHistorySequence)
        {
            return TRUE;
        }

        // Resume at the oldest retained frame if the reader has fallen behind the ring.
        ullOldest = m_ullHistorySequence > HISTORY_CAPACITY ? m_ullHistorySequence - HISTORY_CAPACITY + 1 : 1;
        ullFirst = (std::max)(ullAfter + 1, ullOldest);
        nCount = static_cast<SIZE_T>((std::min)(m_ullHistorySequence - ullFirst + 1, static_cast<ULONGLONG>(HISTORY_BATCH)));

        for (SIZE_T n = 0; n < nCount; n++)
        {
            SIZE_T nSlot;

            nSlot = static_cast<SIZE_T>((ullFirst + n - 1) % HISTORY_CAPACITY);
            std::copy_n(m_vecHistory.data() + nSlot * m_ulHistoryBins, m_ulHistoryBins, sBatch.aMagnitudes[n].data());
            sBatch.aSampleEnds[n] = m_aHistorySampleEnds[nSlot];
        }
        sBatch.ulCount = static_cast<UINT32>(nCount);
        sBatch.ullLastSequence = ullFirst + nCount - 1;
        return TRUE;
    }

    BOOL TryCopy(_Out_ Snapshot &sSnapshot) noexcept
    {
        std::unique_lock<std::mutex> cLock(m_cMutex, std::defer_lock);
        HRESULT hRes;

        hRes = TranslateToHresult([&]()
        {
            (void)cLock.try_lock();
        });
        if (FAILED(hRes) || !cLock.owns_lock() || m_sSnapshot.ullSequence == 0)
        {
            return FALSE;
        }
        sSnapshot = m_sSnapshot;
        return TRUE;
    }

private:
    std::mutex m_cMutex{};
    Snapshot m_sSnapshot{};
    std::vector<float> m_vecHistory;
    std::array<ULONGLONG, HISTORY_CAPACITY> m_aHistorySampleEnds{};
    UINT32 m_ulHistoryBins{ 0 };
    float m_fHistoryFullScale{ 0 };
    ULONGLONG m_ullHistorySequence{ 0 };
    BOOL m_bPreviousOnset{ FALSE };
};
