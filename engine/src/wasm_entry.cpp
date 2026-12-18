// Entry point for the WebAssembly module. The exported functions live in
// c_api.cpp; this main() only exists because Emscripten builds an executable.
// It is never called by the browser page (the module is used as a library).
int main() { return 0; }
