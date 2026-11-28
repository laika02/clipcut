// Declared directly: <cstdlib> from the cross toolchain conflicts with the
// prefix headers in this translation unit (wcstod redefinition).
extern "C" __declspec(dllimport) int __argc;

// Qt's MinGW entry point imports the argc accessor. Older MSVCRT import
// libraries expose argc directly, so use the same value from the active CRT.
static int * __cdecl argcAddress()
{
    return &__argc;
}

extern "C" {
int * (__cdecl *__imp___p___argc)() = argcAddress;
}
