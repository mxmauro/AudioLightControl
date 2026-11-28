package app

import (
	"errors"
	"runtime"
	"unsafe"

	"github.com/wailsapp/wails/v3/pkg/application"
	"golang.org/x/sys/windows"
)

// -----------------------------------------------------------------------------

const (
	protectedKeySize        = 32
	protectOperation        = 1
	unprotectOperation      = 2
	memoryProtectionFailure = 1
	cryptProtectSameProcess = 0
)

// -----------------------------------------------------------------------------

type memoryProtector interface {
	Encrypt([]byte) ([]byte, error)
	Decrypt([]byte) ([]byte, error)
}

type windowsMemoryProtector struct{}

// -----------------------------------------------------------------------------

var (
	crypt32              = windows.NewLazySystemDLL("crypt32.dll")
	cryptProtectMemory   = crypt32.NewProc("CryptProtectMemory")
	cryptUnprotectMemory = crypt32.NewProc("CryptUnprotectMemory")
)

// -----------------------------------------------------------------------------

func (windowsMemoryProtector) Encrypt(data []byte) ([]byte, error) {
	return protectMemory(data, cryptProtectMemory)
}

func (windowsMemoryProtector) Decrypt(data []byte) ([]byte, error) {
	return protectMemory(data, cryptUnprotectMemory)
}

// -----------------------------------------------------------------------------

func protectMemory(data []byte, proc *windows.LazyProc) ([]byte, error) {
	if len(data) != protectedKeySize {
		return nil, errors.New("invalid key length")
	}
	// The 32-byte key is already aligned to the Windows memory-protection block size.
	result := append([]byte(nil), data...)
	ok, _, callErr := proc.Call(uintptr(unsafe.Pointer(&result[0])), uintptr(len(result)), cryptProtectSameProcess)
	runtime.KeepAlive(result)
	if ok == 0 {
		clear(result)
		return nil, callErr
	}
	return result, nil
}

func handleMemoryProtection(conn *application.StreamConn) {
	// One binary request per stream avoids serializing key bytes through JSON.
	defer conn.Close()
	request, err := conn.Receive()
	if err != nil {
		return
	}
	defer clear(request)
	response := processMemoryProtection(windowsMemoryProtector{}, request)
	// Send transfers ownership of the frame to Wails; it must not be cleared here.
	if conn.Send(response) != nil {
		clear(response)
	}
}

func processMemoryProtection(protector memoryProtector, request []byte) []byte {
	// Requests carry an operation byte followed by exactly one key; replies start with a status byte.
	if len(request) != protectedKeySize+1 || (request[0] != protectOperation && request[0] != unprotectOperation) {
		return []byte{memoryProtectionFailure}
	}
	var result []byte
	var err error
	if request[0] == protectOperation {
		result, err = protector.Encrypt(request[1:])
	} else {
		result, err = protector.Decrypt(request[1:])
	}
	if err != nil || len(result) != protectedKeySize {
		clear(result)
		return []byte{memoryProtectionFailure}
	}
	response := make([]byte, protectedKeySize+1)
	copy(response[1:], result)
	clear(result)
	return response
}
