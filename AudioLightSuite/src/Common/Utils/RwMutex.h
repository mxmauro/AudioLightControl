#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// -----------------------------------------------------------------------------

// Provide scoped shared, exclusive, and nonblocking SRW locks.
class CRwMutex
{
public:
    CRwMutex() noexcept
    {
        ::InitializeSRWLock(&m_rwLock);
    };
    CRwMutex(_In_ const CRwMutex &) noexcept = delete;
    CRwMutex(_Inout_ CRwMutex &&) noexcept = delete;

    ~CRwMutex() noexcept = default;

    CRwMutex &operator=(_In_ const CRwMutex &) noexcept = delete;
    CRwMutex &operator=(_Inout_ CRwMutex &&) noexcept = delete;

public:
    class CAutoExclusiveLock
    {
    public:
        CAutoExclusiveLock(_In_ CRwMutex &_cRwMutex) noexcept : m_cRwMutex(_cRwMutex)
        {
            ::AcquireSRWLockExclusive(&m_cRwMutex.m_rwLock);
        };

        ~CAutoExclusiveLock() noexcept
        {
            ::ReleaseSRWLockExclusive(&m_cRwMutex.m_rwLock);
        };

    private:
        CRwMutex &m_cRwMutex;
    };

    class CAutoSharedLock
    {
    public:
        CAutoSharedLock(_In_ CRwMutex &_cRwMutex) noexcept : m_cRwMutex(_cRwMutex)
        {
            ::AcquireSRWLockShared(&m_cRwMutex.m_rwLock);
        };

        ~CAutoSharedLock() noexcept
        {
            ::ReleaseSRWLockShared(&m_cRwMutex.m_rwLock);
        };

    private:
        CRwMutex &m_cRwMutex;
    };

    class CAutoTryExclusiveLock
    {
    public:
        explicit CAutoTryExclusiveLock(_In_ CRwMutex &cMutex) noexcept
            : m_cMutex(cMutex), m_bAcquired(::TryAcquireSRWLockExclusive(&cMutex.m_rwLock))
        {
        }
        CAutoTryExclusiveLock(_In_ const CAutoTryExclusiveLock &) = delete;
        CAutoTryExclusiveLock &operator=(_In_ const CAutoTryExclusiveLock &) = delete;
        ~CAutoTryExclusiveLock() noexcept
        {
            if (m_bAcquired)
            {
                ::ReleaseSRWLockExclusive(&m_cMutex.m_rwLock);
            }
        }
        BOOL Acquired() const noexcept
        {
            return m_bAcquired;
        }

    private:
        CRwMutex &m_cMutex;
        BOOL m_bAcquired;
    };

    class CAutoTrySharedLock
    {
    public:
        explicit CAutoTrySharedLock(_In_ CRwMutex &cMutex) noexcept
            : m_cMutex(cMutex), m_bAcquired(::TryAcquireSRWLockShared(&cMutex.m_rwLock))
        {
        }
        CAutoTrySharedLock(_In_ const CAutoTrySharedLock &) = delete;
        CAutoTrySharedLock &operator=(_In_ const CAutoTrySharedLock &) = delete;
        ~CAutoTrySharedLock() noexcept
        {
            if (m_bAcquired)
            {
                ::ReleaseSRWLockShared(&m_cMutex.m_rwLock);
            }
        }
        BOOL Acquired() const noexcept
        {
            return m_bAcquired;
        }

    private:
        CRwMutex &m_cMutex;
        BOOL m_bAcquired;
    };

private:
    SRWLOCK m_rwLock;
};
