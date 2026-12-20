#include "BaseAudioProcessor.h"
#include "Utils\Exception2HR.h"
#include <crtdbg.h>

// -----------------------------------------------------------------------------

VOID CBaseAudioProcessor::TimerTick() noexcept
{
}

HRESULT CAudioProcessors::Add(_In_ const std::shared_ptr<CBaseAudioProcessor> &cAudioProcessor) noexcept
{
    _ASSERT(cAudioProcessor);

    return TranslateToHresult([&]()
    {
        m_vecAll.push_back(cAudioProcessor);
    });
}

CBaseAudioProcessor *CAudioProcessors::FindByType(_In_z_ LPCSTR szTypeA) const noexcept
{
    if (!szTypeA)
    {
        return nullptr;
    }

    // Processor type names are the shared lookup keys used by lighting effects.
    for (const std::shared_ptr<CBaseAudioProcessor> &cAudioProcessor : m_vecAll)
    {
        if (strcmp(cAudioProcessor->GetType(), szTypeA) == 0)
        {
            return cAudioProcessor.get();
        }
    }

    return nullptr;
}

VOID CAudioProcessors::Clear() noexcept
{
    m_vecAll.clear();
}

// -----------------------------------------------------------------------------
