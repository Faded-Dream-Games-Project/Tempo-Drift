// core/sha256.h — small standalone SHA-256 (FIPS 180-4)
// Public-domain-style implementation written for this project; the algorithm
// itself is unencumbered. Output is lowercase hex.
#ifndef TD_SHA256_H
#define TD_SHA256_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TD_SHA256_HEX 65 // 64 hex chars + NUL

// Computes SHA-256 of data; out must hold TD_SHA256_HEX bytes.
void td_sha256_hex(const void *data, size_t len, char out[TD_SHA256_HEX]);

// Streaming variant (hash large files without reading them fully into
// memory). Single-threaded use only.
void td_sha256_stream_init(void);
bool td_sha256_stream_update(const void *data, size_t len);
void td_sha256_stream_final(char out[TD_SHA256_HEX]);

#endif // TD_SHA256_H
