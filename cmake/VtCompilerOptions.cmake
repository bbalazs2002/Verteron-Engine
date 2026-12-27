# Compiler and linker settings shared by every Verteron target.

if(EMSCRIPTEN)
    # Threads (job system) need -pthread on every object file and on the link.
    add_compile_options(-pthread)
    add_link_options(-pthread)
else()
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
endif()

# Applies the project warning set to one of our own targets (never to third-party code).
function(vt_target_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(VT_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual
            -Wcast-align -Wnull-dereference -Wdouble-promotion -Wimplicit-fallthrough)
        if(VT_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()
