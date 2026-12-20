// A real library that is not a DJ module: it exports something else. DjModuleLoaderTests loads it.
#if defined(_WIN32)
  #define ALIEN_DJ_TEST_EXPORT extern "C" __declspec(dllexport)
#else
  #define ALIEN_DJ_TEST_EXPORT extern "C" __attribute__((visibility("default")))
#endif
ALIEN_DJ_TEST_EXPORT int alien_dj_unrelated() { return 7; }
