package app

import (
	"bytes"
	"errors"
	"testing"
)

// -----------------------------------------------------------------------------

type failingProtector struct{}

func (failingProtector) Encrypt([]byte) ([]byte, error) { return nil, errors.New("failed") }
func (failingProtector) Decrypt([]byte) ([]byte, error) { return nil, errors.New("failed") }

// -----------------------------------------------------------------------------

func TestMemoryProtectionRoundTrip(t *testing.T) {
	original := bytes.Repeat([]byte{42}, 32)
	protector := windowsMemoryProtector{}
	ciphertext, err := protector.Encrypt(original)
	if err != nil {
		t.Fatal(err)
	}
	defer clear(ciphertext)
	if bytes.Equal(original, ciphertext) {
		t.Fatal("key was not encrypted")
	}
	plaintext, err := protector.Decrypt(ciphertext)
	if err != nil {
		t.Fatal(err)
	}
	defer clear(plaintext)
	if !bytes.Equal(plaintext, original) {
		t.Fatal("decrypted key does not match")
	}
	if _, err := protector.Encrypt(original[:31]); err == nil {
		t.Fatal("expected invalid length to fail")
	}
}

func TestMemoryProtectionRequestValidation(t *testing.T) {
	for _, request := range [][]byte{nil, {1}, append([]byte{3}, make([]byte, 32)...), append([]byte{1}, make([]byte, 32)...)} {
		response := processMemoryProtection(failingProtector{}, request)
		if !bytes.Equal(response, []byte{1}) {
			t.Fatalf("unexpected response: %v", response)
		}
	}
}
