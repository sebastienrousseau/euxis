# libFuzzer harnesses for the parsers that read untrusted input
# (EUXIS_BUILD_FUZZERS=ON, Clang only). The root CMakeLists adds
# -fsanitize=fuzzer-no-link to every euxis library so libFuzzer sees
# their coverage; the dev-build ASan/UBSan flags stay on.
#   CC=clang CXX=clang++ cmake -B build/fuzz -G Ninja -DEUXIS_BUILD_FUZZERS=ON
#   cmake --build build/fuzz --target fuzz_purl
#   build/fuzz/fuzz/fuzz_purl fuzz/corpus/purl -max_total_time=60
# .github/workflows/fuzz.yml runs every target on each push and weekly.

set(EUXIS_FUZZ_TARGETS
    cargo_lock:euxis-sca-cpp
    go_sum:euxis-sca-cpp
    npm_lock:euxis-sca-cpp
    pipfile_lock:euxis-sca-cpp
    purl:euxis-sbom-cpp)

foreach(entry IN LISTS EUXIS_FUZZ_TARGETS)
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 target)
    list(GET parts 1 library)
    add_executable(fuzz_${target} fuzz_${target}.cpp)
    target_link_libraries(fuzz_${target} PRIVATE ${library})
    target_link_options(fuzz_${target} PRIVATE -fsanitize=fuzzer)
endforeach()
