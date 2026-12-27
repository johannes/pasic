// The miniaudio implementation (third_party/miniaudio), compiled once and
// without warnings: it is unmodified third-party code. Only playback is
// needed, so decoding, encoding, and the high-level engine are left out.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
// Without a real audio system, report "no device" instead of playing into
// the null backend, so the host can fall back (terminal bell for BEEP).
#define MA_NO_NULL
#include "miniaudio.h"
