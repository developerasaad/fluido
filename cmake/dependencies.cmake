# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Single dependency pin and resolution source of Fluido
# (IMPLEMENTATION.txt section 4.1). The Phase 1 foundation library needs no
# external library beyond the declared C++23 toolchain; the pins recorded
# here are the single authoritative copy for every consumer.
#
# The Dawn Native pin currently serves the Phase 0 feasibility probe
# fixtures (probes/ include this file for its value). The library build
# consumes the same pin from Phase 2 on, when the graphics domain links it.
# The probe project is never allowed to carry a second copy of the value.

# Dawn Native (BSD-3-Clause / Apache-2.0), fetched as source at configure
# time with the validated FetchContent option set of probes/CMakeLists.txt.
set(FLUIDO_DAWN_URL "https://dawn.googlesource.com/dawn.git")
set(FLUIDO_DAWN_TAG "94b908eb8ace645d6589704360824206c007b98c")
