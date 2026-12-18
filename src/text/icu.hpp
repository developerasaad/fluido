// ICU includes. The Windows SDK ships one umbrella header, `icu.h`; the
// ICU installations used on Linux and macOS expose the per-area headers
// under unicode/.

#pragma once

#ifdef _WIN32
#include <icu.h>
#else
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/uscript.h>
#include <unicode/ustring.h>
#endif
