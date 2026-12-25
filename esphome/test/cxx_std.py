# C++17 for the C++ sources only: the bootloader core in test_update is C.
Import("env")
env.Append(CXXFLAGS=["-std=c++17"])
