#include <csignal>
#include <cstdlib>
void crash_test(){std::raise(SIGSEGV);std::abort();}
