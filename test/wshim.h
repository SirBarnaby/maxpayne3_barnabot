// Linux stand-ins for the wide-character file calls of the Windows build.
#include <cstdio>
#include <cstdlib>
#include <cwchar>
static inline FILE* _wfopen(const wchar_t* p, const wchar_t* m) { char a[400], b[8]; wcstombs(a, p, 400); wcstombs(b, m, 8); return fopen(a, b); }
static inline int _wremove(const wchar_t* p) { char a[400]; wcstombs(a, p, 400); return remove(a); }
static inline int _wrename(const wchar_t* p, const wchar_t* q) { char a[400], b[400]; wcstombs(a, p, 400); wcstombs(b, q, 400); return rename(a, b); }
