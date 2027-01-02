// Needs ScanMissingLibrary.dll, as some plug-ins need a library from their maker's program.
extern "C" __declspec(dllimport) int scanMissingLibraryValue();
extern "C" __declspec(dllexport) int scanNeedsLibraryValue() { return scanMissingLibraryValue(); }
