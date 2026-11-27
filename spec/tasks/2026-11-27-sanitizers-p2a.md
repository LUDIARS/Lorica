# Sanitizer profiles, Phase 2A

Actio reference `actio:96bdc857-75d1-4ade-9457-4c24923278db`

C-1 lorica_enable_sanitizers(target, MODE off): A fresh configuration adds no target flags, sources, RPATH or install policy.
C-2 lorica_enable_sanitizers(target, MODE mode): Supported C/C++ toolchains compile and link the chosen profile, and incompatible modes, CRT settings and toolchains fail configuration.
C-3 _lorica_sanitizer_check_graph(…): Reject conflicting local library modes and memguard across dependency paths, including object sources.
C-4 _lorica_sanitizer_install_policy(…): Block root, component and subdirectory installation and restore the prior skip-install cache on reconfiguration.
C-5 verify_pe(…): Reject PE sanitizer runtime imports using the import metadata.
C-6 verify_elf(…): Reject ELF sanitizer dynamic dependencies and symbols using readelf metadata.

The paired regressions cover the CMake configure/install entry points and the binary parser's
positive and negative metadata fixtures. CI also builds and runs the supported profile matrix.
