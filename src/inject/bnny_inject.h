// bnny_inject.h — C ABI around the manual mapper for the Rust BnnyMenu.exe.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// argv is the injector's own argument vector (argv[0] is ignored):
//   --name <process> | --pid <n> | --handle <h> --dll <path> [--probe]
//   --selftest <dll> | --resolve --handle <h>
// Returns the mapper's process exit code.
int bnny_inject_main(int argc, wchar_t** argv);

#ifdef __cplusplus
}
#endif
